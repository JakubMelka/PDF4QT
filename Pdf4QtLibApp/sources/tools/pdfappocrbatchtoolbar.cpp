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

#include "pdfappocrbatchtoolbar.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfappocrprofilemenu.h"
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfapptooltoolbar.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrlanguages.h"
#include "pdfocrruntime.h"

#include <QHBoxLayout>

namespace pdf
{

/// Helpers of the toolbar of the batch
class PDFAppOcrBatchToolbarHelper
{
public:
    PDFAppOcrBatchToolbarHelper() = delete;

    /// An action of the toolbar enabled, or disabled with its reason; \p name is its tooltip when it is enabled
    static void setState(QToolButton* button, const QString& name, const QString& reason)
    {
        if (!button)
        {
            return;
        }
        button->setEnabled(reason.isEmpty());
        button->setToolTip(reason.isEmpty() ? name : reason);
        button->setAccessibleDescription(reason);
    }
};

PDFAppOcrBatchToolbar::PDFAppOcrBatchToolbar(PDFAppToolGUIOcrBatch* gui, QWidget* parent) :
    BaseClass(parent),
    m_gui(gui)
{
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::ACTION_GAP);

    // Frame convert-ocr-batch: Add files…, Add folder…, the two icon buttons; divider; the source; divider; Open result
    m_addFilesButton = PDFAppDocumentToolbar::createToolbarMenuButton(QStringLiteral("ocrBatchAddFiles"), QStringLiteral("file-plus"), this);
    m_addFilesButton->setText(tr("Add files…"));
    m_addFilesButton->setAccessibleName(tr("Add files…"));
    m_addFilesButton->setCheckable(false);
    m_addFilesButton->setProperty(PDFAppToolToolbar::NARROW_FIRST_PROPERTY, true);
    connect(m_addFilesButton.data(), &QToolButton::clicked, this, &PDFAppOcrBatchToolbar::onAddFilesClicked);
    layout->addWidget(m_addFilesButton);

    m_addFolderButton = PDFAppDocumentToolbar::createToolbarMenuButton(QStringLiteral("ocrBatchAddFolder"), QStringLiteral("folder-open"), this);
    m_addFolderButton->setText(tr("Add folder…"));
    m_addFolderButton->setAccessibleName(tr("Add folder…"));
    m_addFolderButton->setCheckable(false);
    m_addFolderButton->setProperty(PDFAppToolToolbar::NARROW_FIRST_PROPERTY, true);
    connect(m_addFolderButton.data(), &QToolButton::clicked, this, &PDFAppOcrBatchToolbar::onAddFolderClicked);
    layout->addWidget(m_addFolderButton);

    m_removeButton = PDFAppDocumentToolbar::createToolbarButton(QStringLiteral("ocrBatchRemove"), QStringLiteral("trash"), this);
    m_removeButton->setAccessibleName(tr("Remove the selected file"));
    connect(m_removeButton.data(), &QToolButton::clicked, this, &PDFAppOcrBatchToolbar::onRemoveClicked);
    layout->addWidget(m_removeButton);

    m_clearButton = PDFAppDocumentToolbar::createToolbarButton(QStringLiteral("ocrBatchClear"), QStringLiteral("x-circle"), this);
    m_clearButton->setAccessibleName(tr("Clear the list"));
    connect(m_clearButton.data(), &QToolButton::clicked, this, &PDFAppOcrBatchToolbar::onClearClicked);
    layout->addWidget(m_clearButton);

    layout->addWidget(new PDFAppToolbarDivider(Qt::Vertical, 20, 6, PDFThemeColors::BorderSeparator, this));

    m_sourceButton = PDFAppDocumentToolbar::createToolbarMenuButton(QStringLiteral("ocrBatchSource"), QStringLiteral("settings"), this);
    m_sourceButton->setCheckable(false);
    m_sourceButton->setProperty(PDFAppToolToolbar::NARROW_FIRST_PROPERTY, true);
    connect(m_sourceButton.data(), &QToolButton::clicked, this, &PDFAppOcrBatchToolbar::onSourceClicked);
    layout->addWidget(m_sourceButton);

    layout->addWidget(new PDFAppToolbarDivider(Qt::Vertical, 20, 6, PDFThemeColors::BorderSeparator, this));

    m_openResultButton = PDFAppDocumentToolbar::createToolbarMenuButton(QStringLiteral("ocrBatchOpenResult"), QStringLiteral("external-link"), this);
    m_openResultButton->setText(tr("Open result"));
    m_openResultButton->setAccessibleName(tr("Open result"));
    m_openResultButton->setCheckable(false);
    m_openResultButton->setProperty(PDFAppToolToolbar::NARROW_FIRST_PROPERTY, true);
    connect(m_openResultButton.data(), &QToolButton::clicked, this, &PDFAppOcrBatchToolbar::onOpenResultClicked);
    layout->addWidget(m_openResultButton);

    // The GUI is outside of this subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIOcrBatch::batchStateChanged, this, &PDFAppOcrBatchToolbar::onStateChanged);
    }
    onStateChanged();
}

PDFAppOcrBatchToolbar::~PDFAppOcrBatchToolbar()
{

}

QString PDFAppOcrBatchToolbar::getSourceText(const QString& profileName)
{
    return profileName.isEmpty() ? tr("Last settings") : tr("Profile: %1").arg(profileName);
}

PDFAppToolPanelPopup* PDFAppOcrBatchToolbar::getSourcePanel() const
{
    return m_sourcePanel && m_sourcePanel->isVisible() ? m_sourcePanel.data() : nullptr;
}

void PDFAppOcrBatchToolbar::onStateChanged()
{
    using Helper = PDFAppOcrBatchToolbarHelper;

    if (!m_gui)
    {
        return;
    }

    // "Profile: Invoices" while the profile is used; a profile that is not available is no source
    const QString sourceText = getSourceText(m_gui->isProfileSource() ? m_gui->getSettings().profileName : QString());
    if (m_sourceButton && m_sourceButton->text() != sourceText)
    {
        m_sourceButton->setText(sourceText);
        m_sourceButton->setAccessibleName(sourceText);
    }

    Helper::setState(m_addFilesButton, tr("Add files…"), m_gui->getAddRefusal());
    Helper::setState(m_addFolderButton, tr("Add folder…"), m_gui->getAddRefusal());
    Helper::setState(m_removeButton, tr("Remove the selected file"), m_gui->getRemoveRefusal());
    Helper::setState(m_clearButton, tr("Clear the list"), m_gui->getClearRefusal());
    Helper::setState(m_sourceButton, tr("The settings of the recognition"), m_gui->getSourceRefusal());
    Helper::setState(m_openResultButton, tr("Open result"), m_gui->getOpenResultRefusal());
}

void PDFAppOcrBatchToolbar::onAddFilesClicked()
{
    if (m_gui)
    {
        m_gui->requestAddFiles();
    }
}

void PDFAppOcrBatchToolbar::onAddFolderClicked()
{
    if (m_gui)
    {
        m_gui->requestAddFolder();
    }
}

void PDFAppOcrBatchToolbar::onRemoveClicked()
{
    if (m_gui)
    {
        m_gui->removeFile(m_gui->getSelectedFile());
    }
}

void PDFAppOcrBatchToolbar::onClearClicked()
{
    if (m_gui)
    {
        m_gui->clearFiles();
    }
}

void PDFAppOcrBatchToolbar::onOpenResultClicked()
{
    if (m_gui)
    {
        m_gui->openResult();
    }
}

void PDFAppOcrBatchToolbar::onSourceClicked()
{
    openSourcePanel();
}

void PDFAppOcrBatchToolbar::openSourcePanel()
{
    if (!m_gui || !m_sourceButton || !m_gui->getSourceRefusal().isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A new panel each time (the profiles of the storage of this moment); the old one is retired
    if (m_sourcePanel)
    {
        QWidget* oldPanel = m_sourcePanel.data();
        m_sourcePanel = nullptr;
        oldPanel->hide();
        PDFDeferredDeletion::retire(oldPanel);
    }

    PDFAppToolPanelPopup* panel = new PDFAppToolPanelPopup(nullptr, SOURCE_PANEL_WIDTH, this);
    panel->setObjectName(QStringLiteral("ocrBatchSourcePanel"));
    panel->setAccessibleName(tr("Settings of the recognition"));
    m_sourcePanel = panel;

    // Frame convert-ocr-batch-menus-settings
    const QString sourceName = m_gui->isProfileSource() ? m_gui->getSettings().profileName : QString();
    PDFTileRow* lastRow = panel->addRow(tr("Last settings of Recognize Text"), tr("Resolution, layout, preprocessing, restrictions, user words"),
                                        QStringLiteral("settings"), PDFTileRow::Kind::MenuItem);
    lastRow->setObjectName(QStringLiteral("ocrBatchSourceLast"));
    lastRow->setProperty(PROFILE_PROPERTY, QString());
    lastRow->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Exclusive);
    lastRow->setChecked(sourceName.isEmpty());
    connect(lastRow, &PDFTileRow::clicked, this, &PDFAppOcrBatchToolbar::onSourceRowClicked);

    // The saved profiles (bounded by the storage, PDFOCRSettingsStorage::MAXIMUM_NAMES; one read each); the names of
    // their languages from the model list, read once
    const QStringList names = m_gui->getProfileNames();
    if (!names.isEmpty())
    {
        panel->addDividerRow();
        panel->addGroupCaption(tr("SAVED PROFILES"));

        std::map<QString, QString> languageNames;
        const PDFOCRBatchJob* job = m_gui->getJob();
        const PDFOCRRuntime* runtime = job ? job->getRuntime() : nullptr;
        const PDFOCRLanguageListData list = PDFOCRLanguageList::create(runtime ? runtime->getModelManager() : nullptr, PDFOCRConfiguration());
        if (list.outcome.isDone())
        {
            for (const PDFOCRLanguageEntry& entry : list.languages)
            {
                if (!entry.name.isEmpty())
                {
                    languageNames[entry.modelId] = entry.name;
                }
            }
        }

        for (const QString& name : names)
        {
            const PDFOCRLoadedProfile profile = m_gui->loadProfile(name);
            QStringList languages;
            for (const QString& language : profile.profile.configuration.languages)
            {
                auto it = languageNames.find(language);
                languages << (it != languageNames.cend() ? it->second : language);
            }

            PDFTileRow* row = panel->addRow(name, PDFAppOcrProfileField::getProfileDescription(profile, languages), QStringLiteral("bookmark"), PDFTileRow::Kind::MenuItem);
            row->setTitleKind(PDFTileRow::TextKind::Data);
            row->setObjectName(QStringLiteral("ocrBatchSource-") + name);
            row->setProperty(PROFILE_PROPERTY, name);
            row->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Exclusive);
            row->setChecked(name == sourceName);
            connect(row, &PDFTileRow::clicked, this, &PDFAppOcrBatchToolbar::onSourceRowClicked);
        }
    }

    // Under the button, at its leading edge (the panel keeps itself inside of the screen)
    panel->setLayoutDirection(layoutDirection());
    panel->popup(m_sourceButton, m_sourceButton->mapToGlobal(QPoint(0, m_sourceButton->height())).y() + 4);
}

void PDFAppOcrBatchToolbar::onSourceRowClicked()
{
    // The rows share the slot; the sender says which profile
    PDFTileRow* row = qobject_cast<PDFTileRow*>(sender());
    if (!row)
    {
        return;
    }

    // The panel closes now, the choice runs from the event loop (it changes every panel of the tab)
    m_pendingSource = row->property(PROFILE_PROPERTY).toString();
    if (m_sourcePanel)
    {
        m_sourcePanel->hide();
    }
    if (!m_isSourceQueued)
    {
        m_isSourceQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrBatchToolbar::onSourceQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrBatchToolbar::onSourceQueued()
{
    m_isSourceQueued = false;
    const QString name = m_pendingSource;
    m_pendingSource.clear();
    if (m_gui && !PDFDeferredDeletion::isRetired(this))
    {
        m_gui->chooseSource(name);
    }
}

}   // namespace pdf

#include "moc_pdfappocrbatchtoolbar.cpp"
