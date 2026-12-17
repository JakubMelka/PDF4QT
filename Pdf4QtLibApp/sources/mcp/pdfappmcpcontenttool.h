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

#ifndef PDFAPPMCPCONTENTTOOL_H
#define PDFAPPMCPCONTENTTOOL_H

#include "pdfappglobal.h"
#include "pdfappmcpcatalogtools.h"
#include "pdfmcprepository.h"

#include "pdfdocument.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttoolparameter.h"
#include "pdfglobal.h"
#include "pdfmcpschema.h"
#include "pdfobject.h"
#include "pdfoptionalcontent.h"

#include <QCoreApplication>
#include <QImage>
#include <QJsonObject>
#include <QRectF>
#include <QString>
#include <QTransform>
#include <QVariantMap>

#include <map>
#include <memory>
#include <vector>

namespace pdf
{
class PDFAppDocument;
class PDFAppMcpConfirmation;
class PDFAppMcpHost;
class PDFOperationControl;

// Edit Content through the assistant (stage E6; GUI_overhaul/edit_tool/zadani_overeni.md 7.1, zadani.md KE.29, QE.4;
// the coordinator's decisions of 2026-12-10 on the frames). The action "content" of the MCP tool "edit" is the tool
// edit.content of the catalog; PDFAppMcpCatalogToolHandler and PDFAppMcpCatalogToolJob (pdfappmcpcatalogtools.cpp)
// carry it as every tool of the catalog, and call this class at the places marked "E6 hook" for what only this tool
// needs. The contract of the tool itself (the modes list and apply, the files, the fonts) is in pdfcontentmcp.h.
//
// Every hook decides the mode by the raw value of "mode" of the call (getResultKind reads it), never by the normalized
// parameters (they are empty when a value is invalid, R33-4). One function of this class is the check of EVERY change
// of a document of a tab by an assistant (checkUnsavedWork, A5 below; R32-2).
//
// =====================================================================================================================
// CONTRACT 4 - the bridge: what is checked, in this order, with which status and text
// =====================================================================================================================
//
// The texts for the assistant are English, never translated (as every text of the handler); "status" is the
// PDFMcpActivityStatus of the row of the activity. A refusal BEFORE THE RUN runs nothing and asks nothing.
//
// The mode list (reads; PDFDocumentToolContent::getResultKind = Analysis):
//   L1  The permission of the action: Read documents only. PDFAppMcpCatalogTools::getBasePermission answers Read
//       for the entry (hook B) - so the action is offered and list runs with Edit documents and Open and save files
//       denied. [Before E6 the entry answered Edit: with both denied the action was not offered at all.]
//       Row listWithReadPermissionOnly.
//   L2  "result" or "path" given: Failed, "result: the mode list returns its data; it takes neither result nor
//       path." (hook C1; without it save_copy with a path would run and silently write nothing). Row listRefusesResult.
//   L3  "imagePaths" given: Failed, "imagePaths: the mode list takes no images." (hook C1; before the files are
//       read and before the permission of the files is asked; also with an invalid value of another parameter).
//       Rows listRefusesImagePaths, listInvalidValueRefusesImagePaths.
//   L3a A value, which does not normalize (every mode): Failed with the text the run would give (the messages of
//       PDFDocumentToolParameters::normalize, one a line) - before imagePaths is looked at, so no file is read
//       (checkParameters). Row applyInvalidValueRefusedBeforeFiles.
//   L4  The checks of every tool of the catalog, unchanged: the document (documentId), the lock of a display version,
//       the permissions of the document (PDFDocumentToolContent::getRequiredPermissions: CopyContent for list - the
//       refusal text of PDFAppDocumentPermissions::getMcpRefusalText). Row listRefusedWithoutCopyPermission.
//   L5  A running operation of the document, a window, which quits: list READS the snapshot, as a review tool does
//       (hook C2, PDFAppMcpReviewToolsHelper::isReadingOnly): not refused. Row listDuringOperation.
//   L6  The run in the worker; its data are sanitized, bounded (4 MiB: "dataOmitted" with the note "The data of the
//       result have more than 4 MiB, so they are left out. Ask for fewer pages or a smaller maximumObjects."; of
//       apply: "... Send fewer operations in one call.") and
//       marked as data of the document ("origin": "document"; the text block starts with the line of untrusted
//       content) - hook D1 / D2, by PDFAppMcpReviewToolsHelper::prepareResult. Rows listMarkedAsDocumentData,
//       listDataBound.
//   L7  Never a confirmation: no document comes out of the run, so PDFAppMcpCatalogToolJob::finish answers at
//       "Analysis or nothing to do" BEFORE the rule isAlwaysConfirmedByMcp is read. [The plan (KE.29) feared the
//       rule of the catalog entry would confirm list: against the code it does not.] Row listNeverConfirmed
//       (with Read set to Allow: no confirmation is requested; the provider of the test counts 0).
//   L8  The tool open in the tab, with or without unsaved work: list is NOT refused and lists the document, not the
//       work of the user, which was not applied. Row listWithToolOpen.
//
// The mode apply (changes; getResultKind = ChangeDocument; results keep, save_copy, overwrite):
//   A1  "imagePaths": the rules of the paths and of the count of every tool with images (hook A makes
//       PDFAppMcpCatalogToolsHelper::isReadingImages true for the tool; checkImagePaths: absolute paths, at most
//       1 000, only image files; the permission Open and save files: Denied -> DeniedPermission). The bytes are read in
//       the worker (readImages) into PDFDocumentToolContext::images. Rows applyImagePaths, applyImagePathsDenied.
//   A2  The permission of the result (keep: Read + Edit; save_copy: Read + Files; overwrite: Read + Edit + Files):
//       Denied -> DeniedPermission with PDFAppMcpCatalogToolsHelper::getDeniedText. Row applyDeniedWithoutEdit.
//   A3  The document: locked -> DeniedLocked; a display version; the permissions of the document (Modify for apply);
//       a result, which cannot be kept (a signed document: O31, getCopyOnlyText); overwrite without a writable file -
//       all as every tool, unchanged. Rows applyLockedDocument, applyRefusedWithoutModifyPermission.
//   A4  A running operation of the document -> DeniedBusy (getBusyText); the window quits -> DeniedBusy. Unchanged.
//   A5  (hook C3; keep and overwrite only - save_copy changes no document): the tab of the document shows the
//       tool Edit Content and the tool has unsaved work of the user (PDFAppPage::hasUnsavedWork of the page of the
//       tab, PDFAppMcpDocumentResolver::findTab): DeniedBusy, "The user has unsaved changes in Edit Content open in
//       this document; a change of the document would make them impossible to apply. Ask the user to apply or
//       discard them first." Rows applyRefusedWithUnsavedWork, applyRefusedWhenWorkStartsWhileWaiting.
//       R32-2 (owner 2026-12-10): the SAME check (checkUnsavedWork) refuses EVERY change of the document of a tab by
//       an assistant - every tool of the catalog with keep or overwrite (handler C3 and the job's checkDocument before
//       the question and before the commit; onOverwriteWritten before the commit) and PDFAppMcpChangeJob (an action
//       with the permission Edit documents: annotations, forms, outline - prepareDocument, finish, proceed). Only the
//       work of Edit Content is guarded; the other tools keep their behavior (a change makes their work stale).
//       save_copy, files.save and the reading tools are not refused. Rows annotationRefusedWithUnsavedWork,
//       formRefusedWithUnsavedWork, catalogRefusedWithUnsavedWork, annotationRefusedWhenWorkStartsWhileWaiting,
//       catalogRefusedWhenWorkStartsWhileWaiting.
//   A5a (hook C3 and C4, after A5; every result of apply - R34-3, owner 2026-12-10, variant A): a page of a tool
//       replaces the canvas of the tab of the document (PDFAppDocumentView::isToolCanvasPageShown, what
//       PDFAppMcpConfirmationUi::isCanvasReplaced reads - Edit Content itself, open with or without work): DeniedBusy,
//       "A tool is open on this document in PDF4QT and covers its pages, so the user could not see the result of the
//       change before allowing it. Ask the user to close the tool, then call again." (Show on Page could not show the
//       result there.) list is not refused. Rows applyWithToolOpenClean, saveCopyWithUnsavedWork.
//   A6  (hook C3; every result): a request of this tool for the same document already waits for its confirmation
//       (PDFAppMcpHost::getPendingConfirmations: the same document, actionId "edit.content") or RUNS (R32-5,
//       checkRun right before the start: PDFAppMcpHost::getContentRunCount of the document): DeniedBusy, "Another
//       change of the page content of this document runs or waits for the user's answer. Call the tool again when it
//       has ended." (the second run would be made of the version the first one is about to change, and each request
//       holds the images of its pages). Rows applyRefusedWhileAnotherWaits, applyRefusedWhileAnotherRuns.
//   A6a (checkRun, R32-5): the previews the host holds over all documents - the images of the waiting requests and
//       PDFAppMcpContentPreview::MAXIMUM_REQUEST_BYTES for every run, which has not ended - and the bound of this run
//       above PDFAppMcpContentPreview::MAXIMUM_HOST_BYTES: DeniedBusy, "PDF4QT holds the previews of other changes of
//       the page content, which run or wait for the user's answer. Try again later, when they have ended." A run is counted from
//       the start of its job until the host has ended it (PDFAppMcpHost::onJobFinished: done, failed, canceled, the
//       client gone, the tab closed; a waiting heavy job of a canceled call; the shutdown). Rows
//       applyRefusedOverPreviewBudget, lifetimeRunEndsCounted.
//   A7  A modal dialog is open: keep and overwrite -> DeniedDialog (PDFAppMcpChangeJob::getModalDialogText), as
//       every change. save_copy is not refused here: its confirmation waits for the dialog and says "Asked because
//       a dialog was open when the request came" (PDFAppMcpConfirmation::isAfterDialog) - the code of the other
//       tools is the fact [zadani_overeni.md 7.1 says every request is refused]. Rows applyRefusedDuringDialog,
//       saveCopyWaitsForDialog.
//   A8  The run in the worker (the core checks the script by the contract 2 of pdfcontentmcp.h; a failed run is
//       Failed with its message and " See pdf4qt://docs/tools/edit.md for the operations and their keys." after it -
//       R33-9 - and writes nothing). Its result is marked as data of the document as L6 (the names of layers and tags
//       in the facts come from the document). Row failedRunNamesReference.
//   A8a A run, whose document changed while it ran (keep, overwrite; R32-6): Failed with the text of A15 before the
//       question - Allow could write nothing. Row applyRefusedWhenDocumentChangedDuringRun.
//   A9  NEW (hook D1, in the worker, after a successful run with a changed document): the preview of the
//       confirmation (contract 5) is made from the document of the result. A page, which cannot be drawn (a null
//       image): Failed, "The result of the operations cannot be shown to the user (page %1 cannot be drawn), so
//       nothing was written." A canceled call: Canceled. Row applyPreviewFailureWritesNothing.
//   A10 A run with nothing to do (no document comes out): the answer of the run, no confirmation, nothing written.
//       Row applyNothingToDo.
//   A11 The permission of the result again (after the run): Denied -> DeniedPermission.
//   A12 ALWAYS a confirmation, with every permission Allow (QE.4; PDFDocumentToolCatalogEntry::
//       isAlwaysConfirmedByMcp of the entry - the rule exists, nothing is added): contract 5. The queue of the tab
//       full: Failed (PDFAppMcpHost::getConfirmationQueueFullText). Rows applyAlwaysConfirmed (Edit = Allow: one
//       confirmation is requested, isAlwaysConfirmed true), saveCopyAlwaysConfirmed, overwriteAlwaysConfirmed.
//   A13 Deny, no answer in 2 minutes, a closed tab, a disconnected assistant, a stopped server, a canceled call:
//       the texts and statuses of every confirmation (PDFAppMcpChangeJob::getDecisionText); NOTHING is written and
//       the document has its version. Rows applyDeniedWritesNothing, applyTimeoutWritesNothing,
//       applyClosedTabWritesNothing.
//   A14 After Allow, before anything is written: A3, A4 (keep, overwrite), A5, A5a and A7 again
//       (PDFAppMcpCatalogToolJob::checkDocument with hook C4, proceed) - the user may have opened the tool and started
//       to work while the question waited. overwrite: A5 and A5a once more when the file is written, before the tab
//       takes the result (onOverwriteWritten, R32-1): Failed or DeniedBusy, "The file was written, but the document in
//       the tab of PDF4QT did not take the result: <the reason of A5 or A5a, without its advice to call again> The tab
//       shows the previous version until the file is read again."; while the file is written the open tool is read-only (PDFAppEditContentContext::
//       isEditingAllowed reads PDFAppDocument::isBlockedByOperation). Rows overwriteNotCommittedWhenWorkStartsDuringWrite,
//       toolReadOnlyWhileDocumentBlocked.
//   A15 (hook E): the document changed since the run (PDFAppDocument::getVersion differs from the version of the
//       snapshot; for save_copy: an open editor of a form field was committed): the other tools run AGAIN on the
//       new version without a new question (startRerun). This tool NEVER does: what is written is what the user
//       saw. Failed, "The document changed in PDF4QT after the operations ran, so nothing was written (what is
//       written must be what the user saw). Call the tool with the mode list again and send the operations with the
//       new revisions." Rows applyRefusedAfterDocumentChanged, saveCopyRefusedAfterEditorCommit.
//   A16 keep: one step of Undo ("%1 ran %2": "Claude Code ran Edit Content"), the answer with undoDescription, the
//       notification bar with Undo. Show Changes is NOT offered: the bar shows it only for a change with annotations
//       or a panel (pdfappmcppreview.cpp), a change of the content has neither, and no new panel is made. overwrite:
//       the file first, then the tab. save_copy: the file of "path", the tab unchanged. Rows applyKeepIsOneUndoStep,
//       applyNotificationWithoutShowChanges, saveCopyWritesWhatWasShown, overwriteWritesFileAndTab.
//
// What must never happen, and the row, which proves it:
//   N1  A change without a confirmation - applyAlwaysConfirmed with every permission Allow and the provider, which
//       answers nothing: the document has its version and the file its bytes until Allow.
//   N2  Something else written than shown - applyRefusedAfterDocumentChanged, applyRefusedWhenDocumentChangedDuringRun;
//       saveCopyWritesWhatWasShown (the pages of the written file, drawn again with the geometry of the preview, are
//       the images of the preview, pixel by pixel); previewUsesLayerStatesOfTab (the layers as the tab will show
//       them); applyObjectInHiddenLayer (what a layer hides is named); applyTextInLayerHiddenInTab (the facts judge the
//       layers by the states the preview draws, R35-3); cardHiddenTextWhole, cardLongTextsScrollInsideTab (a hidden
//       text whole, the card inside of the tab, R35-1, R35-5).
//   N3  A changed page the user could not look at - applyEveryChangedPageHasItsRow (20 changed pages: 20 page rows,
//       none behind "and N more"), applyLayerSwitchedOff (the pages a layer changes have their rows and images),
//       applyWithToolOpenClean (no request while Show on Page could not show a page), applyDialogLinksWithoutTool,
//       overwriteNotCommittedWhenToolOpensDuringWrite (A5a again right before the commit of an overwrite);
//       the core refuses a script, which changes more pages than it names, whose pages cannot all be found or whose
//       layer reaches more than 20 pages (contract 2).
//   N4  A file read, which the rules of the paths refuse - applyImagePathsRefused (a relative path, a network
//       path as text only - never a real host -, a file of the data of PDF4QT, a file, which is no image);
//       listInvalidValueRefusesImagePaths, applyInvalidValueRefusedBeforeFiles (no file read for a call refused).
//   N5  A text of the document taken as an instruction - listMarkedAsDocumentData.
//   N6  The work of the user in the open tool lost or made impossible to apply - applyRefusedWithUnsavedWork,
//       applyRefusedWhenWorkStartsWhileWaiting, the rows of R32-2 (every change of an assistant),
//       overwriteNotCommittedWhenWorkStartsDuringWrite, toolReadOnlyWhileDocumentBlocked.
//
// =====================================================================================================================
// CONTRACT 5 - the confirmation of apply
// =====================================================================================================================
//
// No frame of the design draws a request of this tool (pe6_figma_texts.md, "Frames against the plan"): the
// confirmation is the EXISTING card of a change (PDFAppMcpConfirmDialog; kind Change for keep, Save for overwrite,
// SaveCopy for save_copy) with the body below. No thumbnails in the card (the coordinator's decision).
//
// The body (details of PDFAppMcpConfirmation; fillConfirmation writes them):
//   "contentChange": true - the dialog and the preview read it;
//   "rows": first ONE ROW PER KIND of operation, in the order of the table below, only the kinds the script has
//           (the result data operationCounts of the run: type -> count): text = the title of the kind, detail =
//           "%Ln operations" (the sum of the counts of its types);
//           then ONE ROW PER CHANGED LAYER (layersChanged, in its order): text = "Layer “<name>” added" / "changed" /
//           "deleted", detail = each changed state "On screen: shown → hidden", "When printed: not set → hidden",
//           "When exported: ..." (an added layer: the state after only; "shown" / "hidden" / "not set") and "Used on
//           %Ln pages" (the pages, whose content uses the layer; left out when no page uses it), joined by " · ";
//           then ONE ROW PER CHANGED PAGE (the result data pagesChanged, ascending): text = "Page %1" (the number
//           from 1 by PDFAppLocale::formatNumber), pageIndex = its index - the row has its own link Show on Page
//           (accessible name "Show page %1 on the canvas"); a page of pagesChangedByLayers has the detail "A changed
//           layer shows or hides its content; the content itself is not rewritten";
//   "summary": "%Ln pages" - the count of the changed pages;
//   the fact "Texts" (as Sign by Hand, R6-20): every item of textsWritten in the order of the core (the items the
//           image of a page cannot show first, whole - at most 1 024 characters, the core refuses a longer one (R35-1);
//           then at most 20 visible texts, each cut to 256 characters by the core), one line each, shown whole by the
//           card (PDFAppMcpConfirmDialog::MAXIMUM_CONTENT_TEXT_LENGTH):
//           the label of its kind before the text ("Layer name", "Tag title", "Alternate text", "Text for search and
//           copy", "Expansion", "Language", "Tag type", "Artifact subtype", "Text of a glyph", "Invisible text" for an
//           invisible text, "Text in the hidden layer “<name>”" for a text a layer hides on screen (R35-2); an unknown
//           kind by its key; a visible text without a label) and the text as one block in
//           “ ” (getTextKindLabel, quoteWrittenText: a line break shown by ⏎, its own double quotation marks as
//           straight ones, "…" at the end of a cut text); the visible texts the core did not list (textsWrittenCount -
//           the size of the list): the last line "and %Ln more";
//   the fact "Invisible text": "%Ln texts are not seen on the page" of textsInvisibleCount (the invisible text
//           objects of the whole script) - only when at least one is;
//   the fact "Objects in hidden layers": a line per item of objectsInHiddenLayers, "Layer “<name>”: %Ln objects, not
//           in the images of the pages" - only when there are some;
//   the fact "Fonts replaced": the families of the result data fontsNotInstalled, separated by a comma - only when
//           there are some;
//   the facts of every tool with images and of every save (Images read, Signatures, the path) - unchanged.
// A card without a page row (a change of tags, of a layer name or of a glyph alone) is shown: isConfirmable accepts a
// preview without a page, and its texts are all in the fact Texts.
// The rows of a content change are ALL shown, in a box, which scrolls (R35-5: at most the pixel height of
// MAXIMUM_ROWS plain rows of the card, PDFAppMcpConfirmDialog::getContentRowsHeight - a fact of many long texts
// scrolls inside of it, the buttons stay inside of the tab): a page row is never behind "and N more" (N3). The title
// of a row of a layer shows at most 80 characters; when it cuts the name, the detail starts with the whole name
// (R35-7).
//
// The kinds of the operations (title; the types of pdfcontentcommands*.h it counts):
//   "Remove objects"                   delete, clear_page
//   "Move, resize or arrange objects"  transform, transform_each, reorder, align, distribute, match_size, group,
//                                      ungroup, make_form_unique
//   "Duplicate objects"                copy
//   "Add text"                         add_text
//   "Change text"                      set_text, replace_text, replace_text_parts, join_lines, set_text_properties,
//                                      merge_texts, split_text, convert_text_to_paths, set_glyph_unicode
//   "Add or change shapes"             add_path, edit_path, path_operation, make_clipping_group,
//                                      release_clipping_group
//   "Add or change images"             add_image, replace_image, crop_image, set_image_properties
//   "Change colors or appearance"      set_appearance, set_transparency, set_color, convert_color, set_production,
//                                      set_pattern_fill, edit_shading, set_transparency_group,
//                                      make_transparency_group
//   "Change layers"                    add_layer, rename_layer, set_layer_properties, reorder_layer, delete_layer,
//                                      assign_layer
//   "Change tags"                      tag, untag, mark_artifact, add_tag, delete_tag, move_tag, set_tag_properties
//   "Other changes"                    a registered type this table does not have (the row kindOfEveryRegisteredType
//                                      fails, when PDFContentCommandFactory::getTypes has a type without a kind)
//
// Show on Page of a page row: the canvas of the tab goes to the page and draws THE RESULT of the page over it - the
// image of the preview in the rectangle of the page -, with the floating bar Deny / Allow of the preview of a change
// ("%1 wants to change the page content · %Ln changed pages": every changed page the view scrolls to shows its result,
// so the bar names no single page - R34-11; no card of the application has a previous / next of pages) and the status
// text of every preview ("Preview of the requested changes – nothing is changed until you allow them"). Another page
// row shows another page; Allow and Deny of the bar answer the confirmation. A request is never made while a page of a
// tool replaces the canvas (A5a); a tool opened while the card waits hides the links (PDFAppMcpConfirmationUi::
// isCanvasReplaced) and Allow is refused then (A5a of C4).
//
// The preview (PDFAppMcpContentPreview): made ONCE, in the worker of the run, from the document the run made - the
// run itself is "the same tool on the document without a write": no second run, nothing on the GUI thread. One image
// per changed page: PDFAppMcpRenderer (the renderer of document.render_page; the annotations drawn as the canvas
// draws them), the crop box, the resolution chosen so that the image has at most MAXIMUM_PAGE_PIXELS (one megapixel)
// and at most PREVIEW_DPI (/UserUnit by PDFPage::getEffectiveUserUnit). The layers as the user will see them after
// Allow (R32-7): a layer the script does not change in the state of the tab (copied in the GUI thread), a layer it
// changes in the state it writes. At most 20 pages (the bound of a script), so at most MAXIMUM_REQUEST_BYTES (80 MB) a
// request - one request a document (A6), MAXIMUM_HOST_BYTES over all documents (A6a). The images are plain immutable
// values behind a shared pointer; they are released with the confirmation (answered, timed out, withdrawn).
// What is written is the document of the same run: the one the images were drawn from (A8a, A15 refuse every other
// case).
//
// The reason row (the card says, why it asks, in the words of its two rules "Asked because Edit documents is set
// to Ask" and "Overwriting the original file is always confirmed"): "A change of the page content is always
// confirmed" - for keep and save_copy; overwrite keeps its own text; "Asked because a dialog was open when the
// request came" keeps its precedence.
// The undo note of keep: the text of the card for one change, unchanged ("Undo removes the change in one step.
// Nothing is saved to the file.").
// The signature warning of a signed document of keep (the amber card; a certified document is refused for keep and
// overwrite before the question - its result removes the certification, getCopyOnlyText with the result; the result is
// appended to the file - PDFDocumentToolCatalogEntry: Signature::IncrementalSave):
// title "%Ln signatures will show that the document was changed after signing" ("The signature will show ..." for
// one); text "%1 is signed. The
// change is saved after the signed part of the file – the signatures panel then reports that the document was changed
// after it was signed." (what PDFSignatureHandler keeps for an approval signature: LaterRevisions::Changed with a
// warning, never an invalid signature - R34-4). save_copy and overwrite have the fact Signatures of every save.
//
// What a preview cannot show - said plainly to the owner, not hidden: a text or an object, which is on the page but
// not seen (white on white, smaller than a pixel, outside of the page, under another object), looks like no change in
// the image; a difference only a print or an export shows is in the row of its layer only. The card therefore lists
// every string the script writes (the fact Texts), counts the invisible text objects of the script, names the
// objects put into a layer hidden on screen and every changed layer; it cannot detect the other ways of hiding.
//
// Lifetime: the confirmation holds the preview (shared pointer to const); the overlay of the canvas holds a copy of
// the pointer while a page is shown and drops it in closePreview. Nothing of it is a QObject. A tab closed, a host
// deleted, the server stopped, a call canceled while the card or the page preview is shown: the rows
// lifetimeTabClosedWithPagePreview, lifetimeServerStoppedWithCard, lifetimeCallCanceledWithPagePreview,
// lifetimeTimeoutWithPagePreview (UnitTestsAppMcpEditCatalog; the fixture of UnitTestsAppToolPagesLifetime has no
// MCP host).

/// The image of one changed page of a preview (a plain value)
struct PDFAppMcpContentPageImage
{
    PDFInteger pageIndex = -1;  ///< Index of the page from 0
    QRectF pageRect;            ///< The rectangle of the image in the points of the page (its media box)
    QImage image;               ///< The page of the result, drawn; never shared with a painter of another thread
    QTransform pageToImage;     ///< From the page space (the unrotated default user space) to the pixels of the image (PDFAppMcpRenderGeometry::pageToImage)
};

/// The preview of a change of the content: the changed pages of the document of the run (contract 5). Immutable
/// after the worker made it.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMcpContentPreview
{
public:
    /// The pixels of one image at most, and its resolution at most
    static constexpr qint64 MAXIMUM_PAGE_PIXELS = 1000 * 1000;
    static constexpr int PREVIEW_DPI = 144;

    /// The bytes of the images of one request at most (20 pages of MAXIMUM_PAGE_PIXELS, 4 bytes a pixel), and the
    /// bytes of the previews the host holds at most over all documents - the waiting requests by their images, a
    /// running request of apply by this bound (R32-5; PDFAppMcpContentTool::checkRun)
    static constexpr qint64 MAXIMUM_REQUEST_BYTES = 20 * MAXIMUM_PAGE_PIXELS * 4;
    static constexpr qint64 MAXIMUM_HOST_BYTES = 4 * MAXIMUM_REQUEST_BYTES;

    /// The bytes of the images
    qint64 getByteCount() const;

    std::vector<PDFAppMcpContentPageImage> pages;   ///< Ascending by the page
    QString errorText;                              ///< Not empty: the preview could not be made (A9); the text for the assistant
    bool isCanceled = false;                        ///< The call was canceled while it was made

    bool isValid() const { return errorText.isEmpty() && !isCanceled && !pages.empty(); }

    /// The image of the page; nullptr, when the page was not changed
    const PDFAppMcpContentPageImage* findPage(PDFInteger pageIndex) const;
};

using PDFAppMcpContentPreviewPointer = std::shared_ptr<const PDFAppMcpContentPreview>;

/// What the bridge of the tools of the catalog asks about the tool Edit Content (contracts 4 and 5 above)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMcpContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppMcpContentTool)

public:
    PDFAppMcpContentTool() = delete;

    /// A refusal of a request (an empty text: none)
    struct Refusal
    {
        QString text;
        PDFMcpActivityStatus status = PDFMcpActivityStatus::Failed;

        bool isRefused() const { return !text.isEmpty(); }
    };

    /// The tool is Edit Content (edit.content)
    static bool isContentTool(const QString& toolId);
    static bool isContentTool(const PDFDocumentTool* tool);

    /// The run of the content tool with the \p parameters only reads (the mode list)
    static bool isListing(const PDFDocumentTool* tool, const QVariantMap& parameters);

    /// The permission of the action in the reference of the tool (L1: the mode list needs Read documents only)
    static QString getPermissionText();

    /// The description of the argument imagePaths in the schema of a category, whose only tool with images is this one
    static QString getImagePathsText();

    /// The output schema of the action: the result of every tool of the catalog without the members of return_text
    /// (mimeType, size, truncated: no result of this tool is a text), with the members of the data of the document
    /// (origin, dataOmitted: every answer is marked, L6)
    static PDFMcpSchema createResultSchema();

    /// Hook C1 (before the run, before any file is looked at): L2, L3. The mode is decided by the raw value of the
    /// call (\p parameters as the assistant gave them; getResultKind reads it), as in every other hook.
    /// \param hasResult The call gives "result" or "path"
    /// \param hasImagePaths The call gives "imagePaths"
    /// \returns the error of the arguments; empty: none
    static QString checkArguments(const PDFDocumentTool* tool, const QVariantMap& parameters, bool hasResult, bool hasImagePaths);

    /// Hook C1, after L2 and L3: a call of this tool, whose parameters do not normalize (\p errors of
    /// PDFDocumentToolParameters::normalize), is refused before its files are looked at - with the text its run
    /// would give (the messages, one a line). Empty for another tool and without an error.
    static QString checkParameters(const PDFDocumentTool* tool, const std::vector<PDFDocumentToolParameterError>& errors);

    /// Hooks C3 and C4 (before the run, and again after the answer of the user): A5 (every tool, which changes the
    /// document - checkUnsavedWork), A5a, A6
    /// \param isChangingDocument The result is keep or overwrite
    /// \param ownConfirmationId The confirmation of the asking job (0 before the run): it is not "another" request
    static Refusal checkDocument(const PDFAppMcpHost* host, const PDFDocumentTool* tool, const QVariantMap& parameters, bool isChangingDocument,
                                 const PDFAppDocument* document, quint64 ownConfirmationId);

    /// A5 and A5a without A6: what must still hold when a result is committed into the tab (the write of overwrite
    /// has ended, R32-1) - checkUnsavedWork for every tool, the tool replacing the canvas for this one. The texts are
    /// getUnsavedWorkReasonText and getToolOpenReasonText: the file is written, no advice to call again.
    static Refusal checkCommit(const PDFAppMcpHost* host, const PDFDocumentTool* tool, const QVariantMap& parameters, const PDFAppDocument* document);

    /// A5 for EVERY change of a document of a tab by an assistant (R32-2: the tools of the catalog with keep and
    /// overwrite, PDFAppMcpChangeJob - annotations, forms, outline): the tab of \p document shows a tool, which says
    /// that it holds work a change from outside would break (getWorkingToolId: Edit Content with unsaved work of the
    /// user, Recognize Text) - DeniedBusy, getUnsavedWorkText for Edit Content, getToolWorkText for another tool. A
    /// tool, which does not say so, is not guarded here (it keeps the behavior of before: the change makes it stale).
    /// Called before a change starts and again right before it is committed; save_copy and the reading tools never
    /// call it.
    static Refusal checkUnsavedWork(const PDFAppMcpHost* host, const PDFAppDocument* document);

    /// The id of the tool open in the tab of \p document, which holds work a change from outside would break - the
    /// tool itself says so (PDFAppToolDocumentPage::refusesOutsideChanges, the virtual of PDFDocumentToolGUI; Edit
    /// Content answers its rule of R32-2, Recognize Text while it recognizes, writes or holds results, which are not
    /// applied - owner 2026-12-16). Empty = no such tool. checkUnsavedWork refuses by it; the hook knows no tool by
    /// its name, only the text of Edit Content is its own (getUnsavedWorkText), every other tool gets getToolWorkText.
    static QString getWorkingToolId(const PDFAppMcpHost* host, const PDFAppDocument* document);

    /// The texts of the refusal for the work of a tool other than Edit Content (before a change; at the commit)
    static QString getToolWorkText();
    static QString getToolWorkReasonText();

    /// Hook C3, right before the run starts (R32-5): another run of apply of this tool for the same document has not
    /// ended (PDFAppMcpHost::getContentRunCount) - DeniedBusy, getWaitingRequestText; the previews the host holds
    /// and the bound of this run would be more than PDFAppMcpContentPreview::MAXIMUM_HOST_BYTES - DeniedBusy,
    /// getPreviewBudgetText. Nothing for another tool and for list.
    static Refusal checkRun(const PDFAppMcpHost* host, const PDFDocumentTool* tool, const QVariantMap& parameters, const PDFAppDocument* document);

    /// The bytes of the previews the host holds now: the images of the waiting confirmations, and
    /// PDFAppMcpContentPreview::MAXIMUM_REQUEST_BYTES for every run of apply, which has not ended
    static qint64 getHeldPreviewBytes(const PDFAppMcpHost* host);

    /// Hook D1 (the worker, after the run): the preview of a successful run of apply with a changed document
    /// (\p outputDocument); a null pointer for every other run and every other tool
    static PDFAppMcpContentPreviewPointer createPreview(const PDFDocumentTool* tool, const QVariantMap& parameters, const PDFDocumentToolResult& result,
                                                        const PDFDocumentPointer& outputDocument, const PDFOperationControl* control);

    /// As above, the layers drawn as the user will see them after Allow (R32-7): a layer, whose initial state on screen
    /// is the same in \p inputDocument (the snapshot of the run) and in the result, in the state of the tab (\p
    /// tabLayerStates, copied in the GUI thread); a layer the script changed in the state the script wrote
    static PDFAppMcpContentPreviewPointer createPreview(const PDFDocumentTool* tool, const QVariantMap& parameters, const PDFDocumentToolResult& result,
                                                        const PDFDocumentPointer& outputDocument, const PDFOperationControl* control,
                                                        const PDFDocument* inputDocument, const std::map<PDFObjectReference, OCState>& tabLayerStates);

    /// Most changed pages of a preview (the bound of the changed pages of a script, PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT)
    static constexpr int MAXIMUM_PREVIEW_PAGES = 20;

    /// The preview can be shown in a confirmation: made, not canceled, without an error. A change of the layers or of
    /// the tags alone changes no page: its preview has no page, its card the rows of the kinds and the texts.
    static bool isConfirmable(const PDFAppMcpContentPreviewPointer& preview);

    /// Hook D4 (PDFAppMcpCatalogToolJob::finish, before the permission of the result and the confirmation, A9): a run of
    /// apply, which made a document (\p hasOutputDocument), without a preview, which can be confirmed, is refused - the
    /// error of the preview (Failed), a canceled call (Canceled); nothing for every other run and every other tool
    static Refusal checkPreview(const PDFDocumentTool* tool, const QVariantMap& parameters, bool hasOutputDocument, const PDFAppMcpContentPreviewPointer& preview);

    /// The text of a run with a changed document and no preview at all (a defect: the hook D1 makes one for every such run)
    static QString getPreviewMissingText();

    /// The note of data, which were left out for their size (L6), of the mode list
    static QString getDataOmittedNote(qint64 megabytes);

    /// The note of data, which were left out for their size: its advice names what the mode of the call takes (list:
    /// fewer pages or a smaller maximumObjects; apply: fewer operations - apply refuses maximumObjects)
    static QString getDataOmittedNote(qint64 megabytes, bool isListing);

    /// Hook D3 (the confirmation of the job): the rows, the summary and the facts of contract 5 into the
    /// \p confirmation, which holds the \p preview from now on. Nothing for another tool or without a preview.
    static void fillConfirmation(PDFAppMcpConfirmation* confirmation, const PDFDocumentTool* tool, const PDFDocumentToolResult& result,
                                 const PDFAppMcpContentPreviewPointer& preview);

    /// Hook E: the tool never runs again on a changed document (A15)
    static bool isRerunRefused(const PDFDocumentTool* tool);
    static QString getDocumentChangedText();

    /// The texts of the refusals (the rows compare them)
    static QString getUnsavedWorkText();
    static QString getToolOpenText();

    /// The reasons of getUnsavedWorkText and getToolOpenText without the advice to the assistant: checkCommit gives
    /// them, when the file of an overwrite is written already (calling again is no advice then)
    static QString getUnsavedWorkReasonText();
    static QString getToolOpenReasonText();
    static QString getWaitingRequestText();
    static QString getPreviewBudgetText();
    static QString getPreviewFailedText(PDFInteger pageNumber);

    /// The sentence a failed run of the tool ends with: where the assistant reads the operations and their keys (R33-9)
    static QString getReferenceText();

    /// The text of a failed run of the tool for the assistant: \p message with getReferenceText (another tool: \p
    /// message as it is)
    static QString getFailureText(const PDFDocumentTool* tool, const QString& message);

    /// The texts of the card (the dialog reads them for a confirmation with "contentChange")
    static QString getReasonText();
    static QString getSignatureTitle(int signatureCount);
    static QString getSignatureText(const QString& documentTitle);

    /// The text of the bar of Show on Page: the assistant and the number of the changed pages (every changed page of
    /// the view shows its result, so the bar names no single page - R34-11)
    static QString getPreviewBarText(const QString& clientName, int pageCount);

    /// The accessible name of the link Show on Page of the row of the page \p pageNumber (from 1; R34-9)
    static QString getShowPageLinkName(PDFInteger pageNumber);

    /// The label of a written text of the kind \p kind (PDFDocumentToolContent::TEXT_KIND_*) in the fact Texts: empty
    /// for a visible text of the page, "Invisible text" for an invisible one; an unknown kind is its key
    static QString getTextKindLabel(const QString& kind, bool isInvisible);

    /// The label of a written text, which a layer hides on screen (R35-2: PDFDocumentToolContent::TEXT_KEY_LAYER):
    /// "Text in the hidden layer “<name>”"
    static QString getHiddenLayerTextLabel(const QString& layer);

    /// A written text as one quoted block of the fact Texts (R33-14): its line breaks shown by "⏎", its own double
    /// quotation marks as straight ones (they cannot end the quotation), "…" at the end of a cut text
    static QString quoteWrittenText(const QString& text, bool isCut);

    /// The title of the kind of the operation \p type (the table of contract 5) and the order of the kinds
    static QString getOperationKindTitle(const QString& type);
    static int getOperationKindIndex(const QString& type);
    static constexpr int OPERATION_KIND_COUNT = 11;

    /// The keys of PDFAppMcpConfirmation::details of a content change
    static constexpr const char* DETAIL_CONTENT_CHANGE = "contentChange";

    /// The key of a fact of the texts (Texts, Invisible text, Fonts replaced): the card shows it whole in the box of
    /// the rows, not elided in the list of the facts of a save
    static constexpr const char* DETAIL_CONTENT_FACT = "contentFact";
};

}   // namespace pdf

#endif // PDFAPPMCPCONTENTTOOL_H
