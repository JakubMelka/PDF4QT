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

#ifndef PDFDOCUMENTTOOL_PAGENUMBERS_H
#define PDFDOCUMENTTOOL_PAGENUMBERS_H

#include "pdfcatalog.h"
#include "pdfcontentappender.h"
#include "pdfdocumenttool.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVariantMap>

#include <vector>

namespace pdf
{
class PDFPage;

// Add Page Numbers (edit.page-numbers; GUI_overhaul/page_numbers/plan.md, the owner's decisions of chapter 3). A line
// of text - the number of the page in a format - is added to each selected page by PDFContentAppender (addText with a
// line: the contract 7 of pdfcontentappender.h, "a line of text by its anchor"), in batches of 256 pages.
//
// The visible page (decision 4): the crop box cut by the media box (PDFPage::getEffectiveCropBox), turned by /Rotate
// (ISO 32000-2, 7.7.3.3, Table 31: clockwise when displayed), the origin in its top left corner as the reader sees it,
// the y axis down, millimeters of the paper (the /UserUnit of the page honored: PDFPage::getMillimetersToUnits). It is
// the space of the custom box of Crop Pages (PDFPageGeometry::getShownSizeMM, getShownToUserTransform) - the same box,
// the same rotation, the same units. Every box of this tool is in it.
//
// The number is upright for the reader: its base line is turned counterclockwise in the page space by the angle of
// /Rotate (/Rotate 90 shows the page turned clockwise by 90 degrees, so a line turned counterclockwise by 90 degrees
// is read from the left to the right). The font size is in points of the paper: the size given to the appender is
// fontSize / the effective UserUnit (PDFPage::getEffectiveUserUnit - the value the box and the anchor use; a /UserUnit
// outside of 0.1 ... 75000 is 1, so no page is skipped for its user unit). Every number is an artifact /Pagination
// of the subtype /Header, when the center of its box is in the upper half of the visible page, else /Footer (decision
// 3; ISO 32000-2, 14.8.2.2.2) - also in a document without tags, no structure tree is made. A document, whose
// structure tree cannot be read (its root is no dictionary), cannot get the artifacts: the run fails with one reason
// before any page. No layer. /PageLabels do not change (decision 6).
//
// The text of a number (formatNumber): the format with "@" replaced by the number of the page in the style
// (PDFPageLabel::formatPageNumber, ISO 32000-2, 12.4.2, Table 161) and "#" by the count of the pages of the whole
// document in arabic digits; "@@" writes one "@" and "##" one "#" (the file name templates have no literal token, a
// run of a token character pads the number there). Digits never depend on a language and have no thousands separator
// (decision 2): "Page 1 of 1592".
//
// The box: a preset (position top-left ... bottom-right) is computed on every page from that page's visible size - its
// size width x height, its distance from the two edges it touches; the custom box is given on the visible reference
// page and keeps, on a page of another size, its distance from the corner of the visible page nearest to it on the
// reference page (the corner of the quadrant of the center of the box; a center on a middle line takes the left or
// the top side). Mirror on even pages: on a page with an even page number of the document the box is mirrored about the
// vertical middle line of the visible page and left and right alignment swap. A box, which would leave the visible
// page, is moved inside: a side larger than the page is first cut to the page (so the anchor of every alignment is on
// the page), then the box is moved; the result counts every page, whose written box differs from the asked one. The
// text: in the box by its alignment (the start, the middle or the end of the line at the left edge, the middle or the
// right edge of the box), vertically always the middle of the box (the middle of the line: the contract 7 of the
// appender, with the cap height of getCapHeight - one value for every page of a run, given to the appender by
// PDFContentAppenderLinePlacement::capHeight, so a Type 3 font, whose /Ascent grows with its glyphs, moves no number).
// The preview of the GUI draws by the same value (placement.line.capHeight of getPlacement).
//
// The run: the pages in ascending order, one add per page; a page, whose content cannot be changed, is skipped with its
// reason (PDFDocumentToolResult::renderingIssues; the fact "skipped" names the pages, "2 pages · 2, 5") and its number
// is not given to the next page. No page numbered: Failed with the reasons. A failed flush: Failed, nothing of the run
// is written (the appender's rule). Stop: between the pages and inside of a batch.
//
// Threads: every function is reentrant (the base class); execute and validate ask the font database of the system (a
// new text of PDFContentAppender, PDFContentFontProvider::hasGlyph): the thread needs a QGuiApplication.

/// The values of the parameters of Add Page Numbers (getSettings): a plain value
struct PDFDocumentToolPageNumberSettings
{
    PDFPageLabel::NumberingStyle style = PDFPageLabel::NumberingStyle::DecimalArabic;
    QString format;                         ///< The format of a number ("Page @ of #")
    PDFInteger firstNumber = 1;             ///< The number of the first selected page
    QString position;                       ///< The id of the position (a preset or "custom")
    PDFReal distanceMM = 12.0;              ///< A preset: the distance of the box from the edges it touches
    QRectF boxMM;                           ///< Left, top, width, height (a preset uses the width and the height)
    bool isMirrored = false;                ///< Mirror on even pages
    PDFContentAppenderLinePlacement::HorizontalAnchor alignment = PDFContentAppenderLinePlacement::HorizontalAnchor::Center;
    QString fontFamily;                     ///< A system font family; empty = the default font of the system
    PDFReal fontSize = 12.0;                ///< Points of the paper
    QColor color = QColor(0, 0, 0);         ///< The fill color

    /// The custom box (PDFDocumentToolPageNumbers::POSITION_CUSTOM), not a preset
    bool isCustom() const { return position == QLatin1String("custom"); }
};

/// Where and what the number of one page is: exactly what execute writes (getPlacement, computePlacement)
struct PDFDocumentToolPageNumberPlacement
{
    bool isValid = false;                   ///< false: no number (the page is not selected, the parameters are not valid, the page has no visible area)
    PDFInteger pageIndex = -1;              ///< The page (index from 0)
    PDFInteger number = 0;                  ///< firstNumber + the position of the page among the selected pages
    QString text;                           ///< The written text (formatNumber)
    QSizeF pageSizeMM;                      ///< The size of the visible page
    QRectF boxMM;                           ///< The box in the visible page (millimeters, the origin top left, y down), after the mirror and the move inside
    bool isMovedInside = false;             ///< The box would have left the visible page: it was moved or cut to the page
    PDFContentAppenderLinePlacement line;   ///< The anchor of the line (the alignment after the mirror, the middle) and its rotation; capHeight: getPlacement and the run only
    QPointF anchor;                         ///< The anchor point in the page space (points of the unrotated default user space)
    QPointF anchorMM;                       ///< The same point in the visible page (millimeters)
    PDFReal fontSize = 12.0;                ///< The font size given to the appender (units of the page: points / the effective UserUnit)
    QByteArray artifactSubtype;             ///< "Header" or "Footer"
};

/// Add Page Numbers (edit.page-numbers, the frames edit-page-numbers*, plan.md)
///
/// Result: Success - the changed document; facts "format" ("Page 1 of 1592 ... Page 1592 of 1592"), "position"
/// ("Bottom center · 200 × 24 pt"; the numbers of the facts in the default locale of the process, which the application
/// sets to the language of its interface - as the facts of Crop Pages), "font" ("Inter 12 pt, black"), "skipped"
/// ("2 pages · 2, 5") and "moved" when there are such pages,
/// the facts of a removed certification; data "numberedCount", "numberedPages", "firstText", "lastText",
/// "skippedPages", "movedCount", "fontNotInstalled" (only for a family the system does not have), "signatureCount",
/// "signatureImpact", "certified"; renderingIssues: the skipped pages with their reasons. Failed - by validate, no
/// page numbered, a failed write; Stopped.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentToolPageNumbers : public PDFDocumentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolPageNumbers)

public:
    static constexpr const char* TOOL_ID = "edit.page-numbers";

    static constexpr const char* PARAMETER_PAGES = "pages";
    static constexpr const char* PARAMETER_STYLE = "style";
    static constexpr const char* PARAMETER_FORMAT = "format";
    static constexpr const char* PARAMETER_FIRST_NUMBER = "firstNumber";
    static constexpr const char* PARAMETER_POSITION = "position";
    static constexpr const char* PARAMETER_DISTANCE = "distance";
    static constexpr const char* PARAMETER_LEFT = "left";
    static constexpr const char* PARAMETER_TOP = "top";
    static constexpr const char* PARAMETER_WIDTH = "width";
    static constexpr const char* PARAMETER_HEIGHT = "height";
    static constexpr const char* PARAMETER_REFERENCE_PAGE = "referencePage";
    static constexpr const char* PARAMETER_MIRROR = "mirror";
    static constexpr const char* PARAMETER_ALIGNMENT = "alignment";
    static constexpr const char* PARAMETER_FONT_FAMILY = "fontFamily";
    static constexpr const char* PARAMETER_FONT_SIZE = "fontSize";
    static constexpr const char* PARAMETER_COLOR = "color";

    static constexpr const char* STYLE_ARABIC = "arabic";
    static constexpr const char* STYLE_ROMAN_UPPER = "roman-upper";
    static constexpr const char* STYLE_ROMAN_LOWER = "roman-lower";
    static constexpr const char* STYLE_LETTERS_UPPER = "letters-upper";
    static constexpr const char* STYLE_LETTERS_LOWER = "letters-lower";

    static constexpr const char* POSITION_TOP_LEFT = "top-left";
    static constexpr const char* POSITION_TOP_CENTER = "top-center";
    static constexpr const char* POSITION_TOP_RIGHT = "top-right";
    static constexpr const char* POSITION_BOTTOM_LEFT = "bottom-left";
    static constexpr const char* POSITION_BOTTOM_CENTER = "bottom-center";
    static constexpr const char* POSITION_BOTTOM_RIGHT = "bottom-right";
    static constexpr const char* POSITION_CUSTOM = "custom";

    static constexpr const char* ALIGNMENT_LEFT = "left";
    static constexpr const char* ALIGNMENT_CENTER = "center";
    static constexpr const char* ALIGNMENT_RIGHT = "right";

    /// The tokens of a format and their literal forms
    static constexpr QChar TOKEN_NUMBER = u'@';
    static constexpr QChar TOKEN_TOTAL = u'#';

    /// The default format (the frame edit-page-numbers: "Page 1 of N")
    static constexpr const char* DEFAULT_FORMAT = "Page @ of #";

    /// The longest format (characters)
    static constexpr int MAXIMUM_FORMAT_LENGTH = 256;

    /// The largest number of a page: Roman numerals have no letter above M, 3999 is MMMCMXCIX (ISO 32000-2, 12.4.2
    /// names no larger form; PDFPageLabel::formatPageNumber would repeat M). The bound of firstNumber, and of the
    /// number of the last page for the Roman style (as PDFCatalog::getPageLabel writes labels).
    static constexpr PDFInteger MAXIMUM_STYLED_NUMBER = 3999;

    /// The largest number of a page in letters: 2600 is 100 times "Z" (12.4.2: AA to ZZ for the next 26 pages, and so
    /// on - every 26 numbers one letter more); the bound of PDFCatalog::getPageLabel
    static constexpr PDFInteger MAXIMUM_LETTER_NUMBER = 26 * 100;

    /// The size of the box of a preset (the frame: 200 × 24 pt) and its distance from the edges (12 mm)
    static constexpr double DEFAULT_BOX_WIDTH_MM = 200.0 * 25.4 / 72.0;
    static constexpr double DEFAULT_BOX_HEIGHT_MM = 24.0 * 25.4 / 72.0;
    static constexpr double DEFAULT_DISTANCE_MM = 12.0;

    /// The smallest side of the box, the font sizes
    static constexpr double MINIMUM_BOX_SIDE_MM = 1.0;
    static constexpr double DEFAULT_FONT_SIZE = 12.0;
    static constexpr double MINIMUM_FONT_SIZE = 1.0;
    static constexpr double MAXIMUM_FONT_SIZE = 512.0;

    /// The longest font family (as the operations of Edit Content, PDFContentMcp::MAXIMUM_FAMILY_LENGTH)
    static constexpr int MAXIMUM_FAMILY_LENGTH = 64;

    /// The pages of one batch of the appender (contract 7: MAXIMUM_BATCH_PAGE_COUNT)
    static constexpr int BATCH_PAGE_COUNT = PDFContentAppender::MAXIMUM_BATCH_PAGE_COUNT;

    // ---- pure functions for the GUI and the tests ----

    /// The values of the parameters (normalized parameters; a missing value takes the default of its definition)
    static PDFDocumentToolPageNumberSettings getSettings(const QVariantMap& parameters);

    /// The style of an id of the parameter style (arabic for an unknown id) and back
    static PDFPageLabel::NumberingStyle getStyle(const QString& id);
    static QString getStyleId(PDFPageLabel::NumberingStyle style);

    /// The alignment of an id of the parameter alignment (center for an unknown id)
    static PDFContentAppenderLinePlacement::HorizontalAnchor getAlignment(const QString& id);

    /// The text of a number: \p format with "@" = \p number in \p style, "#" = \p total in arabic digits, "@@" = "@",
    /// "##" = "#"; no thousands separator, no language
    static QString formatNumber(const QString& format, PDFPageLabel::NumberingStyle style, PDFInteger number, PDFInteger total);

    /// The format can be written: not empty (nor only spaces), one line, at most MAXIMUM_FORMAT_LENGTH characters, no
    /// refused character of a typed text (PDFContentTextModel::isRefusedCharacter); else the translated reason
    static QString checkFormat(const QString& format);

    /// The numbers of \p count pages from \p firstNumber can be written in \p style: firstNumber 1 ... MAXIMUM_STYLED_NUMBER,
    /// Roman numerals up to MAXIMUM_STYLED_NUMBER, letters up to MAXIMUM_LETTER_NUMBER; else the translated reason
    static QString checkNumbers(PDFPageLabel::NumberingStyle style, PDFInteger firstNumber, PDFInteger count);

    /// The box of a preset on a visible page of \p pageSizeMM (an unknown position: bottom-center), before the mirror
    /// and the move inside
    static QRectF getPresetBox(const QSizeF& pageSizeMM, const QString& position, PDFReal distanceMM, const QSizeF& boxSizeMM);

    /// The custom box \p boxMM of the visible reference page of \p referenceSizeMM on a visible page of \p pageSizeMM:
    /// the same distance from the nearest corner, before the mirror and the move inside
    static QRectF getCustomBox(const QSizeF& pageSizeMM, const QSizeF& referenceSizeMM, const QRectF& boxMM);

    /// The box mirrored about the vertical middle line of the visible page
    static QRectF getMirroredBox(const QSizeF& pageSizeMM, const QRectF& boxMM);

    /// The box moved inside of the visible page (a side larger than the page is cut to the page first); \p isMoved is
    /// set, when the box differs from \p boxMM (moved or cut)
    static QRectF getBoxInside(const QSizeF& pageSizeMM, const QRectF& boxMM, bool* isMoved);

    /// The custom box is inside of the visible reference page; else the translated reason with the largest value
    static QString checkCustomBox(const PDFPage* referencePage, const QRectF& boxMM);

    /// The reference page of the custom box (index from 0): the parameter referencePage (a page number; 0 = none),
    /// else the first page of \p pages
    static PDFInteger getReferencePage(const PDFDocument* document, const QVariantMap& parameters, const std::vector<PDFInteger>& pages);

    /// The placement of the number of one page (the one function of execute and of the preview): \p number and
    /// \p total are written by the format, \p referenceSizeMM is the visible size of the reference page
    static PDFDocumentToolPageNumberPlacement computePlacement(const PDFPage* page, PDFInteger pageIndex, const PDFDocumentToolPageNumberSettings& settings,
                                                                PDFInteger number, PDFInteger total, const QSizeF& referenceSizeMM);

    /// The placement of the number of the page \p pageIndex with the parameters (normalized): its number by its
    /// position among the selected pages, line.capHeight of the family (getCapHeight - the value of the run); not
    /// valid for a page, which is not selected, and for parameters, whose pages or format are not valid
    static PDFDocumentToolPageNumberPlacement getPlacement(const PDFDocument* document, const QVariantMap& parameters, PDFInteger pageIndex);

    /// The cap height of the numbers of a family as a part of the font size: the cap height of the face Qt gives for
    /// the family (QRawFont::capHeight - "OS/2" sCapHeight, else the height of "H" measured by the font engine; an empty
    /// family: the default font), when it is in (0, PDFContentAppender::MAXIMUM_CAP_HEIGHT]; else
    /// PDFContentAppender::DEFAULT_CAP_HEIGHT. The run asks it once and gives it to every line; the thread needs a
    /// QGuiApplication (the font database). It is the cap height of the written glyphs for a face the font provider
    /// writes (PDFContentFontProvider: a face, which may be embedded and subset); else (a face, whose "OS/2" fsType
    /// refuses it, or characters the face lacks - the glyphs come from the fallback fonts) it is still the value of the
    /// family's face, which differs from that of the written glyphs by hundredths of an em (a known limit)
    static PDFReal getCapHeight(const QString& family);

    /// The first character of the numbers no font of the system can write (the literal characters of the format, the
    /// characters of the style, the digits of the total; PDFContentFontProvider::hasGlyph); 0 = every one has a font
    static char32_t findCharacterWithoutFont(const PDFDocument* document, const PDFDocumentToolPageNumberSettings& settings);

    virtual QString getId() const override;
    virtual PDFDocumentToolParameterDefinitions getParameters() const override;
    virtual std::vector<PDFDocumentToolParameterError> validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const override;
    virtual std::vector<PDFDocumentToolParameterError> checkGivenParameters(const QVariantMap& given) const override;
    virtual PDFDocumentToolResult execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const override;
    virtual QVariantMap mapParameters(const QVariantMap& parameters, const PDFDocument* from, const PDFDocument* to) const override;
};

}   // namespace pdf

#endif // PDFDOCUMENTTOOL_PAGENUMBERS_H
