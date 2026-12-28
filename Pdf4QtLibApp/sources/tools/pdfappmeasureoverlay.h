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

#ifndef PDFAPPMEASUREOVERLAY_H
#define PDFAPPMEASUREOVERLAY_H

#include "pdfappglobal.h"
#include "pdfapptooldragsource.h"
#include "pdfapptoolkeys.h"

#include "pdfdocumentdrawinterface.h"
#include "pdfmeasure.h"
#include "pdfmeasurewriter.h"
#include "pdfobject.h"
#include "pdfsnapper.h"

#include <QColor>
#include <QCoreApplication>
#include <QCursor>
#include <QFont>
#include <QPointer>
#include <QWidget>

#include <optional>
#include <vector>

namespace pdf
{

class PDFAppCanvasDrawToken;
class PDFAppCanvasInputToken;
class PDFAppToolCallout;
class PDFDocument;
class PDFDrawWidgetProxy;
class PDFWidget;

/// What a drawing on the page measures (the 8 kinds of the toolbar 471:6294 and the calibration of the menu
/// Scale, 471:7363)
enum class PDFAppMeasureDrawKind
{
    Horizontal,         ///< Two points, measured horizontally (by /Rotate, inside a viewport by its /BBox - R7-12 a)
    Vertical,           ///< Two points, measured vertically
    Linear,             ///< Distance between two points
    Perimeter,          ///< The corners, finished on the first point or by Enter
    RectanglePerimeter, ///< Two opposite corners
    Area,               ///< The corners, finished on the first point or by Enter
    RectangleArea,      ///< Two opposite corners
    Angle,              ///< Three points, the second one is the vertex
    Calibrate           ///< Two points of a known distance (Calibrate Scale…)
};

/// Texts and values of the measurements of the GUI (the numbers by PDFAppLocale, O17; the computations of the
/// core: PDFMeasureGeometry, PDFDocumentToolMeasure::getEffectiveScale)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMeasureText
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppMeasureText)

public:
    PDFAppMeasureText() = delete;

    /// The kind of the core of a drawing kind (Calibrate is a distance)
    static PDFMeasureKind getKind(PDFAppMeasureDrawKind drawKind);

    /// The id of the panel-only parameter "kind" of a drawing kind (PDFDocumentToolMeasure::DRAW_*), empty for Calibrate
    static QString getDrawKindId(PDFAppMeasureDrawKind drawKind);

    /// The drawing kind of an id, Linear for an unknown one
    static PDFAppMeasureDrawKind getDrawKind(const QString& id);

    /// Title of a drawing kind ("Linear"), its icon ("measure-line") and the status text of its next point
    static QString getDrawKindTitle(PDFAppMeasureDrawKind drawKind);
    static QString getDrawKindIconName(PDFAppMeasureDrawKind drawKind);

    /// Icon of a kind of the core (the rows of the existing annotations)
    static QString getKindIconName(PDFMeasureKind kind);

    /// A shown value with 2 places in the locale of the user interface ("11.20")
    static QString formatValue(PDFReal value);

    /// A number in the locale of the user interface: at most \p decimals places, the trailing zeros removed
    static QString formatTrimmed(PDFReal value, int decimals);

    /// A number of a scale in the locale of the user interface: at most 4 places, the trailing zeros removed
    static QString formatScaleNumber(PDFReal value);

    /// "1 mm = 50 mm" and "1:50" in the locale of the user interface; empty for an invalid scale
    static QString formatRatio(const PDFMeasureScale& scale);
    static QString formatProportion(const PDFMeasureScale& scale);

    /// The effective /UserUnit of a page of the document (1 for no page)
    static PDFReal getUserUnit(const PDFDocument* document, PDFInteger pageIndex);

    /// The value of a measurement in the unit of its quantity: \p scale, unless a viewport of the page gives one
    /// (12.9.2; \p effectiveScale and \p viewportName say which)
    static PDFReal getValue(const PDFDocument* document, PDFInteger pageIndex, PDFMeasureKind kind, const std::vector<QPointF>& points, const PDFMeasureScale& scale,
                            const PDFMeasureDisplayUnits& units, PDFMeasureScale* effectiveScale, QString* viewportName);

    /// The shown text of a measurement ("A = 31.95 sq. m"), as getValue
    static QString getText(const PDFDocument* document, PDFInteger pageIndex, PDFMeasureKind kind, const std::vector<QPointF>& points, const PDFMeasureScale& scale,
                           const PDFMeasureDisplayUnits& units, PDFMeasureScale* effectiveScale);

    /// The unit of the quantity of a kind
    static PDFMeasureUnit getUnit(PDFMeasureKind kind, const PDFMeasureDisplayUnits& units);
};

/// A measurement drawn by the overlay (a temporary one; an existing annotation is drawn by the view, the
/// overlay draws only its selection)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMeasureShape
{
public:
    PDFInteger pageIndex = -1;
    PDFMeasureKind kind = PDFMeasureKind::Distance;
    std::vector<QPointF> points;    ///< Normalized points in the space of the page
    std::vector<QLineF> leaderLines;    ///< Leader lines in the space of the page
    QString text;                   ///< The label
    bool isSelected = false;        ///< The row of the list is selected (FM-28): the shape is outlined
    bool isAnnotation = false;      ///< An annotation of the document: only its selection is drawn
};

/// A measurement, which a click on the page selects, when nothing is drawn (owner 2026-12-24): a temporary one (its
/// id) or a measurement annotation
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMeasureTarget
{
public:
    PDFInteger pageIndex = -1;
    PDFMeasureKind kind = PDFMeasureKind::Distance;
    std::vector<QPointF> points;    ///< Normalized points in the space of the page
    quint64 id = 0;                 ///< A temporary measurement, 0 = an annotation
    PDFObjectReference annotation;
};

/// The look of the labels on the canvas (the panel Labels 471:5490)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMeasureLabelStyle
{
public:
    QFont font;                                     ///< The font with its size in points and its style
    QColor textColor = Qt::black;                   ///< Text and lines, with the opacity
    QColor backgroundColor = QColor(0, 0, 0, 26);   ///< Background of the labels and areas, with the opacity
};

/// The drawing of Measure on the pages of the document tab (plan of step 7 of phase 2, 4.8; 471:5731, 471:6681,
/// 471:7363, 473:91785): IDocumentDrawInterface + IDrawWidgetInputInterface after the pattern of
/// PDFAppToolRedactOverlay (the drag source of the shell: Esc cancels the points of a drawing; the order of Esc of
/// PDFAppToolGUIMeasure - drawing → mode → selection → tool), the snapping of PDFSnapper (the corners and edges of
/// the drawing, the annotations, the first point of a shape), the big cross (C), the right button starts again.
/// Horizontal / vertical by /Rotate of the page, inside a viewport by the corners of its /BBox (R7-12 (a)). Each
/// measurement lies on the page of its first point; the measurements may lie on different pages (FM-9 cancelled).
/// Every point lies on the MediaBox of its page (a click beyond the edge of the page is placed on the edge; review
/// RS7CCORE L4 - the annotation of a measurement is never outside of its page, as MCP refuses it).
///
/// The frames (review RS7CFIGMA L1 - L4): the callout of the empty state over the canvas (471:5490, setCallout; it
/// goes with the first point), only the snapped point is marked while drawing (471:5731: a square of 10 at the
/// snapped point, the first corner of a shape as its close target - a ring of 14), the label of a horizontal line
/// beside it (471:6681: above, the label of the line being drawn below - 471:5731, 471:7363) and of a vertical one
/// at its right, the live label of a shape above its first edge (471:6681 "Click the first point to close · A = …",
/// the text names Enter too).
///
/// Closing a shape (Perimeter, Area; owner 2026-12-24): once its corners make a shape (canCloseShape), the cursor
/// within CLOSE_DISTANCE of the first corner snaps to it before every other snap point - the ring is filled and a
/// click closes the shape by exactly the first corner; Enter closes it wherever the cursor is.
///
/// Ownership: the widget is an empty child of the canvas area (no area of its own, transparent for the mouse),
/// retired with the tool (step A, PDFDeferredDeletion). It holds the PDFWidget and its proxy by QPointer; its draw
/// and input interfaces are tokens (PDFAppCanvasDrawToken, PDFAppCanvasInputToken, children), so retire takes them
/// off the canvas at once, the destructor otherwise. The callout is a child of the canvas area too (transparent for
/// the mouse) owned logically by the overlay (setOwner: it is retired with it), held by QPointer and deleted by the
/// destructor (or by the canvas area, when it dies first). The filter of the canvas area and the connections from
/// the proxy and the theme go through PDFDeferredDeletion. A finished measurement is emitted from the event loop
/// (never inside of the dispatch of the input of the PDFWidget); every Q_EMIT is the last call.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppMeasureOverlay : public QWidget, public IDocumentDrawInterface, public IDrawWidgetInputInterface, public IPDFAppToolDragSource
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppMeasureOverlay(PDFWidget* pdfWidget, QWidget* canvasArea);
    virtual ~PDFAppMeasureOverlay() override;

    /// The drawing kind of the input, std::nullopt = no input (the clicks go to the view); a change starts again
    void setInput(std::optional<PDFAppMeasureDrawKind> input);
    std::optional<PDFAppMeasureDrawKind> getInput() const { return m_input; }

    /// The scale and the units of the label of the drawn measurement
    void setMeasureSettings(const PDFMeasureScale& scale, const PDFMeasureDisplayUnits& units);

    /// After the two points of a distance a third click places the dimension line beside them (with leader
    /// lines); a double click on the second point, Enter or a click near to the points measures directly
    void setPlacementEnabled(bool isEnabled) { m_isPlacementEnabled = isEnabled; }
    bool isPlacing() const;
    void placeLine(const QPointF& pagePoint);
    PDFReal getPickedLeaderLine() const { return m_pickedLeaderLine; }

    /// The distance from the points, in which a click measures directly (pixels, scaled by the DPI)
    static constexpr int DIRECT_DISTANCE = 8;

    /// The measurements drawn over the pages (temporary ones) and the selections
    void setShapes(std::vector<PDFAppMeasureShape> shapes);
    const std::vector<PDFAppMeasureShape>& getShapes() const { return m_shapes; }

    /// The measurements, which a click selects without an input (a hidden temporary one is no target)
    void setTargets(std::vector<PDFAppMeasureTarget> targets);

    /// A measurement is selected: Delete on the page removes it (never while a shape is being drawn)
    void setRemovalAvailable(bool isAvailable) { m_isRemovalAvailable = isAvailable; }

    /// The target at a place of the canvas: the nearest line within CLICK_DISTANCE, else the smallest area around
    /// the place; nullptr = none
    const PDFAppMeasureTarget* findTarget(const QPointF& position) const;

    /// The distance from a line of a measurement, in which a click selects it (pixels, scaled by the DPI)
    static constexpr int CLICK_DISTANCE = 6;

    /// Show of the toolbar (473:91785): hidden temporary measurements are not drawn (their selection is)
    void setShown(bool isShown);
    bool isShown() const { return m_isShown; }

    /// The big cross through the cursor (C, the toolbar)
    void setCrossShown(bool isCrossShown);
    bool isCrossShown() const { return m_isCrossShown; }

    void setLabelStyle(const PDFAppMeasureLabelStyle& style);

    /// The callout over the canvas (471:5490: blue, info, at 20, 20 of the canvas, as wide as the canvas without
    /// its margins); an empty title hides it. It is shown only before the first point of a drawing.
    void setCallout(const QString& title, const QString& text);
    PDFAppToolCallout* getCallout() const { return m_callout.data(); }

    /// The text of the label of the drawing being made on the canvas: the value, a shape, which can be closed, with
    /// "Click the first point or press Enter to close · " (471:6681)
    QString getPreviewLabelText() const;

    /// The corners picked so far make a shape of the kind Perimeter or Area (PDFMeasureGeometry::normalizePoints: at
    /// least 3 different ones), which the first corner or Enter closes
    bool canCloseShape() const;

    /// The cursor is snapped to the first corner of a shape, which can be closed: a click closes it now
    bool isCloseSnapped() const;

    /// The point of a page on its MediaBox (the nearest point of the box; unchanged for no page)
    QPointF clampToPage(PDFInteger pageIndex, const QPointF& pagePoint) const;

    /// The box of the label of a shape on the device (the matrix of its page; \p isPreview the shape being drawn),
    /// an empty box without a text: drawShape draws the label there (471:5975, 471:5731, 471:6681)
    QRectF getLabelRect(const PDFAppMeasureShape& shape, const QTransform& matrix, bool isPreview) const;

    /// The marks of the snapping, which drawPostRendering draws while drawing (device coordinates): the snapped point
    /// (471:5731, a square of 10) and the first corner of a shape, which closes it (471:6681, a ring of 14) - never
    /// the other snap points of the page (review RS7CFIGMA L2). While a click closes the shape (isCloseSnapped), the
    /// ring is the only mark and it is filled.
    std::vector<QRectF> getSnapMarks() const;

    /// The distance from the first corner of a shape, in which the cursor snaps to it (pixels, scaled by the DPI): twice
    /// the radius of the ring the user sees and more than the 10 of the other snap points; the target of 28 pixels is
    /// above the 24 of WCAG 2.2, 2.5.8 (Target Size)
    static constexpr int CLOSE_DISTANCE = 14;

    /// Margin of the callout in the canvas (471:5490: 20, 20; the width of the canvas less 2 × 20)
    static constexpr int CALLOUT_MARGIN = 20;

    /// The points of the drawing being made and its page (-1 = none)
    const std::vector<QPointF>& getPoints() const { return m_points; }
    PDFInteger getPage() const { return m_page; }

    /// The label of the drawing being made ("4.80 m"), empty without one
    QString getPreviewText() const;

    /// Adds a point of the page (the mouse does it; also the tests): the point of a horizontal / vertical
    /// drawing is aligned, a completed drawing is emitted from the event loop. The first point of a shape again closes
    /// it, it is never a new corner (nothing happens, when the shape cannot be closed yet).
    void addPoint(PDFInteger pageIndex, const QPointF& pagePoint);

    /// Closes the shape being drawn by joining its last corner with the first one (a click on the first corner,
    /// Enter); the measurement is emitted from the event loop. \returns false, when there is no shape to close
    /// (canCloseShape) - the drawing stays as it is.
    bool closeShape();

    /// Starts the drawing again (the right button): the picked points are forgotten
    void restart();

    /// The point aligned by a horizontal / vertical drawing to its first point (R7-12 a)
    QPointF adjustPoint(PDFInteger pageIndex, const QPointF& pagePoint) const;

    /// The keys on the page for the dialog Keyboard shortcuts (the handler reads the same table) and the same with
    /// the state of the overlay
    static PDFAppToolKeyGroup getKeyGroup();
    PDFAppToolKeyGroup getCurrentKeyGroup() const;

    // IPDFAppToolDragSource: the points of an unfinished drawing
    virtual bool isToolDragActive() const override { return !m_points.empty(); }
    virtual void cancelToolDrag() override { restart(); }

    // IDocumentDrawInterface
    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;
    virtual void drawPostRendering(QPainter* painter, QRect rect) const override;

    // IDrawWidgetInputInterface
    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void wheelEvent(QWidget* widget, QWheelEvent* event) override;
    virtual QString getTooltip() const override;
    virtual const std::optional<QCursor>& getCursor() const override;
    virtual int getInputPriority() const override;

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

Q_SIGNALS:
    /// A measurement is complete (normalized points of its kind, the page of its first point)
    void measurementPicked(pdf::PDFInteger pageIndex, pdf::PDFMeasureKind kind, std::vector<QPointF> points);

    /// The calibration line is complete: its length in points of the paper (× /UserUnit)
    void calibrationPicked(pdf::PDFInteger pageIndex, pdf::PDFReal length);

    /// The points of the drawing or the big cross have changed (the status text, the toolbar); the receiver
    /// connects it queued (it is emitted in the dispatch of the input)
    void drawingChanged();

    /// A click on a measurement without an input (\p id of a temporary one, else \p annotation); the receiver connects
    /// it queued (it is emitted in the dispatch of the input)
    void targetClicked(quint64 id, pdf::PDFObjectReference annotation);

    /// Delete on the page, while a measurement is selected and nothing is drawn; the receiver connects it queued
    void removalRequested();

private:
    /// Ids of the keys of getKeyGroup
    enum KeyId
    {
        KeyCloseShape,
        KeyCross,
        KeyRemove
    };

    /// The key of the event, which does something now; std::nullopt = the event belongs to the others
    std::optional<KeyId> getActiveKey(const QKeyEvent* event) const;

    struct Pick
    {
        bool isValid = false;
        bool isCalibration = false;
        PDFInteger pageIndex = -1;
        PDFMeasureKind kind = PDFMeasureKind::Distance;
        std::vector<QPointF> points;
        PDFReal leaderLine = 0.0;
    };

    /// The leader line for a place of the page, zero near to the points
    PDFReal getLeaderLineAt(const QPointF& pagePoint) const;
    bool m_isPlacementEnabled = false;
    PDFReal m_leaderLine = 0.0;
    PDFReal m_pickedLeaderLine = 0.0;

    void updateCanvas();
    void buildSnapData();
    void emitPick();

    /// The callout at its place, shown when it has a title and no point is picked
    void updateCallout();

    /// The point of the mouse in the space of the page of the drawing (also outside of the page)
    std::optional<QPointF> mapToPage(PDFInteger pageIndex, const QPointF& position) const;

    /// The place of a point of a page on the device (std::nullopt = the page is not shown)
    std::optional<QPointF> mapToDevice(PDFInteger pageIndex, const QPointF& pagePoint) const;

    /// The cursor on the device with the snapping: the first corner of a shape, which a click closes, else the point
    /// of the snapper, else the position of the mouse
    QPointF getSnappedPosition() const;

    /// The points of the drawing with the point under the cursor (the preview)
    std::vector<QPointF> getPreviewPoints() const;

    /// The kind of the input is a shape of any corners (Perimeter, Area)
    bool isShapeInput() const;

    /// The drawing is complete with the points (the count of its kind; a shape is completed by closeShape)
    bool isComplete(const std::vector<QPointF>& points) const;

    /// Makes the measurement of the picked points (emitted from the event loop) and starts the next drawing
    void finishDrawing();

    void drawPageGraphics(QPainter* painter, PDFInteger pageIndex, const QTransform& matrix) const;
    void drawShape(QPainter* painter, const PDFAppMeasureShape& shape, const QTransform& matrix, bool isPreview) const;
    void drawLabel(QPainter* painter, const QString& text, const QPointF& position, bool isAccent) const;

    /// The box of a label of \p text at \p position (its center) in the font of drawLabel
    QRectF getLabelBox(const QString& text, const QPointF& position) const;

    /// The font of the labels: its size is in points of the screen, the same at every zoom (owner 2026-12-24), so
    /// that a label is neither huge on a small page nor unreadable on a large drawing
    QFont getLabelFont() const;

    /// The marks of the snapping while drawing (471:5731, 471:6681): the snapped point, the close target of a shape
    void drawSnapMarks(QPainter* painter) const;

    QPointer<PDFWidget> m_pdfWidget;
    QPointer<QWidget> m_canvasArea;
    QPointer<PDFAppToolCallout> m_callout;          ///< Child of the canvas area, deleted by the destructor
    QString m_calloutTitle;
    QPointer<PDFDrawWidgetProxy> m_proxy;
    QPointer<QWidget> m_drawWidget;
    QPointer<PDFAppCanvasDrawToken> m_drawToken;    ///< Child: the draw interface on the proxy
    QPointer<PDFAppCanvasInputToken> m_inputToken;  ///< Child: the input interface of the PDFWidget
    std::optional<PDFAppMeasureDrawKind> m_input;
    std::optional<QCursor> m_cursor;
    std::vector<PDFAppMeasureShape> m_shapes;
    std::vector<PDFAppMeasureTarget> m_targets;
    bool m_isRemovalAvailable = false;
    bool m_isTargetPressed = false;                 ///< The release of the click on a target belongs to it too
    qreal m_clickDistance = CLICK_DISTANCE;         ///< CLICK_DISTANCE scaled by the DPI of the canvas
    PDFAppMeasureLabelStyle m_style;
    PDFMeasureScale m_scale = PDFMeasureScale::createIdentity();
    PDFMeasureDisplayUnits m_units;
    bool m_isShown = true;
    bool m_isCrossShown = false;

    // The drawing
    PDFSnapper m_snapper;
    PDFInteger m_page = -1;
    std::vector<QPointF> m_points;
    QPointF m_mousePosition;
    bool m_hasMousePosition = false;
    qreal m_closeDistance = CLOSE_DISTANCE;         ///< CLOSE_DISTANCE scaled by the DPI of the canvas
    Pick m_pick;
    bool m_isPickQueued = false;
};

}   // namespace pdf

#endif // PDFAPPMEASUREOVERLAY_H
