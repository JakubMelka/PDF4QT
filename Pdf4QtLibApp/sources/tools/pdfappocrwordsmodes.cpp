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

#include "pdfappocrwordsmodes.h"
#include "pdfapplocale.h"
#include "pdfappocrsnippet.h"
#include "pdfappocrwords.h"
#include "pdfappocrwordmarks.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemeiconengine.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineF>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QVBoxLayout>

#include <cmath>

namespace pdf
{

/// The pure functions of the modes of the words
class PDFAppOcrWordsModesHelper
{
public:
    PDFAppOcrWordsModesHelper() = delete;

    /// A length of the page space of \p pixels pixels of the view at the transform
    static qreal getPageLength(const QTransform& pageToView, qreal pixels)
    {
        const qreal scale = std::sqrt(std::abs(pageToView.determinant()));
        return scale > 0.0 && std::isfinite(scale) ? pixels / scale : 0.0;
    }

    /// The vector of the page space of a step of the view (dx, dy pixels)
    static QPointF getPageStep(const QTransform& pageToView, const QPointF& viewStep)
    {
        if (!pageToView.isInvertible())
        {
            return QPointF();
        }
        const QTransform viewToPage = pageToView.inverted();
        return viewToPage.map(viewStep) - viewToPage.map(QPointF(0.0, 0.0));
    }

    /// The arrow keys of the view as a step (dx, dy) of one pixel; null for another key
    static QPointF getArrowStep(int key)
    {
        switch (key)
        {
            case Qt::Key_Left:
                return QPointF(-1.0, 0.0);
            case Qt::Key_Right:
                return QPointF(1.0, 0.0);
            case Qt::Key_Up:
                return QPointF(0.0, -1.0);
            case Qt::Key_Down:
                return QPointF(0.0, 1.0);
            default:
                break;
        }
        return QPointF();
    }

    /// The unit vectors of the frame of the quad: along its writing direction, and towards its top
    static void getFrame(const PDFOCRQuad& quad, QPointF* along, QPointF* up)
    {
        const QPointF direction = quad.direction();
        QPointF normal(-direction.y(), direction.x());
        if (QPointF::dotProduct(normal, quad.points[3] - quad.points[0]) < 0.0)
        {
            normal = -normal;
        }
        *along = direction;
        *up = normal;
    }

    /// The translation of the quad limited so that its bounding box does not leave the bounds (R11b-9): a box partly
    /// outside already only moves towards the inside, a box larger than the bounds does not move in that direction
    static QPointF limitTranslation(const PDFOCRQuad& quad, const QPointF& delta, const QRectF& bounds)
    {
        if (bounds.isEmpty() || !quad.isValid())
        {
            return delta;
        }

        const QRectF box = quad.boundingRect();
        const qreal lowX = qMin<qreal>(bounds.left() - box.left(), 0.0);
        const qreal highX = qMax<qreal>(bounds.right() - box.right(), 0.0);
        const qreal lowY = qMin<qreal>(bounds.top() - box.top(), 0.0);
        const qreal highY = qMax<qreal>(bounds.bottom() - box.bottom(), 0.0);
        return QPointF(qBound(lowX, delta.x(), highX), qBound(lowY, delta.y(), highY));
    }

    /// The point inside of the bounds
    static QPointF limitPoint(const QPointF& point, const QRectF& bounds)
    {
        return bounds.isEmpty() ? point : QPointF(qBound(bounds.left(), point.x(), bounds.right()), qBound(bounds.top(), point.y(), bounds.bottom()));
    }

    /// Every corner of the quad inside of the bounds (a box of a rotated word, whose corner was dragged to the edge)
    static PDFOCRQuad limitQuad(const PDFOCRQuad& quad, const QRectF& bounds)
    {
        PDFOCRQuad result = quad;
        for (QPointF& point : result.points)
        {
            point = limitPoint(point, bounds);
        }
        return result;
    }

    /// The pen of the rubber band and of the box being edited (accent; dashed for the band)
    static QPen getAccentPen(bool isDashed)
    {
        QPen pen(PDFStylePainter::color(PDFThemeColors::BorderFocus), 1.5, isDashed ? Qt::DashLine : Qt::SolidLine);
        pen.setCosmetic(true);
        return pen;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrEditBoxMode
// -------------------------------------------------------------------------

PDFAppOcrEditBoxMode::PDFAppOcrEditBoxMode(PDFAppOcrCanvasWords* words) :
    m_words(words),
    m_arbiter(words ? words->getArbiter() : nullptr)
{

}

PDFAppOcrEditBoxMode::~PDFAppOcrEditBoxMode()
{
    // The rule of the two sides: the arbiter forgets the mode while it is there
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->forgetMode(this);
    }
}

void PDFAppOcrEditBoxMode::setWord(PDFInteger pageIndex, int wordId)
{
    m_pageIndex = pageIndex;
    m_wordId = wordId;
}

QString PDFAppOcrEditBoxMode::getId() const
{
    return QString::fromLatin1(MODE_ID);
}

QString PDFAppOcrEditBoxMode::getHint() const
{
    // Frame convert-ocr-review-edit-box: the status of the mode
    return PDFAppOcrWordTexts::getEditBoxHint(m_wordText);
}

QString PDFAppOcrEditBoxMode::getHelpText() const
{
    return PDFAppOcrWordTexts::getEditBoxHelp();
}

void PDFAppOcrEditBoxMode::activate()
{
    m_drag = Drag::None;
    m_dragQuad.reset();
    m_writtenStepCount = 0;
    readQuad();
}

void PDFAppOcrEditBoxMode::deactivate()
{
    // A drag in progress is dropped: nothing is written
    m_drag = Drag::None;
    m_dragCorner = -1;
    m_dragQuad.reset();
}

bool PDFAppOcrEditBoxMode::readQuad()
{
    PDFOCRDocumentState* state = m_words ? m_words->getState() : nullptr;
    const PDFOCRPageResult* result = state ? state->getSession()->getPage(m_pageIndex) : nullptr;
    const PDFOCRWord* word = result ? result->findWord(m_wordId) : nullptr;
    if (!word || !word->quad.isValid())
    {
        m_quad = PDFOCRQuad();
        m_wordText.clear();
        return false;
    }

    m_quad = word->quad;
    m_wordText = word->text;
    return true;
}

bool PDFAppOcrEditBoxMode::writeQuad(const PDFOCRQuad& quad)
{
    PDFOCRDocumentState* state = m_words ? m_words->getState() : nullptr;
    if (!state || !quad.isValid() || quad == m_quad)
    {
        return false;
    }

    // The guard of the page, then ONE edit of the session (one undo step)
    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(state).getPageEditGuard(m_pageIndex);
    if (!guard.isDone())
    {
        m_words->showRefusal(guard.reason);
        return false;
    }

    // A box with no part on the page is refused with the reason (R11b-9; a move never leaves the page)
    const QRectF bounds = m_words->getPageBounds(m_pageIndex);
    if (!bounds.isEmpty() && !quad.boundingRect().intersects(bounds))
    {
        m_words->showRefusal(PDFAppOcrWordTexts::getOutsideOfPageText());
        return false;
    }

    PDFAppOcrCanvasWords* words = m_words;
    const QPointer<PDFAppOcrCanvasWords> guardOfWords(words);
    if (!state->getSession()->setWordQuad(m_pageIndex, m_wordId, quad))
    {
        if (guardOfWords)
        {
            words->showRefusal(PDFAppOcrWordTexts::getWordGoneText());
        }
        return false;
    }
    if (!guardOfWords)
    {
        return true;
    }

    ++m_writtenStepCount;
    readQuad();
    return true;
}

PDFOCRQuad PDFAppOcrEditBoxMode::moveCorner(const PDFOCRQuad& quad, int corner, const QPointF& point, qreal minimumSize)
{
    if (corner < 0 || corner > 3 || !quad.isValid())
    {
        return quad;
    }

    // The frame of the word: x along its writing direction from its corner 0, y towards its top
    QPointF along;
    QPointF up;
    PDFAppOcrWordsModesHelper::getFrame(quad, &along, &up);
    const QPointF origin = quad.points[0];
    const qreal width = QPointF::dotProduct(quad.points[1] - origin, along);
    const qreal height = QPointF::dotProduct(quad.points[3] - origin, up);
    const QPointF moved(QPointF::dotProduct(point - origin, along), QPointF::dotProduct(point - origin, up));

    // The corners 0 bottom-left, 1 bottom-right, 2 top-right, 3 top-left; the opposite one stays
    qreal left = 0.0;
    qreal right = width;
    qreal bottom = 0.0;
    qreal top = height;
    const qreal size = qMax<qreal>(0.0, minimumSize);
    if (corner == 0 || corner == 3)
    {
        left = qMin(moved.x(), right - size);
    }
    else
    {
        right = qMax(moved.x(), left + size);
    }
    if (corner == 0 || corner == 1)
    {
        bottom = qMin(moved.y(), top - size);
    }
    else
    {
        top = qMax(moved.y(), bottom + size);
    }

    PDFOCRQuad result;
    result.points[0] = origin + along * left + up * bottom;
    result.points[1] = origin + along * right + up * bottom;
    result.points[2] = origin + along * right + up * top;
    result.points[3] = origin + along * left + up * top;
    return result;
}

bool PDFAppOcrEditBoxMode::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_words || pointer.pageIndex != m_pageIndex || !m_quad.isValid())
    {
        return false;
    }

    // A handle (the hit provider of the handles) moves its corner; the inside of the box moves it
    const PDFAppOcrCanvasHit handle = m_words->hitHandle(pointer.pageIndex, pointer.pagePoint, pointer.tolerance);
    if (handle.kind == PDFAppOcrHitKind::Handle)
    {
        m_drag = Drag::Corner;
        m_dragCorner = handle.id;
    }
    else if (PDFAppOcrCanvasWords::getDistance(m_quad, pointer.pagePoint) <= pointer.tolerance)
    {
        m_drag = Drag::Move;
        m_dragCorner = -1;
    }
    else
    {
        return false;
    }

    m_pressPoint = pointer.pagePoint;
    m_pressViewPoint = pointer.viewPoint;
    m_minimumSize = PDFAppOcrWordsModesHelper::getPageLength(pointer.pageToView, PDFAppOcrCanvasWords::MINIMUM_DRAG_SIZE);
    m_dragQuad = m_quad;
    return true;
}

bool PDFAppOcrEditBoxMode::mouseMove(const PDFAppOcrCanvasPointer& pointer)
{
    if (m_drag == Drag::None || pointer.pageIndex != m_pageIndex)
    {
        return false;
    }

    m_dragQuad = getDraggedQuad(pointer.pagePoint);
    if (PDFAppOcrCanvasPart* canvas = m_words ? m_words->getCanvas() : nullptr; canvas && canvas->getCanvasView())
    {
        canvas->getCanvasView()->update();
    }
    return true;
}

bool PDFAppOcrEditBoxMode::mouseRelease(const PDFAppOcrCanvasPointer& pointer)
{
    if (m_drag == Drag::None)
    {
        return false;
    }

    // A finished drag is ONE step; a release within the drag distance moved nothing
    const bool isMoved = (pointer.viewPoint - m_pressViewPoint).manhattanLength() >= QApplication::startDragDistance();
    const PDFOCRQuad quad = getDraggedQuad(pointer.pagePoint);
    m_drag = Drag::None;
    m_dragCorner = -1;
    m_dragQuad.reset();
    if (PDFAppOcrCanvasPart* canvas = m_words ? m_words->getCanvas() : nullptr; canvas && canvas->getCanvasView())
    {
        canvas->getCanvasView()->update();
    }

    // The last call: the edit runs the slots of the state
    if (isMoved && pointer.pageIndex == m_pageIndex)
    {
        writeQuad(quad);
    }
    return true;
}

PDFOCRQuad PDFAppOcrEditBoxMode::getDraggedQuad(const QPointF& pagePoint) const
{
    // The box stays on the page (R11b-9): a move stops at the edge, a corner is held inside of the page
    const QRectF bounds = m_words ? m_words->getPageBounds(m_pageIndex) : QRectF();
    if (m_drag == Drag::Move)
    {
        return m_quad.translated(PDFAppOcrWordsModesHelper::limitTranslation(m_quad, pagePoint - m_pressPoint, bounds));
    }
    const PDFOCRQuad quad = moveCorner(m_quad, m_dragCorner, PDFAppOcrWordsModesHelper::limitPoint(pagePoint, bounds), m_minimumSize);
    return PDFAppOcrWordsModesHelper::limitQuad(quad, bounds);
}

void PDFAppOcrEditBoxMode::cancelPointer()
{
    // The drag ends without its release: nothing is written
    m_drag = Drag::None;
    m_dragCorner = -1;
    m_dragQuad.reset();
}

bool PDFAppOcrEditBoxMode::isKeyWanted(const QKeyEvent* event) const
{
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier | Qt::ControlModifier);
    if (modifiers != Qt::NoModifier)
    {
        return false;
    }

    // Enter ends the mode, the arrows move (Ctrl: resize) the box
    const bool isPlain = (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    return ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && isPlain) || !PDFAppOcrWordsModesHelper::getArrowStep(event->key()).isNull();
}

bool PDFAppOcrEditBoxMode::keyPress(QKeyEvent* event)
{
    if (!m_words || !isKeyWanted(event))
    {
        return false;
    }

    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        // Enter confirms: the box is written already, the mode ends (the last call)
        m_words->endMode();
        return true;
    }

    // An arrow: a pixel of the view (Shift: ten) in the direction of the view; Ctrl moves the top
    // and the trailing edge (the corner 2) - each press one step
    const PDFAppOcrCanvasPart* canvas = m_words->getCanvas();
    const std::optional<QTransform> pageToView = canvas ? canvas->getLeadingPageToView() : std::nullopt;
    if (!pageToView || m_drag != Drag::None || !readQuad())
    {
        return true;
    }

    const qreal pixels = (event->modifiers() & Qt::ShiftModifier) ? 10.0 : 1.0;
    const QPointF viewStep = PDFAppOcrWordsModesHelper::getArrowStep(event->key()) * pixels;
    const QRectF bounds = m_words->getPageBounds(m_pageIndex);
    PDFOCRQuad quad;
    if (event->modifiers() & Qt::ControlModifier)
    {
        // Right / Up grow the box in the frame of the word, Left / Down shrink it; the corner stays on the page
        QPointF along;
        QPointF up;
        PDFAppOcrWordsModesHelper::getFrame(m_quad, &along, &up);
        const qreal step = PDFAppOcrWordsModesHelper::getPageLength(*pageToView, pixels);
        const QPointF growth = event->key() == Qt::Key_Right ? along * step : event->key() == Qt::Key_Left ? -along * step : event->key() == Qt::Key_Up ? up * step : -up * step;
        const QPointF corner = PDFAppOcrWordsModesHelper::limitPoint(m_quad.points[2] + growth, bounds);
        quad = PDFAppOcrWordsModesHelper::limitQuad(moveCorner(m_quad, 2, corner, PDFAppOcrWordsModesHelper::getPageLength(*pageToView, PDFAppOcrCanvasWords::MINIMUM_DRAG_SIZE)), bounds);
    }
    else
    {
        // A move stops at the edge of the page: a key (or its auto-repeat) beyond it writes no step (R11b-9)
        quad = m_quad.translated(PDFAppOcrWordsModesHelper::limitTranslation(m_quad, PDFAppOcrWordsModesHelper::getPageStep(*pageToView, viewStep), bounds));
    }

    // The last call
    writeQuad(quad);
    return true;
}

void PDFAppOcrEditBoxMode::paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const
{
    const PDFOCRQuad& quad = getQuad();
    if (!painter || pageIndex != m_pageIndex || !quad.isValid())
    {
        return;
    }

    // The box (the mark of the selected word) with the four handles at its corners
    const QPolygonF polygon = pageToView.map(quad.toPolygon());
    PDFAppOcrWordMarks::paintSelectedWord(painter, polygon);

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    const qreal half = PDFAppOcrCanvasWords::HANDLE_SIZE * 0.5;
    for (const QPointF& corner : polygon)
    {
        const QRectF handle(corner.x() - half, corner.y() - half, PDFAppOcrCanvasWords::HANDLE_SIZE, PDFAppOcrCanvasWords::HANDLE_SIZE);
        PDFStylePainter::fill(painter, handle, PDFStylePainter::Radii(1), PDFThemeColors::BgSurface);
        PDFStylePainter::strokeInside(painter, handle, PDFStylePainter::Radii(1), PDFThemeColors::BorderFocus, 1.5);
    }
}

Qt::CursorShape PDFAppOcrEditBoxMode::getCursorShape() const
{
    return Qt::SizeAllCursor;
}

// -------------------------------------------------------------------------
// PDFAppOcrTextLineMode
// -------------------------------------------------------------------------

PDFAppOcrTextLineMode::PDFAppOcrTextLineMode(PDFAppOcrCanvasWords* words) :
    m_words(words),
    m_arbiter(words ? words->getArbiter() : nullptr)
{

}

PDFAppOcrTextLineMode::~PDFAppOcrTextLineMode()
{
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->forgetMode(this);
    }
}

QString PDFAppOcrTextLineMode::getId() const
{
    return QString::fromLatin1(MODE_ID);
}

QString PDFAppOcrTextLineMode::getHint() const
{
    return PDFAppOcrWordTexts::getTextLineHint();
}

QString PDFAppOcrTextLineMode::getHelpText() const
{
    return PDFAppOcrWordTexts::getTextLineHelp();
}

void PDFAppOcrTextLineMode::activate()
{
    m_start.reset();
    m_pendingQuad.reset();
}

void PDFAppOcrTextLineMode::deactivate()
{
    // The band in progress is dropped: nothing is written
    m_start.reset();
    m_pendingQuad.reset();
}

PDFOCRQuad PDFAppOcrTextLineMode::createQuad(const QRectF& viewRect, const QTransform& pageToView)
{
    if (!pageToView.isInvertible())
    {
        return PDFOCRQuad();
    }

    // The line reads along the screen: its baseline is the bottom of the rectangle of the view
    const QTransform viewToPage = pageToView.inverted();
    PDFOCRQuad quad;
    quad.points[0] = viewToPage.map(viewRect.bottomLeft());
    quad.points[1] = viewToPage.map(viewRect.bottomRight());
    quad.points[2] = viewToPage.map(viewRect.topRight());
    quad.points[3] = viewToPage.map(viewRect.topLeft());
    return quad;
}

bool PDFAppOcrTextLineMode::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_words || pointer.pageIndex != m_pageIndex || pointer.pageIndex < 0 || m_pendingQuad)
    {
        return false;
    }

    m_start = pointer.pagePoint;
    m_end = pointer.pagePoint;
    return true;
}

bool PDFAppOcrTextLineMode::mouseMove(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_start || pointer.pageIndex != m_pageIndex)
    {
        return false;
    }

    m_end = pointer.pagePoint;
    if (PDFAppOcrCanvasPart* canvas = m_words ? m_words->getCanvas() : nullptr; canvas && canvas->getCanvasView())
    {
        canvas->getCanvasView()->update();
    }
    return true;
}

bool PDFAppOcrTextLineMode::mouseRelease(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_start)
    {
        return false;
    }

    // The rectangle of the view between the press and the release (the pane of the press maps both), cut to the page
    // (R11b-9: a band drawn into the track around the page adds no line outside of it)
    const QPointF start = *m_start;
    m_start.reset();
    const QRectF drawnRect = QRectF(pointer.pageToView.map(start), pointer.pageToView.map(pointer.pagePoint)).normalized();
    const QRectF bounds = m_words ? m_words->getPageBounds(m_pageIndex) : QRectF();
    const QRectF viewRect = bounds.isEmpty() ? drawnRect : drawnRect.intersected(pointer.pageToView.mapRect(bounds));
    if (PDFAppOcrCanvasPart* canvas = m_words ? m_words->getCanvas() : nullptr; canvas && canvas->getCanvasView())
    {
        canvas->getCanvasView()->update();
    }
    if (pointer.pageIndex != m_pageIndex)
    {
        return true;
    }

    // A rectangle entirely outside of the page is refused with the reason; one too small is dropped; the drawing goes on
    if (viewRect.isEmpty() && drawnRect.width() >= PDFAppOcrCanvasWords::MINIMUM_DRAG_SIZE && drawnRect.height() >= PDFAppOcrCanvasWords::MINIMUM_DRAG_SIZE)
    {
        if (m_words)
        {
            m_words->showRefusal(PDFAppOcrWordTexts::getOutsideOfPageText());
        }
        return true;
    }
    if (viewRect.width() < PDFAppOcrCanvasWords::MINIMUM_DRAG_SIZE || viewRect.height() < PDFAppOcrCanvasWords::MINIMUM_DRAG_SIZE)
    {
        return true;
    }

    const PDFOCRQuad quad = createQuad(viewRect, pointer.pageToView);
    if (!quad.isValid() || !m_words)
    {
        return true;
    }

    // The last call: the text of the line is asked (the rectangle stays drawn)
    m_pendingQuad = quad;
    m_words->requestTextLine(m_pageIndex, quad);
    return true;
}

void PDFAppOcrTextLineMode::cancelPointer()
{
    m_start.reset();
}

void PDFAppOcrTextLineMode::paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const
{
    if (!painter || pageIndex != m_pageIndex)
    {
        return;
    }

    // The rubber band (accent, dashed) of the drag, or the rectangle waiting for its text
    QPolygonF polygon;
    if (m_start)
    {
        polygon = QPolygonF(QRectF(pageToView.map(*m_start), pageToView.map(m_end)).normalized());
    }
    else if (m_pendingQuad)
    {
        polygon = pageToView.map(m_pendingQuad->toPolygon());
    }
    if (polygon.isEmpty())
    {
        return;
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    QColor fill = PDFStylePainter::color(PDFThemeColors::BorderFocus);
    fill.setAlpha(30);
    painter->setPen(PDFAppOcrWordsModesHelper::getAccentPen(true));
    painter->setBrush(fill);
    painter->drawPolygon(polygon);
}

Qt::CursorShape PDFAppOcrTextLineMode::getCursorShape() const
{
    return Qt::CrossCursor;
}

// -------------------------------------------------------------------------
// PDFAppOcrInsertWordDialog
// -------------------------------------------------------------------------

PDFAppOcrInsertWordDialog::PDFAppOcrInsertWordDialog(const QString& wordText, int lineNumber, int blockNumber, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, tr("Insert a word after “%1”").arg(wordText),
              tr("The new word is added to line %1 of block %2. Its box is estimated; adjust it with Edit box.").arg(PDFAppLocale::formatNumber(lineNumber), PDFAppLocale::formatNumber(blockNumber)),
              WIDTH, parent)
{
    setObjectName(QStringLiteral("ocrInsertWordDialog"));

    QWidget* fieldWidget = new QWidget(this);
    QVBoxLayout* fieldLayout = new QVBoxLayout(fieldWidget);
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(6);
    const QString label = tr("Text of the missing word");
    fieldLayout->addWidget(createFieldLabel(label, fieldWidget));
    m_field = new PDFLineEdit(fieldWidget);
    m_field->setObjectName(QStringLiteral("ocrInsertWordText"));
    m_field->setAccessibleName(label);
    m_field->setMaxLength(PDFOCRValidator::MaximumTextLength);
    fieldLayout->addWidget(m_field);
    addContent(fieldWidget);

    m_cancelButton = addActionButton(tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrInsertWordCancel"));
    m_insertButton = addActionButton(tr("Insert Word"), true, false);
    m_insertButton->setObjectName(QStringLiteral("ocrInsertWordInsert"));
    m_insertButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("plus")));

    // Children: plain connections. Enter clicks the default button (QDialog::keyPressEvent).
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrInsertWordDialog::reject);
    connect(m_insertButton.data(), &QPushButton::clicked, this, &PDFAppOcrInsertWordDialog::onInsertClicked);
    connect(m_field.data(), &QLineEdit::textChanged, this, &PDFAppOcrInsertWordDialog::onTextChanged);
    onTextChanged();
    m_field->setFocus();
}

PDFAppOcrInsertWordDialog::~PDFAppOcrInsertWordDialog() = default;

QString PDFAppOcrInsertWordDialog::getText() const
{
    return m_field ? m_field->text().trimmed() : QString();
}

bool PDFAppOcrInsertWordDialog::isValidWord(const QString& text)
{
    // One word: no white space inside, a text the session takes
    const QString word = text.trimmed();
    if (word.isEmpty() || word.size() > PDFOCRValidator::MaximumTextLength || !PDFOCRValidator::isValidText(word))
    {
        return false;
    }
    for (const QChar character : word)
    {
        if (character.isSpace())
        {
            return false;
        }
    }
    return true;
}

void PDFAppOcrInsertWordDialog::onTextChanged()
{
    if (m_insertButton)
    {
        m_insertButton->setEnabled(isValidWord(getText()));
    }
}

void PDFAppOcrInsertWordDialog::onInsertClicked()
{
    if (isValidWord(getText()))
    {
        accept();
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrTextLineDialog
// -------------------------------------------------------------------------

PDFAppOcrTextLineDialog::PDFAppOcrTextLineDialog(PDFInteger pageIndex, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, tr("Add text line"),
              tr("A missing line in the drawn rectangle on page %1. Its geometry is estimated and can be adjusted with Edit box.").arg(PDFAppLocale::formatNumber(pageIndex + 1)),
              WIDTH, parent)
{
    setObjectName(QStringLiteral("ocrTextLineDialog"));

    // Frame 73: the image of the drawn area above the field (the words part gives the snippet; B7)
    PDFAppOcrWordSnippetView* snippetView = new PDFAppOcrWordSnippetView(PDFAppOcrWordSnippetView::AREA_HEIGHT, this);
    snippetView->setObjectName(QStringLiteral("ocrTextLineSnippet"));
    snippetView->setAccessibleName(tr("Image of the drawn area"));
    m_snippetView = snippetView;
    addContent(snippetView);

    QWidget* fieldWidget = new QWidget(this);
    QVBoxLayout* fieldLayout = new QVBoxLayout(fieldWidget);
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(6);
    const QString label = tr("Text of the line");
    fieldLayout->addWidget(createFieldLabel(label, fieldWidget));
    m_field = new PDFLineEdit(fieldWidget);
    m_field->setObjectName(QStringLiteral("ocrTextLineText"));
    m_field->setAccessibleName(label);
    m_field->setMaxLength(PDFOCRValidator::MaximumTextLength);
    fieldLayout->addWidget(m_field);
    addContent(fieldWidget);

    m_cancelButton = addActionButton(tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrTextLineCancel"));
    m_addButton = addActionButton(tr("Add Line"), true, false);
    m_addButton->setObjectName(QStringLiteral("ocrTextLineAdd"));
    m_addButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("plus")));

    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrTextLineDialog::reject);
    connect(m_addButton.data(), &QPushButton::clicked, this, &PDFAppOcrTextLineDialog::onAddClicked);
    connect(m_field.data(), &QLineEdit::textChanged, this, &PDFAppOcrTextLineDialog::onTextChanged);
    onTextChanged();
    m_field->setFocus();
}

PDFAppOcrTextLineDialog::~PDFAppOcrTextLineDialog() = default;

PDFAppOcrWordSnippetView* PDFAppOcrTextLineDialog::getSnippetView() const
{
    return m_snippetView.data();
}

QString PDFAppOcrTextLineDialog::getText() const
{
    return m_field ? m_field->text().simplified() : QString();
}

bool PDFAppOcrTextLineDialog::isValidLine(const QString& text)
{
    const QString line = text.simplified();
    return !line.isEmpty() && line.size() <= PDFOCRValidator::MaximumTextLength && PDFOCRValidator::isValidText(line);
}

void PDFAppOcrTextLineDialog::onTextChanged()
{
    if (m_addButton)
    {
        m_addButton->setEnabled(isValidLine(getText()));
    }
}

void PDFAppOcrTextLineDialog::onAddClicked()
{
    if (isValidLine(getText()))
    {
        accept();
    }
}

}   // namespace pdf

#include "moc_pdfappocrwordsmodes.cpp"
