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

#ifndef PDFDOCUMENTTOOL_CONTENT_H
#define PDFDOCUMENTTOOL_CONTENT_H

#include "pdfdocumenttool.h"

namespace pdf
{

// Edit Content, stage E0, package P05. Plan: zadani_jadro.md 4.6 (table of parameters, execute);
// zadani.md KE.6, KE.8, KE.9, QE.3, QE.4, RE-15; zadani_overeni.md 7.1.

/// Edit Content (edit.content). The tool of the core: it writes the work of an editing session
/// (the parameter session of the panels) or replays a script of operations (the parameter
/// operations of MCP) and writes the result; in the mode list it only reads the structure of the
/// content of pages.
///
/// The application registers the tool (PDFAppBuiltinTools::registerAll); it is released in stage E6
/// without a developer switch.
///
/// Parameters (the names are PARAMETER_*; zadani_jadro.md 4.6):
///   - mode (Enum apply, list): list only reads; getResultKind tells them apart;
///   - session (Value PDFContentEditSnapshotPointer; the panels give it, not stored, not in MCP);
///   - operations (String, structured data up to MAXIMUM_OPERATIONS_LENGTH; the script of
///     PDFContentJson::readScript); checkGivenParameters refuses apply with none or both of
///     session and operations;
///   - no parameter for the files of images: add_image / replace_image name a file by its index
///     in PDFDocumentToolContext::images (pdfcontentmcp.h, contract 3);
///   - section, pages, depth, offset, maximumObjects, parent (mode list: the section, the pages,
///     the depth of the listing and its paging, the parent tag of the section structure);
///   - skipPages (PageSelection, panels only: pages left out after an error of writing);
///   - the options of the display of the editor (PARAMETER_SHOW_RULERS ... PARAMETER_LEFT_TAB;
///     zadani_gui.md 4.26): stored as the last values of the tool, given only by the panels,
///     never in MCP; apply and list do not read them.
///
/// Run (apply): the snapshot of session, or a session of its own over the input document, which
/// loads the touched containers in this thread and replays the script. Every container of the
/// snapshot and every page named in the revisions of the script is compared with the document of
/// the run by its fingerprint - a page of a script by its revision, which covers also the forms
/// its identifiers can name (PDFContentJson::getPageRevision, computed in a session of the page
/// alone, as the mode list computes it, also when the script names more pages); a mismatch is
/// Failed "The document changed in the meantime". An error of an operation of the script is
/// Failed with its path, nothing is written. An operation of a script, which changes nothing (a
/// reorder of an object to the place where it stands, clear_page of a page without content;
/// PDFContentCommand::isRefusedAsUnchanged), is no error: the script
/// goes on and the result lists it (DATA_OPERATIONS_WITHOUT_EFFECT); a script of only such
/// operations is NothingToDo. A page, which cannot be written, makes the run Failed with the
/// structured errors of the pages in the data (DATA_PAGE_ERRORS); the GUI offers to skip the
/// page. A skipped page stays as it is: a changed form, which it shares with a written page, is
/// not written either, and the result says so (DATA_FORMS_NOT_WRITTEN, FACT_FORMS_NOT_WRITTEN).
/// The result is the changed document with PDFModifiedDocument::Reset (KE.9).
///
/// Permission: Modify (bit 4 of ISO 32000-2, Table 22) for apply; CopyContent (bit 5, "copy or
/// otherwise extract text and graphics") for list, because the listing returns the text of the
/// pages (as convert.extract-text; owner 2026-11-26). apply is a change of the pages
/// (isPageChange): a certified document loses its certification with a warning; a signed one is
/// saved incrementally (QE.3). The declarations of PDF/A and PDF/UA are removed and
/// the result says so (QE.2).
///
/// Threads and ownership: one instance serves all runs (PDFDocumentTool): every function is const
/// and reentrant. A run works in the thread of its runner with its arguments only; the snapshot of
/// the parameter session is immutable and shared, a session of a script is a local object of the
/// run.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentToolContent : public PDFDocumentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolContent)

public:
    static constexpr const char* TOOL_ID = "edit.content";

    /// Names of the parameters
    static constexpr const char* PARAMETER_MODE = "mode";
    static constexpr const char* PARAMETER_SESSION = "session";
    static constexpr const char* PARAMETER_OPERATIONS = "operations";
    static constexpr const char* PARAMETER_IMAGE_PATHS = "imagePaths";      ///< No parameter of this tool: the argument of the bridge, whose files come to the run in PDFDocumentToolContext::images (pdfcontentmcp.h, contract 3)
    static constexpr const char* PARAMETER_PAGES = "pages";
    static constexpr const char* PARAMETER_DEPTH = "depth";
    static constexpr const char* PARAMETER_OFFSET = "offset";
    static constexpr const char* PARAMETER_MAXIMUM_OBJECTS = "maximumObjects";
    static constexpr const char* PARAMETER_SKIP_PAGES = "skipPages";

    /// Stage E6 (pdfcontentmcp.h, contract 1; the package P61a declares the parameters): what the mode list lists,
    /// and the element, whose subtree the section structure lists
    static constexpr const char* PARAMETER_SECTION = "section";     ///< Enum SECTION_*; default SECTION_PAGES
    static constexpr const char* PARAMETER_PARENT = "parent";       ///< String of at most 64 characters: "root" or "tag:12"; only with SECTION_STRUCTURE
    static constexpr const char* SECTION_PAGES = "pages";
    static constexpr const char* SECTION_LAYERS = "layers";
    static constexpr const char* SECTION_STRUCTURE = "structure";
    static constexpr int MAXIMUM_PARENT_LENGTH = 64;                ///< Characters of the parameter parent

    /// Names of the stored options of the display of the editor (zadani_gui.md 4.26; the names
    /// of PDFAppEditContentOptions). Bool unless said otherwise.
    static constexpr const char* PARAMETER_SHOW_RULERS = "showRulers";                  ///< Default false
    static constexpr const char* PARAMETER_SHOW_GRID = "showGrid";                      ///< Default false
    static constexpr const char* PARAMETER_SHOW_GUIDES = "showGuides";                  ///< Default true
    static constexpr const char* PARAMETER_SHOW_CLIPPING_PATHS = "showClippingPaths";   ///< Default false
    static constexpr const char* PARAMETER_SHOW_INVISIBLE_TEXT = "showInvisibleText";   ///< Default false
    static constexpr const char* PARAMETER_SHOW_ANNOTATIONS = "showAnnotations";        ///< Default true
    static constexpr const char* PARAMETER_SHOW_READING_ORDER = "showReadingOrder";     ///< Default false
    static constexpr const char* PARAMETER_SNAP_TO_OBJECTS = "snapToObjects";           ///< Default true
    static constexpr const char* PARAMETER_SNAP_TO_GRID = "snapToGrid";                 ///< Default true (the grid; stage E3: the guides have their own parameter)
    static constexpr const char* PARAMETER_UNITS = "units";                             ///< Enum UNITS_*; default UNITS_POINTS
    static constexpr const char* PARAMETER_GRID_SPACING = "gridSpacing";                ///< Real, points, MINIMUM_GRID_SPACING ... MAXIMUM_GRID_SPACING; default 36
    static constexpr const char* PARAMETER_GRID_ORIGIN = "gridOrigin";                  ///< Enum GRID_ORIGIN_*; default GRID_ORIGIN_BOTTOM_LEFT
    static constexpr const char* PARAMETER_PREVIEW_OVERPRINT = "previewOverprint";      ///< Default true
    static constexpr const char* PARAMETER_PREVIEW_ANNOTATIONS = "previewAnnotations";  ///< Default true
    static constexpr const char* PARAMETER_PREVIEW_PAPER_COLOR = "previewPaperColor";   ///< String "#rrggbb" (the panels read it); default "#ffffff"
    static constexpr const char* PARAMETER_LEFT_TAB = "leftTab";                        ///< String, the id of the tab of the left panel; default "objects"

    /// Stored options of stage E3 (zadani_gui.md 4.26: snapping, "the appearance of the next shape"; the names of
    /// PDFAppEditContentOptions), after the options above in this order. Panels only, never in MCP, not read by a run.
    static constexpr const char* PARAMETER_SNAP_TO_GUIDES = "snapToGuides";             ///< Default true (the frame -grid-rulers: Snap to guides)
    static constexpr const char* PARAMETER_NEXT_SHAPE_FILL = "nextShapeFill";           ///< Default false (the frame -menus-shape)
    static constexpr const char* PARAMETER_NEXT_SHAPE_FILL_COLOR = "nextShapeFillColor";    ///< String, the compact JSON of PDFContentJson::writeColor (a device color); default NEXT_SHAPE_DEFAULT_FILL_COLOR
    static constexpr const char* PARAMETER_NEXT_SHAPE_STROKE = "nextShapeStroke";       ///< Default true
    static constexpr const char* PARAMETER_NEXT_SHAPE_STROKE_COLOR = "nextShapeStrokeColor";    ///< String, as the fill color; default NEXT_SHAPE_DEFAULT_STROKE_COLOR
    static constexpr const char* PARAMETER_NEXT_SHAPE_LINE_WIDTH = "nextShapeLineWidth";    ///< Real, points, 0 ... MAXIMUM_NEXT_SHAPE_LINE_WIDTH; default 1
    static constexpr const char* PARAMETER_NEXT_SHAPE_DASH = "nextShapeDash";           ///< String: the lengths of the dash array separated by a space; empty (the default) = a solid line
    static constexpr const char* PARAMETER_NEXT_SHAPE_LINE_CAP = "nextShapeLineCap";    ///< Integer 0 ... 2 (ISO 32000-2, 8.4.3.3: butt, round, projecting square); default 0
    static constexpr const char* PARAMETER_NEXT_SHAPE_LINE_JOIN = "nextShapeLineJoin";  ///< Integer 0 ... 2 (8.4.3.4: miter, round, bevel); default 0
    static constexpr const char* PARAMETER_NEXT_SHAPE_MITER_LIMIT = "nextShapeMiterLimit";  ///< Real 1 ... MAXIMUM_NEXT_SHAPE_MITER_LIMIT (8.4.3.5); default 10

    /// The defaults of the colors of the next shape: white and black of DeviceCMYK (the frame -menus-shape)
    static constexpr const char* NEXT_SHAPE_DEFAULT_FILL_COLOR = "{\"space\":\"DeviceCMYK\",\"values\":[0,0,0,0]}";
    static constexpr const char* NEXT_SHAPE_DEFAULT_STROKE_COLOR = "{\"space\":\"DeviceCMYK\",\"values\":[0,0,0,1]}";

    /// Ranges of the parameters of the next shape
    static constexpr double MAXIMUM_NEXT_SHAPE_LINE_WIDTH = 1000.0;
    static constexpr double MAXIMUM_NEXT_SHAPE_MITER_LIMIT = 1000.0;
    static constexpr int MAXIMUM_NEXT_SHAPE_TEXT_LENGTH = 256;      ///< Characters of a color and of a dash

    /// Values of the parameter units
    static constexpr const char* UNITS_POINTS = "pt";
    static constexpr const char* UNITS_MILLIMETERS = "mm";
    static constexpr const char* UNITS_INCHES = "in";

    /// Values of the parameter gridOrigin
    static constexpr const char* GRID_ORIGIN_BOTTOM_LEFT = "bottom-left";
    static constexpr const char* GRID_ORIGIN_TOP_LEFT = "top-left";

    /// Range of the parameter gridSpacing (points)
    static constexpr double MINIMUM_GRID_SPACING = 1.0;
    static constexpr double MAXIMUM_GRID_SPACING = 1000.0;

    /// Values of the parameter mode
    static constexpr const char* MODE_APPLY = "apply";
    static constexpr const char* MODE_LIST = "list";

    /// Longest script: the longest structured String of MCP
    static constexpr int MAXIMUM_OPERATIONS_LENGTH = PDFDocumentToolParameterDefinition::MAXIMUM_DATA_TEXT_LENGTH;

    /// Names of the data of the result (MCP)
    static constexpr const char* DATA_PAGES_CHANGED = "pagesChanged";       ///< apply: numbers of the changed pages from 1 (written; with a script also the pages of a changed layer, DATA_PAGES_CHANGED_BY_LAYERS)
    static constexpr const char* DATA_PAGES_CHANGED_INCOMPLETE = "pagesChangedIncomplete";  ///< apply: true, when a changed form or pattern was written and the document nests its resources too deep to find every page using it (pagesChanged may miss some); only present then
    static constexpr const char* DATA_OBJECTS_ADDED = "objectsAdded";
    static constexpr const char* DATA_OBJECTS_EDITED = "objectsEdited";
    static constexpr const char* DATA_OBJECTS_REMOVED = "objectsRemoved";
    static constexpr const char* DATA_LAYERS = "layers";
    static constexpr const char* DATA_OBJECTS_MOVED_TO_LAYERS = "objectsMovedToLayers";   ///< apply: the objects moved to another layer (PDFContentEditSnapshot::objectsMovedToLayers)
    static constexpr const char* DATA_STRUCTURE = "structure";

    // Stage E5: the fact Structure of a run counts. The five keys are present, each with its number (also 0), when
    // the structure was written (DATA_STRUCTURE true) OR objects were marked as artifacts (MarkArtifact of content,
    // which was not tagged, changes the content alone - the structure is not written then, and the fact is told all
    // the same; the added and removed tags are 0 then).
    // The fact text (FACT_STRUCTURE; the frame edit-content-v2-done, the decision of the
    // coordinator of 2026-12-07): the parts, whose number is not 0, in THIS order, joined by ", " -
    //   "%Ln tag(s) added", "%Ln tag(s) removed", "%Ln tag(s) moved", "%Ln tag(s) changed",
    //   "%Ln object(s) marked as artifacts"
    // ("1 tag added, 2 tags moved"); when every number is 0 and the structure was written all the same (the
    // consistency rules of E0 changed it with the content): the text of today, "The tags of the changed content
    // were updated". Content tagged into an EXISTING tag changes no number: the fact then reads as the text of
    // today.
    static constexpr const char* DATA_TAGS_ADDED = "tagsAdded";         ///< apply: PDFContentStructureModel::getAddedAndRemovedElementCounts().first of the written model
    static constexpr const char* DATA_TAGS_REMOVED = "tagsRemoved";     ///< apply: ... .second
    static constexpr const char* DATA_TAGS_MOVED = "tagsMoved";         ///< apply: PDFContentEditSnapshot::tagsMoved
    static constexpr const char* DATA_TAGS_CHANGED = "tagsChanged";     ///< apply: PDFContentEditSnapshot::tagsChanged
    static constexpr const char* DATA_OBJECTS_MARKED_AS_ARTIFACTS = "objectsMarkedAsArtifacts";    ///< apply: PDFContentEditSnapshot::objectsMarkedAsArtifacts
    static constexpr const char* DATA_FONTS = "fonts";
    static constexpr const char* DATA_PAGE_ERRORS = "pageErrors";           ///< Failed run of apply: [ { page, errors: [ { id, text } ] } ]
    static constexpr const char* DATA_PAGES = "pages";                      ///< list: the listings of the pages (PDFContentJson::writePage)
    static constexpr const char* DATA_PAGES_NOT_LISTED = "pagesNotListed";  ///< list: numbers of the pages from 1, which the limits of the call (maximumObjects, PDFContentJson::MAXIMUM_LIST_TEXT_LENGTH) did not reach
    static constexpr const char* DATA_OPERATIONS_WITHOUT_EFFECT = "operationsWithoutEffect";    ///< apply with a script: the operations, which changed nothing: [ { index (in "items", from 0), type } ]; also in a NothingToDo result
    static constexpr const char* DATA_FORMS_NOT_WRITTEN = "formsNotWritten";    ///< apply: the changed forms and patterns left as they are, because a skipped page uses them: [ { object (the number of the stream object), kind ("form", "pattern"), skippedPages (numbers from 1) } ]

    /// Stage E6 (pdfcontentmcp.h, contracts 1 - 3; the package P61a writes them). The mode list gives its section
    /// layers under DATA_LAYERS and its section structure under DATA_STRUCTURE.
    static constexpr const char* DATA_OPERATION_COUNTS = "operationCounts";     ///< apply with a script: { type: count } of the operations, which ran
    static constexpr const char* DATA_TEXTS_WRITTEN = "textsWritten";           ///< apply with a script: the strings the operations write: [ { kind, page? (from 1), text, length, invisible?, layer? } ] - the hidden items first, whole (at most PDFContentMcp::MAXIMUM_HIDDEN_TEXT_LENGTH characters, else the run fails), then at most PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT visible ones, each cut to PDFContentMcp::WRITTEN_TEXT_LENGTH characters (pdfcontentmcp.h, contract 2)
    static constexpr const char* DATA_TEXTS_WRITTEN_COUNT = "textsWrittenCount";    ///< apply with a script: the number of all items (hidden and visible, listed or not)
    static constexpr const char* DATA_FONTS_NOT_INSTALLED = "fontsNotInstalled";    ///< apply with a script: the font families the system does not have: [ { index (of the operation in "items"), family } ]
    static constexpr const char* DATA_CHANGED_SECTION = "changedSection";       ///< Failed run of apply: SECTION_LAYERS or SECTION_STRUCTURE, whose revision of the script is not the one of the document

    /// Fix wave of stage E6 (pdfcontentmcp.h, contract 2, "What the image of a page cannot show"): the data of apply
    /// with a script, which the bridge shows before Allow. The existing keys keep their names and meaning.
    static constexpr const char* DATA_TEXTS_INVISIBLE_COUNT = "textsInvisibleCount";   ///< The invisible text objects of the whole script
    static constexpr const char* DATA_LAYERS_CHANGED = "layersChanged";                ///< [ { name, change, on?, print?, export?, pages } ]
    static constexpr const char* DATA_PAGES_CHANGED_BY_LAYERS = "pagesChangedByLayers"; ///< The pages of pagesChanged, whose content streams the script did not write (a layer state changed)
    static constexpr const char* DATA_OBJECTS_IN_HIDDEN_LAYERS = "objectsInHiddenLayers";   ///< [ { layer, count } ]: objects put into a layer off for the screen

    /// The keys of an item of DATA_TEXTS_WRITTEN
    static constexpr const char* TEXT_KEY_KIND = "kind";
    static constexpr const char* TEXT_KEY_PAGE = "page";
    static constexpr const char* TEXT_KEY_TEXT = "text";
    static constexpr const char* TEXT_KEY_LENGTH = "length";
    static constexpr const char* TEXT_KEY_INVISIBLE = "invisible";
    static constexpr const char* TEXT_KEY_LAYER = "layer";              ///< A text the image of a page does not draw, because its layer is hidden on screen: the name of that layer

    /// The values of TEXT_KEY_KIND; every kind but TEXT_KIND_TEXT is hidden (the image of a page cannot show it)
    static constexpr const char* TEXT_KIND_TEXT = "text";
    static constexpr const char* TEXT_KIND_LAYER_NAME = "layer_name";
    static constexpr const char* TEXT_KIND_TAG_TITLE = "tag_title";
    static constexpr const char* TEXT_KIND_TAG_ALT = "tag_alt";
    static constexpr const char* TEXT_KIND_TAG_ACTUAL_TEXT = "tag_actual_text";
    static constexpr const char* TEXT_KIND_TAG_EXPANDED = "tag_expanded";
    static constexpr const char* TEXT_KIND_TAG_LANG = "tag_lang";
    static constexpr const char* TEXT_KIND_TAG_TYPE = "tag_type";
    static constexpr const char* TEXT_KIND_ARTIFACT_SUBTYPE = "artifact_subtype";
    static constexpr const char* TEXT_KIND_GLYPH_UNICODE = "glyph_unicode";

    /// The keys of an item of DATA_LAYERS_CHANGED, of its states and of an item of DATA_OBJECTS_IN_HIDDEN_LAYERS
    static constexpr const char* LAYER_KEY_NAME = "name";
    static constexpr const char* LAYER_KEY_CHANGE = "change";
    static constexpr const char* LAYER_KEY_ON = "on";
    static constexpr const char* LAYER_KEY_PRINT = "print";
    static constexpr const char* LAYER_KEY_EXPORT = "export";
    static constexpr const char* LAYER_KEY_PAGES = "pages";
    static constexpr const char* STATE_KEY_FROM = "from";
    static constexpr const char* STATE_KEY_TO = "to";
    static constexpr const char* HIDDEN_KEY_LAYER = "layer";
    static constexpr const char* HIDDEN_KEY_COUNT = "count";

    /// The values of LAYER_KEY_CHANGE, and of a print / export state ("on", "off", "unset" as the section layers)
    static constexpr const char* LAYER_CHANGE_ADDED = "added";
    static constexpr const char* LAYER_CHANGE_CHANGED = "changed";
    static constexpr const char* LAYER_CHANGE_DELETED = "deleted";
    static constexpr const char* USAGE_STATE_ON = "on";
    static constexpr const char* USAGE_STATE_OFF = "off";
    static constexpr const char* USAGE_STATE_UNSET = "unset";

    /// Names of the facts of the result dialog (the frame edit-content-v2-done)
    static constexpr const char* FACT_PAGES_CHANGED = "pagesChanged";
    static constexpr const char* FACT_OBJECTS = "objects";                  ///< Objects added / edited / removed
    static constexpr const char* FACT_LAYERS = "layers";
    static constexpr const char* FACT_STRUCTURE = "structure";
    static constexpr const char* FACT_FONTS = "fonts";
    static constexpr const char* FACT_CONFORMANCE = "conformance";          ///< The removed declarations of PDF/A and PDF/UA
    static constexpr const char* FACT_NOT_TAGGED = "notTagged";             ///< Objects without a tag in a tagged document
    static constexpr const char* FACT_FORMS_NOT_WRITTEN = "formsNotWritten";    ///< Changed forms left as they are, because a skipped page uses them

    PDFDocumentToolContent() = default;

    /// The states on screen, in which the image of a page of the result of a script draws the layers (pdfcontentmcp.h,
    /// contract 2, "What the image of a page cannot show"; R35-3: ONE rule for the preview of the bridge and for the
    /// facts of the core): a layer, whose state on screen the script did not change (the same state in \p before and
    /// in \p after), is drawn in the state of the tab, when the tab has it; every other layer in its state of
    /// \p after. A layer, which is not in \p after (deleted), is not in the result. Without a tab (PdfTool, a test)
    /// \p tabStates is empty and the result is \p after.
    /// \param before The states on screen of the document of the run (OCUsage::View of its default configuration)
    /// \param after The states on screen after the script
    /// \param tabStates The states of the layers of the tab (PDFDocumentToolRenderContext::layerStates)
    static std::map<PDFObjectReference, OCState> getDrawnLayerStates(const std::map<PDFObjectReference, OCState>& before,
                                                                     const std::map<PDFObjectReference, OCState>& after,
                                                                     const std::map<PDFObjectReference, OCState>& tabStates);

    /// The same of two documents: the states on screen are those of PDFOptionalContentActivity with OCUsage::View
    /// (the renderer: the default configuration, then /AS of the event View) of \p input and of \p output
    static std::map<PDFObjectReference, OCState> getDrawnLayerStates(const PDFDocument* input, const PDFDocument* output, const std::map<PDFObjectReference, OCState>& tabStates);

    virtual QString getId() const override;
    virtual PDFDocumentToolParameterDefinitions getParameters() const override;
    virtual PDFDocumentToolResultKind getResultKind(const QVariantMap& parameters) const override;
    virtual PDFDocumentToolPreselectedResult getPreselectedResult(const QVariantMap& parameters) const override;
    virtual PDFDocumentToolSignatureImpact getSignatureImpact(const QVariantMap& parameters) const override;
    virtual bool isPageChange(const QVariantMap& parameters) const override;
    virtual std::vector<PDFSecurityHandler::Permission> getRequiredPermissions(const QVariantMap& parameters) const override;
    virtual std::vector<PDFDocumentToolParameterError> checkGivenParameters(const QVariantMap& given) const override;
    virtual std::vector<PDFDocumentToolParameterError> validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const override;
    virtual PDFDocumentToolResult execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const override;
};

}   // namespace pdf

#endif // PDFDOCUMENTTOOL_CONTENT_H
