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

#include "pdfcontenttype3outline.h"
#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfimage.h"
#include "pdfmeshqualitysettings.h"
#include "pdfoperationcontrol.h"
#include "pdfpagecontentprocessor.h"

#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QWeakPointer>

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <vector>

namespace pdf
{

/// The processor of PDFContentType3OutlineCollector: runs one glyph procedure at a time and
/// collects what it paints (the header of pdfcontenttype3outline.h). It cancels its own processing
/// (PDFOperationControl), when the glyph keeps the cell.
class PDFContentType3OutlineProcessor : public PDFPageContentProcessor, public PDFOperationControl
{
public:
    explicit PDFContentType3OutlineProcessor(const PDFPage* page, const PDFDocument* document, const PDFCMS* cms);
    virtual ~PDFContentType3OutlineProcessor() override = default;

    PDFContentType3OutlineGlyph collect(const PDFType3Font& font, unsigned int code, const PDFObject& inheritedResources, size_t workLimit);

    virtual bool isOperationCanceled() const override { return m_stop != Stop::None; }

protected:
    virtual void performInterceptInstruction(Operator currentOperator, ProcessOrder processOrder, const QByteArray& operatorAsText) override;
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override;
    virtual bool isOriginalImageRequired(const PDFStream* stream, PDFObjectReference reference) override;
    virtual bool performOriginalImagePainting(const PDFImage& image, const PDFStream* stream, PDFObjectReference reference) override;
    virtual void performSaveGraphicState(ProcessOrder order) override;
    virtual void performRestoreGraphicState(ProcessOrder order) override;
    virtual bool isTextIgnored() const override { return true; }

private:
    /// What the first operator of the procedure declared (Table 111)
    enum class Kind
    {
        Unknown,        ///< Neither d0 nor d1 (yet): treated as d0
        ShapeAndColor,  ///< d0
        ShapeOnly       ///< d1: the color operators are ignored
    };

    /// Why the processing stopped (the first reason stays)
    enum class Stop
    {
        None,
        Colored,
        Refused,
        OverBudget
    };

    void stop(Stop reason);

    /// Counts work; above the limit of the glyph the glyph is refused, above the rest of the budget of the query it is over the budget
    void addWork(size_t units);

    /// An operator, which sets a color (or a color-related parameter): ignored by d1, a colored glyph of d0
    void addColorOperator();

    /// A painted shape in the glyph space
    void addShape(QPainterPath shape);

    /// The outline of the stroke of a path of the user space
    void addStroke(const QPainterPath& path);

    /// The runs of the painted samples of an image mask (Format_Alpha8) under the CTM
    void addMask(const QImage& mask);

    /// The box of a shape is inside of every clip in effect
    bool isInsideClips(const QRectF& box) const;

    /// \p path is a rectangle with the edges along the axes (\p rectangle its box)
    static bool isAxisRectangle(const QPainterPath& path, QRectF* rectangle);

    static bool isFinite(const QRectF& rectangle);

    /// The shapes as one outline; an empty path, when the glyph keeps the cell
    QPainterPath createOutline();

    Kind m_kind = Kind::Unknown;
    Stop m_stop = Stop::None;
    size_t m_work = 0;
    size_t m_workLimit = 0;
    size_t m_elementCount = 0;
    bool m_isStroked = false;
    bool m_usesResources = false;
    int m_saveDepth = 0;
    PDFInteger m_lastLevel = -1;
    std::vector<int> m_levelDepths;                     ///< The save depth at the beginning of the content of each nesting level
    std::vector<QPainterPath> m_shapes;                 ///< In the glyph space
    std::vector<QPainterPath> m_clips;                  ///< The clips in effect, in the glyph space
    std::vector<std::vector<QPainterPath>> m_clipStack; ///< The clips of the saved states
    std::set<PDFObjectReference> m_visitedForms;        ///< The forms of the glyph (one visited set for the whole glyph)
};

/// The storage of PDFContentType3OutlineCache
class PDFContentType3OutlineCacheData
{
public:
    struct Key
    {
        const PDFFont* font = nullptr;
        const PDFDocument* document = nullptr;
        unsigned int code = 0;

        bool operator<(const Key& other) const { return std::tie(font, document, code) < std::tie(other.font, other.document, other.code); }
    };

    struct Entry
    {
        QWeakPointer<PDFFont> font;     ///< Null, when the font no longer lives (the entry is stale)
        PDFContentType3OutlineGlyph glyph;
        quint64 sequence = 0;
    };

    static PDFContentType3OutlineCacheData& getInstance();

    /// Removes an entry (the mutex is locked)
    void erase(std::map<Key, Entry>::iterator it);

    /// Makes room for \p elementCount elements: the stale entries, then the oldest ones (the mutex is locked)
    void makeRoom(size_t elementCount);

    QMutex mutex;
    std::map<Key, Entry> entries;
    std::deque<std::pair<Key, quint64>> order;          ///< The insertion order (an item of a removed or replaced entry is skipped)
    size_t elementCount = 0;
    quint64 sequence = 0;
};

PDFContentType3OutlineProcessor::PDFContentType3OutlineProcessor(const PDFPage* page, const PDFDocument* document, const PDFCMS* cms) :
    PDFPageContentProcessor(page, document, nullptr, nullptr, cms, nullptr, QTransform(), PDFMeshQualitySettings())
{
    setOperationControl(this);
}

PDFContentType3OutlineGlyph PDFContentType3OutlineProcessor::collect(const PDFType3Font& font, unsigned int code, const PDFObject& inheritedResources, size_t workLimit)
{
    m_kind = Kind::Unknown;
    m_stop = Stop::None;
    m_work = 0;
    m_workLimit = workLimit;
    m_elementCount = 0;
    m_isStroked = false;
    m_usesResources = false;
    m_saveDepth = 0;
    m_lastLevel = -1;
    m_levelDepths.clear();
    m_shapes.clear();
    m_clips.clear();
    m_clipStack.clear();
    m_visitedForms.clear();

    PDFContentType3OutlineGlyph result;

    // 9.6.4 b): a code without a procedure paints nothing; the brief keeps its cell
    const QByteArray* content = font.getContentStream(int(code));
    const QTransform& fontMatrix = font.getFontMatrix();
    const bool isMatrixFinite = std::isfinite(fontMatrix.m11()) && std::isfinite(fontMatrix.m12()) && std::isfinite(fontMatrix.m21()) &&
                                std::isfinite(fontMatrix.m22()) && std::isfinite(fontMatrix.dx()) && std::isfinite(fontMatrix.dy());
    if (!content || !isMatrixFinite || !fontMatrix.isInvertible())
    {
        return result;
    }

    // 9.6.4 d): the resources of the font, else those of the content, which shows the text (NOTES.txt 7.8.3)
    const bool hasOwnResources = !font.getResources().isNull();
    const PDFObject& resources = hasOwnResources ? font.getResources() : inheritedResources;

    initializeProcessor();
    try
    {
        // d1 (9.6.4, Table 111): the color operators are ignored - the processor ignores them inside
        // of the guard, so the shapes are painted by performPathPainting also when a procedure sets a
        // pattern. Of d0 a color operator makes a colored glyph (addColorOperator) and ends the work.
        PDFUncoloredTilingPatternGuard guard(this);
        processForm(QTransform(), QRectF(), resources, PDFObject(), *content, -1);
    }
    catch (const PDFException&)
    {
        stop(Stop::Refused);
    }
    catch (const PDFRendererException&)
    {
        stop(Stop::Refused);
    }

    QPainterPath outline;
    if (m_stop == Stop::None)
    {
        outline = createOutline();
    }

    result.work = m_work;
    result.isCacheable = m_stop != Stop::OverBudget && (hasOwnResources || !m_usesResources);
    switch (m_stop)
    {
        case Stop::None:
            result.status = PDFContentType3OutlineGlyph::Status::Outline;
            result.elementCount = size_t(outline.elementCount());
            result.outline = std::make_shared<const PDFGlyphOutline>(outline);
            break;

        case Stop::Colored:
            result.status = PDFContentType3OutlineGlyph::Status::Colored;
            break;

        case Stop::Refused:
            result.status = PDFContentType3OutlineGlyph::Status::Refused;
            break;

        case Stop::OverBudget:
            result.status = PDFContentType3OutlineGlyph::Status::OverBudget;
            break;
    }
    return result;
}

void PDFContentType3OutlineProcessor::stop(Stop reason)
{
    if (m_stop == Stop::None)
    {
        m_stop = reason;
    }
}

void PDFContentType3OutlineProcessor::addWork(size_t units)
{
    m_work += units;
    if (m_work > PDFContentType3OutlineCollector::MAXIMUM_GLYPH_WORK)
    {
        stop(Stop::Refused);
    }
    else if (m_work > m_workLimit)
    {
        stop(Stop::OverBudget);
    }
}

void PDFContentType3OutlineProcessor::addColorOperator()
{
    if (m_kind != Kind::ShapeOnly)
    {
        stop(Stop::Colored);
    }
}

void PDFContentType3OutlineProcessor::performInterceptInstruction(Operator currentOperator, ProcessOrder processOrder, const QByteArray& operatorAsText)
{
    Q_UNUSED(operatorAsText);

    if (processOrder != ProcessOrder::BeforeOperation || m_stop != Stop::None)
    {
        return;
    }

    addWork(1);

    // The save depth, at which the content of this nesting level began (a form, or the procedure)
    const PDFInteger level = getContentNestingLevel();
    if (level > m_lastLevel)
    {
        m_levelDepths.resize(size_t(level) + 1, m_saveDepth);
        for (PDFInteger i = m_lastLevel + 1; i <= level; ++i)
        {
            m_levelDepths[size_t(i)] = m_saveDepth;
        }
    }
    m_lastLevel = level;

    switch (currentOperator)
    {
        case Operator::Type3FontSetOffset:
            if (level == 0 && m_kind == Kind::Unknown)
            {
                m_kind = Kind::ShapeAndColor;
            }
            break;

        case Operator::Type3FontSetOffsetAndBB:
            if (level == 0 && m_kind == Kind::Unknown)
            {
                m_kind = Kind::ShapeOnly;
            }
            break;

        case Operator::ColorSetStrokingColorSpace:
        case Operator::ColorSetFillingColorSpace:
        case Operator::ColorSetStrokingColor:
        case Operator::ColorSetStrokingColorN:
        case Operator::ColorSetFillingColor:
        case Operator::ColorSetFillingColorN:
        case Operator::ColorSetDeviceGrayStroking:
        case Operator::ColorSetDeviceGrayFilling:
        case Operator::ColorSetDeviceRGBStroking:
        case Operator::ColorSetDeviceRGBFilling:
        case Operator::ColorSetDeviceCMYKStroking:
        case Operator::ColorSetDeviceCMYKFilling:
            addColorOperator();
            break;

        case Operator::SetGraphicState:
            // A parameter dictionary may set the transparency, a color-related parameter (d1 ignores it)
            m_usesResources = true;
            addColorOperator();
            break;

        case Operator::ShadingPaintShape:
            // A shading paints colors; d1 must specify the shape only
            stop(m_kind == Kind::ShapeOnly ? Stop::Refused : Stop::Colored);
            break;

        case Operator::TextShowTextString:
        case Operator::TextShowTextIndividualSpacing:
        case Operator::TextNextLineShowText:
        case Operator::TextSetSpacingAndShowText:
            // A text inside of a glyph (also of its own font): the cell
            stop(Stop::Refused);
            break;

        case Operator::TextSetFontAndFontSize:
        case Operator::MarkedContentPointWithProperties:
        case Operator::MarkedContentBeginWithProperties:
            m_usesResources = true;
            break;

        case Operator::RestoreGraphicState:
        {
            // A Q without its q inside of its own content would restore the state saved around the
            // content (processForm), which the processor restores once more at the end of the content:
            // the cell, and the operator is not executed (an exception before the execution skips it)
            const int levelDepth = level >= 0 && size_t(level) < m_levelDepths.size() ? m_levelDepths[size_t(level)] : 0;
            if (m_saveDepth <= levelDepth)
            {
                stop(Stop::Refused);
                throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Graphic state of a glyph of a Type 3 font is restored more times than it was saved."));
            }
            break;
        }

        case Operator::PaintXObject:
        {
            m_usesResources = true;

            // The forms of one glyph: one visited set and a depth limit
            const PDFFlatArray<PDFLexicalAnalyzer::Token, 33>& operands = getOperands();
            const PDFDictionary* xobjects = getXObjectDictionary();
            if (operands.size() != 1 || operands[0].type != PDFLexicalAnalyzer::TokenType::Name || !xobjects)
            {
                break;
            }

            const PDFObject& entry = xobjects->get(operands[0].data.toByteArray());
            const PDFObject& object = getDocument()->getObject(entry);
            if (!object.isStream())
            {
                break;
            }

            PDFDocumentDataLoaderDecorator loader(getDocument());
            if (loader.readNameFromDictionary(object.getStream()->getDictionary(), "Subtype") != "Form")
            {
                break;
            }

            if (level + 1 > PDFContentType3OutlineCollector::MAXIMUM_FORM_DEPTH)
            {
                stop(Stop::Refused);
            }
            else if (entry.isReference() && !m_visitedForms.insert(entry.getReference()).second)
            {
                stop(Stop::Refused);
            }
            break;
        }

        default:
            break;
    }
}

void PDFContentType3OutlineProcessor::performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule)
{
    Q_UNUSED(text);

    if (m_stop != Stop::None)
    {
        return;
    }

    if (size_t(path.elementCount()) > PDFContentType3OutlineCollector::MAXIMUM_OUTLINE_ELEMENTS)
    {
        stop(Stop::Refused);
        return;
    }

    if (fill)
    {
        // The path is in the user space of the procedure, the CTM maps it to the glyph space
        QPainterPath shape = getGraphicState()->getCurrentTransformationMatrix().map(path);
        shape.setFillRule(fillRule);
        addShape(std::move(shape));
    }

    if (stroke)
    {
        addStroke(path);
    }
}

void PDFContentType3OutlineProcessor::addStroke(const QPainterPath& path)
{
    if (m_stop != Stop::None || path.isEmpty())
    {
        return;
    }

    // The stroke of the state of the procedure in its user space (as the processor strokes a path
    // painted with a pattern); the line width 0 is the thinnest line of the device - no outline
    const PDFPageContentProcessorState* state = getGraphicState();
    const PDFReal lineWidth = state->getLineWidth();
    if (!(lineWidth > 0.0) || !std::isfinite(lineWidth))
    {
        stop(Stop::Refused);
        return;
    }

    QPainterPathStroker stroker;
    stroker.setWidth(lineWidth);
    stroker.setCapStyle(state->getLineCapStyle());
    // 8.4.3.5: a miter over the limit is a bevel (Qt::MiterJoin clips the miter instead)
    stroker.setJoinStyle(state->getLineJoinStyle() == Qt::MiterJoin ? Qt::SvgMiterJoin : state->getLineJoinStyle());
    stroker.setMiterLimit(state->getMitterLimit());

    const PDFLineDashPattern& dashPattern = state->getLineDashPattern();
    if (!dashPattern.isSolid())
    {
        // The dashes are counted before the stroke is made: a short dash along a long path would make
        // an outline of any size
        const std::vector<PDFReal>& dashArray = dashPattern.getDashArray();
        const PDFReal period = std::accumulate(dashArray.cbegin(), dashArray.cend(), 0.0);
        const PDFReal dashCount = period > 0.0 ? path.length() / period * PDFReal(dashArray.size()) : std::numeric_limits<PDFReal>::infinity();
        if (!std::isfinite(dashCount) || dashCount * 6.0 > PDFReal(PDFContentType3OutlineCollector::MAXIMUM_OUTLINE_ELEMENTS))
        {
            stop(Stop::Refused);
            return;
        }

        // QPainterPathStroker takes the dashes and the offset in the units of the line width
        stroker.setDashPattern(dashPattern.createForQPen(lineWidth));
        stroker.setDashOffset(dashPattern.createOffsetForQPen(lineWidth));
    }

    QPainterPath shape = getGraphicState()->getCurrentTransformationMatrix().map(stroker.createStroke(path));
    shape.setFillRule(Qt::WindingFill);
    m_isStroked = true;
    addShape(std::move(shape));
}

void PDFContentType3OutlineProcessor::addShape(QPainterPath shape)
{
    if (m_stop != Stop::None || shape.isEmpty())
    {
        return;
    }

    const QRectF box = shape.boundingRect();
    if (!isFinite(box))
    {
        stop(Stop::Refused);
        return;
    }

    if (!isInsideClips(box))
    {
        // The clip would cut the shape
        stop(Stop::Refused);
        return;
    }

    const size_t elementCount = size_t(shape.elementCount());
    m_elementCount += elementCount;
    addWork(elementCount + m_clips.size());
    if (m_elementCount > PDFContentType3OutlineCollector::MAXIMUM_OUTLINE_ELEMENTS || m_shapes.size() >= PDFContentType3OutlineCollector::MAXIMUM_SHAPES)
    {
        stop(Stop::Refused);
    }

    if (m_stop == Stop::None)
    {
        m_shapes.push_back(std::move(shape));
    }
}

void PDFContentType3OutlineProcessor::addMask(const QImage& mask)
{
    if (m_stop != Stop::None || mask.format() != QImage::Format_Alpha8 || mask.width() <= 0 || mask.height() <= 0)
    {
        return;
    }

    // The unit square of the image under the CTM (ISO 32000-2, 8.9.4): the sample (x, y) of the row
    // y from the top covers u = x / w ... (x + 1) / w, v = 1 - (y + 1) / h ... 1 - y / h. A run of
    // painted samples of a row is a rectangle; a run of the same columns in the next row extends it.
    // All rectangles have the same orientation and do not overlap: the union of the runs for both
    // fill rules.
    const QTransform& matrix = getGraphicState()->getCurrentTransformationMatrix();
    const PDFReal width = mask.width();
    const PDFReal height = mask.height();

    struct Run
    {
        int left = 0;       ///< The first column
        int right = 0;      ///< After the last column
        int firstRow = 0;
    };

    QPainterPath shape;
    shape.setFillRule(Qt::WindingFill);
    size_t elementCount = 0;
    auto addRun = [&](const Run& run, int endRow)
    {
        const PDFReal u0 = run.left / width;
        const PDFReal u1 = run.right / width;
        const PDFReal vTop = 1.0 - run.firstRow / height;
        const PDFReal vBottom = 1.0 - endRow / height;
        QPolygonF polygon;
        polygon << matrix.map(QPointF(u0, vBottom)) << matrix.map(QPointF(u1, vBottom)) << matrix.map(QPointF(u1, vTop)) << matrix.map(QPointF(u0, vTop));
        shape.addPolygon(polygon);
        shape.closeSubpath();
        elementCount += 5;
    };

    std::vector<Run> active;
    std::vector<Run> next;
    for (int y = 0; y < mask.height() && elementCount <= PDFContentType3OutlineCollector::MAXIMUM_OUTLINE_ELEMENTS; ++y)
    {
        const uchar* line = mask.constScanLine(y);
        next.clear();
        size_t activeIndex = 0;
        int x = 0;
        while (x < mask.width())
        {
            if (line[x] == 0)
            {
                ++x;
                continue;
            }

            const int left = x;
            while (x < mask.width() && line[x] != 0)
            {
                ++x;
            }

            // The runs of the previous row, which end left of this one, are finished
            while (activeIndex < active.size() && active[activeIndex].left < left)
            {
                addRun(active[activeIndex++], y);
            }

            if (activeIndex < active.size() && active[activeIndex].left == left && active[activeIndex].right == x)
            {
                next.push_back(active[activeIndex++]);
            }
            else
            {
                if (activeIndex < active.size() && active[activeIndex].left == left)
                {
                    addRun(active[activeIndex++], y);
                }
                next.push_back(Run{ left, x, y });
            }
        }

        while (activeIndex < active.size())
        {
            addRun(active[activeIndex++], y);
        }
        std::swap(active, next);
    }

    for (const Run& run : active)
    {
        addRun(run, mask.height());
    }

    if (elementCount > PDFContentType3OutlineCollector::MAXIMUM_OUTLINE_ELEMENTS)
    {
        stop(Stop::Refused);
        return;
    }
    addShape(std::move(shape));
}

void PDFContentType3OutlineProcessor::performClipping(const QPainterPath& path, Qt::FillRule fillRule)
{
    if (m_stop != Stop::None)
    {
        return;
    }

    QPainterPath clip = getGraphicState()->getCurrentTransformationMatrix().map(path);
    clip.setFillRule(fillRule);
    if (!isFinite(clip.boundingRect()))
    {
        stop(Stop::Refused);
        return;
    }
    m_clips.push_back(std::move(clip));
}

bool PDFContentType3OutlineProcessor::isOriginalImageRequired(const PDFStream* stream, PDFObjectReference reference)
{
    Q_UNUSED(reference);

    if (m_stop != Stop::None)
    {
        return false;
    }

    // An image mask paints the shape of its samples in the current color (8.9.6.2); any other image
    // sets its colors (Table 111, NOTE 2): a colored glyph of d0, and d1 must not contain it
    PDFDocumentDataLoaderDecorator loader(getDocument());
    const PDFDictionary* dictionary = stream->getDictionary();
    if (!loader.readBooleanFromDictionary(dictionary, "ImageMask", false))
    {
        stop(m_kind == Kind::ShapeOnly ? Stop::Refused : Stop::Colored);
        return false;
    }

    const PDFInteger width = loader.readIntegerFromDictionary(dictionary, "Width", 0);
    const PDFInteger height = loader.readIntegerFromDictionary(dictionary, "Height", 0);
    if (width <= 0 || height <= 0)
    {
        // The decoding refuses it (an error of the operator)
        return true;
    }

    constexpr PDFInteger LIMIT = PDFContentType3OutlineCollector::MAXIMUM_MASK_SAMPLES;
    if (width > LIMIT || height > LIMIT || width * height > LIMIT)
    {
        stop(Stop::Refused);
        return false;
    }

    addWork(size_t(width * height / PDFContentType3OutlineCollector::MASK_SAMPLES_PER_WORK) + 1);
    return m_stop == Stop::None;
}

bool PDFContentType3OutlineProcessor::performOriginalImagePainting(const PDFImage& image, const PDFStream* stream, PDFObjectReference reference)
{
    Q_UNUSED(stream);
    Q_UNUSED(reference);

    if (m_stop == Stop::None && image.getImageData().getMaskingType() == PDFImageData::MaskingType::ImageMask)
    {
        // The samples with /Decode applied: 0xFF painted, 0x00 not (PDFImage::getImage)
        addMask(image.getImage(getCMS(), this, this));
    }

    // Nothing more is painted
    return true;
}

void PDFContentType3OutlineProcessor::performSaveGraphicState(ProcessOrder order)
{
    if (order == ProcessOrder::AfterOperation)
    {
        ++m_saveDepth;
        m_clipStack.push_back(m_clips);
        if (m_stop == Stop::None)
        {
            addWork(m_clips.size());
        }
    }
}

void PDFContentType3OutlineProcessor::performRestoreGraphicState(ProcessOrder order)
{
    if (order == ProcessOrder::AfterOperation)
    {
        --m_saveDepth;
        if (!m_clipStack.empty())
        {
            m_clips = std::move(m_clipStack.back());
            m_clipStack.pop_back();
        }
    }
}

bool PDFContentType3OutlineProcessor::isFinite(const QRectF& rectangle)
{
    return std::isfinite(rectangle.left()) && std::isfinite(rectangle.top()) && std::isfinite(rectangle.width()) && std::isfinite(rectangle.height());
}

bool PDFContentType3OutlineProcessor::isAxisRectangle(const QPainterPath& path, QRectF* rectangle)
{
    // m + 3 l (+ the closing l to the start): every point a corner of the box
    const int count = path.elementCount();
    if (count < 4 || count > 5)
    {
        return false;
    }

    const QRectF box = path.boundingRect();
    const PDFReal scale = std::max({ 1.0, std::abs(box.left()), std::abs(box.right()), std::abs(box.top()), std::abs(box.bottom()) });
    const PDFReal tolerance = 1e-9 * scale;
    for (int i = 0; i < count; ++i)
    {
        const QPainterPath::Element& element = path.elementAt(i);
        if ((i == 0) != element.isMoveTo() || (i > 0 && !element.isLineTo()))
        {
            return false;
        }

        const bool isOnVertical = std::abs(element.x - box.left()) <= tolerance || std::abs(element.x - box.right()) <= tolerance;
        const bool isOnHorizontal = std::abs(element.y - box.top()) <= tolerance || std::abs(element.y - box.bottom()) <= tolerance;
        if (!isOnVertical || !isOnHorizontal)
        {
            return false;
        }
    }

    *rectangle = box;
    return true;
}

bool PDFContentType3OutlineProcessor::isInsideClips(const QRectF& box) const
{
    for (const QPainterPath& clip : m_clips)
    {
        QRectF rectangle;
        if (isAxisRectangle(clip, &rectangle))
        {
            const PDFReal scale = std::max({ 1.0, std::abs(rectangle.left()), std::abs(rectangle.right()), std::abs(rectangle.top()), std::abs(rectangle.bottom()) });
            const PDFReal tolerance = 1e-9 * scale;
            if (box.left() < rectangle.left() - tolerance || box.right() > rectangle.right() + tolerance ||
                box.top() < rectangle.top() - tolerance || box.bottom() > rectangle.bottom() + tolerance)
            {
                return false;
            }
        }
        else if (!clip.contains(box))
        {
            return false;
        }
    }
    return true;
}

QPainterPath PDFContentType3OutlineProcessor::createOutline()
{
    if (m_shapes.empty())
    {
        // The procedure paints nothing (the glyph of a space)
        return QPainterPath();
    }

    if (m_shapes.size() == 1 && !m_isStroked)
    {
        // One filled shape or one mask: exact, with its own fill rule
        return m_shapes.front();
    }

    // The union in a space, in which the larger side of the glyph is UNION_SIZE (the clipper divides a
    // curve by its size there)
    QRectF box;
    for (const QPainterPath& shape : m_shapes)
    {
        box = box.isNull() ? shape.boundingRect() : box.united(shape.boundingRect());
    }
    const PDFReal extent = std::max(box.width(), box.height());
    const PDFReal scale = extent > 0.0 ? PDFContentType3OutlineCollector::UNION_SIZE / extent : 1.0;
    const QTransform toUnion = QTransform::fromTranslate(-box.left(), -box.top()) * QTransform::fromScale(scale, scale);
    if (!toUnion.isInvertible())
    {
        stop(Stop::Refused);
        return QPainterPath();
    }

    QPainterPath result = toUnion.map(m_shapes.front());
    result.setFillRule(m_shapes.front().fillRule());
    for (size_t i = 1; i < m_shapes.size() && m_stop == Stop::None; ++i)
    {
        QPainterPath shape = toUnion.map(m_shapes[i]);
        shape.setFillRule(m_shapes[i].fillRule());
        addWork(size_t(result.elementCount()) + size_t(shape.elementCount()));
        if (m_stop == Stop::None)
        {
            result = result.united(shape);
        }
    }

    // Contours, which do not cross, filled by the even-odd rule: the union through the clipper gives
    // them; shapes, which the clipper only appended (their boxes are apart), and a single stroke are
    // simplified once
    if (m_stop == Stop::None && result.fillRule() == Qt::WindingFill)
    {
        addWork(size_t(result.elementCount()));
        if (m_stop == Stop::None)
        {
            result = result.simplified();
        }
    }

    if (m_stop != Stop::None)
    {
        return QPainterPath();
    }

    if (size_t(result.elementCount()) > PDFContentType3OutlineCollector::MAXIMUM_OUTLINE_ELEMENTS)
    {
        stop(Stop::Refused);
        return QPainterPath();
    }

    const Qt::FillRule fillRule = result.fillRule();
    result = toUnion.inverted().map(result);
    result.setFillRule(fillRule);
    if (!isFinite(result.boundingRect()))
    {
        stop(Stop::Refused);
        return QPainterPath();
    }
    return result;
}

PDFContentType3OutlineCollector::PDFContentType3OutlineCollector(const PDFDocument* document, const PDFPage* page) :
    m_cms(std::make_unique<PDFCMSGeneric>())
{
    m_processor = std::make_unique<PDFContentType3OutlineProcessor>(page, document, m_cms.get());
}

PDFContentType3OutlineCollector::~PDFContentType3OutlineCollector()
{
    // The processor uses the color management: it goes first
    m_processor.reset();
}

PDFContentType3OutlineGlyph PDFContentType3OutlineCollector::collect(const PDFType3Font& font, unsigned int code, const PDFObject& inheritedResources, size_t workLimit)
{
    return m_processor->collect(font, code, inheritedResources, workLimit);
}

QTransform PDFContentType3OutlineCollector::getGlyphToDisplay(const QTransform& fontMatrix, PDFReal fontSize)
{
    // ISO 32000-2, 9.6.4: the glyph space of a Type 3 font maps to the text space by /FontMatrix; the
    // glyph space of the display is the text space scaled by |Tfs| (PDFContentTextItem::outline), the
    // sign of Tfs, Th and the rise are in PDFContentDisplayGlyph::matrix
    const PDFReal absoluteFontSize = std::abs(fontSize);
    QTransform result = fontMatrix * QTransform::fromScale(absoluteFontSize, absoluteFontSize);
    result.type();
    return result;
}

PDFContentType3OutlineCacheData& PDFContentType3OutlineCacheData::getInstance()
{
    static PDFContentType3OutlineCacheData data;
    return data;
}

void PDFContentType3OutlineCacheData::erase(std::map<Key, Entry>::iterator it)
{
    elementCount -= std::min(elementCount, it->second.glyph.elementCount);
    entries.erase(it);
}

void PDFContentType3OutlineCacheData::makeRoom(size_t newElementCount)
{
    if (entries.size() < PDFContentType3OutlineCache::MAXIMUM_ENTRIES && elementCount + newElementCount <= PDFContentType3OutlineCache::MAXIMUM_ELEMENTS)
    {
        return;
    }

    // The entries of fonts, which no longer live
    for (auto it = entries.begin(); it != entries.end();)
    {
        auto current = it++;
        if (current->second.font.isNull())
        {
            erase(current);
        }
    }

    // Then the oldest ones, down to three quarters of the bounds (one sweep serves many insertions)
    const size_t entryTarget = PDFContentType3OutlineCache::MAXIMUM_ENTRIES / 4 * 3;
    const size_t elementTarget = PDFContentType3OutlineCache::MAXIMUM_ELEMENTS / 4 * 3;
    while (!order.empty() && (entries.size() > entryTarget || elementCount + newElementCount > elementTarget))
    {
        const auto [key, entrySequence] = order.front();
        order.pop_front();
        auto it = entries.find(key);
        if (it != entries.end() && it->second.sequence == entrySequence)
        {
            erase(it);
        }
    }

    // The order keeps the items of the removed entries until they come to its front: it is rebuilt, when
    // they are the most of it
    if (order.size() > 2 * entries.size() + 64)
    {
        std::vector<std::pair<quint64, Key>> living;
        living.reserve(entries.size());
        for (const auto& [key, entry] : entries)
        {
            living.emplace_back(entry.sequence, key);
        }
        std::sort(living.begin(), living.end(), [](const auto& left, const auto& right) { return left.first < right.first; });
        order.clear();
        for (const auto& [entrySequence, key] : living)
        {
            order.emplace_back(key, entrySequence);
        }
    }
}

std::optional<PDFContentType3OutlineGlyph> PDFContentType3OutlineCache::find(const PDFFontPointer& font, const PDFDocument* document, unsigned int code)
{
    PDFContentType3OutlineCacheData& data = PDFContentType3OutlineCacheData::getInstance();
    QMutexLocker locker(&data.mutex);

    auto it = data.entries.find(PDFContentType3OutlineCacheData::Key{ font.data(), document, code });
    if (it == data.entries.end())
    {
        return std::nullopt;
    }

    // A living weak pointer is the very font of the caller (it lives, so its address is its own)
    if (it->second.font.isNull())
    {
        data.erase(it);
        return std::nullopt;
    }
    return it->second.glyph;
}

void PDFContentType3OutlineCache::insert(const PDFFontPointer& font, const PDFDocument* document, unsigned int code, const PDFContentType3OutlineGlyph& glyph)
{
    if (!font || !glyph.isCacheable || glyph.status == PDFContentType3OutlineGlyph::Status::OverBudget)
    {
        return;
    }

    PDFContentType3OutlineCacheData& data = PDFContentType3OutlineCacheData::getInstance();
    QMutexLocker locker(&data.mutex);

    const PDFContentType3OutlineCacheData::Key key{ font.data(), document, code };
    auto it = data.entries.find(key);
    if (it != data.entries.end())
    {
        if (!it->second.font.isNull())
        {
            return;
        }
        data.erase(it);
    }

    data.makeRoom(glyph.elementCount);

    PDFContentType3OutlineCacheData::Entry entry;
    entry.font = font.toWeakRef();
    entry.glyph = glyph;
    entry.sequence = ++data.sequence;
    data.order.emplace_back(key, entry.sequence);
    data.elementCount += glyph.elementCount;
    data.entries.emplace(key, std::move(entry));
}

}   // namespace pdf
