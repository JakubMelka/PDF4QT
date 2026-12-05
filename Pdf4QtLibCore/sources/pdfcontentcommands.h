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

#ifndef PDFCONTENTCOMMANDS_H
#define PDFCONTENTCOMMANDS_H

#include "pdfcontentnode.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QString>

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFContentFragment;

// Edit Content, stage E0, package P03 (session, undo, basic commands). Plan: zadani_jadro.md 4.5
// (table of commands), 4.4 (R-1, R-2, R-3, R-5, R-6), 4.12 (consistency of the structure). The
// commands of the later stages live in their own files pdfcontentcommands_<area>.*, which
// register their JSON types here (PDFContentCommandFactory::registerType).

// Threads and ownership of the plain types of this header (PDFContentNodeReference,
// PDFContentChange): values, which point to nothing (keys and identifiers only); copied freely.
// A change is told by a signal of the session and describes the model of that moment.

/// A node of a container
struct PDFContentNodeReference
{
    PDFContentContainerKey container;
    PDFContentNodeId node;

    bool isValid() const { return container.isValid() && node.isValid(); }
    auto operator<=>(const PDFContentNodeReference&) const = default;
};

/// The painting of a path or of a text switched on or off by set_appearance (zadani_gui.md 4.19,
/// the check boxes Fill and Stroke of the card Fill and stroke): a value of each switch the
/// command sets, no value for a switch it leaves as it is
struct PDFContentPaintSwitches
{
    std::optional<bool> fill;       ///< The fill on / off
    std::optional<bool> stroke;     ///< The stroke on / off

    bool isEmpty() const { return !fill && !stroke; }
    bool operator==(const PDFContentPaintSwitches&) const = default;
};

/// What a command changed: told by PDFContentEditSession::modelChanged after the model is in
/// its new state
struct PDFContentChange
{
    std::vector<PDFContentContainerKey> containers;     ///< Containers with a new version
    std::vector<PDFContentNodeReference> addedNodes;
    std::vector<PDFContentNodeReference> removedNodes;
    std::vector<PDFContentNodeReference> changedNodes;  ///< Data, override or position in the tree
    bool isLayersChanged = false;                       ///< The layers model (from stage E4)
    bool isStructureChanged = false;                    ///< The structure model

    bool isEmpty() const { return containers.empty() && addedNodes.empty() && removedNodes.empty() && changedNodes.empty() && !isLayersChanged && !isStructureChanged; }
};

/// A change of the model. The GUI, undo / redo, the script of MCP and the tests all change the
/// model only by commands. A command holds the difference, not a snapshot of a page (the old and
/// the new versions of the containers share their unchanged nodes).
///
/// A command over a read-only container or over an Opaque node is refused by apply. A command,
/// which changes nothing, is refused with a text too (for example a reorder of a node to the
/// place where it stands); isRefusedAsUnchanged tells this refusal from every other one. The
/// identifiers a command is given are distinct: a command, which names a node twice, is refused.
/// The lock and the "hidden in the editor" flag of a node are no commands (no work, no undo, no
/// JSON).
///
/// A command object is executed once (PDFContentEditSession::execute); afterwards only undo and
/// redo apply and revert it. A second execute of the same object is refused, unless the model is
/// again the one it was applied to first (after an undo).
///
/// Threads and ownership: lives in the thread of its session (the GUI thread, or the thread of a
/// tool run with its own session); owned by the undo stack after it was executed, by the caller
/// before.
class PDF4QTLIBCORESHARED_EXPORT PDFContentCommand
{
public:
    /// Limits against growth (zadani_overeni.md 6.2). A command over a limit is refused with a
    /// text and the model stays unchanged; a limit never makes a page unreadable.
    ///
    /// MAXIMUM_NODES_OF_COMMAND: the nodes one command names, and the nodes one command creates
    /// (the copies with their subtrees, state runs, groups, wraps). Without it one operation of a
    /// script multiplies a page (a copy of a group of 1 000 objects named 100 000 times). The value
    /// is the limit of the clipboard, the other way to duplicate content.
    static constexpr size_t MAXIMUM_NODES_OF_COMMAND = 100000;

    /// MAXIMUM_NODES_OF_CONTAINER: the nodes of a container after a command. A command is
    /// refused, when a container would have more nodes after it than this limit and more nodes
    /// than before it. Without it repeated copies double a container until the memory runs out
    /// (60 operations of a script reach 2^30 nodes). A container loaded above the limit (the tree
    /// builder allows up to PDFContentContainer::MAXIMUM_OPERATION_COUNT operations) can still be
    /// edited by every command, which does not make it grow: a delete, a move, a restyle, which
    /// put a state run in the place of the removed nodes.
    static constexpr size_t MAXIMUM_NODES_OF_CONTAINER = 1000000;

    explicit PDFContentCommand() = default;
    virtual ~PDFContentCommand();

    PDFContentCommand(const PDFContentCommand&) = delete;
    PDFContentCommand& operator=(const PDFContentCommand&) = delete;

    /// Applies the command to the model of the session (PDFContentEditSession::setContainer,
    /// setStructure; identifiers of new nodes from allocateNodeId). Called by the session only.
    /// Applying it again after revert gives the same model, the same identifiers included.
    /// An implementation, which refuses a command only because it changes nothing, calls
    /// setRefusedAsUnchanged(true) before it returns false, and setRefusedAsUnchanged(false) on
    /// every other way out.
    /// \param session The session
    /// \param errorText Translated reason of a refusal
    /// \returns false, when the command is refused; the model is unchanged then
    virtual bool apply(PDFContentEditSession* session, QString* errorText) = 0;

    /// The last apply refused the command for the one reason that it changes nothing: the model
    /// is what the command asks for already (a reorder of nodes to the place where they are
    /// painted, a Clear Page of a page without content, a transform or a change of the
    /// appearance of objects, which hold nothing the command changes, a transform by the
    /// identity matrix, an appearance or a transparency every object already has -
    /// PDFContentStateValue::isEqual).
    /// False before the first apply, after an apply, which succeeded, and after every other
    /// refusal (an object, which does not exist, a rule of the content, a limit). In the GUI such
    /// a command is refused with its text like any other; the replay of a script takes it for a
    /// success without an effect: no undo step, no change of the model, the script goes on.
    /// Read it right after PDFContentEditSession::execute of this command returned false (execute
    /// refuses a null command and a command inside of another change without calling apply: the
    /// value is the one of the last apply then).
    bool isRefusedAsUnchanged() const { return m_isRefusedAsUnchanged; }

    /// Returns the model to the state before apply. Called by the session only.
    virtual void revert(PDFContentEditSession* session) = 0;

    /// Merges a following command into this one (typing by words, moves by the arrow keys
    /// within a second, a dragged value): this command then does both.
    /// \returns false, when the commands cannot be merged (the default)
    virtual bool mergeWith(const PDFContentCommand& next);

    /// The text of the command for Undo / Redo (translated, "Move 2 Objects")
    virtual QString getText() const = 0;

    /// The page undo switches to before it shows the change: -1 = the document (no page)
    virtual PDFInteger getPageIndex() const = 0;

    /// The JSON type of the command (the constants TYPE_* of PDFContentCommandFactory)
    virtual QByteArray getType() const = 0;

    /// The command as an operation of a script of MCP (the object has "type" and the fields
    /// of the command; PDFContentJson writes identifiers and values)
    virtual QJsonObject toJson() const = 0;

    /// The number of the items the command keeps for undo and redo: the nodes and the places of
    /// children it changed, copies of node data, operations, resource entries, the touched
    /// parts of the structure (PDFContentContainerDifference::getStoredItemCount). It is
    /// proportional to what the command changed, never to the size of a container: a measure of
    /// the memory of an undo step, which does not depend on the allocator. A command, which
    /// keeps nothing, has 0 (the default).
    virtual size_t getStoredItemCount() const;

    /// The new objects of the session (PDFContentEditSession::addNewObject), which the command
    /// has created and still names. When the command leaves the undo stack while it is undone
    /// (a new command drops the steps behind the position), nothing refers to them any more and
    /// the session drops them. None by default.
    virtual std::vector<PDFObjectReference> getNewObjects() const;

    /// What the last apply or revert changed
    const PDFContentChange& getChange() const { return m_change; }

protected:
    void setChange(PDFContentChange change) { m_change = std::move(change); }

    /// For apply: what isRefusedAsUnchanged answers
    void setRefusedAsUnchanged(bool isRefusedAsUnchanged) { m_isRefusedAsUnchanged = isRefusedAsUnchanged; }

private:
    PDFContentChange m_change;
    bool m_isRefusedAsUnchanged = false;
};

using PDFContentCommandPointer = std::shared_ptr<PDFContentCommand>;

/// Creates the commands: the basic ones of stage E0 directly, every one from the JSON of a
/// script.
///
/// Threads and ownership: the functions creating commands are reentrant. The registry of the
/// types is filled once before any use (registerType from the static registration of each
/// command file) and only read afterwards, by any thread.
class PDF4QTLIBCORESHARED_EXPORT PDFContentCommandFactory
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentCommandFactory)

public:
    PDFContentCommandFactory() = delete;

    /// JSON types of the commands (zadani_jadro.md 4.5): stage E0
    static constexpr const char* TYPE_DELETE = "delete";
    static constexpr const char* TYPE_TRANSFORM = "transform";
    static constexpr const char* TYPE_REORDER = "reorder";
    static constexpr const char* TYPE_COPY = "copy";
    static constexpr const char* TYPE_SET_APPEARANCE = "set_appearance";
    static constexpr const char* TYPE_SET_TRANSPARENCY = "set_transparency";
    static constexpr const char* TYPE_GROUP = "group";
    static constexpr const char* TYPE_UNGROUP = "ungroup";
    static constexpr const char* TYPE_CLEAR_PAGE = "clear_page";

    /// JSON type of stage E2 (carried from stage E1): each node by its own matrix
    /// (createTransformEach; registered by this file)
    static constexpr const char* TYPE_TRANSFORM_EACH = "transform_each";

    /// JSON type of stage E2 (FX5): a fragment of the clipboard placed (createPaste; registered
    /// by this file). Its field "fragment" is the bytes of PDFContentFragment::write in base64.
    static constexpr const char* TYPE_PASTE = "paste";

    /// JSON types of the later stages (their files register them; the names are fixed here)
    static constexpr const char* TYPE_MAKE_CLIPPING_GROUP = "make_clipping_group";
    static constexpr const char* TYPE_RELEASE_CLIPPING_GROUP = "release_clipping_group";
    static constexpr const char* TYPE_ADD_PATH = "add_path";
    static constexpr const char* TYPE_EDIT_PATH = "edit_path";
    static constexpr const char* TYPE_PATH_OPERATION = "path_operation";
    static constexpr const char* TYPE_ADD_IMAGE = "add_image";
    static constexpr const char* TYPE_REPLACE_IMAGE = "replace_image";
    static constexpr const char* TYPE_CROP_IMAGE = "crop_image";
    static constexpr const char* TYPE_SET_IMAGE_PROPERTIES = "set_image_properties";
    static constexpr const char* TYPE_ADD_TEXT = "add_text";
    static constexpr const char* TYPE_SET_TEXT = "set_text";
    static constexpr const char* TYPE_REPLACE_TEXT = "replace_text";
    static constexpr const char* TYPE_JOIN_LINES = "join_lines";
    static constexpr const char* TYPE_SET_TEXT_PROPERTIES = "set_text_properties";
    static constexpr const char* TYPE_MERGE_TEXTS = "merge_texts";
    static constexpr const char* TYPE_SPLIT_TEXT = "split_text";
    static constexpr const char* TYPE_CONVERT_TEXT_TO_PATHS = "convert_text_to_paths";
    static constexpr const char* TYPE_SET_GLYPH_UNICODE = "set_glyph_unicode";
    static constexpr const char* TYPE_CONVERT_COLOR = "convert_color";
    static constexpr const char* TYPE_SET_PRODUCTION = "set_production";
    static constexpr const char* TYPE_SET_PATTERN_FILL = "set_pattern_fill";
    static constexpr const char* TYPE_EDIT_SHADING = "edit_shading";
    static constexpr const char* TYPE_MAKE_FORM_UNIQUE = "make_form_unique";
    static constexpr const char* TYPE_ADD_LAYER = "add_layer";
    static constexpr const char* TYPE_RENAME_LAYER = "rename_layer";
    static constexpr const char* TYPE_DELETE_LAYER = "delete_layer";
    static constexpr const char* TYPE_SET_LAYER_PROPERTIES = "set_layer_properties";
    static constexpr const char* TYPE_REORDER_LAYER = "reorder_layer";
    static constexpr const char* TYPE_ASSIGN_LAYER = "assign_layer";
    static constexpr const char* TYPE_TAG = "tag";
    static constexpr const char* TYPE_UNTAG = "untag";
    static constexpr const char* TYPE_MARK_ARTIFACT = "mark_artifact";
    static constexpr const char* TYPE_ADD_TAG = "add_tag";
    static constexpr const char* TYPE_DELETE_TAG = "delete_tag";
    static constexpr const char* TYPE_MOVE_TAG = "move_tag";
    static constexpr const char* TYPE_SET_TAG_PROPERTIES = "set_tag_properties";

    /// JSON types of stage E4, which the table of the plan did not name (their files register them):
    /// pdfcontentcommands_color.h (a color in any color space; set_appearance stays device only) and
    /// pdfcontentgroups.h (the attributes of a transparency group; a new group of the selection)
    static constexpr const char* TYPE_SET_COLOR = "set_color";
    static constexpr const char* TYPE_SET_TRANSPARENCY_GROUP = "set_transparency_group";
    static constexpr const char* TYPE_MAKE_TRANSPARENCY_GROUP = "make_transparency_group";

    /// How Reorder treats the layer and the tag of the moved nodes
    enum class ReorderMode
    {
        FollowParent,       ///< A drag of a row in the tree: the node belongs to its new parent (it leaves its sequence, layer wrap)
        KeepLayerAndTag     ///< Bring to Front / Send to Back / alignment: the layer and the tag stay (zadani_jadro.md 4.4 R-2, 4.12)
    };

    /// Removes nodes (R-3 residual state; consistency of the structure). A direct delete of a
    /// StateRun is refused: it is not an object, it goes with its parent or its group.
    static PDFContentCommandPointer createDelete(std::vector<PDFContentNodeReference> nodes);

    /// Transforms nodes by a matrix of the default space of their container (the override of
    /// R-1; R-5 patterns, R-6 soft mask; nodes with a clipping effect by a canonical rewrite).
    /// A Group or a MarkedContent gives the change to its leaves inside of the one command.
    static PDFContentCommandPointer createTransform(std::vector<PDFContentNodeReference> nodes, const QTransform& matrix);

    /// What the user did by createTransformEach: the text of the undo step and the field
    /// "operation" of its JSON ("transform", "rotate", "scale", "shear", "resize") depend on it.
    /// Resize (stage E3) also changes what is written for a Path: see createResize.
    enum class TransformEachOperation
    {
        Transform,      ///< "Transform %n Object(s)"
        Rotate,         ///< "Rotate %n Object(s)"
        Scale,          ///< "Scale %n Object(s)": the scale of the matrix of each object (the fields of the matrix of the card Position and size)
        Shear,          ///< "Shear %n Object(s)"
        Resize          ///< "Resize %n Object(s)": each node as createResize resizes it, by its own matrix (stage E3)
    };

    /// Transforms each node by its own matrix of the default space of its container (Rotation,
    /// Scale, Shear of many objects about their own centers or origins; the nodes may lie in
    /// different groups under different matrices): for each node with its matrix exactly what
    /// createTransform does for one node (R-1 wrap of a leaf, a Group or a MarkedContent gives
    /// its matrix to its leaves, R-5, R-6, the canonical rewrite of a node with a clipping
    /// effect, the same refusals). A node below another named node moves with that node only
    /// (its own matrix is not used); a node with the identity matrix is not changed. One
    /// command, one undo step, one modelChanged for any number of nodes.
    /// Refused: no node, more than MAXIMUM_NODES_OF_COMMAND nodes, a node named twice, not one
    /// matrix per node, a matrix, which is not regular or not finite; refused as unchanged, when
    /// no node changes (every matrix the identity, nothing, which moves).
    /// Merge (mergeWith): a following command of the same operation over the same nodes in the
    /// same order within the merge interval (the arrows of a numeric field): one step, whose
    /// matrix of each node is the product of the two (the earlier first).
    /// Cost: O(n log n) for n nodes, and the work of Transform for each changed node.
    /// \param nodes The nodes (distinct; also of different containers)
    /// \param matrices One matrix per node, in the order of \p nodes
    /// \param operation The text of the step
    static PDFContentCommandPointer createTransformEach(std::vector<PDFContentNodeReference> nodes, std::vector<QTransform> matrices,
                                                        TransformEachOperation operation = TransformEachOperation::Transform);

    // ---- stage E3: the resize of a path (zadani.md 12.2, QE.6; the whole contract: pdfcontentshapes.h) ----

    /// Resizes nodes by a matrix of the default space of their container: the command of the resize
    /// by the handles of the selection, of the fields W and H, of a flip (and, with one matrix per
    /// node, of Match size: createTransformEach with the operation Resize, PDFContentArrange). It is
    /// createTransform in everything (the same nodes moved, the same refusals, R-5 for the patterns,
    /// R-6 for the soft mask, the merge of the steps of a field) except one thing: a Path node -
    /// also a clipping path - which the command names itself, or reaches from a named node through
    /// marked contents only, takes the whole matrix into the coordinates of its path construction
    /// operators instead of into the matrix of its wrap, so its line width, dash, cap and join are
    /// painted as before (PDFContentShapes::resizePath, given by setPathResizeFunction). A Path below
    /// a named Group, and a node of every other kind (text, image, form use, shading), is transformed
    /// by the matrix as createTransform does: a group is scaled as a whole, its lines included.
    /// A move and a rotation are never a resize: they are createTransform / createTransformEach
    /// (Rotate), which keep the coordinates and change the matrix (R-1).
    /// While no function is set (getPathResizeFunction is nullptr), the command writes what
    /// createTransform writes.
    /// JSON: the type "transform" with "resize": true (a missing key or false is createTransform).
    /// Text of the undo step: "Resize %n Object(s)". Merge: with a following resize of the same nodes
    /// within the merge interval (never with a transform, which is no resize).
    static PDFContentCommandPointer createResize(std::vector<PDFContentNodeReference> nodes, const QTransform& matrix);

    /// The function, which takes a resize into the coordinates of a path: PDFContentShapes::resizePath
    /// (pdfcontentshapes.h has its contract; the command file of the shapes sets it by its static
    /// registration, a test may set its own and must set the previous one back). The engine calls it
    /// for a Path node of a resize with
    ///  - \p data: the data of the node as they are (path, paint, state, override), which it changes;
    ///  - \p matrix: the regular matrix D of finite numbers, which maps a point p of the space of the
    ///    node (the coordinates of its path) to its new place p x D (row vectors, QTransform::map);
    ///    D = E x T x E^-1 with E = (the matrix of the override of the node) x (the current
    ///    transformation matrix of its state) and T = the matrix of the command;
    ///  - \p errorText: the translated reason of a refusal.
    /// It returns false, when it refuses (the command is refused then, the model stays unchanged).
    /// It must not touch the override of the node: the engine keeps it and adds the pattern copies
    /// (R-5) and the soft mask (R-6) moved by T afterwards.
    using PathResizeFunction = bool (*)(PDFContentNode::Data* data, const QTransform& matrix, QString* errorText);

    /// Sets the function (nullptr: a resize is a transform by the matrix again). Called before any
    /// thread executes a command (a static registration; a test in its own thread).
    /// \returns the function set before
    static PathResizeFunction setPathResizeFunction(PathResizeFunction function);
    static PathResizeFunction getPathResizeFunction();

    /// Moves nodes of one container to another place of its tree (R-2)
    /// \param nodes Nodes of one container, kept in their mutual order
    /// \param parent The new parent
    /// \param index Index of a child of the parent as the children are before the command (the
    ///        moved nodes are counted): the nodes go in front of that child; when that child is
    ///        moved itself, in front of the next one, which is not moved; the number of the
    ///        children or -1 = at the end; content, which must stay the last one,
    ///        stays the last one (PDFContentContainer::getAppendIndex)
    /// \param mode Layer and tag
    static PDFContentCommandPointer createReorder(std::vector<PDFContentNodeReference> nodes, PDFContentNodeReference parent, PDFInteger index, ReorderMode mode);

    /// Copies subtrees, also to another container (Duplicate, Paste; R-2, R-4, R-5; the copy has
    /// no structure tags and keeps its layer inside of the same document: the optional content
    /// wraps around the source, which are not around the target place, are copied around the
    /// copy). A place inside of tagged content is taken out of it, because the copy has no tag:
    /// the sequence of the structure is split around the copy (the part in front keeps its
    /// identifier, the rest gets a new one of the same element, right behind it in the reading
    /// order), at the beginning or at the end of the sequence the copy goes in front of or
    /// behind it - so the copies are children of the parent of the sequence then, not of
    /// \p parent. Refused: a place in a group inside of tagged content; a sequence the
    /// structure model cannot split; the place behind a text, which is not closed in the
    /// content and adds to the clipping path; the use of a form placed into that form or into
    /// a form it draws.
    /// \param nodes Nodes of one container
    /// \param parent The parent of the copies
    /// \param index Index among the children of the parent as they are before the command, -1 =
    ///        at the end; content, which must stay the last one, stays the last one
    ///        (PDFContentContainer::getAppendIndex)
    /// \param matrix A move of the copies in the default space of the target container
    static PDFContentCommandPointer createCopy(std::vector<PDFContentNodeReference> nodes, PDFContentNodeReference parent, PDFInteger index, const QTransform& matrix);

    /// Pastes a self-contained fragment (PDFContentFragment, pdfcontentfragment.h: the clipboard
    /// of the tool - from this session, after Cut, from another document, from a closed tool or
    /// from another instance). PDFContentFragment::place adds the objects of the fragment to the
    /// session (new objects; in the same document an equal object of the target is used instead)
    /// and builds its content; its objects are then copied as createCopy copies the nodes of
    /// another container (R-2, R-4, R-5; no structure tags; the layer only inside of the same
    /// document) with the same parameters and refusals. Two pastes of one fragment into another
    /// document give two copies of its resource objects. Refused also for a fragment, which
    /// PDFContentFragment::validate refuses or whose content cannot be read whole.
    /// \param fragment The fragment (validated again by the command)
    /// \param parent The parent of the copies
    /// \param index Index among the children of the parent as they are before the command, -1 =
    ///        at the end (as createCopy)
    /// \param matrix A move of the copies in the default space of the target container
    static PDFContentCommandPointer createPaste(PDFContentFragment fragment, PDFContentNodeReference parent, PDFInteger index, const QTransform& matrix);

    /// Sets properties of the appearance (fill, stroke, line width, dash, cap, join, miter limit;
    /// R-1: on leaves only; a Group or a MarkedContent gives the change to its leaves inside of
    /// the one command)
    static PDFContentCommandPointer createSetAppearance(std::vector<PDFContentNodeReference> nodes, std::map<PDFContentStateProperty, PDFContentStateValue> properties);

    /// The same, which also switches the painting of the objects on or off (the JSON fields
    /// "fillEnabled" and "strokeEnabled"; the properties may be empty, when a switch is given).
    /// The color and the line state a switched on painting uses are the ones of the object at its
    /// place (its override, else the state of the content there, R-1); a command, which sets them
    /// too, gives them in \p properties. A Group or a MarkedContent gives the switches to its paths
    /// and texts, as the properties.
    ///  - A Path: its painting operator changes among n, f / f*, S, B / B* (ISO 32000-2, 8.5.3.1,
    ///    Table 59). The fill rule of the path is kept (a path, which had no fill, fills by the
    ///    nonzero winding number rule), a path closed by s, b or b* keeps its closing operator
    ///    (s, b, b* when it strokes again), the clip W / W* stays as it is. The changed path is
    ///    written by its geometry (as an edited path). A path with both switched off and without
    ///    a clip stays an object of the tree, which paints nothing (n): it can be painted again,
    ///    and PDFContentDisplay measures its points (the box of an unstroked path). A clipping path
    ///    (W n), which the command names itself, is painted by a switch on (it keeps its clip);
    ///    inside of a named group a clipping path is left alone.
    ///  - A TextObject: the text rendering mode of its shows (ISO 32000-2, 9.3.6, Table 104)
    ///    changes among 0 (fill), 1 (stroke), 2 (both), 3 (neither); the switch, which is not given,
    ///    keeps its part of each show. The new mode is set by the wrap of the text and its own Tr
    ///    operators are suppressed (R-1, as a color of the whole text), so the text objects behind it
    ///    keep their mode (the residual state of R-3 keeps the mode the text leaves behind, 9.3.1).
    ///    Refused: a text, whose shows would get different modes (they differ now, and the switch
    ///    keeps the difference), and a text, which adds to the clipping path (as every change of
    ///    its appearance).
    ///  Refused as unchanged, when every object paints so already and has the properties already.
    static PDFContentCommandPointer createSetAppearance(std::vector<PDFContentNodeReference> nodes, std::map<PDFContentStateProperty, PDFContentStateValue> properties, PDFContentPaintSwitches switches);

    /// Sets the alphas and the blend mode (an ExtGState with exactly these keys, never /SMask).
    /// A Group or a MarkedContent gives the change to its leaves inside of the one command.
    static PDFContentCommandPointer createSetTransparency(std::vector<PDFContentNodeReference> nodes, std::optional<PDFReal> alphaStroking, std::optional<PDFReal> alphaFilling, std::optional<QByteArray> blendMode);

    /// Wraps nodes of one parent into a new Group q ... Q (state runs between them stay in place).
    /// Refused for a node, which sets a clipping path for content behind it, which stays outside
    /// of the group (q ... Q would end the clip for that content).
    static PDFContentCommandPointer createGroup(std::vector<PDFContentNodeReference> nodes);

    /// Removes a Group and moves its children out by R-2 (refused for a group with a clip)
    static PDFContentCommandPointer createUngroup(PDFContentNodeReference group);

    /// Removes every node of a page
    static PDFContentCommandPointer createClearPage(PDFContentContainerKey page);

    /// Creates a command from an operation of a script. A replay reads and executes one
    /// operation after the other: fromJson, PDFContentEditSession::execute, then
    /// PDFContentEditSession::setScriptName for the "as" of the operation with the first added
    /// node of getChange(). So the identifiers and the temporary names of an operation are
    /// resolved against the model the earlier operations left (PDFContentJson::readNodeId).
    /// \param object The operation ("type" and its fields)
    /// \param session The session the identifiers of the operation belong to
    /// \param path The path of the operation in the script for the errors ("operations.items[3]")
    /// \param errors Translated errors with their path ("operations.items[3].nodeId: ...")
    /// \returns nullptr with at least one error, when the operation cannot be read
    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors);

    /// Creator of the commands of one JSON type
    using Creator = PDFContentCommandPointer (*)(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors);

    /// Registers the creator of a JSON type (static registration of a command file; before any
    /// thread uses the factory). The registry is a function-local static of the factory, so a
    /// static registration of a command file works in any order of the initialization.
    /// \returns false for a type, which is registered already
    static bool registerType(const char* type, Creator creator);

    /// The registered JSON types, sorted
    static std::vector<QByteArray> getTypes();
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_H
