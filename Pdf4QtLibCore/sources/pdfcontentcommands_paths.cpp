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

// Edit Content, stage E3: the command PathOperation and the color of the eyedropper. The contract is the head of
// pdfcontentcommands_paths.h.

#include "pdfcontentcommands_paths.h"

#include "pdfcolorspaces.h"
#include "pdfcontentcommandengine.h"
#include "pdfcontentjson.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pdf
{

/// The checks and the geometry of the command PathOperation
class PDFContentPathCommandsHelper
{
public:
    PDFContentPathCommandsHelper() = delete;

    using Kind = PDFContentNodeKind;

    /// The place of a node in the order of the content: the indices of the node and of its ancestors among the
    /// children of their parents, from the root down (the node painted first has the smallest place). The walk up is
    /// bounded by the depth of the tree (PDFContentContainer::MAXIMUM_DEPTH + 2 levels).
    static std::vector<PDFInteger> getContentPlace(const PDFContentContainer& container, PDFContentNodeId id)
    {
        std::vector<PDFInteger> place;
        PDFContentNodeId current = id;
        while (current.isValid() && place.size() <= size_t(PDFContentContainer::MAXIMUM_DEPTH) + 2)
        {
            const PDFInteger index = container.getIndexInParent(current);
            if (index < 0)
            {
                break;
            }
            place.push_back(index);
            const PDFContentNodePointer parent = container.getParent(current);
            current = parent ? parent->getId() : PDFContentNodeId();
        }
        std::reverse(place.begin(), place.end());
        return place;
    }

    /// The matrix E of a node: its path is drawn at p x E in the default space of its container (the matrix of its
    /// override x the current transformation matrix of its state; row vectors)
    static std::optional<QTransform> getNodeMatrix(const PDFContentNode::Data& data)
    {
        if (!data.state)
        {
            return std::nullopt;
        }

        const QTransform overrideMatrix = data.override ? data.override->transform : QTransform();
        return overrideMatrix * data.state->getCurrentTransformationMatrix();
    }

    /// The box of a path under the current transformation matrix of its state, as the tree builder measures it (every
    /// point, the control points included); the box of the data without a state
    static QRectF getBoundingBox(const PDFContentNode::Data& data)
    {
        if (!data.state)
        {
            return data.boundingBox;
        }

        return data.path.isEmpty() ? QRectF() : data.path.transformed(data.state->getCurrentTransformationMatrix()).getBoundingBox();
    }

    /// Every point of the path is a finite number
    static bool isFinite(const PDFContentPath& path)
    {
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            const int count = segment.type == PDFContentPath::SegmentType::CurveTo ? 3 : (segment.type == PDFContentPath::SegmentType::Close ? 0 : 1);
            for (int i = 0; i < count; ++i)
            {
                if (!std::isfinite(segment.points[i].x()) || !std::isfinite(segment.points[i].y()))
                {
                    return false;
                }
            }
        }
        return true;
    }
};

/// PathOperation (the head of pdfcontentcommands_paths.h)
class PDFContentPathOperationCommand : public PDFContentModelCommand
{
public:
    using Operation = PDFContentPathOperations::Operation;
    using CommandsHelper = PDFContentPathCommandsHelper;

    explicit PDFContentPathOperationCommand(Operation operation, PDFContentNodeReference key, std::vector<PDFContentNodeReference> others) :
        m_operation(operation),
        m_key(key),
        m_others(std::move(others))
    {
        setPlace(nullptr, m_key.container);
    }

    virtual QString getText() const override
    {
        const int count = int(m_others.size() + 1);
        switch (m_operation)
        {
            case Operation::Unite:
                return PDFContentPathCommands::tr("Unite %Ln Path(s)", nullptr, count);
            case Operation::Subtract:
                return PDFContentPathCommands::tr("Subtract %Ln Path(s)", nullptr, count);
            case Operation::Intersect:
                return PDFContentPathCommands::tr("Intersect %Ln Path(s)", nullptr, count);
            case Operation::Exclude:
                return PDFContentPathCommands::tr("Exclude %Ln Path(s)", nullptr, count);
        }
        return QString();
    }

    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_PATH_OPERATION; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_PATH_OPERATION));
        object.insert(QLatin1String(PDFContentPathCommands::KEY_OPERATION), QString::fromLatin1(PDFContentPathOperations::getOperationName(m_operation)));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_key));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_others));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;

        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Json::KEY_IDS, PDFContentPathCommands::KEY_OPERATION }, path, errors);

        // The key object is "id", the other operands are "ids" (both required)
        PDFContentNodeReference key;
        if (!object.contains(QLatin1String(PDFContentJson::KEY_ID)))
        {
            Json::addError(errors, path, PDFContentJson::KEY_ID, PDFContentPathCommands::tr("The identifier of the key object is expected."));
            result = false;
        }
        else
        {
            result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &key) && result;
        }

        std::vector<PDFContentNodeReference> others;
        if (!object.contains(QLatin1String(Json::KEY_IDS)))
        {
            Json::addError(errors, path, Json::KEY_IDS, PDFContentPathCommands::tr("A list of identifiers of the other paths is expected."));
            result = false;
        }
        else
        {
            QJsonObject idsObject;
            idsObject.insert(QLatin1String(Json::KEY_IDS), object.value(QLatin1String(Json::KEY_IDS)));
            result = Json::readNodes(idsObject, session, path, errors, &others) && result;
        }

        std::optional<Operation> operation;
        const QJsonValue operationValue = object.value(QLatin1String(PDFContentPathCommands::KEY_OPERATION));
        if (operationValue.isString())
        {
            operation = PDFContentPathOperations::getOperation(operationValue.toString().toUtf8());
        }
        if (!operation)
        {
            Json::addError(errors, path, PDFContentPathCommands::KEY_OPERATION, PDFContentPathCommands::tr("One of \"unite\", \"subtract\", \"intersect\" and \"exclude\" is expected."));
            result = false;
        }

        return result ? PDFContentPathCommands::createPathOperation(*operation, key, std::move(others)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (m_others.empty())
        {
            *errorText = PDFContentPathCommands::tr("A path operation needs at least two paths.");
            return false;
        }

        std::vector<PDFContentNodeReference> nodes;
        nodes.reserve(m_others.size() + 1);
        nodes.push_back(m_key);
        nodes.insert(nodes.end(), m_others.cbegin(), m_others.cend());

        if (nodes.size() > PDFContentPathOperations::MAXIMUM_OPERANDS)
        {
            *errorText = PDFContentPathCommands::tr("A path operation combines at most %Ln path(s).", nullptr, int(PDFContentPathOperations::MAXIMUM_OPERANDS));
            return false;
        }

        if (!checkNodes(nodes, PDFContentPathCommands::tr("A path operation needs at least two paths."), errorText))
        {
            return false;
        }

        // All the operands are checked in the tree as it is before the command
        struct Operand
        {
            PDFContentNodeReference reference;
            PDFContentNode::Data data;
            QTransform matrix;
            std::vector<PDFInteger> place;
        };

        std::vector<Operand> operands;
        operands.reserve(nodes.size());
        Work::Container* container = nullptr;
        for (const PDFContentNodeReference& reference : nodes)
        {
            if (reference.container != m_key.container)
            {
                *errorText = PDFContentPathCommands::tr("The paths of a path operation must be in one content.");
                return false;
            }

            const PDFContentNodePointer node = work.getNode(reference, &container, errorText);
            if (!node)
            {
                return false;
            }

            if (Work::isInSourceTextObject(container, reference.node))
            {
                *errorText = PDFContentPathCommands::tr("A part of a text cannot be combined.");
                return false;
            }

            if (node->getKind() != Kind::Path)
            {
                *errorText = PDFContentPathCommands::tr("Only paths can be combined; convert a text to paths first.");
                return false;
            }

            const PDFContentNode::Data& data = node->getData();
            if (data.hasClipEffect || data.paint.clip != PDFContentPathPaint::Clip::None)
            {
                *errorText = PDFContentPathCommands::tr("A clipping path or a path, which clips, cannot be combined.");
                return false;
            }

            if (!data.paint.fill && !data.paint.stroke)
            {
                *errorText = PDFContentPathCommands::tr("A path, which paints nothing, cannot be combined.");
                return false;
            }

            const std::optional<QTransform> matrix = CommandsHelper::getNodeMatrix(data);
            if (!matrix)
            {
                *errorText = PDFContentPathCommands::tr("The graphics state of the path is not known.");
                return false;
            }

            if (!PDFGeometryUtils::isRegularMatrix(*matrix))
            {
                *errorText = PDFContentPathCommands::tr("The transformation matrix of a path is not a regular matrix of finite numbers.");
                return false;
            }

            Operand operand;
            operand.reference = reference;
            operand.data = data;
            operand.matrix = *matrix;
            operand.place = CommandsHelper::getContentPlace(*container->source, reference.node);
            operands.push_back(std::move(operand));
        }

        // The operands in the order of the content: the object painted first is the first operand (Subtract takes the
        // front objects away from the back one, whichever of them is the key object)
        std::vector<size_t> order(operands.size());
        for (size_t i = 0; i < order.size(); ++i)
        {
            order[i] = i;
        }
        std::stable_sort(order.begin(), order.end(), [&operands](size_t left, size_t right) { return operands[left].place < operands[right].place; });

        // Each operand is its path mapped into the default space of the container, with its rule: a path, which
        // fills, by its fill rule; a path with an outline only by the area it encloses under the nonzero rule (the
        // outline is not widened by its line width)
        std::vector<PDFContentPathRegion> regions;
        regions.reserve(operands.size());
        for (const size_t index : order)
        {
            const Operand& operand = operands[index];
            PDFContentPathRegion region;
            region.path = operand.data.path.transformed(operand.matrix);
            region.isEvenOdd = operand.data.paint.fill && operand.data.paint.fillEvenOdd;
            regions.push_back(std::move(region));
        }

        // The one computation of the command, in the thread of the session
        const std::optional<PDFContentPathRegion> result = PDFContentPathOperations::compute(m_operation, regions, errorText);
        if (!result)
        {
            return false;
        }

        // The result in the space of the key object: the key node keeps its identifier, its place, its state, its
        // override (colors, line, pattern, transparency), its tag and its layer; only its geometry and its rule change
        const Operand& key = operands.front();
        const QTransform keyInverted = key.matrix.inverted();
        PDFContentNode::Data data = key.data;
        data.path = result->path.transformed(keyInverted);
        if (!CommandsHelper::isFinite(data.path))
        {
            *errorText = PDFContentPathCommands::tr("A coordinate of the result is not a finite number in the space of the key object.");
            return false;
        }

        data.paint.fillEvenOdd = result->isEvenOdd;
        data.paint.closeBeforePaint = false;
        data.isModified = true;
        data.boundingBox = CommandsHelper::getBoundingBox(data);
        work.setNodeData(container, m_key.node, std::move(data));

        // The other operands are removed as Delete removes them (R-3: a path does not leak; 4.12: a sequence, which
        // loses its last content, loses its wrap and its place in the structure)
        for (const PDFContentNodeReference& reference : m_others)
        {
            const PDFContentNodePointer node = container->editor->getNode(reference.node);
            if (!node)
            {
                continue;
            }

            const PDFContentNodeId parentId = node->getParentId();
            const PDFContentNodeId sequenceId = Work::getSequence(container, parentId);
            if (!work.removeSequences(container, node, errorText) || !work.removeNode(container, reference.node, errorText))
            {
                return false;
            }

            work.refreshLeaks(container, parentId);

            if (sequenceId.isValid() && !work.finishSequence(container, sequenceId, errorText))
            {
                return false;
            }
        }

        return true;
    }

private:
    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_PATH_OPERATION, &PDFContentPathOperationCommand::fromJson);
    }

    static const bool s_isRegistered;

    Operation m_operation;
    PDFContentNodeReference m_key;
    std::vector<PDFContentNodeReference> m_others;
};

const bool PDFContentPathOperationCommand::s_isRegistered = PDFContentPathOperationCommand::registerTypes();

PDFContentCommandPointer PDFContentPathCommands::createPathOperation(PDFContentPathOperations::Operation operation, PDFContentNodeReference key, std::vector<PDFContentNodeReference> others)
{
    return std::make_shared<PDFContentPathOperationCommand>(operation, key, std::move(others));
}

std::optional<PDFContentEyedropper::PickedColor> PDFContentEyedropper::getPaintColor(const PDFContentContainer& container, PDFContentNodeId id, bool isStroking, QString* errorText)
{
    using Kind = PDFContentNodeKind;

    QString text;
    PDFContentNodePointer node = container.getNode(id);
    if (!node)
    {
        text = tr("The object does not exist.");
    }
    else if (node->getKind() == Kind::TextObject)
    {
        // The first show of the text in the order of the content: a walk over the subtree with an explicit stack,
        // each node once (a tree has no cycle), at most MAXIMUM_VISITED_NODES nodes
        PDFContentNodePointer show;
        std::vector<PDFContentNodePointer> stack = { node };
        size_t visited = 0;
        while (!stack.empty() && !show && visited < MAXIMUM_VISITED_NODES)
        {
            const PDFContentNodePointer current = stack.back();
            stack.pop_back();
            ++visited;

            if (current->getKind() == Kind::TextShow)
            {
                show = current;
                break;
            }

            const std::vector<PDFContentNodePointer>& children = current->getChildren();
            stack.insert(stack.end(), children.crbegin(), children.crend());
        }

        node = show;
        if (!node)
        {
            text = tr("The text has no characters, whose color could be taken.");
        }
    }
    else if (node->getKind() != Kind::Path && node->getKind() != Kind::TextShow)
    {
        text = tr("Only a path or a text has a fill and a stroke color.");
    }

    if (text.isEmpty() && (!node->getState() || !node->getSymbolicState()))
    {
        text = tr("The graphics state of the object is not known.");
    }

    // A color the editor has set (the own override of the object, or the wrap of the text around it)
    const PDFContentStateProperty property = isStroking ? PDFContentStateProperty::StrokeColor : PDFContentStateProperty::FillColor;
    if (text.isEmpty())
    {
        PickedColor result;
        const PDFPageContentProcessorState& processorState = node->getState()->getState();
        const std::optional<PDFContentStateOverride> override = container.getEffectiveOverride(node->getId());

        // Whether the object paints the part: a path by its painting operator, a text by its rendering mode (ISO
        // 32000-2, 9.3.6, Table 104: 0, 2, 4, 6 fill; 1, 2, 5, 6 stroke)
        if (node->getKind() == Kind::Path)
        {
            result.isPainted = isStroking ? node->getData().paint.stroke : node->getData().paint.fill;
        }
        else
        {
            PDFInteger mode = PDFInteger(processorState.getTextRenderingMode());
            if (override)
            {
                auto it = override->properties.find(PDFContentStateProperty::TextRenderingMode);
                if (it != override->properties.end() && it->second.kind == PDFContentStateValue::Kind::Integer)
                {
                    mode = it->second.integer;
                }
            }
            result.isPainted = isStroking ? (mode == 1 || mode == 2 || mode == 5 || mode == 6) : (mode == 0 || mode == 2 || mode == 4 || mode == 6);
        }

        bool isOverridden = false;
        if (override)
        {
            auto it = override->properties.find(property);
            if (it != override->properties.end() && it->second.kind == PDFContentStateValue::Kind::Color)
            {
                result.value = it->second;
                result.family = result.value.color.isPattern() ? QByteArray("Pattern") : result.value.color.deviceSpace;
                isOverridden = true;

                // A device color by the formulas of ISO 32000-2, 10.4.2 (gray, RGB; CMYK: r = 1 - min(1, c + k), ...)
                const std::vector<PDFReal>& c = result.value.color.components;
                if (result.family == "DeviceGray" && c.size() == 1)
                {
                    result.displayColor = QColor::fromRgbF(float(c[0]), float(c[0]), float(c[0]));
                }
                else if (result.family == "DeviceRGB" && c.size() == 3)
                {
                    result.displayColor = QColor::fromRgbF(float(c[0]), float(c[1]), float(c[2]));
                }
                else if (result.family == "DeviceCMYK" && c.size() == 4)
                {
                    result.displayColor = QColor::fromRgbF(float(1.0 - qMin(1.0, c[0] + c[3])), float(1.0 - qMin(1.0, c[1] + c[3])), float(1.0 - qMin(1.0, c[2] + c[3])));
                }
            }
        }

        // The color the content sets at the beginning of the object, the family and the colorant of its space
        const PDFContentCommandState state{ node->getState(), node->getSymbolicState() };
        if (isOverridden || PDFContentCommandHelper::makeColorValue(isStroking, state, container.getOperations(), &result.value, &text))
        {
            const PDFAbstractColorSpace* colorSpace = isStroking ? processorState.getStrokeColorSpace() : processorState.getFillColorSpace();
            if (!isOverridden && !result.value.color.isPattern())
            {
                result.displayColor = isStroking ? processorState.getStrokeColor() : processorState.getFillColor();
            }
            if (!isOverridden && colorSpace)
            {
                switch (colorSpace->getColorSpace())
                {
                    case PDFAbstractColorSpace::ColorSpace::DeviceGray: result.family = "DeviceGray"; break;
                    case PDFAbstractColorSpace::ColorSpace::DeviceRGB: result.family = "DeviceRGB"; break;
                    case PDFAbstractColorSpace::ColorSpace::DeviceCMYK: result.family = "DeviceCMYK"; break;
                    case PDFAbstractColorSpace::ColorSpace::CalGray: result.family = "CalGray"; break;
                    case PDFAbstractColorSpace::ColorSpace::CalRGB: result.family = "CalRGB"; break;
                    case PDFAbstractColorSpace::ColorSpace::Lab: result.family = "Lab"; break;
                    case PDFAbstractColorSpace::ColorSpace::ICCBased: result.family = "ICCBased"; break;
                    case PDFAbstractColorSpace::ColorSpace::Indexed: result.family = "Indexed"; break;
                    case PDFAbstractColorSpace::ColorSpace::Separation: result.family = "Separation"; break;
                    case PDFAbstractColorSpace::ColorSpace::DeviceN: result.family = "DeviceN"; break;
                    case PDFAbstractColorSpace::ColorSpace::Pattern: result.family = "Pattern"; break;
                    case PDFAbstractColorSpace::ColorSpace::Invalid: break;
                }

                if (const PDFSeparationColorSpace* separation = dynamic_cast<const PDFSeparationColorSpace*>(colorSpace))
                {
                    result.colorant = separation->getColorName();
                }
            }
            return result;
        }
    }

    if (errorText)
    {
        *errorText = text;
    }
    return std::nullopt;
}

}   // namespace pdf
