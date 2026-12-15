# Content editing

The tool Edit Content (`edit.content`): a model of the content of the pages in `Pdf4QtLibCore` (`pdfcontent*.h`), the GUI in `Pdf4QtLibApp/sources/tools` (`pdfappeditcontent*`, `pdfapptoolgui_content.*`), the bridge to assistants in `Pdf4QtLibApp/sources/mcp`. The core needs no GUI, selection or event loop, so a tool without a canvas can use it. Released in stage E6; stage E7 added embedded TrueType subsets for new text.

## 1 The model

- `pdfcontentnode.h`: a container (`PDFContentContainerKey`: a page, a form XObject shared by its uses, a tiling pattern cell) is an immutable tree of nodes built from its operations: Group (`q ... Q`), MarkedContent, TextObject with TextShow, Path, Image, FormUse, Shading, StateRun, Opaque. A node keeps its raw operations, its resolved and symbolic state and an override; what the builder does not understand or what exceeds a limit is Opaque and written back unchanged.
- Identifiers: a node number from a depth-first walk, valid only with the fingerprint of its container; nodes made in a session are numbered from 2^32. The JSON form is `p3:57`, inside a form `p3:57/12`, inside the cell of a tiling pattern `p3:57#fill/12` (`pdfcontentjson.h`).
- Limits (depth, operations, operands, 512 MB of decoded content) make a container opaque or read-only, never refused: every page opens.

## 2 The session and the commands

- `pdfcontenteditsession.h`: one thread owns the session (the GUI thread or the thread of a run). Containers are built by workers (`PDFExecutionPolicy`) and delivered by a queued call; a stale result is dropped. Every signal is emitted last.
- Every change is a command (`pdfcontentcommands*.h`, engine `pdfcontentcommandengine.h`): it holds the difference, not a copy of the page, so Undo is cheap and replays exactly. Lock and "hidden in the editor" are session state, not commands.
- A snapshot (`PDFContentEditSnapshot`) is the immutable input of a run: it outlives the GUI.
- Each command has a JSON type (`PDFContentCommandFactory::registerType`): the GUI, Undo, scripts of assistants and tests change the model by the same commands.

## 3 Writing

- `pdfcontentstreamwriter.h` writes a container; `pdfcontentdocumentwriter.h` writes a snapshot into a `PDFDocumentBuilder`: fingerprints checked first, then new objects, forms and patterns, pages, layers, structure, facts. Any error writes nothing; page errors let the user skip the page.
- Base rule: a node the user did not touch sees the same state after the write. An untouched container is not written at all.
- R-1 (`pdfcontentstreamwriter.h`): a change of a leaf is a wrap `q cm gs ... Q`, never around a node with a clipping effect.
- R-2 (`pdfcontentcommands.cpp`): a node moved in the order gets the difference of the states baked into its override.
- R-3 (`pdfcontentcommands.cpp`): a residual state run replaces the state a removed or wrapped node leaked.
- R-4 (`pdfcontentresources.h`): resources are copied per container at the first change; an original entry is never removed.
- R-5 (`pdfcontentcommands.cpp`): a moved object painted with a pattern gets a copy of the pattern with a new `/Matrix`.
- R-6 (`pdfcontentextgstate.h`): a soft mask is set again by an ExtGState with only `/SMask`, in the space of its original `gs`.
- R-7 (`pdfcontentstreamwriter.h`): new joints get a line feed where two tokens would meet; a changed page gets one Flate stream.
- Deviations from ISO 32000-2 are in `NOTES.txt` (sections 7.8.3, 8.4.2, 9, 14.6, 14.7).

## 4 Document models

- Layers: `pdfcontentlayers.h` reads and writes `/OCProperties` as a model of the session with its own revision.
- Structure: `pdfcontentstructure.h` (the model, the parent tree, `/IDTree`, PDF 2.0 namespaces) and `pdfcontenttagging.h` (which content is tagged, artifacts); one visited set and a depth limit per walk.
- Colors and print: `pdfcontentcolor.h` (any color space, conversion by the color management), the ExtGState writer for overprint, intent, knockout.
- Fonts of new text: `pdfcontentfonts.h`, `pdfcontentfontembedding.h`, `pdftruetypesubsetter.h`. A new text and a character the font of a text lacks get an embedded subset of the system font (Type 0 / CIDFontType2, `Identity-H`; a code is a CID given to one code point, `/CIDToGIDMap` is a stream, `/W` the exact advances); a face without TrueType outlines, a variable font or a synthesized style stays a Type 3 font of outlines. A session keeps whole versions of a font, the document writer reduces a font to the glyphs the written content uses (not a font another new or changed object names, such as a form made of a selection, nor a pasted font the session does not know: written whole; a Type 3 font is never reduced). A font forbidding embedding by fsType is skipped.
- Apply removes PDF/A and PDF/UA declarations (`pdfdocumenttool_content.cpp`): the edited content is not checked against them.

## 5 The script and the listing

`PDFDocumentToolContent` (`pdfdocumenttool_content.h`) has two modes. `list` reads the document in its own session: the sections pages, layers and structure, each with a revision, windows by `offset` / `maximumObjects`. `apply` takes either the snapshot of the GUI or a script of operations (`operations`, at most 4 MiB, at most 20 pages named and 20 changed, revisions checked, `paste` refused, images by index into `PDFDocumentToolContext::images`). Nothing is written on any error. The contract: [pdfcontentmcp.h](../Pdf4QtLibCore/sources/pdfcontentmcp.h).

## 6 The GUI

- `pdfapptoolgui_content.*` is the GUI of the tool in the shell; `pdfappeditcontentcontext.*` owns the session, the selection, the options and the services; `pdfappeditcontentregistry.*` registers tools, actions, cards, tabs and keys, so a part adds a button or a key without changing the GUI.
- The scene (`pdfappeditcontentscene.h`) draws everything itself as simple painting, so that every object stays selectable; items are never deleted inside event processing. Preview (`pdfappeditcontentpreview.*`) renders the page written by `writePagePreview` with the real renderer and pauses the editing.
- Panels: `pdfappeditcontentpanels_objects|pages|layers|structure.*`; cards `pdfappeditcontentcards*.*` change the model only by commands.
- Isolation (`pdfappeditcontentisolation.*`) edits a form, a group or a pattern cell with the rest of the page dimmed.
- A complex page (`PDFAppEditContentContext::isComplexPage`) keeps every function: a drag shows the outline, snapping looks near the pointer. The scene and the notice count the same container, the one edited (the page, or the form or the cell entered).
- A tiling pattern, whose cell the session has loaded, is painted from that cell (`PDFContentDisplay::getTilingCell` with the cell), so an edited cell shows before Apply; a pattern inside of a cell is still painted from the document.
- Object names (UI Automation, tests): every control has an untranslated object name, `editContent` + a part (`editContentTextSize`), with a registry id (`editContentMenuAction-<entry>`) or an index (`editContentFillSwatch3` - a place, not a color); repeated rows carry an accessible identifier (`editContentTagHeader-<i>`, `<bar>-segment-<i>`). The row `everyControlHasStableUniqueName` keeps it.

## 7 MCP

The action `content` of the tool `edit` is the catalog entry `edit.content`; `pdfappmcpcatalogtools.cpp` calls `PDFAppMcpContentTool` at its hooks. `list` needs Read only and is never confirmed; its answer is marked as document data. Every `apply` is confirmed by the user with a row per changed page and *Show on Page*, a row per changed layer and the strings the script writes (`textsWritten` of the core: every string the pages do not show - also a text in a layer hidden in the states the preview draws - first and whole, at most 1024 characters each; then the first 20 texts of the pages, cut to 256 characters, the others counted); the pages of a layer count everything a page draws through it (content, forms, patterns, annotations, Type 3 glyphs, soft masks); a document changed during the run or the question is never written, the tool is never re-run. `keep` and `overwrite` of every assistant change are refused while the open tool has unapplied work (`PDFAppMcpContentTool::checkUnsavedWork`); every `apply` is refused while a tool page covers the canvas; `list` and `save_copy` of other tools run. The contract: [pdfappmcpcontenttool.h](../Pdf4QtLibApp/sources/mcp/pdfappmcpcontenttool.h).

## 8 PDFContentAppender

`pdfcontentappender.h` gives a tool without a canvas text, paths and images on page `i` in page space, over or under the content, optionally in a layer and as an artifact or a new structure element. It runs the commands of the editor, so R-1 to R-7 hold; pages go in batches with a scratch session each; the input document is never changed. A line of text can be placed by its anchor (start, middle or end of the base line, on it or at half the cap height above it) and turned by a right angle: AddText, the width read from the new text's model, one Transform - one unit with the layer and the tagging (Add Page Numbers, `pdfdocumenttool_pagenumbers.h`).

## 9 Tests

The rows of [tests.md](tests.md): the core in `UnitTestsContent*` and `UnitTestsDocumentToolContent` (writer gate `UnitTestsContentRoundTrip`), the GUI in `UnitTestsAppToolContent*`, MCP in `UnitTestsAppMcpEditCatalog`, `UnitTestsAppMcpEditDocs`, `UnitTestsAppMcpContent`. Lifetime scenarios: `UnitTests/apptoolpageslifetime_content*.cpp` in `UnitTestsAppToolPagesLifetime` (slow; under ASan only on request).
