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

#ifndef PDFAPPEDITCONTENTTOOLS_EYEDROPPER_H
#define PDFAPPEDITCONTENTTOOLS_EYEDROPPER_H

#include "pdfappeditcontenttools.h"
#include "pdfappglobal.h"
#include "pdfcontentcommands_paths.h"

#include <QCoreApplication>
#include <QPointer>
#include <QRectF>
#include <QString>

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P34 (eyedropper, path operations). Plan: zadani_gui.md 4.16 (the row "eyedropper":
// a click takes the fill color of the object into the row its button is in, Shift + click its stroke color, Esc
// ends; command SetAppearance), 4.19 (the row Path operations of the card Arrange; command PathOperation); the
// frames -eyedropper, -path-operations; the core: pdfcontentpathoperations.h, pdfcontentcommands_paths.h. This file
// registers
//  - the mode EYEDROPPER (PDFAppEditContentToolRequest::argument: "fill" / "stroke", the row of its button of the
//    card Fill and stroke; the mode label "Eyedropper · fill color" / "stroke color"; it changes the changeable
//    selection, or the appearance of the next shape, when a creation tool was active before it);
//  - the four actions PATH_UNITE, PATH_SUBTRACT, PATH_INTERSECT, PATH_EXCLUDE: enabled for two or more selected
//    paths of one container, they execute PDFContentPathCommands::createPathOperation with the key object of the
//    selection (PDFAppEditContentSelection::getKeyNode) and the other changeable nodes.
// The row Path operations of the card Arrange (pdfappeditcontentcards_geometry.cpp, owned by this package for that
// row in this stage) shows a button per registered action; a disabled button has the reason of
// getPathOperationsDisabledReason as its tooltip. The entries are private to the .cpp; the tool is declared here for
// the tests and for the card Fill and stroke (P31: the pressed eyedropper of its row, the next shape).

/// The entries of this file for the registry: the eyedropper and the actions of the path operations
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentEyedropperTools
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentEyedropperTools)

public:
    PDFAppEditContentEyedropperTools() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The action is one of the four path operations (PDFAppEditContentActionIds::PATH_*)
    static bool isPathOperation(const QString& actionId);

    /// Why the path operations cannot run now - the tooltip of their disabled buttons (a text without a frame: one
    /// sentence what, one what to do); empty, when they can. They need the editing allowed and two or more objects of
    /// the changeable selection (PDFAppEditContentContext::getChangeableSelection), at most
    /// PDFContentPathOperations::MAXIMUM_OPERANDS, each a Path, which paints (a fill, a stroke or both) and does not
    /// clip. Cost: the changeable selection, a lookup of each node.
    static QString getPathOperationsDisabledReason(const PDFAppEditContentContext* context);

    /// The eyedropper is the active tool and takes the color for the appearance of the next shape (a creation tool
    /// was active before it): the card Fill and stroke shows the next shape then
    static bool isNextShapeTarget(const PDFAppEditContentContext* context);

    /// The row of the active eyedropper: "fill" / "stroke"; empty, when the eyedropper is not the active tool (the
    /// card Fill and stroke shows the eyedropper button of that row pressed)
    static QString getActiveRow(const PDFAppEditContentContext* context);
};

/// The mode eyedropper (PDFAppEditContentToolIds::EYEDROPPER; zadani_gui.md 4.16, the frame -eyedropper). Started by
/// the eyedropper button of a row of the card Fill and stroke (activateTool with the argument "fill" or "stroke").
///  - The object under the pointer has the hover outline (1 px bg/accent) and the pointer label "Fill · <color>"
///    (bg/accent, icon/on-accent, Medium 10, padding 2 / 5, radius 4; 6 px right of the outline, its top 2 px above
///    it). The label names the part of the object, whose color a click takes: the fill in the row Fill, the stroke in
///    the row Stroke; Shift takes the other one (the stroke variant mirrors the fill one: coordinator, item 13).
///  - A click takes that color into the row of the button: SetAppearance of the changeable selection (the color and
///    the painting of the row switched on), or - when a creation tool was active before the eyedropper - the options
///    NEXT_SHAPE_FILL_COLOR / NEXT_SHAPE_STROKE_COLOR (a device color as it is, another one as its display color in
///    DeviceRGB) and NEXT_SHAPE_FILL / NEXT_SHAPE_STROKE on. The eyedropper stays active for the next click.
///  - A pattern (also a shading pattern), a shading, an object without a color (an image, a form) and a part, which
///    the object does not paint, give nothing: the label says so, a click shows a notice (decision by zadani_gui.md
///    4.16: the eyedropper takes "the color" by SetAppearance; a pattern is set by SetPatternFill of stage E4).
///  - Esc returns to the creation tool it came from, else to Select (the controller).
///
/// Threads and ownership: a tool of the controller, GUI thread. It follows the tool before it by a small QObject, a
/// child of the controller (it lives as long as the controller; the tool holds it by QPointer).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentEyedropperTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentEyedropperTool)

public:
    /// The arguments of the request (the row of the button)
    static constexpr const char* ROW_FILL = "fill";
    static constexpr const char* ROW_STROKE = "stroke";

    /// The notice of a click, which takes nothing (PDFAppEditContentNoticeRequest::id)
    static constexpr const char* NOTICE_ID = "eyedropper";

    explicit PDFAppEditContentEyedropperTool(PDFAppEditContentContext* context);
    virtual ~PDFAppEditContentEyedropperTool() override;

    virtual void activate(const PDFAppEditContentToolRequest& request) override;
    virtual void deactivate() override;
    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void modifiersChanged(Qt::KeyboardModifiers modifiers) override;
    virtual bool cancel() override;
    virtual QString getStatusText() const override;
    virtual QString getModeLabel() const override;
    virtual QString getModeIconName() const override;
    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override;
    virtual QCursor getCursor(const QPointF& scenePoint) const override;
    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override;
    virtual QRectF getPreviewRectangle(qreal pixelSize) const override;
    virtual void modelChanged(const PDFContentChange& change) override;

    /// The row of the button the eyedropper was started from: the stroke (else the fill)
    bool isStrokeRow() const { return m_isStrokeRow; }

    /// A creation tool was active before the eyedropper: the color goes to the next shape
    bool isNextShapeTarget() const { return m_isNextShapeTarget; }

    /// The object under the pointer (not valid = none), its box in the default space of the page, the pointer label
    const PDFContentNodeReference& getHoverNode() const { return m_hoverNode; }
    const QRectF& getHoverBox() const { return m_hoverBox; }
    const QString& getPointerLabel() const { return m_pointerLabel; }

    /// The tools, which create a shape (the nine shapes of the menu Shape, Pen, Freehand)
    static bool isCreationTool(const QString& toolId);

    /// The text of a color of the pointer label after "Fill · " (the frame -eyedropper: "PANTONE 286 C · 0.85"): a
    /// separation by its colorant and its tint, another space by its family and its components, two decimals each in
    /// the locale of the user interface; a device space (DeviceGray, DeviceRGB, DeviceCMYK) by its family and its
    /// components in percent as the card Fill and stroke shows them ("DeviceRGB · 100 / 0 / 23.1 %": one decimal, no
    /// trailing zero)
    static QString getColorText(const PDFContentEyedropper::PickedColor& color);

    /// The label of the pointer for a color taken from the part (\p isStroke) of an object; \p color no value = the
    /// object has no color
    static QString getLabel(const std::optional<PDFContentEyedropper::PickedColor>& color, bool isStroke);

private:
    /// The part of the object a click takes: the row of the button, the other one with Shift
    bool isTakingStroke(Qt::KeyboardModifiers modifiers) const;

    /// The object under the point and its label (the preview is painted again, when they changed)
    void updateHover(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers);
    void clearHover();

    /// Takes the color of the object under the point (see the class)
    void pick(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers);

    /// Shows the notice of a click, which takes nothing
    void showNotice(const QString& text);

    QPointer<QObject> m_tracker;            ///< The follower of the tools before the eyedropper (a child of the controller)
    bool m_isStrokeRow = false;
    bool m_isNextShapeTarget = false;
    QString m_returnToolId;                 ///< The creation tool Esc returns to; empty = Select
    PDFContentNodeReference m_hoverNode;
    QRectF m_hoverBox;
    QString m_pointerLabel;
    QPointF m_hoverPoint;
    bool m_hasHoverPoint = false;
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_EYEDROPPER_H
