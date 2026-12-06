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

#ifndef PDFAPPEDITCONTENTTOOLS_SHADING_H
#define PDFAPPEDITCONTENTTOOLS_SHADING_H

#include "pdfappeditcontenttools.h"
#include "pdfappglobal.h"
#include "pdfcontentcolor.h"
#include "pdfcontentnode.h"
#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfshadingwriter.h"

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QCursor>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QTransform>

#include <optional>
#include <vector>

class QKeyEvent;
class QMouseEvent;
class QPainter;

namespace pdf
{

class PDFAppEditContentContext;
class PDFContentEditSession;

// Edit Content, the GUI of the shadings (zadani_gui.md 4.16, 4.19; the frame -shading; pdfshadingwriter.h, contract
// 10, and the command EditShading of pdfcontentcommands_groups.h). This file: the shading of an object as the card
// Shading and the tool Shading read it (PDFAppEditContentShadingTarget), the changes of a model the two make
// (PDFAppEditContentShadingModels) and the tool Shading.
//
// The handles of a shading (the frame -shading; the owner's decision of 2026-12-05): shown on a plain selection of ONE
// object with an axial or a radial shading - a Shading node (the operator sh), or a Path or a TextObject whose fill
// (else stroke) is a shading pattern - while the tool Select is active; there is no mode to enter. The engine is the
// class PDFAppEditContentShadingTool, which the tool Select owns and drives (PDFAppEditContentSelectTool::
// getShadingHandles; it is never registered nor active - this file registers nothing: FX26's request 4 took its empty
// registerParts and the unused ids of a tool and an action of the shading away). The handles (the coordinator's item 4 of "Frames against the plan"): the first and the last stop ARE
// the end points of the axis (the centers of the two circles of a radial shading), every stop between them lies on the
// axis at its offset, a radial shading adds one handle per circle on its radius (the center plus (r, 0) in the space
// of the shading). No label at a stop. The handles are in the space of the shading (PDFShadingWriter::
// getShadingToContainerMatrix: the pattern space, or the user space of sh) mapped to the page by the matrix of the
// container (PDFAppEditContentGeometryHelper::getContainerToPageMatrix). A drag moves one handle (an end point snaps as
// a point; a stop between keeps its order: it stays between its neighbors) and is ONE EditShading command at the
// release; Esc during a drag puts the handle back. The keyboard (zadani_gui.md 4.23, as the nodes of a path): Tab /
// Shift+Tab walks the handles, the arrows move the focused one by 1 pt (Shift: 10 pt) - one EditShading per key, the
// keys of one handle merged into one step of Undo -, Esc takes the focus from the handle; Tab after the last handle
// (Shift+Tab before the first one) goes on to the next (the previous) object of the page (decision 6 of the last
// fixes of stage E4, zadani_gui.md 4.20). A press hits the handles of the frame of the selection first, then these
// handles, then the object; a handle on a handle of the frame or on another handle is shown displaced, a radius
// handle of the radius 0 is not shown (getHandles; decision 8 of the last fixes). The status text of the frame
// while the handles are shown. The handles go with the selection (another object, an object without an editable
// shading, the selection cleared by a change of the container).

/// The shading of one object as the card Shading and the tool Shading edit it: read at the moment of use, never kept
/// over a change of the model. A plain value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentShadingTarget
{
public:
    PDFContentNodeReference node;           ///< The object: a Shading node, or a Path / TextObject with a shading pattern
    bool isStroking = false;                ///< The shading of the stroke (the fill has none); false for a Shading node
    PDFContentShadingModel model;           ///< The model read (PDFShadingWriter::read); shadingType 0: none
    std::optional<QTransform> shadingToPage;    ///< The space of the shading to the default space of the page
    RenderingIntent intent = RenderingIntent::RelativeColorimetric;    ///< The rendering intent of the object

    /// The object has a shading, whose type is known
    bool isValid() const { return node.isValid() && model.shadingType != 0; }

    /// The shading is axial or radial and can be edited (EditShading takes it)
    bool isEditable() const { return isValid() && model.isEditable && (model.isAxial() || model.isRadial()); }

    /// The handles can be shown: editable and the matrix to the page is known
    bool hasHandles() const { return isEditable() && shadingToPage.has_value(); }

    /// The shading of a node: of a Shading node its /Shading resource; of a Path or a TextObject the shading of its
    /// fill pattern, else of its stroke pattern. Not valid for a node without a shading or one, which is not loaded.
    static PDFAppEditContentShadingTarget read(const PDFAppEditContentContext* context, const PDFContentNodeReference& node);

    /// The shading of the selection the user may change, when it is ONE object with a shading; not valid otherwise
    static PDFAppEditContentShadingTarget readSelection(const PDFAppEditContentContext* context);

    /// The shading object (a dictionary or a stream of a mesh) of a node with the paint it came from; a null object
    /// for a node without one
    static PDFObject getShadingObject(const PDFContentEditSession* session, const PDFContentNodeReference& node, bool* isStroking);

    /// Executes ONE EditShading of the target with a new model (an equal model is no command).
    /// \param mergeKey 0: one step of Undo; else merged with the EditShading before it of the same object and key
    ///        (PDFContentGroupCommands::createEditShading): one key per gesture of the keyboard (the arrows of one
    ///        handle, getMergeKey) and per continuous change of one field of a stop; a drag is one command anyway
    /// \returns true, when the command was applied; the slots of the session run inside (the caller guards itself)
    static bool execute(PDFAppEditContentContext* context, const PDFAppEditContentShadingTarget& target, const PDFContentShadingModel& model, quint64 mergeKey = 0);
};

/// The changes of a model the card and the tool make (pure functions of plain values, without a session unless a
/// parameter says so). The geometry is in the space of the shading.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentShadingModels
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentShadingModels)

public:
    PDFAppEditContentShadingModels() = delete;

    /// The point of a stop on the axis: start + offset x (end - start) (axial: the axis; radial: the line of the two
    /// centers)
    static QPointF getStopPoint(const PDFContentShadingModel& model, size_t stop);

    /// The handle of the radius of a radial shading: the center of its circle plus (r, 0)
    static QPointF getRadiusPoint(const PDFContentShadingModel& model, bool isEnd);

    /// The offset of a point projected onto the axis (0 at the start, 1 at the end; not clamped); 0 for an axis of
    /// the length 0
    static PDFReal getAxisOffset(const PDFContentShadingModel& model, const QPointF& point);

    /// The model of another type (the combo Type): axial -> radial: both centers at the start, r0 = 0, r1 = the length
    /// of the axis (the circle reaches the end point); radial -> axial: from the center of the end circle to that
    /// center plus (max(r0, r1), 0) (plus (1, 0), when both radii are 0). The stops and the extend stay.
    static PDFContentShadingModel withType(const PDFContentShadingModel& model, int shadingType);

    /// A stop added in the middle of the widest gap between two neighbors (the first one of equal gaps): its color is
    /// the color of the piece there (C0 + 0.5^N (C1 - C0)), its exponent the exponent of the piece. No value at
    /// PDFShadingWriter::MAXIMUM_STOPS stops.
    static std::optional<PDFContentShadingModel> withStopAdded(const PDFContentShadingModel& model);

    /// The stop removed; the new first stop gets the offset 0, the new last one the offset 1. No value, when only two
    /// stops are left (a shading needs two) or the index is out of the stops.
    static std::optional<PDFContentShadingModel> withStopRemoved(const PDFContentShadingModel& model, size_t stop);

    /// The stops converted into another space (PDFContentColorConverter::convert with the intent of the object; the
    /// command of a change of the combo Color space). No value with \p errorText, when a color cannot be converted.
    static std::optional<PDFContentShadingModel> withSpace(const PDFContentEditSession* session, const PDFContentShadingModel& model,
                                                           const PDFContentColorSpace& space, RenderingIntent intent, QString* errorText);

    /// The color of a stop as the screen shows it (PDFContentColorSpaces::getDisplayColor)
    static QColor getDisplayColor(const PDFContentEditSession* session, const PDFContentShadingModel& model, size_t stop, RenderingIntent intent);

    /// The components of a stop as the card shows them: two decimals joined by " · " ("0.23 · 0.51 · 0.96")
    static QString getComponentsText(const PDFContentShadingStop& stop);

    /// The picture of a shading for a swatch (the swatch of a pattern fill of the card Fill and stroke): an axial
    /// shading from the left to the right, a radial one from the center to the edge; the colors of the stops with
    /// the exponents of the pieces. A null pixmap for a model, which is not editable.
    static QPixmap createSwatch(const PDFContentEditSession* session, const PDFContentShadingModel& model, RenderingIntent intent, const QSize& size, qreal devicePixelRatio);

    /// The rendering intent of a name (RelativeColorimetric for an unknown one)
    static RenderingIntent getIntent(const QByteArray& name);

    /// The rendering intent an object is drawn with (PDFAppEditContentColorCards::getNodeIntent)
    static RenderingIntent getNodeIntent(const PDFContentNode& node);

    /// The same models (the points and the numbers exactly, the spaces by PDFContentColorSpace::isEqual)
    static bool isEqual(const PDFContentShadingModel& left, const PDFContentShadingModel& right);
};

/// The tool Shading (the head of this file)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentShadingTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentShadingTool)

public:
    explicit PDFAppEditContentShadingTool(PDFAppEditContentContext* context);
    virtual ~PDFAppEditContentShadingTool() override;

    /// A handle of the canvas
    class Handle
    {
    public:
        enum class Kind
        {
            Stop,           ///< A stop (the first and the last are the end points)
            StartRadius,    ///< The radius of the start circle (radial)
            EndRadius       ///< The radius of the end circle (radial)
        };

        Kind kind = Kind::Stop;
        size_t stop = 0;        ///< Kind::Stop: the index of the stop
        QPointF point;          ///< In the default space of the page (the true point of the shading)
        QPointF shownPoint;     ///< Where it is drawn and hit: the point, or the point displaced (see getHandles)
        bool isShown = true;    ///< Drawn and hit; false for a radius handle of the radius 0 (the keyboard reaches it)
    };

    virtual void activate(const PDFAppEditContentToolRequest& request) override;
    virtual void deactivate() override;
    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual bool cancel() override;
    virtual bool isDragActive() const override;
    virtual QString getStatusText() const override;
    virtual QCursor getCursor(const QPointF& scenePoint) const override;
    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override;
    virtual QRectF getPreviewRectangle(qreal pixelSize) const override;
    virtual void modelChanged(const PDFContentChange& change) override;
    virtual void selectionChanged() override;
    virtual bool keyPress(QKeyEvent* event) override;

    /// The edited shading (not valid: none)
    const PDFAppEditContentShadingTarget& getTarget() const { return m_target; }

    /// The model shown now (during a drag: the dragged one)
    const PDFContentShadingModel& getModel() const { return m_model; }

    /// The handles of the model shown now, in the order of the hit test from the last: the stops from the first, then
    /// the radius handles (a handle later in the list lies over one before it). Decision 8 of the last fixes of stage
    /// E4 (a press hits the handles of the frame of the selection first, then these, then the object): a handle, whose
    /// point lies on a handle of the frame (PDFAppEditContentSelectionItem::getHandlePoints, within its HANDLE_REACH) or
    /// within HIT_DISTANCE of a shown handle before it in the list, is drawn and hit DISPLACEMENT_PIXELS further along
    /// its axis toward the inside (a stop toward the middle of the axis - along the screen direction of -y of the
    /// space of the shading, when the axis has no length -, a radius handle toward its center), again by the same step
    /// while the place is taken (at most MAXIMUM_DISPLACEMENTS steps); a thin line leads to its true point. A radius
    /// handle of the radius 0 is not shown (isShown false). A drag moves the true point by the move of the pointer.
    std::vector<Handle> getHandles() const;

    static constexpr qreal DISPLACEMENT_PIXELS = 16.0;  ///< The step of a displaced handle (pixels of the screen)
    static constexpr int MAXIMUM_DISPLACEMENTS = 4;     ///< The steps of one handle at most

    /// The shown handle at a point of the page (the topmost one, by its shownPoint); no value over nothing
    std::optional<Handle> getHandleAt(const QPointF& scenePoint) const { return hitTest(scenePoint); }

    /// The handle the keyboard moves (an index of getHandles); no value: none. Tab / Shift+Tab walks the handles
    /// (keyPress, focusNextHandle), the arrows move the focused one by 1 pt (Shift: 10 pt) in the directions of the
    /// screen - one EditShading per key, the keys of one handle merged into one step of Undo (getMergeKey); Esc takes
    /// the focus away (cancel). Drawn with a ring.
    std::optional<size_t> getFocusedHandle() const { return m_focusedHandle; }

    /// The next (previous) handle gets the focus; false past the last (before the first) one - no wrap, the walk
    /// leaves the handles and goes on with the objects of the page (the Tab walk of the view)
    bool focusNextHandle(bool isForward);

    /// Moves the focused handle by a vector of the page without snapping (a stop between stays between its
    /// neighbors, as at a drag): ONE EditShading with the merge key of the handle. \returns false without a focused
    /// handle or during a drag. The slots of the session run inside: the caller checks that it is alive.
    bool moveFocusedHandle(const QPointF& pageDelta);

    /// The merge key of the moves of a handle by the keyboard (PDFAppEditContentShadingTarget::execute)
    static quint64 getMergeKey(size_t handle);

private:
    /// Reads the target again (the node of the request); ends a drag; false, when it has no handles any more
    bool loadTarget();

    /// Ends a drag without a command (the model of the document is shown again)
    void endDrag();

    /// The handle at a point of the page; no value over nothing
    std::optional<Handle> hitTest(const QPointF& scenePoint) const;

    /// The shown points of the handles (getHandles: away from the handles of the frame and from each other)
    void placeHandles(std::vector<Handle>* handles) const;

    /// The model with the true point of the dragged handle at a point of the page
    PDFContentShadingModel getDraggedModel(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers);

    PDFContentNodeReference m_node;             ///< The node of the request
    PDFAppEditContentShadingTarget m_target;    ///< Read by loadTarget
    PDFContentShadingModel m_model;             ///< Shown (the target's, or the dragged one)
    std::optional<Handle> m_dragHandle;
    std::optional<size_t> m_focusedHandle;      ///< getFocusedHandle
    bool m_isPressed = false;
    bool m_isDragged = false;
    bool m_isExecuting = false;
    QPointF m_pressPoint;
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_SHADING_H
