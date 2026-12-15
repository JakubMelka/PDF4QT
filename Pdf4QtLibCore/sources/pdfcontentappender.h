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

#ifndef PDFCONTENTAPPENDER_H
#define PDFCONTENTAPPENDER_H

#include "pdfcms.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_shapes.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontentimages.h"
#include "pdfdocument.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QTransform>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFFont;
class PDFOperationControl;
struct PDFContentEditSnapshot;

// Edit Content: the frame for other tools (GUI_overhaul/edit_tool/zadani_jadro.md 4.14, zadani.md 12.7). A tool
// without a canvas, which adds content to the pages of a document - a line of text, a path, an image, optionally in
// a layer and marked as an artifact or as content of a new structure element - uses this narrow facade instead of the
// session, the commands and the document writer. It adds NOTHING to the write rules: every object is added by the
// commands of the editor (AddText, AddPath, AddImage, AssignLayer, MarkArtifact, TagContent), so the rules R-1 to R-7
// (the resources, the names, the residual graphics state, the delimiters at the joints, the consistency of the
// structure) are those of the core, for every caller the same. The tool convert.ocr is closed (O32): nothing here is
// written for it, and PDFPageDrawing and PDFOCRTextLayerWriter do not change. The tool edit.page-numbers adds its
// numbers by addText with a line (below, "a line of text by its anchor").
//
// =====================================================================================================================
// CONTRACT 7 - PDFContentAppender
// =====================================================================================================================
//
// What goes in: a document (immutable, shared), the color management of the caller (may be null), and calls
// "add to the page i" in ANY order of the pages. What comes out: finish() gives a new document with the content
// added - the input document is never changed - or no document with the errors.
//
// No canvas, no selection, no Undo anybody shows (the undo stack of the scratch session is thrown away with it), no
// event loop (only the synchronous functions of the session are used: loadContainer, loadLayers, loadStructure,
// execute, createSnapshot - never request...), any ONE thread: the appender and everything it creates belong to
// the thread, which created it, and it is not reentrant. The font provider of a new text asks the font database of
// the system: the thread needs a QGuiApplication, as every run of the tool Edit Content does.
//
// The coordinates: points of the unrotated default user space of the page (ISO 32000-2, 8.3.2.3): the origin, the
// y axis up, /Rotate and /UserUnit NOT applied - what the listing of the mode list calls the space of the page. A
// page, whose own content leaves another matrix at its end, gets the content in the default space all the same (the
// command places a new node by the matrix of its place: transform = matrix x CTM(place)^-1).
//
// The place of the new content in the page: at the end of the content of the page (PDFContentContainer::
// getAppendIndex of the root: before an Opaque tail the builder could not split) - drawn OVER everything; with
// Placement::isBelowContent at the index 0 of the root - drawn UNDER everything (a background, a watermark).
//
// The graphics state the old content leaves (R33-7): a page content may end outside of every q ... Q with a clipping
// path (W n), an ExtGState (constant alphas, a blend mode, a soft mask, overprint) or another state in effect
// (ISO 32000-2, 8.4.1, 8.4.2: only q / Q balance is required) - all of it would apply to content added behind it.
// Before the first object OVER the content of a page in a batch, the appender wraps the old content - the children
// of the root before the append index - into ONE new group q ... Q at the index 0 (PDFContentAppenderWrapCommand:
// the children move into it as they are; Q restores the state of the beginning of the content, so the new content
// starts from the initial state of the page). A page without content before the append index is not wrapped; an
// object below the content needs no wrap. An unbalanced old content (more q than Q, an open marked content) keeps
// its unclosed node inside of the group: the editor writes its closing operators as soon as something is written
// behind it (getAppendIndex, "An unclosed node with nothing wrong inside"), so the Q of the wrap ends the state of
// the page all the same. A page returned to in a later batch is wrapped once more (one more level of q per return).
// The wrap is a command of the session of the batch: a refused add takes it back with the rest of the call.
// Rows: appenderPathOnPage (the old content inside of q ... Q), appenderIsolatesOldState (a page ending in
// "0 0 1 1 re W n" and "/GS0 gs" with /ca 0: the added object is in the rendered result), appenderUnbalancedOldContent.
//
// ---- the batch ----
//
// The session of the editor holds every container it has loaded, and the document writer gets one snapshot of all
// changed pages: a tool, which adds a line to 10 000 pages through one session, would hold 10 000 trees. The
// appender therefore works in BATCHES:
//   - it holds the current document (first the input), ONE scratch session over it ("the session of the batch",
//     created by the first add after a flush) and the set of the pages loaded into it;
//   - add...(pageIndex): a page, which is not loaded in the session of the batch - when the session holds
//     getBatchPageCount() pages already, flush() first; then PDFContentEditSession::loadContainer of the PAGE ONLY
//     (no form, no pattern cell: content appended at the root of a page needs neither);
//   - flush(): PDFContentEditSession::createSnapshot, PDFContentDocumentWriter::write into a PDFDocumentBuilder of
//     the current document, PDFDocumentBuilder::build - the result is the new current document; then the session
//     is DESTROYED, which releases every container, the undo stack, the new objects and the fonts of the batch.
//     Nothing is written to a file: the documents share their unchanged objects (implicitly shared);
//   - finish(): flush(), then the current document.
// So at any time at most getBatchPageCount() page containers live (DEFAULT_BATCH_PAGE_COUNT 32; 1 ...
// MAXIMUM_BATCH_PAGE_COUNT 256). The proof is a count, not a measurement of memory: getMaximumLoadedPageCount() -
// the largest number of containers the session of a batch ever held (PDFContentEditSession::getContainerKeys().size()
// read after every load) - and getFlushCount(). Cost named, not hidden: one PDFDocumentBuilder::build and one new
// PDFDocument (its catalog and page tree are read again) per batch - O(objects of the document) per batch; the write
// of a snapshot of pages only walks no resources of the document (the walk runs only for a written form or pattern),
// so a flush costs the changed pages and the build; one read of the layers model per batch (only /OCProperties);
// with a tagging one read of the structure model per batch (O(elements) - see "The costs" below).
//
// A caller, which adds to the pages in ascending order, loads every page once. A caller, which returns to a page of
// an earlier batch, pays one more load and write of that page - correct, only slower.
//
// ---- errors ----
//
// Every add returns false with a text and adds nothing, when: the appender is finished or has failed; the page does
// not exist ("The page %1 does not exist." with the number of the page from 1; a negative index has no page number:
// "The page does not exist."); the page cannot be loaded or is read-only (the text of the session or
// "The content of the page %1 cannot be changed."); a command refuses (its text); the layer of the placement is no
// layer of the document ("The layer does not exist."); the run was canceled (an empty text). A refused add leaves
// the batch as it was: the objects added before stay.
// flush() / finish() fail with a text, when the writer reports errors of pages (PDFContentWriteResult::Status::
// PageErrors: the texts are in getPageErrors() by page; NOTHING of the batch is written, the current document stays
// the one before the batch, and the appender has failed: every later call is refused - a tool never returns a
// document, which misses a part of what it was asked to add), when the document cannot be built (the message of
// PDFException), or when the run was canceled (an empty text; the appender has failed).
//
// ---- layers ----
//
// Placement::layer names an optional content group of the CURRENT document by its object reference (a group of
// PDFContentLayersModel::getLayers). addLayer(name) creates a new layer and returns its reference: it flushes the
// batch, executes AddLayer in a session of its own, writes it and finds the one group, which the new document has
// and the old one had not - a REAL reference, valid for every later call (PDFDocumentBuilder keeps the numbers of
// the existing objects). A name the model refuses (empty, only spaces, too long): no reference and its text.
// The content gets its layer by AssignLayer after it was added (pdfcontentcommands_layers.h, contract 5: a marked
// content sequence /OC /MCn BDC ... EMC with a /Properties entry; ISO 32000-2, 8.11.3.2).
//
// ---- tagging (ISO 32000-2, 14.8.2.2 real content and artifacts) ----
//
//   Tagging::None      the content is added as it is (in a tagged document it is content without a tag).
//   Tagging::Artifact  MarkArtifact (pdfcontentcommands_structure.h, contract 3): /Artifact BMC, or /Artifact <<
//                      /Type /<artifactType> [/Subtype /<artifactSubtype>] >> BDC. Types: Pagination, Layout, Page,
//                      Background (14.8.2.2.2); subtypes with Pagination: Header, Footer, Watermark. A type the list
//                      PDFContentStructureTypes::getArtifactTypes does not have is refused by the command. Works in
//                      a document without a structure tree too and creates none.
//   Tagging::Element   TagContent by a type (contract 2 of that header): a NEW structure element of elementType
//                      (/P, /Span, /Figure, ...) with the content as its marked content; a document without a
//                      structure tree gets one (the root, one Document element, /MarkInfo).
// When both a layer and a tagging are given, the layer is assigned FIRST and the tagging second: the layer wrapper
// stays inside of the tagged sequence (the rule of TagContent, 8.11.3.2).
// A new text and its tagging are one object each: addText of several lines is one text object and gets one tag.
//
// ---- what a new text is ----
//
// The text is written by AddText: in fallback fonts of the session made of a system font - an embedded subset of the
// TrueType font, where the face allows it, else a Type 3 font of its outlines (pdfcontentfonts.h, contract 3; a
// face with CFF outlines, a variable font and a synthesized style stay Type 3). For a Type 3 text the rendering
// modes 3 and 7 hide it (it is not rendered); stroking (modes 1, 2, 5, 6) and clipping (4 - 7) have no effect on it
// (ISO 32000-2, 9.3.6, the paragraph after Table 104). Two things follow for a caller, and the note for the plans
// of the gated tools says them: (1) addText takes no text rendering mode, no horizontal scaling and no text matrix
// (PDFContentNewTextOptions has none; no option is added in this stage) - an OCR text layer through the appender
// needs the mode 3 (invisible), the horizontal scaling (Tz, to fit a word into its box) and a text matrix (a rotated
// or skewed scan) as options of AddText, and a skip or a fallback per character no font has; (2) a character no font
// of the system has makes the page fail at the write.
//
// ---- the costs the earlier stages left (R28-12 of GUI_overhaul/review/pe5_review_R28.md, the item 11 of the report
//      of stage E4, the copy of the structure model per structure command) ----
//
//   FIXED NOW (the package of this file):
//    - PDFCatalog::getPageIndexFromPageReference is a linear search over the pages; the place of a new element
//      (TagContent, rule 3) asks it per element, so the first tagging of P pages one after another costs about
//      P^3 / 6 comparisons. Fix: a map page reference -> index built with the page list of the catalog. Row:
//      catalogPageIndexLookup (a count of comparisons is not observable - the row proves the answers: every page,
//      a reference, which is no page, a document of 3 000 pages answered through the map).
//    - One session for all pages: the batch above.
//   NOTED FOR THE GATED TOOLS (not fixed; the section "For the plans of the gated tools" of pe6k6_state.md):
//    - a structure command copies the model once (O(elements)); Tagging::Element over P pages of a document of E
//      elements costs P x E, the session of each batch reads the model again, and the writer writes the whole
//      /ParentTree again once per batch (a changed item of the parent tree rewrites it whole - O(parent tree) per
//      flush). Tagging::Artifact of new content changes the content alone: MarkArtifact reads the model once per
//      batch session (it asks for the model to judge the place) and never copies it;
//    - PDFContentTagging::classify walks every element per classified page (the GUI pays it; the appender never
//      classifies);
//    - the removal of the content of a deleted layer walks the resources of all pages (DeleteLayer; the appender
//      deletes no layer).
//   NO COST IN THE USE OF THE FACADE: getNodesOfElement, getTableAttributes / findIdentifiers, the two copies of
//   DeleteTag and SetTagProperties (commands the facade never makes); R20-12 (the backdrop of a pattern cell: the
//   scene of the GUI).
//
// ---- a line of text by its anchor (Add Page Numbers, GUI_overhaul/page_numbers/plan.md 4.1) ----
//
// addText with a PDFContentAppenderLinePlacement adds ONE line - a text with a line break (U+000A, U+000D, U+2028) is
// refused with a text before anything is loaded, the wrap of the options is never used - and places it by its anchor,
// in one unit with the layer and the tagging:
//   1. AddText with the origin of the first glyph at the anchor point P (the page space, as addText above);
//   2. the line read from the model of the new text (PDFContentTextCommands::getModel): its start S is the origin of
//      the first item, its end E the origin of the last item moved by its advance (ISO 32000-2, 9.4.4 - the widths
//      the font of the new text writes, never the font metrics of Qt), both mapped to the page space by the matrix of
//      the model; the anchor of the line A = S (Left), (S + E) / 2 (Center) or E (Right), raised for
//      VerticalAnchor::Middle by half of the cap height (below) along the y axis of the text space of the first item;
//   3. ONE Transform (PDFContentCommandFactory::createTransform: the text object gets its wrap "q ... cm ... Q", R-1)
//      by the matrix getLineMatrix(P, A, rotation) = translate(-A) x rotate(rotation) x translate(P) (QTransform order:
//      the first factor applies first). It moves A to P and turns the line about P counterclockwise in the page space,
//      [cos sin -sin cos 0 0] of ISO 32000-2, 8.3.3 - 90 degrees: [0 1 -1 0]. No transform, when the matrix is the
//      identity (Left, BaseLine, the rotation 0);
//   4. the layer, then the tagging (as every add). A refused step takes back the text and the transform with it.
// The rotation is 0, 90, 180 or 270 degrees; another value is refused with a text, nothing is loaded.
//
// The middle of the line: the base line raised by half of a cap height x the font size. The cap height is the one of
// the line placement (PDFContentAppenderLinePlacement::capHeight), when the caller gives one in (0, MAXIMUM_CAP_HEIGHT]
// - a caller, which places many lines (Add Page Numbers), gives one value for all of them, so every line of its run
// has the same middle; else the cap height of the font of the first glyph (getCapHeight): /CapHeight of its font
// descriptor (ISO 32000-2, 9.8.1, Table 120 - the top of flat capital letters), when it is in (0, MAXIMUM_CAP_HEIGHT]
// em; else /Ascent in the same range (a Type 3 fallback font has no /CapHeight, its /Ascent is the top of the box of
// its glyphs so far - it grows with the glyphs of the font, so two lines of one font can get different middles); else
// DEFAULT_CAP_HEIGHT. An embedded TrueType subset writes /CapHeight from sCapHeight of the "OS/2" table of its face
// only, when the table has it (version 2 and later, pdfcontentfontembedding, rounded to 1/1000 of the em); else the
// value of its /Ascent. The values come from fonts of the session (system fonts), never from the document.
// Rows: appenderLineAnchors, appenderLineMiddle, appenderLineMiddleFallbacks, appenderLineRotations,
// appenderLineBreakRefused, appenderLineRotationRefused, appenderLineRefusedTaggingTakesBack, appenderLineArtifactAndLayer.
//
// Threads and ownership: the appender owns its scratch session (a QObject without a parent, created and destroyed in
// the thread of the appender) and co-owns the documents; the caller owns the appender and may destroy it at any
// time between two calls (a batch, which was not flushed, is lost).
//
// Test rows (UnitTestsContentAppender; the documents are built by the rows, the expected bytes are worked out from
// the write rules of the commands - the brief of the package has them one by one):
//   appenderTextOnPage, appenderPathOnPage, appenderImageOnPage, appenderBelowContent, appenderPageSpaceIgnoresRotation,
//   appenderResidualMatrix, appenderLayer, appenderNewLayer, appenderLayerAcrossBatches, appenderArtifact,
//   appenderArtifactTypeRefused, appenderElement, appenderElementCreatesStructure, appenderLayerInsideTag,
//   appenderBatchCounts, appenderBatchReturnsToPage, appenderInputUnchanged, appenderPageMissing,
//   appenderReadOnlyPage, appenderFailedWriteFailsAll, appenderCanceled, appenderFinishedRefuses,
//   appenderWithoutEventLoop, appenderInWorkerThread, catalogPageIndexLookup.

/// Where and as what the new content of one add goes (a plain value)
struct PDFContentAppenderPlacement
{
    enum class Tagging
    {
        None,       ///< Content without a tag
        Artifact,   ///< An artifact (artifactType, artifactSubtype)
        Element     ///< The content of a new structure element (elementType)
    };

    PDFObjectReference layer;       ///< An optional content group of the current document; not valid: no layer
    Tagging tagging = Tagging::None;
    QByteArray artifactType;        ///< Tagging::Artifact: Pagination, Layout, Page, Background; empty: an artifact without a type
    QByteArray artifactSubtype;     ///< Tagging::Artifact with a type: Header, Footer, Watermark; empty: none
    QByteArray elementType;         ///< Tagging::Element: the structure type of the new element (P, Span, Figure, ...)
    bool isBelowContent = false;    ///< The content is drawn under the content of the page instead of over it
};

/// How addText with a line places its line (a plain value; the contract, "a line of text by its anchor"): the anchor
/// of the line goes to the point given to addText, then the line turns about that point
struct PDFContentAppenderLinePlacement
{
    enum class HorizontalAnchor
    {
        Left,       ///< The start of the base line (the origin of the first glyph)
        Center,     ///< The middle between the start and the end of the base line
        Right       ///< The end of the base line (the origin of the last glyph moved by its advance)
    };

    enum class VerticalAnchor
    {
        BaseLine,   ///< On the base line
        Middle      ///< The middle of the line: the base line raised by half of the cap height - the placement's capHeight, when it is given, else that of its first font
    };

    HorizontalAnchor horizontalAnchor = HorizontalAnchor::Left;
    VerticalAnchor verticalAnchor = VerticalAnchor::BaseLine;
    int rotation = 0;   ///< The base line turned counterclockwise in the page space: 0, 90, 180 or 270 degrees (another value is refused)
    PDFReal capHeight = 0.0;    ///< VerticalAnchor::Middle: the cap height as a part of the font size; a value outside (0, MAXIMUM_CAP_HEIGHT] = the cap height of the font (getCapHeight)
};

/// Adds content to the pages of a document for a tool without a canvas (the contract above).
class PDF4QTLIBCORESHARED_EXPORT PDFContentAppender
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentAppender)

public:
    /// Pages, whose containers one batch holds at most
    static constexpr int DEFAULT_BATCH_PAGE_COUNT = 32;
    static constexpr int MAXIMUM_BATCH_PAGE_COUNT = 256;

    /// \param document The document (never changed); a null document makes every call fail
    /// \param cms The color management of the caller; may be null
    explicit PDFContentAppender(PDFDocumentPointer document, PDFCMSPointer cms);
    ~PDFContentAppender();

    PDFContentAppender(const PDFContentAppender&) = delete;
    PDFContentAppender& operator=(const PDFContentAppender&) = delete;

    /// The pages of one batch (bounded to 1 ... MAXIMUM_BATCH_PAGE_COUNT); a change holds from the next batch
    void setBatchPageCount(int count);
    int getBatchPageCount() const { return m_batchPageCount; }

    /// The run asks it between the pages and gives it to the session and to the writer; may be null
    void setOperationControl(const PDFOperationControl* control) { m_control = control; }

    /// The document all flushed batches made (the input before the first flush)
    PDFDocumentPointer getDocument() const { return m_document; }

    /// A new layer of the document (the contract, "layers")
    /// \returns its reference; a reference, which is not valid, with \p errorText
    PDFObjectReference addLayer(const QString& name, QString* errorText);

    /// A new text object: its first line begins at \p origin (the origin of its first glyph on the baseline)
    /// \param pageIndex Index of the page from 0
    /// \param origin Points of the unrotated default user space of the page
    /// \param text The text (the rules of a typed text: PDFContentTextModel; U+000A breaks the line)
    /// \param options The font, the size, the color and the wrapping (PDFContentTextCommands::createAddText)
    bool addText(PDFInteger pageIndex, const QPointF& origin, const QString& text, const PDFContentNewTextOptions& options, const PDFContentAppenderPlacement& placement, QString* errorText);

    /// A new path in the space of the page (PDFContentShapeCommands::createAddPath)
    bool addPath(PDFInteger pageIndex, const PDFContentPath& path, const PDFContentShapeAppearance& appearance, const PDFContentAppenderPlacement& placement, QString* errorText);

    /// A new image: \p matrix maps its unit square to the space of the page (the caller multiplies the orientation
    /// of the source in, as PDFContentImageCommands::createAddImage asks)
    bool addImage(PDFInteger pageIndex, const PDFContentImageSourcePointer& image, const QTransform& matrix, bool isInterpolated, const PDFContentAppenderPlacement& placement, QString* errorText);

    /// Writes the batch into the current document and releases its session (the contract, "the batch"). A batch
    /// without a change only releases the session.
    bool flush(QString* errorText);

    /// flush(), then the document; the appender is finished afterwards (every add is refused)
    /// \returns a null pointer with \p errorText, when the last flush failed
    PDFDocumentPointer finish(QString* errorText);

    /// The appender is finished or a flush has failed
    bool isFinished() const { return m_isFinished; }
    bool isFailed() const { return m_isFailed; }

    // ---- counts (the proof of the batch; also what a tool tells in its result) ----

    /// The containers the session of the batch holds now (0 without one)
    size_t getLoadedPageCount() const;

    /// The largest number of containers a session of a batch ever held
    size_t getMaximumLoadedPageCount() const { return m_maximumLoadedPageCount; }

    /// The flushes, which wrote a batch (a flush without a change does not count)
    PDFInteger getFlushCount() const { return m_flushCount; }

    /// The pages written so far (indices from 0) and the objects added by the calls, which succeeded
    const std::set<PDFInteger>& getPagesChanged() const { return m_pagesChanged; }
    PDFInteger getObjectsAdded() const { return m_objectsAdded; }

    /// The errors of the pages of a failed flush: the page index -> the texts
    const std::map<PDFInteger, QStringList>& getPageErrors() const { return m_pageErrors; }

    // ---- a line of text by its anchor (the contract above; Add Page Numbers) ----

    /// The cap height of a line, whose font has neither /CapHeight nor /Ascent (a part of the font size)
    static constexpr PDFReal DEFAULT_CAP_HEIGHT = 0.7;

    /// The largest cap height taken from a font or from a line placement (a part of the font size): a larger value
    /// would put the line far from its anchor
    static constexpr PDFReal MAXIMUM_CAP_HEIGHT = 2.0;

    /// A new text object of ONE line placed by its anchor (the contract, "a line of text by its anchor"): the anchor of
    /// \p line goes to \p anchor, the line turns about \p anchor by the rotation of \p line
    /// \param pageIndex Index of the page from 0
    /// \param anchor Points of the unrotated default user space of the page
    /// \param text One line (the rules of a typed text: PDFContentTextModel); a line break is refused with a text
    /// \param options The font, the size and the color (the wrap is not used: one line is never wrapped)
    bool addText(PDFInteger pageIndex, const QPointF& anchor, const QString& text, const PDFContentNewTextOptions& options,
                 const PDFContentAppenderLinePlacement& line, const PDFContentAppenderPlacement& placement, QString* errorText);

    /// The cap height of a font as a part of the font size, for the middle of a line (the contract): /CapHeight of its
    /// descriptor, else /Ascent, each only in (0, MAXIMUM_CAP_HEIGHT], else DEFAULT_CAP_HEIGHT (also for nullptr)
    static PDFReal getCapHeight(const PDFFont* font);

    /// The value is a cap height the appender takes: finite, in (0, MAXIMUM_CAP_HEIGHT]
    static bool isCapHeight(PDFReal capHeight);

    /// The matrix of the transform of a line (the contract, step 3): translate(-lineAnchor) x rotate(rotation) x
    /// translate(anchor) - \p lineAnchor goes to \p anchor, the line turns counterclockwise about it. The rotation 0,
    /// 90, 180 or 270 degrees gives exact entries (0, 1, -1); another value gives the identity.
    static QTransform getLineMatrix(const QPointF& anchor, const QPointF& lineAnchor, int rotation);

    /// The rotation is one addText with a line takes: 0, 90, 180 or 270
    static bool isLineRotation(int rotation);

private:
    /// Makes the command of one add: the parent is the root of the page, the index the place of the new content
    using CommandFactory = std::function<PDFContentCommandPointer(const PDFContentNodeReference& parent, PDFInteger index)>;

    /// Makes the command, which adjusts the object one add has just added (the node of the object): true with no
    /// command - nothing to adjust; false with the text - the add is refused and taken back
    using AdjustFactory = std::function<bool(const PDFContentNodeReference& node, PDFContentCommandPointer* command, QString* errorText)>;

    /// The appender takes a call: false with the text, when it is finished or has failed (a canceled run: no text)
    bool checkUsable(QString* errorText) const;

    /// The page exists, is loaded into the session of the batch (a session made, or a flush first, when the batch is
    /// full) and can be changed
    bool ensurePage(PDFInteger pageIndex, QString* errorText);

    /// One add: the object of \p createCommand, then its layer, then its tagging - one unit (contract 7)
    bool addObject(PDFInteger pageIndex, const PDFContentAppenderPlacement& placement, const CommandFactory& createCommand, QString* errorText);

    /// addObject with the adjustment of the added object between the object and its layer (one unit: a refused layer or
    /// tagging takes back the adjustment too); \p adjust may be empty
    bool addObject(PDFInteger pageIndex, const PDFContentAppenderPlacement& placement, const CommandFactory& createCommand, const AdjustFactory& adjust, QString* errorText);

    /// The transform of a line just added by addText with a line (the contract, steps 2 and 3)
    bool createLineTransform(const PDFContentNodeReference& node, const QPointF& anchor, const PDFContentAppenderLinePlacement& line, PDFContentCommandPointer* command, QString* errorText) const;

    /// Writes a snapshot into the current document: true and the new document in m_document; false with the text and
    /// the appender failed (the errors of the pages in m_pageErrors), m_document as it was
    bool write(const PDFContentEditSnapshot& snapshot, std::vector<PDFInteger>* pagesChanged, QString* errorText);

    /// The appender has failed; every later call is refused (\p isCanceled: without a text)
    void setFailed(bool isCanceled);

    /// Destroys the session of the batch (its containers, its undo stack, its new objects and fonts)
    void releaseSession();

    PDFDocumentPointer m_document;
    PDFCMSPointer m_cms;
    const PDFOperationControl* m_control = nullptr;
    std::unique_ptr<PDFContentEditSession> m_session;   ///< The session of the batch; null between a flush and the next add
    std::set<PDFInteger> m_loadedPages;                 ///< The pages loaded into m_session
    std::set<PDFInteger> m_wrappedPages;                ///< The pages of m_session, whose old content is wrapped into q ... Q already (R33-7)
    int m_batchPageCount = DEFAULT_BATCH_PAGE_COUNT;
    int m_sessionBatchPageCount = DEFAULT_BATCH_PAGE_COUNT; ///< The bound of the batch of m_session (m_batchPageCount when it was made)
    bool m_isCanceled = false;                          ///< The appender has failed by a cancellation
    size_t m_maximumLoadedPageCount = 0;
    PDFInteger m_flushCount = 0;
    PDFInteger m_objectsAdded = 0;
    std::set<PDFInteger> m_pagesChanged;
    std::map<PDFInteger, QStringList> m_pageErrors;
    bool m_isFinished = false;
    bool m_isFailed = false;
};

}   // namespace pdf

#endif // PDFCONTENTAPPENDER_H
