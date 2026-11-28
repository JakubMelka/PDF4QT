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

// Edit Content, stage E2, package P21 (the core of the text): the canonical rewrite of a text
// object (zadani_jadro.md 4.7).
//
// The writer keeps the text matrix Tm and the text line matrix Tlm of the content it writes, as
// a reader computes them by ISO 32000-2, 9.4.2 - 9.4.4: a glyph moves Tm by its advance (the
// advance of the model, which is the advance of the standard with the widths of the font
// dictionary, else of the AFM files), a number n of TJ by -n / 1000 x Tfs x Th. Before each glyph
// the difference between its position and Tm is written: a number of TJ for a move along the base
// line, Td (or Tm, when the difference is no translation of Tlm) for anything else.

#include "pdfcontenttextwriter.h"
#include "pdfcontentcommandengine.h"
#include "pdfcontentstreamtext.h"
#include "pdfcontentstreamwriter.h"

#include <cmath>

namespace pdf
{

/// The state machine of one rewrite (private to this file)
class PDFContentTextWriterHelper
{
public:
    using Helper = PDFContentCommandHelper;
    using State = PDFContentCommandState;
    using Item = PDFContentTextModelItem;
    using Operator = PDFContentOperator;

    /// A move smaller than this (text space units) is no move
    static constexpr PDFReal EPSILON = 1e-7;

    explicit PDFContentTextWriterHelper(const PDFContentContainer& container, const PDFContentTextModel& model, PDFContentTextWriteResult* result) :
        m_container(container),
        m_model(model),
        m_result(result)
    {

    }

    bool write();

private:
    size_t appendOperation(PDFContentOperation operation)
    {
        m_result->operations.push_back(std::move(operation));
        return m_result->operations.size() - 1;
    }

    PDFInteger getParent() const { return m_openWraps.empty() ? PDFInteger(-1) : m_openWraps.back().second; }

    /// The properties of the state of a run (or of the end) set in the pending state run
    bool setState(const State& target);

    /// The positioning operator to a text matrix (Td, when it is a translation of Tlm, else Tm)
    bool writePositioning(const QTransform& matrix);

    /// The pending state run as a node (nothing, when it has neither an operation nor a property)
    void flushStateRun();

    void openShow(size_t run);
    void flushShow();
    void appendNumber(PDFReal number);

    void openWrap(size_t wrapIndex);
    void closeWrap();

    /// The text item of a show for a model item at its position
    static PDFContentTextItem createTextItem(const Item& item);

    bool fail(const QString& text)
    {
        if (m_errorText.isEmpty())
        {
            m_errorText = text;
        }
        return false;
    }

    const PDFContentContainer& m_container;
    const PDFContentTextModel& m_model;
    PDFContentTextWriteResult* m_result;
    QString m_errorText;

    State m_state;                              ///< The state of the written content at the current place
    QTransform m_textMatrix;                    ///< Tm of the written content
    QTransform m_lineMatrix;                    ///< Tlm of the written content
    bool m_hasLineMatrix = false;               ///< Tlm was set by a written operator (else it is the identity of BT)
    bool m_isHardLineStart = false;             ///< The next positioning begins a line after a hard line end: it is Tm (R9-4)

    // The pending state run
    std::vector<size_t> m_pendingOperations;
    std::map<PDFContentStateProperty, PDFContentStateValue> m_pendingProperties;
    State m_pendingBegin;

    // The show being written
    bool m_isShowOpen = false;
    size_t m_showRun = 0;
    QByteArray m_showBody;
    bool m_isLastNumber = false;
    std::vector<PDFContentTextItem> m_showItems;
    PDFReal m_pendingSpacer = 0.0;              ///< Adjustments of spacers behind the last glyph of the show (written, when no glyph follows)

    std::vector<std::pair<size_t, PDFInteger>> m_openWraps;     ///< Wrap index, node index
};

bool PDFContentTextWriterHelper::setState(const State& target)
{
    if (!target.isValid() || !m_state.isValid())
    {
        return fail(PDFContentTextWriter::tr("The graphics state of the text is not known."));
    }

    PDFContentStatePropertySet difference = PDFContentResolvedState::getDifference(*m_state.resolved, *target.resolved);
    if (m_state.resolved->hasSoftMask() != target.resolved->hasSoftMask())
    {
        difference.insert(PDFContentStateProperty::SoftMask);
    }

    for (const PDFContentStateProperty property : difference.getProperties())
    {
        if (m_model.getOverriddenProperties().contains(property))
        {
            // R-1: the wrap of the text sets it, the text does not
            continue;
        }

        PDFContentStateValue value;
        bool isSkipped = false;
        QString errorText;
        if (!Helper::makeValue(property, target, m_container.getOperations(), &value, &isSkipped, &errorText))
        {
            return fail(errorText);
        }

        if (!isSkipped)
        {
            if (m_pendingOperations.empty() && m_pendingProperties.empty())
            {
                m_pendingBegin = m_state;
            }
            m_pendingProperties[property] = std::move(value);
        }
    }

    m_state = target;
    return true;
}

bool PDFContentTextWriterHelper::writePositioning(const QTransform& matrix)
{
    QByteArray bytes;
    Operator contentOperator = Operator::TextSetMatrix;

    bool isInvertible = false;
    const QTransform inverse = m_lineMatrix.inverted(&isInvertible);
    const QTransform relative = isInvertible ? matrix * inverse : QTransform();
    // A line after a hard line end is begun by Tm, also when it is a translation (R9-4)
    const bool isTranslation = isInvertible && !m_isHardLineStart && std::abs(relative.m11() - 1.0) < 1e-9 && std::abs(relative.m12()) < 1e-9 &&
                               std::abs(relative.m21()) < 1e-9 && std::abs(relative.m22() - 1.0) < 1e-9;
    m_isHardLineStart = false;

    if (isTranslation)
    {
        if (!PDFContentStreamText::isNumberWritable(relative.dx()) || !PDFContentStreamText::isNumberWritable(relative.dy()))
        {
            return fail(PDFContentTextWriter::tr("A position of the text is not a finite number."));
        }

        bytes = PDFContentStreamText::formatNumber(relative.dx()) + ' ' + PDFContentStreamText::formatNumber(relative.dy()) + " Td";
        contentOperator = Operator::TextMoveByOffset;
    }
    else
    {
        for (const PDFReal value : { matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() })
        {
            if (!PDFContentStreamText::isNumberWritable(value))
            {
                return fail(PDFContentTextWriter::tr("A position of the text is not a finite number."));
            }
            bytes.append(PDFContentStreamText::formatNumber(value));
            bytes.append(' ');
        }
        bytes.append("Tm");
    }

    if (m_pendingOperations.empty() && m_pendingProperties.empty())
    {
        m_pendingBegin = m_state;
    }
    m_pendingOperations.push_back(appendOperation(Helper::createOperation(contentOperator, bytes)));

    // The matrices as a reader computes them from the written numbers
    m_lineMatrix = isTranslation ? QTransform::fromTranslate(relative.dx(), relative.dy()) * m_lineMatrix : matrix;
    m_textMatrix = isTranslation ? matrix : m_lineMatrix;
    m_hasLineMatrix = true;
    return true;
}

void PDFContentTextWriterHelper::flushStateRun()
{
    if (m_pendingOperations.empty() && m_pendingProperties.empty())
    {
        return;
    }

    PDFContentNode::Data data;
    data.kind = PDFContentNodeKind::StateRun;
    data.state = m_pendingBegin.resolved;
    data.symbolicState = m_pendingBegin.symbolic;
    if (!m_pendingOperations.empty())
    {
        data.prefix = PDFContentOperationSpan{ m_pendingOperations.front(), m_pendingOperations.size() };
    }
    if (!m_pendingProperties.empty())
    {
        PDFContentStateOverride override;
        override.properties = std::move(m_pendingProperties);
        data.override = std::move(override);
    }
    if (m_pendingBegin.isValid() && m_state.isValid())
    {
        data.leak = Helper::makeLeak(m_pendingBegin, m_state, m_container.getKey().kind != PDFContentContainerKey::Kind::Page, false);
    }

    m_result->nodes.push_back(PDFContentTextWriteResult::Node{ std::move(data), getParent() });
    m_pendingOperations.clear();
    m_pendingProperties.clear();
}

void PDFContentTextWriterHelper::openShow(size_t run)
{
    flushStateRun();
    m_isShowOpen = true;
    m_showRun = run;
    m_showBody.clear();
    m_isLastNumber = false;
    m_showItems.clear();
    m_pendingSpacer = 0.0;
}

void PDFContentTextWriterHelper::appendNumber(PDFReal number)
{
    m_showBody.append(' ');
    m_showBody.append(PDFContentStreamText::formatNumber(number));
    m_isLastNumber = true;
}

void PDFContentTextWriterHelper::flushShow()
{
    if (!m_isShowOpen)
    {
        return;
    }

    const PDFContentTextRun& run = m_model.getRuns()[m_showRun];
    if (m_pendingSpacer != 0.0)
    {
        // Spacers behind the last glyph: written as they are
        appendNumber(m_pendingSpacer);
        PDFContentTextItem spacer;
        spacer.kind = PDFContentTextItem::Kind::Spacer;
        spacer.adjustment = m_pendingSpacer;
        spacer.textMatrix = m_textMatrix;
        const PDFReal tx = -m_pendingSpacer * 0.001 * run.textState.fontSize * run.textState.horizontalScaling * 0.01;
        spacer.advance = std::isfinite(tx) ? tx : 0.0;
        m_showItems.push_back(spacer);
        m_textMatrix = QTransform::fromTranslate(spacer.advance, 0.0) * m_textMatrix;
        m_pendingSpacer = 0.0;
    }

    QByteArray bytes = "[" + m_showBody.trimmed() + "] TJ";
    const size_t index = appendOperation(Helper::createOperation(Operator::TextShowTextIndividualSpacing, bytes));

    PDFContentNode::Data data;
    data.kind = PDFContentNodeKind::TextShow;
    data.prefix = PDFContentOperationSpan{ index, 1 };
    data.state = run.state;
    data.symbolicState = run.symbolicState;
    data.textState = run.textState;
    data.isTextComplete = true;
    for (const PDFContentTextItem& item : m_showItems)
    {
        if (item.kind == PDFContentTextItem::Kind::Glyph && !item.width)
        {
            data.isTextComplete = false;
        }
    }
    data.textItems = std::move(m_showItems);

    m_result->nodes.push_back(PDFContentTextWriteResult::Node{ std::move(data), getParent() });
    m_result->showCount++;

    m_isShowOpen = false;
    m_showItems.clear();
    m_showBody.clear();
}

void PDFContentTextWriterHelper::openWrap(size_t wrapIndex)
{
    flushShow();
    flushStateRun();

    const PDFContentTextWrap& wrap = m_model.getWraps()[wrapIndex];
    const PDFContentNodePointer original = m_container.getNode(wrap.node);

    PDFContentNode::Data data;
    if (original)
    {
        data = original->getData();
    }
    data.kind = PDFContentNodeKind::MarkedContent;
    data.id = PDFContentNodeId();
    data.parentId = PDFContentNodeId();
    data.override.reset();
    data.leak = PDFContentStateLeak();
    data.isModified = false;
    data.state = m_state.resolved;
    data.symbolicState = m_state.symbolic;
    data.suffix = PDFContentOperationSpan();

    if (!wrap.newProperties.isNull())
    {
        // The property list written inline (ISO 32000-2, 14.6.2)
        QByteArray inlineText;
        if (!Helper::writeObject(wrap.newProperties, 0, &inlineText))
        {
            fail(PDFContentTextWriter::tr("The property list of the marked content cannot be written."));
            return;
        }

        const QByteArray tag = !wrap.tag.isEmpty() ? wrap.tag : data.tag;
        const QByteArray bytes = PDFContentStreamText::formatName(tag) + ' ' + inlineText + " BDC";
        data.prefix = PDFContentOperationSpan{ appendOperation(Helper::createOperation(Operator::MarkedContentBeginWithProperties, bytes)), 1 };
        data.tag = tag;
        data.properties = wrap.newProperties;
        data.propertiesName = QByteArray();
        data.actualText = wrap.actualText;
    }
    else if (original && original->getPrefix().count > 0)
    {
        const PDFContentOperationSpan& span = original->getPrefix();
        size_t first = 0;
        for (size_t i = 0; i < span.count; ++i)
        {
            const size_t index = appendOperation(PDFContentOperation::createCopy(m_container.getOperations().getOperation(span.first + i)));
            first = i == 0 ? index : first;
        }
        data.prefix = PDFContentOperationSpan{ first, span.count };
    }
    else
    {
        fail(PDFContentTextWriter::tr("The marked content inside of the text cannot be written."));
        return;
    }

    m_result->nodes.push_back(PDFContentTextWriteResult::Node{ std::move(data), getParent() });
    m_openWraps.emplace_back(wrapIndex, PDFInteger(m_result->nodes.size() - 1));
}

void PDFContentTextWriterHelper::closeWrap()
{
    flushShow();
    flushStateRun();

    if (m_openWraps.empty())
    {
        return;
    }

    const PDFInteger nodeIndex = m_openWraps.back().second;
    m_openWraps.pop_back();
    const size_t index = appendOperation(Helper::createOperation(Operator::MarkedContentEnd, "EMC"));
    m_result->nodes[size_t(nodeIndex)].data.suffix = PDFContentOperationSpan{ index, 1 };
}

PDFContentTextItem PDFContentTextWriterHelper::createTextItem(const Item& item)
{
    PDFContentTextItem textItem;
    textItem.kind = item.isGlyph() ? PDFContentTextItem::Kind::Glyph : PDFContentTextItem::Kind::Spacer;
    textItem.codeBytes = item.codeBytes;
    textItem.code = item.code;
    textItem.cid = item.cid;
    textItem.unicode = item.text;
    textItem.width = item.width;
    textItem.isWordSpace = item.isWordSpace;
    textItem.hasOutline = item.hasOutline;
    textItem.outline = item.outline;
    textItem.adjustment = item.adjustment;
    textItem.textMatrix = item.textMatrix;
    textItem.advance = item.advance;
    return textItem;
}

bool PDFContentTextWriterHelper::write()
{
    m_state = State{ m_model.getBeginState(), m_model.getBeginSymbolicState() };
    if (!m_state.isValid())
    {
        return fail(PDFContentTextWriter::tr("The graphics state of the text is not known."));
    }

    const std::vector<Item>& items = m_model.getItems();
    const std::vector<PDFContentTextRun>& runs = m_model.getRuns();
    const std::vector<PDFContentTextWrap>& wraps = m_model.getWraps();

    for (const Item& item : items)
    {
        if (item.run >= runs.size() || !runs[item.run].state || !runs[item.run].symbolicState)
        {
            return fail(PDFContentTextWriter::tr("The graphics state of the text is not known."));
        }
    }

    m_result->prefix = PDFContentOperationSpan{ appendOperation(Helper::createOperation(Operator::TextBegin, "BT")), 1 };

    // A line has a glyph: its spacers are written as the differences of the positions; a line of
    // spacers only (an empty line) writes them as numbers
    std::vector<bool> lineHasGlyph(m_model.getLines().size(), false);
    for (const Item& item : items)
    {
        if (item.isGlyph() && item.line < lineHasGlyph.size())
        {
            lineHasGlyph[item.line] = true;
        }
    }

    size_t nextWrap = 0;
    bool needsPositioning = true;

    for (size_t i = 0; i <= items.size() && m_errorText.isEmpty(); ++i)
    {
        // The wraps, which end here, are closed (the innermost first), the ones, which begin here,
        // are opened (the outermost first)
        while (!m_openWraps.empty())
        {
            const PDFContentTextWrap& wrap = wraps[m_openWraps.back().first];
            if (wrap.firstItem + wrap.itemCount > i)
            {
                break;
            }
            closeWrap();
        }

        if (i == items.size())
        {
            break;
        }

        while (nextWrap < wraps.size() && wraps[nextWrap].firstItem <= i && m_errorText.isEmpty())
        {
            openWrap(nextWrap);
            if (wraps[nextWrap].itemCount == 0)
            {
                closeWrap();
            }
            ++nextWrap;
        }

        const Item& item = items[i];
        const PDFContentTextRun& run = runs[item.run];
        const bool isLineStart = i == 0 || item.line != items[i - 1].line;
        if (isLineStart)
        {
            flushShow();
            needsPositioning = true;

            // R9-4: the positioning of a line after a hard line end is Tm, of a line of the wrap Td
            m_isHardLineStart = i > 0 && item.isParagraphStart;
        }

        const bool hasGlyph = item.line < lineHasGlyph.size() && lineHasGlyph[item.line];
        if (!item.isGlyph())
        {
            if (hasGlyph)
            {
                // Its move is in the position of the next glyph; behind the last glyph of the
                // show it is written by flushShow
                if (m_isShowOpen && m_showRun == item.run)
                {
                    m_pendingSpacer += item.adjustment;
                }
                continue;
            }

            if (!m_isShowOpen || m_showRun != item.run)
            {
                flushShow();
                if (!setState(State{ run.state, run.symbolicState }))
                {
                    break;
                }
                if (needsPositioning && !writePositioning(item.textMatrix))
                {
                    break;
                }
                needsPositioning = false;
                openShow(item.run);
            }

            appendNumber(item.adjustment);
            PDFContentTextItem spacer = createTextItem(item);
            spacer.textMatrix = m_textMatrix;
            m_showItems.push_back(spacer);
            m_textMatrix = QTransform::fromTranslate(item.advance, 0.0) * m_textMatrix;
            continue;
        }

        if (item.isWithoutFont)
        {
            // A glyph, which no font can write: a show of its own with an empty override, which
            // the stream writer refuses (the page is not written until it is removed)
            flushShow();
            if (!setState(State{ run.state, run.symbolicState }) || !writePositioning(item.textMatrix))
            {
                break;
            }
            openShow(item.run);
            m_showItems.push_back(createTextItem(item));
            flushShow();
            m_result->nodes.back().data.override = PDFContentStateOverride();
            needsPositioning = true;
            continue;
        }

        if (m_isShowOpen && m_showRun != item.run)
        {
            flushShow();
        }

        if (!m_isShowOpen)
        {
            if (!setState(State{ run.state, run.symbolicState }))
            {
                break;
            }
        }

        // The difference between the position of the glyph and Tm of the written content: nothing,
        // a number of TJ (a move along the base line), or a positioning operator
        const PDFReal unit = 0.001 * run.textState.fontSize * run.textState.horizontalScaling * 0.01;
        bool isPositioned = false;
        if (!needsPositioning)
        {
            bool isInvertible = false;
            const QTransform inverse = m_textMatrix.inverted(&isInvertible);
            const QTransform relative = isInvertible ? item.textMatrix * inverse : QTransform();
            const bool isTranslation = isInvertible && std::abs(relative.m11() - 1.0) < 1e-9 && std::abs(relative.m12()) < 1e-9 &&
                                       std::abs(relative.m21()) < 1e-9 && std::abs(relative.m22() - 1.0) < 1e-9;
            if (isTranslation && std::abs(relative.dy()) < EPSILON)
            {
                const PDFReal dx = relative.dx();
                const PDFReal number = unit != 0.0 ? -dx / unit : std::numeric_limits<PDFReal>::infinity();
                if (std::abs(dx) <= EPSILON)
                {
                    isPositioned = true;
                }
                else if (std::isfinite(number) && PDFContentStreamText::isNumberWritable(number))
                {
                    if (!m_isShowOpen)
                    {
                        openShow(item.run);
                    }
                    m_pendingSpacer = 0.0;
                    appendNumber(number);
                    PDFContentTextItem spacer;
                    spacer.kind = PDFContentTextItem::Kind::Spacer;
                    spacer.adjustment = number;
                    spacer.textMatrix = m_textMatrix;
                    spacer.advance = dx;
                    m_showItems.push_back(spacer);
                    m_textMatrix = QTransform::fromTranslate(dx, 0.0) * m_textMatrix;
                    isPositioned = true;
                }
            }
        }

        if (!isPositioned)
        {
            flushShow();
            if (!writePositioning(item.textMatrix))
            {
                break;
            }
            needsPositioning = false;
        }

        if (!m_isShowOpen)
        {
            openShow(item.run);
        }

        m_pendingSpacer = 0.0;
        m_showBody.append(PDFContentStreamText::formatString(item.codeBytes));
        m_isLastNumber = false;

        PDFContentTextItem textItem = createTextItem(item);
        textItem.textMatrix = m_textMatrix;
        m_showItems.push_back(textItem);
        m_textMatrix = QTransform::fromTranslate(item.advance, 0.0) * m_textMatrix;
    }

    flushShow();
    while (!m_openWraps.empty() && m_errorText.isEmpty())
    {
        closeWrap();
    }

    if (!m_errorText.isEmpty())
    {
        return false;
    }

    // R-3: the state behind the text is the one the original left behind (its leak; the state at
    // its beginning for every property it did not leak)
    const PDFContentStateLeak& leak = m_model.getLeak();
    State end{ m_model.getBeginState(), m_model.getBeginSymbolicState() };
    if (leak.endState && leak.endSymbolicState)
    {
        end = State{ leak.endState, leak.endSymbolicState };
    }

    if (!setState(end))
    {
        return false;
    }
    flushStateRun();

    m_result->suffix = PDFContentOperationSpan{ appendOperation(Helper::createOperation(Operator::TextEnd, "ET")), 1 };

    // The box of the text in the default space of the container
    QRectF boundingBox;
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (items[i].isGlyph())
        {
            const QRectF box = m_model.getMatrix().map(m_model.getItemQuad(i)).boundingRect();
            boundingBox = boundingBox.isNull() ? box : boundingBox.united(box);
        }
    }
    m_result->boundingBox = boundingBox;
    return true;
}

PDFContentTextWriteResult PDFContentTextWriter::write(const PDFContentContainer& container, const PDFContentTextModel& model)
{
    PDFContentTextWriteResult result;

    // The model of a text, which cannot be edited, is never rewritten
    if (!model.isEditable())
    {
        result.errorText = PDFContentTextModel::getEditabilityText(model.getEditability());
        return result;
    }

    QString errorText;
    {
        PDFContentTextWriterHelper helper(container, model, &result);
        if (!helper.write())
        {
            PDFContentTextWriteResult failed;
            failed.errorText = result.errorText.isEmpty() ? tr("The text cannot be written.") : result.errorText;
            return failed;
        }
    }

    result.isSuccess = true;
    return result;
}

QByteArray PDFContentTextWriter::toBytes(const PDFContentTextWriteResult& result, PDFContentResources* resources, QString* errorText)
{
    if (!result.isSuccess)
    {
        *errorText = result.errorText.isEmpty() ? tr("The text cannot be written.") : result.errorText;
        return QByteArray();
    }

    // A container of its own with the text object as the only child of its root
    PDFContentContainerEditor editor(PDFContentContainerKey::createPage(0, PDFObjectReference(1, 0)));
    if (resources)
    {
        editor.getResources() = *resources;
    }

    for (const PDFContentOperation& operation : result.operations)
    {
        editor.getOperations().append(operation);
    }

    const PDFContentNodeId rootId{ 1 };
    const PDFContentNodeId textId{ 2 };

    PDFContentNode::Data textData;
    textData.kind = PDFContentNodeKind::TextObject;
    textData.id = textId;
    textData.prefix = result.prefix;
    textData.suffix = result.suffix;
    textData.isModified = true;
    if (!result.nodes.empty())
    {
        textData.state = result.nodes.front().data.state;
        textData.symbolicState = result.nodes.front().data.symbolicState;
    }
    if (!editor.insertNode(std::move(textData), rootId, -1))
    {
        *errorText = tr("The text cannot be written.");
        return QByteArray();
    }

    std::vector<PDFContentNodeId> ids;
    ids.reserve(result.nodes.size());
    for (size_t i = 0; i < result.nodes.size(); ++i)
    {
        const PDFContentTextWriteResult::Node& node = result.nodes[i];
        PDFContentNode::Data data = node.data;
        data.id = PDFContentNodeId{ quint64(3 + i) };
        ids.push_back(data.id);
        const PDFContentNodeId parentId = node.parent >= 0 && size_t(node.parent) < i ? ids[size_t(node.parent)] : textId;
        if (!editor.insertNode(std::move(data), parentId, -1))
        {
            *errorText = tr("The text cannot be written.");
            return QByteArray();
        }
    }

    const PDFContentContainerPointer container = editor.build();
    PDFContentStreamWriteResult written = PDFContentStreamWriter::write(*container);
    if (!written.isSuccess())
    {
        *errorText = written.errors.front().text;
        return QByteArray();
    }

    if (resources)
    {
        *resources = written.resources;
    }
    return written.content;
}

}   // namespace pdf
