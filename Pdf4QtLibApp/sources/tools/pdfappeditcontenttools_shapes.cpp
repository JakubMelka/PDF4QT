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

// Edit Content: the tools of the shapes, the pen and the freehand curve (the head of pdfappeditcontenttools_shapes.h).

#include "pdfappeditcontenttools_shapes.h"

#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_nodes.h"
#include "pdfappeditcontentview.h"
#include "pdfapplocale.h"

#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentjson.h"
#include "pdfcontentshapes.h"
#include "pdfdocumenttool_content.h"
#include "pdfpainterutils.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QFontMetricsF>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <limits>

namespace pdf
{

/// Helpers of the creation tools (static functions only)
class PDFAppEditContentShapeToolsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentShapeToolsHelper)

public:
    PDFAppEditContentShapeToolsHelper() = delete;

    /// The size of a node mark (7 x 7 px, section 0 of pe3_figma_texts.md) and of the start corner (8 px)
    static constexpr qreal NODE_SIZE = 7.0;
    static constexpr qreal START_CORNER_SIZE = 8.0;

    /// The distance of the pointer from a node of the pen, which hits it (pixels of the screen)
    static constexpr qreal NODE_HIT_DISTANCE = 6.0;

    static QColor getThemeColor(PDFThemeColors::Color color) { return PDFThemeManager::getInstance()->getColor(color); }

    static QPen getAccentPen(qreal width)
    {
        QPen pen(getThemeColor(PDFThemeColors::BgAccent));
        pen.setCosmetic(true);
        pen.setWidthF(width);
        return pen;
    }

    /// A color of the options: the compact JSON of PDFContentJson::writeColor; no value for an unreadable one
    static std::optional<PDFContentColorValue> readColor(const QVariant& value)
    {
        const QJsonDocument document = QJsonDocument::fromJson(value.toString().toUtf8());
        if (!document.isObject())
        {
            return std::nullopt;
        }
        QString errorText;
        return PDFContentJson::readColor(document.object(), &errorText);
    }

    /// The path of the page (the scene) as the AddPath of the edited root: the path in the default space of its
    /// container; nullptr, when the space cannot be found
    static PDFContentCommandPointer createAddPath(const PDFAppEditContentContext* context, const PDFContentPath& pagePath, const PDFContentShapeAppearance& appearance)
    {
        const PDFContentNodeReference root = context->getEditedRoot();
        const PDFContentEditSession* session = context->getSession();
        const std::optional<QTransform> containerToPage = root.isValid() && session ? PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*session, root.container, context->getIsolationPath())
                                                                                   : std::nullopt;
        if (!containerToPage || !containerToPage->isInvertible())
        {
            return nullptr;
        }
        return PDFContentShapeCommands::createAddPath(root, -1, pagePath.transformed(containerToPage->inverted()), appearance);
    }

    /// The matrix from the page to the space of the node (its override x its CTM, mapped to the page); no value, when
    /// it cannot be found
    static std::optional<QTransform> getPageToNodeMatrix(const PDFAppEditContentContext* context, const PDFContentNodeReference& node)
    {
        const PDFContentEditSession* session = context->getSession();
        const PDFContentContainerPointer container = session ? session->getContainer(node.container) : PDFContentContainerPointer();
        const PDFContentNodePointer pointer = container ? container->getNode(node.node) : PDFContentNodePointer();
        const std::optional<QTransform> containerToPage = pointer ? PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*session, node.container, context->getIsolationPath())
                                                                  : std::nullopt;
        if (!containerToPage || !pointer->getState())
        {
            return std::nullopt;
        }

        const std::optional<PDFContentStateOverride> override = container->getEffectiveOverride(node.node);
        const QTransform nodeToPage = (override ? override->transform : QTransform()) * pointer->getState()->getCurrentTransformationMatrix() * *containerToPage;
        if (!nodeToPage.isInvertible())
        {
            return std::nullopt;
        }
        return nodeToPage.inverted();
    }

    static QPainterPath toPainterPath(const PDFContentPath& path)
    {
        QPainterPath result;
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            switch (segment.type)
            {
                case PDFContentPath::SegmentType::MoveTo:
                    result.moveTo(segment.points[0]);
                    break;
                case PDFContentPath::SegmentType::LineTo:
                    result.lineTo(segment.points[0]);
                    break;
                case PDFContentPath::SegmentType::CurveTo:
                    result.cubicTo(segment.points[0], segment.points[1], segment.points[2]);
                    break;
                case PDFContentPath::SegmentType::Close:
                    result.closeSubpath();
                    break;
            }
        }
        return result;
    }

    /// A label of the canvas (Inter Medium 10, padding 2 / 5, radius 4, the frames -new-shape, -pen) in the pixels of
    /// the device, its bottom left corner at \p anchor (a point of the device)
    static void drawLabel(QPainter* painter, const QPointF& anchor, const QString& text)
    {
        PDFPainterStateGuard guard(painter);
        painter->setWorldTransform(QTransform());
        const QFont font = PDFThemeFonts::getFont(QFont::Medium, 10);
        const QFontMetricsF metrics(font);
        const QRectF rectangle(anchor.x(), anchor.y() - metrics.height() - 4.0, metrics.horizontalAdvance(text) + 10.0, metrics.height() + 4.0);
        painter->setPen(Qt::NoPen);
        painter->setBrush(getThemeColor(PDFThemeColors::BgAccent));
        painter->drawRoundedRect(rectangle, 4.0, 4.0);
        painter->setPen(getThemeColor(PDFThemeColors::IconOnAccent));
        painter->setFont(font);
        painter->drawText(rectangle, Qt::AlignCenter, text);
    }

    /// A node mark of 7 x 7 px at a point of the scene: a square (a corner or an end node), a white circle (a smooth
    /// node), a filled accent circle (the current node)
    enum class NodeMark
    {
        Square,
        Circle,
        FilledCircle
    };

    static void drawNode(QPainter* painter, const QPointF& scenePoint, NodeMark mark)
    {
        PDFPainterStateGuard guard(painter);
        const QPointF center = painter->worldTransform().map(scenePoint);
        painter->setWorldTransform(QTransform());
        const QRectF rectangle(center.x() - NODE_SIZE * 0.5, center.y() - NODE_SIZE * 0.5, NODE_SIZE, NODE_SIZE);
        painter->setPen(QPen(getThemeColor(PDFThemeColors::BgAccent), 1.5));
        painter->setBrush(getThemeColor(mark == NodeMark::FilledCircle ? PDFThemeColors::BgAccent : PDFThemeColors::BgSurface));
        if (mark == NodeMark::Square)
        {
            painter->drawRect(rectangle);
        }
        else
        {
            painter->drawEllipse(rectangle);
        }
    }

    static qreal getPixelSize(const PDFAppEditContentContext* context)
    {
        const PDFAppEditContentScene* scene = context->getScene();
        return scene ? scene->getPixelSize() : 1.0;
    }
};

// ---------------------------------------------------------------- the shapes of the menu Shape

/// The kind of a shape tool and its texts (one row of the table of registerAll)
class PDFAppEditContentShapeKind
{
public:
    enum class Shape
    {
        Rectangle,
        RoundedRectangle,
        Ellipse,
        Line,
        HorizontalLine,
        VerticalLine,
        Dot,
        CheckMark,
        CrossMark
    };

    Shape shape = Shape::Rectangle;
    const char* newTitle = nullptr;     ///< QT_TR_NOOP of PDFAppEditContentShapeTool ("New rectangle")
    const char* statusName = nullptr;   ///< QT_TR_NOOP of PDFAppEditContentShapeTool ("Rectangle")
    const char* nextNote = nullptr;     ///< QT_TR_NOOP of PDFAppEditContentShapeTool ("Appearance of the next rectangle. ...")
};

/// A tool of the menu Shape (the head of pdfappeditcontenttools_shapes.h)
class PDFAppEditContentShapeTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentShapeTool)

public:
    using Shape = PDFAppEditContentShapeKind::Shape;
    using H = PDFAppEditContentShapeToolsHelper;

    explicit PDFAppEditContentShapeTool(PDFAppEditContentContext* context, PDFAppEditContentShapeKind kind, QString toolId) :
        PDFAppEditContentTool(context),
        m_kind(kind),
        m_toolId(std::move(toolId))
    {
    }

    virtual void activate(const PDFAppEditContentToolRequest& request) override
    {
        Q_UNUSED(request);
        // The button Shape shows the shape used last (the option LAST_SHAPE, kept until the tool closes)
        getContext()->getOptions()->setValue(QString::fromLatin1(PDFAppEditContentOptions::LAST_SHAPE), m_toolId);
        if (isAlive())
        {
            update();
        }
    }

    virtual void deactivate() override
    {
        m_isPressed = false;
        m_hasHover = false;
        endSnap();
    }

    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        m_isPressed = true;
        m_modifiers = event->modifiers();
        m_pressPoint = snapPoint(scenePoint, m_modifiers);
        m_currentPoint = m_pressPoint;
        update();
    }

    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override
    {
        m_modifiers = event->modifiers();
        m_hoverPoint = scenePoint;
        m_hasHover = true;
        if (m_isPressed)
        {
            m_currentPoint = snapPoint(scenePoint, m_modifiers);
        }
        update();
    }

    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton || !m_isPressed)
        {
            return;
        }

        m_modifiers = event->modifiers();
        m_currentPoint = snapPoint(scenePoint, m_modifiers);
        const std::optional<QRectF> box = getDragBox();
        m_isPressed = false;
        endSnap();

        // A drag: the dragged box (a new size for Multiple); a click: the size of the last shape with Multiple, else the
        // default size, from the point to the right and down the screen (the y of the page goes up)
        QRectF placed;
        if (box)
        {
            // The box keeps the direction of the drag (a line goes from the press to the release); its size is positive
            placed = *box;
            m_lastSize = box->normalized().size();
        }
        else
        {
            const QSizeF size = (getController()->isMultiple() && m_lastSize.isValid()) ? m_lastSize : getDefaultSize();
            placed = getClickBox(m_pressPoint, size);
        }

        execute(placed, box.has_value());
    }

    virtual void modifiersChanged(Qt::KeyboardModifiers modifiers) override
    {
        m_modifiers = modifiers;
        update();
    }

    virtual bool keyPress(QKeyEvent* event) override
    {
        // Enter places the shape in the middle of the visible part (zadani_gui.md 4.23: every creation by the keyboard)
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !m_isPressed)
        {
            const PDFAppEditContentView* view = getContext()->getView();
            if (!view)
            {
                return false;
            }
            const QPointF center = view->mapToScene(view->viewport()->rect().center());
            const QSizeF size = getDefaultSize();
            // The box of a click is centered at the point for a dot, else from the point to the right and down
            m_pressPoint = m_kind.shape == Shape::Dot ? center : QPointF(center.x() - size.width() * 0.5, center.y() + size.height() * 0.5);
            execute(getClickBox(m_pressPoint, size), false);
            return true;
        }
        return false;
    }

    virtual std::vector<PDFAppToolKey> getPageKeys() const override
    {
        PDFAppToolKeyGroup group;
        group.add(-1, PDFAppEditContentKeyboard::tr("Place the shape in the middle of the view"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) });
        return group.keys;
    }

    virtual bool cancel() override
    {
        if (m_isPressed)
        {
            m_isPressed = false;
            endSnap();
            update();
            return true;
        }
        return false;
    }

    virtual bool isDragActive() const override { return m_isPressed; }

    virtual QString getStatusText() const override
    {
        const QString name = tr(m_kind.statusName);
        if (m_isPressed)
        {
            // The snap in the sentence (the frame -new-shape: "the left edge is aligned with the text")
            const QString snap = getEmbeddedSnapText();
            const QString keep = getKeepText();
            return snap.isEmpty() ? tr("%1: release to finish · %2 · Esc cancels").arg(name, keep) : tr("%1: release to finish · %2 · %3 · Esc cancels").arg(name, snap, keep);
        }

        if (getController()->isMultiple() && m_lastSize.isValid())
        {
            return tr("Multiple: a click places a %1 %2 · Shift+click draws a new size · the tool stays active").arg(PDFAppEditContentShapeTools::formatSize(m_lastSize), name.toLower());
        }
        if (m_kind.shape == Shape::Dot)
        {
            return tr("Dot: click on the page to place a dot · drag to give it a size");
        }
        return tr("Shape: pick a shape, then drag on the page · Shift keeps the proportions");
    }

    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override
    {
        PDFAppEditContentToolSelectionInfo info;
        // The note names the shape (the frames -new-shape, -multiple: "Appearance of the next rectangle. ...")
        info.badge = tr("New");
        info.title = tr(m_kind.newTitle);
        info.note = tr(m_kind.nextNote);
        return info;
    }

    virtual QCursor getCursor(const QPointF& scenePoint) const override
    {
        Q_UNUSED(scenePoint);
        return QCursor(Qt::CrossCursor);
    }

    virtual QRectF getPreviewRectangle(qreal pixelSize) const override
    {
        QRectF rectangle;
        if (const std::optional<QRectF> box = getDragBox())
        {
            rectangle = box->normalized();
        }
        else if (m_isPressed)
        {
            rectangle = QRectF(m_pressPoint, m_pressPoint);
        }
        else if (const std::optional<QRectF> ghost = getGhostBox())
        {
            rectangle = *ghost;
        }
        if (rectangle.isNull() && !m_isPressed)
        {
            return QRectF();
        }

        // The label of the size beside the pointer corner: at most 200 x 30 px
        const qreal margin = 8.0 * pixelSize;
        return rectangle.adjusted(-margin, -margin - 30.0 * pixelSize, margin + 200.0 * pixelSize, margin + 30.0 * pixelSize);
    }

    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override
    {
        Q_UNUSED(paintContext);
        PDFPainterStateGuard guard(painter);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setBrush(Qt::NoBrush);

        if (m_isPressed)
        {
            // The start corner (8 px, bg/accent), the outline of the shape being dragged (1 px), the size at the pointer
            const QPointF corner = painter->worldTransform().map(m_pressPoint);
            {
                PDFPainterStateGuard cornerGuard(painter);
                painter->setWorldTransform(QTransform());
                painter->setPen(Qt::NoPen);
                painter->setBrush(H::getThemeColor(PDFThemeColors::BgAccent));
                painter->drawEllipse(corner, H::START_CORNER_SIZE * 0.5, H::START_CORNER_SIZE * 0.5);
            }

            if (const std::optional<QRectF> box = getDragBox())
            {
                painter->setPen(H::getAccentPen(1.0));
                painter->drawPath(H::toPainterPath(createPath(*box)));
                const QRectF normalized = box->normalized();
                const QPointF pointer = painter->worldTransform().map(m_currentPoint);
                H::drawLabel(painter, pointer + QPointF(6.0, 0.0), PDFAppEditContentShapeTools::formatSize(normalized.size()));
            }
            return;
        }

        // Multiple: the ghost of the next shape at the pointer (60 % of the accent)
        if (const std::optional<QRectF> ghost = getGhostBox())
        {
            painter->setOpacity(0.6);
            painter->setPen(H::getAccentPen(1.0));
            painter->drawPath(H::toPainterPath(createPath(*ghost)));
        }
    }

    virtual void modelChanged(const PDFContentChange& change) override
    {
        Q_UNUSED(change);
    }

    /// The path of the shape in the box of the page (the scene)
    PDFContentPath createPath(const QRectF& box) const
    {
        switch (m_kind.shape)
        {
            case Shape::Rectangle:
                return PDFContentShapes::createRectangle(box);
            case Shape::RoundedRectangle:
            {
                const QRectF normalized = box.normalized();
                return PDFContentShapes::createRoundedRectangle(normalized, qMin(normalized.width(), normalized.height()) * PDFAppEditContentShapeTools::ROUNDED_RADIUS_RATIO);
            }
            case Shape::Ellipse:
                return PDFContentShapes::createEllipse(box);
            case Shape::Line:
            case Shape::HorizontalLine:
            case Shape::VerticalLine:
                // The box goes from the press to the release: the line too
                return PDFContentShapes::createLine(box.topLeft(), box.bottomRight());
            case Shape::Dot:
            {
                // The circle inscribed in the box (a square for a drag and for a click); at least the minimum diameter
                const QRectF normalized = box.normalized();
                return PDFContentShapes::createDot(normalized.center(), qMin(normalized.width(), normalized.height()));
            }
            case Shape::CheckMark:
                return PDFContentShapes::createCheckMark(box);
            case Shape::CrossMark:
                return PDFContentShapes::createCrossMark(box);
        }
        return PDFContentPath();
    }

private:
    /// What Shift keeps for the shape (the status bar)
    QString getKeepText() const
    {
        switch (m_kind.shape)
        {
            case Shape::Ellipse:
                return tr("Shift keeps a circle");
            case Shape::Line:
                return tr("Shift keeps the angle by 45°");
            case Shape::HorizontalLine:
            case Shape::VerticalLine:
            case Shape::Dot:
                return tr("Shift does nothing here");
            default:
                return tr("Shift keeps a square");
        }
    }

    /// The size of a shape placed by a click or by Enter: the square of DEFAULT_SHAPE_SIZE; a dot the square of
    /// max(DEFAULT_DOT_DIAMETER, the line width of the next shape)
    QSizeF getDefaultSize() const
    {
        if (m_kind.shape == Shape::Dot)
        {
            const qreal diameter = qMax(PDFAppEditContentShapeTools::DEFAULT_DOT_DIAMETER, PDFAppEditContentShapeTools::getNextShapeAppearance(getContext()).lineWidth);
            return QSizeF(diameter, diameter);
        }
        return QSizeF(PDFAppEditContentShapeTools::DEFAULT_SHAPE_SIZE, PDFAppEditContentShapeTools::DEFAULT_SHAPE_SIZE);
    }

    /// The box of the drag from the press to the pointer (Shift: the constraint of the shape; a dot: always the square
    /// of Shift); no value for a click (a drag shorter than the drag distance of the system)
    std::optional<QRectF> getDragBox() const
    {
        if (!m_isPressed)
        {
            return std::nullopt;
        }

        const qreal pixelSize = H::getPixelSize(getContext());
        const QPointF delta = m_currentPoint - m_pressPoint;
        if (std::hypot(delta.x(), delta.y()) < QApplication::startDragDistance() * pixelSize)
        {
            return std::nullopt;
        }

        QPointF end = m_currentPoint;
        const bool isShift = m_modifiers.testFlag(Qt::ShiftModifier);
        switch (m_kind.shape)
        {
            case Shape::HorizontalLine:
                end.setY(m_pressPoint.y());
                break;
            case Shape::VerticalLine:
                end.setX(m_pressPoint.x());
                break;
            case Shape::Line:
                if (isShift)
                {
                    // The angle by 45 degrees, the length kept
                    const qreal length = std::hypot(delta.x(), delta.y());
                    const qreal angle = std::round(std::atan2(delta.y(), delta.x()) / (M_PI / 4.0)) * (M_PI / 4.0);
                    end = m_pressPoint + QPointF(length * std::cos(angle), length * std::sin(angle));
                }
                break;
            default:
                if (isShift || m_kind.shape == Shape::Dot)
                {
                    // A square / a circle: the larger side for both, in the direction of the drag
                    const qreal side = qMax(std::abs(delta.x()), std::abs(delta.y()));
                    end = m_pressPoint + QPointF(delta.x() < 0.0 ? -side : side, delta.y() < 0.0 ? -side : side);
                }
                break;
        }
        return QRectF(m_pressPoint, end);
    }

    /// The box of a shape placed without a drag (a click, Enter): \p size from the point to the right and down the screen
    /// (the y of the page goes up); a horizontal line keeps the height 0 and goes to the right, a vertical line keeps the
    /// width 0 and goes down - the box goes from its line's start to its end (createPath draws the diagonal of the box);
    /// a dot is centered at the point
    QRectF getClickBox(const QPointF& point, const QSizeF& size) const
    {
        switch (m_kind.shape)
        {
            case Shape::Dot:
                return QRectF(point.x() - size.width() * 0.5, point.y() - size.height() * 0.5, size.width(), size.height());
            case Shape::HorizontalLine:
                return QRectF(point.x(), point.y(), size.width(), 0.0);
            case Shape::VerticalLine:
                return QRectF(point.x(), point.y() - size.height(), 0.0, size.height());
            default:
                return QRectF(point.x(), point.y() - size.height(), size.width(), size.height());
        }
    }

    /// Multiple: the box of the next shape at the pointer (the last size), none without a size or a pointer
    std::optional<QRectF> getGhostBox() const
    {
        if (m_isPressed || !m_hasHover || !getController()->isMultiple() || !m_lastSize.isValid())
        {
            return std::nullopt;
        }
        return getClickBox(m_hoverPoint, m_lastSize);
    }

    /// AddPath of the shape in the box; the end of the gesture (Select, unless Multiple)
    void execute(const QRectF& box, bool isDragged)
    {
        Q_UNUSED(isDragged);
        PDFContentShapeAppearance appearance = PDFAppEditContentShapeTools::getNextShapeAppearance(getContext());
        switch (m_kind.shape)
        {
            case Shape::Line:
            case Shape::HorizontalLine:
            case Shape::VerticalLine:
                // Stroked only
                appearance.fillColor.reset();
                break;
            case Shape::Dot:
            case Shape::CheckMark:
            case Shape::CrossMark:
                // An outline with a body filled in the stroke color, not stroked (a dot: a line of the length 0 is
                // dropped by the renderers of Qt; the marks: drawn glyphs, pdfcontentshapes.h)
                appearance.fillColor = appearance.strokeColor;
                appearance.strokeColor.reset();
                appearance.isFillEvenOdd = false;
                break;
            default:
                break;
        }

        const PDFContentPath path = createPath(box);
        const PDFContentCommandPointer command = H::createAddPath(getContext(), path, appearance);
        update();
        if (!command)
        {
            return;
        }

        if (getContext()->execute(command) && isAlive())
        {
            getController()->finishGesture();
        }
    }

    PDFAppEditContentShapeKind m_kind;
    QString m_toolId;
    bool m_isPressed = false;
    bool m_hasHover = false;
    QPointF m_pressPoint;
    QPointF m_currentPoint;
    QPointF m_hoverPoint;
    Qt::KeyboardModifiers m_modifiers = Qt::NoModifier;
    QSizeF m_lastSize;      ///< The size of the last drawn shape (Multiple: a click places it); invalid = none
};

/// The entry of a tool of the menu Shape (one class, registered by the rows of registerAll)
class PDFAppEditContentShapeToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentShapeToolEntry)

public:
    using D = PDFAppEditContentToolDescriptor;
    using Shape = PDFAppEditContentShapeKind::Shape;

    explicit PDFAppEditContentShapeToolEntry(PDFAppEditContentShapeKind kind, D descriptor) :
        PDFAppEditContentDescribedToolEntry(descriptor),
        m_kind(kind)
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override
    {
        return std::make_unique<PDFAppEditContentShapeTool>(context, m_kind, getId());
    }

    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return getCreationCardIds();
    }

    /// The cards of a creation tool (the frames -new-shape, -pen, -freehand, -multiple, -menus-shape)
    static QStringList getCreationCardIds()
    {
        return { QString::fromLatin1(PDFAppEditContentCardIds::SELECTION), QString::fromLatin1(PDFAppEditContentCardIds::FILL_AND_STROKE),
                 QString::fromLatin1(PDFAppEditContentCardIds::TRANSPARENCY), QString::fromLatin1(PDFAppEditContentCardIds::ARRANGE) };
    }

    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        using K = PDFAppEditContentShapeKind;
        const PDFAppEditContentToolEntry::Place place = PDFAppEditContentToolEntry::Place::ShapeMenu;
        const PDFAppEditContentTranslateFunction translate = &PDFAppEditContentShapeToolEntry::tr;

        // The rows of the frame -menus-shape in their order (100 apart); the texts of the new objects and of the status
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::Rectangle, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New rectangle"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Rectangle"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next rectangle. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_RECTANGLE, .place = place, .order = 100, .translate = translate, .title = QT_TR_NOOP("Rectangle"), .description = QT_TR_NOOP("Drag on the page to draw a rectangle"), .iconName = "shape-rect", .key = QKeySequence(Qt::Key_R) }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::RoundedRectangle, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New rounded rectangle"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Rounded rectangle"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next rounded rectangle. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_ROUNDED_RECTANGLE, .place = place, .order = 200, .translate = translate, .title = QT_TR_NOOP("Rounded rectangle"), .description = QT_TR_NOOP("Drag on the page to draw a rounded rectangle"), .iconName = "square-round" }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::Ellipse, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New ellipse"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Ellipse"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next ellipse. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_ELLIPSE, .place = place, .order = 300, .translate = translate, .title = QT_TR_NOOP("Ellipse"), .description = QT_TR_NOOP("Drag on the page to draw an ellipse"), .iconName = "shape-ellipse", .key = QKeySequence(Qt::Key_E) }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::Line, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New line"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Line"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next line. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_LINE, .place = place, .order = 400, .translate = translate, .title = QT_TR_NOOP("Line"), .description = QT_TR_NOOP("Drag on the page to draw a line"), .iconName = "line-diag", .key = QKeySequence(Qt::Key_L) }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::HorizontalLine, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New horizontal line"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Horizontal line"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next horizontal line. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_HORIZONTAL_LINE, .place = place, .order = 500, .translate = translate, .title = QT_TR_NOOP("Horizontal line"), .description = QT_TR_NOOP("Drag on the page to draw a horizontal line"), .iconName = "line-h" }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::VerticalLine, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New vertical line"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Vertical line"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next vertical line. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_VERTICAL_LINE, .place = place, .order = 600, .translate = translate, .title = QT_TR_NOOP("Vertical line"), .description = QT_TR_NOOP("Drag on the page to draw a vertical line"), .iconName = "line-v" }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::Dot, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New dot"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Dot"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next dot. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_DOT, .place = place, .order = 700, .translate = translate, .title = QT_TR_NOOP("Dot"), .description = QT_TR_NOOP("Click on the page to place a dot"), .iconName = "dot" }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::CheckMark, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New check mark"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Check mark"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next check mark. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_CHECK_MARK, .place = place, .order = 800, .translate = translate, .title = QT_TR_NOOP("Check mark"), .description = QT_TR_NOOP("Drag on the page to draw a check mark"), .iconName = "mark-accept" }));
        registry->addTool(std::make_unique<PDFAppEditContentShapeToolEntry>(K{ Shape::CrossMark, QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "New cross mark"), QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Cross mark"),
                                                                            QT_TRANSLATE_NOOP("pdf::PDFAppEditContentShapeTool", "Appearance of the next cross mark. Objects already on the page keep their look.") },
            D{ .id = PDFAppEditContentToolIds::SHAPE_CROSS_MARK, .place = place, .order = 900, .translate = translate, .title = QT_TR_NOOP("Cross mark"), .description = QT_TR_NOOP("Drag on the page to draw a cross mark"), .iconName = "mark-reject" }));
    }

private:
    PDFAppEditContentShapeKind m_kind;
};

// ---------------------------------------------------------------- Pen

/// The tool Pen (N; the frame -pen; the owner's decision of 2026-12-01: the path is in the document while it is drawn)
class PDFAppEditContentPenTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentPenTool)

public:
    using H = PDFAppEditContentShapeToolsHelper;

    explicit PDFAppEditContentPenTool(PDFAppEditContentContext* context) :
        PDFAppEditContentTool(context)
    {
    }

    /// A node of the path being drawn (the points of the page): its point and its two control points (equal to the
    /// point for a corner)
    struct Node
    {
        QPointF point;
        QPointF in;
        QPointF out;
    };

    virtual void deactivate() override
    {
        // A change of the tool, of the page, Preview: the drawing ends, the path stays
        resetDrawing();
        endSnap();
    }

    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }

        m_modifiers = event->modifiers();
        const std::vector<PDFContentNodeReference> excluded = m_node.isValid() ? std::vector<PDFContentNodeReference>{ m_node } : std::vector<PDFContentNodeReference>();
        const QPointF point = snapPoint(scenePoint, m_modifiers, excluded);

        // A click on the first node closes the path and ends the drawing
        if (m_nodes.size() >= 2 && isOnFirstNode(scenePoint))
        {
            m_isPressed = false;
            finishDrawing(true);
            return;
        }

        m_isPressed = true;
        m_isDragged = false;
        m_pressPoint = point;
        m_currentPoint = point;
        update();
    }

    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override
    {
        m_modifiers = event->modifiers();
        m_hoverPoint = scenePoint;
        m_hasHover = true;
        if (m_isPressed)
        {
            // The drag of a curve node: the outgoing control point follows the pointer
            m_currentPoint = scenePoint;
            const QPointF delta = m_currentPoint - m_pressPoint;
            m_isDragged = m_isDragged || std::hypot(delta.x(), delta.y()) >= QApplication::startDragDistance() * H::getPixelSize(getContext());
        }
        else if (!m_nodes.empty())
        {
            const std::vector<PDFContentNodeReference> excluded = m_node.isValid() ? std::vector<PDFContentNodeReference>{ m_node } : std::vector<PDFContentNodeReference>();
            m_hoverPoint = snapPoint(scenePoint, m_modifiers, excluded);
        }
        update();
    }

    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override
    {
        Q_UNUSED(scenePoint);
        if (event->button() != Qt::LeftButton || !m_isPressed)
        {
            return;
        }
        m_isPressed = false;

        Node node;
        node.point = m_pressPoint;
        node.in = m_pressPoint;
        node.out = m_pressPoint;
        if (m_isDragged)
        {
            // A smooth node: the incoming control point is the mirror of the outgoing one
            node.out = m_currentPoint;
            node.in = m_pressPoint * 2.0 - m_currentPoint;
        }
        addNode(node);
    }

    virtual void mouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint) override
    {
        Q_UNUSED(scenePoint);
        if (event->button() == Qt::LeftButton)
        {
            // The first click of the double click has added its node: the drawing ends
            m_isPressed = false;
            finishDrawing(false);
        }
    }

    virtual bool keyPress(QKeyEvent* event) override
    {
        switch (event->key())
        {
            case Qt::Key_Return:
            case Qt::Key_Enter:
                if (m_nodes.empty())
                {
                    return false;
                }
                finishDrawing(false);
                return true;

            case Qt::Key_Backspace:
                if (m_nodes.empty())
                {
                    return false;
                }
                removeLastNode();
                return true;

            default:
                return false;
        }
    }

    virtual std::vector<PDFAppToolKey> getPageKeys() const override
    {
        using K = PDFAppEditContentKeyboard;
        const QString reason = m_nodes.empty() ? K::tr("Draw a path first") : QString();
        PDFAppToolKeyGroup group;
        group.add(-1, K::tr("Finish the path"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) }).setAvailable(!m_nodes.empty(), reason);
        group.add(K::tr("Remove the last node"), QKeySequence(Qt::Key_Backspace)).setAvailable(!m_nodes.empty(), reason);
        return group.keys;
    }

    virtual bool cancel() override
    {
        // Esc ends the drawing and keeps the path (owner 2026-12-01); without a drawing the controller returns to Select
        if (m_nodes.empty() && !m_isPressed)
        {
            return false;
        }
        m_isPressed = false;
        resetDrawing();
        endSnap();
        update();
        return true;
    }

    virtual bool isDragActive() const override { return m_isPressed; }

    virtual QString getStatusText() const override
    {
        // The snap in the sentence (the frame -pen: "Pen: snapped to a corner of Shading · click adds ...")
        const QString snap = getEmbeddedSnapText();
        const QString text = tr("click adds a corner, drag adds a curve · Enter finishes · Backspace removes the last node");
        return snap.isEmpty() ? tr("Pen: %1").arg(text) : tr("Pen: %1 · %2").arg(snap, text);
    }

    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override
    {
        PDFAppEditContentToolSelectionInfo info;
        info.badge = tr("New");
        info.title = tr("New path");
        if (!m_nodes.empty())
        {
            // The frame -pen: "3 nodes · the next node snaps to a corner"
            info.subtitle = tr("%Ln node(s)", nullptr, int(qMin<size_t>(m_nodes.size(), size_t(std::numeric_limits<int>::max()))));
            const QString point = getSnappedPointText();
            if (!point.isEmpty())
            {
                info.subtitle = tr("%1 · the next node snaps to %2").arg(info.subtitle, point);
            }
        }
        info.note = tr("Enter or a double-click finishes the path; a click on the first node closes it.");
        return info;
    }

    virtual QCursor getCursor(const QPointF& scenePoint) const override
    {
        Q_UNUSED(scenePoint);
        return QCursor(Qt::CrossCursor);
    }

    virtual QRectF getPreviewRectangle(qreal pixelSize) const override
    {
        if (m_nodes.empty() && !m_isPressed)
        {
            return QRectF();
        }

        // By the coordinates (QRectF::united drops a rectangle without an extent, a point)
        std::vector<QPointF> points;
        points.reserve(m_nodes.size() * 3 + 4);
        for (const Node& node : m_nodes)
        {
            points.insert(points.end(), { node.point, node.in, node.out });
        }
        if (m_hasHover)
        {
            points.push_back(m_hoverPoint);
        }
        if (m_isPressed)
        {
            points.insert(points.end(), { m_pressPoint, m_currentPoint, m_pressPoint * 2.0 - m_currentPoint });
        }
        if (points.empty())
        {
            return QRectF();
        }
        qreal left = points.front().x();
        qreal top = points.front().y();
        qreal right = left;
        qreal bottom = top;
        for (const QPointF& point : points)
        {
            left = qMin(left, point.x());
            top = qMin(top, point.y());
            right = qMax(right, point.x());
            bottom = qMax(bottom, point.y());
        }
        const qreal margin = 10.0 * pixelSize;
        return QRectF(QPointF(left, top), QPointF(right, bottom)).adjusted(-margin, -margin, margin, margin);
    }

    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override
    {
        Q_UNUSED(paintContext);
        PDFPainterStateGuard guard(painter);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setBrush(Qt::NoBrush);

        // The preview of the next segment: from the last node to the pointer, 1 px of the accent, solid (the frame)
        if (!m_nodes.empty() && m_hasHover && !m_isPressed)
        {
            const Node& last = m_nodes.back();
            QPainterPath segment;
            segment.moveTo(last.point);
            segment.cubicTo(last.out, m_hoverPoint, m_hoverPoint);
            painter->setPen(H::getAccentPen(1.0));
            painter->drawPath(segment);
        }

        // The handle of a curve being dragged
        if (m_isPressed && m_isDragged)
        {
            painter->setPen(H::getAccentPen(1.0));
            painter->drawLine(m_pressPoint * 2.0 - m_currentPoint, m_currentPoint);
        }

        // The nodes: the first a square, the middle ones white circles, the last a filled circle
        for (size_t i = 0; i < m_nodes.size(); ++i)
        {
            const H::NodeMark mark = i == 0 ? H::NodeMark::Square : (i + 1 == m_nodes.size() ? H::NodeMark::FilledCircle : H::NodeMark::Circle);
            H::drawNode(painter, m_nodes[i].point, mark);
        }
    }

    virtual void modelChanged(const PDFContentChange& change) override
    {
        // The drawn path changed by somebody else: an undo or a redo of a node keeps the drawing - the nodes are read
        // again from the path (the owner: every node is one step of Undo), so the next click goes on from its last
        // node; the path is gone (the undo of its AddPath, a delete): back at "no path yet"
        if (m_isExecuting || !m_node.isValid())
        {
            return;
        }
        const bool isRemoved = std::find(change.removedNodes.cbegin(), change.removedNodes.cend(), m_node) != change.removedNodes.cend();
        const bool isTouched = isRemoved || std::find(change.changedNodes.cbegin(), change.changedNodes.cend(), m_node) != change.changedNodes.cend() ||
                               std::find(change.addedNodes.cbegin(), change.addedNodes.cend(), m_node) != change.addedNodes.cend();
        if (!isTouched)
        {
            return;
        }

        m_isPressed = false;
        if (isRemoved || !reloadNodes())
        {
            resetDrawing();
        }
        update();
    }

    /// The path of the nodes in the space of the page (closed: the segment back to the first node and h)
    static PDFContentPath createPath(const std::vector<Node>& nodes, bool isClosed)
    {
        PDFContentPath path;
        if (nodes.empty())
        {
            return path;
        }

        path.moveTo(nodes.front().point);
        for (size_t i = 1; i < nodes.size(); ++i)
        {
            appendSegment(&path, nodes[i - 1], nodes[i]);
        }
        if (isClosed && nodes.size() >= 2)
        {
            if (!(nodes.back().out == nodes.back().point && nodes.front().in == nodes.front().point))
            {
                appendSegment(&path, nodes.back(), nodes.front());
            }
            path.close();
        }
        return path;
    }

private:
    /// A line between two corner nodes, else the curve of their control points
    static void appendSegment(PDFContentPath* path, const Node& from, const Node& to)
    {
        if (from.out == from.point && to.in == to.point)
        {
            path->lineTo(to.point);
        }
        else
        {
            path->curveTo(from.out, to.in, to.point);
        }
    }

    bool isOnFirstNode(const QPointF& scenePoint) const
    {
        const QPointF delta = scenePoint - m_nodes.front().point;
        return std::hypot(delta.x(), delta.y()) <= H::NODE_HIT_DISTANCE * H::getPixelSize(getContext());
    }

    void resetDrawing()
    {
        m_nodes.clear();
        m_node = PDFContentNodeReference();
        m_isDragged = false;
    }

    /// The nodes of the drawing read again from its path (an open path of one subpath and two nodes at least, mapped to
    /// the page); false, when the path is not one the pen draws any more
    bool reloadNodes()
    {
        const PDFContentEditSession* session = getContext()->getSession();
        const PDFContentContainerPointer container = session ? session->getContainer(m_node.container) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(m_node.node) : PDFContentNodePointer();
        const std::optional<QTransform> pageToNode = node && node->getKind() == PDFContentNodeKind::Path ? H::getPageToNodeMatrix(getContext(), m_node) : std::nullopt;
        if (!pageToNode || !pageToNode->isInvertible())
        {
            return false;
        }

        const PDFAppEditContentNodePath nodePath = PDFAppEditContentNodePath::fromPath(node->getData().path).transformed(pageToNode->inverted());
        if (nodePath.subpaths.size() != 1 || nodePath.subpaths.front().isClosed || nodePath.subpaths.front().nodes.size() < 2)
        {
            return false;
        }

        m_nodes.clear();
        for (const PDFAppEditContentNodePath::Node& current : nodePath.subpaths.front().nodes)
        {
            m_nodes.push_back(Node{ current.point, current.in, current.out });
        }
        m_isDragged = false;
        return true;
    }

    /// The path of the nodes as EditPath of the drawn node (in the space of the node)
    PDFContentCommandPointer createEditPath(const std::vector<Node>& nodes, bool isClosed) const
    {
        const std::optional<QTransform> pageToNode = H::getPageToNodeMatrix(getContext(), m_node);
        return pageToNode ? PDFContentShapeCommands::createEditPath(m_node, createPath(nodes, isClosed).transformed(*pageToNode), std::nullopt) : nullptr;
    }

    /// Executes a command of the drawing; false, when it is refused or the tool is gone
    bool executeCommand(const PDFContentCommandPointer& command)
    {
        if (!command)
        {
            return false;
        }
        m_isExecuting = true;
        const bool result = getContext()->execute(command);
        if (!isAlive())
        {
            return false;
        }
        m_isExecuting = false;
        return result;
    }

    void addNode(const Node& node)
    {
        std::vector<Node> nodes = m_nodes;
        nodes.push_back(node);

        if (nodes.size() == 1)
        {
            // One node is no path: a state of the tool
            m_nodes = std::move(nodes);
            update();
            return;
        }

        PDFContentCommandPointer command;
        if (!m_node.isValid())
        {
            // The second node: the path is added (AddPath of the next shape, stroked; a path of the pen is open)
            PDFContentShapeAppearance appearance = PDFAppEditContentShapeTools::getNextShapeAppearance(getContext());
            command = H::createAddPath(getContext(), createPath(nodes, false), appearance);
        }
        else
        {
            command = createEditPath(nodes, false);
        }

        const bool isAdded = !m_node.isValid();
        if (!executeCommand(command))
        {
            if (isAlive())
            {
                update();
            }
            return;
        }

        if (isAdded && !command->getChange().addedNodes.empty())
        {
            m_node = command->getChange().addedNodes.front();
        }
        m_nodes = std::move(nodes);
        update();
    }

    void removeLastNode()
    {
        std::vector<Node> nodes = m_nodes;
        nodes.pop_back();

        if (nodes.size() >= 2 && m_node.isValid())
        {
            if (!executeCommand(createEditPath(nodes, false)))
            {
                return;
            }
        }
        else if (nodes.size() == 1 && m_node.isValid())
        {
            // One node is no path: the path is removed, its first node stays the state of the tool
            if (!executeCommand(PDFContentCommandFactory::createDelete({ m_node })))
            {
                return;
            }
            m_node = PDFContentNodeReference();
        }

        m_nodes = std::move(nodes);
        update();
    }

    /// Ends the drawing (closed: h, one step); then Select, unless Multiple
    void finishDrawing(bool isClosed)
    {
        if (isClosed && m_node.isValid() && m_nodes.size() >= 2 && !executeCommand(createEditPath(m_nodes, true)))
        {
            return;
        }

        resetDrawing();
        endSnap();
        update();
        getController()->finishGesture();
    }

    std::vector<Node> m_nodes;          ///< The nodes drawn so far (of the page)
    PDFContentNodeReference m_node;     ///< The drawn path, once it has two nodes
    bool m_isPressed = false;
    bool m_isDragged = false;
    bool m_hasHover = false;
    bool m_isExecuting = false;         ///< A command of the drawing runs (modelChanged of its own command)
    QPointF m_pressPoint;
    QPointF m_currentPoint;
    QPointF m_hoverPoint;
    Qt::KeyboardModifiers m_modifiers = Qt::NoModifier;
};

// ---------------------------------------------------------------- Freehand

/// The tool Freehand (F; the frame -freehand)
class PDFAppEditContentFreehandTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentFreehandTool)

public:
    using H = PDFAppEditContentShapeToolsHelper;

    explicit PDFAppEditContentFreehandTool(PDFAppEditContentContext* context) :
        PDFAppEditContentTool(context)
    {
    }

    virtual void deactivate() override
    {
        m_isPressed = false;
        m_points.clear();
    }

    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        m_isPressed = true;
        m_points.clear();
        m_points.push_back(scenePoint);
        m_bounds = QRectF(scenePoint, scenePoint);
        update();
    }

    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override
    {
        Q_UNUSED(event);
        // The points of the drag: a point closer than a pixel of the screen to the last one adds nothing to the curve (the
        // smoothing tolerance is a pixel too) and is not taken - the preview stays linear in the length of the drag in
        // pixels, not in the rate of the mouse; at the limit of the core no further point is taken
        if (m_isPressed && addPoint(scenePoint, false))
        {
            update();
        }
    }

    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton || !m_isPressed)
        {
            return;
        }
        addPoint(scenePoint, true);
        m_isPressed = false;

        // The curve is smoothed in the space of the page (the tolerance is pixels of the screen), then added
        const std::vector<QPointF> points = std::exchange(m_points, std::vector<QPointF>());
        PDFContentShapeAppearance appearance = PDFAppEditContentShapeTools::getNextShapeAppearance(getContext());
        appearance.fillColor.reset();
        const PDFContentPath path = PDFContentShapes::createFreehand(points, PDFAppEditContentShapeTools::FREEHAND_TOLERANCE * H::getPixelSize(getContext()));
        update();
        if (path.isEmpty())
        {
            return;
        }

        const PDFContentCommandPointer command = H::createAddPath(getContext(), path, appearance);
        if (command && getContext()->execute(command) && isAlive())
        {
            getController()->finishGesture();
        }
    }

    virtual bool cancel() override
    {
        if (m_isPressed)
        {
            m_isPressed = false;
            m_points.clear();
            update();
            return true;
        }
        return false;
    }

    virtual bool isDragActive() const override { return m_isPressed; }

    virtual QString getStatusText() const override
    {
        return tr("Freehand curve: keep the button pressed and draw · release to finish · the curve is smoothed into a path");
    }

    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override
    {
        PDFAppEditContentToolSelectionInfo info;
        info.badge = tr("New");
        info.title = tr("New freehand curve");
        info.note = tr("Appearance of the next freehand curve. Objects already on the page keep their look.");
        return info;
    }

    virtual QCursor getCursor(const QPointF& scenePoint) const override
    {
        Q_UNUSED(scenePoint);
        return QCursor(Qt::CrossCursor);
    }

    virtual QRectF getPreviewRectangle(qreal pixelSize) const override
    {
        if (m_points.empty())
        {
            return QRectF();
        }
        // The box kept while the points come (no pass over the points per move)
        const qreal margin = 4.0 * pixelSize;
        return m_bounds.adjusted(-margin, -margin, margin, margin);
    }

    /// The points taken so far (tests)
    size_t getPointCount() const { return m_points.size(); }

    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override
    {
        Q_UNUSED(paintContext);
        if (m_points.size() < 2)
        {
            return;
        }
        PDFPainterStateGuard guard(painter);
        painter->setRenderHint(QPainter::Antialiasing);
        QPen pen(H::getThemeColor(PDFThemeColors::AnnotationBlue));
        pen.setCosmetic(true);
        pen.setWidthF(2.0);
        painter->setPen(pen);
        painter->drawPolyline(m_points.data(), int(m_points.size()));
    }

private:
    /// Takes a point of the drag (\p isLast: the release, taken unless it is the last point itself); false, when it was
    /// not taken (closer than a pixel to the last point, or the limit of the core)
    bool addPoint(const QPointF& scenePoint, bool isLast)
    {
        if (m_points.size() >= PDFContentShapes::MAXIMUM_FREEHAND_INPUT_POINTS)
        {
            return false;
        }
        if (!m_points.empty())
        {
            const QPointF delta = scenePoint - m_points.back();
            const qreal distance = std::hypot(delta.x(), delta.y());
            if ((isLast && distance == 0.0) || (!isLast && distance < H::getPixelSize(getContext())))
            {
                return false;
            }
        }
        m_points.push_back(scenePoint);

        // By the coordinates (QRectF::united drops a rectangle without an extent)
        const qreal left = qMin(m_bounds.left(), scenePoint.x());
        const qreal top = qMin(m_bounds.top(), scenePoint.y());
        const qreal right = qMax(m_bounds.right(), scenePoint.x());
        const qreal bottom = qMax(m_bounds.bottom(), scenePoint.y());
        m_bounds = QRectF(QPointF(left, top), QPointF(right, bottom));
        return true;
    }

    bool m_isPressed = false;
    std::vector<QPointF> m_points;      ///< Of the page; at most PDFContentShapes::MAXIMUM_FREEHAND_INPUT_POINTS
    QRectF m_bounds;                    ///< The box of m_points
};

// ---------------------------------------------------------------- entries

/// The tool Pen of the toolbar (N)
class PDFAppEditContentPenToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentPenToolEntry)

public:
    PDFAppEditContentPenToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::PEN, .place = Place::Toolbar, .order = 500,
                                              .translate = &PDFAppEditContentPenToolEntry::tr,
                                              .title = QT_TR_NOOP("Pen"),
                                              .description = QT_TR_NOOP("Click adds a corner, drag adds a curve"),
                                              .iconName = "bezier-pen", .key = QKeySequence(Qt::Key_N) })
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentPenTool>(context); }
    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return PDFAppEditContentShapeToolEntry::getCreationCardIds();
    }
};

/// The tool Freehand of the toolbar (F)
class PDFAppEditContentFreehandToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentFreehandToolEntry)

public:
    PDFAppEditContentFreehandToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::FREEHAND, .place = Place::Toolbar, .order = 600,
                                              .translate = &PDFAppEditContentFreehandToolEntry::tr,
                                              .title = QT_TR_NOOP("Freehand"),
                                              .description = QT_TR_NOOP("Draw a curve with the button pressed"),
                                              .iconName = "freehand-curve", .key = QKeySequence(Qt::Key_F) })
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentFreehandTool>(context); }
    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return PDFAppEditContentShapeToolEntry::getCreationCardIds();
    }
};

// ---------------------------------------------------------------- PDFAppEditContentShapeTools

PDFContentShapeAppearance PDFAppEditContentShapeTools::getNextShapeAppearance(const PDFAppEditContentContext* context)
{
    using Options = PDFAppEditContentOptions;
    using H = PDFAppEditContentShapeToolsHelper;

    PDFContentShapeAppearance appearance;
    const PDFAppEditContentOptions* options = context ? context->getOptions() : nullptr;
    if (!options)
    {
        return appearance;
    }

    if (options->getBool(QString::fromLatin1(Options::NEXT_SHAPE_FILL)))
    {
        appearance.fillColor = H::readColor(options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_FILL_COLOR)));
    }
    if (options->getBool(QString::fromLatin1(Options::NEXT_SHAPE_STROKE)))
    {
        appearance.strokeColor = H::readColor(options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_STROKE_COLOR)));
    }

    bool isValid = false;
    const double lineWidth = options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_WIDTH)).toDouble(&isValid);
    if (isValid && std::isfinite(lineWidth))
    {
        appearance.lineWidth = qBound(0.0, lineWidth, PDFDocumentToolContent::MAXIMUM_NEXT_SHAPE_LINE_WIDTH);
    }
    const double miterLimit = options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_MITER_LIMIT)).toDouble(&isValid);
    if (isValid && std::isfinite(miterLimit))
    {
        appearance.miterLimit = qBound(1.0, miterLimit, PDFDocumentToolContent::MAXIMUM_NEXT_SHAPE_MITER_LIMIT);
    }
    appearance.lineCap = qBound(0, options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_CAP)).toInt(), 2);
    appearance.lineJoin = qBound(0, options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_LINE_JOIN)).toInt(), 2);

    // The dash: the lengths separated by a space (at most 128 non-negative finite numbers, not all zero; the option is
    // at most PDFDocumentToolContent::MAXIMUM_NEXT_SHAPE_TEXT_LENGTH characters)
    std::vector<PDFReal> lengths;
    bool isDashValid = true;
    bool hasLength = false;
    for (const QString& item : options->getValue(QString::fromLatin1(Options::NEXT_SHAPE_DASH)).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts))
    {
        const double length = item.toDouble(&isValid);
        isDashValid = isDashValid && isValid && std::isfinite(length) && length >= 0.0 && lengths.size() < 128;
        hasLength = hasLength || length > 0.0;
        if (!isDashValid)
        {
            break;
        }
        lengths.push_back(length);
    }
    if (isDashValid && (lengths.empty() || hasLength))
    {
        appearance.dash = PDFLineDashPattern(lengths, 0.0);
    }
    return appearance;
}

QString PDFAppEditContentShapeTools::formatSize(const QSizeF& size)
{
    // Whole points in the locale of the user interface (CLAUDE.md: numbers by PDFAppLocale); qRound64 is defined for
    // every finite size of a page
    return tr("%1 × %2 pt").arg(PDFAppLocale::formatNumber(qRound64(std::abs(size.width()))), PDFAppLocale::formatNumber(qRound64(std::abs(size.height()))));
}

size_t PDFAppEditContentShapeTools::getFreehandPointCount(const PDFAppEditContentTool* tool)
{
    const PDFAppEditContentFreehandTool* freehand = dynamic_cast<const PDFAppEditContentFreehandTool*>(tool);
    return freehand ? freehand->getPointCount() : 0;
}

void PDFAppEditContentShapeTools::registerParts(PDFAppEditContentRegistry* registry)
{
    PDFAppEditContentShapeToolEntry::registerAll(registry);
    registry->addTool(std::make_unique<PDFAppEditContentPenToolEntry>());
    registry->addTool(std::make_unique<PDFAppEditContentFreehandToolEntry>());
}

}   // namespace pdf
