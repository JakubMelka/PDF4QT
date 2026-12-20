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

#include "pdfappocrwordmarks.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"

#include <QLineF>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

namespace pdf
{

/// The pens and brushes of one paint (made once per paint, not per word)
class PDFAppOcrWordMarkPalette
{
public:
    PDFAppOcrWordMarkPalette();

    QPen reviewPen;
    QBrush reviewBrush;
    QPen notTextPen;
    QPen correctedPen;
    QBrush correctedBrush;
    QPen dictionaryPen;
    QPen confirmedOutlinePen;
    QPen outlinePen;
    QBrush badgeBrush;
    QPen badgeMarkPen;
    QPen selectedPen;
    QBrush selectedBrush;
    QPen regionPen;
    QPen excludedRegionPen;

    /// The fills are the hue of the mark over the page (the page shows through)
    static constexpr int FILL_ALPHA = 40;
};

PDFAppOcrWordMarkPalette::PDFAppOcrWordMarkPalette()
{
    const QColor amber = PDFStylePainter::color(PDFThemeColors::AccentAmberIcon);
    QColor amberFill = amber;
    amberFill.setAlpha(FILL_ALPHA);

    reviewPen = QPen(amber, 1.0, Qt::DashLine);
    reviewPen.setCosmetic(true);
    reviewBrush = QBrush(amberFill);

    notTextPen = QPen(PDFStylePainter::color(PDFThemeColors::AccentNeutralIcon), 1.0, Qt::DashLine);
    notTextPen.setCosmetic(true);

    const QColor blue = PDFStylePainter::color(PDFThemeColors::AccentBlueIcon);
    correctedPen = QPen(blue, 1.5, Qt::SolidLine, Qt::FlatCap);
    correctedPen.setCosmetic(true);
    correctedBrush = QBrush(blue);

    dictionaryPen = QPen(PDFStylePainter::color(PDFThemeColors::AccentRedIcon), 1.5, Qt::DotLine, Qt::FlatCap);
    dictionaryPen.setCosmetic(true);

    confirmedOutlinePen = QPen(PDFStylePainter::color(PDFThemeColors::AccentGreenIcon), 1.0);
    confirmedOutlinePen.setCosmetic(true);
    outlinePen = QPen(PDFStylePainter::color(PDFThemeColors::AccentNeutralBorderStrong), 1.0);
    outlinePen.setCosmetic(true);

    badgeBrush = QBrush(amber);
    badgeMarkPen = QPen(PDFStylePainter::color(PDFThemeColors::IconOnAccent), 1.5, Qt::SolidLine, Qt::RoundCap);
    badgeMarkPen.setCosmetic(true);

    const QColor accent = PDFStylePainter::color(PDFThemeColors::BorderFocus);
    QColor accentFill = accent;
    accentFill.setAlpha(FILL_ALPHA);
    selectedPen = QPen(accent, 2.0);
    selectedPen.setCosmetic(true);
    selectedBrush = QBrush(accentFill);

    regionPen = PDFAppOcrWordMarks::getRegionPen(false);
    excludedRegionPen = PDFAppOcrWordMarks::getRegionPen(true);
}

QPen PDFAppOcrWordMarks::getRegionPen(bool isExcluded)
{
    QPen pen = isExcluded ? QPen(PDFStylePainter::color(PDFThemeColors::AccentRedIcon), 1.5, Qt::DashLine) : QPen(PDFStylePainter::color(PDFThemeColors::AccentBlueIcon), 1.5);
    pen.setCosmetic(true);
    return pen;
}

class PDFAppOcrWordMarksHelper
{
public:
    PDFAppOcrWordMarksHelper() = delete;

    /// Paints the marks of one word, whose quad is \p polygon in the device (bottom-left,
    /// bottom-right, top-right, top-left of its writing direction). \returns something was drawn
    static bool paintWord(QPainter* painter, const QPolygonF& polygon, const PDFAppOcrWordMarkSet& marks, const PDFAppOcrWordMarkOptions& options, const PDFAppOcrWordMarkPalette& palette);

    /// The line along the bottom edge of the polygon, \p offset device pixels outside of it
    static QLineF getUnderline(const QPolygonF& polygon, qreal offset);

    /// The unit vector along the bottom edge (the writing direction); (1, 0) for a degenerated edge
    static QPointF getDirection(const QPolygonF& polygon);

    static void paintBadge(QPainter* painter, const QPolygonF& polygon, const PDFAppOcrWordMarkPalette& palette);
    static void paintCornerTriangle(QPainter* painter, const QPolygonF& polygon, const PDFAppOcrWordMarkPalette& palette);
};

QPointF PDFAppOcrWordMarksHelper::getDirection(const QPolygonF& polygon)
{
    const QPointF edge = polygon[1] - polygon[0];
    const qreal length = QLineF(polygon[0], polygon[1]).length();
    return length > 0.0 ? edge / length : QPointF(1.0, 0.0);
}

QLineF PDFAppOcrWordMarksHelper::getUnderline(const QPolygonF& polygon, qreal offset)
{
    // The normal of the bottom edge, which points away from the top edge
    const QPointF direction = getDirection(polygon);
    QPointF normal(-direction.y(), direction.x());
    if (QPointF::dotProduct(normal, polygon[3] - polygon[0]) > 0.0)
    {
        normal = -normal;
    }
    return QLineF(polygon[0] + normal * offset, polygon[1] + normal * offset);
}

void PDFAppOcrWordMarksHelper::paintBadge(QPainter* painter, const QPolygonF& polygon, const PDFAppOcrWordMarkPalette& palette)
{
    // The round "!" left of the word in its writing direction, centered on its leading edge
    const QPointF direction = getDirection(polygon);
    const QPointF leadingCenter = (polygon[0] + polygon[3]) * 0.5;
    const qreal radius = PDFAppOcrWordMarks::BADGE_SIZE * 0.5;
    const QPointF center = leadingCenter - direction * (radius + 2.0);

    painter->setPen(Qt::NoPen);
    painter->setBrush(palette.badgeBrush);
    painter->drawEllipse(center, radius, radius);

    painter->setPen(palette.badgeMarkPen);
    painter->drawLine(center + QPointF(0.0, -radius * 0.55), center + QPointF(0.0, radius * 0.15));
    painter->drawPoint(center + QPointF(0.0, radius * 0.5));
}

void PDFAppOcrWordMarksHelper::paintCornerTriangle(QPainter* painter, const QPolygonF& polygon, const PDFAppOcrWordMarkPalette& palette)
{
    // A small triangle in the top left corner of the word (its writing direction)
    const QPointF origin = polygon[3];
    const QPointF toRight = polygon[2] - polygon[3];
    const QPointF toBottom = polygon[0] - polygon[3];
    const qreal rightLength = QLineF(QPointF(), toRight).length();
    const qreal bottomLength = QLineF(QPointF(), toBottom).length();
    const qreal size = qMin<qreal>(6.0, qMin(rightLength, bottomLength) * 0.5);
    if (size < 1.0)
    {
        return;
    }

    painter->setPen(Qt::NoPen);
    painter->setBrush(palette.correctedBrush);
    painter->drawPolygon(QPolygonF({ origin, origin + toRight / rightLength * size, origin + toBottom / bottomLength * size }));
}

bool PDFAppOcrWordMarksHelper::paintWord(QPainter* painter, const QPolygonF& polygon, const PDFAppOcrWordMarkSet& marks, const PDFAppOcrWordMarkOptions& options, const PDFAppOcrWordMarkPalette& palette)
{
    bool isDrawn = false;
    bool hasBox = false;

    if (options.markWordsToReview)
    {
        if (marks.isNotText)
        {
            painter->setPen(palette.notTextPen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPolygon(polygon);
            painter->drawLine(polygon[0], polygon[2]);
            painter->drawLine(polygon[1], polygon[3]);
            hasBox = true;
        }
        else if (marks.isToReview || marks.isMustReview)
        {
            painter->setPen(palette.reviewPen);
            painter->setBrush(palette.reviewBrush);
            painter->drawPolygon(polygon);
            hasBox = true;
        }
    }

    if (options.outlineAllWords && !hasBox)
    {
        painter->setPen(marks.isConfirmed ? palette.confirmedOutlinePen : palette.outlinePen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPolygon(polygon);
        isDrawn = true;
    }

    if (options.markWordsToReview)
    {
        if (marks.isCorrected)
        {
            painter->setPen(palette.correctedPen);
            painter->drawLine(getUnderline(polygon, 1.5));
            paintCornerTriangle(painter, polygon, palette);
            isDrawn = true;
        }

        if (marks.isOutsideDictionary && !marks.isNotText)
        {
            painter->setPen(palette.dictionaryPen);
            painter->drawLine(getUnderline(polygon, 3.0));
            isDrawn = true;
        }

        if (marks.isMustReview && !marks.isNotText)
        {
            paintBadge(painter, polygon, palette);
        }
    }

    return isDrawn || hasBox;
}

PDFAppOcrWordMarkSet PDFAppOcrWordMarks::classify(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria)
{
    PDFAppOcrWordMarkSet marks;
    switch (word.reviewState)
    {
        case PDFOCRReviewState::Discarded:
            marks.isNotText = true;
            break;

        case PDFOCRReviewState::Modified:
            marks.isCorrected = true;
            break;

        case PDFOCRReviewState::Confirmed:
            marks.isConfirmed = true;
            break;

        case PDFOCRReviewState::Unreviewed:
            // A word, which the writer leaves out until it is reviewed, has the badge (the old
            // canvas: an excluded region or an extreme scaling, REGION-05, EDIT-04)
            marks.isMustReview = word.overlapsExcludedRegion || word.hasExtremeScaling;
            marks.isToReview = marks.isMustReview || PDFOCRReview::requiresReview(word, criteria);
            marks.isOutsideDictionary = PDFOCRReview::isOutsideDictionary(word, criteria);
            break;
    }
    return marks;
}

int PDFAppOcrWordMarks::paint(QPainter* painter,
                              const PDFOCRPageResult& result,
                              const QTransform& pageToDevice,
                              const PDFOCRReviewCriteria& criteria,
                              const PDFAppOcrWordMarkOptions& options,
                              const QRectF& clip)
{
    if (!painter || (!options.markWordsToReview && !options.outlineAllWords))
    {
        return 0;
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    const PDFAppOcrWordMarkPalette palette;

    // The margin of the marks outside of the box of a word: the badge and the underlines
    const qreal margin = BADGE_SIZE + 4.0;

    // One pass over the words of the page (bounded by the hard limit of the data model)
    int examined = 0;
    int marked = 0;
    for (const PDFOCRBlock& block : result.blocks)
    {
        for (const PDFOCRLine& line : block.lines)
        {
            for (const PDFOCRWord& word : line.words)
            {
                if (++examined > PDFOCRValidator::MaximumWordsPerPage)
                {
                    return marked;
                }

                if (!word.quad.isValid())
                {
                    continue;
                }

                const QPolygonF polygon = pageToDevice.map(word.quad.toPolygon());
                if (polygon.size() != 4)
                {
                    continue;
                }

                if (!clip.isEmpty() && !polygon.boundingRect().adjusted(-margin, -margin, margin, margin).intersects(clip))
                {
                    continue;
                }

                if (PDFAppOcrWordMarksHelper::paintWord(painter, polygon, classify(word, criteria), options, palette))
                {
                    ++marked;
                }
            }
        }
    }
    return marked;
}

void PDFAppOcrWordMarks::paintLegendSwatch(QPainter* painter, const QRectF& rect, PDFAppOcrLegendItem item)
{
    if (!painter)
    {
        return;
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    const PDFAppOcrWordMarkPalette palette;

    // A "word" inside of the swatch; the badge needs room at its leading side
    QRectF box = rect.adjusted(1.5, 3.5, -1.5, -3.5);
    if (item == PDFAppOcrLegendItem::MustReview)
    {
        box.setLeft(box.left() + BADGE_SIZE + 3.0);
    }
    const QPolygonF polygon({ box.bottomLeft(), box.bottomRight(), box.topRight(), box.topLeft() });

    PDFAppOcrWordMarkOptions options;
    PDFAppOcrWordMarkSet marks;
    switch (item)
    {
        case PDFAppOcrLegendItem::WordToReview:
            marks.isToReview = true;
            break;

        case PDFAppOcrLegendItem::MustReview:
            marks.isToReview = true;
            marks.isMustReview = true;
            break;

        case PDFAppOcrLegendItem::CorrectedWord:
        {
            // The underline and the corner of a corrected word, without its box
            const QPolygonF line({ QPointF(rect.left() + 1.5, rect.center().y() + 2.0), QPointF(rect.right() - 1.5, rect.center().y() + 2.0),
                                   QPointF(rect.right() - 1.5, rect.top() + 2.0), QPointF(rect.left() + 1.5, rect.top() + 2.0) });
            marks.isCorrected = true;
            PDFAppOcrWordMarksHelper::paintWord(painter, line, marks, options, palette);
            return;
        }

        case PDFAppOcrLegendItem::NotInDictionary:
        {
            const QPolygonF line({ QPointF(rect.left() + 1.5, rect.center().y() - 1.0), QPointF(rect.right() - 1.5, rect.center().y() - 1.0),
                                   QPointF(rect.right() - 1.5, rect.top() + 2.0), QPointF(rect.left() + 1.5, rect.top() + 2.0) });
            marks.isOutsideDictionary = true;
            PDFAppOcrWordMarksHelper::paintWord(painter, line, marks, options, palette);
            return;
        }

        case PDFAppOcrLegendItem::NotText:
            marks.isNotText = true;
            break;

        case PDFAppOcrLegendItem::SelectedWord:
            painter->setPen(palette.selectedPen);
            painter->setBrush(palette.selectedBrush);
            painter->drawPolygon(polygon);
            return;

        case PDFAppOcrLegendItem::ConfirmedWord:
            options.markWordsToReview = false;
            options.outlineAllWords = true;
            marks.isConfirmed = true;
            break;

        case PDFAppOcrLegendItem::RegionToRecognize:
            painter->setPen(palette.regionPen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPolygon(polygon);
            return;

        case PDFAppOcrLegendItem::ExcludedRegion:
            painter->setPen(palette.excludedRegionPen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPolygon(polygon);
            return;
    }

    PDFAppOcrWordMarksHelper::paintWord(painter, polygon, marks, options, palette);
}

void PDFAppOcrWordMarks::paintSelectedWord(QPainter* painter, const QPolygonF& polygon)
{
    if (!painter || polygon.size() != 4)
    {
        return;
    }

    // The swatch of the legend row "Selected word" on the box of the word (a light fill: the marks of
    // the word under it stay visible)
    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    const PDFAppOcrWordMarkPalette palette;
    painter->setPen(palette.selectedPen);
    painter->setBrush(palette.selectedBrush);
    painter->drawPolygon(polygon);
}

}   // namespace pdf
