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

#include "pdfappocrpageselection.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfapplocale.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfapptooltoolbar.h"
#include "pdfcatalog.h"
#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepass.h"
#include "pdfocrreviewcursor.h"
#include "pdfapppagelayout.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyleproperties.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>

namespace pdf
{

/// Helpers of the page selection
class PDFAppOcrPageSelectionHelper
{
public:
    PDFAppOcrPageSelectionHelper() = delete;

    static constexpr const char* CHOICE_PROPERTY = "pdf4qtOcrChoice";
    static constexpr const char* FILTER_PROPERTY = "pdf4qtOcrListFilter";

    /// The pages of a list as the status names them ("8, 10", "1–3, 5–48")
    static QString formatPages(const std::set<PDFInteger>& pages)
    {
        return PDFAppLocale::formatPageNumbers(std::vector<PDFInteger>(pages.cbegin(), pages.cend()));
    }

    /// "Page 4", "Pages 8 and 10", "3 pages"
    static QString formatPageCount(const std::set<PDFInteger>& pages)
    {
        if (pages.size() == 1)
        {
            return PDFAppOcrPageSelection::tr("Page %1").arg(PDFAppLocale::formatNumber(*pages.cbegin() + 1));
        }
        if (pages.size() == 2)
        {
            return PDFAppOcrPageSelection::tr("Pages %1 and %2").arg(PDFAppLocale::formatNumber(*pages.cbegin() + 1), PDFAppLocale::formatNumber(*pages.crbegin() + 1));
        }
        return PDFAppOcrPageSelection::tr("%Ln pages", nullptr, int(qMin<size_t>(pages.size(), size_t(std::numeric_limits<int>::max()))));
    }

    /// "page 4 has visible text" (frame 9)
    static QString getSkipReasonText(PDFInteger pageIndex, const PDFOCRRunPagePlan* plan)
    {
        const QString number = PDFAppLocale::formatNumber(pageIndex + 1);
        switch (plan ? plan->skipReason : PDFOCRRunPagePlan::SkipReason::None)
        {
            case PDFOCRRunPagePlan::SkipReason::VisibleText:
                return PDFAppOcrPageSelection::tr("page %1 has visible text").arg(number);

            case PDFOCRRunPagePlan::SkipReason::MixedContent:
            case PDFOCRRunPagePlan::SkipReason::NeedsDecision:
                return PDFAppOcrPageSelection::tr("page %1 text and scanned images").arg(number);

            case PDFOCRRunPagePlan::SkipReason::OwnLayer:
                return PDFAppOcrPageSelection::tr("page %1 a text layer from PDF4QT").arg(number);

            default:
                break;
        }
        return PDFAppOcrPageSelection::tr("page %1").arg(number);
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrPageSelectionRules
// -------------------------------------------------------------------------

PDFAppOcrPageSelectionRules::Result PDFAppOcrPageSelectionRules::computePages(const PDFAppOcrPageSelectionData& data, PDFInteger pageCount, PDFInteger currentPage, const PDFDocument* document)
{
    using Mode = PDFAppOcrPageSelectionData::Mode;

    Result result;
    if (pageCount <= 0)
    {
        return result;
    }

    // The pages of the mode (each loop is bounded by the pages of the document)
    switch (data.mode)
    {
        case Mode::All:
            for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
            {
                if (passesFilters(data, pageIndex, document))
                {
                    result.pages.insert(result.pages.end(), pageIndex);
                }
            }
            break;

        case Mode::Current:
            if (currentPage >= 0 && currentPage < pageCount && passesFilters(data, currentPage, document))
            {
                result.pages.insert(currentPage);
            }
            break;

        case Mode::Selected:
            for (const PDFInteger pageIndex : data.listSelection)
            {
                if (pageIndex >= 0 && pageIndex < pageCount && passesFilters(data, pageIndex, document))
                {
                    result.pages.insert(pageIndex);
                }
            }
            break;

        case Mode::Range:
        {
            // The syntax of the ranges of the tools (the en dash of the frames too); the pages of the
            // intervals are pages of the document (the parser refuses others)
            const int count = int(qMin<PDFInteger>(pageCount, PDFPageRange::MAX_PAGE_COUNT));
            const PDFPageRange::Result range = PDFPageRange::parse(data.range, count);
            if (!range.isValid())
            {
                result.error = range.errorMessage;
                return result;
            }
            for (const PDFPageRange::Interval& interval : range.intervals)
            {
                for (int page = qMax(1, interval.first); page <= qMin(interval.last, count); ++page)
                {
                    if (passesFilters(data, page - 1, document))
                    {
                        result.pages.insert(result.pages.end(), PDFInteger(page - 1));
                    }
                }
            }

            // The message of the old dialog (inventory D 2094): a range, whose pages the filters removed
            if (result.pages.empty() && !data.range.trimmed().isEmpty())
            {
                result.error = tr("Selected page range is empty.");
            }
            break;
        }
    }

    return result;
}

bool PDFAppOcrPageSelectionRules::passesFilters(const PDFAppOcrPageSelectionData& data, PDFInteger pageIndex, const PDFDocument* document)
{
    // The parity of the page number (from 1); Even and Odd together keep every page
    if (data.isEven != data.isOdd)
    {
        const bool isEvenNumber = (pageIndex + 1) % 2 == 0;
        if (isEvenNumber != data.isEven)
        {
            return false;
        }
    }

    // The orientation of the page as it is shown; Portrait and Landscape together keep every page
    if (data.isPortrait != data.isLandscape)
    {
        const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
        if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
        {
            return false;
        }
        const QRectF box = catalog->getPage(size_t(pageIndex))->getRotatedCropBox();
        const bool isLandscape = box.width() > box.height();
        if (isLandscape != data.isLandscape)
        {
            return false;
        }
    }
    return true;
}

QString PDFAppOcrPageSelectionRules::formatRange(const std::set<PDFInteger>& pages)
{
    // Runs of consecutive pages (bounded by the pages); plain digits the field reads back
    QString text;
    auto it = pages.cbegin();
    while (it != pages.cend())
    {
        const PDFInteger first = *it;
        PDFInteger last = first;
        ++it;
        while (it != pages.cend() && *it == last + 1)
        {
            last = *it;
            ++it;
        }

        QString part = QString::number(first + 1);
        if (last > first)
        {
            part += QChar(0x2013) + QString::number(last + 1);
        }
        const QString separator = text.isEmpty() ? QString() : QStringLiteral(", ");
        if (text.size() + separator.size() + part.size() > MAXIMUM_RANGE_LENGTH - 1)
        {
            text += QChar(0x2026);
            break;
        }
        text += separator + part;
    }
    return text;
}

// -------------------------------------------------------------------------
// PDFAppOcrPageSelection
// -------------------------------------------------------------------------

PDFAppOcrPageSelection::PDFAppOcrPageSelection(PDFAppOcrWorkspace* workspace, PDFAppOcrPageListModel* model, PDFLabel* footer, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace),
    m_model(model),
    m_footer(footer)
{
    setObjectName(QStringLiteral("ocrPageSelectionControls"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 12, 10, 8);
    layout->setSpacing(8);

    // "Pages" with All · Current · Selected · Range (frame convert-ocr, left panel item 1)
    PDFLabel* title = new PDFLabel(tr("Pages"), PDFThemeFonts::Role::BodyMedium, PDFThemeColors::TextPrimary, this);
    layout->addWidget(title);

    PDFSegmentedControl* modes = new PDFSegmentedControl(this);
    modes->setObjectName(QStringLiteral("ocrPagesMode"));
    modes->setAccessibleName(tr("Pages"));
    modes->addSegment(tr("All"), QString(), QStringLiteral("ocrPagesAll"));
    modes->addSegment(tr("Current"), QString(), QStringLiteral("ocrPagesCurrent"));
    modes->addSegment(tr("Selected"), QString(), QStringLiteral("ocrPagesSelected"));
    modes->addSegment(tr("Range"), QString(), QStringLiteral("ocrPagesRange"));

    // The control takes the width of the panel and divides it equally, eliding a text that does not fit (the rule of
    // the Fluent component for a control of a given width): its natural width (the widest segment four times) is
    // wider than the panel at its default and minimum width, which cut the segment Range (owner's try-out T4)
    modes->setSizePolicy(QSizePolicy::Ignored, modes->sizePolicy().verticalPolicy());
    layout->addWidget(modes);
    m_modes = modes;

    // The range field (mode Range): Enter or the loss of the focus applies a typed range (frame 8)
    PDFLineEdit* rangeField = new PDFLineEdit(this);
    rangeField->setObjectName(QStringLiteral("ocrPagesRangeField"));
    rangeField->setAccessibleName(tr("Page range"));
    rangeField->setPlaceholderText(tr("For example 1–3, 8"));
    rangeField->setMaxLength(PDFAppOcrPageSelectionRules::MAXIMUM_RANGE_LENGTH);
    layout->addWidget(rangeField);
    m_rangeField = rangeField;

    PDFLabel* rangeError = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextDanger, this);
    rangeError->setObjectName(QStringLiteral("ocrPagesRangeError"));
    rangeError->setWordWrap(true);
    rangeError->hide();
    layout->addWidget(rangeError);
    m_rangeError = rangeError;

    // "Only": Even pages, Odd pages, Portrait, Landscape in two columns; one column when the panel is narrower than two
    // whole check boxes (owner's try-out T4: a check box has no shorter form of its text, it is never cut)
    PDFLabel* only = new PDFLabel(tr("Only"), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    layout->addWidget(only);
    const QString filterTexts[4] = { tr("Even pages"), tr("Odd pages"), tr("Portrait"), tr("Landscape") };
    const char* filterNames[4] = { "ocrPagesEven", "ocrPagesOdd", "ocrPagesPortrait", "ocrPagesLandscape" };
    int filterWidth = 0;
    for (int i = 0; i < 4; ++i)
    {
        QCheckBox* box = new QCheckBox(filterTexts[i], this);
        box->setObjectName(QString::fromLatin1(filterNames[i]));
        filterWidth = qMax(filterWidth, box->sizeHint().width());
        m_filters[i] = box;
        connect(box, &QCheckBox::toggled, this, &PDFAppOcrPageSelection::onFilterToggled);
    }
    PDFAppGrid* filterGrid = new PDFAppGrid(filterWidth, 2, 12, 6, this);
    filterGrid->setObjectName(QStringLiteral("ocrPagesFilters"));
    for (QCheckBox* box : m_filters)
    {
        filterGrid->addWidget(box);
    }
    layout->addWidget(filterGrid);

    // The status line: "48 checked · 45 done"
    QHBoxLayout* statusLayout = new QHBoxLayout();
    statusLayout->setContentsMargins(0, 0, 0, 0);
    statusLayout->setSpacing(6);
    QLabel* statusIcon = new QLabel(this);
    statusIcon->setAccessibleName(QString());
    statusLayout->addWidget(statusIcon);
    m_statusIcon = statusIcon;
    onThemeChanged();

    // The icon follows the theme (the manager belongs to the application: a foreign sender)
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, &PDFAppOcrPageSelection::onThemeChanged);
    PDFLabel* status = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    status->setObjectName(QStringLiteral("ocrPagesStatus"));
    statusLayout->addWidget(status, 1);
    layout->addLayout(statusLayout);
    m_status = status;

    // "Check Pages" (frame 7): a menu button with its panel
    QToolButton* checkPages = PDFAppDocumentToolbar::createToolbarMenuButton(QStringLiteral("ocrCheckPages"), QStringLiteral("select-menu"), this);
    checkPages->setText(tr("Check Pages"));
    checkPages->setToolTip(tr("Check Pages"));
    checkPages->setAccessibleName(tr("Check Pages"));
    layout->addWidget(checkPages, 0, Qt::AlignLeading);
    m_checkPagesButton = checkPages;
    connect(checkPages, &QToolButton::clicked, this, &PDFAppOcrPageSelection::onCheckPagesClicked);

    // The filter chips with their counts (item 3). They wrap to the next row when the panel is narrower than the row of
    // the chips (owner's try-out T4: a chip is never cut - a chip has no shorter form of its text and count)
    QWidget* chipRow = new QWidget(this);
    chipRow->setObjectName(QStringLiteral("ocrChipRow"));
    PDFAppFlowLayout* chipLayout = new PDFAppFlowLayout(chipRow, 6, 6);
    QButtonGroup* chipGroup = new QButtonGroup(this);
    chipGroup->setExclusive(true);
    m_chipGroup = chipGroup;
    const QString chipTexts[4] = { tr("All"), tr("Will be skipped"), tr("Attention"), tr("To review") };
    const char* chipNames[4] = { "ocrChipAll", "ocrChipSkipped", "ocrChipAttention", "ocrChipToReview" };
    for (int i = 0; i < 4; ++i)
    {
        QPushButton* chip = new QPushButton(chipTexts[i], chipRow);
        chip->setObjectName(QString::fromLatin1(chipNames[i]));
        chip->setProperty(PDFWidgetStyleProperties::CHIP, true);
        chip->setProperty(PDFWidgetStyleProperties::CHIP_COUNT, 0);
        chip->setProperty(PDFAppOcrPageSelectionHelper::FILTER_PROPERTY, i);
        chip->setCheckable(true);
        chip->setAutoDefault(false);
        chip->setAccessibleName(chipTexts[i]);
        chipGroup->addButton(chip, i);
        chipLayout->addWidget(chip);
        m_chips[i] = chip;
    }
    layout->addWidget(chipRow);
    connect(chipGroup, &QButtonGroup::buttonClicked, this, &PDFAppOcrPageSelection::onChipClicked);

    connect(modes, &PDFSegmentedControl::currentIndexChanged, this, &PDFAppOcrPageSelection::onModeChanged);
    connect(rangeField, &QLineEdit::editingFinished, this, &PDFAppOcrPageSelection::onRangeEdited);

    if (PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr)
    {
        // The state, the workspace and the model are outside of the subtree of the selection
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::checkedPagesChanged, this, &PDFAppOcrPageSelection::onCheckedPagesChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrPageSelection::onRevisionChanged);
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrPageSelection::onCountsChanged);
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::currentPageChanged, this, &PDFAppOcrPageSelection::onCurrentPageChanged);
    }
    if (model)
    {
        PDFDeferredDeletion::connect(model, &PDFAppOcrPageListModel::countsChanged, this, &PDFAppOcrPageSelection::onCountsChanged);
        if (const PDFAppOcrPageSelectionData* selectionData = getData(workspace))
        {
            model->setListFilter(selectionData->listFilter);
        }
    }

    updateControls();
    updateCounts();
}

PDFAppOcrPageSelection::~PDFAppOcrPageSelection()
{

}

PDFAppOcrPageSelectionData* PDFAppOcrPageSelection::getData(PDFAppOcrWorkspace* workspace)
{
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    return state ? &state->getSessionData<PDFAppOcrPageSelectionData>() : nullptr;
}

QCheckBox* PDFAppOcrPageSelection::getFilterBox(int index) const
{
    return index >= 0 && index < 4 ? m_filters[index].data() : nullptr;
}

QPushButton* PDFAppOcrPageSelection::getChip(PDFAppOcrPageSelectionData::ListFilter filter) const
{
    const int index = int(filter);
    return index >= 0 && index < 4 ? m_chips[index].data() : nullptr;
}

PDFTileRow* PDFAppOcrPageSelection::getChoiceRow(Choice choice) const
{
    if (!m_panel)
    {
        return nullptr;
    }

    // Bounded by the rows of the panel (seven)
    for (const QPointer<PDFTileRow>& row : m_panel->getRows())
    {
        if (row && row->property(PDFAppOcrPageSelectionHelper::CHOICE_PROPERTY).toInt() == int(choice))
        {
            return row.data();
        }
    }
    return nullptr;
}

void PDFAppOcrPageSelection::setShownPages(const std::vector<PDFInteger>& pages)
{
    if (PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data()))
    {
        // At most the pages of the document
        selectionData->shownPages = pages;
        std::sort(selectionData->shownPages.begin(), selectionData->shownPages.end());
        selectionData->shownPages.erase(std::unique(selectionData->shownPages.begin(), selectionData->shownPages.end()), selectionData->shownPages.end());
    }
}

void PDFAppOcrPageSelection::openCheckPages()
{
    using Helper = PDFAppOcrPageSelectionHelper;

    PDFAppOcrWorkspace* workspace = m_workspace.data();
    QToolButton* button = m_checkPagesButton.data();
    if (!workspace || !button || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || !button->isEnabled())
    {
        return;
    }

    // A new panel for each opening (its texts follow the document); the old one is retired
    if (m_panel)
    {
        PDFDeferredDeletion::retire(m_panel.data());
    }

    const PDFOCRDocumentState* state = workspace->getState();
    const bool hasResults = state->hasResults();
    std::set<PDFInteger> shownPages;
    if (const PDFAppOcrPageSelectionData* selectionData = getData(workspace))
    {
        for (const PDFInteger pageIndex : selectionData->shownPages)
        {
            if (pageIndex >= 0 && pageIndex < state->getPageCount())
            {
                shownPages.insert(pageIndex);
            }
        }
    }
    if (shownPages.empty() && workspace->getCurrentPage() >= 0)
    {
        shownPages.insert(workspace->getCurrentPage());
    }

    PDFAppToolPanelPopup* panel = new PDFAppToolPanelPopup(nullptr, PANEL_WIDTH, this);
    panel->setObjectName(QStringLiteral("ocrCheckPagesPanel"));
    m_panel = panel;

    struct Entry
    {
        Choice choice;
        QString title;
        QString description;
        const char* iconName;
        bool isEnabled;
        bool isDividerAfter;
    };

    const QString visibleDescription = shownPages.size() == 1
                                           ? tr("Checks only page %1 shown in the document view").arg(Helper::formatPages(shownPages))
                                           : tr("Checks only pages %1 shown in the document view").arg(Helper::formatPages(shownPages));
    const Entry entries[] =
    {
        { Choice::None, tr("None"), tr("Unchecks all pages"), "select-none", true, false },
        { Choice::Invert, tr("Invert"), tr("Checked pages become unchecked and the other way round"), "select-invert", true, false },
        { Choice::VisiblePages, tr("Visible pages"), visibleDescription, "monitor", !shownPages.empty(), true },
        { Choice::WithoutText, tr("Pages without text"), tr("Checks only pages without text – found automatically, look the result over"), "file", true, false },
        { Choice::WithOwnLayer, tr("Pages with a text layer from PDF4QT"), tr("Checks only pages with a layer written by PDF4QT earlier"), "word-overlay", true, false },
        { Choice::WithErrors, tr("Pages with errors"), hasResults ? tr("Checks only pages whose recognition failed") : tr("Available after the recognition"), "alert-circle", hasResults, false },
        { Choice::ToReview, tr("Pages with words to review"), hasResults ? tr("Checks only pages with words to review") : tr("Available after the recognition"), "ocr-review", hasResults, false }
    };

    for (const Entry& entry : entries)
    {
        PDFTileRow* row = panel->addRow(entry.title, entry.description, QString::fromLatin1(entry.iconName), PDFTileRow::Kind::MenuItem);
        row->setObjectName(QStringLiteral("ocrCheckPagesChoice%1").arg(int(entry.choice)));
        row->setProperty(Helper::CHOICE_PROPERTY, int(entry.choice));
        row->setEnabled(entry.isEnabled);
        connect(row, &PDFTileRow::clicked, this, &PDFAppOcrPageSelection::onChoiceRowClicked);
        if (entry.isDividerAfter)
        {
            panel->addDividerRow();
        }
    }

    // The last call: the panel opens below its button (no nested event loop)
    panel->popup(button, button->mapToGlobal(QPoint(0, button->height())).y() + PDFAppToolToolbar::PANEL_GAP);
}

void PDFAppOcrPageSelection::applyChoice(Choice choice)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFOCRDocumentState* state = workspace->getState();
    const PDFOCRPagePass* pagePass = workspace->getPagePass();
    const PDFInteger pageCount = state->getPageCount();
    if (state->getActivity() == PDFOCRActivity::Applying || !pagePass)
    {
        return;
    }

    // The pages of the choice (each bounded by the pages of the document)
    std::set<PDFInteger> pages;
    switch (choice)
    {
        case Choice::None:
            break;

        case Choice::Invert:
        {
            const std::set<PDFInteger>& checkedPages = state->getCheckedPages();
            for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
            {
                if (checkedPages.count(pageIndex) == 0)
                {
                    pages.insert(pages.end(), pageIndex);
                }
            }
            break;
        }

        case Choice::VisiblePages:
        {
            const PDFAppOcrPageSelectionData* selectionData = getData(workspace);
            if (selectionData &&!selectionData->shownPages.empty())
            {
                pages.insert(selectionData->shownPages.cbegin(), selectionData->shownPages.cend());
            }
            else if (workspace->getCurrentPage() >= 0)
            {
                pages.insert(workspace->getCurrentPage());
            }
            break;
        }

        case Choice::WithoutText:
            pages = pagePass->select(PDFOCRPagePass::Selection::WithoutText);
            break;

        case Choice::WithOwnLayer:
            pages = pagePass->select(PDFOCRPagePass::Selection::WithOwnLayer);
            break;

        case Choice::WithErrors:
            if (!state->hasResults())
            {
                return;
            }
            pages = pagePass->select(PDFOCRPagePass::Selection::WithErrors);
            break;

        case Choice::ToReview:
            if (!state->hasResults())
            {
                return;
            }

            // The rule of the cursor of the review (stage O3): a page with a word not reviewed yet that requires a review
            if (const PDFOCRReviewCursor* cursor = workspace->getReviewCursor())
            {
                const std::vector<PDFInteger> reviewPages = cursor->getPages(PDFOCRReviewFilter::ToReview);
                pages.insert(reviewPages.cbegin(), reviewPages.cend());
            }
            break;
    }

    // A page being recognized keeps its check (its check box is disabled)
    for (const PDFInteger pageIndex : state->getPagesInWork())
    {
        if (state->getCheckedPages().count(pageIndex) > 0)
        {
            pages.insert(pageIndex);
        }
        else
        {
            pages.erase(pageIndex);
        }
    }

    // The last call: the rule of the checks switches the page selection to Range
    state->setCheckedPages(std::move(pages));
}

void PDFAppOcrPageSelection::updateListSelection()
{
    const PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (selectionData && selectionData->mode == PDFAppOcrPageSelectionData::Mode::Selected)
    {
        checkPagesOfMode();
    }
}

void PDFAppOcrPageSelection::noteHandChange(PDFInteger firstPage, int count, bool isChecked)
{
    const PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData || count <= 0)
    {
        return;
    }

    // Frame 8: "Page 4 unchecked by hand – Page selection switched to Range 1–3, 5–48 · Enter in the field applies a typed range"
    QString text;
    if (count == 1)
    {
        text = isChecked ? tr("Page %1 checked by hand").arg(PDFAppLocale::formatNumber(firstPage + 1))
                         : tr("Page %1 unchecked by hand").arg(PDFAppLocale::formatNumber(firstPage + 1));
    }
    else
    {
        text = isChecked ? tr("%Ln pages checked by hand", nullptr, count) : tr("%Ln pages unchecked by hand", nullptr, count);
    }

    const QString range = PDFAppOcrPageSelectionHelper::formatPages(m_workspace->getState()->getCheckedPages());
    if (m_wasSwitched)
    {
        text = tr("%1 – Page selection switched to Range %2 · Enter in the field applies a typed range").arg(text, range);
    }
    else if (selectionData->mode == PDFAppOcrPageSelectionData::Mode::Range)
    {
        text = tr("%1 – Range %2").arg(text, range);
    }
    setStatusText(text);
}

void PDFAppOcrPageSelection::commitPendingValues()
{
    const PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData || !m_rangeField || m_rangeField->text() == selectionData->range)
    {
        return;
    }

    // The last call: the typed range is applied as Enter applies it
    onRangeEdited();
}

QString PDFAppOcrPageSelection::getCountText(int checked, int done, bool hasResults)
{
    // "48 checked" before the first result, "48 checked · 45 done" after it (frames 0, 55)
    const QString checkedText = tr("%Ln checked", nullptr, checked);
    return hasResults ? tr("%1 · %2").arg(checkedText, tr("%Ln done", nullptr, done)) : checkedText;
}

void PDFAppOcrPageSelection::onModeChanged(int index)
{
    PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData || m_isUpdating || index < 0 || index > int(PDFAppOcrPageSelectionData::Mode::Range))
    {
        return;
    }

    selectionData->mode = PDFAppOcrPageSelectionData::Mode(index);
    updateControls();
    setStatusText(QString());

    // The last call
    checkPagesOfMode();
}

void PDFAppOcrPageSelection::onRangeEdited()
{
    PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData || m_isUpdating || !m_rangeField || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Enter or the loss of the focus applies the typed range (only a change of the text)
    const QString text = m_rangeField->text();
    if (text == selectionData->range && selectionData->mode == PDFAppOcrPageSelectionData::Mode::Range)
    {
        return;
    }
    selectionData->range = text;
    selectionData->mode = PDFAppOcrPageSelectionData::Mode::Range;
    updateControls();
    setStatusText(QString());

    // The last call
    checkPagesOfMode();
}

void PDFAppOcrPageSelection::onFilterToggled()
{
    PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData || m_isUpdating)
    {
        return;
    }

    selectionData->isEven = m_filters[0] && m_filters[0]->isChecked();
    selectionData->isOdd = m_filters[1] && m_filters[1]->isChecked();
    selectionData->isPortrait = m_filters[2] && m_filters[2]->isChecked();
    selectionData->isLandscape = m_filters[3] && m_filters[3]->isChecked();
    setStatusText(QString());

    // The last call
    checkPagesOfMode();
}

void PDFAppOcrPageSelection::onChipClicked(QAbstractButton* button)
{
    using Filter = PDFAppOcrPageSelectionData::ListFilter;

    PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData || !button || m_isUpdating || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const int index = button->property(PDFAppOcrPageSelectionHelper::FILTER_PROPERTY).toInt();
    if (index < 0 || index > int(Filter::ToReview))
    {
        return;
    }
    selectionData->listFilter = Filter(index);

    // The status (frame 9): the pages of the chip and why
    QString text;
    if (m_model)
    {
        const std::vector<PDFInteger>& pages = m_model->getChipPages(selectionData->listFilter);
        const std::set<PDFInteger> pageSet(pages.cbegin(), pages.cend());
        switch (selectionData->listFilter)
        {
            case Filter::All:
                break;

            case Filter::Skipped:
            {
                // At most MAXIMUM_STATUS_PAGES pages are named
                QStringList reasons;
                for (const PDFInteger pageIndex : pages)
                {
                    if (reasons.size() >= MAXIMUM_STATUS_PAGES)
                    {
                        reasons << tr("%Ln more", nullptr, int(pages.size()) - MAXIMUM_STATUS_PAGES);
                        break;
                    }
                    reasons << PDFAppOcrPageSelectionHelper::getSkipReasonText(pageIndex, m_model->getForecast(pageIndex));
                }
                text = reasons.isEmpty() ? QString() : tr("Will be skipped: %1").arg(reasons.join(QStringLiteral(", ")));
                break;
            }

            case Filter::Attention:
                text = pages.empty() ? QString() : tr("Attention: %1").arg(PDFAppOcrPageSelectionHelper::formatPages(pageSet));
                break;

            case Filter::ToReview:
                text = pages.empty() ? QString() : tr("To review: %1").arg(PDFAppOcrPageSelectionHelper::formatPages(pageSet));
                break;
        }
    }

    QPointer<PDFAppOcrPageSelection> self(this);
    if (m_model)
    {
        // The list is reset with the rows of the chip
        m_model->setListFilter(selectionData->listFilter);
    }
    if (self)
    {
        updateCounts();
        setStatusText(text);
    }
}

void PDFAppOcrPageSelection::onCheckPagesClicked()
{
    openCheckPages();
}

void PDFAppOcrPageSelection::onChoiceRowClicked()
{
    const PDFTileRow* row = qobject_cast<const PDFTileRow*>(sender());
    if (!row)
    {
        return;
    }

    // The panel closes first, the change of the checks is the last thing
    const Choice choice = Choice(row->property(PDFAppOcrPageSelectionHelper::CHOICE_PROPERTY).toInt());
    if (m_panel)
    {
        m_panel->close();
    }
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    applyChoice(choice);
}

void PDFAppOcrPageSelection::onCheckedPagesChanged()
{
    QPointer<PDFAppOcrPageSelection> self(this);
    if (!m_isUpdating)
    {
        // A change from outside of the mode: a row, Space, Check Pages, the result card
        m_wasSwitched = followCheckedPages();
        if (m_wasSwitched)
        {
            // Frame 58: "Pages 8 and 10 checked – Page selection switched to Range 8, 10"
            const std::set<PDFInteger>& checkedPages = m_workspace->getState()->getCheckedPages();
            const QString pagesText = checkedPages.empty() ? tr("No page checked") : tr("%1 checked").arg(PDFAppOcrPageSelectionHelper::formatPageCount(checkedPages));
            setStatusText(tr("%1 – Page selection switched to Range %2").arg(pagesText, PDFAppOcrPageSelectionHelper::formatPages(checkedPages)));
        }
    }
    if (self)
    {
        updateCounts();
    }
}

void PDFAppOcrPageSelection::onRevisionChanged()
{
    PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData || m_workspace->isShutDown())
    {
        return;
    }

    // The selection of the list stays by index as the checks of Range do (R10c-3): pages the revision
    // does not have are dropped (bounded by the pages of the selection)
    const PDFInteger pageCount = m_workspace->getState()->getPageCount();
    std::vector<PDFInteger> keptSelection;
    for (const PDFInteger pageIndex : selectionData->listSelection)
    {
        if (pageIndex >= 0 && pageIndex < pageCount)
        {
            keptSelection.push_back(pageIndex);
        }
    }
    selectionData->listSelection = std::move(keptSelection);

    if (selectionData->mode == PDFAppOcrPageSelectionData::Mode::Range)
    {
        // The checks of the state stay (by index, pages the revision does not have are dropped): the text says them
        selectionData->range = PDFAppOcrPageSelectionRules::formatRange(m_workspace->getState()->getCheckedPages());
        updateControls();
        updateCounts();
        return;
    }

    // All, Current and Selected are rules: the pages of the mode again (the last call)
    checkPagesOfMode();
}

void PDFAppOcrPageSelection::onCurrentPageChanged()
{
    const PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (selectionData && selectionData->mode == PDFAppOcrPageSelectionData::Mode::Current)
    {
        checkPagesOfMode();
    }
}

void PDFAppOcrPageSelection::onCountsChanged()
{
    updateCounts();
}

void PDFAppOcrPageSelection::onThemeChanged()
{
    if (m_statusIcon)
    {
        m_statusIcon->setPixmap(PDFThemeIcons::getIcon(QStringLiteral("check-circle")).pixmap(QSize(14, 14), devicePixelRatioF()));
    }
}

void PDFAppOcrPageSelection::checkPagesOfMode()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppOcrPageSelectionData* selectionData = getData(workspace);
    if (!selectionData || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFOCRDocumentState* state = workspace->getState();
    if (state->getActivity() == PDFOCRActivity::Applying)
    {
        return;
    }

    const PDFDocument* document = state->getEnvironment() ? state->getEnvironment()->getDocument() : nullptr;
    PDFAppOcrPageSelectionRules::Result result = PDFAppOcrPageSelectionRules::computePages(*selectionData, state->getPageCount(), workspace->getCurrentPage(), document);

    // The error of the range is shown at the field (an invalid range checks nothing)
    if (m_rangeError)
    {
        m_rangeError->setText(result.error);
        m_rangeError->setVisible(!result.error.isEmpty() && selectionData->mode == PDFAppOcrPageSelectionData::Mode::Range);
    }
    if (m_rangeField)
    {
        PDFWidgetStyleProperties::set(m_rangeField.data(), PDFWidgetStyleProperties::INVALID, !result.error.isEmpty());
        m_rangeField->setAccessibleDescription(result.error);
    }

    // A page being recognized keeps its check
    for (const PDFInteger pageIndex : state->getPagesInWork())
    {
        if (state->getCheckedPages().count(pageIndex) > 0)
        {
            result.pages.insert(pageIndex);
        }
        else
        {
            result.pages.erase(pageIndex);
        }
    }

    // The state emits; the rule of the checks does not run for the selection's own change
    QPointer<PDFAppOcrPageSelection> self(this);
    m_isUpdating = true;
    m_wasSwitched = false;
    state->setCheckedPages(std::move(result.pages));
    if (self)
    {
        m_isUpdating = false;
        updateCounts();
    }
}

bool PDFAppOcrPageSelection::followCheckedPages()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppOcrPageSelectionData* selectionData = getData(workspace);
    if (!selectionData || workspace->isShutDown())
    {
        return false;
    }

    const PDFOCRDocumentState* state = workspace->getState();
    const std::set<PDFInteger>& checkedPages = state->getCheckedPages();
    const PDFDocument* document = state->getEnvironment() ? state->getEnvironment()->getDocument() : nullptr;
    const PDFAppOcrPageSelectionRules::Result result = PDFAppOcrPageSelectionRules::computePages(*selectionData, state->getPageCount(), workspace->getCurrentPage(), document);
    if (result.isValid() && result.pages == checkedPages)
    {
        return false;
    }

    // The checks are the user's now: Range with their text, no filter
    const bool isSwitched = selectionData->mode != PDFAppOcrPageSelectionData::Mode::Range || selectionData->isEven || selectionData->isOdd || selectionData->isPortrait || selectionData->isLandscape;
    selectionData->mode = PDFAppOcrPageSelectionData::Mode::Range;
    selectionData->range = PDFAppOcrPageSelectionRules::formatRange(checkedPages);
    selectionData->isEven = false;
    selectionData->isOdd = false;
    selectionData->isPortrait = false;
    selectionData->isLandscape = false;
    if (m_rangeError)
    {
        m_rangeError->hide();
    }
    if (m_rangeField)
    {
        PDFWidgetStyleProperties::set(m_rangeField.data(), PDFWidgetStyleProperties::INVALID, false);
        m_rangeField->setAccessibleDescription(QString());
    }
    updateControls();
    return isSwitched;
}

void PDFAppOcrPageSelection::updateControls()
{
    const PDFAppOcrPageSelectionData* selectionData = getData(m_workspace.data());
    if (!selectionData)
    {
        return;
    }

    // The controls show the session data (their own signals do not write it back)
    const bool wasUpdating = m_isUpdating;
    m_isUpdating = true;
    if (m_modes)
    {
        m_modes->setCurrentIndex(int(selectionData->mode));
    }
    if (m_rangeField)
    {
        if (m_rangeField->text() != selectionData->range)
        {
            m_rangeField->setText(selectionData->range);
        }
        m_rangeField->setVisible(selectionData->mode == PDFAppOcrPageSelectionData::Mode::Range);
    }
    if (m_rangeError && selectionData->mode != PDFAppOcrPageSelectionData::Mode::Range)
    {
        m_rangeError->hide();
    }
    const bool filters[4] = { selectionData->isEven, selectionData->isOdd, selectionData->isPortrait, selectionData->isLandscape };
    for (int i = 0; i < 4; ++i)
    {
        if (m_filters[i])
        {
            m_filters[i]->setChecked(filters[i]);
        }
    }
    m_isUpdating = wasUpdating;
}

void PDFAppOcrPageSelection::updateCounts()
{
    using Filter = PDFAppOcrPageSelectionData::ListFilter;

    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppOcrPageSelectionData* selectionData = getData(workspace);
    if (!selectionData || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFOCRDocumentState* state = workspace->getState();
    const bool hasResults = state->hasResults();
    const PDFAppOcrPageListModel::Counts counts = m_model ? m_model->getCounts() : PDFAppOcrPageListModel::Counts();
    const int pageCount = int(qBound(PDFInteger(0), state->getPageCount(), PDFInteger(std::numeric_limits<int>::max())));
    const int checkedCount = int(qMin<size_t>(state->getCheckedPages().size(), size_t(std::numeric_limits<int>::max())));

    // The status line (item 1)
    if (m_status)
    {
        const QString text = getCountText(checkedCount, counts.done, hasResults);
        m_status->setText(text);
        m_status->setAccessibleName(text);
    }

    // Check Pages is disabled while the apply runs
    if (m_checkPagesButton)
    {
        m_checkPagesButton->setEnabled(!workspace->isShutDown() && state->getActivity() != PDFOCRActivity::Applying);
    }

    // The chips (item 3): All; "Will be skipped" before the first result, "Attention" and "To review" after it
    const int chipCounts[4] = { pageCount, counts.skipped, counts.attention, counts.toReview };
    const bool chipShown[4] = { true,
                                !hasResults && (counts.skipped > 0 || selectionData->listFilter == Filter::Skipped),
                                hasResults && (counts.attention > 0 || selectionData->listFilter == Filter::Attention),
                                hasResults && (counts.toReview > 0 || selectionData->listFilter == Filter::ToReview) };
    if (!chipShown[int(selectionData->listFilter)])
    {
        // The chip of the filter is gone (the first result came): all pages again
        selectionData->listFilter = Filter::All;
        if (m_model)
        {
            m_model->setListFilter(Filter::All);
        }
    }
    for (int i = 0; i < 4; ++i)
    {
        QPushButton* chip = m_chips[i].data();
        if (!chip)
        {
            continue;
        }
        if (chip->property(PDFWidgetStyleProperties::CHIP_COUNT).toInt() != chipCounts[i])
        {
            PDFWidgetStyleProperties::set(chip, PDFWidgetStyleProperties::CHIP_COUNT, chipCounts[i]);
            chip->updateGeometry();
        }
        chip->setAccessibleDescription(chipCounts[i] == 1 ? tr("1 page") : tr("%Ln pages", nullptr, chipCounts[i]));
        chip->setVisible(chipShown[i]);
        chip->setChecked(int(selectionData->listFilter) == i);
    }

    // The footer (item 5): under a chip other than All (frame 9)
    if (PDFLabel* footer = m_footer.data())
    {
        QString text;
        switch (selectionData->listFilter)
        {
            case Filter::All:
                break;

            case Filter::Skipped:
                text = (pageCount == 1 ? tr("%1 of 1 page will be skipped") : tr("%1 of %Ln pages will be skipped", nullptr, pageCount)).arg(PDFAppLocale::formatNumber(counts.skipped));
                break;

            case Filter::Attention:
                text = pageCount == 1 ? tr("%1 of 1 page needs attention") : (counts.attention == 1 ? tr("%1 of %Ln pages needs attention", nullptr, pageCount) : tr("%1 of %Ln pages need attention", nullptr, pageCount));
                text = text.arg(PDFAppLocale::formatNumber(counts.attention));
                break;

            case Filter::ToReview:
                text = pageCount == 1 ? tr("%1 of 1 page has words to review") : (counts.toReview == 1 ? tr("%1 of %Ln pages has words to review", nullptr, pageCount) : tr("%1 of %Ln pages have words to review", nullptr, pageCount));
                text = text.arg(PDFAppLocale::formatNumber(counts.toReview));
                break;
        }
        footer->setText(text);
        footer->setVisible(!text.isEmpty());
    }
}

void PDFAppOcrPageSelection::setStatusText(const QString& text)
{
    if (m_statusText == text)
    {
        return;
    }
    m_statusText = text;
    Q_EMIT statusTextChanged();
}

}   // namespace pdf

#include "moc_pdfappocrpageselection.cpp"
