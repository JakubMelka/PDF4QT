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

// Edit Content: the commands AddPath, EditPath, MakeClippingGroup, ReleaseClipping. The contract is the head of
// pdfcontentcommands_shapes.h; the static registration of this file sets the function of the resize of a path
// (contract 1 of pdfcontentshapes.h).

#include "pdfcontentcommands_shapes.h"
#include "pdfcontentcommandengine.h"
#include "pdfcontentshapes.h"

namespace pdf
{

/// What the commands of this file share (static functions only)
class PDFContentShapeCommandsHelper
{
public:
    PDFContentShapeCommandsHelper() = delete;

    using Kind = PDFContentNodeKind;
    using Property = PDFContentStateProperty;
    using ValueKind = PDFContentStateValue::Kind;

    /// The most elements of a dash array of a new path (as the tree builder keeps in a state)
    static constexpr size_t MAXIMUM_DASH_COUNT = 128;

    static constexpr const char* CLIP_RULE_NONZERO = "nonzero";
    static constexpr const char* CLIP_RULE_EVEN_ODD = "evenodd";

    /// The number of the points of the segments of a path (m, l: one; c: three; h: none)
    static size_t getPointCount(const PDFContentPath& path)
    {
        size_t count = 0;
        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            switch (segment.type)
            {
                case PDFContentPath::SegmentType::MoveTo:
                case PDFContentPath::SegmentType::LineTo:
                    count += 1;
                    break;

                case PDFContentPath::SegmentType::CurveTo:
                    count += 3;
                    break;

                case PDFContentPath::SegmentType::Close:
                    break;
            }
        }
        return count;
    }

    /// A path a command is given: at most PDFContentShapes::MAXIMUM_JSON_SEGMENTS segments, finite coordinates, at
    /// least two points (an empty path and a path of one point are refused)
    static bool checkPath(const PDFContentPath& path, QString* errorText)
    {
        if (path.getSegments().size() > PDFContentShapes::MAXIMUM_JSON_SEGMENTS)
        {
            *errorText = PDFContentShapeCommands::tr("The path has more than %Ln segment(s).", nullptr, int(PDFContentShapes::MAXIMUM_JSON_SEGMENTS));
            return false;
        }

        for (const PDFContentPath::Segment& segment : path.getSegments())
        {
            for (const QPointF& point : segment.points)
            {
                if (!std::isfinite(point.x()) || !std::isfinite(point.y()))
                {
                    *errorText = PDFContentShapes::tr("A coordinate of the path is not a finite number.");
                    return false;
                }
            }
        }

        if (getPointCount(path) < 2)
        {
            *errorText = PDFContentShapeCommands::tr("A path needs at least two points.");
            return false;
        }
        return true;
    }

    /// The two paths have the same segments and points (and both are, or are not, one rectangle of "re")
    static bool isSamePath(const PDFContentPath& left, const PDFContentPath& right)
    {
        const std::vector<PDFContentPath::Segment>& leftSegments = left.getSegments();
        const std::vector<PDFContentPath::Segment>& rightSegments = right.getSegments();
        if (leftSegments.size() != rightSegments.size() || left.isRectangle() != right.isRectangle())
        {
            return false;
        }

        for (size_t i = 0; i < leftSegments.size(); ++i)
        {
            if (leftSegments[i].type != rightSegments[i].type)
            {
                return false;
            }

            for (size_t j = 0; j < std::size(leftSegments[i].points); ++j)
            {
                if (leftSegments[i].points[j].x() != rightSegments[i].points[j].x() || leftSegments[i].points[j].y() != rightSegments[i].points[j].y())
                {
                    return false;
                }
            }
        }
        return true;
    }

    /// A color of a device space with its number of components, each in 0 ... 1
    static bool isDeviceColor(const PDFContentColorValue& color)
    {
        const size_t count = color.deviceSpace == "DeviceGray" ? 1 : color.deviceSpace == "DeviceRGB" ? 3 : color.deviceSpace == "DeviceCMYK" ? 4 : 0;
        if (count == 0 || color.components.size() != count || !color.colorSpaceObject.isNull() || color.isPattern())
        {
            return false;
        }
        return std::all_of(color.components.cbegin(), color.components.cend(), [](PDFReal component) { return std::isfinite(component) && component >= 0.0 && component <= 1.0; });
    }

    /// ISO 32000-2, 8.4.3.6: at most MAXIMUM_DASH_COUNT finite numbers, none negative, not all zero; a finite phase
    static bool isValidDash(const PDFLineDashPattern& dash)
    {
        const std::vector<PDFReal>& array = dash.getDashArray();
        return array.size() <= MAXIMUM_DASH_COUNT && std::isfinite(dash.getDashOffset()) &&
               std::all_of(array.cbegin(), array.cend(), [](PDFReal item) { return std::isfinite(item) && item >= 0.0; }) &&
               (array.empty() || std::any_of(array.cbegin(), array.cend(), [](PDFReal item) { return item > 0.0; }));
    }

    /// The appearance of a new path: it paints, device colors only, the line parameters of 8.4.3
    static bool checkAppearance(const PDFContentShapeAppearance& appearance, QString* errorText)
    {
        if (!appearance.fillColor && !appearance.strokeColor)
        {
            *errorText = PDFContentShapeCommands::tr("A new path must be filled or stroked.");
            return false;
        }

        if ((appearance.fillColor && !isDeviceColor(*appearance.fillColor)) || (appearance.strokeColor && !isDeviceColor(*appearance.strokeColor)))
        {
            *errorText = PDFContentShapeCommands::tr("Only a gray, RGB or CMYK color can be given to a new path.");
            return false;
        }

        if (!std::isfinite(appearance.lineWidth) || appearance.lineWidth < 0.0 || !std::isfinite(appearance.miterLimit) || appearance.miterLimit < 1.0 ||
            appearance.lineCap < 0 || appearance.lineCap > 2 || appearance.lineJoin < 0 || appearance.lineJoin > 2 || !isValidDash(appearance.dash))
        {
            *errorText = PDFContentShapeCommands::tr("A line property of the new path is not valid.");
            return false;
        }
        return true;
    }

    static PDFContentStateValue createReal(PDFReal real)
    {
        PDFContentStateValue value;
        value.kind = ValueKind::Real;
        value.real = real;
        return value;
    }

    static PDFContentStateValue createInteger(PDFInteger integer)
    {
        PDFContentStateValue value;
        value.kind = ValueKind::Integer;
        value.integer = integer;
        return value;
    }

    static PDFContentStateValue createColor(const PDFContentColorValue& color)
    {
        PDFContentStateValue value;
        value.kind = ValueKind::Color;
        value.color = color;
        return value;
    }

    /// The override of a new path at a place (contract 6): the inverse matrix of the place, the explicit appearance,
    /// and what must not be inherited from the place (the alphas, the blend mode, a soft mask, overprint)
    static PDFContentStateOverride createOverride(const PDFContentShapeAppearance& appearance, const PDFContentResolvedState& state, const QTransform& inverse)
    {
        PDFContentStateOverride override;
        override.transform = inverse;

        if (appearance.fillColor)
        {
            override.properties[Property::FillColor] = createColor(*appearance.fillColor);
        }
        if (appearance.strokeColor)
        {
            override.properties[Property::StrokeColor] = createColor(*appearance.strokeColor);
        }

        override.properties[Property::LineWidth] = createReal(appearance.lineWidth);
        override.properties[Property::LineCap] = createInteger(appearance.lineCap);
        override.properties[Property::LineJoin] = createInteger(appearance.lineJoin);
        override.properties[Property::MiterLimit] = createReal(appearance.miterLimit);

        PDFContentStateValue dash;
        dash.kind = ValueKind::Dash;
        dash.dash = appearance.dash;
        override.properties[Property::DashPattern] = std::move(dash);

        const PDFPageContentProcessorState& processorState = state.getState();
        if (processorState.getAlphaFilling() != 1.0)
        {
            override.properties[Property::AlphaFilling] = createReal(1.0);
        }
        if (processorState.getAlphaStroking() != 1.0)
        {
            override.properties[Property::AlphaStroking] = createReal(1.0);
        }
        if (processorState.getBlendMode() != BlendMode::Normal)
        {
            PDFContentStateValue blendMode;
            blendMode.kind = ValueKind::Name;
            blendMode.name = "Normal";
            override.properties[Property::BlendMode] = std::move(blendMode);
        }
        if (state.hasSoftMask())
        {
            // R-6: no mask of the place
            PDFContentStateValue softMask;
            softMask.kind = ValueKind::Object;
            softMask.object = PDFObject::createName("None");
            override.properties[Property::SoftMask] = std::move(softMask);
        }

        // Overprint of the place (ISO 32000-2, 8.6.7): with /op true and /OPM 1 a CMYK component 0 would leave the
        // colorant below unchanged, so the chosen color would not be painted as the card shows it - both off
        const PDFOverprintMode overprint = processorState.getOverprintMode();
        if (overprint.overprintFilling || overprint.overprintStroking)
        {
            PDFContentStateValue off;
            off.kind = ValueKind::Boolean;
            off.boolean = false;
            override.properties[Property::OverprintFilling] = off;
            override.properties[Property::OverprintStroking] = off;
        }
        return override;
    }

    /// The box of the builder of a path at a state (without the override)
    static QRectF getBox(const PDFContentPath& path, const PDFContentResolvedStatePointer& state)
    {
        return state ? path.transformed(state->getCurrentTransformationMatrix()).getBoundingBox() : path.getBoundingBox();
    }

    /// The dash of the JSON of add_path: [[lengths], phase]
    static QJsonArray writeDash(const PDFLineDashPattern& dash)
    {
        QJsonArray lengths;
        for (const PDFReal item : dash.getDashArray())
        {
            lengths.append(item);
        }
        return QJsonArray({ lengths, dash.getDashOffset() });
    }

    static bool readDash(const QJsonValue& value, PDFLineDashPattern* dash)
    {
        const QJsonArray array = value.toArray();
        if (!value.isArray() || array.size() != 2 || !array[0].isArray() || size_t(array[0].toArray().size()) > MAXIMUM_DASH_COUNT)
        {
            return false;
        }

        std::vector<PDFReal> lengths;
        for (const QJsonValue& item : array[0].toArray())
        {
            PDFReal length = 0.0;
            if (!PDFContentCommandJson::readReal(item, &length))
            {
                return false;
            }
            lengths.push_back(length);
        }

        PDFReal phase = 0.0;
        if (!PDFContentCommandJson::readReal(array[1], &phase))
        {
            return false;
        }

        *dash = PDFLineDashPattern(lengths, phase);
        return true;
    }

    /// The path of an operation (PDFContentShapes::readPathJson), its error with the place in the script
    static bool readPath(const QJsonObject& object, const char* key, const QString& path, std::vector<QString>* errors, std::optional<PDFContentPath>* result)
    {
        QString errorText;
        *result = PDFContentShapes::readPathJson(object.value(QLatin1String(key)), &errorText);
        if (!*result)
        {
            PDFContentCommandJson::addError(errors, path, key, errorText);
            return false;
        }
        return true;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  AddPath (contract 6)
// ---------------------------------------------------------------------------------------------------------------------

/// A new Path node at a place of a parent, with a wrap, which resets the state of the place (R-1)
class PDFContentAddPathCommand : public PDFContentPlaceCommand
{
public:
    using ShapeHelper = PDFContentShapeCommandsHelper;

    explicit PDFContentAddPathCommand(PDFContentNodeReference parent, PDFInteger index, PDFContentPath path, PDFContentShapeAppearance appearance) :
        m_parent(parent),
        m_index(index),
        m_path(std::move(path)),
        m_appearance(std::move(appearance))
    {
        setPlace(nullptr, m_parent.container);
    }

    virtual QString getText() const override { return PDFContentShapeCommands::tr("Add Path"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_ADD_PATH; }

    virtual QJsonObject toJson() const override
    {
        using Keys = PDFContentShapeCommands;

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_PARENT), writeId(m_parent));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_INDEX), qint64(m_index));
        object.insert(QLatin1String(Keys::KEY_PATH), PDFContentShapes::writePathJson(m_path));
        if (m_appearance.fillColor)
        {
            object.insert(QLatin1String(Keys::KEY_FILL_COLOR), PDFContentJson::writeColor(*m_appearance.fillColor));
        }
        if (m_appearance.strokeColor)
        {
            object.insert(QLatin1String(Keys::KEY_STROKE_COLOR), PDFContentJson::writeColor(*m_appearance.strokeColor));
        }
        object.insert(QLatin1String(Keys::KEY_EVEN_ODD), m_appearance.isFillEvenOdd);
        object.insert(QLatin1String(Keys::KEY_LINE_WIDTH), m_appearance.lineWidth);
        object.insert(QLatin1String(Keys::KEY_DASH), ShapeHelper::writeDash(m_appearance.dash));
        object.insert(QLatin1String(Keys::KEY_LINE_CAP), qint64(m_appearance.lineCap));
        object.insert(QLatin1String(Keys::KEY_LINE_JOIN), qint64(m_appearance.lineJoin));
        object.insert(QLatin1String(Keys::KEY_MITER_LIMIT), m_appearance.miterLimit);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentShapeCommands;

        bool result = Json::checkKeys(object, { Json::KEY_PARENT, Json::KEY_INDEX, Keys::KEY_PATH, Keys::KEY_FILL_COLOR, Keys::KEY_STROKE_COLOR, Keys::KEY_EVEN_ODD,
                                                Keys::KEY_LINE_WIDTH, Keys::KEY_DASH, Keys::KEY_LINE_CAP, Keys::KEY_LINE_JOIN, Keys::KEY_MITER_LIMIT }, path, errors);

        PDFContentNodeReference parent;
        PDFInteger index = -1;
        result = Json::readTarget(object, session, path, errors, &parent, &index) && result;

        std::optional<PDFContentPath> geometry;
        result = ShapeHelper::readPath(object, Keys::KEY_PATH, path, errors, &geometry) && result;

        PDFContentShapeAppearance appearance;
        for (const auto& item : { std::make_pair(Keys::KEY_FILL_COLOR, &appearance.fillColor), std::make_pair(Keys::KEY_STROKE_COLOR, &appearance.strokeColor) })
        {
            if (object.contains(QLatin1String(item.first)))
            {
                QString errorText;
                *item.second = PDFContentJson::readColor(object.value(QLatin1String(item.first)), &errorText);
                if (!*item.second)
                {
                    Json::addError(errors, path, item.first, !errorText.isEmpty() ? errorText : PDFTranslationContext::tr("A color is expected."));
                    result = false;
                }
            }
        }

        if (object.contains(QLatin1String(Keys::KEY_EVEN_ODD)))
        {
            const QJsonValue value = object.value(QLatin1String(Keys::KEY_EVEN_ODD));
            if (!value.isBool())
            {
                Json::addError(errors, path, Keys::KEY_EVEN_ODD, PDFTranslationContext::tr("true or false is expected."));
                result = false;
            }
            appearance.isFillEvenOdd = value.toBool();
        }

        for (const auto& item : { std::make_pair(Keys::KEY_LINE_WIDTH, &appearance.lineWidth), std::make_pair(Keys::KEY_MITER_LIMIT, &appearance.miterLimit) })
        {
            if (object.contains(QLatin1String(item.first)) && !Json::readReal(object.value(QLatin1String(item.first)), item.second))
            {
                Json::addError(errors, path, item.first, PDFTranslationContext::tr("A number is expected."));
                result = false;
            }
        }

        for (const auto& item : { std::make_pair(Keys::KEY_LINE_CAP, &appearance.lineCap), std::make_pair(Keys::KEY_LINE_JOIN, &appearance.lineJoin) })
        {
            if (object.contains(QLatin1String(item.first)) && !Json::readInteger(object.value(QLatin1String(item.first)), 0, 2, item.second))
            {
                Json::addError(errors, path, item.first, PDFTranslationContext::tr("One of the numbers 0, 1, 2 is expected."));
                result = false;
            }
        }

        if (object.contains(QLatin1String(Keys::KEY_DASH)) && !ShapeHelper::readDash(object.value(QLatin1String(Keys::KEY_DASH)), &appearance.dash))
        {
            Json::addError(errors, path, Keys::KEY_DASH, PDFContentShapeCommands::tr("A dash [[lengths], phase] is expected."));
            result = false;
        }

        return result ? PDFContentShapeCommands::createAddPath(parent, index, std::move(*geometry), std::move(appearance)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!ShapeHelper::checkPath(m_path, errorText) || !ShapeHelper::checkAppearance(m_appearance, errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        const PDFContentNodePointer parent = work.getNode(m_parent, &container, errorText);
        if (!parent)
        {
            return false;
        }
        setPlace(work.getSession(), m_parent.container);

        if (!checkParent(container, parent, errorText))
        {
            return false;
        }

        // The index of the children as they are before the command; -1 or behind the append index: the append index
        const PDFInteger appendIndex = container->source->getAppendIndex(m_parent.node);
        const PDFInteger index = (m_index < 0 || m_index > appendIndex) ? appendIndex : m_index;
        PDFContentNodeId anchor;
        if (index < 0 || !getAnchor(container, m_parent.node, index, { }, &anchor, errorText) || !checkPlace(container, m_parent.node, anchor, errorText))
        {
            if (errorText->isEmpty())
            {
                *errorText = PDFTranslationContext::tr("The place of the object does not exist.");
            }
            return false;
        }

        const PDFInteger place = getAnchorIndex(container, m_parent.node, anchor);
        const State state = Work::getStateAt(container, m_parent.node, place);
        if (!state.isValid())
        {
            *errorText = PDFTranslationContext::tr("The graphics state behind the object is not known.");
            return false;
        }

        // Inside of the wrap the matrix is CTM^-1 x CTM: the coordinates and the line width are of the default space
        QTransform inverse;
        if (!Helper::invertMatrix(state.resolved->getCurrentTransformationMatrix(), &inverse))
        {
            *errorText = PDFTranslationContext::tr("The transformation matrix in front of the object cannot be inverted.");
            return false;
        }

        PDFContentNode::Data data;
        data.kind = Kind::Path;
        data.id = work.getSession()->allocateNodeId();
        data.state = state.resolved;
        data.symbolicState = state.symbolic;
        data.path = m_path;
        data.paint.fill = m_appearance.fillColor.has_value();
        data.paint.stroke = m_appearance.strokeColor.has_value();
        data.paint.fillEvenOdd = data.paint.fill && m_appearance.isFillEvenOdd;
        data.isModified = true;
        data.override = ShapeHelper::createOverride(m_appearance, *state.resolved, inverse);
        if (container->source->isColorIgnored())
        {
            // Decision 3 of the fix wave of E4: the cell of an uncolored tiling pattern takes its color from the
            // object, which uses the pattern, and "shall not explicitly specify any colours" (ISO 32000-2, 8.7.3.3;
            // the color operators are ignored there, 8.6.8) - the new path is made without its colors. The colors
            // of the appearance say only, whether it is filled and stroked (data.paint above). The one check of
            // the engine (PDFContentCommandWork::checkUncoloredCells) would refuse the path with them.
            data.override->properties.erase(Property::FillColor);
            data.override->properties.erase(Property::StrokeColor);
        }
        data.boundingBox = ShapeHelper::getBox(m_path, state.resolved);

        const PDFContentNodeId id = data.id;
        if (!work.insertNode(container, std::move(data), m_parent.node, place, errorText))
        {
            return false;
        }
        work.setAddedNodeAsObject(container, id);
        work.refreshLeaks(container, m_parent.node);
        return true;
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_parent;
    PDFInteger m_index = -1;
    PDFContentPath m_path;
    PDFContentShapeAppearance m_appearance;
};

const bool PDFContentAddPathCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_ADD_PATH, &PDFContentAddPathCommand::fromJson);

// ---------------------------------------------------------------------------------------------------------------------
//  EditPath (contract 6)
// ---------------------------------------------------------------------------------------------------------------------

/// The geometry of a Path node (in its own space) and the rule of its clip
class PDFContentEditPathCommand : public PDFContentModelCommand
{
public:
    using ShapeHelper = PDFContentShapeCommandsHelper;

    explicit PDFContentEditPathCommand(PDFContentNodeReference node, std::optional<PDFContentPath> path, std::optional<bool> isClipEvenOdd, quint64 mergeKey) :
        m_node(node),
        m_path(std::move(path)),
        m_isClipEvenOdd(isClipEvenOdd),
        m_mergeKey(mergeKey)
    {
        setPlace(nullptr, m_node.container);
    }

    virtual QString getText() const override { return PDFContentShapeCommands::tr("Edit Path"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_EDIT_PATH; }

    virtual bool mergeWith(const PDFContentCommand& next) override
    {
        // The steps of a field of the card Node (one key per field and node): the same node and the same key, never 0
        const PDFContentEditPathCommand* other = dynamic_cast<const PDFContentEditPathCommand*>(&next);
        if (!other || m_mergeKey == 0 || other->m_mergeKey != m_mergeKey || other->m_node != m_node || !mergeResult(*other))
        {
            return false;
        }

        if (other->m_path)
        {
            m_path = other->m_path;
        }
        if (other->m_isClipEvenOdd)
        {
            m_isClipEvenOdd = other->m_isClipEvenOdd;
        }
        return true;
    }

    virtual QJsonObject toJson() const override
    {
        using Keys = PDFContentShapeCommands;

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_node));
        if (m_path)
        {
            object.insert(QLatin1String(Keys::KEY_PATH), PDFContentShapes::writePathJson(*m_path));
        }
        if (m_isClipEvenOdd)
        {
            object.insert(QLatin1String(Keys::KEY_CLIP_RULE), QLatin1String(*m_isClipEvenOdd ? ShapeHelper::CLIP_RULE_EVEN_ODD : ShapeHelper::CLIP_RULE_NONZERO));
        }
        if (m_mergeKey != 0)
        {
            object.insert(QLatin1String(Keys::KEY_MERGE_KEY), qint64(m_mergeKey));
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentShapeCommands;

        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Keys::KEY_PATH, Keys::KEY_CLIP_RULE, Keys::KEY_MERGE_KEY }, path, errors);

        PDFContentNodeReference node;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &node) && result;

        std::optional<PDFContentPath> geometry;
        if (object.contains(QLatin1String(Keys::KEY_PATH)))
        {
            result = ShapeHelper::readPath(object, Keys::KEY_PATH, path, errors, &geometry) && result;
        }

        std::optional<bool> isClipEvenOdd;
        if (object.contains(QLatin1String(Keys::KEY_CLIP_RULE)))
        {
            const QString rule = object.value(QLatin1String(Keys::KEY_CLIP_RULE)).toString();
            if (rule == QLatin1String(ShapeHelper::CLIP_RULE_NONZERO) || rule == QLatin1String(ShapeHelper::CLIP_RULE_EVEN_ODD))
            {
                isClipEvenOdd = rule == QLatin1String(ShapeHelper::CLIP_RULE_EVEN_ODD);
            }
            else
            {
                Json::addError(errors, path, Keys::KEY_CLIP_RULE, PDFContentShapeCommands::tr("One of \"nonzero\" and \"evenodd\" is expected."));
                result = false;
            }
        }

        PDFInteger mergeKey = 0;
        if (object.contains(QLatin1String(Keys::KEY_MERGE_KEY)) &&
            !Json::readInteger(object.value(QLatin1String(Keys::KEY_MERGE_KEY)), 0, PDFInteger(1) << 53, &mergeKey))
        {
            Json::addError(errors, path, Keys::KEY_MERGE_KEY, PDFContentShapeCommands::tr("A whole number from 0 to 2^53 is expected."));
            result = false;
        }

        return result ? PDFContentShapeCommands::createEditPath(node, std::move(geometry), isClipEvenOdd, quint64(mergeKey)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!m_path && !m_isClipEvenOdd)
        {
            *errorText = PDFContentShapeCommands::tr("The change of the path names neither a path nor a rule of the clip.");
            return false;
        }

        if (m_path && !ShapeHelper::checkPath(*m_path, errorText))
        {
            return false;
        }

        Work::Container* container = nullptr;
        const PDFContentNodePointer node = work.getNode(m_node, &container, errorText);
        if (!node)
        {
            return false;
        }
        setPlace(work.getSession(), m_node.container);

        if (node->getKind() != Kind::Path)
        {
            *errorText = PDFContentShapes::tr("The object is not a path.");
            return false;
        }

        PDFContentNode::Data data = node->getData();
        bool isChanged = false;

        if (m_isClipEvenOdd)
        {
            if (data.paint.clip == PDFContentPathPaint::Clip::None)
            {
                *errorText = PDFContentShapeCommands::tr("The path does not clip, so it has no rule of a clip.");
                return false;
            }

            const PDFContentPathPaint::Clip clip = *m_isClipEvenOdd ? PDFContentPathPaint::Clip::EvenOdd : PDFContentPathPaint::Clip::NonZero;
            isChanged = isChanged || data.paint.clip != clip;
            data.paint.clip = clip;
        }

        if (m_path)
        {
            // The caller gives the path as it is painted: s, b, b* become S, B, B* (ISO 32000-2, 8.5.3.1: s = h S)
            isChanged = isChanged || data.paint.closeBeforePaint || !ShapeHelper::isSamePath(*m_path, data.path);
            data.path = *m_path;
            data.paint.closeBeforePaint = false;
        }

        if (!isChanged)
        {
            *errorText = PDFContentShapeCommands::tr("The path has this geometry and this rule already.");
            setRefusedAsUnchanged(true);
            return false;
        }

        data.isModified = true;
        data.boundingBox = ShapeHelper::getBox(data.path, data.state);
        work.setNodeData(container, m_node.node, std::move(data));
        return true;
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_node;
    std::optional<PDFContentPath> m_path;
    std::optional<bool> m_isClipEvenOdd;
    quint64 m_mergeKey = 0;
};

const bool PDFContentEditPathCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_EDIT_PATH, &PDFContentEditPathCommand::fromJson);

// ---------------------------------------------------------------------------------------------------------------------
//  MakeClippingGroup, ReleaseClipping (contract 2)
// ---------------------------------------------------------------------------------------------------------------------

/// The definition of a clipping group of contract 2, with the reason, when a node is none
class PDFContentClippingGroupHelper
{
public:
    PDFContentClippingGroupHelper() = delete;

    using Kind = PDFContentNodeKind;

    /// The clipping path of a clipping group: a closed Group, whose first child, which is no StateRun, is a clipping
    /// path (W n, W* n), and none of whose other children changes the clipping path. One pass over the children.
    /// \param isUnclosed The content does not close the group (PDFContentContainer::isUnclosed)
    /// \param reason The reason, when the node is no clipping group (may be nullptr)
    static PDFContentNodeId findClippingPath(const PDFContentNode& group, bool isUnclosed, QString* reason)
    {
        auto refuse = [reason](const QString& text)
        {
            if (reason)
            {
                *reason = text;
            }
            return PDFContentNodeId();
        };

        if (group.getKind() != Kind::Group)
        {
            return refuse(PDFContentShapeCommands::tr("The object is not a clipping group."));
        }

        if (isUnclosed || group.getSuffix().isEmpty())
        {
            return refuse(PDFContentShapeCommands::tr("The group is not closed in the content, so its clipping cannot be released."));
        }

        PDFContentNodeId clipId;
        for (const PDFContentNodePointer& child : group.getChildren())
        {
            if (!clipId.isValid())
            {
                if (child->getKind() == Kind::StateRun)
                {
                    continue;
                }

                if (child->getKind() != Kind::Path || !child->getData().paint.isClippingPath())
                {
                    return refuse(PDFContentShapeCommands::tr("The first object of the group is not its clipping path."));
                }
                clipId = child->getId();
                continue;
            }

            if (child->hasClipEffect() || child->getLeak().isClipChanged)
            {
                return refuse(PDFContentShapeCommands::tr("The group sets more than one clipping path."));
            }
        }

        if (!clipId.isValid())
        {
            return refuse(PDFContentShapeCommands::tr("The first object of the group is not its clipping path."));
        }
        return clipId;
    }
};

/// A clipping group q <path> W n <nodes> Q made of nodes of one parent: an existing path (form a) or a new shape (form
/// b) becomes its clip
class PDFContentMakeClippingGroupCommand : public PDFContentPlaceCommand
{
public:
    using ShapeHelper = PDFContentShapeCommandsHelper;

    /// Form (a)
    explicit PDFContentMakeClippingGroupCommand(PDFContentNodeReference clip, std::vector<PDFContentNodeReference> nodes) :
        m_clip(clip),
        m_nodes(std::move(nodes))
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    /// Form (b)
    explicit PDFContentMakeClippingGroupCommand(PDFContentPath path, bool isEvenOdd, std::vector<PDFContentNodeReference> nodes) :
        m_path(std::move(path)),
        m_isEvenOdd(isEvenOdd),
        m_nodes(std::move(nodes))
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    virtual QString getText() const override { return PDFContentShapeCommands::tr("Make Clipping Group"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_MAKE_CLIPPING_GROUP; }

    virtual QJsonObject toJson() const override
    {
        using Keys = PDFContentShapeCommands;

        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));
        if (m_path)
        {
            object.insert(QLatin1String(Keys::KEY_PATH), PDFContentShapes::writePathJson(*m_path));
            object.insert(QLatin1String(Keys::KEY_EVEN_ODD), m_isEvenOdd);
        }
        else
        {
            object.insert(QLatin1String(Keys::KEY_CLIP), writeId(m_clip));
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentShapeCommands;

        bool result = Json::checkKeys(object, { Json::KEY_IDS, PDFContentJson::KEY_ID, Keys::KEY_CLIP, Keys::KEY_PATH, Keys::KEY_EVEN_ODD }, path, errors);

        std::vector<PDFContentNodeReference> nodes;
        result = Json::readNodes(object, session, path, errors, &nodes) && result;

        const bool hasClip = object.contains(QLatin1String(Keys::KEY_CLIP));
        const bool hasPath = object.contains(QLatin1String(Keys::KEY_PATH));
        if (hasClip == hasPath)
        {
            Json::addError(errors, path, nullptr, PDFContentShapeCommands::tr("The operation needs exactly one of 'clip' and 'path'."));
            return nullptr;
        }

        if (hasClip)
        {
            if (object.contains(QLatin1String(Keys::KEY_EVEN_ODD)))
            {
                Json::addError(errors, path, Keys::KEY_EVEN_ODD, PDFContentShapeCommands::tr("The rule of an existing path is the rule of its fill."));
                result = false;
            }

            PDFContentNodeReference clip;
            result = Json::readNode(object.value(QLatin1String(Keys::KEY_CLIP)), session, path, Keys::KEY_CLIP, errors, &clip) && result;
            return result ? PDFContentShapeCommands::createMakeClippingGroup(clip, std::move(nodes)) : nullptr;
        }

        std::optional<PDFContentPath> geometry;
        result = ShapeHelper::readPath(object, Keys::KEY_PATH, path, errors, &geometry) && result;

        bool isEvenOdd = false;
        if (object.contains(QLatin1String(Keys::KEY_EVEN_ODD)))
        {
            const QJsonValue value = object.value(QLatin1String(Keys::KEY_EVEN_ODD));
            if (!value.isBool())
            {
                Json::addError(errors, path, Keys::KEY_EVEN_ODD, PDFTranslationContext::tr("true or false is expected."));
                result = false;
            }
            isEvenOdd = value.toBool();
        }

        return result ? PDFContentShapeCommands::createMakeClippingGroup(std::move(*geometry), isEvenOdd, std::move(nodes)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!checkNodes(m_nodes, PDFContentShapeCommands::tr("There is no object to clip."), errorText))
        {
            return false;
        }

        if (m_path && !ShapeHelper::checkPath(*m_path, errorText))
        {
            return false;
        }

        if (!m_path && std::find(m_nodes.cbegin(), m_nodes.cend(), m_clip) != m_nodes.cend())
        {
            *errorText = PDFContentShapeCommands::tr("The clipping path cannot clip itself.");
            return false;
        }

        // The clipped objects in the order of the tree, all of one parent (the rule of Group)
        Work::Container* container = nullptr;
        PDFContentNodeId parentId;
        std::map<PDFInteger, PDFContentNodeId> ordered;
        for (const PDFContentNodeReference& reference : m_nodes)
        {
            if (reference.container != m_nodes.front().container)
            {
                *errorText = PDFTranslationContext::tr("The objects to group are not of one content.");
                return false;
            }

            const PDFContentNodePointer node = work.getNode(reference, &container, errorText);
            if (!node || !checkMovable(container, node, errorText))
            {
                return false;
            }

            if (parentId.isValid() && node->getParentId() != parentId)
            {
                *errorText = PDFTranslationContext::tr("Only objects of one parent can be grouped.");
                return false;
            }

            parentId = node->getParentId();
            ordered[Work::getIndex(container, reference.node)] = reference.node;
        }

        setPlace(work.getSession(), m_nodes.front().container);

        // Form (a): a path of the same parent, which does not clip yet
        PDFContentNodePointer clip;
        if (!m_path)
        {
            Work::Container* clipContainer = nullptr;
            clip = work.getNode(m_clip, &clipContainer, errorText);
            if (!clip)
            {
                return false;
            }

            if (clipContainer != container || clip->getParentId() != parentId)
            {
                *errorText = PDFContentShapeCommands::tr("The clipping path must be an object of the same parent as the clipped objects.");
                return false;
            }

            if (clip->getKind() != Kind::Path)
            {
                *errorText = PDFContentShapeCommands::tr("Only a path can become a clipping path.");
                return false;
            }

            if (clip->hasClipEffect() || clip->getLeak().isClipChanged)
            {
                *errorText = PDFContentShapeCommands::tr("The path is a clipping path already.");
                return false;
            }

            if (!checkMovable(container, clip, errorText))
            {
                return false;
            }
        }

        const PDFContentNodePointer parent = container->editor->getNode(parentId);
        if (!parent || !checkParent(container, parent, errorText))
        {
            return false;
        }

        // A clipped object, which itself sets a clipping path, would stop clipping what stays outside of the group
        // (the rule of Group): refused, unless everything painted behind it in the parent is clipped too
        {
            std::set<PDFContentNodeId> grouped;
            for (const auto& item : ordered)
            {
                grouped.insert(item.second);
            }
            if (clip)
            {
                grouped.insert(clip->getId());
            }

            bool isClipSet = false;
            bool isClipLost = false;
            for (const PDFContentNodePointer& child : parent->getChildren())
            {
                if (grouped.count(child->getId()))
                {
                    isClipSet = isClipSet || child->hasClipEffect() || child->getLeak().isClipChanged;
                }
                else
                {
                    isClipLost = isClipLost || (isClipSet && Helper::hasContent(*child) && !isTail(*child));
                }
            }

            int depth = 0;
            PDFContentNodePointer wrap = parent;
            while (isClipSet && !isClipLost && wrap && wrap->getKind() == Kind::MarkedContent && depth++ <= PDFContentContainer::MAXIMUM_DEPTH + 2)
            {
                const PDFContentNodePointer outer = container->editor->getNode(wrap->getParentId());
                bool isBehind = false;
                for (const PDFContentNodePointer& child : outer ? outer->getChildren() : std::vector<PDFContentNodePointer>())
                {
                    isClipLost = isClipLost || (isBehind && Helper::hasContent(*child) && !isTail(*child));
                    isBehind = isBehind || child->getId() == wrap->getId();
                }
                wrap = outer;
            }

            if (isClipLost)
            {
                *errorText = PDFTranslationContext::tr("An object to group sets a clipping path for the objects behind it: in a group it would not clip them any more. Group it together with them.");
                return false;
            }

            // A clip, which is not named, between the first and the last named node: the named nodes behind it would be
            // moved in front of it into the group and lose it
            const std::vector<PDFContentNodePointer>& children = parent->getChildren();
            size_t firstNamed = children.size();
            size_t lastNamed = 0;
            for (size_t i = 0; i < children.size(); ++i)
            {
                if (grouped.count(children[i]->getId()))
                {
                    firstNamed = std::min(firstNamed, i);
                    lastNamed = i;
                }
            }

            for (size_t i = firstNamed + 1; i < lastNamed; ++i)
            {
                const PDFContentNodePointer& child = children[i];
                if (!grouped.count(child->getId()) && (child->hasClipEffect() || child->getLeak().isClipChanged))
                {
                    *errorText = PDFContentShapeCommands::tr("A clipping path lies between the objects to clip: the objects behind it would lose it. Clip it together with them, or clip objects on one side of it.");
                    return false;
                }
            }
        }

        // Form (a): the number of the clipped nodes painted before the clipping path and the clipped node painted right
        // after it (in the tree before the change)
        size_t clippedBefore = 0;
        PDFContentNodeId clippedNext;
        if (clip)
        {
            const PDFInteger clipIndex = Work::getIndex(container, m_clip.node);
            for (const auto& item : ordered)
            {
                if (item.first < clipIndex)
                {
                    ++clippedBefore;
                }
                else if (!clippedNext.isValid())
                {
                    clippedNext = item.second;
                }
            }
        }

        const PDFContentNodePointer first = container->editor->getNode(ordered.cbegin()->second);
        const State groupState{ first->getState(), first->getSymbolicState() };
        if (!groupState.isValid())
        {
            *errorText = PDFTranslationContext::tr("The graphics state of the object is not known.");
            return false;
        }

        QRectF boundingBox;
        for (const auto& item : ordered)
        {
            boundingBox = boundingBox.united(container->editor->getNode(item.second)->getBoundingBox());
        }

        // The group stands at the place of the first clipped object; it is the first added node of the change
        PDFContentNodeId groupId;
        if (!work.insertGroup(container, parentId, ordered.cbegin()->first, groupState, boundingBox, &groupId, errorText))
        {
            return false;
        }
        work.setAddedNodeAsObject(container, groupId);

        // The clipping path is its first child
        if (clip)
        {
            // (a) The path keeps its identifier. It is moved while it still paints, so R-2 bakes the appearance it
            // saw into its override (the bake of a node, which paints nothing, is empty); then its painting is
            // remembered for the release and it becomes the clip - the override stays with it (a node with a
            // clipping effect has no wrap; the release gives the wrap back). Its place among the clipped nodes is
            // remembered too (clippedBefore): the release puts it back there.
            PDFContentNodeId topId;
            if (!moveAndPlace(work, container, m_clip.node, groupId, PDFContentNodeId(), &topId, errorText))
            {
                return false;
            }

            PDFContentNode::Data data = container->editor->getNode(m_clip.node)->getData();
            data.paintBeforeClip = data.paint;
            data.paintBeforeClipIndex = clippedBefore;
            data.paintBeforeClipNext = clippedNext;
            PDFContentPathPaint paint;
            paint.clip = data.paint.fillEvenOdd ? PDFContentPathPaint::Clip::EvenOdd : PDFContentPathPaint::Clip::NonZero;
            data.paint = paint;
            data.hasClipEffect = true;
            data.isModified = true;
            data.leak = PDFContentStateLeak();
            data.leak.isClipChanged = true;
            work.setNodeData(container, m_clip.node, std::move(data));
        }
        else
        {
            // (b) A new path in the space of the place (it has no wrap), with no painting to give back
            QTransform inverse;
            if (!Helper::invertMatrix(groupState.resolved->getCurrentTransformationMatrix(), &inverse))
            {
                *errorText = PDFTranslationContext::tr("The transformation matrix in front of the object cannot be inverted.");
                return false;
            }

            PDFContentNode::Data data;
            data.kind = Kind::Path;
            data.id = work.getSession()->allocateNodeId();
            data.state = groupState.resolved;
            data.symbolicState = groupState.symbolic;
            data.path = m_path->transformed(inverse);
            data.paint.clip = m_isEvenOdd ? PDFContentPathPaint::Clip::EvenOdd : PDFContentPathPaint::Clip::NonZero;
            data.hasClipEffect = true;
            data.isModified = true;
            data.leak.isClipChanged = true;
            data.boundingBox = ShapeHelper::getBox(data.path, data.state);

            if (!work.insertNode(container, std::move(data), groupId, 0, errorText))
            {
                return false;
            }
        }

        for (const auto& item : ordered)
        {
            PDFContentNodeId topId;
            if (!moveAndPlace(work, container, item.second, groupId, PDFContentNodeId(), &topId, errorText))
            {
                return false;
            }
        }

        work.refreshLeaks(container, parentId);
        return true;
    }

private:
    /// The tail of a content: bytes, which are no operations (an opaque node without any)
    static bool isTail(const PDFContentNode& node)
    {
        return node.getKind() == Kind::Opaque && node.getPrefix().isEmpty() && node.getSuffix().isEmpty() && node.getChildren().empty();
    }

    static const bool s_isRegistered;

    PDFContentNodeReference m_clip;
    std::optional<PDFContentPath> m_path;
    bool m_isEvenOdd = false;
    std::vector<PDFContentNodeReference> m_nodes;
};

const bool PDFContentMakeClippingGroupCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_MAKE_CLIPPING_GROUP, &PDFContentMakeClippingGroupCommand::fromJson);

/// The clipping path is painted again (or deleted), then the group is dissolved as Ungroup does it
class PDFContentReleaseClippingCommand : public PDFContentPlaceCommand
{
public:
    explicit PDFContentReleaseClippingCommand(PDFContentNodeReference group) :
        m_group(group)
    {
        setPlace(nullptr, m_group.container);
    }

    virtual QString getText() const override { return PDFContentShapeCommands::tr("Release Clipping"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_RELEASE_CLIPPING_GROUP; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_group));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        PDFContentNodeReference group;
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID }, path, errors);
        result = PDFContentCommandJson::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &group) && result;
        return result ? PDFContentShapeCommands::createReleaseClippingGroup(group) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        Work::Container* container = nullptr;
        const PDFContentNodePointer group = work.getNode(m_group, &container, errorText);
        if (!group)
        {
            return false;
        }
        setPlace(work.getSession(), m_group.container);

        const bool isUnclosed = container->source->isUnclosed(m_group.node) || Work::isPinned(container, m_group.node);
        const PDFContentNodeId clipId = PDFContentClippingGroupHelper::findClippingPath(*group, isUnclosed, errorText);
        if (!clipId.isValid())
        {
            return false;
        }

        std::vector<PDFContentNodeId> children;
        for (const PDFContentNodePointer& child : group->getChildren())
        {
            if (child->getKind() == Kind::Opaque)
            {
                *errorText = PDFTranslationContext::tr("The group has a part, which cannot be read, so it cannot be removed.");
                return false;
            }

            if (child->getKind() != Kind::StateRun && child->getId() != clipId)
            {
                children.push_back(child->getId());
            }
        }

        // The clipping path: painted again as it was before Make (its override, kept since then, is its wrap now) at
        // the place it had among the clipped nodes - right before the clipped node it stood behind, while that one is
        // a child of the group; else by the number of the clipped nodes painted before it (behind the last of them,
        // when the group has fewer now) -, or deleted, when it never painted (a path does not leak: no residual run)
        const PDFContentNode::Data& clipData = container->editor->getNode(clipId)->getData();
        if (clipData.paintBeforeClip)
        {
            size_t place = std::min(clipData.paintBeforeClipIndex, children.size());
            const auto next = clipData.paintBeforeClipNext.isValid() ? std::find(children.cbegin(), children.cend(), clipData.paintBeforeClipNext) : children.cend();
            if (next != children.cend())
            {
                place = size_t(next - children.cbegin());
            }
            PDFContentNode::Data data = clipData;
            data.paint = *data.paintBeforeClip;
            data.paintBeforeClip.reset();
            data.paintBeforeClipIndex = 0;
            data.paintBeforeClipNext = PDFContentNodeId();
            data.hasClipEffect = false;
            data.isModified = true;
            data.leak = PDFContentStateLeak();
            work.setNodeData(container, clipId, std::move(data));
            children.insert(children.begin() + std::ptrdiff_t(place), clipId);
        }
        else if (!work.removeNode(container, clipId, errorText))
        {
            return false;
        }

        // The children go in front of the group, each with the difference between the state it saw inside and the
        // state outside (R-2); the state runs die with the group
        const PDFContentNodeId parentId = group->getParentId();
        for (const PDFContentNodeId childId : children)
        {
            const PDFContentNodePointer child = container->editor->getNode(childId);
            const State source{ child->getState(), child->getSymbolicState() };

            const PDFInteger index = Work::getIndex(container, m_group.node);
            const State target = Work::getStateAt(container, parentId, index);

            PDFContentNodeId topId;
            if (!work.moveNode(container, childId, parentId, index, errorText) ||
                !work.placeNode(container, childId, source, target, container->isForm, true, container->editor->getOperations(), &topId, errorText))
            {
                return false;
            }
        }

        work.eraseNode(container, m_group.node);
        work.refreshLeaks(container, parentId);
        return true;
    }

private:
    static const bool s_isRegistered;

    PDFContentNodeReference m_group;
};

const bool PDFContentReleaseClippingCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_RELEASE_CLIPPING_GROUP, &PDFContentReleaseClippingCommand::fromJson);

// ---------------------------------------------------------------------------------------------------------------------
//  The factory functions
// ---------------------------------------------------------------------------------------------------------------------

PDFContentCommandPointer PDFContentShapeCommands::createAddPath(PDFContentNodeReference parent, PDFInteger index, PDFContentPath path, PDFContentShapeAppearance appearance)
{
    return std::make_shared<PDFContentAddPathCommand>(parent, index, std::move(path), std::move(appearance));
}

PDFContentCommandPointer PDFContentShapeCommands::createEditPath(PDFContentNodeReference node, std::optional<PDFContentPath> path, std::optional<bool> isClipEvenOdd, quint64 mergeKey)
{
    return std::make_shared<PDFContentEditPathCommand>(node, std::move(path), isClipEvenOdd, mergeKey);
}

PDFContentCommandPointer PDFContentShapeCommands::createMakeClippingGroup(PDFContentNodeReference clip, std::vector<PDFContentNodeReference> nodes)
{
    return std::make_shared<PDFContentMakeClippingGroupCommand>(clip, std::move(nodes));
}

PDFContentCommandPointer PDFContentShapeCommands::createMakeClippingGroup(PDFContentPath path, bool isEvenOdd, std::vector<PDFContentNodeReference> nodes)
{
    return std::make_shared<PDFContentMakeClippingGroupCommand>(std::move(path), isEvenOdd, std::move(nodes));
}

PDFContentCommandPointer PDFContentShapeCommands::createReleaseClippingGroup(PDFContentNodeReference group)
{
    return std::make_shared<PDFContentReleaseClippingCommand>(group);
}

PDFContentNodeId PDFContentShapeCommands::getClippingPath(const PDFContentContainer& container, PDFContentNodeId groupId)
{
    const PDFContentNodePointer group = container.getNode(groupId);
    return group ? PDFContentClippingGroupHelper::findClippingPath(*group, container.isUnclosed(groupId), nullptr) : PDFContentNodeId();
}

/// The static registration of this file, which is not a JSON type: the function of the resize of a path (contract 1
/// of pdfcontentshapes.h: the engine takes a resize of a Path into its coordinates by it)
class PDFContentShapeCommandsRegistration
{
public:
    PDFContentShapeCommandsRegistration() = delete;

    static bool registerAll()
    {
        PDFContentCommandFactory::setPathResizeFunction(&PDFContentShapes::resizePath);
        return true;
    }

private:
    static const bool s_isRegistered;
};

const bool PDFContentShapeCommandsRegistration::s_isRegistered = PDFContentShapeCommandsRegistration::registerAll();

}   // namespace pdf
