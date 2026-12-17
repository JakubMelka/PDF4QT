// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pdfappocrprofilemenu.h"
#include "pdfaccenthue.h"
#include "pdfapplocale.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrlanguages.h"
#include "pdfocrruntime.h"
#include "pdfthemeiconengine.h"

#include <QPushButton>
#include <QVBoxLayout>

#include <map>

namespace pdf
{

/// Helpers of the profile field
class PDFAppOcrProfileMenuHelper
{
public:
    PDFAppOcrProfileMenuHelper() = delete;

    static constexpr const char* ROW_ACTION_PROPERTY = "pdf4qtOcrProfileAction";
    static constexpr const char* ROW_NAME_PROPERTY = "pdf4qtOcrProfileName";

    /// The names of the languages of the model list (model id -> name), bounded by the catalog
    static std::map<QString, QString> getLanguageNames(PDFAppOcrWorkspace* workspace)
    {
        std::map<QString, QString> names;
        const PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
        if (!runtime)
        {
            return names;
        }

        const PDFOCRLanguageListData list = PDFOCRLanguageList::create(runtime->getModelManager(), PDFAppOcrSettingsBinder::getConfiguration(workspace));
        if (!list.outcome.isDone())
        {
            return names;
        }
        for (const PDFOCRLanguageEntry& entry : list.languages)
        {
            if (!entry.name.isEmpty())
            {
                names[entry.modelId] = entry.name;
            }
        }
        return names;
    }

    static QString getModelsText(PDFOCRModelProfile profile)
    {
        switch (profile)
        {
            case PDFOCRModelProfile::Fast:
                return PDFAppOcrProfileField::tr("Fast models");
            case PDFOCRModelProfile::Standard:
                return PDFAppOcrProfileField::tr("Standard models");
            case PDFOCRModelProfile::Best:
                return PDFAppOcrProfileField::tr("Quality models");
        }
        return QString();
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrProfileBox
// -------------------------------------------------------------------------

PDFAppOcrProfileBox::PDFAppOcrProfileBox(QWidget* parent) :
    BaseClass(parent)
{
    addItem(QString());
}

PDFAppOcrProfileBox::~PDFAppOcrProfileBox() = default;

void PDFAppOcrProfileBox::showPopup()
{
    // The panel of the field opens instead of the list; the field may retire anything in its slot
    Q_EMIT popupRequested();
}

// -------------------------------------------------------------------------
// PDFAppOcrSaveProfileDialog
// -------------------------------------------------------------------------

PDFAppOcrSaveProfileDialog::PDFAppOcrSaveProfileDialog(const QString& name, const QStringList& existingNames, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, tr("Save profile"), tr("Languages, models, layout, image settings, restrictions and user words of this tool."), WIDTH, parent),
    m_existingNames(existingNames)
{
    setObjectName(QStringLiteral("ocrSaveProfileDialog"));

    QWidget* field = new QWidget(this);
    QVBoxLayout* fieldLayout = new QVBoxLayout(field);
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(6);

    const QString label = tr("Name of the profile");
    fieldLayout->addWidget(createFieldLabel(label, field));
    m_nameField = new PDFLineEdit(field);
    m_nameField->setObjectName(QStringLiteral("ocrProfileName"));
    m_nameField->setAccessibleName(label);
    m_nameField->setMaxLength(PDFOCRSettingsStorage::MAXIMUM_NAME_LENGTH);
    m_nameField->setText(name);
    fieldLayout->addWidget(m_nameField);

    PDFAppToolCallout* warning = new PDFAppToolCallout(PDFAccentHue::Amber, QStringLiteral("alert-triangle"), getReplaceWarningText(), QString(), field);
    warning->setObjectName(QStringLiteral("ocrProfileReplaceWarning"));
    warning->setCompactStyle();
    warning->hide();
    fieldLayout->addWidget(warning);
    m_replaceWarning = warning;

    m_error = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextDanger, field);
    m_error->setObjectName(QStringLiteral("ocrProfileError"));
    m_error->setWordWrap(true);
    m_error->hide();
    fieldLayout->addWidget(m_error);
    addContent(field);

    m_cancelButton = addActionButton(tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrProfileCancel"));
    m_saveButton = addActionButton(tr("Save Profile"), true, false);
    m_saveButton->setObjectName(QStringLiteral("ocrProfileSave"));
    m_saveButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("save")));

    // Children: plain connections. Enter clicks the default button (QDialog::keyPressEvent).
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrSaveProfileDialog::reject);
    connect(m_saveButton.data(), &QPushButton::clicked, this, &PDFAppOcrSaveProfileDialog::onSaveClicked);
    connect(m_nameField.data(), &QLineEdit::textChanged, this, &PDFAppOcrSaveProfileDialog::onNameChanged);
    onNameChanged();
    m_nameField->selectAll();
    m_nameField->setFocus();
}

PDFAppOcrSaveProfileDialog::~PDFAppOcrSaveProfileDialog() = default;

QString PDFAppOcrSaveProfileDialog::getName() const
{
    return m_nameField ? m_nameField->text().trimmed() : QString();
}

QString PDFAppOcrSaveProfileDialog::getReplaceWarningText()
{
    return tr("A profile of this name exists – it will be replaced.");
}

QString PDFAppOcrSaveProfileDialog::getTooManyText()
{
    return tr("No more profiles can be saved. Delete a profile first.");
}

void PDFAppOcrSaveProfileDialog::onNameChanged()
{
    const QString name = getName();
    const bool isValid = PDFOCRSettingsStorage::isValidName(name);
    if (m_saveButton)
    {
        m_saveButton->setEnabled(isValid);
    }
    if (m_replaceWarning)
    {
        m_replaceWarning->setVisible(isValid && m_existingNames.contains(name));
    }
    if (m_error)
    {
        m_error->hide();
    }
    adjustSize();
}

void PDFAppOcrSaveProfileDialog::onSaveClicked()
{
    const QString name = getName();
    if (!m_saveButton || !m_saveButton->isEnabled() || !PDFOCRSettingsStorage::isValidName(name))
    {
        return;
    }

    // A new name of a full storage would be refused by the settings: said here, the dialog stays
    if (!m_existingNames.contains(name) && m_existingNames.size() >= PDFOCRSettingsStorage::MAXIMUM_NAMES)
    {
        if (m_error)
        {
            m_error->setText(getTooManyText());
            m_error->show();
        }
        adjustSize();
        return;
    }
    accept();
}

// -------------------------------------------------------------------------
// PDFAppOcrProfileField
// -------------------------------------------------------------------------

PDFAppOcrProfileField::PDFAppOcrProfileField(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrProfileField"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    const QString label = tr("Profile");
    layout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, this));

    m_box = new PDFAppOcrProfileBox(this);
    m_box->setObjectName(QStringLiteral("ocrProfileBox"));
    m_box->setAccessibleName(label);
    layout->addWidget(m_box);

    // The box is a child: a plain connection
    connect(m_box.data(), &PDFAppOcrProfileBox::popupRequested, this, &PDFAppOcrProfileField::onPopupRequested);

    if (workspace)
    {
        // The workspace and the session are outside of the subtree
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrProfileField::onWorkspaceChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrProfileField::onConfigurationChanged);
        }
    }
    updateText();
}

PDFAppOcrProfileField::~PDFAppOcrProfileField()
{

}

QString PDFAppOcrProfileField::getProfileText(const QString& name, bool isChanged)
{
    if (name.isEmpty())
    {
        return tr("No profile");
    }
    return isChanged ? tr("%1 (changed)").arg(name) : name;
}

QString PDFAppOcrProfileField::getProfileDescription(const PDFOCRLoadedProfile& profile, const QStringList& languageNames)
{
    if (profile.status == PDFOCRLoadedProfile::Status::EngineUnavailable)
    {
        return tr("Saved for another OCR engine, not part of this installation");
    }

    const PDFOCRConfiguration& configuration = profile.profile.configuration;
    QStringList parts;
    parts << (languageNames.isEmpty() ? configuration.languages.join(QStringLiteral(", ")) : languageNames.join(QStringLiteral(", ")));
    parts << PDFAppOcrProfileMenuHelper::getModelsText(configuration.profile);
    parts << tr("%1 DPI").arg(PDFAppLocale::formatNumber(qRound(configuration.dpi)));
    return parts.join(QStringLiteral(" · "));
}

PDFAppToolPanelPopup* PDFAppOcrProfileField::getPanel() const
{
    return m_panel && m_panel->isVisible() ? m_panel.data() : nullptr;
}

void PDFAppOcrProfileField::openPanel()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || !m_box)
    {
        return;
    }

    // A new panel each time (the profiles of the storage of this moment); the old one is retired
    if (m_panel)
    {
        QWidget* oldPanel = m_panel.data();
        m_panel = nullptr;
        oldPanel->hide();
        PDFDeferredDeletion::retire(oldPanel);
    }

    PDFAppToolPanelPopup* panel = new PDFAppToolPanelPopup(nullptr, PANEL_WIDTH, this);
    panel->setObjectName(QStringLiteral("ocrProfilePanel"));
    panel->setAccessibleName(tr("Profile"));
    m_panel = panel;

    const PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    const QString loadedName = sessionData ? sessionData->profileName : QString();
    const std::map<QString, QString> languageNames = PDFAppOcrProfileMenuHelper::getLanguageNames(workspace);

    // Bounded by the storage (PDFOCRSettingsStorage::MAXIMUM_NAMES), one read per profile
    const QStringList names = PDFAppOcrSettingsBinder::getProfileNames(workspace);
    if (!names.isEmpty())
    {
        panel->addGroupCaption(tr("SAVED PROFILES"));
    }
    for (const QString& name : names)
    {
        const PDFOCRLoadedProfile profile = PDFAppOcrSettingsBinder::loadProfile(workspace, name);
        QStringList languages;
        for (const QString& language : profile.profile.configuration.languages)
        {
            auto it = languageNames.find(language);
            languages << (it != languageNames.cend() ? it->second : language);
        }

        PDFTileRow* row = panel->addRow(name, getProfileDescription(profile, languages), QStringLiteral("bookmark"), PDFTileRow::Kind::MenuItem);
        row->setTitleKind(PDFTileRow::TextKind::Data);
        row->setObjectName(QStringLiteral("ocrProfile-") + name);
        row->setProperty(PDFAppOcrProfileMenuHelper::ROW_ACTION_PROPERTY, int(Action::Choose));
        row->setProperty(PDFAppOcrProfileMenuHelper::ROW_NAME_PROPERTY, name);
        row->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Exclusive);
        row->setChecked(name == loadedName);
        connect(row, &PDFTileRow::clicked, this, &PDFAppOcrProfileField::onRowClicked);
    }
    if (!names.isEmpty())
    {
        panel->addDividerRow();
    }

    PDFTileRow* saveRow = panel->addRow(tr("Save current as…"), tr("Languages, models, layout, image settings and user words"), QStringLiteral("save"), PDFTileRow::Kind::MenuItem);
    saveRow->setObjectName(QStringLiteral("ocrProfileSaveRow"));
    saveRow->setProperty(PDFAppOcrProfileMenuHelper::ROW_ACTION_PROPERTY, int(Action::Save));
    connect(saveRow, &PDFTileRow::clicked, this, &PDFAppOcrProfileField::onRowClicked);

    if (!loadedName.isEmpty())
    {
        PDFTileRow* deleteRow = panel->addRow(tr("Delete…"), tr("Asks before it removes the profile %1").arg(loadedName), QStringLiteral("trash"), PDFTileRow::Kind::MenuItem);
        deleteRow->setObjectName(QStringLiteral("ocrProfileDeleteRow"));
        deleteRow->setProperty(PDFAppOcrProfileMenuHelper::ROW_ACTION_PROPERTY, int(Action::Delete));
        deleteRow->setProperty(PDFAppOcrProfileMenuHelper::ROW_NAME_PROPERTY, loadedName);
        connect(deleteRow, &PDFTileRow::clicked, this, &PDFAppOcrProfileField::onRowClicked);
    }

    // Under the box, at its leading edge (the panel keeps itself inside of the screen)
    panel->setLayoutDirection(layoutDirection());
    panel->popup(m_box, m_box->mapToGlobal(QPoint(0, m_box->height())).y() + 4);
}

void PDFAppOcrProfileField::requestSave()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || m_dialog || !PDFAppOcrSettingsBinder::hasStorage(workspace))
    {
        return;
    }

    const PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    PDFAppOcrSaveProfileDialog* dialog = new PDFAppOcrSaveProfileDialog(sessionData ? sessionData->profileName : QString(), PDFAppOcrSettingsBinder::getProfileNames(workspace), window());

    // Parented to the window, the dialog belongs to the field: its end closes the dialog unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrProfileField::onSaveAnswered))
    {
        answer->setDeleteDialog(true);
    }
}

void PDFAppOcrProfileField::requestDelete()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    if (!sessionData || sessionData->profileName.isEmpty() || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || m_dialog)
    {
        return;
    }

    // Frame convert-ocr-profile-delete: the amber question, "Delete Profile" Secondary, "Keep Profile" Primary
    m_deletedName = sessionData->profileName;
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning,
                                                                        tr("Delete the profile “%1”?").arg(m_deletedName),
                                                                        tr("The saved profile is removed from this computer. The current settings of the tool stay as they are."),
                                                                        480, window());
    dialog->setObjectName(QStringLiteral("ocrDeleteProfileDialog"));
    QPushButton* deleteButton = dialog->addChoice(tr("Delete Profile"), PDFAppDocumentChoice::Discard, false, false, QStringLiteral("ocrProfileDeleteButton"));
    deleteButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    dialog->addChoice(tr("Keep Profile"), PDFAppDocumentChoice::Keep, true, false, QStringLiteral("ocrProfileKeepButton"));

    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppOcrProfileField::onDeleteAnswered);
}

void PDFAppOcrProfileField::requestProfile(const QString& name)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call: the configuration of the session changes, every control of the tab follows
    PDFAppOcrSettingsBinder::chooseProfile(workspace, name);
}

void PDFAppOcrProfileField::onPopupRequested()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        openPanel();
    }
}

void PDFAppOcrProfileField::onRowClicked()
{
    QObject* row = sender();
    if (!row || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The panel closes now; the work runs from the event loop (a dialog, or a change of every
    // control of the tab, never inside of the click of a row of the panel)
    m_pendingAction = Action(row->property(PDFAppOcrProfileMenuHelper::ROW_ACTION_PROPERTY).toInt());
    m_pendingName = row->property(PDFAppOcrProfileMenuHelper::ROW_NAME_PROPERTY).toString();
    if (m_panel)
    {
        m_panel->close();
    }

    if (!m_isActionQueued)
    {
        m_isActionQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrProfileField::onActionQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrProfileField::onActionQueued()
{
    m_isActionQueued = false;
    const Action action = m_pendingAction;
    const QString name = m_pendingName;
    m_pendingAction = Action::None;
    m_pendingName.clear();

    switch (action)
    {
        case Action::Choose:
            requestProfile(name);
            break;

        case Action::Save:
            requestSave();
            break;

        case Action::Delete:
            requestDelete();
            break;

        case Action::None:
            break;
    }
}

void PDFAppOcrProfileField::onSaveAnswered(int code)
{
    PDFAppOcrSaveProfileDialog* dialog = qobject_cast<PDFAppOcrSaveProfileDialog*>(m_dialog.data());
    const QString name = dialog ? dialog->getName() : QString();
    m_dialog = nullptr;

    if (code != QDialog::Accepted || name.isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call: the profile is stored and becomes the loaded one
    PDFAppOcrSettingsBinder::saveProfile(m_workspace.data(), name);
}

void PDFAppOcrProfileField::onDeleteAnswered(PDFAppDocumentChoice choice)
{
    const QString name = m_deletedName;
    m_deletedName.clear();
    m_dialog = nullptr;

    if (choice != PDFAppDocumentChoice::Discard || name.isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The settings of the tool stay; only the profile goes
    PDFAppOcrSettingsBinder::removeProfile(m_workspace.data(), name);
}

void PDFAppOcrProfileField::onWorkspaceChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateText();
    }
}

void PDFAppOcrProfileField::onConfigurationChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateText();
    }
}

void PDFAppOcrProfileField::updateText()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFAppOcrPanelSessionData* sessionData = PDFAppOcrSettingsBinder::getSessionData(workspace);
    const QString text = getProfileText(sessionData ? sessionData->profileName : QString(), PDFAppOcrSettingsBinder::isProfileChanged(workspace));
    if (m_box && m_box->itemText(0) != text)
    {
        m_box->setItemText(0, text);
    }
    setEnabled(PDFAppOcrSettingsBinder::hasStorage(workspace));
}

}   // namespace pdf

#include "moc_pdfappocrprofilemenu.cpp"
