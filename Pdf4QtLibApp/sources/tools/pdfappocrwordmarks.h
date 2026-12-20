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

#ifndef PDFAPPOCRWORDMARKS_H
#define PDFAPPOCRWORDMARKS_H

#include "pdfappglobal.h"
#include "pdfocrmodel.h"

#include <QPen>
#include <QPolygonF>
#include <QRectF>
#include <QTransform>

class QPainter;

namespace pdf
{

/// The marks of one recognized word (the legend of the frame convert-ocr-menus-view, navrh.md 1.4)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordMarkSet
{
    bool isToReview = false;            ///< Orange dashed box with a light orange fill (PDFOCRReview::requiresReview of an unreviewed word)
    bool isMustReview = false;          ///< The same with the orange round "!" badge: it is never written before a review (an excluded region, extreme scaling)
    bool isCorrected = false;           ///< Blue underline and a small blue triangle in the top left corner (a corrected word)
    bool isOutsideDictionary = false;   ///< Red dotted underline (PDFOCRReview::isOutsideDictionary)
    bool isNotText = false;             ///< Gray dashed box with crossing lines (a discarded word)
    bool isConfirmed = false;           ///< Thin green outline with "Outline all words" (other words thin gray)

    bool operator==(const PDFAppOcrWordMarkSet&) const = default;
};

/// What the View menu switches on
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordMarkOptions
{
    bool markWordsToReview = true;      ///< "Mark words to review": to review, must be reviewed, corrected, not in the dictionary, not text
    bool outlineAllWords = false;       ///< "Outline all words": a thin outline of every word
};

/// The rows of the legend of the View menu, in the order of the frame
enum class PDFAppOcrLegendItem
{
    WordToReview,
    MustReview,
    CorrectedWord,
    NotInDictionary,
    NotText,
    SelectedWord,
    ConfirmedWord,
    RegionToRecognize,
    ExcludedRegion
};

/// THE WORD MARKS OF THE CANVAS (frames convert-ocr-done, -page-no-text, -done-errors*, -running):
/// the boxes of the recognized words of one page over its image, by the state of each word, in ONE
/// pass over the words of the result - no object per word, nothing kept between two paints. The
/// colors are theme tokens; the widths are device pixels (a mark does not grow with the zoom).
///
/// Bounds: one pass over the blocks, lines and words of the page, at most
/// PDFOCRValidator::MaximumWordsPerPage words (a page of 10 000 words is 10 000 polygons of four
/// points mapped and clipped; words outside of the painted rectangle are skipped).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordMarks
{
public:
    PDFAppOcrWordMarks() = delete;

    /// The marks of the word by its state and the criteria of the review
    static PDFAppOcrWordMarkSet classify(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria);

    /// Paints the marks of the words of the result. \p pageToDevice maps the canonical page space
    /// to the device of the painter; \p clip is the painted rectangle in the device (empty = all).
    /// The state of the painter is restored. \returns the number of the words, which got a mark
    static int paint(QPainter* painter,
                     const PDFOCRPageResult& result,
                     const QTransform& pageToDevice,
                     const PDFOCRReviewCriteria& criteria,
                     const PDFAppOcrWordMarkOptions& options,
                     const QRectF& clip);

    /// Paints the swatch of a row of the legend into the rectangle (30 x 16 of the frame)
    static void paintLegendSwatch(QPainter* painter, const QRectF& rect, PDFAppOcrLegendItem item);

    /// Paints the mark "Selected word" (the accent box with its light fill, the swatch of the
    /// legend) of the current word of the review, whose quad is \p polygon in the device
    /// (bottom-left, bottom-right, top-right, top-left). The state of the painter is restored.
    static void paintSelectedWord(QPainter* painter, const QPolygonF& polygon);

    /// The outline of a region (stage O4; the legend and the canvas): a region to recognize blue and solid, an
    /// excluded region red and dashed, 1.5 device pixels
    static QPen getRegionPen(bool isExcluded);

    /// Diameter of the "!" badge of a word, which must be reviewed (device pixels)
    static constexpr qreal BADGE_SIZE = 10.0;
};

}   // namespace pdf

#endif // PDFAPPOCRWORDMARKS_H
