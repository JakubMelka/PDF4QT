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

#ifndef PDFCONTENTLAYERS_H
#define PDFCONTENTLAYERS_H

#include "pdfcontentnode.h"
#include "pdfglobal.h"
#include "pdfobject.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFDocument;
class PDFOperationControl;

// Edit Content, stage E4, package P42 (layers). Plan: zadani_jadro.md 4.11 (layers), 4.5 (the layer commands);
// zadani_gui.md 4.18 (the tab Layers), 4.19 (the cards Layer, Layer and tag); zadani.md QE.5, 12.2. The declarations
// and the comments are the contract of the package; the bodies are in pdfcontentlayers.cpp. The writer of the document
// objects is in pdfoptionalcontentwriter.h, the commands are in pdfcontentcommands_layers.h.
//
// =====================================================================================================================
// CONTRACT 4 - THE LAYERS MODEL
// =====================================================================================================================
//
// What a layer is: an optional content group (ISO 32000-2, 8.11.2: a dictionary /Type /OCG) of the document, with its
// state in the DEFAULT configuration /D of /OCProperties (8.11.4.3). The model is a model of the DOCUMENT, not of a
// page: one immutable object (PDFContentLayersModel, std::shared_ptr<const>), which the session holds beside the
// containers and the structure model (PDFContentEditSession::getLayers; nullptr, until it was read - requestLayers
// reads it in a worker and layersLoaded follows, loadLayers reads it in the thread of the caller).
//
// How a layer command joins the undo stack. Every change of the layers is a model command of the engine
// (pdfcontentcommandengine.h: PDFContentModelCommand, the same undo stack as the page commands). Its compute:
//   1. takes the model of the session (PDFContentCommandWork::getLayers; a command is refused with "The layers of the
//      document are still being read.", while it is nullptr);
//   2. makes the new model by one of the functions with... of the model (they return a new model or nullptr with a text);
//   3. asks PDFOptionalContentWriter for the objects of the document, which differ between the two models, and gives
//      each to PDFContentCommandWork::replaceObject (the table of replaced objects of the session: undo, redo, the
//      snapshot, the check "the document changed meanwhile" and the write at the reference exist since stage E2); a new
//      group is a new object of the session (PDFContentEditSession::addNewObject, a provisional reference);
//   4. gives the new model to PDFContentCommandWork::setLayers.
// The engine stores the two models with the command (shared pointers; a model is a few kilobytes), sets them by
// PDFContentEditSession::setLayers in apply and revert and sets PDFContentChange::isLayersChanged. Undo of a layer
// command restores the model and the replaced objects together. A command, which only changes layers, has no page
// (PDFContentCommand::getPageIndex() == -1: undo switches no page); AssignLayer has the page of its nodes.
//
// What isLayersChanged means: the model pointer of the session is another one (a command, undo, redo). The tab Layers,
// the cards and the row labels read the model again. For the write it means nothing by itself: the changed objects
// are replaced objects of the snapshot, written at their references by step 1 of PDFContentDocumentWriter, which is
// not changed in this stage (its step 4 "layers" stays empty). PDFContentEditSnapshot::layers carries the model, when
// it is modified (isModified), for the run of the tool: the fact Layers of the result, the condition "there is
// something to write" (a change of the layers alone changes no page) and the content of the deleted layers on the
// pages, which are not loaded (contract 6 in pdfcontentcommands_layers.h).
//
// Reading (PDFContentLayersModel::read; any thread, the document is immutable):
//   - /OCProperties of the catalog; a document without it gives an EMPTY model (hasProperties() false), never nullptr.
//     nullptr only for a cancellation.
//   - The groups: the items of /OCGs in their order, each reference once (a second mention is an issue and is
//     skipped); an item, which is no reference to a dictionary, is an issue and is skipped. A group, which only /D
//     names (in /Order, /ON, /OFF, /Locked), is appended after them with isListed = false. At most MAXIMUM_LAYERS
//     groups; the rest is not read and the model says isComplete() false - then every layer command is refused ("The
//     document has too many layers to edit them.").
//   - Of a group: /Name (a text string; an empty or missing name is shown as "Layer <object number>" by the GUI, the
//     model keeps it empty), /Intent (a name or an array of names; kept as names, not edited), /Usage: /Print
//     /PrintState, /Export /ExportState, /View /ViewState (each /ON, /OFF or absent: PDFContentLayerUsageState). Every
//     other key of the group and of its usage dictionary is not read and survives (the writer changes keys, it never
//     writes a dictionary anew).
//   - Of /D: the initial state of each group - /BaseState (/ON by default, /OFF, /Unchanged), then /ON, then /OFF
//     (ISO 32000-2, 8.11.4.3, Table 99: a group "shall not" be in both arrays and the standard orders nothing; a group
//     named by both is off, as the renderer of the project applies them - PDFOptionalContentActivity::
//     applyConfiguration; fix wave E4, R22-10). /Unchanged without a mention is taken as on (the state of a
//     freshly opened document is on) and is remembered (PDFContentLayer::isInitialStateExplicit false). /Locked: the
//     groups of the array. /Order: the tree below. /RBGroups, /AS, /Name, /Creator, /Intent, /ListMode and every
//     unknown key: not read here, they survive in the document. /Configs: not read (the alternative configurations
//     have no control; DeleteLayer cleans them - contract 6).
//   - /Order (PDFContentLayerOrderItem), read with one PDFObjectWalk (pdfobjectutils.h) for the whole tree, depth
//     MAXIMUM_ORDER_DEPTH, at most MAXIMUM_ORDER_ITEMS items:
//       an item, which is a reference to a group                          -> Kind::Layer;
//       an array, which follows a Layer item directly                      -> the children of that layer (ISO
//                                                                              32000-2, 8.11.4.3: sublayers), unless
//                                                                              its first item is a text string;
//       an array, whose first item is a text string                        -> Kind::Label with that text and the
//                                                                              rest as its children;
//       any other array                                                     -> Kind::List (no label), its items as
//                                                                              children;
//       anything else (a number, a name, a string, which is not first,     -> Kind::Other with the object kept as it
//       a reference to something, which is no group or array)                 is (not shown; written back unchanged).
//     An array reached a second time through a reference (an array, which contains itself, also through others) is
//     read ONCE: the second mention becomes Kind::Other with the reference kept. A group named twice in the tree is two
//     Layer items; the second has isDuplicate = true and is not shown. Beyond the depth or the number of items the
//     rest of the tree is kept as Kind::Other items of the raw objects, the model says isOrderComplete() false, and
//     the commands ReorderLayer and DeleteLayer are refused ("The order of the layers of the document is too deep or
//     too long to change it."); the other commands work (a new layer is appended at the top level).
//   - Reused of pdfoptionalcontent.h: nothing but the names of the keys - PDFOptionalContentProperties resolves the
//     tree into a flat list for the renderer and keeps /Order raw; the model reads the dictionaries itself with
//     PDFDocumentDataLoaderDecorator. The renderer and its classes are not changed.
//
// A new layer has a temporary identifier until the write: its reference is the provisional reference of
// PDFContentEditSession::addNewObject (generation PDFContentEditSession::NEW_OBJECT_GENERATION), which the document
// writer replaces by the real one. In a script a layer is named by PDFContentLayersModel::getLayerText: "layer:<object
// number>" (generation 0), "layer:<object number>:<generation>", and a new layer "layer:new<k>" with k = the number of
// the layers created in the history of this model, counted from 1 (PDFContentLayer::newIndex; the provisional object
// number depends on the other new objects of a session and is never written into a script). "none" names no layer.
//
// The visibility in the editor is a state of the session and is never written: PDFContentEditSession::setLayerHidden /
// isLayerHidden (no work, no undo, no snapshot; told by layerVisibilityChanged). PDFContentEditSession::isNodeHidden
// answers true for a marked content of a layer hidden in the editor and for everything inside of it, so the scene,
// the snap, Find, the tab Objects and typing treat it as an object hidden in the editor without a change of theirs.
// The initial state of the document (/ON, /OFF) is NOT applied by the editor: a layer, which is off in the document,
// is visible in the editor, until the user hides it there (zadani_gui.md 4.18: the eye is of the editor).
//
// The layer of a node (one definition for the tab Objects, the cards, the counts and DeleteLayer):
// PDFContentLayers::getLayerOfNode - of an Image or a use of a form, whose XObject dictionary has /OC, the value of
// that /OC (isOfXObject); else of the nearest ancestor (or the node itself), which is a marked content with
// PDFContentNode::Data::optionalContent; else, for a marked content (a tagged sequence, which AssignLayer wrapped
// INSIDE, R22-11), whose children but its state runs are exactly ONE marked content with optionalContent, that one
// (fix wave E4, FX24b's request 2; row assignTaggedSequence); else none. The reference is a group of the model (isLayer), or a membership
// dictionary /Type /OCMD (isMembership - shown as a fact, never changed by AssignLayer).
//
// The objects of a layer (fix wave E4, decisions 3 - 5: ONE definition for the counts of the tab Layers, the status
// text, the marks of the overlay, the number of the dialog "Delete Layer..." and what "Delete Content" removes).
//   A painting node is a Path with a painting operator other than n, a TextObject, an Image (also an inline image), a
//   Shading, a use of a form. Nothing else is an object (a group, a marked content, a state run, a clipping path, an
//   Opaque node). A painting node is an OBJECT of the layer L, when
//     - it is inside of ANY marked content of the tag OC, whose property list gives L - every ancestor, not the
//       nearest (ISO 32000-2, 8.11.2.1: content of nested groups is visible only when all of them are on, it belongs
//       to each), or
//     - it is an image or a use of a form, whose XObject has /OC, which gives L (8.11.3.3), or
//     - it is a text object, which holds a TextShow inside of such a marked content inside of BT ... ET (14.6.1):
//       "Delete Content" removes those shows (contract 6), the text object is counted once.
//   What a property list (or /OC) gives (PDFContentLayersHelper::addLayersOf): a reference to a group gives the
//   group; a membership dictionary (8.11.2.2, Table 97) gives its own reference (when it has one: the fact row of the
//   tab) and the groups, without which its content cannot be visible - none with /VE (used in preference to /OCGs
//   and /P), every group of /OCGs with /P /AllOn, the one group of /OCGs with /P /AnyOn (the default, also for an
//   unknown value) - for "Delete Content" the one group outside of the layers deleted in the session, or all of them,
//   when none is outside (R25-4; the counts of the tab delete nothing and take the dictionary as it is) -, none with
//   /AnyOff and /AllOff (their content is shown while the groups are off). A null entry
//   of /OCGs and a reference to a missing object are ignored (Table 97). A direct membership dictionary in /Properties
//   counts too (it has no reference of its own).
//   An object counts ONCE for EVERY layer it belongs to (nested A in B: for A and for B); the key, which is not valid,
//   counts the objects of no layer and no membership dictionary.
//
// The counts.
//   - "On this page": the objects of the layer in the container of the page. ONE walk of the container gives the
//     counts of ALL layers and the objects of each in the order of the content (PDFContentLayerContainerCounts::counts
//     and ::objects, the same walk; fix wave E4, decisions 4 and 7): PDFContentLayers::countLoaded in the thread of
//     the session for a container of at most MAXIMUM_DIRECT_COUNT_NODES nodes, else nullptr and the GUI counts the
//     immutable container by PDFContentLayerCounter::countContainer in its job (zadani_gui.md 4.24: a large page is
//     never counted in the GUI thread). The panel keeps the answer for PDFContentContainer::getVersion and looks every
//     row up in it (never a walk per row); the marks of the overlay take the objects of the same answer. countObjects
//     and getObjects are the same walk without the bound. The content of the forms the page uses is not counted here.
//   - "In the document": the sum over the containers of the document - every page, and every form XObject and cell
//     of a tiling pattern, which the resources of a page reach (PDFResourceWalk: each owner once, also a form used by
//     more pages) - of the objects of the layer in that container. For a loaded container the number comes from the
//     container (countObjects: it knows the unapplied changes); for every other container from PDFContentLayerCounts,
//     which ONE background job computes (PDFContentLayerCounter::count).
//   - The job: started by the tab Layers with QtConcurrent::run (one asynchronous job - CLAUDE.md; no parallel work
//     over the pages), given the document of PDFContentEditSession::getDocumentWithReplacedObjects (immutable, held
//     by a shared pointer) and a PDFOperationControl. It reads ONLY that document: never the session, a container, the
//     model or a widget. It walks the owners of PDFResourceWalk and reads the content of each with the reader of
//     operations the tree builder uses (no second parser of inline images): the nesting of BDC / BMC ... EMC with the
//     /OC property lists resolved through /Properties of the resources of the owner, the painting operators, BT, Do
//     (the /OC of the XObject), sh, BI. A content, which cannot be read, counts nothing (no issue is shown for it).
//     Its result is one immutable PDFContentLayerCounts, delivered through the watcher of the future in the GUI
//     thread. It is canceled (the control) and started again, when the table of replaced objects changes
//     (getReplacedObjectsRevision: an applied document is a new session anyway); one job runs at a time - a new one
//     starts when the canceled one has ended. While no result is there, the row shows the number of the loaded
//     containers only, marked as not final by the GUI.
//   - Bounds: PDFContentLayerCounts::MAXIMUM_ITEMS pairs (container, layer); beyond it isComplete is false and the
//     row says "at least".
//   - The memory of the walk (R25-5; PDFContentLayersHelper::LayerFrames): a set of layers met on the way is a link to
//     its parent set and the list of the property list (or /OC) that opened it - never a copy of the layers above
//     it; the list of each property list is read once per walk (a reference by the reference, a direct dictionary
//     by its identity; at most MAXIMUM_MEMBERSHIP_GROUPS groups of a membership dictionary), sibling wrappers of the
//     same list in the same set share one set; a text object joins the sets of its shows, each set once. So the walk
//     holds at most: one entry per set (at most one per marked content of the tag OC and per image or use of a form),
//     the layers of the lists read, and the lists of the object at hand (three buffers and the union of a text
//     object, each at most the layers of one object) - PDFContentLayerContainerCounts::walkEntries is the peak. It
//     never grows by the nesting depth times the nodes (a text of many shows or many sibling wrappers inside deep
//     optional content); the counts stay exact and the lists of objects keep MAXIMUM_LISTED_OBJECTS.
//
// Thread: the model, the usage and the counts are immutable and may be read by any thread; the functions with... are
// const and reentrant. PDFContentLayers is called in the thread of the session.
//
// Failures (translated, each ends with a period):
//   "A layer needs a name."                                   (withNewLayer, withProperties: empty after trimming)
//   "The name of a layer is too long."                        (more than MAXIMUM_NAME_LENGTH characters)
//   "The layer does not exist."                               (an unknown or deleted reference)
//   "The document has too many layers to edit them."          (isComplete() false)
//   "The order of the layers of the document is too deep or too long to change it."
//   "A layer cannot be moved into itself."                    (withMovedLayer: the target is in its own subtree)
//
// Test rows (UnitTestsContentLayers; documents written by the test, expected values from ISO 32000-2, 8.11.4):
//   readEmpty               a document without /OCProperties: an empty model, hasProperties() false, isModified() false.
//   readBaseState           /OCGs [A B C], /D << /BaseState /OFF /ON [B] >>: A off, B on, C off; /BaseState /ON with
//                           /OFF [A]: A off, B on, C on; /BaseState /Unchanged with /OFF [A]: A off, B and C on with
//                           isInitialStateExplicit false; a group in both /ON and /OFF: off (/OFF is applied last,
//                           as the renderer does - the row compares with PDFOptionalContentActivity).
//   readUsage               /Usage << /Print << /PrintState /OFF >> /Export << /ExportState /ON >> >>: printState Off,
//                           exportState On, viewState Unset.
//   readOrderLabel          /Order [[(Frog Anatomy) A B] [(Tree Anatomy) C D]]: two Label items with two Layer children
//                           each (ISO 32000-2, 8.11.4.3, the example of the labels).
//   readOrderSublayers      /Order [A [B C]]: the Layer A with the children B, C.
//   readOrderList           /Order [[A B] C]: a List with A, B, then the Layer C.
//   readOrderDepth          arrays nested MAXIMUM_ORDER_DEPTH + 3 deep: read without a crash, isOrderComplete() false,
//                           the items within the depth are there.
//   readOrderCycle          5 0 obj [A 5 0 R] with /Order 5 0 R: the Layer A and one Other item; the array is read once.
//   readOrderSharedArray    /Order [6 0 R 6 0 R] with 6 0 obj [(L) A]: one Label with A, the second mention is Other.
//   readOrderDuplicate      /Order [A B A]: three Layer items, the third isDuplicate.
//   readOrderOther          /Order [A 12 /Name B]: Layer, Other, Other, Layer; the Other items keep their objects.
//   readLocked              /Locked [B]: B isLocked.
//   readNotListed           /OCGs [A], /Order [A B]: B is a layer with isListed false.
//   readLimit               MAXIMUM_LAYERS + 1 groups: isComplete() false and MAXIMUM_LAYERS layers.
//   readCanceled            a control canceled before the call: nullptr.
//   newLayer                withNewLayer("Layer 1", <provisional reference>): the layer is last, on, isNew, newIndex 1,
//                           appended to the top level of the order; getLayerText "layer:new1"; isModified(); a second
//                           one has newIndex 2; the name "  " is refused; a name of MAXIMUM_NAME_LENGTH + 1 characters
//                           is refused.
//   properties              withProperties: the name, isOn (isInitialStateExplicit true afterwards), printState,
//                           exportState, isLocked - each alone leaves the others; a deleted layer is refused.
//   move                    the index counts the shown items of the target level after the moved layer was taken out.
//                           /Order [A [B C] D]: D moved under A at index 0 -> [A [D B C]]; B moved to the top level at
//                           index 0 -> [B A [C] D]; A moved under B: refused (into itself); A moved to the top level
//                           at index 1 -> [D A [B C]] (its children go with it); C moved under D at index 0 ->
//                           [A [B] D [C]] (a children array is made); B then moved to the top level at index 0 ->
//                           [B A D [C]] (the emptied children array of A is not written).
//   deletedLayer            withDeletedLayer(A, DeleteContent): getLayer(A) is nullptr, isDeleted(A),
//                           getDeletedLayers has A with the mode; the order has lost A and its children stand at its
//                           place ([A [B C] D] -> [B C D]); a label, whose last layer was deleted, stays.
//   layerText               "layer:12", "layer:12:3", "layer:new2", "none"; parseLayerText of each gives the layer back;
//                           "layer:x", "layer:new0", "layer:-1": no value.
//   layerOfNode             "/OC /MC0 BDC 0 0 1 1 re f EMC": the path has the layer of /MC0; nested "/OC /MC0 BDC /OC
//                           /MC1 BDC ... EMC EMC": the layer of /MC1; an image, whose XObject has /OC: that one with
//                           isOfXObject, also inside of a wrapper of another layer; an OCMD: isMembership; a path
//                           outside: none.
//   countObjects            "/OC /MC0 BDC 0 0 1 1 re f BT (a) Tj (b) Tj ET q 0 0 1 1 re W n /Im0 Do Q EMC 2 2 1 1 re f":
//                           3 objects of the layer of /MC0 (a path, one text object, an image; the clipping path does
//                           not count), 1 object of no layer.
//   countDocument           PDFContentLayerCounter::count of a document with two pages, which both use one form with
//                           two objects of the layer A, and one object of A on page 1: the items (page 1, A, 1),
//                           (form, A, 2) - the form once; the sum 3.
//   countAgrees             for each page of the test documents of this program: countObjects of the loaded container
//                           equals the item of count for it.
//   countCanceled           a canceled control: nullptr.
//   countAnyWrapper         nested wrappers, a show of B inside of a text, the membership dictionaries M1 [A] (AnyOn),
//                           M2 [A B] /AllOn, M3 [A B] (AnyOn), M4 [A] /AnyOff and an image of /OC M1: A 5, B 3, M1 2,
//                           M2 - M4 1, none 1; the objects of A and B in the order of the content; countLoaded, the job,
//                           countObjects and getObjects agree.
//   countWalkMemory         R25-5: 20 nested wrappers of 20 groups around a text of 2 000 shows, and around 500 sibling
//                           wrappers of 500 groups: the counts exact (1 / 500 per outer group, 1 per inner one) and
//                           walkEntries within nodes + the layers of the lists read + 4 x the layers of one object
//                           (the old walk: 40 000 and 10 500 entries).
//   countContainerOneWalk   the container of countObjects plus a path of /MC1 (B) and an image of /OC C inside of the
//                           wrapper of A: countLoaded and countContainer give A 3, B 1, C 1, none 1 and the version of
//                           the container; a layer without an object gives 0; a
//                           page of MAXIMUM_DIRECT_COUNT_NODES + 1 nodes: countLoaded nullptr, countContainer counts it;
//                           a canceled control: countContainer nullptr.
//   countWithThreads        the job runs (QtConcurrent::run), while the thread of the session executes and undoes
//                           AssignLayer commands on the same document: no report of the thread checkers (the job
//                           holds only the immutable document), and its result equals the result of the same count
//                           made before the commands. This is the row "more threads at counting".
//   hiddenInEditor          setLayerHidden(A, true): isNodeHidden is true for the marked content of A, for a path
//                           inside of it and for a path inside of a group inside of it, false for a neighbor; the
//                           snapshot is unchanged and createSnapshot()->layers is nullptr (no work).
// Mutations to name: /OFF applied before /ON; /BaseState /Unchanged read as off; a children array attached to the item
// before the preceding one; the visited set of the order walk left out; newIndex taken from the object number; the
// form counted once per page, which uses it; a clipping path counted; the XObject /OC ignored.

/// A state of a usage dictionary of a group (ISO 32000-2, 8.11.4.4: /PrintState, /ExportState, /ViewState)
enum class PDFContentLayerUsageState
{
    Unset,      ///< No entry ("As on screen")
    On,         ///< /ON ("Always")
    Off         ///< /OFF ("Never")
};

/// A layer: an optional content group of the document with its state in the default configuration. A plain value.
struct PDFContentLayer
{
    PDFObjectReference reference;                                           ///< The group: an object of the document, or the provisional reference of a new layer
    QString name;                                                           ///< /Name; may be empty
    std::vector<QByteArray> intents;                                        ///< /Intent as it is (empty: the default /View)
    bool isOn = true;                                                       ///< The initial state of the default configuration
    bool isInitialStateExplicit = true;                                     ///< False: /BaseState /Unchanged and the group is in neither /ON nor /OFF
    PDFContentLayerUsageState printState = PDFContentLayerUsageState::Unset;
    PDFContentLayerUsageState exportState = PDFContentLayerUsageState::Unset;
    PDFContentLayerUsageState viewState = PDFContentLayerUsageState::Unset; ///< Read only (no control)
    bool isLocked = false;                                                  ///< In /Locked of the default configuration
    bool isListed = true;                                                   ///< In /OCGs of /OCProperties
    bool isNew = false;                                                     ///< Created in this session
    PDFInteger newIndex = 0;                                                ///< A new layer: its number in the history of the model, from 1; else 0

    bool operator==(const PDFContentLayer&) const = default;
};

/// The values a layer command sets: a value of each property it sets, no value for a property it leaves
struct PDFContentLayerProperties
{
    std::optional<QString> name;
    std::optional<bool> isOn;
    std::optional<PDFContentLayerUsageState> printState;
    std::optional<PDFContentLayerUsageState> exportState;
    std::optional<bool> isLocked;

    bool isEmpty() const { return !name && !isOn && !printState && !exportState && !isLocked; }
    bool operator==(const PDFContentLayerProperties&) const = default;
};

/// An item of the tree /Order of the default configuration
struct PDFContentLayerOrderItem
{
    enum class Kind
    {
        Layer,      ///< A group; its children are its sublayers
        Label,      ///< A nested array with a text string first: a label, which selects nothing
        List,       ///< A nested array without a label, which follows no layer
        Other       ///< Anything else: kept as it is, not shown
    };

    Kind kind = Kind::Other;
    PDFObjectReference layer;                           ///< Layer: the group
    QString label;                                      ///< Label: the text
    PDFObject object;                                   ///< Other: the object as it is in the array
    bool isDuplicate = false;                           ///< Layer: the group has an earlier item in the tree
    std::vector<PDFContentLayerOrderItem> children;     ///< Layer, Label, List
};

/// What happens to the content of a deleted layer (zadani.md QE.5)
enum class PDFContentLayerContentMode
{
    KeepContent,    ///< The content stays and is always visible
    DeleteContent   ///< The objects of the layer are deleted
};

class PDFContentLayersModel;
using PDFContentLayersModelPointer = std::shared_ptr<const PDFContentLayersModel>;

/// The layers of a document (see the head of this file). Immutable; a change is a new model.
class PDF4QTLIBCORESHARED_EXPORT PDFContentLayersModel
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentLayersModel)

public:
    /// Limits of the reading
    static constexpr size_t MAXIMUM_LAYERS = 100000;            ///< The groups of a document
    static constexpr int MAXIMUM_ORDER_DEPTH = 32;              ///< The nesting of the arrays of /Order
    static constexpr size_t MAXIMUM_ORDER_ITEMS = 100000;       ///< The items of the tree /Order
    static constexpr qsizetype MAXIMUM_NAME_LENGTH = 1024;      ///< The characters of a name a command sets

    /// An empty model: a document without optional content
    PDFContentLayersModel() = default;

    /// Reads the layers of a document (any thread).
    /// \param document The document
    /// \param control Cancellation (may be nullptr)
    /// \returns nullptr for a null document and for a cancellation; an empty model for a document without /OCProperties
    static PDFContentLayersModelPointer read(const PDFDocument* document, const PDFOperationControl* control);

    /// The document has /OCProperties (or a layer was created)
    bool hasProperties() const { return m_hasProperties; }

    /// Every group was read (MAXIMUM_LAYERS)
    bool isComplete() const { return m_isComplete; }

    /// The whole tree /Order was read (MAXIMUM_ORDER_DEPTH, MAXIMUM_ORDER_ITEMS)
    bool isOrderComplete() const { return m_isOrderComplete; }

    /// The model differs from the document it was read from
    bool isModified() const { return m_isModified; }

    /// The layers, which exist (not the deleted ones): the groups of /OCGs in their order, then the groups only /D
    /// names, then the new ones in the order of their creation
    const std::vector<PDFContentLayer>& getLayers() const { return m_layers; }

    /// A layer; nullptr for an unknown and for a deleted reference
    const PDFContentLayer* getLayer(PDFObjectReference reference) const;

    /// The tree /Order of the default configuration (the top level)
    const std::vector<PDFContentLayerOrderItem>& getOrder() const { return m_order; }

    /// The layers deleted in this session, with what happens to their content. A deleted layer is no layer of
    /// getLayers; its reference stays known, so a container loaded later can be shown right (contract 6).
    const std::map<PDFObjectReference, PDFContentLayerContentMode>& getDeletedLayers() const { return m_deletedLayers; }
    bool isDeleted(PDFObjectReference reference) const { return m_deletedLayers.count(reference) > 0; }

    /// What the reading found wrong (translated; shown by nobody in this stage, for the tests and the log)
    const std::vector<QString>& getIssues() const { return m_issues; }

    /// The number the next new layer gets (PDFContentLayer::newIndex)
    PDFInteger getNextNewIndex() const { return m_nextNewIndex; }

    /// The name of a layer in a script (the head of this file); "none" for a reference, which is not valid
    QString getLayerText(PDFObjectReference reference) const;

    /// The layer of a name of a script: no value for a text, which names no layer of this model; a reference, which
    /// is not valid, for "none"
    std::optional<PDFObjectReference> parseLayerText(const QString& text) const;

    // ---- changes: each returns a new model, or nullptr with a text; this model is never changed ----

    /// A new layer: on, not locked, without usage states, appended after the last layer and at the end of the top
    /// level of the order.
    /// \param name The name (trimmed; not empty, at most MAXIMUM_NAME_LENGTH characters)
    /// \param reference The provisional reference of its group dictionary (PDFContentEditSession::addNewObject)
    /// \param errorText Translated reason of a refusal
    PDFContentLayersModelPointer withNewLayer(const QString& name, PDFObjectReference reference, QString* errorText) const;

    /// Sets properties of a layer (a name is trimmed and checked as in withNewLayer). Always a new model, also when
    /// every value is what the layer has already: the command compares the layer before and after (PDFContentLayer::
    /// operator==) to refuse itself as unchanged.
    PDFContentLayersModelPointer withProperties(PDFObjectReference layer, const PDFContentLayerProperties& properties, QString* errorText) const;

    /// Moves a layer with its children in the order: under the layer \p parent (a reference, which is not valid: the
    /// top level; a Label or a List is no target in this stage) at \p index among the Layer, Label and List items
    /// shown there after the moved layer was taken out (an Other or duplicate item stays behind the shown item it
    /// followed; an index beyond the end appends). A layer, which the order does not name, is put there.
    PDFContentLayersModelPointer withMovedLayer(PDFObjectReference layer, PDFObjectReference parent, PDFInteger index, QString* errorText) const;

    /// Deletes a layer: it leaves getLayers and the order (its children take its place) and joins getDeletedLayers
    PDFContentLayersModelPointer withDeletedLayer(PDFObjectReference layer, PDFContentLayerContentMode mode, QString* errorText) const;

private:
    friend class PDFContentLayersHelper;

    /// Makes the index of the layers by their references again (after m_layers changed)
    void updateIndex();

    std::vector<PDFContentLayer> m_layers;
    std::map<PDFObjectReference, size_t> m_layerIndex;  ///< The index of a layer of m_layers by its reference
    std::vector<PDFContentLayerOrderItem> m_order;
    std::map<PDFObjectReference, PDFContentLayerContentMode> m_deletedLayers;
    std::vector<QString> m_issues;
    PDFInteger m_nextNewIndex = 1;
    bool m_hasProperties = false;
    bool m_isComplete = true;
    bool m_isOrderComplete = true;
    bool m_isModified = false;
};

/// Where the document uses its groups outside of /OCProperties and of the content: what DeleteLayer has to clean
/// (contract 6 in pdfcontentcommands_layers.h). Immutable.
struct PDFContentLayerUsage
{
    /// The most entries of all the lists together; beyond it isComplete is false
    static constexpr size_t MAXIMUM_ENTRIES = 1000000;

    /// The uses of one group
    struct Uses
    {
        std::vector<PDFObjectReference> expressionOwners;   ///< The indirect objects holding a membership dictionary, whose /VE reaches the group: such a group is not deleted
        std::set<PDFObjectReference> cleanedObjects;        ///< The indirect objects (dictionaries and streams), which hold a membership dictionary with the group in /OCGs or a SetOCGState action with the group in /State
        std::set<PDFObjectReference> blockedObjects;        ///< The indirect objects, which hold such a place and cannot be replaced (an array or another object, which is no dictionary and no stream; a stream above PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE): such a group is not deleted
        PDFInteger pageCount = 0;                          ///< The pages, whose content (their own, or of a form or a pattern cell they reach) names the group in /Properties or uses an XObject with /OC of the group
    };

    std::map<PDFObjectReference, Uses> uses;                ///< By the group; a group without a use has no entry
    quint64 replacedObjectsRevision = 0;                    ///< PDFContentEditSession::getReplacedObjectsRevision of the document it was collected from
    bool isComplete = true;                                 ///< False: a bound was reached - DeleteLayer is refused
};

using PDFContentLayerUsagePointer = std::shared_ptr<const PDFContentLayerUsage>;

/// The objects of the layers in the containers of a document, counted by the background job (the head of this file,
/// "The counts"). Immutable.
struct PDFContentLayerCounts
{
    /// The most items; beyond it isComplete is false
    static constexpr size_t MAXIMUM_ITEMS = 1000000;

    struct Item
    {
        PDFContentContainerKey container;   ///< A page, a form or a pattern cell, as the session names it
        PDFObjectReference layer;           ///< The group or the membership dictionary (never "no layer")
        PDFInteger count = 0;               ///< The objects of the layer in the container (not 0)
    };

    std::vector<Item> items;                ///< Ordered by the container, then by the layer
    bool isComplete = true;
};

using PDFContentLayerCountsPointer = std::shared_ptr<const PDFContentLayerCounts>;

/// The objects of every layer in ONE container, counted by ONE walk of its tree (the head of this file, "The counts").
/// Immutable; any thread.
struct PDF4QTLIBCORESHARED_EXPORT PDFContentLayerContainerCounts
{
    /// The most entries of all the lists of objects together; beyond it isObjectsComplete is false (the counts stay
    /// exact)
    static constexpr size_t MAXIMUM_LISTED_OBJECTS = 1000000;

    PDFContentContainerKey container;                   ///< The container counted
    quint64 version = 0;                                ///< PDFContentContainer::getVersion of the tree counted: the answer holds while the session has this version
    std::map<PDFObjectReference, PDFInteger> counts;    ///< By the layer (a group or a membership dictionary); the key, which is not valid, has the objects of no layer; a layer without an object has no entry
    std::map<PDFObjectReference, std::vector<PDFContentNodeId>> objects;    ///< By the layer (never the key, which is not valid): exactly the objects counts counts, in the order of the content (the same walk; fix wave E4, decision 4)
    bool isObjectsComplete = true;                      ///< False: MAXIMUM_LISTED_OBJECTS was reached and the lists are cut (the counts are not)
    size_t walkEntries = 0;                             ///< The most entries the walk held at one time (the head of this file, "The counts", the memory of the walk; for the tests and the diagnostics)

    /// The objects of a layer (0 for a layer without an entry)
    PDFInteger getCount(PDFObjectReference layer) const;

    /// The objects of a layer in the order of the content; an empty list for a layer without an entry
    const std::vector<PDFContentNodeId>& getObjects(PDFObjectReference layer) const;
};

using PDFContentLayerContainerCountsPointer = std::shared_ptr<const PDFContentLayerContainerCounts>;

/// The background jobs of the layers: each reads only the immutable document it is given (any thread)
class PDF4QTLIBCORESHARED_EXPORT PDFContentLayerCounter
{
public:
    PDFContentLayerCounter() = delete;

    /// Counts the objects of the layers in every container of a document.
    /// \returns nullptr for a null document and for a cancellation
    static PDFContentLayerCountsPointer count(const PDFDocument* document, const PDFOperationControl* control);

    /// Counts the objects of every layer of an immutable container in ONE walk (a loaded container given by the
    /// thread of the session: PDFContentEditSession::getContainer; the job of the tab Layers counts so a container
    /// above PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES). The layer of an image or a use of a form with /OC of its
    /// XObject is read from \p document (PDFContentEditSession::getDocumentWithReplacedObjects; an XObject created in
    /// the session is not in it and counts by its wrapper).
    /// \returns nullptr for a null container, a null document and a cancellation
    static PDFContentLayerContainerCountsPointer countContainer(PDFContentContainerPointer container, const PDFDocument* document, const PDFOperationControl* control);

    /// Collects the uses of the groups (contract 6: one flat pass over the indirect objects of the document, then
    /// PDFResourceWalk for the pages).
    /// \param document The document (PDFContentEditSession::getDocumentWithReplacedObjects)
    /// \param replacedObjectsRevision The revision of that document, stored into the result
    /// \param control Cancellation (may be nullptr)
    /// \returns nullptr for a null document and for a cancellation
    static PDFContentLayerUsagePointer collectUsage(const PDFDocument* document, quint64 replacedObjectsRevision, const PDFOperationControl* control);
};

/// The layers of the nodes of the loaded containers (the head of this file). Static; the thread of the session.
class PDF4QTLIBCORESHARED_EXPORT PDFContentLayers
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentLayers)

public:
    PDFContentLayers() = delete;

    /// A container with more nodes than this is never counted in the thread of the session (zadani_gui.md 4.24; the
    /// bound of the complex page, QE.10, PDFAppEditContentScene::COMPLEX_PAGE_OBJECTS): countLoaded returns nullptr,
    /// the GUI counts it by PDFContentLayerCounter::countContainer in its job.
    static constexpr size_t MAXIMUM_DIRECT_COUNT_NODES = 20000;

    /// The layer of a node
    struct NodeLayer
    {
        PDFObjectReference reference;           ///< The group or the membership dictionary; not valid: no layer
        PDFContentNodeId wrapper;               ///< The marked content, which gives it; not valid for none and for isOfXObject
        bool isLayer = false;                   ///< A group of the model
        bool isMembership = false;              ///< A membership dictionary (/Type /OCMD) or anything else, which is no group of the model
        bool isOfXObject = false;               ///< Given by /OC of the XObject of the node
        bool isDeleted = false;                 ///< A layer deleted in this session (PDFContentLayersModel::isDeleted)
    };

    /// The layer of a node (the head of this file, "The layer of a node"); no layer for an unknown node
    static NodeLayer getLayerOfNode(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node);

    /// The objects of each layer in a loaded container (the head of this file, "The counts"); the key, which is not
    /// valid, has the objects of no layer. An empty map for a container, which is not loaded.
    static std::map<PDFObjectReference, PDFInteger> countObjects(const PDFContentEditSession* session, const PDFContentContainerKey& container);

    /// The objects of every layer of a loaded container in ONE walk (the thread of the session). nullptr for a
    /// container, which is not loaded, and for one with more than MAXIMUM_DIRECT_COUNT_NODES nodes (not walked).
    /// The caller keeps the answer while PDFContentContainer::getVersion of the container stays the same.
    static PDFContentLayerContainerCountsPointer countLoaded(const PDFContentEditSession* session, const PDFContentContainerKey& container);

    /// The objects of a layer in a loaded container, in the order of the content (Select on Page; the same objects as
    /// PDFContentLayerContainerCounts::getObjects of the same container)
    static std::vector<PDFContentNodeId> getObjects(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFObjectReference layer);

    /// The content of a layer in a loaded container, which "Delete Content" removes (the head of this file, "The
    /// objects of a layer"; contract 6 in pdfcontentcommands_layers.h): \p objects - the objects of the layer, which
    /// are of it as a whole (getObjects without the text objects, which are of the layer only by shows inside of
    /// them); \p shows - the shows of the layer inside of those text objects. One walk, in the order of the content.
    /// \param original The document, whose membership dictionaries and property lists decide (the batches of the
    ///        run: the document of the run, because the write cleaned the deleted groups out of them); nullptr: the
    ///        objects of the session
    /// \param goneLayers Every group deleted in the session, whatever its mode, \p layer among them (R25-4; DeleteLayer
    ///        and the batches of the run): a membership dictionary with /P /AnyOn gives its one group outside of them,
    ///        or all its groups, when none is outside
    static void getContentOfLayer(const PDFContentEditSession* session,
                                  const PDFContentContainerKey& container,
                                  PDFObjectReference layer,
                                  const PDFDocument* original,
                                  const std::set<PDFObjectReference>& goneLayers,
                                  std::vector<PDFContentNodeId>* objects,
                                  std::vector<PDFContentNodeId>* shows);

    /// The layers the resources of an owner (a page, a form, a tiling pattern) give to its content: each value of
    /// /Properties and /OC of each XObject of /XObject by the rule of "the objects of a layer" (a group; a membership
    /// dictionary with the groups it requires, \p goneLayers as in getContentOfLayer). Any thread (the document is
    /// immutable); an empty set for a null document.
    static std::set<PDFObjectReference> getUsedLayers(const PDFDocument* document, const PDFObject& resources, const std::set<PDFObjectReference>& goneLayers);

    /// The name the GUI shows for a layer: its name, or "Layer <object number>" for an empty one
    static QString getDisplayName(const PDFContentLayer& layer);
};

}   // namespace pdf

#endif // PDFCONTENTLAYERS_H
