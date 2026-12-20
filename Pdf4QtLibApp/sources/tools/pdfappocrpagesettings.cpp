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

#include "pdfappocrpagesettings.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappleaveflow.h"
#include "pdfapplocale.h"
#include "pdfappocrimagesection.h"
#include "pdfappocrlanguagesmenu.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrperspective.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfcomponentdelegates.h"
#include "pdfcomponentpainter.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrruntime.h"
#include "pdfocrsession.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QPushButton>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <map>

namespace pdf
{

/// Helpers of the page settings
class PDFAppOcrPageSettingsHelper
{
public:
    PDFAppOcrPageSettingsHelper() = delete;

    static constexpr const char* COMMAND_PROPERTY = "ocrPageSettingsCommand";
    static constexpr const char* PAGE_PROPERTY = "ocrPageSettingsPage";

    /// The search matches the name and the code, case insensitive
    static bool matches(const PDFOCRLanguageEntry& entry, const QString& text)
    {
        return entry.name.contains(text, Qt::CaseInsensitive) || entry.modelId.contains(text, Qt::CaseInsensitive);
    }

    /// A row of a field of the dialog: the label at the leading side, the control at the trailing side
    static QWidget* createFieldRow(const QString& label, QWidget* control, QWidget* parent)
    {
        QWidget* row = new QWidget(parent);
        QHBoxLayout* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(12);
        layout->addWidget(new PDFLabel(label, PDFThemeFonts::Role::Body, PDFThemeColors::TextPrimary, row), 1);
        control->setParent(row);
        control->setFixedWidth(PDFAppOcrPageSettingsDialog::FIELD_WIDTH);
        control->setAccessibleName(label);
        layout->addWidget(control, 0, Qt::AlignTrailing | Qt::AlignVCenter);
        return row;
    }

    /// The name of a language of an entry (its code without one)
    static QString getName(const PDFOCRLanguageEntry& entry)
    {
        return entry.name.isEmpty() ? entry.modelId : entry.name;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrPageSettingsTexts
// -------------------------------------------------------------------------

QString PDFAppOcrPageSettingsTexts::getPageSettingsItemText()
{
    return tr("Page settings…");
}

QString PDFAppOcrPageSettingsTexts::getPageSettingsItemDescription()
{
    return tr("Languages, layout, rotation and blank page");
}

QString PDFAppOcrPageSettingsTexts::getUseCommonItemText()
{
    return tr("Use common settings");
}

QString PDFAppOcrPageSettingsTexts::getUseCommonItemDescription()
{
    return tr("Removes the own settings of this page");
}

QString PDFAppOcrPageSettingsTexts::getNoOwnSettingsText(PDFInteger pageIndex)
{
    return tr("Page %1 has no own settings.").arg(PDFAppLocale::formatNumber(pageIndex + 1));
}

QString PDFAppOcrPageSettingsTexts::getDialogTitle(PDFInteger pageIndex)
{
    return tr("Page %1 settings").arg(PDFAppLocale::formatNumber(pageIndex + 1));
}

QString PDFAppOcrPageSettingsTexts::getDialogSubtitle()
{
    return tr("Languages, layout and rotation of this page can differ from the common settings.");
}

QString PDFAppOcrPageSettingsTexts::getLanguagesLabel()
{
    return tr("Languages");
}

QString PDFAppOcrPageSettingsTexts::getLayoutLabel()
{
    return tr("Layout");
}

QString PDFAppOcrPageSettingsTexts::getRotationLabel()
{
    return tr("Rotation");
}

QString PDFAppOcrPageSettingsTexts::getRecognizeIfBlankText()
{
    return tr("Recognize this page even if blank");
}

QString PDFAppOcrPageSettingsTexts::getCancelText()
{
    return tr("Cancel");
}

QString PDFAppOcrPageSettingsTexts::getUseCommonButtonText()
{
    return tr("Use Common Settings");
}

QString PDFAppOcrPageSettingsTexts::getSaveButtonText()
{
    return tr("Save Page Settings");
}

QString PDFAppOcrPageSettingsTexts::getCommonSettingsText(const QString& commonValue)
{
    return tr("Common settings (%1)").arg(commonValue);
}

QString PDFAppOcrPageSettingsTexts::getCommonLanguagesDescription()
{
    return tr("The languages checked in the toolbar");
}

QString PDFAppOcrPageSettingsTexts::getCommonLayoutDescription()
{
    return tr("As in Settings › Recognition");
}

QString PDFAppOcrPageSettingsTexts::getLastLanguageText()
{
    return tr("An own list keeps at least one language. Choose “Common settings” to use the languages of the toolbar.");
}

QString PDFAppOcrPageSettingsTexts::getClosedText(PDFInteger pageIndex, const QString& reason)
{
    return tr("Page %1 settings were closed without a change: %2").arg(PDFAppLocale::formatNumber(pageIndex + 1), reason);
}

QString PDFAppOcrPageSettingsTexts::getDocumentChangedText()
{
    return tr("The document has changed.");
}

QString PDFAppOcrPageSettingsTexts::getLayoutTitle(PDFOCRLayout layout)
{
    // The names of the list of the Settings tab (all twelve; bounded by them)
    for (const PDFAppOcrChoice& choice : PDFAppOcrRecognitionCard::getLayoutChoices(true))
    {
        if (choice.value == int(layout))
        {
            return choice.title;
        }
    }
    return PDFAppLocale::formatNumber(int(layout));
}

QString PDFAppOcrPageSettingsTexts::getRotationTitle(int rotation)
{
    for (const PDFAppOcrChoice& choice : PDFAppOcrImageBlock::getRotationChoices())
    {
        if (choice.value == rotation)
        {
            return choice.title;
        }
    }
    return tr("%1°").arg(PDFAppLocale::formatNumber(rotation));
}

QString PDFAppOcrPageSettingsTexts::getTagText(const QStringList& languageNames, const PDFOCRPageSettings& settings)
{
    // Frame 11, page 10: "German + English · 90°"
    QStringList parts;
    if (settings.languages)
    {
        parts << PDFAppOcrLanguagesPanel::getButtonText(languageNames);
    }
    if (settings.layout)
    {
        parts << getLayoutTitle(*settings.layout);
    }
    if (settings.rotation)
    {
        parts << tr("%1°").arg(PDFAppLocale::formatNumber(*settings.rotation));
    }
    if (settings.recognizeIfBlank)
    {
        parts << tr("even if blank");
    }
    return parts.join(QStringLiteral(" · "));
}

QString PDFAppOcrPageSettingsTexts::getDetailText(const QStringList& languageNames, const PDFOCRPageSettings& settings)
{
    // Frame 11: "own settings German + English, rotation 90°"
    QStringList parts;
    if (settings.languages)
    {
        parts << PDFAppOcrLanguagesPanel::getButtonText(languageNames);
    }
    if (settings.layout)
    {
        parts << tr("layout %1").arg(getLayoutTitle(*settings.layout));
    }
    if (settings.rotation)
    {
        parts << tr("rotation %1°").arg(PDFAppLocale::formatNumber(*settings.rotation));
    }
    if (settings.recognizeIfBlank)
    {
        parts << tr("recognized even if blank");
    }
    return parts.isEmpty() ? QString() : tr("own settings %1").arg(parts.join(QStringLiteral(", ")));
}

QString PDFAppOcrPageSettingsTexts::getStatusText(PDFInteger pageIndex, const QStringList& languageNames, const PDFOCRPageSettings& settings)
{
    const QString detail = getDetailText(languageNames, settings);
    return detail.isEmpty() ? QString() : tr("Page %1: %2").arg(PDFAppLocale::formatNumber(pageIndex + 1), detail);
}

QStringList PDFAppOcrPageSettingsTexts::getLanguageNames(const PDFAppOcrWorkspace* workspace, const QStringList& codes)
{
    // The names of the model list (a code the list does not know is its own name); bounded by the
    // catalog and the codes
    std::map<QString, QString> names;
    const PDFOCRRuntime* runtime = workspace && !workspace->isShutDown() ? workspace->getRuntime() : nullptr;
    if (runtime && !codes.isEmpty())
    {
        PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
        configuration.languages = codes;
        const PDFOCRLanguageListData listData = PDFOCRLanguageList::create(runtime->getModelManager(), configuration);
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            names[entry.modelId] = PDFAppOcrPageSettingsHelper::getName(entry);
        }
    }

    QStringList result;
    for (const QString& code : codes)
    {
        auto it = names.find(code);
        result << (it != names.end() ? it->second : code);
    }
    return result;
}

// -------------------------------------------------------------------------
// PDFAppOcrPageSettingsMenu
// -------------------------------------------------------------------------

PDFAppOcrPageSettingsMenu::~PDFAppOcrPageSettingsMenu() = default;

int PDFAppOcrPageSettingsMenu::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    PDFAppOcrPageSettingsPart* part = PDFAppOcrPageSettingsPart::get(workspace);
    return part ? part->populateMenu(menu, target) : 0;
}

// -------------------------------------------------------------------------
// PDFAppOcrPageSettingsPart
// -------------------------------------------------------------------------

PDFAppOcrPageSettingsPart::PDFAppOcrPageSettingsPart(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QString::fromLatin1(OBJECT_NAME));

    // The state is a child of the workspace, not of this part: a foreign sender
    m_state = workspace ? workspace->getState() : nullptr;
    if (PDFOCRDocumentState* state = m_state.data())
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrPageSettingsPart::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrPageSettingsPart::onWorkChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesInWorkChanged, this, &PDFAppOcrPageSettingsPart::onWorkChanged);
    }
}

PDFAppOcrPageSettingsPart::~PDFAppOcrPageSettingsPart()
{

}

PDFAppOcrPageSettingsPart* PDFAppOcrPageSettingsPart::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrPageSettingsPart* part = workspace->findChild<PDFAppOcrPageSettingsPart*>(QString::fromLatin1(OBJECT_NAME), Qt::FindDirectChildrenOnly);
    return part ? part : new PDFAppOcrPageSettingsPart(workspace);
}

void PDFAppOcrPageSettingsPart::registerPart()
{
    // Stage O4, package PAGESET: the two items of the page row menu, the section "Perspective correction"
    // of the segment Image and the corners of the perspective on the canvas
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::PageRow, std::make_shared<PDFAppOcrPageSettingsMenu>());
    PDFAppOcrPerspectiveCorners::registerContributions();
}

PDFOCRDocumentState* PDFAppOcrPageSettingsPart::getState() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? m_state.data() : nullptr;
}

PDFOCRPartOutcome PDFAppOcrPageSettingsPart::getDialogGuard(PDFInteger pageIndex) const
{
    return PDFOCRRegionEdits(getState()).getPageSettingsGuard(pageIndex);
}

PDFOCRPartOutcome PDFAppOcrPageSettingsPart::getUseCommonGuard(PDFInteger pageIndex) const
{
    const PDFOCRRegionEdits edits(getState());
    const PDFOCRPartOutcome guard = edits.getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }
    return edits.isPageExceptionOn(pageIndex) ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(PDFAppOcrPageSettingsTexts::getNoOwnSettingsText(pageIndex));
}

int PDFAppOcrPageSettingsPart::populateMenu(QMenu* menu, const PDFAppOcrMenuTarget& target)
{
    const PDFOCRDocumentState* state = getState();
    if (!menu || !state || PDFDeferredDeletion::isRetired(this) || target.pageIndex < 0 || target.pageIndex >= state->getPageCount())
    {
        return 0;
    }

    struct Item
    {
        Command command;
        QString iconName;
        QString objectName;
        QString text;
        QString description;
        PDFOCRPartOutcome guard;
    };

    // Frame 11: "Page settings…" (ocr-settings), "Use common settings" (settings)
    const Item items[] = { { Command::OpenDialog, QStringLiteral("ocr-settings"), QStringLiteral("ocrPageSettings"), PDFAppOcrPageSettingsTexts::getPageSettingsItemText(),
                             PDFAppOcrPageSettingsTexts::getPageSettingsItemDescription(), getDialogGuard(target.pageIndex) },
                           { Command::UseCommon, QStringLiteral("settings"), QStringLiteral("ocrPageUseCommonSettings"), PDFAppOcrPageSettingsTexts::getUseCommonItemText(),
                             PDFAppOcrPageSettingsTexts::getUseCommonItemDescription(), getUseCommonGuard(target.pageIndex) } };

    for (const Item& item : items)
    {
        QAction* action = new QAction(PDFThemeIcons::getIcon(item.iconName), item.text, menu);
        action->setObjectName(item.objectName);
        action->setProperty(PDFAppOcrPageSettingsHelper::COMMAND_PROPERTY, int(item.command));
        action->setProperty(PDFAppOcrPageSettingsHelper::PAGE_PROPERTY, qlonglong(target.pageIndex));

        // The second line of the frame as the tooltip; a disabled item has the reason instead
        const bool isEnabled = item.guard.isDone();
        const QString toolTip = isEnabled ? item.description : item.guard.reason;
        action->setEnabled(isEnabled);
        action->setToolTip(toolTip);
        action->setStatusTip(toolTip);
        menu->addAction(action);

        // The menu belongs to the workspace: its action is a foreign sender; its slot queues the work
        PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrPageSettingsPart::onMenuActionTriggered);
    }
    menu->setToolTipsVisible(true);
    return 2;
}

void PDFAppOcrPageSettingsPart::onMenuActionTriggered()
{
    // Qt reads the menu after QAction::triggered: the work runs from the event loop
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const QMenu* menu = qobject_cast<const QMenu*>(action->parent());
    m_pendingCommand = Command(action->property(PDFAppOcrPageSettingsHelper::COMMAND_PROPERTY).toInt());
    m_pendingPage = PDFInteger(action->property(PDFAppOcrPageSettingsHelper::PAGE_PROPERTY).toLongLong());
    m_pendingParent = menu ? menu->parentWidget() : nullptr;
    if (!m_isCommandQueued)
    {
        m_isCommandQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrPageSettingsPart::onCommandQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrPageSettingsPart::onCommandQueued()
{
    m_isCommandQueued = false;
    const Command command = m_pendingCommand;
    const PDFInteger pageIndex = m_pendingPage;
    QWidget* parent = m_pendingParent.data();
    m_pendingCommand = Command::None;
    m_pendingPage = -1;
    m_pendingParent = nullptr;
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last calls
    switch (command)
    {
        case Command::OpenDialog:
            openDialog(pageIndex, parent);
            break;

        case Command::UseCommon:
            useCommonSettings(pageIndex);
            break;

        case Command::None:
            break;
    }
}

PDFOCRPartOutcome PDFAppOcrPageSettingsPart::openDialog(PDFInteger pageIndex, QWidget* dialogParent)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!getState() || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    const PDFOCRPartOutcome guard = getDialogGuard(pageIndex);
    if (!guard.isDone())
    {
        showMessage(guard.reason);
        return guard;
    }

    // One dialog at a time; parented to the window, it belongs to this part (its end closes it unanswered)
    if (PDFAppOcrPageSettingsDialog* oldDialog = m_dialog.data())
    {
        m_dialog = nullptr;
        m_answer = nullptr;
        m_dialogPage = -1;
        PDFDeferredDeletion::retire(oldDialog);
    }

    PDFAppOcrPageSettingsDialog* dialog = new PDFAppOcrPageSettingsDialog(workspace, pageIndex, dialogParent ? dialogParent->window() : nullptr);
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    m_dialogPage = pageIndex;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrPageSettingsPart::onDialogAnswered))
    {
        answer->setDeleteDialog(true);
        m_answer = answer;
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFAppOcrPageSettingsPart::useCommonSettings(PDFInteger pageIndex)
{
    PDFOCRDocumentState* state = getState();
    if (!state || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }

    const PDFOCRPartOutcome guard = getUseCommonGuard(pageIndex);
    if (!guard.isDone())
    {
        showMessage(guard.reason);
        return guard;
    }

    // Every own value goes, the corners of the perspective stay (the contract); the session emits
    QPointer<PDFAppOcrPageSettingsPart> self(this);
    const PDFOCRPartOutcome outcome = PDFOCRRegionEdits(state).clearPageSettings(pageIndex);
    if (self && !outcome.isDone())
    {
        showMessage(outcome.reason);
    }
    return outcome;
}

PDFAppOcrPageSettingsDialog* PDFAppOcrPageSettingsPart::getDialog() const
{
    return m_dialog.data();
}

void PDFAppOcrPageSettingsPart::onDialogAnswered(int code)
{
    // Only the answer of the open dialog counts (a replaced or closed dialog answers Rejected later)
    if (!sender() || sender() != m_answer.data())
    {
        return;
    }

    // The answer comes from QDialog::done of the dialog (alive, deleted later)
    m_answer = nullptr;
    const PDFAppOcrPageSettingsDialog* dialog = m_dialog.data();
    const PDFInteger pageIndex = m_dialogPage;
    const PDFOCRPageSettings settings = dialog ? dialog->getSettings() : PDFOCRPageSettings();
    m_dialog = nullptr;
    m_dialogPage = -1;

    PDFOCRDocumentState* state = getState();
    if (!dialog || pageIndex < 0 || !state || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The guard is asked again by the write (the state may have changed since the check of the dialog)
    PDFOCRPartOutcome outcome = PDFOCRPartOutcome::done();
    QPointer<PDFAppOcrPageSettingsPart> self(this);
    if (code == QDialog::Accepted)
    {
        outcome = PDFOCRRegionEdits(state).setPageSettings(pageIndex, settings);
    }
    else if (code == PDFAppOcrPageSettingsDialog::USE_COMMON_CODE)
    {
        outcome = PDFOCRRegionEdits(state).clearPageSettings(pageIndex);
    }

    if (self && !outcome.isDone())
    {
        showMessage(outcome.reason);
    }
}

void PDFAppOcrPageSettingsPart::onRevisionChanged()
{
    // A new revision: the open dialog is closed without a write
    if (m_dialog && !PDFDeferredDeletion::isRetired(this))
    {
        closeDialog(PDFAppOcrPageSettingsTexts::getDocumentChangedText());
    }
}

void PDFAppOcrPageSettingsPart::onWorkChanged()
{
    // The page of the open dialog cannot be changed any more (work on it, the writing, a stop): the
    // dialog is closed without a write
    if (!m_dialog || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFOCRPartOutcome guard = getDialogGuard(m_dialogPage);
    if (!guard.isDone())
    {
        closeDialog(guard.reason);
    }
}

void PDFAppOcrPageSettingsPart::closeDialog(const QString& reason)
{
    PDFAppOcrPageSettingsDialog* dialog = m_dialog.data();
    const PDFInteger pageIndex = m_dialogPage;
    m_dialog = nullptr;
    m_answer = nullptr;
    m_dialogPage = -1;
    if (!dialog)
    {
        return;
    }

    // Its answer (Rejected) reaches nobody: the page is forgotten first; the last call tells why
    PDFDeferredDeletion::retire(dialog);
    showMessage(PDFAppOcrPageSettingsTexts::getClosedText(pageIndex, reason));
}

void PDFAppOcrPageSettingsPart::showMessage(const QString& text)
{
    m_lastMessage = text;
    if (text.isEmpty())
    {
        return;
    }

    // As the commands of the page tell it: a transient message of the host of the tool (the last call)
    if (PDFAppToolHost* host = PDFAppOcrPageCommands::getHost(m_workspace.data()))
    {
        host->showTransientMessage(text);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrPageSettingsDialog
// -------------------------------------------------------------------------

PDFAppOcrPageSettingsDialog::PDFAppOcrPageSettingsDialog(PDFAppOcrWorkspace* workspace, PDFInteger pageIndex, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, PDFAppOcrPageSettingsTexts::getDialogTitle(pageIndex), PDFAppOcrPageSettingsTexts::getDialogSubtitle(), WIDTH, parent),
    m_workspace(workspace),
    m_pageIndex(pageIndex)
{
    setObjectName(QStringLiteral("ocrPageSettingsDialog"));

    // The values of the page and the common values of now
    PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    const PDFOCRPageSettings settings = PDFOCRRegionEdits(state).getPageSettings(pageIndex);
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    m_commonLayout = configuration.layout;
    m_commonRotation = configuration.preprocessing.rotation;
    m_languages = settings.languages;
    m_layoutValue = settings.layout ? int(*settings.layout) : COMMON_VALUE;
    m_isAllLayoutsShown = settings.layout && !PDFAppOcrRecognitionCard::isBasicLayout(*settings.layout);

    QWidget* fields = new QWidget(this);
    QVBoxLayout* fieldsLayout = new QVBoxLayout(fields);
    fieldsLayout->setContentsMargins(0, 0, 0, 0);
    fieldsLayout->setSpacing(12);

    // Languages (the list is the panel of the dialog)
    PDFAppOcrPageLanguagesBox* languagesBox = new PDFAppOcrPageLanguagesBox(this, fields);
    m_languagesBox = languagesBox;
    fieldsLayout->addWidget(PDFAppOcrPageSettingsHelper::createFieldRow(PDFAppOcrPageSettingsTexts::getLanguagesLabel(), languagesBox, fields));

    // Layout: "Common settings (…)", the five layouts or the twelve, "Show all layouts"
    m_layoutBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrPageLayout"), LAYOUT_LIST_WIDTH, fields);
    m_layoutBox->setChoices(getLayoutChoices(m_commonLayout, m_isAllLayoutsShown));
    m_layoutBox->setToggle(PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS, m_isAllLayoutsShown);
    m_layoutBox->setValue(m_layoutValue);
    fieldsLayout->addWidget(PDFAppOcrPageSettingsHelper::createFieldRow(PDFAppOcrPageSettingsTexts::getLayoutLabel(), m_layoutBox, fields));

    // Rotation: "Common settings (…)" and the four rotations
    m_rotationBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrPageRotation"), ROTATION_LIST_WIDTH, fields);
    m_rotationBox->setChoices(getRotationChoices(m_commonRotation));
    m_rotationBox->setValue(settings.rotation ? *settings.rotation : COMMON_VALUE);
    fieldsLayout->addWidget(PDFAppOcrPageSettingsHelper::createFieldRow(PDFAppOcrPageSettingsTexts::getRotationLabel(), m_rotationBox, fields));

    m_blankCheckBox = new QCheckBox(PDFAppOcrPageSettingsTexts::getRecognizeIfBlankText(), fields);
    m_blankCheckBox->setObjectName(QStringLiteral("ocrPageRecognizeIfBlank"));
    m_blankCheckBox->setChecked(settings.recognizeIfBlank);
    fieldsLayout->addWidget(m_blankCheckBox);

    PDFAppParagraph* errorText = nullptr;
    m_errorRow = createErrorRow(fields, &errorText);
    m_errorText = errorText;
    m_errorRow->setObjectName(QStringLiteral("ocrPageSettingsError"));
    fieldsLayout->addWidget(m_errorRow);
    addContent(fields);

    // Frame 12: Cancel and Use Common Settings at the leading side, Save Page Settings at the trailing side
    m_cancelButton = addActionButton(PDFAppOcrPageSettingsTexts::getCancelText(), false, true);
    m_cancelButton->setObjectName(QStringLiteral("ocrPageSettingsCancel"));
    m_useCommonButton = addActionButton(PDFAppOcrPageSettingsTexts::getUseCommonButtonText(), false, true);
    m_useCommonButton->setObjectName(QStringLiteral("ocrPageSettingsUseCommon"));
    m_saveButton = addActionButton(PDFAppOcrPageSettingsTexts::getSaveButtonText(), true, false);
    m_saveButton->setObjectName(QStringLiteral("ocrPageSettingsSave"));
    m_saveButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("check")));

    // Children: plain connections
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrPageSettingsDialog::reject);
    connect(m_useCommonButton.data(), &QPushButton::clicked, this, &PDFAppOcrPageSettingsDialog::onUseCommonClicked);
    connect(m_saveButton.data(), &QPushButton::clicked, this, &PDFAppOcrPageSettingsDialog::onSaveClicked);
    connect(m_layoutBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrPageSettingsDialog::onLayoutChosen);

    // C-14: the names of the languages come with the model list of the runtime (its first refresh may end after the
    // dialog opened); the runtime is a foreign sender
    if (PDFOCRRuntime* runtime = workspace && !workspace->isShutDown() ? workspace->getRuntime() : nullptr)
    {
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppOcrPageSettingsDialog::updateLanguagesText);
    }

    updateLanguagesText();
    setError(QString());
}

PDFAppOcrPageSettingsDialog::~PDFAppOcrPageSettingsDialog()
{

}

PDFAppOcrWorkspace* PDFAppOcrPageSettingsDialog::getWorkspace() const
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() ? workspace : nullptr;
}

std::vector<PDFAppOcrChoice> PDFAppOcrPageSettingsDialog::getLayoutChoices(PDFOCRLayout commonLayout, bool isAll)
{
    // Frame 13: "Common settings (Automatic)" / "As in Settings › Recognition", then the list of frames 15 / 16
    std::vector<PDFAppOcrChoice> choices;
    choices.push_back(PDFAppOcrChoice{ COMMON_VALUE, PDFAppOcrPageSettingsTexts::getCommonSettingsText(PDFAppOcrPageSettingsTexts::getLayoutTitle(commonLayout)),
                                       PDFAppOcrPageSettingsTexts::getCommonLayoutDescription(), QStringLiteral("settings"), QString() });
    choices.push_back(PDFAppOcrChoice::createDivider());
    const std::vector<PDFAppOcrChoice> layouts = PDFAppOcrRecognitionCard::getLayoutChoices(isAll);
    choices.insert(choices.end(), layouts.cbegin(), layouts.cend());
    return choices;
}

std::vector<PDFAppOcrChoice> PDFAppOcrPageSettingsDialog::getRotationChoices(int commonRotation)
{
    // Frame 13: "Common settings (No rotation)", then the four rotations of the Settings tab
    std::vector<PDFAppOcrChoice> choices;
    choices.push_back(PDFAppOcrChoice{ COMMON_VALUE, PDFAppOcrPageSettingsTexts::getCommonSettingsText(PDFAppOcrPageSettingsTexts::getRotationTitle(commonRotation)),
                                       QString(), QStringLiteral("settings"), QString() });
    choices.push_back(PDFAppOcrChoice::createDivider());
    const std::vector<PDFAppOcrChoice> rotations = PDFAppOcrImageBlock::getRotationChoices();
    choices.insert(choices.end(), rotations.cbegin(), rotations.cend());
    return choices;
}

PDFOCRPageSettings PDFAppOcrPageSettingsDialog::getSettings() const
{
    PDFOCRPageSettings settings;
    settings.languages = m_languages;
    if (m_layoutValue != COMMON_VALUE)
    {
        settings.layout = PDFOCRLayout(m_layoutValue);
    }
    const int rotation = m_rotationBox ? m_rotationBox->getValue(COMMON_VALUE) : COMMON_VALUE;
    if (rotation != COMMON_VALUE)
    {
        settings.rotation = rotation;
    }
    settings.recognizeIfBlank = m_blankCheckBox && m_blankCheckBox->isChecked();
    return settings;
}

void PDFAppOcrPageSettingsDialog::setLanguages(const std::optional<QStringList>& languages)
{
    m_languages = languages;
    updateLanguagesText();
    setError(QString());
}

QStringList PDFAppOcrPageSettingsDialog::getCommonLanguages() const
{
    return PDFAppOcrSettingsBinder::getConfiguration(getWorkspace()).languages;
}

PDFAppOcrPageLanguagesPanel* PDFAppOcrPageSettingsDialog::getLanguagesPanel() const
{
    const PDFAppOcrPageLanguagesBox* box = qobject_cast<const PDFAppOcrPageLanguagesBox*>(m_languagesBox.data());
    return box ? box->getPanel() : nullptr;
}

QString PDFAppOcrPageSettingsDialog::getErrorText() const
{
    return m_errorRow && !m_errorRow->isHidden() && m_errorText ? m_errorText->text() : QString();
}

void PDFAppOcrPageSettingsDialog::setError(const QString& error)
{
    if (m_errorText)
    {
        m_errorText->setText(error);
    }
    if (m_errorRow)
    {
        m_errorRow->setVisible(!error.isEmpty());
    }
}

void PDFAppOcrPageSettingsDialog::updateLanguagesText()
{
    // "German + English", or "Common settings (Czech + English)"
    PDFAppOcrPageLanguagesBox* box = qobject_cast<PDFAppOcrPageLanguagesBox*>(m_languagesBox.data());
    if (!box)
    {
        return;
    }

    const QString text = PDFAppOcrPageLanguagesBox::getValueText(this);
    box->setValueText(text);
    box->setToolTip(text);
}

bool PDFAppOcrPageSettingsDialog::checkBeforeAnswer(const PDFOCRPageSettings* settings)
{
    PDFAppOcrWorkspace* workspace = getWorkspace();
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    if (!state)
    {
        setError(PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, m_pageIndex));
        return false;
    }

    const PDFOCRPartOutcome guard = PDFOCRRegionEdits(state).getPageSettingsGuard(m_pageIndex);
    if (!guard.isDone())
    {
        setError(guard.reason);
        return false;
    }

    if (settings)
    {
        const PDFOCRPartOutcome check = PDFOCRRegionEdits::checkPageSettings(*settings);
        if (!check.isDone())
        {
            setError(check.reason);
            return false;
        }
    }

    setError(QString());
    return true;
}

void PDFAppOcrPageSettingsDialog::onSaveClicked()
{
    const PDFOCRPageSettings settings = getSettings();
    if (checkBeforeAnswer(&settings))
    {
        // The last call: the answer goes to the part, which writes
        accept();
    }
}

void PDFAppOcrPageSettingsDialog::onUseCommonClicked()
{
    if (checkBeforeAnswer(nullptr))
    {
        done(USE_COMMON_CODE);
    }
}

void PDFAppOcrPageSettingsDialog::onLayoutChosen(int value)
{
    if (value == PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS)
    {
        // The switch of the list: the chosen value stays, the list is filled again from the event loop
        // (not inside of the emission of the combo box) and opened again (frame convert-ocr-menus-layout-all)
        m_layoutBox->setValue(m_layoutValue);
        if (!m_isLayoutToggleQueued)
        {
            m_isLayoutToggleQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppOcrPageSettingsDialog::onLayoutToggleQueued, Qt::QueuedConnection);
        }
        return;
    }

    m_layoutValue = value;
    setError(QString());
}

void PDFAppOcrPageSettingsDialog::onLayoutToggleQueued()
{
    m_isLayoutToggleQueued = false;
    if (PDFDeferredDeletion::isRetired(this) || !m_layoutBox)
    {
        return;
    }

    // A layout of the twelve is chosen: the five alone could not show it
    if (m_isAllLayoutsShown && m_layoutValue != COMMON_VALUE && !PDFAppOcrRecognitionCard::isBasicLayout(PDFOCRLayout(m_layoutValue)))
    {
        return;
    }

    m_isAllLayoutsShown = !m_isAllLayoutsShown;
    updateLayoutChoices();
    if (m_layoutBox->isVisible())
    {
        m_layoutBox->showPopup();
    }
}

void PDFAppOcrPageSettingsDialog::updateLayoutChoices()
{
    if (!m_layoutBox)
    {
        return;
    }

    const std::vector<PDFAppOcrChoice> choices = getLayoutChoices(m_commonLayout, m_isAllLayoutsShown);
    if (m_layoutBox->count() != int(choices.size()))
    {
        m_layoutBox->setChoices(choices);
    }
    m_layoutBox->setToggle(PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS, m_isAllLayoutsShown);
    m_layoutBox->setValue(m_layoutValue);
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguagesOwner, PDFAppOcrPageLanguagesBox
// -------------------------------------------------------------------------

PDFAppOcrLanguagesOwner::~PDFAppOcrLanguagesOwner() = default;

PDFAppOcrPageLanguagesBox::PDFAppOcrPageLanguagesBox(PDFAppOcrLanguagesOwner* owner, QWidget* parent) :
    BaseClass(parent),
    m_owner(owner),
    m_ownerObject(owner ? owner->getLanguagesObject() : nullptr)
{
    setObjectName(QStringLiteral("ocrPageLanguages"));
    addItem(QString());
}

PDFAppOcrPageLanguagesBox::~PDFAppOcrPageLanguagesBox()
{

}

PDFAppOcrLanguagesOwner* PDFAppOcrPageLanguagesBox::getOwner() const
{
    return m_ownerObject && !PDFDeferredDeletion::isRetired(m_ownerObject.data()) ? m_owner : nullptr;
}

void PDFAppOcrPageLanguagesBox::setValueText(const QString& text)
{
    setItemText(0, text);
}

QString PDFAppOcrPageLanguagesBox::getValueText(const PDFAppOcrLanguagesOwner* owner)
{
    // "German + English", or "Common settings (Czech + English)"
    if (!owner)
    {
        return QString();
    }

    const PDFAppOcrWorkspace* workspace = owner->getLanguagesWorkspace();
    const std::optional<QStringList>& languages = owner->getOwnLanguages();
    return languages ? PDFAppOcrLanguagesPanel::getButtonText(PDFAppOcrPageSettingsTexts::getLanguageNames(workspace, *languages))
                     : PDFAppOcrPageSettingsTexts::getCommonSettingsText(PDFAppOcrLanguagesPanel::getButtonText(PDFAppOcrPageSettingsTexts::getLanguageNames(workspace, owner->getCommonLanguageCodes())));
}

PDFAppOcrPageLanguagesPanel* PDFAppOcrPageLanguagesBox::getPanel() const
{
    return m_panel.data();
}

void PDFAppOcrPageLanguagesBox::showPopup()
{
    // The list of the select is the languages panel of the owner (not the list of the combo box): a child of the
    // select (closed with the dialog), opened under the select
    PDFAppOcrLanguagesOwner* owner = getOwner();
    if (!owner || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (!m_panel)
    {
        m_panel = new PDFAppOcrPageLanguagesPanel(owner, this);
    }
    const QPoint bottom = mapToGlobal(QPoint(0, height()));
    m_panel->popup(this, bottom.y() + 4);
}

// -------------------------------------------------------------------------
// PDFAppOcrPageLanguagesPanel
// -------------------------------------------------------------------------

PDFAppOcrPageLanguagesPanel::PDFAppOcrPageLanguagesPanel(PDFAppOcrLanguagesOwner* owner, QWidget* parent) :
    BaseClass(nullptr, PANEL_WIDTH, parent),
    m_owner(owner),
    m_ownerObject(owner ? owner->getLanguagesObject() : nullptr)
{
    setObjectName(QStringLiteral("ocrPageLanguagesPanel"));
    setAccessibleName(PDFAppOcrPageSettingsTexts::getLanguagesLabel());

    // Frame 13: the row "Common settings (…)", a divider, the search, the list, the hint
    m_commonRow = BaseClass::addRow(QString(),PDFAppOcrPageSettingsTexts::getCommonLanguagesDescription(), QStringLiteral("settings"), PDFTileRow::Kind::MenuItem);
    m_commonRow->setObjectName(QStringLiteral("ocrPageLanguagesCommon"));
    m_commonRow->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Toggle);
    addGroupDivider();

    QVBoxLayout* layout = getContentLayout();
    m_search = new PDFLineEdit(this);
    m_search->setObjectName(QStringLiteral("ocrPageLanguageSearch"));
    m_search->setClearButtonEnabled(true);
    m_search->setAccessibleName(tr("Search languages"));
    layout->addWidget(m_search);

    m_model = new QStandardItemModel(this);
    m_list = new PDFListView(this);
    m_list->setObjectName(QStringLiteral("ocrPageLanguageList"));
    PDFTileRowDelegate* delegate = new PDFTileRowDelegate(m_list);
    delegate->setKind(PDFTileRowDelegate::Kind::MenuItem);
    m_list->setItemDelegate(delegate);
    m_list->setModel(m_model);
    m_list->setFixedHeight(LIST_HEIGHT);
    m_list->setAccessibleName(PDFAppOcrPageSettingsTexts::getLanguagesLabel());
    layout->addWidget(m_list);

    m_hint = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_hint->setObjectName(QStringLiteral("ocrPageLanguageHint"));
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    m_hint->hide();
    layout->addWidget(m_hint);

    // The children: plain connections; a choice of the list reacts from the event loop
    m_relay = new PDFAppItemViewSignalRelay(m_list, this);
    connect(m_relay.data(), &PDFAppItemViewSignalRelay::clicked, this, &PDFAppOcrPageLanguagesPanel::onRowChosen);
    connect(m_relay.data(), &PDFAppItemViewSignalRelay::activated, this, &PDFAppOcrPageLanguagesPanel::onRowChosen);
    connect(m_search.data(), &QLineEdit::textChanged, this, &PDFAppOcrPageLanguagesPanel::onSearchChanged);
    connect(m_commonRow.data(), &PDFTileRow::clicked, this, &PDFAppOcrPageLanguagesPanel::onCommonClicked);
    m_search->installEventFilter(this);
    m_list->installEventFilter(this);

    // C-14: the names come with the model list of the runtime (its first refresh may end while the panel is open); the
    // runtime is a foreign sender. Its signal comes from the end of a scan in the event loop, never from inside a walk
    // of these rows (as for the panel of the toolbar, PDFAppOcrLanguagesPanel)
    const PDFAppOcrLanguagesOwner* languagesOwner = getOwner();
    const PDFAppOcrWorkspace* workspace = languagesOwner ? languagesOwner->getLanguagesWorkspace() : nullptr;
    if (PDFOCRRuntime* runtime = workspace && !workspace->isShutDown() ? workspace->getRuntime() : nullptr)
    {
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppOcrPageLanguagesPanel::onModelsRefreshed);
    }

    refresh();
}

PDFAppOcrPageLanguagesPanel::~PDFAppOcrPageLanguagesPanel()
{
    qDeleteAll(m_newRows);
}

QStringList PDFAppOcrPageLanguagesPanel::getRowIds() const
{
    QStringList ids;
    for (int row = 0; m_model && row < m_model->rowCount(); ++row)
    {
        const QString id = m_model->item(row)->data(MODEL_ID_ROLE).toString();
        if (!id.isEmpty())
        {
            ids << id;
        }
    }
    return ids;
}

QModelIndex PDFAppOcrPageLanguagesPanel::findRow(const QString& modelId) const
{
    for (int row = 0; m_model && row < m_model->rowCount(); ++row)
    {
        if (m_model->item(row)->data(MODEL_ID_ROLE).toString() == modelId)
        {
            return m_model->index(row, 0);
        }
    }
    return QModelIndex();
}

PDFAppOcrLanguagesOwner* PDFAppOcrPageLanguagesPanel::getOwner() const
{
    return m_ownerObject && !PDFDeferredDeletion::isRetired(m_ownerObject.data()) ? m_owner : nullptr;
}

std::vector<PDFOCRLanguageEntry> PDFAppOcrPageLanguagesPanel::createEntries(PDFOCRModelProfile* profile) const
{
    const PDFAppOcrLanguagesOwner* owner = getOwner();
    const PDFAppOcrWorkspace* workspace = owner ? owner->getLanguagesWorkspace() : nullptr;
    const QStringList checked = owner ? owner->getOwnLanguages().value_or(QStringList()) : QStringList();
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    *profile = configuration.profile;
    configuration.languages = checked;

    PDFOCRLanguageListData listData;
    if (const PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr)
    {
        listData = PDFOCRLanguageList::create(runtime->getModelManager(), configuration);
    }

    // The checked languages in their order, each once (a code the list does not know is its own
    // entry), then the others in the order of the list. Bounded by the catalog and the own list.
    std::map<QString, PDFOCRLanguageEntry> entries;
    if (listData.outcome.isDone())
    {
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            entries[entry.modelId] = entry;
        }
    }

    std::vector<PDFOCRLanguageEntry> result;
    for (const QString& language : checked)
    {
        auto it = entries.find(language);
        PDFOCRLanguageEntry entry;
        if (it != entries.end())
        {
            entry = it->second;
            entries.erase(it);
        }
        else
        {
            entry.modelId = language;
            entry.name = language;
            entry.isInstalled = !listData.outcome.isDone();
        }
        entry.isSelected = true;
        result.push_back(entry);
    }
    if (listData.outcome.isDone())
    {
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            if (entries.count(entry.modelId))
            {
                PDFOCRLanguageEntry other = entry;
                other.isSelected = false;
                result.push_back(other);
            }
        }
    }
    return result;
}

void PDFAppOcrPageLanguagesPanel::addCaption(const QString& text)
{
    QStandardItem* item = new QStandardItem(text);
    item->setData(int(PDFComponentPainter::TileRowKind::Caption), PDFComponentRoles::TileRowKindRole);
    item->setFlags(Qt::NoItemFlags);
    m_newRows.push_back(item);
}

void PDFAppOcrPageLanguagesPanel::addRow(const PDFOCRLanguageEntry& entry, PDFOCRModelProfile profile, bool isChecked)
{
    QStandardItem* item = new QStandardItem(PDFAppOcrPageSettingsHelper::getName(entry));
    item->setData(entry.modelId, MODEL_ID_ROLE);
    item->setData(PDFAppOcrLanguagesPanel::getRowDescription(entry, profile), PDFComponentRoles::SubtitleRole);
    item->setData(QStringLiteral("languages"), PDFComponentRoles::IconNameRole);
    item->setData(isChecked ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    if (isChecked)
    {
        item->setData(tr("Alt+Up and Alt+Down change the order"), Qt::ToolTipRole);
    }

    // A language that is not installed cannot be checked: a model is never downloaded here
    Qt::ItemFlags flags = Qt::ItemIsSelectable;
    if (entry.isInstalled || entry.isSelected)
    {
        flags |= Qt::ItemIsEnabled;
    }
    item->setFlags(flags);
    item->setEditable(false);
    m_newRows.push_back(item);
}

void PDFAppOcrPageLanguagesPanel::rebuildRows()
{
    if (!m_model || !m_list)
    {
        return;
    }

    const QString currentId = m_list->currentIndex().data(MODEL_ID_ROLE).toString();
    PDFOCRModelProfile profile = PDFOCRModelProfile::Fast;
    const std::vector<PDFOCRLanguageEntry> entries = createEntries(&profile);
    const QString search = m_search ? m_search->text().trimmed() : QString();
    const int total = int(entries.size());

    qDeleteAll(m_newRows);
    m_newRows.clear();
    if (!search.isEmpty())
    {
        int count = 0;
        for (const PDFOCRLanguageEntry& entry : entries)
        {
            count += PDFAppOcrPageSettingsHelper::matches(entry, search) ? 1 : 0;
        }
        addCaption(tr("MATCHING LANGUAGES · %1 of %2").arg(PDFAppLocale::formatNumber(count), PDFAppLocale::formatNumber(total)));
        for (const PDFOCRLanguageEntry& entry : entries)
        {
            if (PDFAppOcrPageSettingsHelper::matches(entry, search))
            {
                addRow(entry, profile, entry.isSelected);
            }
        }
    }
    else
    {
        // Frame 13: checked (in their order), installed, available
        int checked = 0;
        int installed = 0;
        int available = 0;
        for (const PDFOCRLanguageEntry& entry : entries)
        {
            checked += entry.isSelected ? 1 : 0;
            installed += !entry.isSelected && entry.isInstalled ? 1 : 0;
            available += !entry.isSelected && !entry.isInstalled ? 1 : 0;
        }

        if (checked > 0)
        {
            addCaption(tr("CHECKED · IN ORDER OF IMPORTANCE"));
            for (const PDFOCRLanguageEntry& entry : entries)
            {
                if (entry.isSelected)
                {
                    addRow(entry, profile, true);
                }
            }
        }
        if (installed > 0)
        {
            addCaption(tr("INSTALLED"));
            for (const PDFOCRLanguageEntry& entry : entries)
            {
                if (!entry.isSelected && entry.isInstalled)
                {
                    addRow(entry, profile, false);
                }
            }
        }
        if (available > 0)
        {
            addCaption(tr("AVAILABLE TO DOWNLOAD"));
            for (const PDFOCRLanguageEntry& entry : entries)
            {
                if (!entry.isSelected && !entry.isInstalled)
                {
                    addRow(entry, profile, false);
                }
            }
        }
    }

    m_model->clear();
    for (QStandardItem* item : m_newRows)
    {
        m_model->appendRow(item);
    }
    m_newRows.clear();

    if (m_search)
    {
        m_search->setPlaceholderText(tr("Search %Ln languages…", nullptr, total));
    }

    // The current row stays on its language
    const QModelIndex current = findRow(currentId);
    if (current.isValid())
    {
        m_list->setCurrentIndex(current);
    }

    setHint(m_refusal);
}

void PDFAppOcrPageLanguagesPanel::setHint(const QString& text)
{
    if (m_hint)
    {
        m_hint->setText(text);
        m_hint->setVisible(!text.isEmpty());
    }
}

void PDFAppOcrPageLanguagesPanel::refresh()
{
    const PDFAppOcrLanguagesOwner* owner = getOwner();
    if (PDFTileRow* row = m_commonRow.data(); row && owner)
    {
        const QStringList names = PDFAppOcrPageSettingsTexts::getLanguageNames(owner->getLanguagesWorkspace(), owner->getCommonLanguageCodes());
        row->setTitle(PDFAppOcrPageSettingsTexts::getCommonSettingsText(PDFAppOcrLanguagesPanel::getButtonText(names)));
        row->setChecked(!owner->getOwnLanguages().has_value());
    }
    rebuildRows();
}

bool PDFAppOcrPageLanguagesPanel::toggleLanguage(const QString& modelId)
{
    PDFAppOcrLanguagesOwner* dialog = getOwner();
    const QModelIndex index = findRow(modelId);
    if (!dialog || modelId.isEmpty() || !index.isValid() || !index.flags().testFlag(Qt::ItemIsEnabled))
    {
        return false;
    }

    QStringList languages = dialog->getOwnLanguages().value_or(QStringList());
    if (languages.contains(modelId))
    {
        languages.removeAll(modelId);
    }
    else
    {
        languages << modelId;
    }

    // An own list keeps one language; its bounds are the contract's (checkPageSettings)
    PDFOCRPageSettings candidate;
    candidate.languages = languages;
    const PDFOCRPartOutcome check = languages.isEmpty() ? PDFOCRPartOutcome::refused(PDFAppOcrPageSettingsTexts::getLastLanguageText())
                                                        : PDFOCRRegionEdits::checkPageSettings(candidate);
    if (!check.isDone())
    {
        m_refusal = check.reason;
        rebuildRows();
        return false;
    }

    m_refusal.clear();
    QPointer<PDFAppOcrPageLanguagesPanel> guard(this);
    dialog->setOwnLanguages(languages);
    if (guard)
    {
        refresh();
    }
    return true;
}

bool PDFAppOcrPageLanguagesPanel::moveLanguage(const QString& modelId, int delta)
{
    PDFAppOcrLanguagesOwner* dialog = getOwner();
    if (!dialog || !dialog->getOwnLanguages())
    {
        return false;
    }

    QStringList languages = *dialog->getOwnLanguages();
    const qsizetype from = languages.indexOf(modelId);
    const qsizetype to = from + delta;
    if (from < 0 || to < 0 || to >= languages.size())
    {
        return false;
    }

    languages.move(from, to);
    QPointer<PDFAppOcrPageLanguagesPanel> guard(this);
    dialog->setOwnLanguages(languages);
    if (guard)
    {
        refresh();
    }
    return true;
}

void PDFAppOcrPageLanguagesPanel::chooseCommon()
{
    PDFAppOcrLanguagesOwner* dialog = getOwner();
    if (!dialog)
    {
        return;
    }

    m_refusal.clear();
    QPointer<PDFAppOcrPageLanguagesPanel> guard(this);
    dialog->setOwnLanguages(std::nullopt);
    if (guard)
    {
        refresh();
    }
}

bool PDFAppOcrPageLanguagesPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() != QEvent::KeyPress || PDFDeferredDeletion::isRetired(this))
    {
        return BaseClass::eventFilter(watched, event);
    }

    const QKeyEvent* keyEvent = static_cast<const QKeyEvent*>(event);
    if (watched == m_search.data())
    {
        switch (keyEvent->key())
        {
            case Qt::Key_Return:
            case Qt::Key_Enter:
            {
                // Enter checks the first match that is not checked (bounded by the rows)
                for (const QString& id : getRowIds())
                {
                    const QModelIndex index = findRow(id);
                    if (index.flags().testFlag(Qt::ItemIsEnabled) && index.data(Qt::CheckStateRole).toInt() == Qt::Unchecked)
                    {
                        toggleLanguage(id);
                        break;
                    }
                }
                return true;
            }

            case Qt::Key_Escape:
                if (!m_search->text().isEmpty())
                {
                    // Esc clears the search; the next one closes the panel
                    m_search->clear();
                    return true;
                }
                break;

            case Qt::Key_Down:
                if (m_list)
                {
                    m_list->setFocus(Qt::TabFocusReason);
                    return true;
                }
                break;

            default:
                break;
        }
    }
    else if (watched == m_list.data() && keyEvent->modifiers().testFlag(Qt::AltModifier) && (keyEvent->key() == Qt::Key_Up || keyEvent->key() == Qt::Key_Down))
    {
        // The order of the checked languages (the ↑ ↓ of the checked rows)
        const QString id = m_list->currentIndex().data(MODEL_ID_ROLE).toString();
        moveLanguage(id, keyEvent->key() == Qt::Key_Up ? -1 : 1);
        return true;
    }
    return BaseClass::eventFilter(watched, event);
}

void PDFAppOcrPageLanguagesPanel::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);

    // The list of this moment, the search field ready for typing
    m_refusal.clear();
    refresh();
    if (m_search)
    {
        m_search->setFocus(Qt::PopupFocusReason);
    }
}

void PDFAppOcrPageLanguagesPanel::onRowChosen(const QModelIndex& index)
{
    if (!PDFDeferredDeletion::isRetired(this) && index.isValid())
    {
        toggleLanguage(index.data(MODEL_ID_ROLE).toString());
    }
}

void PDFAppOcrPageLanguagesPanel::onSearchChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        m_refusal.clear();
        rebuildRows();
    }
}

void PDFAppOcrPageLanguagesPanel::onCommonClicked()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        chooseCommon();
    }
}

void PDFAppOcrPageLanguagesPanel::onModelsRefreshed()
{
    // The rows again from the event loop: a click or an activation the relay has queued before is handled first on the
    // rows it was made on (a rebuild now would invalidate its index and drop it)
    if (!m_isRefreshQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isRefreshQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrPageLanguagesPanel::onRefreshQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrPageLanguagesPanel::onRefreshQueued()
{
    // The rows again with the names: the checked languages and their order are the owner's, the search text and the
    // current row are kept by rebuildRows, the hint of a refusal stays (bounded by the catalog)
    m_isRefreshQueued = false;
    if (!PDFDeferredDeletion::isRetired(this))
    {
        refresh();
    }
}

}   // namespace pdf

#include "moc_pdfappocrpagesettings.cpp"
