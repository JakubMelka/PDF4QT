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

#ifndef PDFCONTENTTEXT_H
#define PDFCONTENTTEXT_H

#include "pdfcontentnode.h"
#include "pdfglobal.h"

#include <QColor>
#include <QCoreApplication>
#include <QLineF>
#include <QPointF>
#include <QPolygonF>
#include <QString>
#include <QTransform>

#include <map>
#include <optional>
#include <vector>

namespace pdf
{
class PDFContentFontProvider;
struct PDFContentFontRequest;

// Edit Content, stage E2, package P21 (the core of the text). Plan: zadani_jadro.md 4.7 (the model
// of a text object, positions by ISO 32000-2, 9.4.4, the fonts without widths, vertical and
// right-to-left text), zadani.md 12.4 (the widths of the standard 14 fonts from the AFM files),
// KE.19, KE.24, KE.26.
//
// Spaces of this header:
//  - the text space of an item: its text matrix Tm (ISO 32000-2, 9.4.2) without the font size, the
//    horizontal scaling and the rise;
//  - the object space: the user space at the beginning of the text object (the space Tm maps
//    into; before the current transformation matrix of the TextObject node);
//  - the default space of the container: PDFContentTextModel::getMatrix maps the object space
//    into it (the current transformation matrix of the node and the overrides around it, as the
//    written content draws the text).
// Every geometry of the model is in the object space unless a comment says otherwise.

/// Why the glyphs of a text object cannot be edited. A text, which is not editable, is still
/// moved, deleted, reordered and colored as a whole (zadani_jadro.md 4.7, KE.26).
enum class PDFContentTextEditability
{
    Editable,           ///< Typing, deleting and replacing glyphs, the properties of a part of the text
    NotText,            ///< The node is no TextObject (or does not exist): an empty model
    ReadOnly,           ///< The container is read-only
    NotClosed,          ///< The content does not close the text object (no ET, PDFContentContainer::isUnclosed)
    UnknownContent,     ///< An operation inside the text object, which the model does not rewrite: an Opaque or failed node, an operator outside of the text and state operators, a show without a font, a glyph, whose position the layout does not know
    NoWidths,           ///< A glyph has no width: neither the font dictionary (PDFContentTextLayout::getDictionaryWidth) nor the AFM files (PDFStandardFontMetrics::getCodeWidth) give one
    Vertical,           ///< A font of the vertical writing mode
    RightToLeft         ///< A glyph of a right-to-left script (its first character has the bidirectional class R or AL)
};

/// A state run of a text (a "state segment" of zadani_jadro.md 4.7): the font, the text state
/// and the rest of the graphics state of the shows, which are written by one show operator in a
/// line. Two shows of equal states are one run.
///
/// Threads and ownership: a plain value; it co-owns its states and the fonts of its text state.
struct PDFContentTextRun
{
    PDFContentResolvedStatePointer state;           ///< The state of the shows of the run (font, text state, colors, rendering mode, the rest of the graphics state)
    PDFContentSymbolicStatePointer symbolicState;   ///< Its symbolic state (where each property came from)
    PDFContentTextState textState;                  ///< The font, the realized font, the size, the spacings, the scaling, the rise, the rendering mode
    PDFObject fontObject;                           ///< The font as the content names it: the source of Property::Font of the symbolic state (a reference of a font dictionary); a provisional reference for a fallback font (PDFContentFontProvider)
    bool isType3 = false;                           ///< A Type 3 font: the rendering mode does not apply (ISO 32000-2, 9.3.6) - the card disables Rendering and Add to the clipping path
    bool isFallback = false;                        ///< A fallback font of the session (PDFContentFontProvider::isFallbackFont)
    bool isVertical = false;                        ///< A font of the vertical writing mode
    bool usesStandardMetrics = false;               ///< The widths are those of the AFM files (PDFStandardFontMetrics::isUsedFor)
};

/// An item of a text: a glyph or a spacer, in the order of the content.
///
/// Threads and ownership: a plain value; \p outline points into the realized font of the text
/// state of its run, which the model holds by a shared pointer (valid as long as the model).
struct PDFContentTextModelItem
{
    enum class Kind
    {
        Glyph,          ///< A character code (also one without a Unicode value and one missing in the font program)
        Spacer          ///< A horizontal move without a glyph: a number of TJ, or a jump of Td along the same base line
    };

    Kind kind = Kind::Glyph;

    // Glyph
    QByteArray codeBytes;                   ///< The bytes of the code (1 to 4); empty for a glyph without a font
    unsigned int code = 0;                  ///< The bytes as a big-endian number
    CID cid = 0;                            ///< Type 0: the CID of the code; else the code
    QString text;                           ///< Its Unicode value as UTF-16 (0 ... n code points); empty = no Unicode value
    std::optional<PDFReal> width;           ///< w0 in text space units for the font size 1: the font dictionary, else the AFM files; no value = no width
    bool isWordSpace = false;               ///< The single-byte code 32 (ISO 32000-2, 9.3.3: the word spacing applies)
    bool hasOutline = false;                ///< The font program has the glyph (a glyph procedure of a Type 3 font counts)
    const PDFGlyphOutline* outline = nullptr;   ///< Its outline in the space of the realized font (as PDFContentTextItem::outline); nullptr for Type 3, a missing glyph, a glyph without a font
    bool isWithoutFont = false;             ///< A typed character no font can write (step 3 of zadani_jadro.md 4.7): no code; the write of the page fails on it

    // Spacer
    PDFReal adjustment = 0.0;               ///< The move as a number of TJ (thousandths of the text space unit, subtracted) in the state of its run

    // Both
    size_t run = 0;                         ///< Index of its run (PDFContentTextModel::getRuns)
    size_t line = 0;                        ///< Index of its line (PDFContentTextModel::getLines)
    QTransform textMatrix;                  ///< Tm before the item: its text space -> the object space
    PDFReal advance = 0.0;                  ///< The move of Tm along x of the text space by ISO 32000-2, 9.4.4: ((w0 - Tj / 1000) x Tfs + Tc + Tw) x Th
    PDFContentNodeId sourceShow;            ///< The TextShow node the item was read from; not valid for an item made by an edit
    size_t sourceIndex = 0;                 ///< Its index in the text items of that show (PDFContentNode::Data::textItems); a spacer of a Td jump has the index of the next item

    /// The item begins a line after a hard line end (R9-4): Enter (PDFContentTextModel::splitLine,
    /// insertedLines) or, read from the content, a line begun by Tm. A line begun by the wrap (and in
    /// the content by Td, TD, T*, ' or ") has false: PDFContentTextModel::wrapped joins it to the line
    /// before, when that line ends with a space. Kept only on the first item of a line (other than the
    /// first line of the text); the writer begins such a line by Tm, every other line by Td, when its
    /// matrix is a translation of the line before (PDFContentTextWriter).
    bool isParagraphStart = false;

    bool isGlyph() const { return kind == Kind::Glyph; }
};

/// A line of a text: consecutive items on one base line (the rule of PDFContentDisplay::getText:
/// the origin of the next glyph in the text space of the previous one at |y| <= 0.001 x |Tfs|, its
/// x axis along +x)
struct PDFContentTextLine
{
    size_t firstItem = 0;
    size_t itemCount = 0;
    QTransform matrix;                      ///< The line space (the text space of its first item, at x = 0 of its start) -> the object space
};

/// Marked content inside of the text object (zadani_jadro.md 4.7, "obaly"): a range of items with
/// the data of its MarkedContent node. Ranges of wraps nest; a wrap is written again around its
/// items by the canonical rewrite.
struct PDFContentTextWrap
{
    size_t firstItem = 0;
    size_t itemCount = 0;                   ///< 0: an empty marked content between two items (at \p firstItem)
    size_t depth = 0;                       ///< 0 = directly inside of the text object
    PDFContentNodeId node;                  ///< The MarkedContent node
    QByteArray tag;
    std::optional<PDFInteger> mcid;
    PDFObjectReference optionalContent;     ///< The OCG / OCMD of a tag OC
    std::optional<QString> actualText;      ///< /ActualText of its properties
    PDFObject newProperties;                ///< Set by a command only (an updated /ActualText): the property list the rewrite writes inline in a new BDC; null = the original BDC / BMC is copied
};

/// The state of a range of a text for the card Text (zadani_gui.md 4.19): each value is the value of
/// every glyph of the range, no value = the glyphs differ (Mixed) or the range has no glyph.
///
/// Threads and ownership: a plain value.
struct PDFContentTextRangeState
{
    std::optional<QString> fontName;            ///< The name of the font (/BaseFont without a subset prefix, else the family of the descriptor, else the family of a fallback font request)
    std::optional<PDFReal> fontSize;            ///< Tfs
    std::optional<PDFReal> characterSpacing;    ///< Tc in unscaled text space units
    std::optional<PDFReal> wordSpacing;         ///< Tw
    std::optional<PDFReal> horizontalScaling;   ///< Tz in percent
    std::optional<PDFReal> rise;                ///< Ts
    std::optional<PDFReal> leading;             ///< TL in unscaled text space units (0: not set - Enter and the wrap use 1.2 x the font size)
    std::optional<TextRenderingMode> renderingMode;
    std::optional<QColor> fillColor;            ///< As the processor resolved it (display only; a command sets a PDFContentColorValue)
    std::optional<QColor> strokeColor;

    size_t glyphCount = 0;                      ///< Glyphs of the range (spacers are not counted)
    bool hasType3 = false;                      ///< A glyph is in a Type 3 font: Rendering and Add to the clipping path are disabled for the range (ISO 32000-2, 9.3.6)
    bool hasFallback = false;                   ///< A glyph is in a fallback font
    bool hasGlyphWithoutUnicode = false;        ///< A glyph has no Unicode value (the card Glyph)
    bool hasGlyphWithoutFont = false;           ///< A typed character has no font (the page cannot be written)
    bool isInActualText = false;                ///< An item is inside of a wrap with /ActualText (the notice of zadani_jadro.md 4.7)
};

/// How a typed character is written (zadani_jadro.md 4.7, the three steps of typing)
enum class PDFContentTextEncoding
{
    Font,           ///< Step 1: in the font of the run at the place (it encodes it, decodes it back to the same character, has the glyph and a width)
    Fallback,       ///< Step 2: in a fallback font (a new state run)
    WithoutFont,    ///< Step 3: no font has it - the glyph stays in the model, the write of the page fails on it
    Refused         ///< Not inserted at all: a control or a bidirectional formatting character, a surrogate without its pair (zadani_overeni.md 6.2)
};

/// One replacement of PDFContentTextModel::replacedRanges: the items [first, first + count) replaced by
/// the items of a typed text (count 0: the text inserted at the position first).
///
/// Threads and ownership: a plain value.
struct PDFContentTextReplacement
{
    size_t first = 0;
    size_t count = 0;
    std::vector<std::vector<PDFContentTextModelItem>> lines;    ///< The items of the text between its line breaks (as PDFContentTextModel::insertedLines takes them)
    bool isLineStart = false;                                   ///< Only for count 0: a position, which ends a line and begins the next one, is the start of the next line
};

/// The model of one text object (zadani_jadro.md 4.7): its glyphs and spacers with their
/// positions by ISO 32000-2, 9.4.4 (never by the processor), lines, state runs and the marked
/// content inside.
///
/// Positions: the start of each show is the one of the tree builder (PDFContentNode::Data::
/// textItems: the text matrices of Td, TD, Tm, T*, ', " by the standard); the items of a show
/// move by the widths of the model - the font dictionary, else the AFM files - so a text in a
/// standard font without /Widths has the positions of the standard too. A show, which follows
/// another one without a positioning operator between, starts where the model's previous show
/// ended.
///
/// Positions (indices of a caret, of a range): 0 ... getItemCount(); the position i is in front
/// of the item i, the position getItemCount() behind the last item. A range is [first, first +
/// count) of items. Spacers are items: a range, which covers them, deletes them.
///
/// Threads and ownership: a value; it co-owns the states and fonts of its runs, so it is valid
/// without its container and readable by any thread (its geometry functions create no shared
/// data). It does not change: an edit makes a new model (PDFContentTextCommands builds it from
/// the container again).
class PDF4QTLIBCORESHARED_EXPORT PDFContentTextModel
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentTextModel)

public:
    /// Limits (zadani_overeni.md 6.2): the characters of one typed or replaced text (also the
    /// texts of the marked content written by the editor)
    static constexpr qsizetype MAXIMUM_TEXT_LENGTH = 65536;

    /// The tolerance of a line: the base line of the next glyph within this part of the font size
    static constexpr PDFReal LINE_TOLERANCE = 0.001;

    /// An empty model (isValid is false, the editability NotText)
    PDFContentTextModel();

    /// Reads the model of a text object.
    /// Bound of the work: the nodes of the subtree of the text object (each visited once, the depth
    /// is bounded by PDFContentContainer::MAXIMUM_DEPTH) and their text items.
    /// \param container The container
    /// \param textObjectId The TextObject node
    /// \returns an empty model with the editability NotText for an unknown node and a node of
    ///          another kind; otherwise a model, also of a text, which is not editable (its items
    ///          are there with the positions of the tree builder then)
    static PDFContentTextModel create(const PDFContentContainer& container, PDFContentNodeId textObjectId);

    bool isValid() const { return m_textObjectId.isValid(); }
    PDFContentNodeId getTextObjectId() const { return m_textObjectId; }

    /// Whether the glyphs can be edited, and the reason why not
    PDFContentTextEditability getEditability() const { return m_editability; }
    bool isEditable() const { return m_editability == PDFContentTextEditability::Editable; }

    /// A translated sentence for the notice of a text, which cannot be edited (empty for an
    /// editable one; the voice of the frames: what, and what the user can do)
    static QString getEditabilityText(PDFContentTextEditability editability);

    /// The object space -> the default space of the container: the current transformation matrix
    /// of the TextObject node composed with the overrides, which reach it
    /// (PDFContentContainer::getEffectiveOverride)
    const QTransform& getMatrix() const { return m_matrix; }

    /// The state at the beginning of the text object (the state of the TextObject node)
    const PDFContentResolvedStatePointer& getBeginState() const { return m_beginState; }
    const PDFContentSymbolicStatePointer& getBeginSymbolicState() const { return m_beginSymbolicState; }

    /// The text object adds to the clipping path (a show of the rendering modes 4 to 7, not of a
    /// Type 3 font): the rewrite is in place, without a wrap (R-1)
    bool isClipping() const { return m_isClipping; }

    const std::vector<PDFContentTextModelItem>& getItems() const { return m_items; }
    size_t getItemCount() const { return m_items.size(); }
    size_t getGlyphCount() const;
    const std::vector<PDFContentTextRun>& getRuns() const { return m_runs; }
    const std::vector<PDFContentTextLine>& getLines() const { return m_lines; }
    const std::vector<PDFContentTextWrap>& getWraps() const { return m_wraps; }

    // ---- geometry (object space) ----

    /// The box of an item: the advance cell of the text space mapped to the object space by the
    /// text rendering matrix without Tm's translation part beyond the item - x from 0 to the advance
    /// of the item without Tc and Tw (w0 x Tfs x Th; a glyph without a width: its advance), y from
    /// the descent to the ascent of the font descriptor (-0.2 and 0.8 of the font size, when the
    /// descriptor has none), raised by the rise. An empty polygon for an index out of range.
    QPolygonF getItemQuad(size_t index) const;

    /// The caret at a position: a segment from the descent to the ascent of the item behind it
    /// (at its origin); the position behind the last item of a line is at the end of that item
    /// (its origin + its advance). An empty text has a caret of the height of the font size of
    /// the state at its beginning at the origin. A null line for a position out of range.
    QLineF getCaretLine(size_t position) const;

    /// The position of a caret nearest to a point: the line, whose base line is nearest, then the
    /// item boundary nearest along it. 0 for an empty text.
    size_t hitTest(const QPointF& point) const;

    /// The item under a point (inside of its quad); no value, when there is none
    std::optional<size_t> getItemAt(const QPointF& point) const;

    /// The line of a position (the position behind the last item of a line is in that line); 0 for
    /// an empty text
    size_t getLineOfPosition(size_t position) const;

    /// The first and the position behind the last item of the line of a position
    size_t getLineStart(size_t position) const;
    size_t getLineEnd(size_t position) const;

    /// Word boundaries (Ctrl + arrows, a double click): a word is a run of glyphs, whose first
    /// character is a letter, a digit or a mark; spacers and line ends separate words.
    /// getPreviousWordStart: the start of the word in front of the position (or of the word it is
    /// inside); getNextWordEnd: the end of the word behind the position; getWordAt: the range of
    /// the word at a position (an empty range, when the item there is no word character).
    size_t getPreviousWordStart(size_t position) const;
    size_t getNextWordEnd(size_t position) const;
    std::pair<size_t, size_t> getWordAt(size_t position) const;

    // ---- text (P23: search, clipboard) ----

    /// The text of the object: the texts of the glyphs in the order of the items; a glyph without
    /// a Unicode value gives U+FFFD; a spacer gives nothing, except a spacer, whose move is at least
    /// the width of a space (0.25 of the font size), which gives one U+0020; lines are separated by
    /// one U+000A.
    QString getText() const;

    /// For each UTF-16 code unit of getText the item it belongs to (a line separator: the first
    /// item of the next line); the same length as getText
    std::vector<size_t> getTextItems() const;

    // ---- state of a range (the card Text) ----

    /// The state of the items [first, first + count); a range out of the model is cut to it
    PDFContentTextRangeState getRangeState(size_t first, size_t count) const;

    /// The run, whose state a character typed at a position takes: the run of the glyph in front
    /// of the position on its line, else the one behind it, else the last run (an empty text: the
    /// run made of the state at the beginning, when the text has none - no value then)
    std::optional<size_t> getRunAt(size_t position) const;

    // ---- encoding of typed characters (zadani_jadro.md 4.7, typing) ----

    /// Step 1: the code of a code point in the font of a run - only when all three conditions hold:
    /// encodeCharacter gives a code, which decodes back to the same character (getUnicode of the
    /// layout), the realized font has the glyph of that code (a subset gives a code also for
    /// a missing glyph - the glyph is checked), and the model has a width for it.
    /// \returns the bytes of the code; empty, when the font cannot write the code point
    QByteArray encodeInRun(size_t run, char32_t codePoint) const;

    /// How each code point of a text typed at a position would be written (steps 1 - 3); the
    /// provider is asked for step 2 (nullptr: a character the run cannot write counts as Fallback).
    /// One result per code point of \p text (a surrogate pair is one code point).
    std::vector<PDFContentTextEncoding> classifyText(const QString& text, size_t position, PDFContentFontProvider* provider) const;

    /// The character is refused by typing and by every text command: a control character (but
    /// none, since a line break is no character of a text either), a bidirectional formatting
    /// character (U+200E, U+200F, U+202A - U+202E, U+2066 - U+2069, U+061C), a surrogate, a
    /// noncharacter
    static bool isRefusedCharacter(char32_t codePoint);

    /// The width of a code as the model uses it: the font dictionary (PDFContentTextLayout::
    /// getDictionaryWidth), else the AFM files (PDFStandardFontMetrics::getCodeWidth); no value =
    /// no width. In text space units for the font size 1.
    static std::optional<PDFReal> getWidth(const PDFFont* font, const QByteArray& codeBytes, unsigned int code, CID cid);

    // ---- for the commands of the text (pdfcontentcommands_text.cpp) ----

    /// A model is changed only by the commands; these functions return a changed copy. They never
    /// fail: an index out of range is cut to the model.

    /// The items [first, first + count) are removed; the items behind them on the same line move
    /// back by the advance of the removed ones (along the line), the other lines stay
    PDFContentTextModel removed(size_t first, size_t count) const;

    /// Items inserted at a position (their run, text, codes, widths and advances set by the
    /// caller; their text matrices are computed): the items behind them on the same line move by
    /// the sum of their advances
    PDFContentTextModel inserted(size_t position, std::vector<PDFContentTextModelItem> items) const;

    /// A new run added (its index is the old count)
    PDFContentTextModel withRun(PDFContentTextRun run, size_t* index) const;

    /// A line break at a position (Enter): the items behind it go to a new line, whose origin is
    /// the origin of the line of the position moved by the leading (TL of the run at the
    /// position, 1.2 x its font size, when TL is 0) down its y axis; the following lines of the
    /// object move down by the same distance
    PDFContentTextModel splitLine(size_t position) const;

    /// The items of the model are laid out again from their runs, widths and the line starts
    /// (the advances recomputed by 9.4.4 after a change of a run)
    PDFContentTextModel relaidOut() const;

    /// Replaces the runs of the items (an index per item); used by a change of properties
    PDFContentTextModel withRuns(std::vector<PDFContentTextRun> runs, const std::vector<size_t>& itemRuns) const;

    /// Greedy line breaking at spaces to a width (measured in the line space of the first line),
    /// with an alignment: 0 left, 1 center, 2 right (zadani_jadro.md 4.7, the paragraph of the wrap)
    PDFContentTextModel wrapped(PDFReal width, int alignment) const;

    // ---- additions after "HEADERS IN" ----

    /// The caret at a position, which is both the end of a line and the start of the next one:
    /// \p isLineStart true gives the caret in front of the first item of the next line (Home,
    /// a click at the start of a line), false the one of getCaretLine(position)
    QLineF getCaretLine(size_t position, bool isLineStart) const;

    /// The left edge of the block of a wrapped text in the line space of its first line: the
    /// origin of the first item less the offset the alignment gives the first line (0 left;
    /// (width - the width of the line) / 2 center; width - the width of the line right). A command
    /// reads it from the model before an edit and lays the edited model out from it.
    PDFReal getBlockLeft(PDFReal width, int alignment) const;

    /// wrapped with the left edge of the block given (getBlockLeft of the model before the edit)
    PDFContentTextModel wrapped(PDFReal width, int alignment, PDFReal left) const;

    /// The properties of the own override of the TextObject (R-1: a wrap sets them, the operators
    /// inside are suppressed): the rewrite does not set them
    const PDFContentStatePropertySet& getOverriddenProperties() const { return m_overriddenProperties; }

    /// The leak of the original text object (R-3): the rewrite ends in its end state
    const PDFContentStateLeak& getLeak() const { return m_leak; }

    /// A model with another leak (SplitText: the first part ends in the state it began with)
    PDFContentTextModel withLeak(PDFContentStateLeak leak) const;

    /// A model with other wraps (a command updating /ActualText)
    PDFContentTextModel withWraps(std::vector<PDFContentTextWrap> wraps) const;

    /// The text matrix, at which an empty text starts (its last known position: the text matrix of
    /// the first item it had, the position of a show without items); identity when none is known
    const QTransform& getStartMatrix() const { return m_startMatrix; }

    /// A new model of a text, which does not exist yet (AddText): no items, the state of the
    /// place, the run of the text and the start matrix; Editable
    static PDFContentTextModel createEmpty(PDFContentResolvedStatePointer beginState,
                                           PDFContentSymbolicStatePointer beginSymbolicState,
                                           const QTransform& matrix,
                                           PDFContentTextRun run,
                                           const QTransform& startMatrix);

    /// The text of the items [first, first + count), as getText gives it for them
    QString getText(size_t first, size_t count) const;

    /// inserted with the place of a position, which is both the end of a line and the start of the
    /// next one, chosen: \p isLineStart true inserts in front of the first item of the next line
    /// (the place after Enter), false as inserted(position, items)
    PDFContentTextModel inserted(size_t position, std::vector<PDFContentTextModelItem> items, bool isLineStart) const;

    /// A model of the items [first, first + count) only, at their positions (nothing moves; the
    /// wraps are cut to the range): SplitText
    PDFContentTextModel extracted(size_t first, size_t count) const;

    /// The advances of the items of the given lines (indices of getLines) computed again from their
    /// runs (a change of properties): each item of such a line moves by the change of the advances in
    /// front of it on its line, so a move, which is no advance - a Td or a Tm inside of the line - is
    /// kept (R9-14); the other lines keep their positions
    PDFContentTextModel relaidOutLines(const std::vector<size_t>& lines) const;

    /// The line, which begins at \p position, joined to the line before it - the inverse of splitLine
    /// (Backspace at the start of a line, Delete at the end of the line before it): its items continue
    /// behind the last item of the line before, the lines behind it move up by the distance of the two
    /// base lines (along the y axis of the line space of the line before, as Enter moved them down), and
    /// the spacer of an empty line (a line of one spacer, the zero spacer of Enter) of the two is
    /// removed. Nothing changes for a position, which is not the first item of a line other than the
    /// first line, and when the matrix of a line of the two cannot be inverted.
    /// Bound of the work: the items of the model, each once.
    PDFContentTextModel joinedLine(size_t position) const;

    /// The lines \p lines (indices of getLines; the first line of the text is ignored) moved along the
    /// y axis of the line space of the line before each one, so that the distance of their base lines
    /// is \p pitch (in that line space: TL units - the row Line spacing of the card Text); every line
    /// behind a moved line moves with it, their own distances kept. Nothing changes for a pitch,
    /// which is not finite, and when the matrix of a line cannot be inverted.
    /// Bound of the work: the items and the lines of the model, each once.
    PDFContentTextModel withLinePitch(const std::vector<size_t>& lines, PDFReal pitch) const;

    /// A model with the items of another one appended (MergeTexts): their text matrices mapped by
    /// \p matrix (the object space of \p other -> the object space of this model), their runs and
    /// wraps appended
    PDFContentTextModel appended(const PDFContentTextModel& other, const QTransform& matrix) const;

    /// A model with other runs only (the items keep their run indices)
    PDFContentTextModel withRunsOnly(std::vector<PDFContentTextRun> runs) const;

    /// A model with the texts of some items replaced (SetGlyphUnicode): index -> text
    PDFContentTextModel withItemTexts(const std::map<size_t, QString>& texts) const;

    /// A model with other items (the same count: the items of a change of the font, at their
    /// places; the lines are computed again). A list of another size is not taken.
    PDFContentTextModel withItems(std::vector<PDFContentTextModelItem> items) const;

    // ---- additions of the fix package FX7 (review R9) ----

    /// A typed text with line breaks inserted in one pass (R9-13: typing and pasting are proportional to
    /// the size of the model and of the text). \p lines are the items of the text between its line
    /// breaks (their run, text, codes and widths set by the caller; their text matrices and advances
    /// are computed): lines[0] continues the line at \p position, every further one begins a new line
    /// after a hard line end (Enter: PDFContentTextModelItem::isParagraphStart). The result equals
    /// inserted(position, lines[0], isLineStart) followed, for each further line, by a line break at
    /// the place behind the items inserted before (splitLine there: the items behind the place on its
    /// line go to the new line) and the insertion of the line in front of the first item of the new
    /// line - except that the line marker of a line, which gets items, is not kept:
    ///  - the new line k begins at the origin of the line before moved by the leading down its y axis
    ///    (TL of the run of the last glyph in front of the break on its line, else of the run getRunAt
    ///    gives at \p position; 1.2 x the font size, when TL is 0); the items of the line of
    ///    \p position behind it (the tail) continue the last new line; the lines behind move down by
    ///    the sum of the leadings;
    ///  - a line, which stays empty (the line of \p position, when nothing is in front of the first
    ///    break; a line between two breaks; the last line, when nothing is behind the last break),
    ///    gets a zero spacer (a line marker, written as "[0] TJ") of that run;
    ///  - the wraps take the new items as items inserted at \p position (inserted).
    /// \param position The place (cut to the model); \p isLineStart as inserted
    /// \param end The position behind the last inserted item (the first item of the last line, when
    ///        it has none of the text: the caret after Enter is at the start of that line)
    /// \returns the model unchanged (\p end = \p position) for no item and no line break, and for a
    ///          model without a run
    /// Bound of the work: the items of the model, the new items and the wraps, each a fixed number of
    /// times.
    PDFContentTextModel insertedLines(size_t position, std::vector<std::vector<PDFContentTextModelItem>> lines, bool isLineStart, size_t* end) const;

    // ---- additions of the fix package FX8 (review R9; appended - the text commands) ----

    /// A model, whose items (so its lines) and start matrix are mapped by \p transform of the object
    /// space: the text space of every item is followed by \p transform, the glyphs move inside of the
    /// object space, getMatrix stays. A clipping text moved in place (R9-8: the move of the default
    /// space expressed in the object space), the transform of the own override of the text object
    /// baked into its glyphs (R9-1; withOverride gives the model its matrix then).
    PDFContentTextModel transformed(const QTransform& transform) const;

    /// A model with another matrix of the object space (getMatrix) and other overridden properties
    /// (getOverriddenProperties): a command bakes the own override of the text object (its transform,
    /// some of its properties) into the model and writes the text without (that part of) it
    PDFContentTextModel withOverride(const QTransform& matrix, const PDFContentStatePropertySet& overriddenProperties) const;

    // ---- replacements of ranges in one pass (appended) ----

    /// getRunAt with the line of a position, which ends a line and begins the next one, chosen:
    /// \p isLineStart true takes the next line (its first glyph from the position on, else the item at
    /// the position), false is getRunAt(position)
    std::optional<size_t> getRunAt(size_t position, bool isLineStart) const;

    /// Ranges replaced by typed texts in one pass (Replace, Replace All, typing, typing over a
    /// selection). The replacements are taken in the order given; each begins at or behind the end of
    /// the one before (first >= first + count of the previous one) and lies inside of the model.
    ///  - A range (count > 0) belongs to the line of its first item, also when that item begins a
    ///    line: its new text begins at the place of that item. An insertion (count 0) at a position,
    ///    which ends a line and begins the next one, continues the line before, unless isLineStart.
    ///  - The new items are laid out from that place by their advances (9.4.4); the items of the line
    ///    behind the range follow the last new item as a block (their own distances kept). A line break
    ///    of a new text begins a new line at the start of the line moved down its y axis by the leading
    ///    (TL of the run of the last glyph in front of the break on its line, else of getRunAt(first,
    ///    count > 0 || isLineStart); 1.2 x the font size, when TL is 0); the items of the line behind
    ///    the range continue the last new line, the lines behind move down by the sum of the leadings.
    ///    A line, which stays empty in front of a break, and a last new line without an item behind it
    ///    get a zero spacer (a line marker). A range removed without a new text: the items behind it
    ///    on its line move to the end of the item in front of it on its line, else to the place of its
    ///    first item (as removed).
    ///  - A hard line end (PDFContentTextModelItem::isParagraphStart) of a line stays on the first item
    ///    the line has afterwards; the first item of a line begun by a break has one.
    ///  - Marked content: a wrap, which contains the whole range, contains its new text; a wrap, which
    ///    the range only overlaps or which ends or begins at the range, does not (a wrap inside of the
    ///    range stays empty in front of the new text). An insertion is taken by the wraps as inserted
    ///    takes it, except at a line start (isLineStart): a wrap, which begins there, takes the text,
    ///    one which ends there does not.
    /// \param ends For each replacement the position behind its new items in the result (the start of
    ///        its last new line, when that line has no item of the text)
    /// \returns no value, when a replacement lies outside of the model or in front of the end of the
    ///          one before, and for a model without a run; an empty result keeps one line marker (as
    ///          removed)
    /// Bound of the work: the items of the model, the new items, the wraps (each by a binary search
    /// over the replacements), each a fixed number of times.
    std::optional<PDFContentTextModel> replacedRanges(std::vector<PDFContentTextReplacement> replacements, std::vector<size_t>* ends) const;

    /// R12-5: appended for many models at once (MergeTexts): the models in their order, each mapped
    /// by its matrix (the same count as \p others; a missing matrix is the identity), the lines
    /// computed once - the result of appended applied for each model in turn.
    /// Bound of the work: the items, the runs and the wraps of all models, each once.
    PDFContentTextModel appended(const std::vector<PDFContentTextModel>& others, const std::vector<QTransform>& matrices) const;

    /// The box of the text as it is drawn, in the default space of its container: the quads of its
    /// items (getItemQuad) mapped by getMatrix; a null rectangle for a text without items
    QRectF getDrawnBoundingBox() const;

private:
    friend class PDFContentTextModelBuilder;

    /// Computes the lines and the line index of every item from the text matrices
    void computeLines();

    PDFContentNodeId m_textObjectId;
    PDFContentStatePropertySet m_overriddenProperties;
    PDFContentStateLeak m_leak;
    QTransform m_startMatrix;
    PDFContentTextEditability m_editability = PDFContentTextEditability::NotText;
    QTransform m_matrix;
    PDFContentResolvedStatePointer m_beginState;
    PDFContentSymbolicStatePointer m_beginSymbolicState;
    bool m_isClipping = false;
    std::vector<PDFContentTextModelItem> m_items;
    std::vector<PDFContentTextRun> m_runs;
    std::vector<PDFContentTextLine> m_lines;
    std::vector<PDFContentTextWrap> m_wraps;
};

}   // namespace pdf

#endif // PDFCONTENTTEXT_H
