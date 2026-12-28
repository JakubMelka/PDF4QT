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

#ifndef PDFADVANCEDTOOLS_H
#define PDFADVANCEDTOOLS_H

#include "pdfwidgetsglobal.h"
#include "pdfwidgettool.h"
#include "pdfannotation.h"
#include "pdfannotationstyle.h"

#include <QPainterPath>

namespace pdf
{

/// Tool that creates 'sticky note' annotations. Multiple types of sticky
/// notes are available (setIcon). When the user picks a point, the tool asks the
/// application for the text (PDFToolManager::annotationCreationRequested).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateStickyNoteTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateStickyNoteTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent);

    /// Icon of the created sticky notes (an invalid value is ignored)
    TextAnnotationIcon getIcon() const { return m_icon; }
    void setIcon(TextAnnotationIcon icon);

private:
    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    TextAnnotationIcon m_icon;
};

/// Tool that creates url link annotation. When the user picks a rectangle, the tool
/// asks the application for the address (PDFToolManager::annotationCreationRequested).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateHyperlinkTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateHyperlinkTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent);

private:
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
};

/// Tool that creates line/polyline/polygon annotations.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateLineTypeTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    enum class Type
    {
        Line,
        PolyLine,
        Polygon,
        Rectangle
    };

    explicit PDFCreateLineTypeTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, Type type, QObject* parent);

    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;
    virtual void setActiveImpl(bool active) override;

    virtual PDFAnnotationStyleManager* getStyleManager() const override { return m_styleManager; }

    Type getType() const { return m_type; }

    /// True, if the picked points make a polyline or a polygon, so that Enter finishes it
    bool hasEnoughPoints() const;

private:
    bool canHaveOrthogonalMode() const;
    bool isOrthogonalMode() const;

    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);
    void finishDefinition();

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFAnnotationStyleManager* m_styleManager;
    Type m_type;
    QRectF m_rectOnPage;
    bool m_orthogonalMode = false;
};

/// Tool that creates ellipse annotation.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateEllipseTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateEllipseTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void setActiveImpl(bool active) override;

    virtual PDFAnnotationStyleManager* getStyleManager() const override { return m_styleManager; }

private:
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFAnnotationStyleManager* m_styleManager;
};

class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateFreehandCurveTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateFreehandCurveTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent);

    virtual void drawPage(QPainter* painter, PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    virtual void setActiveImpl(bool active) override;

    virtual PDFAnnotationStyleManager* getStyleManager() const override { return m_styleManager; }

private:
    void resetTool();
    void onStyleChanged();

    /// Returns the points of the stroke for the given size of a pixel: the positions of
    /// the mouse without the noise of the whole pixels (PDFGeometryUtils::simplifyHandDrawnPolyline)
    std::vector<QPointF> getStrokePoints(PDFReal pixelSize) const;

    /// Returns the size of a pixel of the widget in the units of the page of the stroke
    PDFReal getPixelSize() const;

    /// Returns the size of a pixel of the device of the matrix in the units of the page
    static PDFReal getPixelSize(const QTransform& pagePointToDevicePointMatrix);

    /// The stroke of the Ink is a click, which creates nothing:
    /// less than two points, or all of them within the drag distance of the first one
    bool isClickStroke(const std::vector<QPointF>& strokePoints, PDFReal pixelSize) const;

    PDFToolManager* m_toolManager;
    PDFAnnotationStyleManager* m_styleManager;
    PDFInteger m_pageIndex;
    std::vector<QPointF> m_pickedPoints;

    /// The smooth curve of the preview (drawPage, the GUI thread only), computed
    /// again only for a new position of the mouse or another zoom, not at every
    /// repaint of the widget
    mutable QPainterPath m_previewPath;
    mutable size_t m_previewPointCount = 0;
    mutable PDFReal m_previewPixelSize = 0.0;
};

/// Tool that creates 'stamp' annotations. Multiple types of stamps
/// are available, user can select a type of stamp (text).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateStampTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateStampTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent);

    /// Stamp of the created annotations (an invalid value is ignored)
    Stamp getStamp() const { return m_stampAnnotation.getStamp(); }
    void setStamp(Stamp stamp);

    virtual void drawPage(QPainter* painter, PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

private:
    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);

    /// Rotation about \p point, which makes the stamp upright on the shown page (/Rotate)
    static QTransform getUprightTransform(const PDFPage* page, const QPointF& point);

    pdf::PDFInteger m_pageIndex;
    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFStampAnnotation m_stampAnnotation;
};

/// Tool for a fast deletion of annotations. Without this tool, annotations can be
/// deleted only one by one, using the context menu of the annotation. Annotation
/// under the mouse cursor is highlighted and it is deleted by a mouse click. It is
/// also possible to delete several annotations at once - by dragging a rectangle
/// over them.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFDeleteAnnotationTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFDeleteAnnotationTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

protected:
    virtual void setActiveImpl(bool active) override;

private:
    /// Annotation, which can be deleted by this tool
    struct AnnotationInfo
    {
        PDFInteger pageIndex = -1;
        PDFObjectReference pageReference;
        PDFObjectReference annotationReference;

        /// Rectangle of the annotation in the page coordinate system
        QRectF rectangle;
    };

    /// Returns annotations of the page, which can be deleted by this tool.
    /// Popup annotations and replies are not returned - they are deleted
    /// together with their parent annotation.
    /// \param pageIndex Page index
    std::vector<AnnotationInfo> getDeletableAnnotations(PDFInteger pageIndex) const;

    /// Returns annotations, which are currently marked for deletion (annotation
    /// under the mouse cursor, or all annotations inside the dragged rectangle).
    std::vector<AnnotationInfo> getMarkedAnnotations() const;

    /// Deletes the given annotations from the document
    void deleteAnnotations(const std::vector<AnnotationInfo>& annotations);

    /// Returns rectangle selected by the user in the page coordinate system.
    /// If the user is not dragging a rectangle, then invalid rectangle is returned.
    QRectF getSelectionRectangle() const;

    void resetTool();
    void updateCursor();

    PDFToolManager* m_toolManager;

    /// Page, on which the user started to drag the selection rectangle, -1 if
    /// the user is not dragging any rectangle.
    PDFInteger m_selectionPageIndex;

    /// Start point of the dragged selection rectangle, in page coordinates
    QPointF m_selectionStartPoint;

    /// Current mouse position in page coordinates
    QPointF m_currentPagePoint;

    /// Page under the mouse cursor, -1 if the cursor is not over any page
    PDFInteger m_currentPageIndex;

    bool m_isCursorOverAnnotation;
};

} // namespace pdf

#endif // PDFADVANCEDTOOLS_H
