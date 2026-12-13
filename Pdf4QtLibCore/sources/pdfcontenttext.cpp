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

// Edit Content, stage E2, package P21 (the core of the text): the model of a text object
// (zadani_jadro.md 4.7).
//
// The positions of the items follow ISO 32000-2, 9.4.4: the start of a show is the text matrix the
// tree builder computed from Td, TD, Tm, T*, ' and " (it does not depend on the widths: these
// operators set the text line matrix), the items of a show move by tx = ((w0 - Tj / 1000) x Tfs +
// Tc + Tw) x Th with the widths of the model - the font dictionary, else the AFM files (zadani.md
// 12.4). A show, which follows another one without a positioning operator, continues where the
// model's previous show ended (the tree builder moved it by its own advances, which lack the AFM
// widths).

#include "pdfcontenttext.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfontembedding.h"
#include "pdfcontentfonts.h"
#include "pdfcontenttextlayout.h"
#include "pdfexception.h"
#include "pdfstandardfontmetrics.h"
#include "pdfutils.h"

#include <QChar>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <set>
#include <unordered_map>

namespace pdf
{

/// Private helpers of the text model (static, reentrant)
class PDFContentTextModelHelper
{
public:
    PDFContentTextModelHelper() = delete;

    using Item = PDFContentTextModelItem;

    /// Tz is in percent
    static constexpr PDFReal PERCENT = 0.01;

    /// The numbers of TJ and the widths of /Widths are in thousandths of the text space unit
    static constexpr PDFReal GLYPH_UNIT = 0.001;

    /// Two matrices of positions are equal within this distance (text space units)
    static constexpr PDFReal POSITION_EPSILON = 1e-9;

    /// [1 0 0 1 tx 0] x matrix, when it stays finite; the matrix otherwise
    static QTransform moved(const QTransform& matrix, PDFReal tx)
    {
        const QTransform result = QTransform::fromTranslate(tx, 0.0) * matrix;
        return PDFGeometryUtils::isFiniteAffineMatrix(result) ? result : matrix;
    }

    /// The advance of an item by 9.4.4 in the text state of its run
    static PDFReal computeAdvance(const Item& item, const PDFContentTextRun& run)
    {
        const PDFContentTextState& state = run.textState;
        const PDFReal scaling = state.horizontalScaling * PERCENT;
        PDFReal tx = 0.0;
        if (item.isGlyph())
        {
            const PDFReal w0 = item.width.value_or(0.0);
            const PDFReal spacing = state.characterSpacing + (item.isWordSpace ? state.wordSpacing : 0.0);
            tx = (w0 * state.fontSize + spacing) * scaling;
        }
        else
        {
            tx = -item.adjustment * GLYPH_UNIT * state.fontSize * scaling;
        }

        return std::isfinite(tx) ? tx : 0.0;
    }

    /// The descent and the ascent of a run in text space units (signed by the font size)
    static std::pair<PDFReal, PDFReal> getVerticalExtent(const PDFContentTextRun& run)
    {
        const PDFReal fontSize = run.textState.fontSize;
        PDFReal descent = -0.2;
        PDFReal ascent = 0.8;
        if (const PDFFont* font = run.textState.font.data())
        {
            const FontDescriptor* descriptor = font->getFontDescriptor();
            if (descriptor && (descriptor->ascent != 0.0 || descriptor->descent != 0.0) &&
                std::isfinite(descriptor->ascent) && std::isfinite(descriptor->descent))
            {
                descent = descriptor->descent * GLYPH_UNIT;
                ascent = descriptor->ascent * GLYPH_UNIT;
            }
        }

        const PDFReal rise = run.textState.rise;
        return std::make_pair(descent * fontSize + rise, ascent * fontSize + rise);
    }

    /// The first character of the text of a glyph is of a right-to-left script
    static bool isRightToLeft(const QString& text)
    {
        const QList<uint> codePoints = text.toUcs4();
        if (codePoints.isEmpty())
        {
            return false;
        }

        const QChar::Direction direction = QChar::direction(char32_t(codePoints.front()));
        return direction == QChar::DirR || direction == QChar::DirAL;
    }

    /// A glyph of a word (its first character is a letter, a digit or a mark)
    static bool isWordItem(const Item& item)
    {
        if (!item.isGlyph() || item.text.isEmpty())
        {
            return false;
        }

        const QList<uint> codePoints = item.text.toUcs4();
        if (codePoints.isEmpty())
        {
            return false;
        }

        const char32_t codePoint = char32_t(codePoints.front());
        return QChar::isLetterOrNumber(codePoint) || QChar::isMark(codePoint);
    }

    /// A glyph of white space (a space of a wrap)
    static bool isSpaceItem(const Item& item)
    {
        if (!item.isGlyph())
        {
            return false;
        }

        if (item.isWordSpace)
        {
            return true;
        }

        const QList<uint> codePoints = item.text.toUcs4();
        return codePoints.size() == 1 && QChar::isSpace(char32_t(codePoints.front()));
    }

    /// The real numbers of the operands of an operation (integers and reals)
    static std::vector<PDFReal> getNumbers(const PDFContentOperation& operation)
    {
        std::vector<PDFReal> numbers;
        for (const PDFLexicalAnalyzer::Token& token : operation.getOperands())
        {
            if (token.type == PDFLexicalAnalyzer::TokenType::Integer || token.type == PDFLexicalAnalyzer::TokenType::Real)
            {
                numbers.push_back(token.data.toDouble());
            }
        }
        return numbers;
    }

    /// The leading of a run as Enter and the wrap use it: TL, else 1.2 x the font size
    static PDFReal getLeading(const PDFContentTextRun& run)
    {
        const PDFReal leading = run.textState.leading;
        if (leading != 0.0 && std::isfinite(leading))
        {
            return leading;
        }

        const PDFReal fontSize = std::abs(run.textState.fontSize);
        return (fontSize > 0.0 && std::isfinite(fontSize)) ? 1.2 * fontSize : 1.0;
    }

    /// A zero spacer, which keeps an empty line (it is written as "[0] TJ")
    static Item createLineMarker(size_t run, const QTransform& matrix)
    {
        Item item;
        item.kind = Item::Kind::Spacer;
        item.run = run;
        item.textMatrix = matrix;
        return item;
    }

    /// The origin of the item in the text space of a matrix (no value, when the matrix cannot be inverted)
    static std::optional<QPointF> getOriginIn(const QTransform& itemMatrix, const QTransform& frame)
    {
        bool isInvertible = false;
        const QTransform inverse = frame.inverted(&isInvertible);
        if (!isInvertible)
        {
            return std::nullopt;
        }
        return (itemMatrix * inverse).map(QPointF(0.0, 0.0));
    }

    /// Moves the items [first, end) as a block, so that the first one is at \p start
    static void moveBlock(std::vector<Item>& items, size_t first, size_t end, const QTransform& start)
    {
        if (first >= end || first >= items.size())
        {
            return;
        }

        bool isInvertible = false;
        const QTransform inverse = items[first].textMatrix.inverted(&isInvertible);
        if (!isInvertible)
        {
            return;
        }

        for (size_t i = first; i < end && i < items.size(); ++i)
        {
            const QTransform matrix = items[i].textMatrix * inverse * start;
            if (PDFGeometryUtils::isFiniteAffineMatrix(matrix))
            {
                items[i].textMatrix = matrix;
            }
        }
    }

    /// The width of a line without its trailing spaces and spacers (in its line space)
    static PDFReal getVisibleWidth(const std::vector<Item>& items, size_t first, size_t end)
    {
        size_t last = end;
        while (last > first && (isSpaceItem(items[last - 1]) || !items[last - 1].isGlyph()))
        {
            --last;
        }

        PDFReal width = 0.0;
        for (size_t i = first; i < last; ++i)
        {
            width += items[i].advance;
        }
        return width;
    }

    /// The offset of a line of a visible width in a block by the alignment
    static PDFReal getAlignmentOffset(PDFReal width, PDFReal lineWidth, int alignment)
    {
        switch (alignment)
        {
            case 1:
                return (width - lineWidth) * 0.5;
            case 2:
                return width - lineWidth;
            default:
                return 0.0;
        }
    }

    /// The name of the font of a run for the card
    static QString getFontName(const PDFContentTextRun& run)
    {
        const PDFFont* font = run.textState.font.data();
        if (!font)
        {
            return QString();
        }

        const FontDescriptor* descriptor = font->getFontDescriptor();

        // Stage E7: an embedded subset of this editor (a fallback run of a Type 0 font: PDFContentFontEmbedding::
        // isEmbeddedFont decided it when the run was made) is named by its /FontFamily, written as UTF-8 - read as
        // UTF-8, when it is valid UTF-8, else as Latin-1
        if (run.isFallback && font->getFontType() == FontType::Type0 && descriptor && !descriptor->fontFamily.isEmpty())
        {
            const QString family = QString::fromUtf8(descriptor->fontFamily);
            return family.toUtf8() == descriptor->fontFamily ? family : QString::fromLatin1(descriptor->fontFamily);
        }

        QByteArray name = descriptor ? descriptor->fontName : QByteArray();
        if (name.size() > 7 && name[6] == '+')
        {
            name = name.mid(7);
        }
        if (name.isEmpty() && descriptor)
        {
            name = descriptor->fontFamily;
        }
        return QString::fromLatin1(name);
    }

    /// The wraps after \p count items were inserted at a position: a wrap, which the position is
    /// inside of or at the end of, gets the new items; so does an empty wrap at the position (the
    /// content of a wrap replaced as a whole stays in it). Bound of the work: the wraps, twice.
    static void insertIntoWraps(std::vector<PDFContentTextWrap>& wraps, size_t position, size_t count)
    {
        std::optional<size_t> emptyDepth;
        for (const PDFContentTextWrap& wrap : wraps)
        {
            if (wrap.itemCount == 0 && wrap.firstItem == position && (!emptyDepth || wrap.depth > *emptyDepth))
            {
                emptyDepth = wrap.depth;
            }
        }

        for (PDFContentTextWrap& wrap : wraps)
        {
            const size_t wrapEnd = wrap.firstItem + wrap.itemCount;

            // A wrap holds an empty wrap at the position, when it is around it (a smaller depth)
            const bool isAroundEmpty = emptyDepth && wrap.depth < *emptyDepth && wrap.firstItem <= position && position <= wrapEnd;
            if (wrap.itemCount == 0 && wrap.firstItem == position)
            {
                wrap.itemCount = count;
            }
            else if (isAroundEmpty || (wrap.firstItem < position && position < wrapEnd) || (position == wrapEnd && wrap.firstItem < position && !emptyDepth))
            {
                wrap.itemCount += count;
            }
            else if (position <= wrap.firstItem)
            {
                wrap.firstItem += count;
            }
        }
    }

    /// Mixes a value into a hash (the combination of boost::hash_combine)
    static void combineHash(size_t& seed, size_t value)
    {
        seed ^= value + size_t(0x9e3779b9u) + (seed << 6) + (seed >> 2);
    }

    /// The hash of a real number: two equal numbers have equal hashes (0 and -0 included)
    static size_t getRealHash(PDFReal value)
    {
        return std::hash<PDFReal>()(value == 0.0 ? 0.0 : value);
    }

    /// The hash of the values of a show, which the comparison of two runs (PDFContentTextModelBuilder::
    /// findRun) tests by equality: two shows, which are one run, have the same hash. The text state (the
    /// font and the realized font by their objects, the size, the spacings, the scaling, the rise, the
    /// rendering mode), the font object of the content, and of the graphics state the current
    /// transformation matrix, the leading, the colors (converted and their components as the content gave
    /// them), the line width, the alphas and the soft mask flag
    /// (each of them is a value PDFContentResolvedState::getDifference compares by equality).
    static size_t getRunHash(const PDFContentTextState& textState, const PDFObject& fontObject, const PDFContentResolvedState* state)
    {
        size_t seed = 0;
        combineHash(seed, std::hash<const void*>()(textState.font.data()));
        combineHash(seed, std::hash<const void*>()(textState.realizedFont.data()));
        for (const PDFReal value : { textState.fontSize, textState.characterSpacing, textState.wordSpacing, textState.horizontalScaling, textState.rise })
        {
            combineHash(seed, getRealHash(value));
        }
        combineHash(seed, size_t(textState.renderingMode));

        if (fontObject.isReference())
        {
            combineHash(seed, size_t(fontObject.getReference().objectNumber));
            combineHash(seed, size_t(fontObject.getReference().generation));
        }
        combineHash(seed, size_t(fontObject.getType()));

        if (state)
        {
            const PDFPageContentProcessorState& processorState = state->getState();
            const QTransform& matrix = state->getCurrentTransformationMatrix();
            for (const PDFReal value : { matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy(),
                                         processorState.getTextLeading(), processorState.getLineWidth(),
                                         processorState.getAlphaFilling(), processorState.getAlphaStroking() })
            {
                combineHash(seed, getRealHash(value));
            }
            combineHash(seed, size_t(processorState.getFillColor().rgba64()));
            combineHash(seed, size_t(processorState.getStrokeColor().rgba64()));
            for (const PDFColor* color : { &processorState.getFillColorOriginal(), &processorState.getStrokeColorOriginal() })
            {
                // The components as the content gave them (two colors of one converted color differ here)
                combineHash(seed, color->size());
                for (size_t i = 0; i < color->size(); ++i)
                {
                    combineHash(seed, getRealHash(PDFReal((*color)[i])));
                }
            }
            combineHash(seed, state->hasSoftMask() ? size_t(1) : size_t(0));
        }
        return seed;
    }
};

/// Reads the model of a text object from its subtree (private to this file)
class PDFContentTextModelBuilder
{
public:
    using Helper = PDFContentTextModelHelper;
    using Item = PDFContentTextModelItem;

    explicit PDFContentTextModelBuilder(const PDFContentContainer& container, PDFContentTextModel& model) :
        m_container(container),
        m_model(model)
    {

    }

    void build(const PDFContentNodePointer& textObject);

private:
    struct Frame
    {
        PDFContentNodePointer node;
        size_t childIndex = 0;
        PDFInteger wrapIndex = -1;  ///< The wrap of a MarkedContent frame, -1 for the text object
    };

    void processStateRun(const PDFContentNode& node);
    void processShow(const PDFContentNode& node);

    /// The run of a show in a state (an existing run of equal values, else a new one): the runs of the
    /// same hash (PDFContentTextModelHelper::getRunHash) are compared, no other ones
    size_t findRun(const PDFContentNode::Data& data, const PDFContentResolvedStatePointer& state, const PDFContentSymbolicStatePointer& symbolicState);

    const PDFContentContainer& m_container;
    PDFContentTextModel& m_model;

    std::unordered_map<size_t, std::vector<size_t>> m_runsByHash;  ///< The runs by the hash of their values

    bool m_isPositioned = true;             ///< A positioning operator since the last show
    bool m_isPositionedByMatrix = false;    ///< A Tm since the last show: the line, which the next show begins, is begun after a hard line end (PDFContentTextModelItem::isParagraphStart)
    bool m_hasPrevious = false;             ///< A show with items was read
    QTransform m_current;                   ///< The text matrix behind the last item of the model
    QTransform m_lineMatrix;                ///< The text line matrix by the positioning operators (for an empty show)
    PDFReal m_leading = 0.0;                ///< The last known TL
    bool m_hasStartMatrix = false;

    bool m_isUnknown = false;
    bool m_isVertical = false;
    bool m_isRightToLeft = false;
    bool m_isWithoutWidth = false;
};

void PDFContentTextModelBuilder::build(const PDFContentNodePointer& textObject)
{
    if (textObject->getState())
    {
        m_leading = textObject->getState()->getState().getTextLeading();
    }

    // An iterative walk over the subtree: each node once, the depth bounded by the tree itself
    // (PDFContentContainer::MAXIMUM_DEPTH)
    std::vector<Frame> stack;
    stack.push_back(Frame{ textObject, 0, -1 });
    while (!stack.empty())
    {
        Frame& frame = stack.back();
        if (frame.childIndex >= frame.node->getChildren().size())
        {
            if (frame.wrapIndex >= 0)
            {
                PDFContentTextWrap& wrap = m_model.m_wraps[size_t(frame.wrapIndex)];
                wrap.itemCount = m_model.m_items.size() - wrap.firstItem;
            }
            stack.pop_back();
            continue;
        }

        const PDFContentNodePointer child = frame.node->getChildren()[frame.childIndex++];
        switch (child->getKind())
        {
            case PDFContentNodeKind::StateRun:
                processStateRun(*child);
                break;

            case PDFContentNodeKind::TextShow:
                processShow(*child);
                break;

            case PDFContentNodeKind::MarkedContent:
            {
                const PDFContentNode::Data& data = child->getData();
                PDFContentTextWrap wrap;
                wrap.firstItem = m_model.m_items.size();
                wrap.depth = stack.size() - 1;
                wrap.node = child->getId();
                wrap.tag = data.tag;
                wrap.mcid = data.mcid;
                wrap.optionalContent = data.optionalContent;
                wrap.actualText = data.actualText;
                m_model.m_wraps.push_back(std::move(wrap));

                if (m_container.isUnclosed(child->getId()) || child->getSuffix().isEmpty())
                {
                    m_isUnknown = true;
                }

                if (stack.size() > size_t(PDFContentContainer::MAXIMUM_DEPTH) + 2)
                {
                    m_isUnknown = true;
                    break;
                }

                stack.push_back(Frame{ child, 0, PDFInteger(m_model.m_wraps.size() - 1) });
                break;
            }

            default:
                // A marked point, an opaque node and every kind the tree does not allow inside of
                // a text object: the model does not rewrite them
                m_isUnknown = true;
                break;
        }
    }

    m_model.computeLines();

    if (!m_hasStartMatrix)
    {
        m_model.m_startMatrix = m_lineMatrix;
    }

    using Editability = PDFContentTextEditability;
    if (m_container.isReadOnly())
    {
        m_model.m_editability = Editability::ReadOnly;
    }
    else if (m_container.isUnclosed(textObject->getId()))
    {
        m_model.m_editability = Editability::NotClosed;
    }
    else if (m_isUnknown)
    {
        m_model.m_editability = Editability::UnknownContent;
    }
    else if (m_isVertical)
    {
        m_model.m_editability = Editability::Vertical;
    }
    else if (m_isRightToLeft)
    {
        m_model.m_editability = Editability::RightToLeft;
    }
    else if (m_isWithoutWidth)
    {
        m_model.m_editability = Editability::NoWidths;
    }
    else
    {
        m_model.m_editability = Editability::Editable;
    }
}

void PDFContentTextModelBuilder::processStateRun(const PDFContentNode& node)
{
    const PDFContentOperationSpan& span = node.getPrefix();
    const PDFContentOperationList& operations = m_container.getOperations();
    if (span.first > operations.getCount() || span.count > operations.getCount() - span.first)
    {
        m_isUnknown = true;
        return;
    }

    if (node.getOverride() && node.getOverride()->properties.count(PDFContentStateProperty::Leading))
    {
        m_leading = node.getOverride()->properties.at(PDFContentStateProperty::Leading).real;
    }

    for (size_t i = span.first; i < span.first + span.count; ++i)
    {
        const PDFContentOperation& operation = operations.getOperation(i);
        if (operation.getFlags().testFlag(PDFContentOperation::Failed) || operation.getFlags().testFlag(PDFContentOperation::Unknown))
        {
            m_isUnknown = true;
            continue;
        }

        const std::vector<PDFReal> numbers = Helper::getNumbers(operation);
        switch (operation.getOperator())
        {
            case PDFContentOperator::TextMoveByOffset:
            case PDFContentOperator::TextSetLeadingAndMoveByOffset:
                if (numbers.size() == 2)
                {
                    m_lineMatrix = QTransform::fromTranslate(numbers[0], numbers[1]) * m_lineMatrix;
                    if (operation.getOperator() == PDFContentOperator::TextSetLeadingAndMoveByOffset)
                    {
                        m_leading = -numbers[1];
                    }
                }
                m_isPositioned = true;
                break;

            case PDFContentOperator::TextSetMatrix:
                if (numbers.size() == 6)
                {
                    m_lineMatrix = QTransform(numbers[0], numbers[1], numbers[2], numbers[3], numbers[4], numbers[5]);
                }
                m_isPositioned = true;
                m_isPositionedByMatrix = true;
                break;

            case PDFContentOperator::TextMoveByLeading:
                m_lineMatrix = QTransform::fromTranslate(0.0, -m_leading) * m_lineMatrix;
                m_isPositioned = true;
                break;

            case PDFContentOperator::TextSetLeading:
                if (numbers.size() == 1)
                {
                    m_leading = numbers[0];
                }
                break;

            default:
                break;
        }
    }
}

size_t PDFContentTextModelBuilder::findRun(const PDFContentNode::Data& data, const PDFContentResolvedStatePointer& state, const PDFContentSymbolicStatePointer& symbolicState)
{
    const PDFObject fontObject = symbolicState ? symbolicState->getSource(PDFContentStateProperty::Font).object : PDFObject();
    const PDFContentTextState& textState = data.textState;

    // Only the runs of the same hash can be equal (R9-3: a scan of every run for each show is
    // quadratic in a text object of many states); equal runs have equal hashes, so nothing is missed
    const size_t hash = PDFContentTextModelHelper::getRunHash(textState, fontObject, state.get());
    std::vector<size_t>& candidates = m_runsByHash[hash];
    for (const size_t i : candidates)
    {
        const PDFContentTextRun& run = m_model.m_runs[i];
        const PDFContentTextState& other = run.textState;
        if (other.font != textState.font || other.realizedFont != textState.realizedFont || other.fontSize != textState.fontSize ||
            other.characterSpacing != textState.characterSpacing || other.wordSpacing != textState.wordSpacing ||
            other.horizontalScaling != textState.horizontalScaling || other.rise != textState.rise ||
            other.renderingMode != textState.renderingMode || !(run.fontObject == fontObject))
        {
            continue;
        }

        if (!run.state || !state)
        {
            continue;
        }

        if (run.state->getCurrentTransformationMatrix() == state->getCurrentTransformationMatrix() &&
            PDFContentResolvedState::getDifference(*run.state, *state).isEmpty() &&
            run.state->hasSoftMask() == state->hasSoftMask())
        {
            return i;
        }
    }

    PDFContentTextRun run;
    run.state = state;
    run.symbolicState = symbolicState;
    run.textState = textState;
    run.fontObject = fontObject;

    const PDFFont* font = textState.font.data();
    run.isType3 = font && font->getFontType() == FontType::Type3;
    run.isVertical = font && font->getFontType() == FontType::Type0 && font->getCMap() && font->getCMap()->isVertical();
    run.usesStandardMetrics = PDFStandardFontMetrics::isUsedFor(font);
    // A fallback font of the provider: a new Type 3 font object of the session, whose /FontName has the tag of the
    // provider (PDFContentFontProvider::FONT_NAME_TAG). A Type 3 font of the document, which a command wrote again as a
    // new object (SetGlyphUnicode), has a provisional reference too, but not the tag. The model has no session here (it
    // is read from a container only), so the name decides, not PDFContentFontProvider::isFallbackFont.
    // Stage E7: an embedded subset of a TrueType font of this editor is recognized by its own name - the tag of its own
    // program (PDFContentFontEmbedding::isEmbeddedFont), also only for a new object of the session.
    const FontDescriptor* descriptor = font ? font->getFontDescriptor() : nullptr;
    const bool hasProviderName = descriptor && descriptor->fontName.startsWith(PDFContentFontProvider::FONT_NAME_TAG);
    const bool isNewObject = fontObject.isReference() && fontObject.getReference().generation == PDFContentEditSession::NEW_OBJECT_GENERATION;
    run.isFallback = isNewObject && ((run.isType3 && hasProviderName) || PDFContentFontEmbedding::isEmbeddedFont(font));

    m_model.m_runs.push_back(std::move(run));
    candidates.push_back(m_model.m_runs.size() - 1);
    return m_model.m_runs.size() - 1;
}

void PDFContentTextModelBuilder::processShow(const PDFContentNode& node)
{
    const PDFContentNode::Data& data = node.getData();
    const PDFContentOperationList& operations = m_container.getOperations();

    PDFContentOperator showOperator = PDFContentOperator::Invalid;
    if (data.prefix.count > 0 && data.prefix.first < operations.getCount())
    {
        const PDFContentOperation& operation = operations.getOperation(data.prefix.first);
        showOperator = operation.getOperator();
        if (operation.getFlags().testFlag(PDFContentOperation::Failed))
        {
            m_isUnknown = true;
        }
    }

    if (!data.textState.font)
    {
        m_isUnknown = true;
    }

    if (node.getOverride())
    {
        // An override on a show: the rewrite of a glyph without a font (pdfcontenttextwriter.h)
        // or something the model does not know
        bool isWithoutFont = !data.textItems.empty();
        for (const PDFContentTextItem& textItem : data.textItems)
        {
            isWithoutFont = isWithoutFont && textItem.kind == PDFContentTextItem::Kind::Glyph && textItem.codeBytes.isEmpty();
        }
        if (!isWithoutFont)
        {
            m_isUnknown = true;
        }
    }

    // ' and " move to the next line first (9.4.3, Table 107)
    if (showOperator == PDFContentOperator::TextNextLineShowText || showOperator == PDFContentOperator::TextSetSpacingAndShowText)
    {
        m_lineMatrix = QTransform::fromTranslate(0.0, -data.textState.leading) * m_lineMatrix;
        m_isPositioned = true;
    }
    m_leading = data.textState.leading;

    // The state of the glyphs is the state behind the operator: " sets Tw and Tc before it shows the
    // string (9.4.3, Table 107: aw Tw ac Tc string '); the state of the node is the one in front of
    // it (R9-5). The leak of the node has the state behind it, when the operator changed one.
    PDFContentResolvedStatePointer state = data.state;
    PDFContentSymbolicStatePointer symbolicState = data.symbolicState;
    const PDFContentStateLeak& leak = node.getLeak();
    if (showOperator == PDFContentOperator::TextSetSpacingAndShowText && leak.endState && leak.endSymbolicState)
    {
        state = leak.endState;
        symbolicState = leak.endSymbolicState;
    }

    const size_t runIndex = findRun(data, state, symbolicState);
    const PDFContentTextRun& run = m_model.m_runs[runIndex];
    if (run.isVertical)
    {
        m_isVertical = true;
    }

    if (data.textItems.empty())
    {
        if (!m_hasStartMatrix)
        {
            m_model.m_startMatrix = m_lineMatrix;
            m_hasStartMatrix = true;
        }
        if (m_isPositioned)
        {
            m_current = m_lineMatrix;
        }
        return;
    }

    // R9-4: the first item of a show positioned by Tm begins its line after a hard line end; ' and "
    // begin their line by T* (a soft line end of a reader's paragraph, as Td)
    const bool isParagraphStart = m_isPositionedByMatrix && showOperator != PDFContentOperator::TextNextLineShowText &&
                                  showOperator != PDFContentOperator::TextSetSpacingAndShowText;
    m_isPositionedByMatrix = false;
    const size_t firstItem = m_model.m_items.size();

    QTransform start = m_isPositioned || !m_hasPrevious ? data.textItems.front().textMatrix : m_current;
    if (run.isVertical)
    {
        start = data.textItems.front().textMatrix;
    }

    // A jump along the same base line (Td on the same line): a spacer of the gap
    if (m_isPositioned && m_hasPrevious && !run.isVertical)
    {
        const std::optional<QPointF> origin = Helper::getOriginIn(start, m_current);
        const QTransform relative = start * m_current.inverted();
        const bool isTranslation = std::abs(relative.m11() - 1.0) < Helper::POSITION_EPSILON && std::abs(relative.m12()) < Helper::POSITION_EPSILON &&
                                   std::abs(relative.m21()) < Helper::POSITION_EPSILON && std::abs(relative.m22() - 1.0) < Helper::POSITION_EPSILON;
        if (origin && isTranslation && std::abs(origin->y()) < Helper::POSITION_EPSILON && std::abs(origin->x()) > Helper::POSITION_EPSILON)
        {
            Item spacer;
            spacer.kind = Item::Kind::Spacer;
            spacer.run = runIndex;
            spacer.textMatrix = m_current;
            spacer.advance = origin->x();
            const PDFReal unit = Helper::GLYPH_UNIT * run.textState.fontSize * run.textState.horizontalScaling * Helper::PERCENT;
            spacer.adjustment = (unit != 0.0 && std::isfinite(unit)) ? -origin->x() / unit : 0.0;
            spacer.sourceIndex = 0;
            m_model.m_items.push_back(std::move(spacer));
        }
    }

    QTransform current = start;
    const PDFFont* font = data.textState.font.data();
    for (size_t index = 0; index < data.textItems.size(); ++index)
    {
        const PDFContentTextItem& textItem = data.textItems[index];

        Item item;
        item.run = runIndex;
        item.sourceShow = node.getId();
        item.sourceIndex = index;

        if (textItem.kind == PDFContentTextItem::Kind::Glyph)
        {
            item.kind = Item::Kind::Glyph;
            item.codeBytes = textItem.codeBytes;
            item.code = textItem.code;
            item.cid = textItem.cid;
            item.text = textItem.unicode;
            item.isWordSpace = textItem.isWordSpace;
            item.hasOutline = textItem.hasOutline;
            item.outline = textItem.outline;
            item.isWithoutFont = textItem.codeBytes.isEmpty();
            item.width = item.isWithoutFont ? textItem.width : PDFContentTextModel::getWidth(font, textItem.codeBytes, textItem.code, textItem.cid);

            if (!item.width)
            {
                m_isWithoutWidth = true;
            }
            if (Helper::isRightToLeft(item.text))
            {
                m_isRightToLeft = true;
            }
        }
        else
        {
            item.kind = Item::Kind::Spacer;
            item.adjustment = textItem.adjustment;
        }

        if (run.isVertical)
        {
            // Vertical text: the positions of the tree builder (the text is not edited)
            item.textMatrix = textItem.textMatrix;
            item.advance = textItem.advance;
        }
        else
        {
            item.textMatrix = current;
            item.advance = Helper::computeAdvance(item, run);
            current = Helper::moved(current, item.advance);
        }

        m_model.m_items.push_back(std::move(item));
    }

    // R9-4: a show begun by Tm begins its line after a hard line end (the flag stays only on the first
    // item of a line, computeLines)
    if (firstItem < m_model.m_items.size())
    {
        m_model.m_items[firstItem].isParagraphStart = isParagraphStart;
    }

    if (!m_hasStartMatrix)
    {
        m_model.m_startMatrix = start;
        m_hasStartMatrix = true;
    }

    m_current = current;
    m_hasPrevious = true;
    m_isPositioned = false;
}

PDFContentTextModel::PDFContentTextModel() = default;

PDFContentTextModel PDFContentTextModel::create(const PDFContentContainer& container, PDFContentNodeId textObjectId)
{
    PDFContentTextModel model;

    const PDFContentNodePointer node = container.getNode(textObjectId);
    if (!node || node->getKind() != PDFContentNodeKind::TextObject)
    {
        return model;
    }

    model.m_textObjectId = textObjectId;
    model.m_beginState = node->getState();
    model.m_beginSymbolicState = node->getSymbolicState();
    model.m_leak = node->getLeak();
    model.m_isClipping = node->hasClipEffect() || node->getData().clipsByText;

    if (const PDFContentStateOverride* override = node->getOverride())
    {
        for (const auto& property : override->properties)
        {
            model.m_overriddenProperties.insert(property.first);
        }
    }

    QTransform matrix = model.m_beginState ? model.m_beginState->getCurrentTransformationMatrix() : QTransform();
    const std::optional<PDFContentStateOverride> effective = container.getEffectiveOverride(textObjectId);
    if (effective)
    {
        matrix = effective->transform * matrix;
    }
    model.m_matrix = matrix;

    PDFContentTextModelBuilder builder(container, model);
    builder.build(node);
    return model;
}

PDFContentTextModel PDFContentTextModel::createEmpty(PDFContentResolvedStatePointer beginState,
                                                     PDFContentSymbolicStatePointer beginSymbolicState,
                                                     const QTransform& matrix,
                                                     PDFContentTextRun run,
                                                     const QTransform& startMatrix)
{
    PDFContentTextModel model;
    model.m_editability = PDFContentTextEditability::Editable;
    model.m_beginState = std::move(beginState);
    model.m_beginSymbolicState = std::move(beginSymbolicState);
    model.m_matrix = matrix;
    model.m_startMatrix = startMatrix;
    model.m_runs.push_back(std::move(run));
    return model;
}

QString PDFContentTextModel::getEditabilityText(PDFContentTextEditability editability)
{
    switch (editability)
    {
        case PDFContentTextEditability::Editable:
            return QString();
        case PDFContentTextEditability::NotText:
            return tr("The object is not a text.");
        case PDFContentTextEditability::ReadOnly:
            return tr("The content of the page cannot be read whole, so its text cannot be edited.");
        case PDFContentTextEditability::NotClosed:
            return tr("The text is not closed in the content, so it cannot be edited. It can still be moved or deleted.");
        case PDFContentTextEditability::UnknownContent:
            return tr("The text contains content the editor cannot rewrite, so its characters cannot be edited. It can still be moved, colored or deleted.");
        case PDFContentTextEditability::NoWidths:
            return tr("The font of this text has no character widths, so the characters cannot be edited. The text can still be moved, colored or deleted.");
        case PDFContentTextEditability::Vertical:
            return tr("Vertical text cannot be edited yet. The text can still be moved, colored or deleted.");
        case PDFContentTextEditability::RightToLeft:
            return tr("Right-to-left text cannot be edited yet. The text can still be moved, colored or deleted.");
    }

    return QString();
}

size_t PDFContentTextModel::getGlyphCount() const
{
    size_t count = 0;
    for (const PDFContentTextModelItem& item : m_items)
    {
        if (item.isGlyph())
        {
            ++count;
        }
    }
    return count;
}

void PDFContentTextModel::computeLines()
{
    // The rule of PDFContentDisplay::getText: the next item stays in the line of the previous
    // one, when its origin in the text space of the previous one is on the base line (within
    // the tolerance of its font size) and its x axis points along +x
    m_lines.clear();
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        bool isSameLine = false;
        if (i > 0)
        {
            const PDFContentTextModelItem& previous = m_items[i - 1];
            const PDFContentTextModelItem& item = m_items[i];
            bool isInvertible = false;
            const QTransform inverse = previous.textMatrix.inverted(&isInvertible);
            if (isInvertible)
            {
                const QTransform relative = item.textMatrix * inverse;
                const QPointF origin = relative.map(QPointF(0.0, 0.0));
                const QPointF axis = relative.map(QPointF(1.0, 0.0)) - origin;
                const PDFReal fontSize = previous.run < m_runs.size() ? std::abs(m_runs[previous.run].textState.fontSize) : 1.0;
                const PDFReal tolerance = LINE_TOLERANCE * (fontSize > 0.0 ? fontSize : 1.0);
                isSameLine = std::abs(origin.y()) <= tolerance && axis.x() > 0.0 && std::abs(axis.y()) <= LINE_TOLERANCE * axis.x();
            }
        }

        if (!isSameLine)
        {
            PDFContentTextLine line;
            line.firstItem = i;
            line.matrix = m_items[i].textMatrix;
            m_lines.push_back(line);
        }
        else
        {
            // A hard line end is a property of the first item of a line only (R9-4)
            m_items[i].isParagraphStart = false;
        }

        m_lines.back().itemCount++;
        m_items[i].line = m_lines.size() - 1;
    }
}

QPolygonF PDFContentTextModel::getItemQuad(size_t index) const
{
    if (index >= m_items.size() || m_items[index].run >= m_runs.size())
    {
        return QPolygonF();
    }

    const PDFContentTextModelItem& item = m_items[index];
    const PDFContentTextRun& run = m_runs[item.run];
    const auto [descent, ascent] = PDFContentTextModelHelper::getVerticalExtent(run);

    PDFReal width = item.advance;
    if (item.isGlyph() && item.width)
    {
        width = *item.width * run.textState.fontSize * run.textState.horizontalScaling * PDFContentTextModelHelper::PERCENT;
    }

    QPolygonF quad;
    quad << QPointF(0.0, descent) << QPointF(width, descent) << QPointF(width, ascent) << QPointF(0.0, ascent);
    return item.textMatrix.map(quad);
}

QLineF PDFContentTextModel::getCaretLine(size_t position) const
{
    if (position > m_items.size())
    {
        return QLineF();
    }

    if (m_items.empty())
    {
        PDFReal fontSize = m_beginState ? m_beginState->getState().getTextFontSize() : 0.0;
        if (!m_runs.empty())
        {
            fontSize = m_runs.back().textState.fontSize;
        }
        if (fontSize == 0.0 || !std::isfinite(fontSize))
        {
            fontSize = 1.0;
        }
        return m_startMatrix.map(QLineF(0.0, -0.2 * fontSize, 0.0, 0.8 * fontSize));
    }

    const bool isLineEnd = position > 0 && (position == m_items.size() || m_items[position].line != m_items[position - 1].line);
    const size_t index = isLineEnd ? position - 1 : position;
    const PDFContentTextModelItem& item = m_items[index];
    const PDFReal x = isLineEnd ? item.advance : 0.0;
    const auto [descent, ascent] = item.run < m_runs.size() ? PDFContentTextModelHelper::getVerticalExtent(m_runs[item.run]) : std::make_pair(-0.2, 0.8);
    return item.textMatrix.map(QLineF(x, descent, x, ascent));
}

QLineF PDFContentTextModel::getCaretLine(size_t position, bool isLineStart) const
{
    if (isLineStart && position < m_items.size())
    {
        const PDFContentTextModelItem& item = m_items[position];
        const auto [descent, ascent] = item.run < m_runs.size() ? PDFContentTextModelHelper::getVerticalExtent(m_runs[item.run]) : std::make_pair(-0.2, 0.8);
        return item.textMatrix.map(QLineF(0.0, descent, 0.0, ascent));
    }

    return getCaretLine(position);
}

size_t PDFContentTextModel::hitTest(const QPointF& point) const
{
    if (m_items.empty())
    {
        return 0;
    }

    // The nearest line: the distance of the point to the band of its glyphs
    size_t bestLine = 0;
    PDFReal bestDistance = std::numeric_limits<PDFReal>::infinity();
    for (size_t lineIndex = 0; lineIndex < m_lines.size(); ++lineIndex)
    {
        const PDFContentTextLine& line = m_lines[lineIndex];
        bool isInvertible = false;
        const QTransform inverse = line.matrix.inverted(&isInvertible);
        if (!isInvertible)
        {
            continue;
        }

        const QPointF local = inverse.map(point);
        const PDFContentTextModelItem& first = m_items[line.firstItem];
        const auto [descent, ascent] = first.run < m_runs.size() ? PDFContentTextModelHelper::getVerticalExtent(m_runs[first.run]) : std::make_pair(-0.2, 0.8);
        const PDFReal low = std::min(descent, ascent);
        const PDFReal high = std::max(descent, ascent);
        const PDFReal distance = local.y() < low ? low - local.y() : (local.y() > high ? local.y() - high : 0.0);

        // The distance in the object space (the line space may be scaled)
        const PDFReal scale = std::sqrt(std::abs(line.matrix.determinant()));
        const PDFReal objectDistance = distance * (scale > 0.0 ? scale : 1.0);
        if (objectDistance < bestDistance)
        {
            bestDistance = objectDistance;
            bestLine = lineIndex;
        }
    }

    // The nearest boundary of the items of the line along its base line
    const PDFContentTextLine& line = m_lines[bestLine];
    bool isInvertible = false;
    const QTransform inverse = line.matrix.inverted(&isInvertible);
    if (!isInvertible)
    {
        return line.firstItem;
    }

    const PDFReal x = inverse.map(point).x();
    size_t bestPosition = line.firstItem;
    PDFReal bestOffset = std::numeric_limits<PDFReal>::infinity();
    for (size_t i = line.firstItem; i <= line.firstItem + line.itemCount; ++i)
    {
        PDFReal boundary = 0.0;
        if (i < line.firstItem + line.itemCount)
        {
            boundary = (m_items[i].textMatrix * inverse).map(QPointF(0.0, 0.0)).x();
        }
        else
        {
            const PDFContentTextModelItem& last = m_items[i - 1];
            boundary = (last.textMatrix * inverse).map(QPointF(last.advance, 0.0)).x();
        }

        const PDFReal offset = std::abs(boundary - x);
        if (offset < bestOffset)
        {
            bestOffset = offset;
            bestPosition = i;
        }
    }

    return bestPosition;
}

std::optional<size_t> PDFContentTextModel::getItemAt(const QPointF& point) const
{
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        if (getItemQuad(i).containsPoint(point, Qt::OddEvenFill))
        {
            return i;
        }
    }
    return std::nullopt;
}

size_t PDFContentTextModel::getLineOfPosition(size_t position) const
{
    if (m_items.empty())
    {
        return 0;
    }

    if (position >= m_items.size())
    {
        return m_items.back().line;
    }

    if (position > 0 && m_items[position].line != m_items[position - 1].line)
    {
        return m_items[position - 1].line;
    }

    return m_items[position].line;
}

size_t PDFContentTextModel::getLineStart(size_t position) const
{
    if (m_lines.empty())
    {
        return 0;
    }
    return m_lines[getLineOfPosition(position)].firstItem;
}

size_t PDFContentTextModel::getLineEnd(size_t position) const
{
    if (m_lines.empty())
    {
        return 0;
    }
    const PDFContentTextLine& line = m_lines[getLineOfPosition(position)];
    return line.firstItem + line.itemCount;
}

size_t PDFContentTextModel::getPreviousWordStart(size_t position) const
{
    size_t current = std::min(position, m_items.size());
    while (current > 0 && !PDFContentTextModelHelper::isWordItem(m_items[current - 1]))
    {
        --current;
    }

    if (current == 0)
    {
        return 0;
    }

    const size_t line = m_items[current - 1].line;
    while (current > 0 && PDFContentTextModelHelper::isWordItem(m_items[current - 1]) && m_items[current - 1].line == line)
    {
        --current;
    }
    return current;
}

size_t PDFContentTextModel::getNextWordEnd(size_t position) const
{
    size_t current = std::min(position, m_items.size());
    while (current < m_items.size() && !PDFContentTextModelHelper::isWordItem(m_items[current]))
    {
        ++current;
    }

    if (current >= m_items.size())
    {
        return m_items.size();
    }

    const size_t line = m_items[current].line;
    while (current < m_items.size() && PDFContentTextModelHelper::isWordItem(m_items[current]) && m_items[current].line == line)
    {
        ++current;
    }
    return current;
}

std::pair<size_t, size_t> PDFContentTextModel::getWordAt(size_t position) const
{
    size_t index = position;
    if (index >= m_items.size() || !PDFContentTextModelHelper::isWordItem(m_items[index]))
    {
        if (index > 0 && index - 1 < m_items.size() && PDFContentTextModelHelper::isWordItem(m_items[index - 1]))
        {
            index = index - 1;
        }
        else
        {
            return std::make_pair(position, position);
        }
    }

    const size_t line = m_items[index].line;
    size_t first = index;
    while (first > 0 && PDFContentTextModelHelper::isWordItem(m_items[first - 1]) && m_items[first - 1].line == line)
    {
        --first;
    }

    size_t end = index + 1;
    while (end < m_items.size() && PDFContentTextModelHelper::isWordItem(m_items[end]) && m_items[end].line == line)
    {
        ++end;
    }

    return std::make_pair(first, end);
}

QString PDFContentTextModel::getText() const
{
    return getText(0, m_items.size());
}

QString PDFContentTextModel::getText(size_t first, size_t count) const
{
    QString text;
    const size_t end = std::min(m_items.size(), first + std::min(count, m_items.size()));
    for (size_t i = first; i < end; ++i)
    {
        const PDFContentTextModelItem& item = m_items[i];
        if (i > first && item.line != m_items[i - 1].line)
        {
            text.append(QChar(u'\n'));
        }

        if (item.isGlyph())
        {
            text.append(item.text.isEmpty() ? QString(QChar(QChar::ReplacementCharacter)) : item.text);
        }
        else if (item.run < m_runs.size() && std::abs(item.advance) >= 0.25 * std::abs(m_runs[item.run].textState.fontSize) && item.advance > 0.0)
        {
            text.append(QChar(u' '));
        }
    }
    return text;
}

std::vector<size_t> PDFContentTextModel::getTextItems() const
{
    std::vector<size_t> result;
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        const PDFContentTextModelItem& item = m_items[i];
        if (i > 0 && item.line != m_items[i - 1].line)
        {
            result.push_back(i);
        }

        if (item.isGlyph())
        {
            const qsizetype length = item.text.isEmpty() ? 1 : item.text.size();
            result.insert(result.end(), size_t(length), i);
        }
        else if (item.run < m_runs.size() && std::abs(item.advance) >= 0.25 * std::abs(m_runs[item.run].textState.fontSize) && item.advance > 0.0)
        {
            result.push_back(i);
        }
    }
    return result;
}

PDFContentTextRangeState PDFContentTextModel::getRangeState(size_t first, size_t count) const
{
    PDFContentTextRangeState state;

    bool isFirst = true;
    bool isMixedFont = false;
    bool isMixedSize = false;
    bool isMixedCharacterSpacing = false;
    bool isMixedWordSpacing = false;
    bool isMixedScaling = false;
    bool isMixedRise = false;
    bool isMixedLeading = false;
    bool isMixedMode = false;
    bool isMixedFill = false;
    bool isMixedStroke = false;

    // Each value: the first glyph sets it, a differing one makes it mixed
    auto merge = [&isFirst](auto& value, const auto& newValue, bool& isMixed)
    {
        if (isMixed)
        {
            return;
        }
        if (isFirst)
        {
            value = newValue;
        }
        else if (!value || !(*value == newValue))
        {
            value.reset();
            isMixed = true;
        }
    };

    const size_t end = std::min(m_items.size(), first + std::min(count, m_items.size()));

    // An item of the range is inside of a wrap with /ActualText: the range and the items of the wrap
    // meet (one pass over the wraps, R9-3 - not a pass per item)
    for (const PDFContentTextWrap& wrap : m_wraps)
    {
        if (first < end && wrap.actualText && wrap.itemCount > 0 && wrap.firstItem < end && first < wrap.firstItem + wrap.itemCount)
        {
            state.isInActualText = true;
            break;
        }
    }

    for (size_t i = first; i < end; ++i)
    {
        const PDFContentTextModelItem& item = m_items[i];
        if (!item.isGlyph() || item.run >= m_runs.size())
        {
            continue;
        }

        const PDFContentTextRun& run = m_runs[item.run];
        ++state.glyphCount;
        state.hasType3 = state.hasType3 || run.isType3;
        state.hasFallback = state.hasFallback || run.isFallback;
        state.hasGlyphWithoutUnicode = state.hasGlyphWithoutUnicode || item.text.isEmpty();
        state.hasGlyphWithoutFont = state.hasGlyphWithoutFont || item.isWithoutFont;

        merge(state.fontName, PDFContentTextModelHelper::getFontName(run), isMixedFont);
        merge(state.fontSize, run.textState.fontSize, isMixedSize);
        merge(state.characterSpacing, run.textState.characterSpacing, isMixedCharacterSpacing);
        merge(state.wordSpacing, run.textState.wordSpacing, isMixedWordSpacing);
        merge(state.horizontalScaling, run.textState.horizontalScaling, isMixedScaling);
        merge(state.rise, run.textState.rise, isMixedRise);
        merge(state.leading, run.textState.leading, isMixedLeading);
        merge(state.renderingMode, run.textState.renderingMode, isMixedMode);
        if (run.state)
        {
            merge(state.fillColor, run.state->getState().getFillColor(), isMixedFill);
            merge(state.strokeColor, run.state->getState().getStrokeColor(), isMixedStroke);
        }
        isFirst = false;
    }

    return state;
}

std::optional<size_t> PDFContentTextModel::getRunAt(size_t position) const
{
    if (m_items.empty())
    {
        return m_runs.empty() ? std::nullopt : std::optional<size_t>(m_runs.size() - 1);
    }

    const size_t line = getLineOfPosition(position);
    const size_t clamped = std::min(position, m_items.size());

    // The glyph in front of the position on its line, else a spacer there
    for (size_t i = clamped; i > 0; --i)
    {
        const PDFContentTextModelItem& item = m_items[i - 1];
        if (item.line != line)
        {
            break;
        }
        if (item.isGlyph() && !item.isWithoutFont)
        {
            return item.run;
        }
    }

    for (size_t i = clamped; i < m_items.size() && m_items[i].line == line; ++i)
    {
        if (m_items[i].isGlyph() && !m_items[i].isWithoutFont)
        {
            return m_items[i].run;
        }
    }

    if (clamped > 0 && m_items[clamped - 1].line == line)
    {
        return m_items[clamped - 1].run;
    }
    if (clamped < m_items.size())
    {
        return m_items[clamped].run;
    }
    return m_items.back().run;
}

QByteArray PDFContentTextModel::encodeInRun(size_t run, char32_t codePoint) const
{
    if (run >= m_runs.size() || isRefusedCharacter(codePoint))
    {
        return QByteArray();
    }

    const PDFContentTextRun& textRun = m_runs[run];
    const PDFFont* font = textRun.textState.font.data();
    if (!font || textRun.isVertical)
    {
        return QByteArray();
    }

    // 1) a code, which decodes back to the same character
    const QByteArray bytes = font->encodeCharacter(codePoint);
    if (bytes.isEmpty())
    {
        return QByteArray();
    }

    const std::vector<PDFContentTextLayout::Code> codes = PDFContentTextLayout::decodeString(font, bytes);
    if (codes.size() != 1 || codes.front().bytes != bytes)
    {
        return QByteArray();
    }

    const PDFContentTextLayout::Code& code = codes.front();
    if (PDFContentTextLayout::getUnicode(font, code) != QString::fromUcs4(&codePoint, 1))
    {
        return QByteArray();
    }

    // 2) the font program has the glyph of the code (a subset gives a code also for a glyph it does not have)
    if (const PDFType3Font* type3Font = dynamic_cast<const PDFType3Font*>(font))
    {
        if (!type3Font->getContentStream(static_cast<int>(code.code)))
        {
            return QByteArray();
        }
    }
    else if (textRun.isFallback && !textRun.textState.realizedFont && PDFContentFontEmbedding::isEmbeddedFont(font))
    {
        // Stage E7: an embedded subset of this editor without a realized font (a run of the commands): its program was
        // made for exactly the CIDs of its /W (pdfcontentfonts.h, contract 3). Asked only for a font named by a new
        // object of the session (isFallback, as the builder of the model asks): a font of the document without a
        // realized font (its program cannot be read) is never hashed per typed character and is never typed into
        const PDFType0Font* type0Font = dynamic_cast<const PDFType0Font*>(font);
        if (!type0Font || !type0Font->hasExplicitGlyphAdvance(code.cid))
        {
            return QByteArray();
        }
    }
    else
    {
        if (!textRun.textState.realizedFont)
        {
            return QByteArray();
        }

        TextSequence sequence;
        PDFRenderErrorReporterDummy reporter;
        try
        {
            textRun.textState.realizedFont->fillTextSequence(bytes, sequence, &reporter);
        }
        catch (const PDFException&)
        {
            return QByteArray();
        }
        catch (const PDFRendererException&)
        {
            return QByteArray();
        }

        bool hasGlyph = false;
        for (const TextSequenceItem& item : sequence.items)
        {
            if (item.code == code.code && (item.glyph || item.characterContentStream))
            {
                hasGlyph = true;
                break;
            }
        }

        if (!hasGlyph)
        {
            return QByteArray();
        }
    }

    // 3) a width of the model
    if (!getWidth(font, code.bytes, code.code, code.cid))
    {
        return QByteArray();
    }

    return bytes;
}

std::vector<PDFContentTextEncoding> PDFContentTextModel::classifyText(const QString& text, size_t position, PDFContentFontProvider* provider) const
{
    std::vector<PDFContentTextEncoding> result;
    const std::optional<size_t> run = getRunAt(position);

    for (const uint value : text.toUcs4())
    {
        const char32_t codePoint = char32_t(value);
        if (codePoint == U'\n' || codePoint == U'\r' || codePoint == U'\x2028')
        {
            result.push_back(PDFContentTextEncoding::Font);
            continue;
        }

        if (isRefusedCharacter(codePoint))
        {
            result.push_back(PDFContentTextEncoding::Refused);
            continue;
        }

        if (run && !encodeInRun(*run, codePoint).isEmpty())
        {
            result.push_back(PDFContentTextEncoding::Font);
            continue;
        }

        if (!provider)
        {
            result.push_back(PDFContentTextEncoding::Fallback);
            continue;
        }

        PDFContentFontRequest request;
        if (run)
        {
            request.similarToFont = m_runs[*run].textState.font;
        }
        result.push_back(provider->hasGlyph(codePoint, request) ? PDFContentTextEncoding::Fallback : PDFContentTextEncoding::WithoutFont);
    }

    return result;
}

bool PDFContentTextModel::isRefusedCharacter(char32_t codePoint)
{
    if (codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF))
    {
        return true;
    }

    // Noncharacters (The Unicode Standard, 23.7)
    if ((codePoint >= 0xFDD0 && codePoint <= 0xFDEF) || (codePoint & 0xFFFE) == 0xFFFE)
    {
        return true;
    }

    // Bidirectional formatting characters (UAX #9, 2.1 - 2.6)
    if (codePoint == 0x200E || codePoint == 0x200F || codePoint == 0x061C || (codePoint >= 0x202A && codePoint <= 0x202E) || (codePoint >= 0x2066 && codePoint <= 0x2069))
    {
        return true;
    }

    return QChar::category(codePoint) == QChar::Other_Control;
}

std::optional<PDFReal> PDFContentTextModel::getWidth(const PDFFont* font, const QByteArray& codeBytes, unsigned int code, CID cid)
{
    if (!font || codeBytes.isEmpty())
    {
        return std::nullopt;
    }

    PDFContentTextLayout::Code layoutCode;
    layoutCode.bytes = codeBytes;
    layoutCode.code = code;
    layoutCode.cid = cid;

    // The one width of a glyph of the layout, the tree builder and the display: the dictionary, else
    // the AFM files (zadani.md 12.4)
    return PDFContentTextLayout::getWidth(font, layoutCode);
}

PDFContentTextModel PDFContentTextModel::removed(size_t first, size_t count) const
{
    PDFContentTextModel result = *this;
    if (first >= m_items.size() || count == 0)
    {
        return result;
    }

    count = std::min(count, m_items.size() - first);
    const size_t last = first + count - 1;
    const size_t lastLine = m_items[last].line;

    // Where the rest of the line of the last removed item goes: behind the item in front of the
    // range on its line, else to the place of the first removed item
    QTransform start = m_items[first].textMatrix;
    if (first > 0 && m_items[first - 1].line == m_items[first].line)
    {
        start = PDFContentTextModelHelper::moved(m_items[first - 1].textMatrix, m_items[first - 1].advance);
    }

    size_t tailEnd = last + 1;
    while (tailEnd < m_items.size() && m_items[tailEnd].line == lastLine)
    {
        ++tailEnd;
    }
    PDFContentTextModelHelper::moveBlock(result.m_items, last + 1, tailEnd, start);

    const size_t markerRun = m_items[first].run;

    // R9-4: a hard line end in front of the range stays in front of what follows the range
    const bool isFirstLineStart = first == 0 || m_items[first - 1].line != m_items[first].line;
    const bool isParagraphStart = isFirstLineStart && m_items[first].isParagraphStart;

    result.m_items.erase(result.m_items.begin() + std::ptrdiff_t(first), result.m_items.begin() + std::ptrdiff_t(first + count));
    if (isParagraphStart && first < result.m_items.size())
    {
        result.m_items[first].isParagraphStart = true;
    }

    for (PDFContentTextWrap& wrap : result.m_wraps)
    {
        auto map = [first, count](size_t index)
        {
            return index <= first ? index : (index >= first + count ? index - count : first);
        };
        const size_t wrapEnd = map(wrap.firstItem + wrap.itemCount);
        wrap.firstItem = map(wrap.firstItem);
        wrap.itemCount = wrapEnd - wrap.firstItem;
    }

    if (result.m_items.empty())
    {
        // An empty text keeps its run and its place: one zero spacer (written as "[0] TJ")
        result.m_items.push_back(PDFContentTextModelHelper::createLineMarker(markerRun, start));
        result.m_startMatrix = start;
    }

    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::inserted(size_t position, std::vector<PDFContentTextModelItem> items) const
{
    return inserted(position, std::move(items), false);
}

PDFContentTextModel PDFContentTextModel::inserted(size_t position, std::vector<PDFContentTextModelItem> items, bool isLineStart) const
{
    PDFContentTextModel result = *this;
    if (items.empty())
    {
        return result;
    }

    position = std::min(position, m_items.size());

    // The origin of the first new item: the end of the item in front on its line, else the
    // place of the item behind, else the start of an empty text
    QTransform origin = m_startMatrix;
    bool hasTail = false;
    if (!m_items.empty())
    {
        const bool isLineEnd = position > 0 && (position == m_items.size() || (m_items[position].line != m_items[position - 1].line && !isLineStart));
        if (isLineEnd)
        {
            origin = PDFContentTextModelHelper::moved(m_items[position - 1].textMatrix, m_items[position - 1].advance);
        }
        else
        {
            origin = m_items[position].textMatrix;
            hasTail = true;
        }
    }

    for (PDFContentTextModelItem& item : items)
    {
        item.textMatrix = origin;
        if (item.run < m_runs.size())
        {
            item.advance = PDFContentTextModelHelper::computeAdvance(item, m_runs[item.run]);
        }
        origin = PDFContentTextModelHelper::moved(origin, item.advance);
    }

    if (hasTail)
    {
        size_t tailEnd = position;
        const size_t line = m_items[position].line;
        while (tailEnd < m_items.size() && m_items[tailEnd].line == line)
        {
            ++tailEnd;
        }
        PDFContentTextModelHelper::moveBlock(result.m_items, position, tailEnd, origin);

        // R9-4: in front of the first item of a line the new first item takes its hard line end
        const bool isAtLineStart = position == 0 || m_items[position - 1].line != m_items[position].line;
        if (isAtLineStart && m_items[position].isParagraphStart)
        {
            items.front().isParagraphStart = true;
        }
    }

    const size_t inserted = items.size();
    result.m_items.insert(result.m_items.begin() + std::ptrdiff_t(position), std::make_move_iterator(items.begin()), std::make_move_iterator(items.end()));
    PDFContentTextModelHelper::insertIntoWraps(result.m_wraps, position, inserted);

    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::withRun(PDFContentTextRun run, size_t* index) const
{
    PDFContentTextModel result = *this;
    *index = result.m_runs.size();
    result.m_runs.push_back(std::move(run));
    return result;
}

PDFContentTextModel PDFContentTextModel::splitLine(size_t position) const
{
    PDFContentTextModel result = *this;
    const std::optional<size_t> runIndex = getRunAt(position);
    if (!runIndex)
    {
        return result;
    }

    if (result.m_items.empty())
    {
        result.m_items.push_back(PDFContentTextModelHelper::createLineMarker(*runIndex, m_startMatrix));
        result.computeLines();
        position = 1;
    }

    position = std::min(position, result.m_items.size());
    const size_t lineIndex = result.getLineOfPosition(position);
    const PDFContentTextLine line = result.m_lines[lineIndex];
    const PDFReal leading = PDFContentTextModelHelper::getLeading(result.m_runs[*runIndex]);

    bool isInvertible = false;
    const QTransform inverseLine = line.matrix.inverted(&isInvertible);
    if (!isInvertible)
    {
        return result;
    }

    const QTransform newLineStart = QTransform::fromTranslate(0.0, -leading) * line.matrix;
    const QTransform objectMove = inverseLine * QTransform::fromTranslate(0.0, -leading) * line.matrix;
    const size_t lineEnd = line.firstItem + line.itemCount;

    // The lines behind move down by the leading
    for (size_t i = lineEnd; i < result.m_items.size(); ++i)
    {
        result.m_items[i].textMatrix = result.m_items[i].textMatrix * objectMove;
    }

    if (position < lineEnd)
    {
        PDFContentTextModelHelper::moveBlock(result.m_items, position, lineEnd, newLineStart);

        // R9-4: the new line begins after a hard line end
        const bool isParagraphStart = result.m_items[position].isParagraphStart;
        result.m_items[position].isParagraphStart = true;
        if (position == line.firstItem)
        {
            // The line itself stays as an empty line (with the line end in front of it)
            PDFContentTextModelItem marker = PDFContentTextModelHelper::createLineMarker(*runIndex, line.matrix);
            marker.isParagraphStart = isParagraphStart;
            result.m_items.insert(result.m_items.begin() + std::ptrdiff_t(position), std::move(marker));
            for (PDFContentTextWrap& wrap : result.m_wraps)
            {
                if (wrap.firstItem >= position)
                {
                    wrap.firstItem += 1;
                }
                else if (wrap.firstItem + wrap.itemCount > position)
                {
                    wrap.itemCount += 1;
                }
            }
        }
    }
    else
    {
        // Enter at the end of a line: a new empty line (after a hard line end, R9-4)
        PDFContentTextModelItem marker = PDFContentTextModelHelper::createLineMarker(*runIndex, newLineStart);
        marker.isParagraphStart = true;
        result.m_items.insert(result.m_items.begin() + std::ptrdiff_t(lineEnd), std::move(marker));
        for (PDFContentTextWrap& wrap : result.m_wraps)
        {
            if (wrap.firstItem > lineEnd || (wrap.firstItem == lineEnd && wrap.itemCount == 0))
            {
                wrap.firstItem += 1;
            }
            else if (wrap.firstItem + wrap.itemCount >= lineEnd && wrap.firstItem < lineEnd)
            {
                wrap.itemCount += 1;
            }
        }
    }

    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::withRuns(std::vector<PDFContentTextRun> runs, const std::vector<size_t>& itemRuns) const
{
    PDFContentTextModel result = *this;
    result.m_runs = std::move(runs);
    for (size_t i = 0; i < result.m_items.size() && i < itemRuns.size(); ++i)
    {
        result.m_items[i].run = std::min(itemRuns[i], result.m_runs.empty() ? size_t(0) : result.m_runs.size() - 1);
    }
    return result;
}

PDFContentTextModel PDFContentTextModel::withLeak(PDFContentStateLeak leak) const
{
    PDFContentTextModel result = *this;
    result.m_leak = std::move(leak);
    return result;
}

PDFContentTextModel PDFContentTextModel::withWraps(std::vector<PDFContentTextWrap> wraps) const
{
    PDFContentTextModel result = *this;
    result.m_wraps = std::move(wraps);
    return result;
}

PDFReal PDFContentTextModel::getBlockLeft(PDFReal width, int alignment) const
{
    if (m_lines.empty())
    {
        return 0.0;
    }

    const PDFContentTextLine& line = m_lines.front();
    // A first line wider than the block is no line of a wrapped layout (a text, which is wrapped
    // for the first time): the block begins at its origin
    const PDFReal lineWidth = PDFContentTextModelHelper::getVisibleWidth(m_items, line.firstItem, line.firstItem + line.itemCount);
    if (lineWidth > width)
    {
        return 0.0;
    }
    return -PDFContentTextModelHelper::getAlignmentOffset(width, lineWidth, alignment);
}

PDFContentTextModel PDFContentTextModel::wrapped(PDFReal width, int alignment) const
{
    return wrapped(width, alignment, getBlockLeft(width, alignment));
}

PDFContentTextModel PDFContentTextModel::wrapped(PDFReal width, int alignment, PDFReal left) const
{
    using Helper = PDFContentTextModelHelper;

    PDFContentTextModel result = *this;
    if (m_items.empty() || m_lines.empty() || !(width > 0.0) || !std::isfinite(width) || !std::isfinite(left))
    {
        return result;
    }

    // The new lines: [first, end) of the items, in the order of the items
    std::vector<std::pair<size_t, size_t>> newLines;

    // Paragraphs: a line, which ends with a space, continues in the next line (the wrap leaves the
    // space at the end of a broken line), unless the next line begins after a hard line end (Enter,
    // R9-4: PDFContentTextModelItem::isParagraphStart); every other line ends its paragraph
    size_t lineIndex = 0;
    while (lineIndex < m_lines.size())
    {
        size_t lastLine = lineIndex;
        while (lastLine + 1 < m_lines.size())
        {
            if (m_items[m_lines[lastLine + 1].firstItem].isParagraphStart)
            {
                break;
            }

            const PDFContentTextLine& line = m_lines[lastLine];
            size_t lastGlyph = line.firstItem + line.itemCount;
            while (lastGlyph > line.firstItem && !m_items[lastGlyph - 1].isGlyph())
            {
                --lastGlyph;
            }
            if (lastGlyph == line.firstItem || !Helper::isSpaceItem(m_items[lastGlyph - 1]))
            {
                break;
            }
            ++lastLine;
        }

        const size_t first = m_lines[lineIndex].firstItem;
        const size_t end = m_lines[lastLine].firstItem + m_lines[lastLine].itemCount;

        // Greedy: a line takes items until its visible width would exceed the width; it breaks
        // behind the last space of the line (a word longer than the line is not broken)
        size_t lineStart = first;
        while (lineStart < end)
        {
            PDFReal lineWidth = 0.0;
            size_t lastBreak = lineStart;
            size_t current = lineStart;
            size_t lineEnd = end;
            while (current < end)
            {
                lineWidth += m_items[current].advance;
                const bool isSpace = Helper::isSpaceItem(m_items[current]);
                if (!isSpace && lineWidth > width && lastBreak > lineStart)
                {
                    lineEnd = lastBreak;
                    break;
                }
                ++current;
                if (isSpace)
                {
                    lastBreak = current;
                }
            }

            newLines.emplace_back(lineStart, lineEnd);
            lineStart = lineEnd;
        }

        lineIndex = lastLine + 1;
    }

    // The lines are stacked from the first one down by the leading of their first item
    const QTransform base = m_lines.front().matrix;
    PDFReal y = 0.0;
    for (size_t k = 0; k < newLines.size(); ++k)
    {
        const auto [first, end] = newLines[k];
        if (k > 0)
        {
            const size_t run = m_items[first].run;
            y += run < m_runs.size() ? Helper::getLeading(m_runs[run]) : 1.0;
        }

        const PDFReal lineWidth = Helper::getVisibleWidth(m_items, first, end);
        QTransform current = QTransform::fromTranslate(left + Helper::getAlignmentOffset(width, lineWidth, alignment), -y) * base;
        for (size_t i = first; i < end; ++i)
        {
            result.m_items[i].textMatrix = current;
            current = Helper::moved(current, m_items[i].advance);
        }
    }

    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::extracted(size_t first, size_t count) const
{
    PDFContentTextModel result = *this;
    first = std::min(first, m_items.size());
    count = std::min(count, m_items.size() - first);

    result.m_items.assign(m_items.begin() + std::ptrdiff_t(first), m_items.begin() + std::ptrdiff_t(first + count));
    result.m_wraps.clear();
    for (const PDFContentTextWrap& wrap : m_wraps)
    {
        const size_t wrapFirst = std::max(wrap.firstItem, first);
        const size_t wrapEnd = std::min(wrap.firstItem + wrap.itemCount, first + count);
        if (wrapFirst < wrapEnd)
        {
            PDFContentTextWrap cut = wrap;
            cut.firstItem = wrapFirst - first;
            cut.itemCount = wrapEnd - wrapFirst;
            result.m_wraps.push_back(cut);
        }
    }

    if (!result.m_items.empty())
    {
        result.m_startMatrix = result.m_items.front().textMatrix;
    }
    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::relaidOutLines(const std::vector<size_t>& lines) const
{
    PDFContentTextModel result = *this;
    for (const size_t lineIndex : lines)
    {
        if (lineIndex >= m_lines.size())
        {
            continue;
        }

        // Each item moves by the change of the advances in front of it on its line (R9-14): the move of
        // an item, which is no advance (a Td or a Tm inside of the line), is kept
        const PDFContentTextLine& line = m_lines[lineIndex];
        QPointF shift(0.0, 0.0);
        for (size_t i = line.firstItem; i < line.firstItem + line.itemCount; ++i)
        {
            PDFContentTextModelItem& item = result.m_items[i];
            const QTransform original = item.textMatrix;
            const QTransform shifted = original * QTransform::fromTranslate(shift.x(), shift.y());
            if (PDFGeometryUtils::isFiniteAffineMatrix(shifted))
            {
                item.textMatrix = shifted;
            }

            const PDFReal oldAdvance = item.advance;
            if (item.run < result.m_runs.size())
            {
                item.advance = PDFContentTextModelHelper::computeAdvance(item, result.m_runs[item.run]);
            }

            // The change of the advance along x of the text space of the item, in the object space
            const QPointF change = original.map(QPointF(item.advance - oldAdvance, 0.0)) - original.map(QPointF(0.0, 0.0));
            if (std::isfinite(change.x()) && std::isfinite(change.y()))
            {
                shift += change;
            }
        }
    }
    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::joinedLine(size_t position) const
{
    using Helper = PDFContentTextModelHelper;

    PDFContentTextModel result = *this;
    if (position == 0 || position >= m_items.size())
    {
        return result;
    }

    const size_t lineIndex = m_items[position].line;
    if (lineIndex == 0 || lineIndex >= m_lines.size() || m_lines[lineIndex].firstItem != position)
    {
        return result;
    }

    const PDFContentTextLine& previous = m_lines[lineIndex - 1];
    const PDFContentTextLine& line = m_lines[lineIndex];
    bool isInvertible = false;
    const QTransform inversePrevious = previous.matrix.inverted(&isInvertible);
    if (!isInvertible || previous.itemCount == 0 || line.itemCount == 0)
    {
        return result;
    }

    // The origin of the line in the line space of the line before: its y is minus the distance of the base lines,
    // which the lines behind move up by (the inverse of the move of Enter, splitLine)
    const PDFReal distance = (line.matrix * inversePrevious).dy();
    const QTransform up = inversePrevious * QTransform::fromTranslate(0.0, -distance) * previous.matrix;
    if (!PDFGeometryUtils::isFiniteAffineMatrix(up))
    {
        return result;
    }

    const size_t lineEnd = line.firstItem + line.itemCount;
    for (size_t i = lineEnd; i < result.m_items.size(); ++i)
    {
        result.m_items[i].textMatrix = result.m_items[i].textMatrix * up;
    }

    // The items of the line continue behind the last item of the line before (on an empty line before: at its start)
    const size_t lastPrevious = previous.firstItem + previous.itemCount - 1;
    const bool isPreviousEmpty = previous.itemCount == 1 && !m_items[lastPrevious].isGlyph();
    const bool isLineEmpty = line.itemCount == 1 && !m_items[line.firstItem].isGlyph();
    const QTransform start = isPreviousEmpty ? m_items[lastPrevious].textMatrix : Helper::moved(m_items[lastPrevious].textMatrix, m_items[lastPrevious].advance);
    Helper::moveBlock(result.m_items, line.firstItem, lineEnd, start);
    result.computeLines();

    // The spacer of an empty line of the two goes (the one of the joined line, when both are empty)
    if (isLineEmpty)
    {
        return result.removed(line.firstItem, 1);
    }
    if (isPreviousEmpty)
    {
        return result.removed(lastPrevious, 1);
    }
    return result;
}

PDFContentTextModel PDFContentTextModel::withLinePitch(const std::vector<size_t>& lines, PDFReal pitch) const
{
    PDFContentTextModel result = *this;
    if (!std::isfinite(pitch) || m_lines.size() < 2)
    {
        return result;
    }

    const std::set<size_t> movedLines(lines.cbegin(), lines.cend());

    // Line by line from the second one: the new matrix of a line is its original place relative to the line before
    // (a moved line: with the distance of the base lines set to the pitch) on the new matrix of the line before; its
    // items move from the original matrix of the line to the new one (every item once)
    QTransform previousNew = m_lines.front().matrix;
    for (size_t k = 1; k < m_lines.size(); ++k)
    {
        const PDFContentTextLine& previous = m_lines[k - 1];
        const PDFContentTextLine& line = m_lines[k];
        bool isPreviousInvertible = false;
        bool isLineInvertible = false;
        const QTransform inversePrevious = previous.matrix.inverted(&isPreviousInvertible);
        const QTransform inverseLine = line.matrix.inverted(&isLineInvertible);
        if (!isPreviousInvertible || !isLineInvertible)
        {
            return *this;
        }

        QTransform relative = line.matrix * inversePrevious;
        if (movedLines.count(k))
        {
            relative = relative * QTransform::fromTranslate(0.0, -pitch - relative.dy());
        }

        const QTransform lineNew = relative * previousNew;
        const QTransform move = inverseLine * lineNew;
        if (!PDFGeometryUtils::isFiniteAffineMatrix(move))
        {
            return *this;
        }

        for (size_t i = line.firstItem; i < line.firstItem + line.itemCount && i < result.m_items.size(); ++i)
        {
            result.m_items[i].textMatrix = result.m_items[i].textMatrix * move;
        }
        previousNew = lineNew;
    }

    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::appended(const PDFContentTextModel& other, const QTransform& matrix) const
{
    PDFContentTextModel result = *this;
    const size_t runOffset = result.m_runs.size();
    const size_t itemOffset = result.m_items.size();

    result.m_runs.insert(result.m_runs.end(), other.m_runs.cbegin(), other.m_runs.cend());
    for (PDFContentTextModelItem item : other.m_items)
    {
        item.textMatrix = item.textMatrix * matrix;
        item.run += runOffset;
        result.m_items.push_back(std::move(item));
    }

    for (PDFContentTextWrap wrap : other.m_wraps)
    {
        wrap.firstItem += itemOffset;
        result.m_wraps.push_back(std::move(wrap));
    }

    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::appended(const std::vector<PDFContentTextModel>& others, const std::vector<QTransform>& matrices) const
{
    PDFContentTextModel result = *this;

    size_t itemCount = result.m_items.size();
    size_t runCount = result.m_runs.size();
    size_t wrapCount = result.m_wraps.size();
    for (const PDFContentTextModel& other : others)
    {
        itemCount += other.m_items.size();
        runCount += other.m_runs.size();
        wrapCount += other.m_wraps.size();
    }
    result.m_items.reserve(itemCount);
    result.m_runs.reserve(runCount);
    result.m_wraps.reserve(wrapCount);

    for (size_t i = 0; i < others.size(); ++i)
    {
        const PDFContentTextModel& other = others[i];
        const QTransform matrix = i < matrices.size() ? matrices[i] : QTransform();
        const size_t runOffset = result.m_runs.size();
        const size_t itemOffset = result.m_items.size();

        result.m_runs.insert(result.m_runs.end(), other.m_runs.cbegin(), other.m_runs.cend());
        for (PDFContentTextModelItem item : other.m_items)
        {
            item.textMatrix = item.textMatrix * matrix;
            item.run += runOffset;
            result.m_items.push_back(std::move(item));
        }

        for (PDFContentTextWrap wrap : other.m_wraps)
        {
            wrap.firstItem += itemOffset;
            result.m_wraps.push_back(std::move(wrap));
        }
    }

    result.computeLines();
    return result;
}

QRectF PDFContentTextModel::getDrawnBoundingBox() const
{
    QRectF result;
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        const QRectF box = m_matrix.map(getItemQuad(i)).boundingRect();
        if (!box.isNull())
        {
            result = result.isNull() ? box : result.united(box);
        }
    }
    return result;
}

PDFContentTextModel PDFContentTextModel::withRunsOnly(std::vector<PDFContentTextRun> runs) const
{
    PDFContentTextModel result = *this;
    if (runs.size() >= m_runs.size())
    {
        result.m_runs = std::move(runs);
    }
    return result;
}

PDFContentTextModel PDFContentTextModel::withItems(std::vector<PDFContentTextModelItem> items) const
{
    PDFContentTextModel result = *this;
    if (items.size() == m_items.size())
    {
        result.m_items = std::move(items);
        result.computeLines();
    }
    return result;
}

PDFContentTextModel PDFContentTextModel::insertedLines(size_t position, std::vector<std::vector<PDFContentTextModelItem>> lines, bool isLineStart, size_t* end) const
{
    using Helper = PDFContentTextModelHelper;

    position = std::min(position, m_items.size());
    *end = position;

    size_t newCount = 0;
    for (const std::vector<PDFContentTextModelItem>& line : lines)
    {
        newCount += line.size();
    }

    if (lines.empty() || (lines.size() == 1 && newCount == 0) || m_runs.empty())
    {
        return *this;
    }

    if (lines.size() == 1)
    {
        *end = position + newCount;
        return inserted(position, std::move(lines.front()), isLineStart);
    }

    // The line of the position (as inserted chooses it): the origin of the first new item, the matrix
    // of the line, its first item and the end of its tail
    QTransform origin = m_startMatrix;
    QTransform lineMatrix = m_startMatrix;
    size_t lineFirst = position;
    size_t tailEnd = position;
    bool hasTail = false;
    if (!m_items.empty())
    {
        const bool isLineEnd = position > 0 && (position == m_items.size() || (m_items[position].line != m_items[position - 1].line && !isLineStart));
        const size_t lineIndex = isLineEnd ? m_items[position - 1].line : m_items[position].line;
        if (lineIndex >= m_lines.size())
        {
            return *this;
        }

        const PDFContentTextLine& line = m_lines[lineIndex];
        lineFirst = line.firstItem;
        lineMatrix = line.matrix;
        tailEnd = std::max(position, line.firstItem + line.itemCount);
        if (isLineEnd)
        {
            origin = Helper::moved(m_items[position - 1].textMatrix, m_items[position - 1].advance);
        }
        else
        {
            origin = m_items[position].textMatrix;
            hasTail = true;
        }
    }

    bool isInvertible = false;
    const QTransform inverseLine = lineMatrix.inverted(&isInvertible);
    if (!isInvertible)
    {
        return *this;
    }

    // The run of a line break: the last glyph in front of it on its line, else the run at the position
    const std::optional<size_t> positionRun = getRunAt(position);
    const size_t fallbackRun = positionRun && *positionRun < m_runs.size() ? *positionRun : m_runs.size() - 1;
    std::optional<size_t> lastGlyphRun;
    for (size_t i = position; i > lineFirst; --i)
    {
        const PDFContentTextModelItem& item = m_items[i - 1];
        if (item.isGlyph() && !item.isWithoutFont && item.run < m_runs.size())
        {
            lastGlyphRun = item.run;
            break;
        }
    }

    // The hard line end in front of the line of the position stays in front of its first item
    const bool isAtLineStart = hasTail && position == lineFirst;
    const bool isLineParagraphStart = isAtLineStart && m_items[position].isParagraphStart;

    std::vector<PDFContentTextModelItem> newItems;
    newItems.reserve(newCount + lines.size() + 1);

    QTransform current = origin;
    QTransform currentLine = lineMatrix;
    PDFReal totalLeading = 0.0;
    for (size_t k = 0; k < lines.size(); ++k)
    {
        if (k > 0)
        {
            const size_t run = lastGlyphRun ? *lastGlyphRun : fallbackRun;

            // The line in front of the break stays empty: its line marker
            const bool isEmptyLine = k == 1 ? (position == lineFirst && lines.front().empty()) : lines[k - 1].empty();
            if (isEmptyLine)
            {
                PDFContentTextModelItem marker = Helper::createLineMarker(run, currentLine);
                marker.isParagraphStart = k == 1 ? isLineParagraphStart : true;
                newItems.push_back(std::move(marker));
            }

            const PDFReal leading = Helper::getLeading(m_runs[run]);
            const QTransform nextLine = QTransform::fromTranslate(0.0, -leading) * currentLine;
            if (PDFGeometryUtils::isFiniteAffineMatrix(nextLine))
            {
                totalLeading += leading;
                currentLine = nextLine;
            }
            current = currentLine;
            lastGlyphRun.reset();
        }

        bool isFirstOfLine = true;
        for (PDFContentTextModelItem& item : lines[k])
        {
            item.textMatrix = current;
            if (item.run < m_runs.size())
            {
                item.advance = Helper::computeAdvance(item, m_runs[item.run]);
            }
            current = Helper::moved(current, item.advance);
            item.isParagraphStart = isFirstOfLine && (k > 0 || isLineParagraphStart);
            isFirstOfLine = false;

            if (item.isGlyph() && !item.isWithoutFont && item.run < m_runs.size())
            {
                lastGlyphRun = item.run;
            }
            newItems.push_back(std::move(item));
        }
    }

    // The last line: the tail continues it; with neither text nor a tail it is an empty line
    *end = position + newItems.size();
    if (lines.back().empty() && !hasTail)
    {
        PDFContentTextModelItem marker = Helper::createLineMarker(fallbackRun, currentLine);
        marker.isParagraphStart = true;
        newItems.push_back(std::move(marker));
    }

    // The new items: the items in front of the position, the new ones, the tail behind them, the
    // lines behind moved down by the sum of the leadings (the move of splitLine, once)
    std::vector<PDFContentTextModelItem> items;
    items.reserve(m_items.size() + newItems.size());
    items.insert(items.end(), m_items.cbegin(), m_items.cbegin() + std::ptrdiff_t(position));
    const size_t insertedCount = newItems.size();
    items.insert(items.end(), std::make_move_iterator(newItems.begin()), std::make_move_iterator(newItems.end()));

    if (hasTail)
    {
        bool isTailInvertible = false;
        const QTransform inverseTail = m_items[position].textMatrix.inverted(&isTailInvertible);
        for (size_t i = position; i < tailEnd; ++i)
        {
            PDFContentTextModelItem item = m_items[i];
            const QTransform matrix = isTailInvertible ? item.textMatrix * inverseTail * current : item.textMatrix;
            if (PDFGeometryUtils::isFiniteAffineMatrix(matrix))
            {
                item.textMatrix = matrix;
            }
            item.isParagraphStart = i == position && lines.back().empty();
            items.push_back(std::move(item));
        }
    }

    const QTransform objectMove = inverseLine * QTransform::fromTranslate(0.0, -totalLeading) * lineMatrix;
    for (size_t i = tailEnd; i < m_items.size(); ++i)
    {
        PDFContentTextModelItem item = m_items[i];
        const QTransform matrix = item.textMatrix * objectMove;
        if (PDFGeometryUtils::isFiniteAffineMatrix(matrix))
        {
            item.textMatrix = matrix;
        }
        items.push_back(std::move(item));
    }

    PDFContentTextModel result = *this;
    result.m_items = std::move(items);
    Helper::insertIntoWraps(result.m_wraps, position, insertedCount);
    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::transformed(const QTransform& transform) const
{
    PDFContentTextModel result = *this;
    for (PDFContentTextModelItem& item : result.m_items)
    {
        item.textMatrix = item.textMatrix * transform;
    }
    result.m_startMatrix = result.m_startMatrix * transform;
    result.computeLines();
    return result;
}

PDFContentTextModel PDFContentTextModel::withOverride(const QTransform& matrix, const PDFContentStatePropertySet& overriddenProperties) const
{
    PDFContentTextModel result = *this;
    result.m_matrix = matrix;
    result.m_overriddenProperties = overriddenProperties;
    return result;
}

std::optional<size_t> PDFContentTextModel::getRunAt(size_t position, bool isLineStart) const
{
    if (!isLineStart || position == 0 || position >= m_items.size() || m_items[position].line == m_items[position - 1].line)
    {
        return getRunAt(position);
    }

    // The position begins the line of the item behind it: its first glyph from the position on
    const size_t line = m_items[position].line;
    for (size_t i = position; i < m_items.size() && m_items[i].line == line; ++i)
    {
        if (m_items[i].isGlyph() && !m_items[i].isWithoutFont)
        {
            return m_items[i].run;
        }
    }
    return m_items[position].run;
}

/// The one pass of PDFContentTextModel::replacedRanges: the items of the result laid out in the order
/// of the source items, then the wraps mapped onto them.
///
/// Spaces: the source items keep their text matrices; an item of the result is its source matrix
/// followed by a move of the object space. Three moves are kept while the pass goes on: the move of
/// the lines behind the line breaks inserted so far (m_global), the move of the items of the current
/// line behind the last replacement (m_tail: the rigid move, which brings the first of them behind the
/// last new item) and the place of the next item of the current line (m_current).
class PDFContentTextModelReplacer
{
public:
    using Helper = PDFContentTextModelHelper;
    using Item = PDFContentTextModelItem;

    explicit PDFContentTextModelReplacer(const PDFContentTextModel& model, std::vector<PDFContentTextReplacement>& replacements) :
        m_model(model),
        m_items(model.getItems()),
        m_runs(model.getRuns()),
        m_replacements(replacements)
    {

    }

    /// Lays out the items of the result
    /// \param ends For each replacement the position behind its new items
    void run(std::vector<size_t>* ends)
    {
        const size_t itemCount = m_items.size();
        const size_t replacementCount = m_replacements.size();
        m_boundaryOut.assign(itemCount + 1, 0);
        m_placed.assign(replacementCount, std::make_pair(size_t(0), size_t(0)));
        ends->assign(replacementCount, 0);

        size_t newCount = 0;
        for (const PDFContentTextReplacement& replacement : m_replacements)
        {
            for (const std::vector<Item>& line : replacement.lines)
            {
                newCount += line.size() + 1;
            }
        }
        m_out.reserve(itemCount + newCount);

        m_lineMatrix = itemCount > 0 ? m_items.front().textMatrix : m_model.getStartMatrix();
        m_outLineOrigin = m_lineMatrix;
        m_current = m_lineMatrix;
        m_isLineFlag = itemCount > 0 && m_items.front().isParagraphStart;

        size_t next = 0;
        size_t source = 0;
        while (true)
        {
            m_boundaryOut[source] = m_out.size();
            const bool isLineBoundary = isBoundary(source);

            // An insertion at the end of the line before continues it
            while (next < replacementCount && m_replacements[next].first == source && m_replacements[next].count == 0 &&
                   (source == itemCount || (isLineBoundary && !m_replacements[next].isLineStart)))
            {
                place(next, true, ends);
                ++next;
            }

            if (isLineBoundary)
            {
                enterLine(source);
            }

            bool isRangePlaced = false;
            while (next < replacementCount && m_replacements[next].first == source)
            {
                const size_t removedCount = m_replacements[next].count;
                place(next, false, ends);
                ++next;
                if (removedCount > 0)
                {
                    source += removedCount;
                    isRangePlaced = true;
                    break;
                }
            }

            if (isRangePlaced)
            {
                continue;
            }
            if (source >= itemCount)
            {
                break;
            }

            Item item = m_items[source];
            item.textMatrix = apply(item.textMatrix, m_tail);
            emit(std::move(item));
            ++source;
        }
    }

    /// The wraps of the model mapped onto the items of the result (the rules of replacedRanges)
    std::vector<PDFContentTextWrap> mapWraps() const
    {
        std::vector<PDFContentTextWrap> wraps = m_model.getWraps();
        std::map<size_t, size_t> emptyDepths;
        for (const PDFContentTextWrap& wrap : wraps)
        {
            if (wrap.itemCount == 0)
            {
                auto it = emptyDepths.find(wrap.firstItem);
                if (it == emptyDepths.end() || it->second < wrap.depth)
                {
                    emptyDepths[wrap.firstItem] = wrap.depth;
                }
            }
        }

        const size_t itemCount = m_items.size();
        for (PDFContentTextWrap& wrap : wraps)
        {
            const size_t first = std::min(wrap.firstItem, itemCount);
            const size_t end = std::min(first + std::min(wrap.itemCount, itemCount), itemCount);
            const std::pair<size_t, size_t> range = wrap.itemCount == 0 ? mapEmpty(first) : mapRange(first, end, wrap.depth, emptyDepths);
            wrap.firstItem = range.first;
            wrap.itemCount = range.second - range.first;
        }
        return wraps;
    }

    std::vector<Item> takeItems() { return std::move(m_out); }

    /// The run and the place of the first removed item, when nothing was laid out in front of it (an
    /// empty result keeps one line marker there, as removed does)
    const std::optional<std::pair<size_t, QTransform>>& getFirstRemoved() const { return m_firstRemoved; }

private:
    static QTransform apply(const QTransform& matrix, const QTransform& move)
    {
        const QTransform result = matrix * move;
        return PDFGeometryUtils::isFiniteAffineMatrix(result) ? result : matrix;
    }

    /// The position ends a line and begins the next one
    bool isBoundary(size_t position) const
    {
        return position > 0 && position < m_items.size() && m_items[position].line != m_items[position - 1].line;
    }

    /// An item of the result: a hard line end only on the first item of a line - of a line begun by a
    /// break, or the one the line of the source had
    void emit(Item item)
    {
        item.isParagraphStart = m_outLineItems == 0 && (m_isBreakLine || m_isLineFlag);
        m_current = Helper::moved(item.textMatrix, item.advance);
        if (item.isGlyph() && !item.isWithoutFont && item.run < m_runs.size())
        {
            m_lastGlyphRun = item.run;
        }
        ++m_outLineItems;
        m_out.push_back(std::move(item));
    }

    /// The pass reaches the first item of a line of the source: the breaks inserted into the line
    /// before move every line behind it (the move of insertedLines, composed)
    void enterLine(size_t position)
    {
        if (m_down != 0.0)
        {
            bool isInvertible = false;
            const QTransform inverseLine = m_lineMatrix.inverted(&isInvertible);
            const QTransform objectMove = inverseLine * QTransform::fromTranslate(0.0, -m_down) * m_lineMatrix;
            if (isInvertible && PDFGeometryUtils::isFiniteAffineMatrix(objectMove))
            {
                m_global = objectMove * m_global;
            }
        }

        m_down = 0.0;
        m_lineMatrix = m_items[position].textMatrix;
        m_isLineFlag = m_items[position].isParagraphStart;
        m_tail = m_global;
        m_outLineOrigin = apply(m_lineMatrix, m_global);
        m_current = m_outLineOrigin;
        m_isBreakLine = false;
        m_outLineItems = 0;
        m_lastGlyphRun.reset();
    }

    /// A line break of a new text: the line in front of it keeps a line marker, when it is empty; the
    /// next line begins at the start of the line moved down by the leading
    void breakLine(size_t fallbackRun)
    {
        const size_t run = m_lastGlyphRun ? *m_lastGlyphRun : fallbackRun;
        if (m_outLineItems == 0)
        {
            emit(Helper::createLineMarker(run, m_outLineOrigin));
        }

        const PDFReal leading = Helper::getLeading(m_runs[run]);
        const QTransform nextLine = QTransform::fromTranslate(0.0, -(m_down + leading)) * m_lineMatrix * m_global;
        if (PDFGeometryUtils::isFiniteAffineMatrix(nextLine))
        {
            m_down += leading;
            m_outLineOrigin = nextLine;
        }

        m_current = m_outLineOrigin;
        m_isBreakLine = true;
        m_outLineItems = 0;
        m_lastGlyphRun.reset();
    }

    void place(size_t index, bool isLineEnd, std::vector<size_t>* ends)
    {
        PDFContentTextReplacement& replacement = m_replacements[index];
        const size_t first = replacement.first;
        const size_t removedCount = replacement.count;
        const size_t start = m_out.size();

        const std::optional<size_t> positionRun = m_model.getRunAt(first, removedCount > 0 || replacement.isLineStart);
        const size_t fallbackRun = positionRun && *positionRun < m_runs.size() ? *positionRun : m_runs.size() - 1;

        bool hasText = replacement.lines.size() > 1;
        for (const std::vector<Item>& line : replacement.lines)
        {
            hasText = hasText || !line.empty();
        }

        // The place of the first new item: the place of the first item of the range (of the item at the
        // position of an insertion); a range removed without a text continues behind the item in front
        // of it on its line; an insertion at the end of a line continues behind its last item
        if (!isLineEnd && first < m_items.size() && (hasText || removedCount == 0 || m_outLineItems == 0))
        {
            m_current = apply(m_items[first].textMatrix, m_tail);
        }
        if (removedCount > 0 && m_out.empty() && !m_firstRemoved)
        {
            m_firstRemoved = std::make_pair(m_items[first].run, m_current);
        }

        for (size_t k = 0; k < replacement.lines.size(); ++k)
        {
            if (k > 0)
            {
                breakLine(fallbackRun);
            }

            for (Item& item : replacement.lines[k])
            {
                item.textMatrix = m_current;
                if (item.run < m_runs.size())
                {
                    item.advance = Helper::computeAdvance(item, m_runs[item.run]);
                }
                emit(std::move(item));
            }
        }

        (*ends)[index] = m_out.size();

        // The items behind the range on its line follow the last new item; a last new line without
        // them and without a text keeps a line marker
        const size_t behind = first + removedCount;
        const bool hasTail = behind < m_items.size() && (removedCount > 0 ? m_items[behind].line == m_items[behind - 1].line : !isLineEnd);
        if (replacement.lines.size() > 1 && m_outLineItems == 0 && !hasTail)
        {
            emit(Helper::createLineMarker(fallbackRun, m_outLineOrigin));
        }
        m_placed[index] = std::make_pair(start, m_out.size());

        if (hasTail)
        {
            bool isInvertible = false;
            const QTransform inverse = m_items[behind].textMatrix.inverted(&isInvertible);
            if (isInvertible)
            {
                m_tail = inverse * m_current;
            }
        }
    }

    /// The first replacement at or behind a position
    size_t findFirstAt(size_t position) const
    {
        auto it = std::lower_bound(m_replacements.cbegin(), m_replacements.cend(), position,
                                   [](const PDFContentTextReplacement& replacement, size_t value) { return replacement.first < value; });
        return size_t(it - m_replacements.cbegin());
    }

    /// The range, which has the position strictly inside (a range ends at or in front of the start of
    /// the next replacement, so it is the last replacement in front of the position)
    std::optional<size_t> findCovering(size_t position) const
    {
        const size_t index = findFirstAt(position);
        if (index > 0)
        {
            const PDFContentTextReplacement& replacement = m_replacements[index - 1];
            if (replacement.count > 0 && replacement.first < position && position < replacement.first + replacement.count)
            {
                return index - 1;
            }
        }
        return std::nullopt;
    }

    static std::optional<size_t> getEmptyDepth(const std::map<size_t, size_t>& emptyDepths, size_t position)
    {
        auto it = emptyDepths.find(position);
        return it != emptyDepths.cend() ? std::optional<size_t>(it->second) : std::nullopt;
    }

    /// An empty wrap: at its place; the insertions there go into it (as inserted)
    std::pair<size_t, size_t> mapEmpty(size_t position) const
    {
        if (const std::optional<size_t> covering = findCovering(position))
        {
            return std::make_pair(m_placed[*covering].first, m_placed[*covering].first);
        }

        const size_t start = m_boundaryOut[position];
        size_t end = start;
        for (size_t i = findFirstAt(position); i < m_replacements.size() && m_replacements[i].first == position && m_replacements[i].count == 0; ++i)
        {
            end = m_placed[i].second;
        }
        return std::make_pair(start, end);
    }

    /// A wrap of the items [first, end)
    std::pair<size_t, size_t> mapRange(size_t first, size_t end, size_t depth, const std::map<size_t, size_t>& emptyDepths) const
    {
        const size_t replacementCount = m_replacements.size();

        size_t start = 0;
        if (const std::optional<size_t> covering = findCovering(first))
        {
            // The range removes the beginning of the wrap: the wrap begins behind its new text, or it is
            // inside of the range and stays empty in front of the new text
            const PDFContentTextReplacement& replacement = m_replacements[*covering];
            if (end <= replacement.first + replacement.count)
            {
                return std::make_pair(m_placed[*covering].first, m_placed[*covering].first);
            }
            start = m_placed[*covering].second;
        }
        else
        {
            start = m_boundaryOut[first];
            const std::optional<size_t> emptyDepth = getEmptyDepth(emptyDepths, first);
            for (size_t i = findFirstAt(first); i < replacementCount && m_replacements[i].first == first; ++i)
            {
                const PDFContentTextReplacement& replacement = m_replacements[i];
                if (replacement.count > 0)
                {
                    if (first + replacement.count <= end)
                    {
                        start = m_placed[i].first;
                        break;
                    }
                    return std::make_pair(m_placed[i].first, m_placed[i].first);
                }

                const bool isIncluded = emptyDepth ? depth < *emptyDepth : (replacement.isLineStart && isBoundary(first));
                if (isIncluded)
                {
                    start = m_placed[i].first;
                    break;
                }
                start = m_placed[i].second;
            }
        }

        size_t last = 0;
        if (const std::optional<size_t> covering = findCovering(end))
        {
            // A range, which begins inside of the wrap and ends behind it, is not in it
            last = m_placed[*covering].first;
        }
        else
        {
            last = m_boundaryOut[end];
            const std::optional<size_t> emptyDepth = getEmptyDepth(emptyDepths, end);
            for (size_t i = findFirstAt(end); i < replacementCount && m_replacements[i].first == end && m_replacements[i].count == 0; ++i)
            {
                const bool isIncluded = emptyDepth ? depth < *emptyDepth : !(m_replacements[i].isLineStart && isBoundary(end));
                if (!isIncluded)
                {
                    break;
                }
                last = m_placed[i].second;
            }
        }

        return std::make_pair(start, std::max(start, last));
    }

    const PDFContentTextModel& m_model;
    const std::vector<Item>& m_items;
    const std::vector<PDFContentTextRun>& m_runs;
    std::vector<PDFContentTextReplacement>& m_replacements;

    std::vector<Item> m_out;
    std::vector<size_t> m_boundaryOut;                  ///< The index of the result at each position of the source reached (not inside of a range)
    std::vector<std::pair<size_t, size_t>> m_placed;    ///< The new items of each replacement in the result
    std::optional<std::pair<size_t, QTransform>> m_firstRemoved;

    QTransform m_global;
    QTransform m_tail;
    QTransform m_current;
    QTransform m_lineMatrix;                            ///< The matrix of the current line of the source (its first item)
    QTransform m_outLineOrigin;                         ///< The start of the current line of the result
    PDFReal m_down = 0.0;                               ///< The sum of the leadings of the breaks inserted into the current line of the source
    bool m_isLineFlag = false;                          ///< The hard line end of the current line of the source
    bool m_isBreakLine = false;                         ///< The current line of the result was begun by a break
    size_t m_outLineItems = 0;
    std::optional<size_t> m_lastGlyphRun;
};

std::optional<PDFContentTextModel> PDFContentTextModel::replacedRanges(std::vector<PDFContentTextReplacement> replacements, std::vector<size_t>* ends) const
{
    ends->clear();

    size_t limit = 0;
    for (const PDFContentTextReplacement& replacement : replacements)
    {
        if (replacement.first < limit || replacement.first > m_items.size() || replacement.count > m_items.size() - replacement.first)
        {
            return std::nullopt;
        }
        limit = replacement.first + replacement.count;
    }

    if (m_runs.empty())
    {
        return std::nullopt;
    }
    if (replacements.empty())
    {
        return *this;
    }

    PDFContentTextModelReplacer replacer(*this, replacements);
    replacer.run(ends);

    PDFContentTextModel result = *this;
    result.m_wraps = replacer.mapWraps();
    result.m_items = replacer.takeItems();
    if (result.m_items.empty() && replacer.getFirstRemoved())
    {
        // An empty text keeps its run and its place: one zero spacer (written as "[0] TJ")
        result.m_items.push_back(PDFContentTextModelHelper::createLineMarker(replacer.getFirstRemoved()->first, replacer.getFirstRemoved()->second));
        result.m_startMatrix = replacer.getFirstRemoved()->second;
    }
    result.computeLines();
    return result;
}

}   // namespace pdf
