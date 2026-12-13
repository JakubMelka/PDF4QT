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

#ifndef PDFCONTENTEDITSESSION_H
#define PDFCONTENTEDITSESSION_H

#include "pdfcms.h"
#include "pdfcontentcommands.h"
#include "pdfcontentlayers.h"
#include "pdfcontentnode.h"
#include "pdfcontentstructure.h"
#include "pdfcontentundostack.h"
#include "pdfdocument.h"

#include <QList>
#include <QMetaType>
#include <QObject>
#include <QString>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace pdf
{
class PDFContentFontProvider;
class PDFOperationControl;
struct PDFContentEmbeddedFontVersion;

// Edit Content, stage E0, package P03. Plan: zadani_jadro.md 4.6 (session, snapshot); zadani.md
// 9.3, RE-15, RE-16; zadani_overeni.md 6.1 (queue of containers), 6.3 (threads and ownership).

/// An object of the document, which the session replaces (stage E2, fix package FX10; zadani_jadro.md
/// 4.7: the Unicode value of a glyph is a property of its font): a plain value of a snapshot
struct PDFContentReplacedObject
{
    PDFObject object;       ///< The object, which is written at the reference (it may name new objects of the snapshot by their provisional references)
    PDFObject original;     ///< The object of the document at the reference, when the snapshot was made: the document writer checks it (step 0)
};

/// An immutable copy of the work of a session: the changed containers, the structure model and
/// the revision. It is the parameter "session" of the tool (a Value in a QVariant) and the input
/// of PDFContentDocumentWriter.
///
/// Threads and ownership: created in the thread of the session, read in the thread of the run;
/// held by std::shared_ptr<const> - it outlives the GUI and the session (the shell destroys the GUI
/// before the run ends). Everything inside is immutable and co-owned (containers, models), nothing
/// points into the session, into a cache or into the document.
///
/// FX10: the snapshot is never serialized; a snapshot made by code, which does not know the members
/// replacedObjects and fontVersions, has them empty and is written as before.
struct PDFContentEditSnapshot
{
    quint64 revision = 0;                                                       ///< Number of the snapshot of its session (grows with every one)
    std::map<PDFContentContainerKey, PDFContentContainerPointer> containers;    ///< Only the changed containers (PDFContentContainer::isUnchanged is false), with their fingerprints
    PDFContentStructureModelPointer structure;                                  ///< nullptr, when the structure was not read or not changed
    std::vector<PDFInteger> dirtyPages;                                         ///< Indices of the pages with a changed container of their own, of the loaded pages using a changed form or pattern and of the loaded pages showing a font, which the session replaces (FX10), ascending (a page the session never loaded is not here: the document writer computes PDFContentWriteResult::pagesChanged over the whole document)
    std::map<PDFObjectReference, PDFObject> newObjects;                         ///< The new objects of the session by their provisional references (PDFContentEditSession::addNewObject); the document writer adds those the written containers reach. A new object, which a command has replaced (PDFContentEditSession::setReplacedObject), is here with its replacement.
    std::map<PDFObjectReference, PDFContentReplacedObject> replacedObjects;     ///< FX10: the objects of the document the session replaces (PDFContentEditSession::setReplacedObject), by their references; the document writer writes each at its reference (PDFDocumentBuilder::setObject)
    std::map<PDFObjectReference, PDFObjectReference> fontVersions;              ///< FX10 (review R9-16): an older version of a fallback font -> its newest version (PDFContentFontProvider::getVersionMap; both are keys of newObjects), so the written document has one font object per fallback font
    PDFContentLayersModelPointer layers;                                        ///< Stage E4: the layers model, when it differs from the document (PDFContentLayersModel::isModified); nullptr otherwise. The changed objects of the layers are in replacedObjects and newObjects (pdfcontentlayers.h, contract 4): the model is here for the run of the tool - the fact Layers, and the content of the layers deleted with their content on the pages the editor did not load
    PDFInteger objectsMovedToLayers = 0;                                        ///< Fix wave E4 (FX28): the objects the applied AssignLayer commands of the session moved to another layer, each once by its node (PDFContentLayerCommands::getMovedObjects; an undone command does not count) - the fact Layers of the run of the tool

    // Stage E5 (pdfcontentcommands_structure.h, contract 1, "The facts of a run"): what the applied structure commands
    // of the session did, an undone command does not count - the fact Structure of the run of the tool. The tags
    // added and removed are not here: PDFContentStructureModel::getAddedAndRemovedElementCounts of structure. All three
    // are counted by PDFContentEditSession::createSnapshot over the applied structure commands of the undo stack.
    PDFInteger tagsMoved = 0;                   ///< The elements moved by MoveTag (PDFContentStructureCommands::getMovedTags), each once; an element the session added or removed does not count
    PDFInteger tagsChanged = 0;                 ///< The elements changed by SetTagProperties (getChangedTags), each once; an element the session added or removed does not count
    PDFInteger objectsMarkedAsArtifacts = 0;    ///< The objects marked by MarkArtifact (getArtifactObjects), each once by its node

    // Stage E7 (pdfcontentfontembedding.h, contract 4): the versions of the embedded TrueType fonts the session still
    // has, by the reference of their font object (PDFContentFontProvider::getEmbeddedFonts; each is a key of newObjects) -
    // the document writer writes one font per font of the session with the glyphs the written content uses. Empty in a
    // snapshot made by code, which does not know the member: the fonts are then written as the session has them.
    std::map<PDFObjectReference, std::shared_ptr<const PDFContentEmbeddedFontVersion>> embeddedFonts;

    bool isEmpty() const { return containers.empty() && !structure && replacedObjects.empty() && !layers; }
};

using PDFContentEditSnapshotPointer = std::shared_ptr<const PDFContentEditSnapshot>;

/// The model of one editing of the content of a document: the loaded containers, the structure
/// model, the undo stack and the state of the editor, which is no work (locks, hidden nodes).
///
/// Changes go only through execute, undo and redo. A command must not be executed inside of
/// another command nor while modelChanged is being emitted: execute refuses it (isExecuting).
/// The session never emits in the middle of a change: every signal is emitted last, when the
/// model is in its new state, and a slot may delete the session.
///
/// Threads and ownership: a QObject of one thread - the GUI thread (owned by the GUI of the tool,
/// PDFAppToolGUIContent), or the thread of a run of the tool with a script (a local session
/// of PDFDocumentToolContent::execute, which uses only the synchronous functions). The asynchronous
/// build of a container runs in a worker (PDFExecutionPolicy::startTask, one task per container);
/// the worker gets shared pointers of the document and plain values only, its result comes back
/// through the event queue (PDFThreadAnnotations::TransportScope) and a result of an outdated
/// request is dropped. The session holds the document by a shared pointer.
///
/// A worker never touches the session: it gets copies of plain values and shared pointers of
/// immutable data, and delivers its result by a queued call to the session through a QPointer or
/// a context object, so Qt drops a result for a deleted session. The destructor cancels the
/// running builds and does not wait for them.
///
/// Signals and QVariant values never carry a std::vector of a core type: the unconstrained
/// stream templates of pdfutils.h make QMetaType instantiate QDataStream operators for it, which
/// do not compile for a type without them. Use QList.
class PDF4QTLIBCORESHARED_EXPORT PDFContentEditSession : public QObject
{
    Q_OBJECT

public:
    /// Limits (zadani_overeni.md 6.1): forms inside of forms deeper than this are not loaded
    static constexpr int MAXIMUM_CONTAINER_NESTING = 32;

    /// The first identifier of a node created by a command (allocateNodeId). The identifiers of
    /// the tree builder are below it in every container (PDFContentContainer::
    /// MAXIMUM_OPERATION_COUNT bounds the nodes of a container), so no container loaded later
    /// can collide with a node of the session.
    static constexpr quint64 FIRST_SESSION_NODE_ID = quint64(1) << 32;

    /// The generation of every provisional reference of a new object (addNewObject). It is the
    /// generation of the head of the free list of a cross-reference table (ISO 32000-2, 7.5.4):
    /// no object in use of a document can have it, so a reference of the document - also one to
    /// an object, which does not exist - is never taken for a new object of the session by its
    /// number. The document writer replaces exactly the references with this generation, which
    /// are keys of PDFContentEditSnapshot::newObjects.
    static constexpr PDFInteger NEW_OBJECT_GENERATION = 65535;

    /// \param document The document being edited (held)
    /// \param cms Color management (held; may be nullptr: the generic one is used)
    /// \param parent Parent object
    explicit PDFContentEditSession(PDFDocumentPointer document, PDFCMSPointer cms, QObject* parent);
    virtual ~PDFContentEditSession() override;

    const PDFDocument* getDocument() const;

    /// The current version of a container: nullptr, when it is not loaded
    PDFContentContainerPointer getContainer(const PDFContentContainerKey& key) const;

    /// The key of a page of the document (not valid for an index out of range)
    PDFContentContainerKey getPageKey(PDFInteger pageIndex) const;

    /// Starts the build of a container in a worker; containerLoaded or containerFailed follows
    /// from the event loop (also for a container, which is loaded already). The forms it uses
    /// are queued too, each once (one map key -> container for the whole session: a form using
    /// itself, also through a pattern, is built once), not deeper than MAXIMUM_CONTAINER_NESTING.
    /// A form or a pattern cell, which is a new object of the session (a pasted copy), is built by
    /// a worker too, from a copy of the document with the new objects it reaches; the copy is made
    /// in this thread (one copy of the table of objects, the catalog parsed), and its container
    /// is read-only (PDFContentIssue::Kind::PastedForm). execute requests the forms of the new
    /// objects, which a change names (the use is drawn as an outline until containerLoaded).
    void requestContainer(const PDFContentContainerKey& key);

    /// Builds a container in this thread (the run of the tool; tests).
    /// \returns false with \p errorText for a key, which names nothing, and for a cancellation
    bool loadContainer(const PDFContentContainerKey& key, const PDFOperationControl* control, QString* errorText);

    /// Applies a command and pushes it onto the undo stack; emits modelChanged last.
    /// \returns false with \p errorText, when the command is refused (also inside of another
    ///          command or of an emission of modelChanged); the model is unchanged then, and
    ///          PDFContentCommand::isRefusedAsUnchanged of the command tells, whether it was
    ///          refused only because it changes nothing
    bool execute(const PDFContentCommandPointer& command, QString* errorText);

    /// Reverts / applies again one step of the undo stack; emits modelChanged last.
    /// \returns no value, when there is nothing to do; otherwise the page of the step
    ///          (PDFContentCommand::getPageIndex of its first command), -1 for the document
    std::optional<PDFInteger> undo();
    std::optional<PDFInteger> redo();

    /// A command is being applied or modelChanged is being emitted
    bool isExecuting() const;

    PDFContentUndoStack* getUndoStack();
    const PDFContentUndoStack* getUndoStack() const;

    /// The structure model: nullptr, until it was read (requestStructure, loadStructure)
    PDFContentStructureModelPointer getStructure() const;

    /// Reads the structure model in a worker (structureLoaded follows) / in this thread
    void requestStructure();
    bool loadStructure(const PDFOperationControl* control);

    // ---- stage E4: the layers model (pdfcontentlayers.h, contract 4) ----

    /// The layers model: nullptr, until it was read (requestLayers, loadLayers). A document without optional content
    /// has an empty model, not nullptr.
    PDFContentLayersModelPointer getLayers() const;

    /// Reads the layers model in a worker: layersLoaded follows from the event loop (also when the model is there
    /// already; not for a canceled reading). A request, while one is running, shares its answer. A model, which is
    /// there (it may hold work), is never replaced by a reading.
    void requestLayers();

    /// Reads the layers model in this thread (the run of the tool; tests).
    /// \returns false, when the model was not read (a cancellation); true also for a model, which is there already
    bool loadLayers(const PDFOperationControl* control);

    /// The color management of the session (never nullptr: the generic one, when none was given). Used in the thread of
    /// the session only (pdfcontentcommands_color.h, contract 2).
    const PDFCMSPointer& getCms() const;

    /// An immutable copy of the work for a run of the tool and for the preview
    PDFContentEditSnapshotPointer createSnapshot();

    /// Indices of the pages with unapplied changes, ascending
    std::vector<PDFInteger> getDirtyPages() const;

    /// The page and the form uses, which lead to a form through the loaded containers (the place
    /// of a command in a form: the page of its undo step, the identifier "p3:57/12" of a script):
    /// the first loaded page (by its index), which reaches the form within
    /// MAXIMUM_CONTAINER_NESTING uses, with the shortest path from that page (the first one in the
    /// order of the content). \p path gets the node of the form use in the page, then in each
    /// form down to the one, which draws \p key.
    ///
    /// Cost (stage E2, the cost of a command): the session keeps the form uses of each loaded
    /// container for its version, and the answers for the form uses as they are. A call after
    /// a command, which changed no form use, costs a lookup and one walk of each container
    /// changed since the last call - not the nodes of all loaded containers. A command, which
    /// adds, removes or reorders a form use, and a container, which is loaded or dropped, make
    /// the next call walk the form uses (not the nodes) of the loaded containers again.
    /// getDirtyPages finds the pages of a changed form by the same form uses.
    /// \returns false for a key, which is no form, and for a form no loaded page reaches
    bool getFormPath(const PDFContentContainerKey& key, PDFInteger* pageIndex, std::vector<PDFContentNodeId>* path) const;

    /// The page and the resources of the caller, with which the session builds (or built) the
    /// container of \p key (PDFContentBuildContext::pageIndex, callerResources): a page - its index
    /// and no caller; a form or a pattern cell - those of the use, which the session took for it
    /// (the first one in the order of the document, as long as the key was not built). For a test,
    /// which builds a container as the session does, without a copy of the rule.
    /// \returns false for a key, which no loaded container names, or which cannot be built
    bool getBuildPlace(const PDFContentContainerKey& key, PDFInteger* pageIndex, PDFObject* callerResources) const;

    /// The number of the looks at a loaded container, by which the session brings up to date
    /// what it keeps about the containers - the form uses of a container (getFormPath,
    /// getDirtyPages) and whether it differs from the document (getDirtyPages, createSnapshot) -,
    /// since the session was created. Each of the two looks at a container once after it was
    /// loaded, replaced (a command, undo, redo) or dropped, when it is asked next; a container,
    /// which stays as it is, is never looked at again. A read of the kept form uses of a
    /// container counts as a look too: by the walk of getFormPath for a form, whose answer is not
    /// kept (the form uses of each page and of each form it reaches, until the form is found), and
    /// by the users of the forms (getDirtyPages), when they are computed again after a change of
    /// the form uses (each kept list once). A measure of that work, which does not depend on the
    /// machine (the tests of the cost of a command read it).
    quint64 getContainerScanCount() const;

    // ---- for commands only (inside of apply / revert) ----

    /// Replaces the version of a container
    void setContainer(const PDFContentContainerPointer& container);

    /// Replaces the structure model
    void setStructure(const PDFContentStructureModelPointer& structure);

    /// Stage E4: replaces the layers model (a layer command sets the model after its change in apply and the model
    /// before it in revert; the model of a refused command is put back by execute). A null model is not set.
    void setLayers(const PDFContentLayersModelPointer& layers);

    /// A new identifier of a node: the value of the counter, which starts at
    /// FIRST_SESSION_NODE_ID and grows by one. The loaded containers never move the counter (a
    /// container loaded between undo and redo must not change the identifiers of redo). The
    /// counter is a part of the undo state: a command remembers the value before its first apply
    /// and restores it in revert (setNodeIdCounter), so apply after revert gives the same
    /// identifiers.
    PDFContentNodeId allocateNodeId();
    quint64 getNodeIdCounter() const;
    void setNodeIdCounter(quint64 counter);

    /// Keeps a new object, which must be an indirect object of the written document (the copy
    /// of a tiling pattern for R-5; later images, fonts, forms), and returns its provisional
    /// reference: object numbers counted from 1 with the generation NEW_OBJECT_GENERATION, unique
    /// for the life of the session. Undo does not remove the object: an object nothing refers to
    /// is simply not written. The one exception: the objects a refused command has added are
    /// dropped with it by execute (nothing refers to them), and their numbers are given again.
    /// The values of an override, the resources and other new objects may hold provisional
    /// references; the document writer replaces them by the real ones.
    PDFObjectReference addNewObject(const PDFObject& object);

    /// The new object of a provisional reference; a null object for any other reference
    PDFObject getNewObject(PDFObjectReference reference) const;

    /// The object number the next new object gets (addNewObject). A command reads it before and
    /// after its computation: the objects with the numbers between are the ones it has created
    /// (PDFContentCommand::getNewObjects).
    PDFInteger getNextNewObjectNumber() const;

    /// Drops a new object nothing refers to any more: an object of a command merged into the
    /// next one, which the merged command does not name (a move by the arrow keys copies
    /// a pattern with every press - only the last copy is used), and the objects of an undone
    /// command, which left the undo stack. Its number is not given again. Nothing happens for
    /// a reference, which is no new object.
    void removeNewObject(PDFObjectReference reference);

    /// The fallback fonts of the session (zadani_jadro.md 4.7; stage E2, package P21): one provider
    /// per session, owned by it, created at the first call; used in the thread of the session only
    PDFContentFontProvider* getFontProvider() const;

    // ---- replaced objects (stage E2, fix package FX10; zadani_jadro.md 4.7, SetGlyphUnicode) ----
    //
    // The session keeps a table "reference -> the object, which replaces it". A key is a reference
    // of an object of the document, or the provisional reference of a new object of the session
    // (a font copied from another document is one: its replacement leaves the value addNewObject
    // keeps as it is, so undo stays exact). A value may name new objects by their provisional
    // references. The table is changed only by a command (PDFContentCommandWork::replaceObject):
    // the change is a part of the difference of the command, so undo, redo, the JSON form of the
    // script (the command is replayed) and the snapshot follow it. The text of the loaded
    // containers follows too: the command gives every loaded container, whose shows use a changed
    // font, a new version (createRefreshedContainer), and a container loaded later is decoded
    // through the table before it is stored. The document writer writes a replaced object at its
    // reference (PDFContentEditSnapshot::replacedObjects).

    /// Limits (zadani_overeni.md 6.2): the replaced objects of a session, the data of one
    /// replaced stream
    static constexpr size_t MAXIMUM_REPLACED_OBJECTS = 65536;
    static constexpr qsizetype MAXIMUM_REPLACED_OBJECT_SIZE = 16 * 1024 * 1024;

    /// The object as the session sees it: of a reference the replaced object (setReplacedObject),
    /// else the new object of the session (addNewObject), else the object of the document; a
    /// direct object as it is. A null object for a reference, which names nothing. Everything of
    /// the session, which reads an object by its reference, reads it so.
    PDFObject getObject(const PDFObject& object) const;
    PDFObject getObjectByReference(PDFObjectReference reference) const;

    /// The object, which replaces a reference; a null object, when it is not replaced
    PDFObject getReplacedObject(PDFObjectReference reference) const;

    /// The number of the replaced references
    size_t getReplacedObjectCount() const;

    /// The replaced references, ascending
    std::set<PDFObjectReference> getReplacedReferences() const;

    /// The reference may be replaced: an object of the document (a generation other than
    /// NEW_OBJECT_GENERATION and an object there), or a new object of the session
    bool isReplaceable(PDFObjectReference reference) const;

    /// For commands only (inside of apply / revert): sets the object, which replaces a reference
    /// (a null object: the reference is not replaced any more). The checks are those of
    /// PDFContentCommandWork::replaceObject; the containers are not changed here.
    void setReplacedObject(PDFObjectReference reference, const PDFObject& object);

    /// The keys of the loaded containers, in the order of the keys
    std::vector<PDFContentContainerKey> getContainerKeys() const;

    /// A new version of a loaded container, in which every text show of a font, which the
    /// references change, is decoded again through the table: its font made again from the font
    /// dictionary the session resolves (the replaced and new objects it reaches inlined) and the
    /// Unicode value of each glyph read from it (PDFContentTextLayout::getUnicode); the realized
    /// font (the outlines) is kept. A font is changed by a reference, when the content names it by
    /// one of the references, or when its dictionary names one of them as /ToUnicode. Nothing of
    /// the container changes for the document writer (no node is modified: isUnchanged stays as
    /// it is). Bound of the work: a check of the /Font entries of the resources; the nodes of
    /// a container, whose resources name such a font (or which has no resources of its own), once.
    /// \param container The container
    /// \param references The changed references
    /// \param textObjects The TextObject nodes with a changed show are appended, each once (may be nullptr)
    /// \returns nullptr, when no show changes
    PDFContentContainerPointer createRefreshedContainer(const PDFContentContainerPointer& container,
                                                        const std::set<PDFObjectReference>& references,
                                                        std::vector<PDFContentNodeId>* textObjects) const;

    // ---- FX12 (review R12-6): a reader of the document, which sees the table ----

    /// The document of the session with every object of the document, which the session replaces,
    /// set at its reference (the new objects of the session it names copied into it, as the fonts
    /// of the table are made): a reader of the document instead of the session - the text index of
    /// Find over the pages never loaded - reads the values the session shows (a changed Unicode value
    /// of a glyph counts on every page of its font), so the count of the document and the count of
    /// the loaded pages count the same text. The document of the session itself, when nothing is
    /// replaced (and when the copy cannot be made). A new document object each call (one copy of the
    /// table of objects, the catalog parsed): the caller keeps it while getReplacedObjectsRevision
    /// stays the same.
    /// Threads: the thread of the session; the document returned is immutable (any thread).
    PDFDocumentPointer getDocumentWithReplacedObjects() const;

    /// A number, which changes with every change of the table of replaced objects (also by undo and
    /// redo); 0 for a session, whose table never changed
    quint64 getReplacedObjectsRevision() const;

    // ---- state of the editor outside of undo (zadani.md RE-16, QE.8: until the tool closes) ----

    bool isNodeLocked(const PDFContentNodeReference& node) const;
    void setNodeLocked(const PDFContentNodeReference& node, bool locked);
    bool isNodeHidden(const PDFContentNodeReference& node) const;
    void setNodeHidden(const PDFContentNodeReference& node, bool hidden);

    /// Lock / Unlock and Hide / Show of many nodes at once (a selection): the state of each node
    /// as setNodeLocked / setNodeHidden sets it, told by one editorStateChanged per container
    /// with a changed node - the node itself, when it is the only changed node of its container,
    /// else the container with a node, which is not valid (see editorStateChanged). A reference,
    /// which is not valid, and a node, which has the state already, change nothing; no change,
    /// no signal. The signals are emitted last, after every node has its state; a slot may
    /// delete the session (the containers not told yet are not told then).
    /// Cost: O(n log m) for n nodes and m nodes with the state, O(n log k) for k containers.
    void setNodesLocked(const std::vector<PDFContentNodeReference>& nodes, bool locked);
    void setNodesHidden(const std::vector<PDFContentNodeReference>& nodes, bool hidden);

    // ---- stage E4: the layers in the editor (outside of undo, never written; pdfcontentlayers.h, contract 4) ----
    //
    // A layer hidden in the editor and a layer deleted with its content reach the nodes through isNodeHidden and
    // isNodeLocked: both answer true also for a node, which is or stands inside of a marked content of such a layer
    // (PDFContentNode::Data::optionalContent of the node or of an ancestor) - hidden for a layer of setLayerHidden,
    // hidden and locked for a layer of PDFContentLayersModel::getDeletedLayers with
    // PDFContentLayerContentMode::DeleteContent (its content in a container loaded after the command is removed by
    // the write: pdfcontentcommands_layers.h, contract 6). So every part, which asks isNodeHidden / isNodeLocked,
    // treats such content right without knowing layers. setNodeHidden / setNodeLocked do not change these answers.
    // Cost: nothing, while no layer is hidden and none is deleted with its content; else the depth of the node.

    /// The layer is hidden in the editor
    bool isLayerHidden(PDFObjectReference layer) const;

    /// Hides / shows a layer in the editor: layerVisibilityChanged follows, when the state changed (emitted last; a
    /// slot may delete the session). A reference, which is not valid, changes nothing. The session does not check
    /// that the reference is a layer of the model: a layer hidden before the model is read stays hidden.
    void setLayerHidden(PDFObjectReference layer, bool hidden);

    /// The layers hidden in the editor
    const std::set<PDFObjectReference>& getHiddenLayers() const;

    /// The layer, by which isNodeHidden answers true for a node, which setNodeHidden did not hide: the layer hidden in
    /// the editor or deleted with its content, whose marked content is the node or the nearest such ancestor; a
    /// reference, which is not valid, when there is none (the label "Hidden layer" of the canvas, the row Show of
    /// the menu, which cannot show such a node)
    PDFObjectReference getHidingLayer(const PDFContentNodeReference& node) const;

    // ---- state of a replay of a script (outside of undo; PDFContentJson::KEY_AS) ----

    /// Names a node for the later operations of the replayed script (the first added node of the
    /// executed command); a name used again gets the new node
    void setScriptName(const QString& name, const PDFContentNodeReference& node);

    /// The node of a temporary name; a reference, which is not valid, for an unknown name
    PDFContentNodeReference getScriptName(const QString& name) const;

    /// Forgets every temporary name (the beginning and the end of a replay)
    void clearScriptNames();

    // ---- stage E3: the files of a replayed script (outside of undo; the contract of the images:
    //      pdfcontentimages.h) ----

    /// The files a replayed script may name by their index (the operations add_image and
    /// replace_image: "image": <index>; a script never carries a path or the data of a file,
    /// zadani_overeni.md 7.1): the bytes of each file, read once by whoever replays the script (the
    /// run of the tool from its parameter imagePaths, when stage E6 declares it; a test). The session
    /// only keeps them (implicitly shared, never changed) for the creators of those operations
    /// (PDFContentCommandFactory::fromJson) and reads nothing itself. A new list replaces the old
    /// one; an empty list forgets the files. Not a part of undo, of a snapshot or of the work.
    void setScriptFiles(std::vector<QByteArray> files);

    /// The bytes of the file of an index; a null array for an index out of range
    QByteArray getScriptFile(PDFInteger index) const;

    /// The number of the files of setScriptFiles
    PDFInteger getScriptFileCount() const;

Q_SIGNALS:
    /// A requested container is loaded (getContainer gives it)
    void containerLoaded(const pdf::PDFContentContainerKey& key);

    /// A requested container cannot be loaded
    void containerFailed(const pdf::PDFContentContainerKey& key, const QString& errorText);

    /// The structure model was read
    void structureLoaded();

    /// Stage E4: the layers model was read (requestLayers)
    void layersLoaded();

    /// Stage E4: a layer was hidden or shown in the editor (setLayerHidden; no work, no undo). The nodes of its marked
    /// contents in every loaded container may have another answer of isNodeHidden.
    void layerVisibilityChanged(const pdf::PDFObjectReference& layer);

    /// The model changed by a command, by undo or by redo
    void modelChanged(const pdf::PDFContentChange& change);

    /// A lock or a "hidden" flag of a node changed (no work, no undo). After setNodesLocked /
    /// setNodesHidden, which changed more nodes of one container, it is emitted once for that
    /// container with a node, which is not valid (PDFContentNodeReference{ container,
    /// PDFContentNodeId() }): any node of the container may have a new state - a listener, which
    /// looks for its own node, takes such a reference of its container as a change of it.
    void editorStateChanged(const pdf::PDFContentNodeReference& node);

    /// The model asks the views to select nodes (the copies after Duplicate, the nodes of a
    /// step after undo)
    void selectionChangeRequested(const QList<pdf::PDFContentNodeReference>& nodes);

private Q_SLOTS:
    /// A build of a worker has ended (queued from the worker)
    void onContainerBuilt(quint64 requestId);

    /// The structure of a worker was read (queued from the worker)
    void onStructureRead(quint64 requestId);

    /// The layers of a worker were read (queued from the worker)
    void onLayersRead(quint64 requestId);

private:
    /// CLF2 (RC3-2): the scratch session of PDFContentFragment::create writes a copy only, it never
    /// draws: it switches off the requests of the forms of new objects, which execute makes
    friend class PDFContentFragment;
    void setNewFormLoadingEnabled(bool isEnabled);

    class Impl;
    std::unique_ptr<Impl> m_impl;
};

}   // namespace pdf

Q_DECLARE_METATYPE(pdf::PDFContentEditSnapshotPointer)

#endif // PDFCONTENTEDITSESSION_H
