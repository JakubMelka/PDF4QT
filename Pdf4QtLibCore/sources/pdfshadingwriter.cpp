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

#include "pdfshadingwriter.h"

#include "pdfcontentcommands_groups.h"
#include "pdfcontenteditsession.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdffunction.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace pdf
{

// The model of an axial and of a radial shading, its reading and its writing. The contract is the head of
// pdfshadingwriter.h (ISO 32000-2, 8.7.4.5.3, 8.7.4.5.4, 7.10.3, 7.10.4).

/// Helpers of the shading writer (stateless)
class PDFShadingWriterHelper
{
public:
    PDFShadingWriterHelper() = delete;

    using Model = PDFContentShadingModel;
    using Stop = PDFContentShadingStop;
    using Family = PDFContentColorFamily;

    /// The deepest function inside of functions, which is read (a stitching function of stitching functions ...)
    static constexpr int MAXIMUM_FUNCTION_DEPTH = 8;

    /// The most function objects of one shading (each place, at which a function stands, counts)
    static constexpr size_t MAXIMUM_FUNCTIONS = 4096;

    /// The tolerance of the comparisons of the checks
    static constexpr PDFReal TOLERANCE = 1e-9;

    /// The walk over the functions of a shading: every indirect function is read once (its copy and the number of
    /// the functions in it), a function inside of itself is known by the set of the entered ones
    struct FunctionWalk
    {
        std::map<PDFObjectReference, std::pair<PDFObject, size_t>> visited;
        std::set<PDFObjectReference> entered;
    };

    /// One exponential piece of a function over a part of the parameter
    struct Piece
    {
        PDFReal start = 0.0;            ///< The offset, at which it starts
        PDFReal end = 1.0;              ///< The offset, at which it ends
        std::vector<PDFReal> c0;
        std::vector<PDFReal> c1;
        PDFReal exponent = 1.0;
    };

    static void setText(QString* errorText, const QString& text)
    {
        if (errorText)
        {
            *errorText = text;
        }
    }

    /// The dictionary of a dictionary or of a stream; nullptr for every other object
    static const PDFDictionary* getDictionary(const PDFObject& object)
    {
        if (object.isStream())
        {
            return object.getStream()->getDictionary();
        }
        return object.isDictionary() ? object.getDictionary() : nullptr;
    }

    /// A finite number as the session sees it
    static bool readNumber(const PDFContentEditSession* session, const PDFObject& object, PDFReal* number)
    {
        const PDFObject value = session->getObject(object);
        if (value.isInt())
        {
            *number = PDFReal(value.getInteger());
            return true;
        }
        if (value.isReal())
        {
            *number = value.getReal();
            return std::isfinite(*number);
        }
        return false;
    }

    /// An array of exactly \p count finite numbers
    static bool readNumbers(const PDFContentEditSession* session, const PDFObject& object, size_t count, std::vector<PDFReal>* numbers)
    {
        const PDFObject value = session->getObject(object);
        if (!value.isArray() || value.getArray()->getCount() != count)
        {
            return false;
        }

        numbers->clear();
        for (size_t i = 0; i < count; ++i)
        {
            PDFReal number = 0.0;
            if (!readNumber(session, value.getArray()->getItem(i), &number))
            {
                return false;
            }
            numbers->push_back(number);
        }
        return true;
    }

    static PDFObject createNumbers(const std::vector<PDFReal>& numbers)
    {
        PDFArrayBuilder array;
        for (const PDFReal number : numbers)
        {
            array.appendItem(PDFObject::createReal(number));
        }
        return PDFObject::createArray(std::move(array));
    }

    /// A function object as a direct object without a reference to another function (the functions of a stitching
    /// function copied into its array; every other value of the dictionary read through the session once), so that
    /// PDFFunction::createFunction creates exactly \p count functions of it and sees the objects of the session.
    /// One walk: an indirect function is copied once (FunctionWalk::visited), not deeper than
    /// MAXIMUM_FUNCTION_DEPTH, not more than MAXIMUM_FUNCTIONS functions together.
    /// \returns false for a function inside of itself and beyond a limit
    static bool inlineFunction(const PDFContentEditSession* session, const PDFObject& object, int depth, FunctionWalk* walk, PDFObject* result, size_t* count)
    {
        if (depth > MAXIMUM_FUNCTION_DEPTH)
        {
            return false;
        }

        const bool isReference = object.isReference();
        const PDFObjectReference reference = isReference ? object.getReference() : PDFObjectReference();
        if (isReference)
        {
            if (walk->entered.count(reference))
            {
                return false;
            }

            auto it = walk->visited.find(reference);
            if (it != walk->visited.cend())
            {
                *result = it->second.first;
                *count = it->second.second;
                return true;
            }
            walk->entered.insert(reference);
        }

        const PDFObject value = session->getObject(object);
        const PDFDictionary* dictionary = getDictionary(value);

        *result = value;
        *count = 1;

        if (dictionary)
        {
            PDFDictionaryBuilder builder;
            for (size_t i = 0; i < dictionary->getCount(); ++i)
            {
                const PDFInplaceOrMemoryString& key = dictionary->getKey(i);
                if (!(key == "Functions"))
                {
                    builder.addEntry(key, session->getObject(dictionary->getValue(i)));
                    continue;
                }

                const PDFObject functions = session->getObject(dictionary->getValue(i));
                if (!functions.isArray() || functions.getArray()->getCount() > MAXIMUM_FUNCTIONS)
                {
                    return false;
                }

                PDFArrayBuilder array;
                for (size_t j = 0; j < functions.getArray()->getCount(); ++j)
                {
                    PDFObject child;
                    size_t childCount = 0;
                    if (!inlineFunction(session, functions.getArray()->getItem(j), depth + 1, walk, &child, &childCount))
                    {
                        return false;
                    }

                    *count += childCount;
                    if (*count > MAXIMUM_FUNCTIONS)
                    {
                        return false;
                    }
                    array.appendItem(std::move(child));
                }
                builder.addEntry(key, PDFObject::createArray(std::move(array)));
            }

            *result = value.isStream() ? PDFObject::createStream(PDFStream(std::move(builder), QByteArray(*value.getStream()->getContent())))
                                       : PDFObject::createDictionary(std::move(builder));
        }

        if (isReference)
        {
            walk->entered.erase(reference);
            walk->visited[reference] = std::make_pair(*result, *count);
        }
        return true;
    }

    /// The functions of a shading: one function, or an array of functions with one output each
    /// \returns false, when a function cannot be read (also beyond the limits of inlineFunction)
    static bool createFunctions(const PDFContentEditSession* session, const PDFObject& functionObject, std::vector<PDFFunctionPtr>* functions)
    {
        const PDFDocument* document = session->getDocument();
        if (!document)
        {
            return false;
        }

        FunctionWalk walk;
        std::vector<PDFObject> objects;
        size_t total = 0;

        const PDFObject value = session->getObject(functionObject);
        if (value.isArray())
        {
            const PDFArray* array = value.getArray();
            if (array->getCount() == 0 || array->getCount() > PDFContentColorSpace::MAXIMUM_COMPONENTS)
            {
                return false;
            }

            for (size_t i = 0; i < array->getCount(); ++i)
            {
                PDFObject object;
                size_t count = 0;
                if (!inlineFunction(session, array->getItem(i), 1, &walk, &object, &count))
                {
                    return false;
                }

                total += count;
                if (total > MAXIMUM_FUNCTIONS)
                {
                    return false;
                }
                objects.push_back(std::move(object));
            }
        }
        else
        {
            PDFObject object;
            if (!inlineFunction(session, functionObject, 1, &walk, &object, &total))
            {
                return false;
            }
            objects.push_back(std::move(object));
        }

        try
        {
            for (const PDFObject& object : objects)
            {
                PDFFunctionPtr function = PDFFunction::createFunction(document, object);
                if (!function || function->getInputVariableCount() != 1 || function->getOutputVariableCount() == 0 ||
                    function->getOutputVariableCount() > PDFContentColorSpace::MAXIMUM_COMPONENTS || (value.isArray() && function->getOutputVariableCount() != 1))
                {
                    return false;
                }
                functions->push_back(std::move(function));
            }
        }
        catch (const PDFException&)
        {
            return false;
        }
        catch (const PDFPostScriptFunction::PDFPostScriptFunctionException&)
        {
            return false;
        }

        return true;
    }

    /// The values of the functions of a shading at a parameter
    static bool evaluate(const std::vector<PDFFunctionPtr>& functions, PDFReal t, std::vector<PDFReal>* values)
    {
        values->clear();
        try
        {
            for (const PDFFunctionPtr& function : functions)
            {
                std::vector<PDFReal> outputs(function->getOutputVariableCount(), 0.0);
                if (!function->apply(&t, &t + 1, outputs.data(), outputs.data() + outputs.size()))
                {
                    return false;
                }
                values->insert(values->end(), outputs.cbegin(), outputs.cend());
            }
        }
        catch (const PDFException&)
        {
            return false;
        }
        catch (const PDFPostScriptFunction::PDFPostScriptFunctionException&)
        {
            return false;
        }

        return std::all_of(values->cbegin(), values->cend(), [](PDFReal value) { return std::isfinite(value); });
    }

    /// Every value lies inside of the /Range of a function, when it has one (a clamped value makes a piece no
    /// exponential any more)
    static bool isInRange(const PDFFunction& function, const std::vector<PDFReal>& values)
    {
        const std::vector<PDFReal>& range = function.getRange();
        if (range.empty())
        {
            return true;
        }

        if (range.size() < 2 * values.size())
        {
            return false;
        }

        for (size_t i = 0; i < values.size(); ++i)
        {
            if (!(values[i] >= range[2 * i] && values[i] <= range[2 * i + 1]))
            {
                return false;
            }
        }
        return true;
    }

    /// A type 2 function over the inputs x0 ... x1 as one exponential piece (ISO 32000-2, 7.10.3: y = C0 + x^N (C1 -
    /// C0), the input is not scaled by /Domain): exactly so over 0 ... 1 with any exponent above 0, and over any
    /// interval with the exponent 1 (linear; x0 may be above x1 - the piece runs backward).
    /// \returns false, when the inputs leave the domain, a color leaves the range or the function is no such piece
    static bool getExponentialPiece(const PDFExponentialFunction& function, PDFReal x0, PDFReal x1, Piece* piece)
    {
        const PDFReal exponent = function.getExponent();
        const std::vector<PDFReal>& domain = function.getDomain();
        if (!std::isfinite(exponent) || exponent <= 0.0 || domain.size() != 2 || !(std::min(x0, x1) >= domain[0]) || !(std::max(x0, x1) <= domain[1]))
        {
            return false;
        }

        const std::vector<PDFReal>& c0 = function.getC0();
        const std::vector<PDFReal>& c1 = function.getC1();
        if (c0.size() != c1.size() || c0.empty())
        {
            return false;
        }

        const bool isWhole = x0 == 0.0 && x1 == 1.0;
        if (!isWhole && exponent != 1.0)
        {
            return false;
        }

        piece->exponent = exponent;
        piece->c0.resize(c0.size());
        piece->c1.resize(c0.size());
        for (size_t i = 0; i < c0.size(); ++i)
        {
            // The ends of the function are its own numbers, never computed ones
            piece->c0[i] = x0 == 0.0 ? c0[i] : (x0 == 1.0 ? c1[i] : c0[i] + x0 * (c1[i] - c0[i]));
            piece->c1[i] = x1 == 1.0 ? c1[i] : (x1 == 0.0 ? c0[i] : c0[i] + x1 * (c1[i] - c0[i]));
            if (!std::isfinite(piece->c0[i]) || !std::isfinite(piece->c1[i]))
            {
                return false;
            }
        }

        return isInRange(function, piece->c0) && isInRange(function, piece->c1);
    }

    /// The exponential pieces of one function over the domain t0 ... t1 of the shading (the head of
    /// pdfshadingwriter.h, "Reading", the cases (a) and (b))
    /// \returns false for a function, which is not read exactly
    static bool getPieces(const PDFFunction& function, PDFReal t0, PDFReal t1, std::vector<Piece>* pieces)
    {
        if (const PDFExponentialFunction* exponential = dynamic_cast<const PDFExponentialFunction*>(&function))
        {
            Piece piece;
            if (!getExponentialPiece(*exponential, t0, t1, &piece))
            {
                return false;
            }
            pieces->push_back(std::move(piece));
            return true;
        }

        const PDFStitchingFunction* stitching = dynamic_cast<const PDFStitchingFunction*>(&function);
        if (!stitching)
        {
            return false;
        }

        const std::vector<PDFReal>& domain = stitching->getDomain();
        const std::vector<PDFStitchingFunction::PartialFunction>& partialFunctions = stitching->getPartialFunctions();
        if (domain.size() != 2 || domain[0] != t0 || domain[1] != t1 || partialFunctions.empty() || partialFunctions.size() > PDFShadingWriter::MAXIMUM_STOPS - 1)
        {
            return false;
        }

        for (size_t i = 0; i < partialFunctions.size(); ++i)
        {
            const PDFStitchingFunction::PartialFunction& partialFunction = partialFunctions[i];
            if (!partialFunction.function || !(partialFunction.bound0 >= t0) || !(partialFunction.bound1 <= t1) || !(partialFunction.bound0 <= partialFunction.bound1))
            {
                return false;
            }

            if (partialFunction.bound0 == partialFunction.bound1)
            {
                if (i == 0 || i + 1 == partialFunctions.size())
                {
                    // ISO 32000-2, 7.10.4: a bound equal to an end of the domain leaves that one point to its own
                    // function (the color beyond an extended end): no stop of the model says it
                    return false;
                }

                // Two equal bounds inside of the domain (not valid by 7.10.4): no input reaches the piece
                continue;
            }

            const PDFExponentialFunction* exponential = dynamic_cast<const PDFExponentialFunction*>(partialFunction.function.get());
            Piece piece;
            if (!exponential || !getExponentialPiece(*exponential, partialFunction.encode0, partialFunction.encode1, &piece) || !isInRange(function, piece.c0) || !isInRange(function, piece.c1))
            {
                return false;
            }

            piece.start = (partialFunction.bound0 - t0) / (t1 - t0);
            piece.end = (partialFunction.bound1 - t0) / (t1 - t0);
            pieces->push_back(std::move(piece));
        }

        return !pieces->empty();
    }

    /// The pieces of all functions of a shading as pieces of whole colors (the case (c): the functions of the
    /// components have the same pieces with the same exponents)
    static bool getColorPieces(const std::vector<PDFFunctionPtr>& functions, PDFReal t0, PDFReal t1, std::vector<Piece>* pieces)
    {
        for (size_t i = 0; i < functions.size(); ++i)
        {
            std::vector<Piece> current;
            if (!getPieces(*functions[i], t0, t1, &current))
            {
                return false;
            }

            if (i == 0)
            {
                *pieces = std::move(current);
                continue;
            }

            if (current.size() != pieces->size())
            {
                return false;
            }

            for (size_t j = 0; j < current.size(); ++j)
            {
                Piece& target = (*pieces)[j];
                if (current[j].start != target.start || current[j].end != target.end || current[j].exponent != target.exponent)
                {
                    return false;
                }
                target.c0.insert(target.c0.end(), current[j].c0.cbegin(), current[j].c0.cend());
                target.c1.insert(target.c1.end(), current[j].c1.cbegin(), current[j].c1.cend());
            }
        }

        return !pieces->empty();
    }

    /// Every component lies inside of its range of the space (ISO 32000-2, 8.7.4.5.3: a value of the function out of
    /// the range is adjusted to the nearest valid one - a piece, which leaves the range, is no exponential any more)
    static bool isInSpace(const PDFContentColorSpace& space, const std::vector<PDFReal>& color)
    {
        if (color.size() != space.components.size())
        {
            return false;
        }

        for (size_t i = 0; i < color.size(); ++i)
        {
            if (!(color[i] >= space.components[i].minimum && color[i] <= space.components[i].maximum))
            {
                return false;
            }
        }
        return true;
    }

    /// The stops of exponential pieces: per piece its start and its end; two successive stops with the same offset
    /// and the same color are one stop
    static bool createStops(const std::vector<Piece>& pieces, const PDFContentColorSpace& space, std::vector<Stop>* stops)
    {
        stops->clear();
        for (const Piece& piece : pieces)
        {
            if (!isInSpace(space, piece.c0) || !isInSpace(space, piece.c1))
            {
                return false;
            }

            if (!stops->empty() && stops->back().offset == piece.start && stops->back().color == piece.c0)
            {
                stops->back().exponent = piece.exponent;
            }
            else
            {
                stops->push_back(Stop{ piece.start, piece.c0, piece.exponent });
            }
            stops->push_back(Stop{ piece.end, piece.c1, 1.0 });
        }

        return stops->size() >= 2 && stops->size() <= PDFShadingWriter::MAXIMUM_STOPS && stops->front().offset == 0.0 && stops->back().offset == 1.0;
    }

    /// The stops of a function, which is not read exactly: its values at SAMPLED_STOPS offsets, adjusted into the
    /// ranges of the space as a reader adjusts them
    static bool createSampledStops(const std::vector<PDFFunctionPtr>& functions, PDFReal t0, PDFReal t1, const PDFContentColorSpace& space, std::vector<Stop>* stops)
    {
        stops->clear();
        const int last = PDFShadingWriter::SAMPLED_STOPS - 1;
        for (int j = 0; j <= last; ++j)
        {
            Stop stop;
            stop.offset = PDFReal(j) / PDFReal(last);
            if (!evaluate(functions, t0 + stop.offset * (t1 - t0), &stop.color) || stop.color.size() != space.components.size())
            {
                return false;
            }

            for (size_t i = 0; i < stop.color.size(); ++i)
            {
                stop.color[i] = qBound(space.components[i].minimum, stop.color[i], space.components[i].maximum);
            }
            stops->push_back(std::move(stop));
        }
        return true;
    }

    /// A shading may use the space: every space but Pattern (ISO 32000-2, 8.7.4.3) and - with a function - but
    /// Indexed (8.7.4.4)
    static bool isShadingSpace(const PDFContentColorSpace& space)
    {
        return space.isValid() && space.family != Family::Pattern && space.family != Family::Indexed && !space.components.empty();
    }

    /// White in a space of a new shading (the head of pdfshadingwriter.h, "A NEW shading")
    static std::vector<PDFReal> getWhite(const PDFContentColorSpace& space)
    {
        const size_t count = space.components.size();
        switch (space.family)
        {
            case Family::DeviceGray:
            case Family::CalGray:
            case Family::DeviceRGB:
            case Family::CalRGB:
                return std::vector<PDFReal>(count, 1.0);

            case Family::Lab:
                return { 100.0, 0.0, 0.0 };

            case Family::ICCBased:
                // By the number of the components: gray and RGB are additive, four components are inks
                return std::vector<PDFReal>(count, count == 4 ? 0.0 : 1.0);

            default:
                break;
        }

        // DeviceCMYK, Separation, DeviceN: no ink
        return std::vector<PDFReal>(count, 0.0);
    }

    /// Two points are the same within the tolerance of the checks (relative to the largest coordinate)
    static bool isSamePoint(const QPointF& left, const QPointF& right)
    {
        const PDFReal largest = std::max({ std::abs(left.x()), std::abs(left.y()), std::abs(right.x()), std::abs(right.y()) });
        return std::abs(left.x() - right.x()) <= TOLERANCE * largest && std::abs(left.y() - right.y()) <= TOLERANCE * largest;
    }

    /// The exponents, which nothing uses, are 1: of the last stop and of the first stop of a hard edge (no piece
    /// starts there)
    static void normalizeExponents(std::vector<Stop>* stops)
    {
        for (size_t i = 0; i < stops->size(); ++i)
        {
            if (i + 1 == stops->size() || (*stops)[i].offset == (*stops)[i + 1].offset)
            {
                (*stops)[i].exponent = 1.0;
            }
        }
    }

    /// << /FunctionType 2 /Domain [0 1] /C0 [...] /C1 [...] /N n >>
    static PDFObject createExponentialFunction(const Stop& first, const Stop& second)
    {
        PDFDictionaryBuilder function;
        function.addEntry(PDFInplaceOrMemoryString("FunctionType"), PDFObject::createInteger(2));
        function.addEntry(PDFInplaceOrMemoryString("Domain"), createNumbers({ 0.0, 1.0 }));
        function.addEntry(PDFInplaceOrMemoryString("C0"), createNumbers(first.color));
        function.addEntry(PDFInplaceOrMemoryString("C1"), createNumbers(second.color));
        function.addEntry(PDFInplaceOrMemoryString("N"), PDFObject::createReal(first.exponent));
        return PDFObject::createDictionary(std::move(function));
    }
};

std::optional<PDFContentShadingModel> PDFShadingWriter::read(const PDFContentEditSession* session, const PDFObject& shading, QString* errorText)
{
    using Helper = PDFShadingWriterHelper;

    if (!session)
    {
        Helper::setText(errorText, tr("The object is not a shading."));
        return std::nullopt;
    }

    const PDFObject object = session->getObject(shading);
    const PDFDictionary* dictionary = Helper::getDictionary(object);
    const PDFObject typeObject = dictionary ? session->getObject(dictionary->get("ShadingType")) : PDFObject();
    if (!typeObject.isInt() || typeObject.getInteger() < 1 || typeObject.getInteger() > 7)
    {
        Helper::setText(errorText, tr("The object is not a shading."));
        return std::nullopt;
    }

    PDFContentShadingModel model;
    model.shadingType = int(typeObject.getInteger());
    if (!model.isAxial() && !model.isRadial())
    {
        // The types 1 and 4 - 7 are read as far as the type
        return model;
    }

    // /Coords (ISO 32000-2, 8.7.4.5.3: [x0 y0 x1 y1]; 8.7.4.5.4: [x0 y0 r0 x1 y1 r1])
    std::vector<PDFReal> coords;
    if (!Helper::readNumbers(session, dictionary->get("Coords"), model.isAxial() ? 4 : 6, &coords))
    {
        return model;
    }

    if (model.isAxial())
    {
        model.start = QPointF(coords[0], coords[1]);
        model.end = QPointF(coords[2], coords[3]);
    }
    else
    {
        model.start = QPointF(coords[0], coords[1]);
        model.startRadius = coords[2];
        model.end = QPointF(coords[3], coords[4]);
        model.endRadius = coords[5];
    }

    // /Extend: default [false false]
    const PDFObject extend = session->getObject(dictionary->get("Extend"));
    if (extend.isArray() && extend.getArray()->getCount() == 2)
    {
        const PDFObject before = session->getObject(extend.getArray()->getItem(0));
        const PDFObject after = session->getObject(extend.getArray()->getItem(1));
        model.isExtendedBefore = before.isBool() && before.getBool();
        model.isExtendedAfter = after.isBool() && after.getBool();
    }

    QString ignoredText;
    const std::optional<PDFContentColorSpace> space = PDFContentColorSpaces::resolve(session, dictionary->get("ColorSpace"), &ignoredText);
    if (!space || !Helper::isShadingSpace(*space))
    {
        return model;
    }
    model.space = *space;

    // /Domain [t0 t1]: default [0 1]
    PDFReal t0 = 0.0;
    PDFReal t1 = 1.0;
    if (dictionary->hasKey("Domain"))
    {
        std::vector<PDFReal> domain;
        if (!Helper::readNumbers(session, dictionary->get("Domain"), 2, &domain) || domain[0] == domain[1])
        {
            return model;
        }
        t0 = domain[0];
        t1 = domain[1];
    }

    std::vector<PDFFunctionPtr> functions;
    if (!dictionary->hasKey("Function") || !Helper::createFunctions(session, dictionary->get("Function"), &functions))
    {
        return model;
    }

    size_t outputCount = 0;
    for (const PDFFunctionPtr& function : functions)
    {
        outputCount += function->getOutputVariableCount();
    }
    if (outputCount != model.space.getComponentCount())
    {
        return model;
    }

    std::vector<Helper::Piece> pieces;
    if (t0 < t1 && Helper::getColorPieces(functions, t0, t1, &pieces) && Helper::createStops(pieces, model.space, &model.stops))
    {
        model.isExact = true;
    }
    else if (!Helper::createSampledStops(functions, t0, t1, model.space, &model.stops))
    {
        model.stops.clear();
        return model;
    }

    model.isEditable = true;
    return model;
}

bool PDFShadingWriter::check(PDFContentShadingModel* model, QString* errorText)
{
    using Helper = PDFShadingWriterHelper;

    if (!model || (!model->isAxial() && !model->isRadial()))
    {
        Helper::setText(errorText, tr("Only axial and radial shadings can be edited."));
        return false;
    }

    if (model->stops.size() < 2)
    {
        Helper::setText(errorText, tr("A shading needs at least two color stops."));
        return false;
    }

    if (model->stops.size() > MAXIMUM_STOPS)
    {
        Helper::setText(errorText, tr("A shading cannot have more than %1 color stops.").arg(MAXIMUM_STOPS));
        return false;
    }

    Helper::normalizeExponents(&model->stops);

    bool isNumbers = std::isfinite(model->start.x()) && std::isfinite(model->start.y()) && std::isfinite(model->end.x()) && std::isfinite(model->end.y());
    if (model->isRadial())
    {
        isNumbers = isNumbers && std::isfinite(model->startRadius) && std::isfinite(model->endRadius);
    }
    for (const PDFContentShadingStop& stop : model->stops)
    {
        isNumbers = isNumbers && std::isfinite(stop.offset) && std::isfinite(stop.exponent) && stop.exponent > 0.0;
    }
    if (!isNumbers)
    {
        Helper::setText(errorText, tr("A value of the shading is not a number."));
        return false;
    }

    // The offsets ascend from 0 to 1; two stops of one offset are a hard edge, three are none, and no edge stands at
    // an end
    const std::vector<PDFContentShadingStop>& stops = model->stops;
    bool isOrdered = stops.front().offset == 0.0 && stops.back().offset == 1.0 && stops[1].offset > 0.0 && stops[stops.size() - 2].offset < 1.0;
    for (size_t i = 1; i < stops.size() && isOrdered; ++i)
    {
        isOrdered = stops[i].offset >= stops[i - 1].offset && (i < 2 || stops[i].offset > stops[i - 2].offset);
    }
    if (!isOrdered)
    {
        Helper::setText(errorText, tr("The color stops of a shading are not in order."));
        return false;
    }

    if (model->isAxial())
    {
        // ISO 32000-2, 8.7.4.5.3: coincident end points paint nothing
        if (Helper::isSamePoint(model->start, model->end))
        {
            Helper::setText(errorText, tr("The start and the end of an axial shading are the same point."));
            return false;
        }
    }
    else
    {
        if (model->startRadius < 0.0 || model->endRadius < 0.0)
        {
            Helper::setText(errorText, tr("The radius of a radial shading cannot be negative."));
            return false;
        }

        // ISO 32000-2, 8.7.4.5.4: "if both [radii] are 0, nothing shall be painted" - wherever the centers are
        if (model->startRadius == 0.0 && model->endRadius == 0.0)
        {
            Helper::setText(errorText, Helper::isSamePoint(model->start, model->end) ? tr("Both circles of a radial shading are the same point.")
                                                                                      : tr("Both radii of a radial shading are zero."));
            return false;
        }
    }

    if (!Helper::isShadingSpace(model->space))
    {
        Helper::setText(errorText, tr("A shading cannot use this color space."));
        return false;
    }

    for (PDFContentShadingStop& stop : model->stops)
    {
        PDFContentColor color;
        color.space = model->space;
        color.components = stop.color;

        QString text;
        if (!PDFContentColorSpaces::check(&color, &text))
        {
            Helper::setText(errorText, text);
            return false;
        }
        stop.color = std::move(color.components);
    }

    return true;
}

PDFObject PDFShadingWriter::write(const PDFContentEditSession* session, const PDFContentShadingModel& model, const PDFObject& oldShading, QString* errorText)
{
    using Helper = PDFShadingWriterHelper;

    const std::vector<PDFContentShadingStop>& stops = model.stops;
    if ((!model.isAxial() && !model.isRadial()) || stops.size() < 2 || stops.size() > MAXIMUM_STOPS || !Helper::isShadingSpace(model.space))
    {
        Helper::setText(errorText, tr("Only axial and radial shadings can be edited."));
        return PDFObject();
    }

    // One exponential piece per pair of neighbor stops with different offsets; a hard edge is the jump between two
    // pieces at one bound
    std::vector<std::pair<size_t, size_t>> pieces;
    for (size_t i = 0; i + 1 < stops.size(); ++i)
    {
        if (stops[i].offset < stops[i + 1].offset)
        {
            pieces.emplace_back(i, i + 1);
        }
    }

    if (pieces.empty())
    {
        Helper::setText(errorText, tr("The color stops of a shading are not in order."));
        return PDFObject();
    }

    PDFObject function;
    if (pieces.size() == 1)
    {
        function = Helper::createExponentialFunction(stops[pieces.front().first], stops[pieces.front().second]);
    }
    else
    {
        PDFArrayBuilder functions;
        std::vector<PDFReal> bounds;
        std::vector<PDFReal> encode;
        for (size_t i = 0; i < pieces.size(); ++i)
        {
            functions.appendItem(Helper::createExponentialFunction(stops[pieces[i].first], stops[pieces[i].second]));
            if (i + 1 < pieces.size())
            {
                bounds.push_back(stops[pieces[i].second].offset);
            }
            encode.push_back(0.0);
            encode.push_back(1.0);
        }

        PDFDictionaryBuilder stitching;
        stitching.addEntry(PDFInplaceOrMemoryString("FunctionType"), PDFObject::createInteger(3));
        stitching.addEntry(PDFInplaceOrMemoryString("Domain"), Helper::createNumbers({ 0.0, 1.0 }));
        stitching.addEntry(PDFInplaceOrMemoryString("Functions"), PDFObject::createArray(std::move(functions)));
        stitching.addEntry(PDFInplaceOrMemoryString("Bounds"), Helper::createNumbers(bounds));
        stitching.addEntry(PDFInplaceOrMemoryString("Encode"), Helper::createNumbers(encode));
        function = PDFObject::createDictionary(std::move(stitching));
    }

    PDFArrayBuilder extend;
    extend.appendItem(PDFObject::createBool(model.isExtendedBefore));
    extend.appendItem(PDFObject::createBool(model.isExtendedAfter));

    PDFDictionaryBuilder builder;
    builder.addEntry(PDFInplaceOrMemoryString("ShadingType"), PDFObject::createInteger(model.shadingType));
    builder.addEntry(PDFInplaceOrMemoryString("ColorSpace"), model.space.isDevice() ? PDFObject::createName(model.space.deviceSpace) : model.space.object);
    builder.addEntry(PDFInplaceOrMemoryString("Coords"), model.isAxial() ? Helper::createNumbers({ model.start.x(), model.start.y(), model.end.x(), model.end.y() })
                                                                         : Helper::createNumbers({ model.start.x(), model.start.y(), model.startRadius, model.end.x(), model.end.y(), model.endRadius }));
    builder.addEntry(PDFInplaceOrMemoryString("Domain"), Helper::createNumbers({ 0.0, 1.0 }));
    builder.addEntry(PDFInplaceOrMemoryString("Extend"), PDFObject::createArray(std::move(extend)));
    builder.addEntry(PDFInplaceOrMemoryString("Function"), std::move(function));

    // Kept from the old dictionary: /BBox and /AntiAlias as they are, /Background in the space of the model
    const PDFDictionary* oldDictionary = session ? Helper::getDictionary(session->getObject(oldShading)) : nullptr;
    if (oldDictionary)
    {
        if (oldDictionary->hasKey("BBox"))
        {
            builder.addEntry(PDFInplaceOrMemoryString("BBox"), oldDictionary->get("BBox"));
        }

        if (oldDictionary->hasKey("Background"))
        {
            QString text;
            const std::optional<PDFContentColorSpace> oldSpace = PDFContentColorSpaces::resolve(session, oldDictionary->get("ColorSpace"), &text);
            if (!oldSpace || !oldSpace->isValid())
            {
                Helper::setText(errorText, text);
                return PDFObject();
            }

            if (oldSpace->isEqual(model.space))
            {
                builder.addEntry(PDFInplaceOrMemoryString("Background"), oldDictionary->get("Background"));
            }
            else
            {
                // A background, which cannot be converted, refuses the change of the space
                PDFContentColor background;
                background.space = *oldSpace;
                if (!Helper::readNumbers(session, oldDictionary->get("Background"), oldSpace->getComponentCount(), &background.components))
                {
                    Helper::setText(errorText, tr("The background color of the shading cannot be read."));
                    return PDFObject();
                }

                const std::optional<PDFContentColor> converted = PDFContentColorConverter::convert(session, background, model.space, RenderingIntent::RelativeColorimetric, &text);
                if (!converted)
                {
                    Helper::setText(errorText, text);
                    return PDFObject();
                }
                builder.addEntry(PDFInplaceOrMemoryString("Background"), Helper::createNumbers(converted->components));
            }
        }

        if (oldDictionary->hasKey("AntiAlias"))
        {
            builder.addEntry(PDFInplaceOrMemoryString("AntiAlias"), oldDictionary->get("AntiAlias"));
        }
    }

    return PDFObject::createDictionary(std::move(builder));
}

PDFObject PDFShadingWriter::writePattern(const PDFObject& shading, const QTransform& matrix, const PDFObject& oldPattern)
{
    PDFDictionaryBuilder builder;
    builder.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Pattern"));
    builder.addEntry(PDFInplaceOrMemoryString("PatternType"), PDFObject::createInteger(2));
    builder.addEntry(PDFInplaceOrMemoryString("Shading"), shading);

    if (!matrix.isIdentity())
    {
        builder.addEntry(PDFInplaceOrMemoryString("Matrix"), PDFShadingWriterHelper::createNumbers({ matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() }));
    }

    const PDFDictionary* oldDictionary = PDFShadingWriterHelper::getDictionary(oldPattern);
    if (oldDictionary && oldDictionary->hasKey("ExtGState"))
    {
        builder.addEntry(PDFInplaceOrMemoryString("ExtGState"), oldDictionary->get("ExtGState"));
    }

    return PDFObject::createDictionary(std::move(builder));
}

bool PDFShadingWriter::isSpaceOfNewShading(const PDFContentColorSpace& space)
{
    using Family = PDFContentColorFamily;

    switch (space.family)
    {
        case Family::DeviceGray:
        case Family::DeviceRGB:
        case Family::DeviceCMYK:
        case Family::CalGray:
        case Family::CalRGB:
        case Family::Lab:
        case Family::Separation:
        case Family::DeviceN:
            return !space.components.empty();

        case Family::ICCBased:
        {
            // Only with the ranges 0 ... 1: white is known by the number of the components then
            const size_t count = space.components.size();
            return (count == 1 || count == 3 || count == 4) &&
                   std::all_of(space.components.cbegin(), space.components.cend(), [](const PDFContentColorComponentInfo& info) { return info.minimum == 0.0 && info.maximum == 1.0; });
        }

        default:
            break;
    }

    return false;
}

PDFContentShadingModel PDFShadingWriter::createNew(bool isRadial, const QRectF& box, const std::optional<PDFContentColor>& fillColor, QTransform* matrix)
{
    using Helper = PDFShadingWriterHelper;

    // The unit square of the pattern space is the box; a side of the length 0 is taken as 1
    const QRectF normalized = box.normalized();
    const PDFReal width = (std::isfinite(normalized.width()) && normalized.width() > 0.0) ? normalized.width() : 1.0;
    const PDFReal height = (std::isfinite(normalized.height()) && normalized.height() > 0.0) ? normalized.height() : 1.0;
    if (matrix)
    {
        *matrix = QTransform(width, 0.0, 0.0, height, normalized.x(), normalized.y());
    }

    PDFContentShadingModel model;
    model.shadingType = isRadial ? 3 : 2;
    model.isEditable = true;
    model.isExact = true;
    model.isExtendedBefore = true;
    model.isExtendedAfter = true;

    if (isRadial)
    {
        // From the center to the ellipse inscribed in the box
        model.start = QPointF(0.5, 0.5);
        model.end = QPointF(0.5, 0.5);
        model.startRadius = 0.0;
        model.endRadius = 0.5;
    }
    else
    {
        // From the left edge to the right edge
        model.start = QPointF(0.0, 0.0);
        model.end = QPointF(1.0, 0.0);
    }

    // The fill color at 0 and white at 1, in the space of the fill color; DeviceRGB with black without a color, which
    // can be used
    PDFContentColor first = (fillColor && fillColor->isValid() && isSpaceOfNewShading(fillColor->space)) ? *fillColor
                                                                                                           : PDFContentColor::createInitial(PDFContentColorSpace::createDevice(PDFContentColorFamily::DeviceRGB));
    model.space = first.space;
    model.stops.push_back(PDFContentShadingStop{ 0.0, std::move(first.components), 1.0 });
    model.stops.push_back(PDFContentShadingStop{ 1.0, Helper::getWhite(model.space), 1.0 });
    return model;
}

std::optional<QTransform> PDFShadingWriter::getShadingToContainerMatrix(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node, bool isStroking)
{
    using Helper = PDFShadingWriterHelper;

    const PDFContentContainerPointer source = session ? session->getContainer(container) : nullptr;
    const PDFContentNodePointer item = source ? source->getNode(node) : nullptr;
    if (!item)
    {
        return std::nullopt;
    }

    if (item->getKind() == PDFContentNodeKind::Shading)
    {
        // The operator sh: the user space at the operator - the current transformation matrix of the node under its
        // override ("T cm" in front of the node: T x CTM)
        const std::optional<PDFContentStateOverride> override = source->getEffectiveOverride(node);
        if (!item->getState() || !override)
        {
            return std::nullopt;
        }
        return override->transform * item->getState()->getCurrentTransformationMatrix();
    }

    // A shading pattern: the pattern space is the default space of the container times the pattern matrix (ISO
    // 32000-2, 8.7.3.1) - never the current transformation matrix of the object
    const PDFObject pattern = PDFContentPatterns::getPatternOfNode(session, container, node, isStroking);
    const PDFDictionary* dictionary = pattern.isNull() ? nullptr : Helper::getDictionary(session->getObject(pattern));
    const PDFObject patternType = dictionary ? session->getObject(dictionary->get("PatternType")) : PDFObject();
    if (!patternType.isInt() || patternType.getInteger() != 2)
    {
        return std::nullopt;
    }

    if (!dictionary->hasKey("Matrix"))
    {
        return QTransform();
    }

    std::vector<PDFReal> numbers;
    if (!Helper::readNumbers(session, dictionary->get("Matrix"), 6, &numbers))
    {
        return std::nullopt;
    }
    return QTransform(numbers[0], numbers[1], numbers[2], numbers[3], numbers[4], numbers[5]);
}

}   // namespace pdf
