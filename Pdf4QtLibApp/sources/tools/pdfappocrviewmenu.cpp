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

#include "pdfappocrviewmenu.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfapptooltoolbar.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolgui.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"

#include <QEvent>
#include <QPainter>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace pdf
{

// -------------------------------------------------------------------------
// PDFAppOcrViewOptions
// -------------------------------------------------------------------------

PDFAppOcrViewOptions::PDFAppOcrViewOptions(QObject* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("ocrViewOptions"));
}

PDFAppOcrViewOptions::~PDFAppOcrViewOptions()
{

}

PDFAppOcrViewOptions* PDFAppOcrViewOptions::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace)
    {
        return nullptr;
    }

    if (PDFAppOcrViewOptions* options = workspace->findChild<PDFAppOcrViewOptions*>(QString(), Qt::FindDirectChildrenOnly))
    {
        return options;
    }

    // One per open tool; nothing is created for a tool, which ends
    if (workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }
    return new PDFAppOcrViewOptions(workspace);
}

void PDFAppOcrViewOptions::setView(PDFAppOcrPageView view)
{
    if (m_view != view)
    {
        m_view = view;
        Q_EMIT changed();
    }
}

void PDFAppOcrViewOptions::setMarkWordsToReview(bool isOn)
{
    if (m_marks.markWordsToReview != isOn)
    {
        m_marks.markWordsToReview = isOn;
        Q_EMIT changed();
    }
}

void PDFAppOcrViewOptions::setOutlineAllWords(bool isOn)
{
    if (m_marks.outlineAllWords != isOn)
    {
        m_marks.outlineAllWords = isOn;
        Q_EMIT changed();
    }
}

void PDFAppOcrViewOptions::setShowRegions(bool isOn)
{
    if (m_isShowRegions != isOn)
    {
        m_isShowRegions = isOn;
        Q_EMIT changed();
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrViewLegend
// -------------------------------------------------------------------------

PDFAppOcrViewLegend::PDFAppOcrViewLegend(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("ocrViewLegend"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    // The order of the frame; a row of a stage not built is left out (no control: a picture)
    for (const PDFAppOcrLegendItem item : { PDFAppOcrLegendItem::WordToReview,
                                            PDFAppOcrLegendItem::MustReview,
                                            PDFAppOcrLegendItem::CorrectedWord,
                                            PDFAppOcrLegendItem::NotInDictionary,
                                            PDFAppOcrLegendItem::NotText,
                                            PDFAppOcrLegendItem::SelectedWord,
                                            PDFAppOcrLegendItem::ConfirmedWord,
                                            PDFAppOcrLegendItem::RegionToRecognize,
                                            PDFAppOcrLegendItem::ExcludedRegion })
    {
        if (item == PDFAppOcrLegendItem::SelectedWord && !PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ReviewTab))
        {
            continue;
        }
        if ((item == PDFAppOcrLegendItem::RegionToRecognize || item == PDFAppOcrLegendItem::ExcludedRegion) && !PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::RegionsMenu))
        {
            continue;
        }
        m_items.push_back(item);
    }

    updateTexts();
}

PDFAppOcrViewLegend::~PDFAppOcrViewLegend()
{

}

QString PDFAppOcrViewLegend::getItemText(PDFAppOcrLegendItem item)
{
    switch (item)
    {
        case PDFAppOcrLegendItem::WordToReview:
            return tr("Word to review");
        case PDFAppOcrLegendItem::MustReview:
            return tr("Must be reviewed before it is written");
        case PDFAppOcrLegendItem::CorrectedWord:
            return tr("Corrected word");
        case PDFAppOcrLegendItem::NotInDictionary:
            return tr("Not in the dictionary");
        case PDFAppOcrLegendItem::NotText:
            return tr("Not text");
        case PDFAppOcrLegendItem::SelectedWord:
            return tr("Selected word");
        case PDFAppOcrLegendItem::ConfirmedWord:
            return tr("Confirmed word (Outline all words)");
        case PDFAppOcrLegendItem::RegionToRecognize:
            return tr("Region to recognize");
        case PDFAppOcrLegendItem::ExcludedRegion:
            return tr("Excluded region");
    }
    return QString();
}

QRectF PDFAppOcrViewLegend::getSwatchRect(int row) const
{
    // The swatch at the leading side of its row
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const qreal x = isRightToLeft ? width() - SIDE_PADDING - SWATCH_WIDTH : SIDE_PADDING;
    const qreal y = row * ROW_HEIGHT + (ROW_HEIGHT - SWATCH_HEIGHT) * 0.5;
    return QRectF(x, y, SWATCH_WIDTH, SWATCH_HEIGHT);
}

QSize PDFAppOcrViewLegend::sizeHint() const
{
    return QSize(PDFAppOcrViewPanel::PANEL_WIDTH - 2 * PDFAppToolPanelPopup::PADDING, int(m_items.size()) * ROW_HEIGHT);
}

QSize PDFAppOcrViewLegend::minimumSizeHint() const
{
    return QSize(SIDE_PADDING * 2 + SWATCH_WIDTH + SWATCH_GAP, int(m_items.size()) * ROW_HEIGHT);
}

void PDFAppOcrViewLegend::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    const QFont font = PDFThemeFonts::getFont(QFont::Normal, 13);
    const QColor textColor = PDFStylePainter::color(PDFThemeColors::TextPrimary);
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    const int flags = int(QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter));

    // Bounded by the rows of the legend
    for (int row = 0; row < int(m_items.size()); ++row)
    {
        const QRectF swatch = getSwatchRect(row);
        PDFAppOcrWordMarks::paintLegendSwatch(&painter, swatch, m_items[size_t(row)]);

        const qreal textWidth = width() - 2 * SIDE_PADDING - SWATCH_WIDTH - SWATCH_GAP;
        const qreal textX = isRightToLeft ? SIDE_PADDING : swatch.right() + SWATCH_GAP;
        const QRectF textRect(textX, row * ROW_HEIGHT, qMax<qreal>(0.0, textWidth), ROW_HEIGHT);
        PDFStylePainter::text(&painter, textRect, flags, getItemText(m_items[size_t(row)]), font, textColor);
    }
}

void PDFAppOcrViewLegend::changeEvent(QEvent* event)
{
    BaseClass::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
    {
        updateTexts();
        update();
    }
    else if (event->type() == QEvent::LayoutDirectionChange)
    {
        update();
    }
}

void PDFAppOcrViewLegend::updateTexts()
{
    QStringList texts;
    for (const PDFAppOcrLegendItem item : m_items)
    {
        texts << getItemText(item);
    }
    setAccessibleName(tr("Legend"));
    setAccessibleDescription(texts.join(QStringLiteral(", ")));
}

// -------------------------------------------------------------------------
// PDFAppOcrViewPanel
// -------------------------------------------------------------------------

class PDFAppOcrViewMenuHelper
{
public:
    PDFAppOcrViewMenuHelper() = delete;

    /// The property of a view row with its view
    static constexpr const char* VIEW_PROPERTY = "ocrPageView";
};

PDFAppOcrViewPanel::PDFAppOcrViewPanel(PDFAppOcrViewOptions* options, PDFAppDocumentView* view, QWidget* parent) :
    BaseClass(view, PANEL_WIDTH, parent),
    m_options(options)
{
    setObjectName(QStringLiteral("ocrViewPanel"));
    setAccessibleName(tr("View"));

    // The views: one of them (frame convert-ocr-menus-view)
    struct ViewRow
    {
        PDFAppOcrPageView view;
        QString objectName;
        QString description;
        QString iconName;
    };
    const ViewRow viewRows[] = {
        { PDFAppOcrPageView::Original, QStringLiteral("ocrView-original"), tr("The page as it is in the PDF"), QStringLiteral("file") },
        { PDFAppOcrPageView::Working, QStringLiteral("ocrView-working"), tr("Image the engine recognizes, after preprocessing"), QStringLiteral("image") },
        { PDFAppOcrPageView::SideBySide, QStringLiteral("ocrView-sideBySide"), tr("Original and working image, zoom synchronized"), QStringLiteral("view-split") },
    };
    for (const ViewRow& viewRow : viewRows)
    {
        PDFTileRow* row = addRow(PDFAppOcrViewMenu::getViewTitle(viewRow.view), viewRow.description, viewRow.iconName, PDFTileRow::Kind::MenuItem);
        row->setObjectName(viewRow.objectName);
        row->setProperty(PDFAppOcrViewMenuHelper::VIEW_PROPERTY, int(viewRow.view));
        row->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Exclusive);
        connect(row, &PDFTileRow::clicked, this, &PDFAppOcrViewPanel::onViewRowClicked);
        m_viewRows[viewRow.view] = row;
    }

    // The marks: each on or off
    addDividerRow();
    PDFTileRow* markWords = addRow(tr("Mark words to review"), tr("Words to review, corrected words and not text"), QStringLiteral("word-overlay"), PDFTileRow::Kind::MenuItem);
    markWords->setObjectName(QStringLiteral("ocrView-markWords"));
    markWords->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Toggle);
    connect(markWords, &PDFTileRow::clicked, this, &PDFAppOcrViewPanel::onMarkWordsClicked);
    m_markWordsRow = markWords;

    PDFTileRow* outlineWords = addRow(tr("Outline all words"), tr("A thin outline of every word, to check the segmentation"), QStringLiteral("square"), PDFTileRow::Kind::MenuItem);
    outlineWords->setObjectName(QStringLiteral("ocrView-outlineWords"));
    outlineWords->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Toggle);
    connect(outlineWords, &PDFTileRow::clicked, this, &PDFAppOcrViewPanel::onOutlineWordsClicked);
    m_outlineWordsRow = outlineWords;

    // The regions are drawn by stage O4: the row is hidden until then (the rule of the hidden controls)
    PDFTileRow* showRegions = addRow(tr("Show regions"), tr("Recognized and excluded regions"), QStringLiteral("regions"), PDFTileRow::Kind::MenuItem);
    showRegions->setObjectName(QStringLiteral("ocrView-showRegions"));
    showRegions->setSelectionBehavior(PDFComponentButton::SelectionBehavior::Toggle);
    connect(showRegions, &PDFTileRow::clicked, this, &PDFAppOcrViewPanel::onShowRegionsClicked);
    PDFAppOcrFeatures::apply(showRegions, PDFAppOcrFeature::RegionsMenu);
    m_showRegionsRow = showRegions;

    // The legend
    addDividerRow();
    addGroupCaption(tr("LEGEND"));
    PDFAppOcrViewLegend* legend = new PDFAppOcrViewLegend(this);
    getContentLayout()->addWidget(legend);
    m_legend = legend;

    if (options)
    {
        // The options are a child of the workspace: a foreign sender
        PDFDeferredDeletion::connect(options, &PDFAppOcrViewOptions::changed, this, &PDFAppOcrViewPanel::onOptionsChanged);
    }
    updateRows();
}

PDFAppOcrViewPanel::~PDFAppOcrViewPanel()
{

}

PDFTileRow* PDFAppOcrViewPanel::getViewRow(PDFAppOcrPageView view) const
{
    auto it = m_viewRows.find(view);
    return it != m_viewRows.cend() ? it->second.data() : nullptr;
}

void PDFAppOcrViewPanel::onViewRowClicked()
{
    PDFTileRow* row = qobject_cast<PDFTileRow*>(sender());
    PDFAppOcrViewOptions* options = m_options.data();
    if (!row || !options || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The options emit; the slots of the canvas and of this panel follow (the panel stays open)
    options->setView(static_cast<PDFAppOcrPageView>(row->property(PDFAppOcrViewMenuHelper::VIEW_PROPERTY).toInt()));
}

void PDFAppOcrViewPanel::onMarkWordsClicked()
{
    if (PDFAppOcrViewOptions* options = m_options.data(); options && !PDFDeferredDeletion::isRetired(this))
    {
        options->setMarkWordsToReview(!options->isMarkWordsToReview());
    }
}

void PDFAppOcrViewPanel::onOutlineWordsClicked()
{
    if (PDFAppOcrViewOptions* options = m_options.data(); options && !PDFDeferredDeletion::isRetired(this))
    {
        options->setOutlineAllWords(!options->isOutlineAllWords());
    }
}

void PDFAppOcrViewPanel::onShowRegionsClicked()
{
    if (PDFAppOcrViewOptions* options = m_options.data(); options && !PDFDeferredDeletion::isRetired(this))
    {
        options->setShowRegions(!options->isShowRegions());
    }
}

void PDFAppOcrViewPanel::onOptionsChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateRows();
    }
}

void PDFAppOcrViewPanel::updateRows()
{
    // The rows show the options also after a click, which toggled a row by itself
    const PDFAppOcrViewOptions* options = m_options.data();
    const PDFAppOcrPageView view = options ? options->getView() : PDFAppOcrPageView::Original;
    for (const auto& [rowView, row] : m_viewRows)
    {
        if (row)
        {
            row->setChecked(rowView == view);
        }
    }
    if (m_markWordsRow)
    {
        m_markWordsRow->setChecked(options ? options->isMarkWordsToReview() : true);
    }
    if (m_outlineWordsRow)
    {
        m_outlineWordsRow->setChecked(options && options->isOutlineAllWords());
    }
    if (m_showRegionsRow)
    {
        m_showRegionsRow->setChecked(options ? options->isShowRegions() : true);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrViewMenuContribution
// -------------------------------------------------------------------------

PDFAppOcrViewMenuContribution::~PDFAppOcrViewMenuContribution()
{

}

PDFAppOcrFeature PDFAppOcrViewMenuContribution::getFeature() const
{
    return PDFAppOcrFeature::ViewMenu;
}

void PDFAppOcrViewMenuContribution::attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const
{
    if (!button || !workspace || workspace->isShutDown())
    {
        return;
    }

    // The panel is a child of the button (closed with the toolbar); the toolbar opens it
    const PDFAppToolHost* host = gui ? gui->getHost() : nullptr;
    PDFAppOcrViewPanel* panel = new PDFAppOcrViewPanel(PDFAppOcrViewOptions::get(workspace), host ? host->getView() : nullptr, button);
    if (PDFAppToolToolbar* toolbar = gui ? gui->getToolbar() : nullptr)
    {
        toolbar->addPanel(button, panel);
    }
}

PDFAppOcrViewPanel* PDFAppOcrViewMenuContribution::getPanel(QToolButton* button)
{
    return button ? button->findChild<PDFAppOcrViewPanel*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

// -------------------------------------------------------------------------
// PDFAppOcrViewMenu
// -------------------------------------------------------------------------

QString PDFAppOcrViewMenu::getStatusHint()
{
    return tr("View · zoom with + and −, 0 fits the page, Ctrl+wheel zooms at the pointer");
}

QString PDFAppOcrViewMenu::getViewTitle(PDFAppOcrPageView view)
{
    switch (view)
    {
        case PDFAppOcrPageView::Original:
            return tr("Original page");
        case PDFAppOcrPageView::Working:
            return tr("Working image");
        case PDFAppOcrPageView::SideBySide:
            return tr("Side by side");
    }
    return QString();
}

}   // namespace pdf

#include "moc_pdfappocrviewmenu.cpp"
