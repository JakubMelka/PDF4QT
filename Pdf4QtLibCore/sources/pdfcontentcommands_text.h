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

#ifndef PDFCONTENTCOMMANDS_TEXT_H
#define PDFCONTENTCOMMANDS_TEXT_H

#include "pdfcontentcommands.h"
#include "pdfcontentfonts.h"
#include "pdfcontenttext.h"
#include "pdfglobal.h"

#include <QColor>
#include <QCoreApplication>
#include <QPointF>
#include <QString>

#include <functional>
#include <optional>
#include <tuple>
#include <vector>

namespace pdf
{
class PDFContentCommandWork;
class PDFContentEditSession;

// Edit Content, stage E2, package P21 (the core of the text). Plan: zadani_jadro.md 4.5 (the
// commands AddText, EditText, SetTextProperties, MergeTexts, SplitText, ConvertTextToPaths,
// SetGlyphUnicode and their JSON types), 4.7 (text and fonts), zadani_gui.md 4.17 (undo by words);
// a command file of the core over pdfcontentcommandengine.h as pdfcontentarrange.*.
//
// This header is public and installed (the main CMakeLists.txt installs every header of the
// folder but pdfcontentcommandengine.h): it must not include pdfcontentcommandengine.h - the .cpp
// does, as pdfcontentarrange.cpp. The JSON types of the commands are registered by the static
// registration of the .cpp (PDFContentCommandFactory::registerType); no other file names them.
//
// Common rules of the commands of this file:
//  - A text is named by its TextObject node; places inside of it are positions and ranges of
//    PDFContentTextModel (item indices of the model read from the container at the moment the
//    command is applied).
//  - A command, which changes glyphs, rewrites the whole text object canonically
//    (PDFContentTextWriter): its node keeps its identifier, its children are new nodes. A text,
//    which is not editable (PDFContentTextModel::getEditability), is refused with the text of
//    PDFContentTextModel::getEditabilityText.
//  - Typed text: at most PDFContentTextModel::MAXIMUM_TEXT_LENGTH characters; a refused character
//    (PDFContentTextModel::isRefusedCharacter) refuses the command; U+000A is a line break (Enter),
//    U+000D and U+2028 are taken as U+000A too.
//  - Each character of a typed text is written by the three steps of zadani_jadro.md 4.7: the font
//    of the run at the place, else a fallback font of the session (PDFContentFontProvider, a new
//    state run), else a glyph "without a font" (the page cannot be written until it is removed).
//  - Insertion and deletion move only the rest of the line; Enter splits the line (the leading,
//    1.2 x the font size when TL is 0) and moves the following lines of the same object.
//  - Commands over a text of a page, which is read-only, of an Opaque node, or of a text, which is
//    not closed in the content, are refused as every command (PDFContentCommand).

/// The alignment of a wrapped text (zadani_jadro.md 4.7, the paragraph of the wrap)
enum class PDFContentTextAlignment
{
    Left,
    Center,
    Right
};

/// The wrap of a text: a property of the object in the session only (never written into the
/// document). The GUI keeps it for each text it edits (off for an existing text, on for a new
/// block) and gives it to every command, which changes the glyphs of that text; a command with
/// a wrap lays the text out again by it (greedy at spaces, to the width, with the alignment).
struct PDFContentTextWrapOptions
{
    bool isEnabled = false;
    PDFReal width = 0.0;                                        ///< In the default space of the container, along the base line of the first line (points); > 0
    PDFContentTextAlignment alignment = PDFContentTextAlignment::Left;

    bool operator==(const PDFContentTextWrapOptions&) const = default;
};

/// What SetTextProperties sets for a range of a text (zadani_gui.md 4.19, the card Text): each
/// value given is set for every glyph of the range, no value = kept.
///
/// Exported: the GUI calls its out-of-line member (isEmpty).
struct PDF4QTLIBCORESHARED_EXPORT PDFContentTextProperties
{
    std::optional<PDFReal> fontSize;                ///< Tfs, a finite number other than 0
    std::optional<PDFReal> characterSpacing;        ///< Tc, finite
    std::optional<PDFReal> wordSpacing;             ///< Tw, finite (applies to the single-byte code 32 only)
    std::optional<PDFReal> horizontalScaling;       ///< Tz in percent, finite and > 0
    std::optional<PDFReal> rise;                    ///< Ts, finite
    std::optional<PDFReal> leading;                 ///< TL (Line spacing) in unscaled text space units, finite and > 0: the runs of the range get TL (Enter and the wrap use it), and every line with an item of the range except the first line of the text gets this distance of its base line from the line before (PDFContentTextModel::withLinePitch; the lines behind move with it)
    std::optional<TextRenderingMode> renderingMode; ///< Refused for a range with a glyph of a Type 3 font (ISO 32000-2, 9.3.6: it has no effect there)
    std::optional<PDFContentColorValue> fillColor;  ///< A device color (as set_appearance)
    std::optional<PDFContentColorValue> strokeColor;
    std::optional<PDFContentFontRequest> font;      ///< A system font: the glyphs of the range are written in fallback fonts of the request (an embedded TrueType subset where the face allows it, else Type 3 - pdfcontentfonts.h, contract 3)
    std::optional<PDFContentTextWrapOptions> wrap;  ///< The text is laid out again by the wrap (the range does not matter)

    bool isEmpty() const;
};

/// A new text block (AddText)
struct PDFContentNewTextOptions
{
    PDFContentFontRequest font;                     ///< The system font of the text (a fallback font of the session: an embedded TrueType subset where the face allows it, else Type 3)
    PDFReal fontSize = 12.0;
    PDFContentColorValue fillColor;                 ///< A device color; an empty value = black of DeviceGray
    PDFContentTextWrapOptions wrap;                 ///< On for a new block (zadani_jadro.md 4.7), when its width is > 0
};

/// The commands of the text (zadani_jadro.md 4.5, 4.7). Each create function returns a command,
/// which PDFContentEditSession::execute applies; the checks are made by apply (a refusal has
/// a translated text).
///
/// Threads and ownership: static, reentrant; the commands live in the thread of their session.
class PDF4QTLIBCORESHARED_EXPORT PDFContentTextCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentTextCommands)

public:
    PDFContentTextCommands() = delete;

    /// JSON keys of the operations of this file (besides "type", "id", "ids", "parent", "index")
    static constexpr const char* KEY_TEXT = "text";
    static constexpr const char* KEY_FIRST = "first";
    static constexpr const char* KEY_COUNT = "count";
    static constexpr const char* KEY_POSITION = "position";
    static constexpr const char* KEY_ITEM = "item";
    static constexpr const char* KEY_UNICODE = "unicode";
    static constexpr const char* KEY_X = "x";
    static constexpr const char* KEY_Y = "y";
    static constexpr const char* KEY_FONT_FAMILY = "fontFamily";
    static constexpr const char* KEY_BOLD = "bold";
    static constexpr const char* KEY_ITALIC = "italic";
    static constexpr const char* KEY_FONT_SIZE = "fontSize";
    static constexpr const char* KEY_CHARACTER_SPACING = "characterSpacing";
    static constexpr const char* KEY_WORD_SPACING = "wordSpacing";
    static constexpr const char* KEY_HORIZONTAL_SCALING = "horizontalScaling";
    static constexpr const char* KEY_RISE = "rise";
    static constexpr const char* KEY_LEADING = "leading";
    static constexpr const char* KEY_RENDERING_MODE = "renderingMode";
    static constexpr const char* KEY_FILL_COLOR = "fillColor";
    static constexpr const char* KEY_STROKE_COLOR = "strokeColor";
    static constexpr const char* KEY_WRAP = "wrap";             ///< { "enabled": bool, "width": number, "alignment": "left" | "center" | "right" }
    static constexpr const char* KEY_ENABLED = "enabled";
    static constexpr const char* KEY_WIDTH = "width";
    static constexpr const char* KEY_ALIGNMENT = "alignment";

    /// EditText, JSON "replace_text": the items [first, first + count) of the text replaced by
    /// \p text (count 0: an insertion at \p first; an empty text: a deletion). Undo by words
    /// (zadani_gui.md 4.17): an insertion merges with the insertion, which follows it right behind
    /// its last inserted item in the same text within PDFContentCommandHelper::MERGE_INTERVAL,
    /// unless its text ends with a space or a line break or the next one has a line break; a
    /// deletion of the item in front of the caret (Backspace) merges with the next such deletion
    /// right in front of it, a deletion of the item behind the caret (Delete) with the next one at
    /// the same position.
    /// \param wrap The wrap of the text (no value: the text is not laid out again)
    static PDFContentCommandPointer createReplaceText(PDFContentNodeReference text, size_t first, size_t count, QString newText, std::optional<PDFContentTextWrapOptions> wrap);

    /// EditText, JSON "set_text": the whole text replaced (the font and the state of the first run,
    /// the position of the first line, the leading of the first run between lines). Never merged.
    static PDFContentCommandPointer createSetText(PDFContentNodeReference text, QString newText, std::optional<PDFContentTextWrapOptions> wrap);

    /// EditText, JSON "join_lines": the line, which begins at \p position, joined to the line before
    /// it - the inverse of Enter (Backspace at the start of a line; Delete at the end of a line gives
    /// the start of the next line): its items continue behind the line before, the lines behind it
    /// move up by the distance of the two base lines, the spacer of an empty line goes
    /// (PDFContentTextModel::joinedLine). Never merged (a typed line break is not merged either).
    /// Refused, as unchanged, at a position, which is not the start of a line other than the first.
    /// \param wrap The wrap of the text (no value: the text is not laid out again)
    static PDFContentCommandPointer createJoinLines(PDFContentNodeReference text, size_t position, std::optional<PDFContentTextWrapOptions> wrap);

    /// SetTextProperties, JSON "set_text_properties": the properties of the items [first, first +
    /// count) (zadani_gui.md 4.19: the selected characters; the whole text for count = the item
    /// count). A dragged value merges with the next change of the same properties of the same
    /// range within the merge interval. A property, which the own override of the text holds (set
    /// for the whole text, R-1), leaves the override: every glyph gets the value of the override,
    /// the range the new one. A text, which begins to add to the clipping path (the modes 4 - 7),
    /// gets the rest of its override into its glyphs (a clipping text has no wrap); refused, when a
    /// part of it cannot be put there (a soft mask, a color space or a pattern of the whole text).
    static PDFContentCommandPointer createSetTextProperties(PDFContentNodeReference text, size_t first, size_t count, PDFContentTextProperties properties);

    /// AddText, JSON "add_text": a new text object at \p index of the children of \p parent
    /// (-1: at the end, PDFContentContainer::getAppendIndex), its first base line starting at
    /// \p origin (the default space of the container). The text is written in a fallback font of
    /// the session (QE.1). Refused for an empty text.
    static PDFContentCommandPointer createAddText(PDFContentNodeReference parent, PDFInteger index, QPointF origin, QString newText, PDFContentNewTextOptions options);

    /// MergeTexts, JSON "merge_texts" (QE.7): the texts (at least two, children of one parent) are
    /// one text object afterwards - the first one in the order of the content keeps its identifier
    /// and gets the items of the others at their places on the page (mapped into its object
    /// space); the others are removed (R-3). The own override of each text (a move, a color of
    /// the whole text: R-1) goes into its glyphs and runs; the merged text has none. Refused for a
    /// text, which is not editable, for texts under different current transformation matrices,
    /// which cannot be inverted, for a text, which adds to the clipping path (ISO 32000-2, 9.3.6),
    /// and when a painting object between two of the texts overlaps a text, which would move below
    /// it (the merged text is drawn at the place of the first one).
    static PDFContentCommandPointer createMergeTexts(std::vector<PDFContentNodeReference> texts);

    /// SplitText, JSON "split_text" (QE.7): the items behind \p position go to a new text object
    /// right behind the text (the same parent); both are rewritten, the own override of the text
    /// (R-1) goes into the glyphs and runs of both parts, neither has one. Refused at the position 0
    /// and at the end, and for a text, which adds to the clipping path (ISO 32000-2, 9.3.6).
    static PDFContentCommandPointer createSplitText(PDFContentNodeReference text, size_t position);

    /// ConvertTextToPaths, JSON "convert_text_to_paths": each text becomes a Group (q ... Q) of
    /// Path nodes - the outlines of its glyphs painted as the rendering mode of their run says
    /// (fill, stroke, both; invisible glyphs give no path) in the colors of the run. A text inside
    /// of tagged content gets the marked content /Span << /ActualText (its text) >> BDC ... EMC
    /// around the group, inside of the sequence; the structure element is never changed (ISO
    /// 32000-2, 14.9.4). The marked content inside of the text is written around the paths of its
    /// glyphs in the same nesting (an MCID, a layer); a sequence with an MCID and without
    /// /ActualText gets /Span << /ActualText (its glyphs) >> inside it. The own override of the text
    /// (R-1) goes into the paths and their states. The leak of the text is kept by a residual state run (R-3). Refused for
    /// a glyph without an outline (a Type 3 font of the document; a fallback font of the session
    /// has its outlines), and for a text, which adds to the clipping path.
    static PDFContentCommandPointer createConvertTextToPaths(std::vector<PDFContentNodeReference> texts);

    /// SetGlyphUnicode, JSON "set_glyph_unicode": the Unicode value of a glyph by a new /ToUnicode
    /// of its font. A simple font without /ToUnicode gets the complete map of every code with
    /// a Unicode value (else one entry would replace the meaning of the others); a font with one
    /// gets the mapping of the code replaced - its bfchar entries dropped, a bfrange over it split
    /// around it, one bfchar entry added, every other mapping kept as it is (no duplicate of the
    /// code: every reader reads the same value). FX10 (zadani_jadro.md 4.7: the value is a property
    /// of the font): the map is written into the object, which holds it, for the whole document -
    /// the /ToUnicode stream, when the font names one by a reference (every font dictionary, which
    /// shares the stream, follows: intended, the value belongs to the map), else the font dictionary
    /// gets /ToUnicode (a new stream) - as a replaced object of the session
    /// (PDFContentEditSession::setReplacedObject; a new object of the session is replaced the same
    /// way). The text object is not rewritten: every loaded text of the font, on every page, shows
    /// the new value (PDFContentEditSession::createRefreshedContainer), and so does every text
    /// loaded later; the document writer writes the object at its reference. A second change of the
    /// same font reads the replaced object. Refused for a spacer, for an empty or a refused value, for
    /// a glyph without a font, for a direct font dictionary without a map named by a reference and
    /// for a fallback font of the session (PDFContentFontProvider::isFallbackFont; a Type 3 font of
    /// the document is no fallback font).
    static PDFContentCommandPointer createSetGlyphUnicode(PDFContentNodeReference text, size_t item, QString unicode);

    /// The model of a text as the commands read it (PDFContentTextModel::create over the current
    /// container of the session); an empty model for a node, which is not loaded or no TextObject
    static PDFContentTextModel getModel(const PDFContentEditSession* session, const PDFContentNodeReference& text);

    /// The new items a typed text would make at a position (the three steps; no new object is
    /// created): for the GUI, which shows which characters go to a fallback font or have no font.
    /// One result per code point (a line break: Font).
    static std::vector<PDFContentTextEncoding> classifyText(PDFContentEditSession* session, const PDFContentNodeReference& text, size_t position, const QString& newText);

    /// EditText, JSON "replace_text_parts" (FX9, R11-9: Replace All of Find): the ranges of the items
    /// of the text, each (first, count, text) replaced by its text, in one command - the model is built
    /// once and the ranges are replaced from the last one to the first one, so the positions of every
    /// range are those of the text before the command. Without a wrap (the lines keep their breaks,
    /// the rest of a line moves). Never merged. Refused for an empty list, for more than
    /// PDFContentTextModel::MAXIMUM_TEXT_LENGTH ranges, for ranges, which overlap, are empty with an
    /// empty text or are not inside of the text, and for a text, which createReplaceText refuses.
    static PDFContentCommandPointer createReplaceTextParts(PDFContentNodeReference text, std::vector<std::tuple<size_t, size_t, QString>> parts);

    // ---- additions of the fix package FX10 ----

    /// JSON key of replace_text: true, when the place of the text is the start of a line (optional; missing = false)
    static constexpr const char* KEY_LINE_START = "lineStart";

    /// createReplaceText with the place of a position on a line boundary chosen (FX7's request 2): a position, which
    /// is both the end of a line and the start of the next one, is the start of the next line for \p isLineStart true
    /// (the caret at the start of a line: Enter there makes the empty line in front of it, a typed character goes in
    /// front of its first item), the end of the line before for false (createReplaceText). Every line break of the
    /// text is inserted in one pass (PDFContentTextModel::insertedLines). JSON: "lineStart": true.
    static PDFContentCommandPointer createReplaceText(PDFContentNodeReference text, size_t first, size_t count, QString newText, std::optional<PDFContentTextWrapOptions> wrap, bool isLineStart);

    // ---- addition of the fix wave E4 (FX27a, decision 2: ConvertColor of a text of more colors) ----

    /// A new color of a run (rewriteRunColors): the value as an operator of the content sets it, the color the canvas
    /// shows and the color space of the processor state (PDFContentColorSpaces::createProcessorSpace)
    struct RunColor
    {
        PDFContentColorValue value;     ///< A device space by its name, or the object of the space as the resources have it; the components; no pattern
        QColor displayColor;            ///< Resolved for the canvas (PDFContentColorSpaces::getDisplayColor)
        PDFColorSpacePointer space;     ///< The space of the state (not null)
    };

    /// The color a run gets: \p color no value keeps the color of the run; false (with \p errorText) refuses the command
    using RunColorFunction = std::function<bool(const PDFContentTextRun& run, bool isStroking, std::optional<RunColor>* color, QString* errorText)>;

    /// ConvertColor of a text, whose shows have more than one color of a paint (pdfcontentcommands_color.h, contract 2):
    /// the text object is rewritten canonically (PDFContentTextWriter, as SetTextProperties rewrites it) with the fill
    /// (\p isFill) and the stroke (\p isStroke) color of every run replaced by \p colorOf - show by show, each color
    /// from its own run. The text must be editable (PDFContentTextModel::isEditable; else the refusal of the model).
    /// The own override of the text object keeps everything but the colors asked for, which are baked into the runs
    /// first (R9-2). Nothing else changes: the items, their positions, the runs' other properties, the marked content
    /// inside (MCIDs, layer wrappers), the rendering modes (a clipping text is rewritten in place, R-1); behind the
    /// last show the colors are set back to what the original text object left behind (R-3, ISO 32000-2, 9.3.8: a
    /// color set inside of BT ... ET stays in effect after ET), so the content behind the text keeps its color.
    /// \param work The work of the command (pdfcontentcommandengine.h)
    /// \param isChanged Set, when a run got a new color (false: nothing was rewritten)
    static bool rewriteRunColors(PDFContentCommandWork& work,
                                 const PDFContentNodeReference& text,
                                 bool isFill,
                                 bool isStroke,
                                 const RunColorFunction& colorOf,
                                 bool* isChanged,
                                 QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_TEXT_H
