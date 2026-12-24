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

#ifndef PDFAPPEDITCONTENTTOOLS_NODES_H
#define PDFAPPEDITCONTENTTOOLS_NODES_H

#include "pdfappeditcontenttools.h"
#include "pdfappglobal.h"
#include "pdfcontentnode.h"

#include <QCoreApplication>
#include <QPointF>
#include <QTransform>

#include <optional>
#include <set>
#include <vector>

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P31 (the editing of the nodes of a path). Plan: zadani_gui.md 4.16 (the row
// "editing of the nodes"), the frames -path-nodes, -clip-edit; the core: pdfcontentcommands_shapes.h (EditPath: the
// path in the space of the node). The tool is a mode (PDFAppEditContentToolIds::NODES): the editor of a Path node
// (PDFAppEditContentToolEntry::isEditorOf - a double click, Enter) and the target of the action Edit Clipping Path;
// its handles are painted by its paint (the preview of the tool), no scene item. Its cards by getCardIds: a path -
// Selection, Node, Fill and stroke, Position and size; a clipping path - Selection, Node, Clipping, Position and
// size. The card Node reaches the tool by PDFAppEditContentToolController::getActiveTool (dynamic_cast).

/// The nodes of a path as the tool edits them: subpaths of nodes, each node with its point and its two control
/// points (equal to the point for a corner). A plain value; the points are of one space (the tool keeps them in the
/// space of the page).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentNodePath
{
public:
    class Node
    {
    public:
        QPointF point;
        QPointF in;     ///< The control point of the segment into the node
        QPointF out;    ///< The control point of the segment out of the node

        /// A node with a control point, which is not the point itself
        bool isSmooth() const { return in != point || out != point; }

        bool operator==(const Node&) const = default;
    };

    class Subpath
    {
    public:
        std::vector<Node> nodes;
        bool isClosed = false;

        bool operator==(const Subpath&) const = default;
    };

    /// The same nodes (the points compared as QPointF does: up to the rounding of a matrix) and the same closing
    bool operator==(const PDFAppEditContentNodePath&) const = default;

    /// The nodes of a path: m begins a subpath, l a corner node, c sets the outgoing control point of the node before
    /// and the node with its incoming one, h closes the subpath - a last node at the point of the first one is merged
    /// with it (an ellipse has four nodes, not five). A segment after h without m begins a subpath at the first point
    /// of the closed one (ISO 32000-2, 8.5.2.1). One pass over the segments.
    static PDFAppEditContentNodePath fromPath(const PDFContentPath& path);

    /// The path of the nodes: l between two corners, c otherwise; a closed subpath gets its closing curve when one of
    /// the two nodes has a control point, then h
    PDFContentPath toPath() const;

    PDFAppEditContentNodePath transformed(const QTransform& matrix) const;

    /// The nodes counted over all subpaths
    size_t getNodeCount() const;
    const Node* getNode(size_t index) const;

    /// The subpath of a node closes; false for an index out of the path
    bool isClosed(size_t index) const;

    /// Moves a node with its control points
    void moveNode(size_t index, const QPointF& point);

    /// Sets a control point of a node (\p isOut: the outgoing one); \p isMirrored: the other control point goes to the
    /// mirror of it (a smooth node stays smooth; Alt breaks it)
    void setControlPoint(size_t index, bool isOut, const QPointF& point, bool isMirrored);

    /// A corner: both control points at the point
    void setCorner(size_t index);

    /// A smooth node: the control points along the chord of its neighbors, a sixth of it on each side (the rule of
    /// the Catmull-Rom spline of the freehand curve); a node without two neighbors along its one segment
    void setSmooth(size_t index);

    /// A new node in the middle of the segment, which begins at the node (de Casteljau at \p t of a curve; the point
    /// of a line); false, when no segment begins there (the last node of an open subpath)
    bool insertNode(size_t index, qreal t = 0.5);

    /// Removes a node; false, when its subpath would keep less than two nodes
    bool removeNode(size_t index);

    /// Closes or opens the subpath of the node; false for an index out of the path
    bool setClosed(size_t index, bool isClosed);

    /// The segment nearest to a point (sampled in 32 steps per segment), within \p tolerance: the node it begins at and
    /// its parameter; no value, when none is near
    std::optional<std::pair<size_t, qreal>> findSegment(const QPointF& point, qreal tolerance) const;

    std::vector<Subpath> subpaths;

private:
    /// The subpath and the node of a global index; false for an index out of the path
    bool locate(size_t index, size_t* subpath, size_t* node) const;
    Node* getMutableNode(size_t index);
};

/// The tool of the nodes (the head of this file).
///
/// Work per event (zadani_overeni.md 6.2, a path of up to 100 000 segments): a move of the pointer, a hit test and a
/// paint are linear in the nodes - one pass over the subpaths; a node of an index is found by an index of the first
/// node of each subpath, built once per version of the path (loadTarget), in O(log subpaths).
///
/// Keys (zadani_gui.md 4.20; the plan names none for the nodes): Delete and Backspace remove the selected nodes - the
/// application command edit.delete is answered by the tool (Disabled while no selected node can go, so the object is
/// never deleted from inside of the mode); Tab / Shift+Tab select the next / the previous node, Tab after the last node
/// and Shift+Tab before the first one leave the canvas to the next / the previous widget (hasOwnTabWalk: the mode and
/// the selection stay), Tab during a drag does nothing; the arrows move the selected nodes by 1 pt (Shift: 10 pt) in
/// the directions of the screen, the steps of one key merged as the steps of the fields of the card Node. The mode
/// ends (Select from the event loop) when its path is removed, or when the selection is anything else than the path
/// or an object above it (another object chosen, Select All).
///
/// A drag (of a node or of a control point) lives over the structure of the nodes at its press: every change of the
/// structure - a removal (Delete during the drag), an insertion, a reload after an undo, a redo or another command -
/// ends it first by endDrag (the nodes of the document, no command), so a later move or release never writes the
/// nodes of an older structure back.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentNodeTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentNodeTool)

public:
    explicit PDFAppEditContentNodeTool(PDFAppEditContentContext* context);
    virtual ~PDFAppEditContentNodeTool() override;

    /// The field of the arrows for getMergeKey (the fields of the card Node are 1 and 2)
    static constexpr int FIELD_ARROWS = 3;

    virtual void activate(const PDFAppEditContentToolRequest& request) override;
    virtual void deactivate() override;
    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual bool keyPress(QKeyEvent* event) override;
    virtual bool cancel() override;
    virtual bool isDragActive() const override;
    virtual QString getStatusText() const override;
    virtual QString getModeLabel() const override;
    virtual QString getModeIconName() const override;
    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override;
    virtual QCursor getCursor(const QPointF& scenePoint) const override;
    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override;
    virtual QRectF getPreviewRectangle(qreal pixelSize) const override;
    virtual void modelChanged(const PDFContentChange& change) override;
    virtual void selectionChanged() override;
    virtual PDFAppToolCommandState getApplicationCommandState(const QString& commandId) const override;
    virtual void handleApplicationCommand(const QString& commandId) override;
    virtual bool hasOwnTabWalk() const override;
    virtual std::vector<PDFAppToolKey> getPageKeys() const override;

    /// The edited path node (not valid: none)
    const PDFContentNodeReference& getTarget() const { return m_target; }

    /// The edited path is a clipping path (W n)
    bool isClippingPath() const { return m_isClippingPath; }

    /// The nodes in the space of the page
    const PDFAppEditContentNodePath& getNodePath() const { return m_nodePath; }

    /// The selected nodes (indices of getNodePath) and the one the card shows (the last selected; -1 = none)
    const std::set<size_t>& getSelectedNodes() const { return m_selectedNodes; }
    int getCurrentNode() const { return m_currentNode; }
    void setSelectedNodes(const std::set<size_t>& nodes, int currentNode);

    // ---- the changes of the card Node and of the keys: each one EditPath (the keys of merging: the fields) ----

    /// Moves the current node to a point of the page
    void moveCurrentNode(const QPointF& pagePoint, quint64 mergeKey);
    void setCurrentNodeSmooth(bool isSmooth);
    void addNodeAfterCurrent();
    void removeSelectedNodes();
    void setCurrentSubpathClosed(bool isClosed);

    /// Moves the selected nodes by a vector of the page (the arrows)
    void moveSelectedNodes(const QPointF& delta, quint64 mergeKey);

    /// The next (\p isForward) or the previous node of the path becomes the one selected node (Tab / Shift+Tab; without
    /// a current node the first / the last one). \returns false and changes nothing after the last node (\p isForward)
    /// or before the first one: the walk leaves the nodes there (the focus goes on, no wrap - no trap of the keyboard)
    bool selectNextNode(bool isForward);

    /// A selected node can be removed: its subpath has more than two nodes (Remove node, Delete)
    bool canRemoveSelectedNodes() const;

    /// The key of merging of a field of the card Node for a node (never 0)
    static quint64 getMergeKey(int field, size_t node);

private:
    /// Reads the path of the target into the nodes (the page space) and builds the index of its nodes; false, when it
    /// is gone
    bool loadTarget();

    /// The index of the nodes: the global index of the first node of each subpath of m_nodePath
    void rebuildIndex();

    /// The subpath and the node of a global index by the index (binary search); false out of the path
    bool locateNode(size_t index, size_t* subpath, size_t* node) const;

    /// A node of \p path, which has the subpaths of m_nodePath (the index holds for it); nullptr out of the path
    const PDFAppEditContentNodePath::Node* getIndexedNode(const PDFAppEditContentNodePath& path, size_t index) const;
    PDFAppEditContentNodePath::Node* getIndexedNode(PDFAppEditContentNodePath& path, size_t index) const;

    /// EditPath of the nodes (mapped into the space of the node); false, when it is refused or the tool is gone
    bool executeEdit(const PDFAppEditContentNodePath& nodePath, quint64 mergeKey);

    /// Ends a drag in progress without a command: the nodes go back to those of the press (the nodes of the document),
    /// the state of the drag is cleared, the snap ends. The one function every change of the structure of the nodes
    /// calls first (the edits of the tool, loadTarget), and Esc and the release of a drag
    void endDrag();

    /// The node or the control point at a point of the page (control points of the current node only)
    enum class HitKind
    {
        None,
        Node,
        ControlIn,
        ControlOut
    };
    HitKind hitTest(const QPointF& scenePoint, size_t* node) const;

    PDFContentNodeReference m_target;
    bool m_isClippingPath = false;
    bool m_isRectangle = false;                     ///< The path of the target is a rectangle (the subtitle of a clipping path)
    PDFAppEditContentNodePath m_nodePath;           ///< Of the page
    std::vector<size_t> m_subpathStarts;            ///< The index of the nodes (rebuildIndex)
    size_t m_nodeCount = 0;                         ///< The nodes of m_nodePath
    QTransform m_pageToNode;                        ///< The page to the space of the node
    std::set<size_t> m_selectedNodes;
    int m_currentNode = -1;

    HitKind m_dragKind = HitKind::None;
    size_t m_dragNode = 0;
    bool m_isPressed = false;
    bool m_isDragged = false;
    bool m_isExecuting = false;
    QPointF m_pressPoint;
    QPointF m_currentPoint;
    Qt::KeyboardModifiers m_modifiers = Qt::NoModifier;
    PDFAppEditContentNodePath m_dragStart;          ///< The nodes at the press of a drag
};

/// The entries of this file for the registry: the tool of the nodes
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentNodeTools
{
public:
    PDFAppEditContentNodeTools() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_NODES_H
