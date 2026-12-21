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

#include "pdfappocrlanguagesmenu.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfappplaintext.h"
#include "pdfapptoolhost.h"
#include "pdfapptooltoolbar.h"
#include "pdfcomponentdelegates.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolgui.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrruntime.h"

#include <QKeyEvent>
#include <QStandardItemModel>
#include <QToolButton>
#include <QVBoxLayout>

#include <map>

namespace pdf
{

/// Helpers of the languages panel
class PDFAppOcrLanguagesMenuHelper
{
public:
    PDFAppOcrLanguagesMenuHelper() = delete;

    /// The search matches the name and the code, case insensitive
    static bool matches(const PDFOCRLanguageEntry& entry, const QString& text)
    {
        return entry.name.contains(text, Qt::CaseInsensitive) || entry.modelId.contains(text, Qt::CaseInsensitive);
    }

    /// Two rows show the same (the roles the panel sets)
    static bool isSameRow(const QStandardItem* a, const QStandardItem* b)
    {
        for (const int role : { int(Qt::DisplayRole), int(PDFAppOcrLanguagesPanel::MODEL_ID_ROLE), int(PDFComponentRoles::SubtitleRole), int(Qt::CheckStateRole),
                                int(Qt::ToolTipRole), int(PDFComponentRoles::TileRowKindRole), int(PDFAppOcrLanguagesPanel::OPENS_MANAGER_ROLE),
                                int(PDFComponentRoles::TileToneRole) })
        {
            if (a->data(role) != b->data(role))
            {
                return false;
            }
        }
        return a->flags() == b->flags();
    }
};

PDFAppOcrLanguagesPanel::PDFAppOcrLanguagesPanel(PDFAppOcrWorkspace* workspace, QToolButton* button, QWidget* parent) :
    BaseClass(nullptr, PANEL_WIDTH, parent),
    m_workspace(workspace),
    m_button(button)
{
    setObjectName(QStringLiteral("ocrLanguagesPanel"));
    setAccessibleName(tr("Languages"));

    QVBoxLayout* layout = getContentLayout();

    m_search = new PDFLineEdit(this);
    m_search->setObjectName(QStringLiteral("ocrLanguageSearch"));
    m_search->setClearButtonEnabled(true);
    m_search->setAccessibleName(tr("Search languages"));
    layout->addWidget(m_search);

    m_model = new QStandardItemModel(this);
    m_list = new PDFListView(this);
    m_list->setObjectName(QStringLiteral("ocrLanguageList"));
    PDFTileRowDelegate* delegate = new PDFTileRowDelegate(m_list);
    delegate->setKind(PDFTileRowDelegate::Kind::MenuItem);
    m_list->setItemDelegate(delegate);
    m_list->setModel(m_model);
    m_list->setFixedHeight(LIST_HEIGHT);
    m_list->setAccessibleName(tr("Languages"));
    layout->addWidget(m_list);

    m_hint = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    m_hint->setObjectName(QStringLiteral("ocrLanguageHint"));
    m_hint->setTextFormat(Qt::PlainText);   // the reason of a refused check may quote a language code (R13b-2)
    m_hint->setWordWrap(true);
    m_hint->hide();
    layout->addWidget(m_hint);

    // Stage O5: "Manage OCR languages…" below a divider (frames 2, 3; the feature LanguageManager, shown while the
    // runtime has a language manager)
    m_manageDivider = addDividerRow();
    m_manageRow = BaseClass::addRow(tr("Manage OCR languages…"), QString(), QStringLiteral("languages"), PDFTileRow::Kind::MenuItem);
    m_manageRow->setObjectName(QStringLiteral("ocrManageLanguagesRow"));
    m_manageRow->setAccessibleName(tr("Manage OCR languages"));

    // The children: plain connections; a choice of the list reacts from the event loop
    m_relay = new PDFAppItemViewSignalRelay(m_list, this);
    connect(m_relay.data(), &PDFAppItemViewSignalRelay::clicked, this, &PDFAppOcrLanguagesPanel::onRowChosen);
    connect(m_relay.data(), &PDFAppItemViewSignalRelay::activated, this, &PDFAppOcrLanguagesPanel::onRowChosen);
    connect(m_search.data(), &QLineEdit::textChanged, this, &PDFAppOcrLanguagesPanel::onSearchChanged);
    connect(m_manageRow.data(), &PDFTileRow::clicked, this, &PDFAppOcrLanguagesPanel::onManageClicked);
    m_search->installEventFilter(this);
    m_list->installEventFilter(this);

    if (workspace)
    {
        // The workspace, the session and the runtime are outside of the subtree
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrLanguagesPanel::onWorkspaceChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::configurationChanged, this, &PDFAppOcrLanguagesPanel::onConfigurationChanged);
        }
        if (PDFOCRRuntime* runtime = workspace->getRuntime())
        {
            PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppOcrLanguagesPanel::onModelsRefreshed);
        }
    }
    refresh();
}

PDFAppOcrLanguagesPanel::~PDFAppOcrLanguagesPanel()
{

}

QString PDFAppOcrLanguagesPanel::getButtonText(const QStringList& names)
{
    // Frames convert-ocr (two), -menus-languages-three, -menus-languages-none
    switch (names.size())
    {
        case 0:
            return tr("No language");
        case 1:
            return names.front();
        case 2:
            return tr("%1 + %2").arg(names[0], names[1]);
        default:
            break;
    }
    return tr("%1 + %Ln more", nullptr, int(names.size() - 1)).arg(names.front());
}

QString PDFAppOcrLanguagesPanel::getRowDescription(const PDFOCRLanguageEntry& entry, PDFOCRModelProfile profile)
{
    QStringList parts;
    parts << entry.modelId;
    if (!entry.isInstalled)
    {
        // Frame convert-ocr-menus-languages: "afr · not installed · 6 MB" (the size of the catalog; unknown = none)
        parts << tr("not installed");
        if (entry.size > 0)
        {
            parts << PDFAppLocale::formatDataSize(entry.size, 0, QLocale::DataSizeSIFormat);
        }
    }
    else
    {
        parts << (entry.isBuiltIn ? tr("built-in") : tr("installed"));
        if (entry.isSelected)
        {
            parts << PDFOCRConfiguration::getProfileName(profile);
        }
    }
    return parts.join(QStringLiteral(" · "));
}

QStringList PDFAppOcrLanguagesPanel::getRowIds() const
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

QModelIndex PDFAppOcrLanguagesPanel::findRow(const QString& modelId) const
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

PDFOCRLanguageListData PDFAppOcrLanguagesPanel::createData() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    const PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;

    PDFOCRLanguageListData listData;
    if (runtime)
    {
        listData = PDFOCRLanguageList::create(runtime->getModelManager(), configuration);
    }

    // The checked languages in the order of the configuration, each once; a code the list does
    // not know (or no list) is its own entry. Bounded by the configuration (32) and the catalog.
    std::map<QString, PDFOCRLanguageEntry> entries;
    if (listData.outcome.isDone())
    {
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            entries[entry.modelId] = entry;
        }
    }

    PDFOCRLanguageListData result;
    result.outcome = listData.outcome;
    result.engineId = listData.engineId;
    result.hasManagedModels = listData.hasManagedModels;
    result.missingModels = listData.missingModels;
    for (const QString& language : configuration.languages)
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
        result.languages.push_back(entry);
    }
    if (listData.outcome.isDone())
    {
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            if (entries.count(entry.modelId))
            {
                PDFOCRLanguageEntry other = entry;
                other.isSelected = false;
                result.languages.push_back(other);
            }
        }
    }
    return result;
}

void PDFAppOcrLanguagesPanel::addCaption(const QString& text)
{
    QStandardItem* item = new QStandardItem(text);
    item->setData(int(PDFComponentPainter::TileRowKind::Caption), PDFComponentRoles::TileRowKindRole);
    item->setFlags(Qt::NoItemFlags);
    m_newRows.push_back(item);
}

void PDFAppOcrLanguagesPanel::addRow(const PDFOCRLanguageEntry& entry, PDFOCRModelProfile profile, bool isOrdered)
{
    QStandardItem* item = new QStandardItem(entry.name.isEmpty() ? entry.modelId : entry.name);
    item->setData(entry.modelId, MODEL_ID_ROLE);
    item->setData(getRowDescription(entry, profile), PDFComponentRoles::SubtitleRole);
    item->setData(QStringLiteral("languages"), PDFComponentRoles::IconNameRole);
    item->setData(entry.isSelected ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    if (isOrdered)
    {
        item->setData(tr("Alt+Up and Alt+Down change the order"), Qt::ToolTipRole);
    }

    // A language that is not installed cannot be checked: a model is never downloaded here. Frame 3 (note): a click on it
    // opens the language manager on its model, while the runtime has one; without one the row is disabled.
    Qt::ItemFlags flags = Qt::ItemIsSelectable;
    const bool opensManager = !entry.isInstalled && !entry.isSelected && hasLanguageManager();
    if (entry.isInstalled || entry.isSelected || opensManager)
    {
        flags |= Qt::ItemIsEnabled;
    }
    if (opensManager)
    {
        item->setData(true, OPENS_MANAGER_ROLE);
        item->setData(int(PDFComponentPainter::TileRowTone::Muted), PDFComponentRoles::TileToneRole);
        item->setData(tr("Opens the language manager, where the model can be downloaded"), Qt::ToolTipRole);
    }
    item->setFlags(flags);
    item->setEditable(false);
    m_newRows.push_back(item);
}

void PDFAppOcrLanguagesPanel::rebuildRows()
{
    if (!m_model || !m_list)
    {
        return;
    }

    const QString currentId = m_list->currentIndex().data(MODEL_ID_ROLE).toString();
    const PDFOCRLanguageListData listData = createData();
    const PDFOCRModelProfile profile = PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).profile;
    const QString search = m_search ? m_search->text().trimmed() : QString();
    const int total = int(listData.languages.size());

    // The rows are built aside: the model changes only when a row changes (a click waits in the
    // relay with its index, which a needless rebuild would invalidate)
    m_newRows.clear();
    if (!search.isEmpty())
    {
        // Frame convert-ocr-menus-languages-search
        std::vector<const PDFOCRLanguageEntry*> matches;
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            if (PDFAppOcrLanguagesMenuHelper::matches(entry, search))
            {
                matches.push_back(&entry);
            }
        }
        addCaption(tr("MATCHING LANGUAGES · %1 of %2").arg(PDFAppLocale::formatNumber(qint64(matches.size())), PDFAppLocale::formatNumber(total)));
        for (const PDFOCRLanguageEntry* entry : matches)
        {
            addRow(*entry, profile, false);
        }
    }
    else
    {
        // Frame convert-ocr-menus-languages: checked (in their order), installed, available
        int checked = 0;
        int installed = 0;
        int available = 0;
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            checked += entry.isSelected ? 1 : 0;
            installed += !entry.isSelected && entry.isInstalled ? 1 : 0;
            available += !entry.isSelected && !entry.isInstalled ? 1 : 0;
        }

        addCaption(tr("CHECKED · IN ORDER OF IMPORTANCE · %1").arg(PDFAppLocale::formatNumber(checked)));
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            if (entry.isSelected)
            {
                addRow(entry, profile, true);
            }
        }
        if (installed > 0)
        {
            addCaption(tr("INSTALLED · %1").arg(PDFAppLocale::formatNumber(installed)));
            for (const PDFOCRLanguageEntry& entry : listData.languages)
            {
                if (!entry.isSelected && entry.isInstalled)
                {
                    addRow(entry, profile, false);
                }
            }
        }
        if (available > 0)
        {
            addCaption(tr("AVAILABLE TO DOWNLOAD · %1").arg(PDFAppLocale::formatNumber(available)));
            for (const PDFOCRLanguageEntry& entry : listData.languages)
            {
                if (!entry.isSelected && !entry.isInstalled)
                {
                    addRow(entry, profile, false);
                }
            }
        }
    }

    // Stage O5: "Download, import or remove models · 8 installed, 160 available" (frame 2; linear in the languages)
    if (m_manageRow)
    {
        int installedCount = 0;
        for (const PDFOCRLanguageEntry& entry : listData.languages)
        {
            installedCount += entry.isInstalled ? 1 : 0;
        }
        m_manageRow->setDescription(tr("Download, import or remove models · %1 installed, %2 available")
                                        .arg(PDFAppLocale::formatNumber(installedCount), PDFAppLocale::formatNumber(total - installedCount)));
        const PDFOCRRuntime* runtime = m_workspace ? m_workspace->getRuntime() : nullptr;
        const bool isShown = PDFAppOcrFeatures::apply(m_manageRow, PDFAppOcrFeature::LanguageManager, runtime && runtime->hasLanguageManager());
        if (m_manageDivider)
        {
            m_manageDivider->setVisible(isShown);
        }
    }

    // Bounded by the rows (the languages of the catalog and three captions)
    bool isSame = int(m_newRows.size()) == m_model->rowCount();
    for (int row = 0; isSame && row < m_model->rowCount(); ++row)
    {
        isSame = PDFAppOcrLanguagesMenuHelper::isSameRow(m_model->item(row), m_newRows[size_t(row)]);
    }
    if (isSame)
    {
        qDeleteAll(m_newRows);
    }
    else
    {
        m_model->clear();
        for (QStandardItem* item : m_newRows)
        {
            m_model->appendRow(item);
        }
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

    if (!m_refusal.isEmpty())
    {
        setHint(m_refusal);
    }
    else if (!search.isEmpty())
    {
        setHint(tr("Enter checks the first match · Esc clears the search"));
    }
    else if (PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).languages.isEmpty())
    {
        setHint(tr("No language is checked yet."));
    }
    else if (listData.outcome.isDone() && listData.languages.empty())
    {
        setHint(tr("No language model is installed for this profile."));
    }
    else
    {
        setHint(QString());
    }
}

void PDFAppOcrLanguagesPanel::setHint(const QString& text)
{
    if (m_hint)
    {
        m_hint->setText(text);
        m_hint->setVisible(!text.isEmpty());
    }
}

void PDFAppOcrLanguagesPanel::refresh()
{
    const PDFOCRLanguageListData listData = createData();
    QStringList names;
    for (const PDFOCRLanguageEntry& entry : listData.languages)
    {
        if (entry.isSelected)
        {
            names << (entry.name.isEmpty() ? entry.modelId : entry.name);
        }
    }

    if (QToolButton* button = m_button.data())
    {
        const QString text = getButtonText(names);
        button->setText(text);
        // Plain text (R13b-2): the name of an imported model comes from its file name
        button->setToolTip(PDFAppPlainText::toToolTip(tr("Languages: %1").arg(text)));
        button->setAccessibleName(tr("Languages: %1").arg(text));

        // Frame convert-ocr-no-engine: the button is disabled without an engine
        const PDFAppOcrWorkspace* workspace = m_workspace.data();
        button->setEnabled(workspace && workspace->isEngineAvailable() && !workspace->isShutDown());
    }
    rebuildRows();
}

bool PDFAppOcrLanguagesPanel::toggleLanguage(const QString& modelId)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    const QModelIndex index = findRow(modelId);
    if (!workspace || modelId.isEmpty() || !index.isValid() || !index.flags().testFlag(Qt::ItemIsEnabled) || index.data(OPENS_MANAGER_ROLE).toBool())
    {
        return false;
    }

    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    if (configuration.languages.contains(modelId))
    {
        configuration.languages.removeAll(modelId);
    }
    else
    {
        configuration.languages << modelId;
    }

    // The bound of the configuration (32 languages) is the refusal of the binder
    QPointer<PDFAppOcrLanguagesPanel> guard(this);
    QString error;
    const bool isWritten = PDFAppOcrSettingsBinder::setConfiguration(workspace, configuration, &error);
    if (guard)
    {
        m_refusal = isWritten ? QString() : error;
        rebuildRows();
    }
    return isWritten;
}

bool PDFAppOcrLanguagesPanel::moveLanguage(const QString& modelId, int delta)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    const qsizetype from = configuration.languages.indexOf(modelId);
    const qsizetype to = from + delta;
    if (!workspace || from < 0 || to < 0 || to >= configuration.languages.size())
    {
        return false;
    }

    configuration.languages.move(from, to);
    return PDFAppOcrSettingsBinder::setConfiguration(workspace, configuration, nullptr);
}

bool PDFAppOcrLanguagesPanel::eventFilter(QObject* watched, QEvent* event)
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
                // Enter checks the first match (frame convert-ocr-menus-languages-search)
                for (const QString& id : getRowIds())
                {
                    const QModelIndex index = findRow(id);
                    if (index.flags().testFlag(Qt::ItemIsEnabled) && !index.data(OPENS_MANAGER_ROLE).toBool() && index.data(Qt::CheckStateRole).toInt() == Qt::Unchecked)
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

void PDFAppOcrLanguagesPanel::showEvent(QShowEvent* event)
{
    BaseClass::showEvent(event);

    // The list of this moment, the search field ready for typing
    m_refusal.clear();
    rebuildRows();
    if (m_search)
    {
        m_search->setFocus(Qt::PopupFocusReason);
    }
}

void PDFAppOcrLanguagesPanel::onRowChosen(const QModelIndex& index)
{
    if (PDFDeferredDeletion::isRetired(this) || !index.isValid())
    {
        return;
    }

    // Frame 3 (note): a language that is not installed opens the language manager on its model
    if (index.data(OPENS_MANAGER_ROLE).toBool())
    {
        openManager(QStringList({ index.data(MODEL_ID_ROLE).toString() }));
        return;
    }
    toggleLanguage(index.data(MODEL_ID_ROLE).toString());
}

bool PDFAppOcrLanguagesPanel::hasLanguageManager() const
{
    const PDFOCRRuntime* runtime = m_workspace ? m_workspace->getRuntime() : nullptr;
    return runtime && runtime->hasLanguageManager() && PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::LanguageManager);
}

void PDFAppOcrLanguagesPanel::openManager(const QStringList& modelIds)
{
    // The panel closes; the manager opens from the event loop (its dialog is modal over the window)
    m_manageModelIds = modelIds;
    close();
    if (!m_isManageQueued)
    {
        m_isManageQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrLanguagesPanel::onManageQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrLanguagesPanel::onSearchChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        m_refusal.clear();
        rebuildRows();
    }
}

void PDFAppOcrLanguagesPanel::onWorkspaceChanged()
{
    // Stage O5: from the event loop as well - the workspace says its change also right after modelsRefreshed (the
    // models decide its suggested languages), and a synchronous rebuild there would drop the queued click the same way
    onModelsRefreshed();
}

void PDFAppOcrLanguagesPanel::onConfigurationChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        refresh();
    }
}

void PDFAppOcrLanguagesPanel::onModelsRefreshed()
{
    // The rows again from the event loop: a click or an activation the relay has queued before is handled first on the
    // rows it was made on (a rebuild now would invalidate its index and drop it) - the finding carried from O4, the
    // pattern of PDFAppOcrPageLanguagesPanel
    if (!m_isRefreshQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isRefreshQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrLanguagesPanel::onRefreshQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrLanguagesPanel::onRefreshQueued()
{
    // The text of the button and the rows with the names of now (the search text and the current row stay)
    m_isRefreshQueued = false;
    if (!PDFDeferredDeletion::isRetired(this))
    {
        refresh();
    }
}

void PDFAppOcrLanguagesPanel::onManageClicked()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The checked languages are shown first in the manager
    openManager(QStringList());
}

void PDFAppOcrLanguagesPanel::onManageQueued()
{
    m_isManageQueued = false;
    const QStringList modelIds = m_manageModelIds;
    m_manageModelIds.clear();
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
    if (PDFDeferredDeletion::isRetired(this) || !runtime)
    {
        return;
    }

    // The model of a clicked row, else the checked languages are shown first in the manager; the last call (foreign
    // code)
    const PDFOCRConfiguration configuration = PDFAppOcrSettingsBinder::getConfiguration(workspace);
    PDFOCRLanguageManagerRequest request;
    request.engineId = configuration.engineId;
    request.profile = configuration.profile;
    request.modelIds = modelIds.isEmpty() ? configuration.languages : modelIds;
    request.requester = this;
    runtime->openLanguageManager(request);
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguagesContribution
// -------------------------------------------------------------------------

void PDFAppOcrLanguagesContribution::attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const
{
    if (!button)
    {
        return;
    }

    // The panel is a child of the button (a part of the toolbar: closed with it); the toolbar of
    // the tool opens it under the button and keeps the button checked while it is open
    PDFAppOcrLanguagesPanel* panel = new PDFAppOcrLanguagesPanel(workspace, button, button);
    if (PDFAppToolToolbar* toolbar = gui ? gui->getToolbar() : nullptr)
    {
        toolbar->addPanel(button, panel);
    }
}

}   // namespace pdf

#include "moc_pdfappocrlanguagesmenu.cpp"
