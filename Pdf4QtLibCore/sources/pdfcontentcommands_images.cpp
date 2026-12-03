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

// Edit Content, stage E3: the commands AddImage, ReplaceImage, CropImage, SetImageProperties. The contract is the head
// of pdfcontentcommands_images.h.

#include "pdfcontentcommands_images.h"

#include "pdfcontentcommandengine.h"
#include "pdfimageoptimizer.h"
#include "pdfimagepagefactory.h"
#include "pdfstreamfilters.h"

#include <QBuffer>
#include <QImageWriter>
#include <QJsonObject>

#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace pdf
{

/// Helpers of the commands of the images (stateless)
class PDFContentImageCommandsHelper
{
public:
    PDFContentImageCommandsHelper() = delete;

    using Kind = PDFContentNodeKind;
    using Property = PDFContentStateProperty;
    using State = PDFContentCommandState;

    /// Tolerance of the comparison of the rectangles of a crop in the unit square
    static constexpr double CROP_TOLERANCE = 1.0e-9;

    /// The unit square of an image (ISO 32000-2, 8.9.5)
    static QRectF getUnitSquare() { return QRectF(0.0, 0.0, 1.0, 1.0); }

    static PDFContentStateValue createReal(PDFReal value)
    {
        PDFContentStateValue result;
        result.kind = PDFContentStateValue::Kind::Real;
        result.real = value;
        return result;
    }

    static PDFContentStateValue createInteger(PDFInteger value)
    {
        PDFContentStateValue result;
        result.kind = PDFContentStateValue::Kind::Integer;
        result.integer = value;
        return result;
    }

    static PDFContentStateValue createName(const QByteArray& name)
    {
        PDFContentStateValue result;
        result.kind = PDFContentStateValue::Kind::Name;
        result.name = name;
        return result;
    }

    static PDFContentStateValue createRgbColor(const QColor& color)
    {
        PDFContentStateValue result;
        result.kind = PDFContentStateValue::Kind::Color;
        result.color.deviceSpace = "DeviceRGB";
        result.color.components = { color.redF(), color.greenF(), color.blueF() };
        return result;
    }

    /// What must not be inherited from the place (R-1): the alphas, the blend mode, the soft mask (an image and a path
    /// read them, 11.6.5.3); \p fillAlpha / \p strokeAlpha are the alphas the node must have (no value: not read)
    static void addPlaceProperties(const State& state, std::optional<PDFReal> fillAlpha, std::optional<PDFReal> strokeAlpha, PDFContentStateOverride* override)
    {
        const PDFPageContentProcessorState& place = state.resolved->getState();
        if (fillAlpha && place.getAlphaFilling() != *fillAlpha)
        {
            override->properties[Property::AlphaFilling] = createReal(*fillAlpha);
        }
        if (strokeAlpha && place.getAlphaStroking() != *strokeAlpha)
        {
            override->properties[Property::AlphaStroking] = createReal(*strokeAlpha);
        }
        if (place.getBlendMode() != BlendMode::Normal)
        {
            override->properties[Property::BlendMode] = createName("Normal");
        }
        if (state.resolved->hasSoftMask())
        {
            override->properties[Property::SoftMask] = createName("None");
        }
    }

    /// The place of new content: the index of the children of the parent as they are before the command (-1 or beyond the
    /// append index: the append index), its state and the inverse of its matrix
    static bool getPlace(PDFContentCommandWork& work,
                         PDFContentCommandWork::Container* container,
                         PDFContentNodeId parentId,
                         PDFInteger requestedIndex,
                         PDFInteger* index,
                         State* state,
                         QTransform* inverse,
                         QString* errorText)
    {
        Q_UNUSED(work);

        const PDFInteger appendIndex = container->source->getAppendIndex(parentId);
        const PDFInteger count = PDFContentCommandWork::getChildCount(container, parentId);
        *index = (requestedIndex < 0 || requestedIndex > appendIndex) ? appendIndex : requestedIndex;
        if (*index < 0 || *index > count)
        {
            *errorText = PDFContentImageCommands::tr("The place of the image is not inside of its parent.");
            return false;
        }

        *state = PDFContentCommandWork::getStateAt(container, parentId, *index);
        if (!state->isValid())
        {
            *errorText = PDFTranslationContext::tr("The graphics state behind the object is not known.");
            return false;
        }

        if (!PDFContentCommandHelper::invertMatrix(state->resolved->getCurrentTransformationMatrix(), inverse))
        {
            *errorText = PDFTranslationContext::tr("The transformation matrix in front of the object cannot be inverted.");
            return false;
        }
        return true;
    }

    /// A matrix a command may write: regular and of finite numbers
    static bool isRegular(const QTransform& matrix)
    {
        QTransform inverse;
        return PDFGeometryUtils::isFiniteAffineMatrix(matrix) && PDFContentCommandHelper::invertMatrix(matrix, &inverse);
    }

    /// A new generated operation "/ImN Do" of a new resource name of the image XObject
    static size_t addPaintOperation(PDFContentCommandWork& work, PDFContentCommandWork::Container* container, PDFObjectReference image, QByteArray* name)
    {
        *name = container->editor->getResources().addObject(PDFContentResourceCategory::XObject, QByteArrayLiteral("Im"), PDFObject::createReference(image));
        const QByteArray text = PDFContentStreamText::formatName(*name) + " Do";
        return work.appendOperation(container, PDFContentCommandHelper::createOperation(PDFContentOperator::PaintXObject, text, { PDFContentResourceName{ PDFContentResourceCategory::XObject, *name } }));
    }

    /// The image XObject of an Image node as the session sees it (a reference of the node, or the direct object of its
    /// resource); a null object for an inline image and for anything, which is no image stream
    static PDFObject getImageObject(const PDFContentCommandWork& work, const PDFContentCommandWork::Container* container, const PDFContentNode::Data& data)
    {
        if (data.isInlineImage)
        {
            return PDFObject();
        }

        PDFObject object = data.xobject.isValid() ? work.getObject(PDFObject::createReference(data.xobject))
                                                  : work.getObject(container->editor->getResources().getObject(PDFContentResourceCategory::XObject, data.resourceName));
        if (!object.isStream())
        {
            return PDFObject();
        }

        const PDFObject& subtype = object.getStream()->getDictionary()->get("Subtype");
        return (subtype.isName() && subtype.getString() == "Image") ? object : PDFObject();
    }

    /// The keys of the dictionary of an inline image, which a replacement keeps (8.9.7, Table 91): /Intent and /I (or
    /// /Interpolate) of the text between BI and ID. The tokens of that text are read once, in the bytes of the operation.
    static PDFDictionaryBuilder getInlineKeptKeys(const QByteArray& rawBytes)
    {
        PDFDictionaryBuilder result;
        const qsizetype begin = rawBytes.indexOf("BI");
        if (begin < 0)
        {
            return result;
        }

        PDFLexicalAnalyzer analyzer(rawBytes.constData() + begin + 2, rawBytes.constData() + rawBytes.size());
        try
        {
            QByteArray key;
            int nesting = 0;
            while (!analyzer.isAtEnd())
            {
                const PDFLexicalAnalyzer::Token token = analyzer.fetch();
                if (token.type == PDFLexicalAnalyzer::TokenType::EndOfFile || (token.type == PDFLexicalAnalyzer::TokenType::Command && nesting == 0))
                {
                    break;
                }

                if (token.type == PDFLexicalAnalyzer::TokenType::ArrayStart || token.type == PDFLexicalAnalyzer::TokenType::DictionaryStart)
                {
                    ++nesting;
                    key.clear();
                    continue;
                }
                if (token.type == PDFLexicalAnalyzer::TokenType::ArrayEnd || token.type == PDFLexicalAnalyzer::TokenType::DictionaryEnd)
                {
                    nesting = qMax(0, nesting - 1);
                    continue;
                }
                if (nesting > 0)
                {
                    continue;
                }

                if (key.isEmpty())
                {
                    key = token.type == PDFLexicalAnalyzer::TokenType::Name ? token.data.toByteArray() : QByteArray();
                    continue;
                }

                if (key == "Intent" && token.type == PDFLexicalAnalyzer::TokenType::Name)
                {
                    result.setEntry(PDFInplaceOrMemoryString("Intent"), PDFObject::createName(token.data.toByteArray()));
                }
                else if ((key == "I" || key == "Interpolate") && token.type == PDFLexicalAnalyzer::TokenType::Boolean)
                {
                    result.setEntry(PDFInplaceOrMemoryString("Interpolate"), PDFObject::createBool(token.data.toBool()));
                }
                key.clear();
            }
        }
        catch (const PDFException&)
        {
            // What was read so far is kept
        }
        return result;
    }

    /// The number of the components of the color space of an image (an image mask: 1); 0 for one, which is not known
    /// (a Pattern, a name of the resources, a broken array). One level of a reference is read (the /N of ICCBased).
    static int getComponentCount(const PDFContentCommandWork& work, const PDFDictionary* dictionary)
    {
        const PDFObject imageMask = work.getObject(dictionary->get("ImageMask"));
        if (imageMask.isBool() && imageMask.getBool())
        {
            return 1;
        }

        const PDFObject colorSpace = work.getObject(dictionary->get("ColorSpace"));
        QByteArray family;
        const PDFArray* array = nullptr;
        if (colorSpace.isName())
        {
            family = colorSpace.getString();
        }
        else if (colorSpace.isArray() && colorSpace.getArray()->getCount() >= 1)
        {
            array = colorSpace.getArray();
            const PDFObject first = work.getObject(array->getItem(0));
            family = first.isName() ? first.getString() : QByteArray();
        }

        if (family == "DeviceGray" || family == "CalGray" || family == "Indexed" || family == "Separation")
        {
            return 1;
        }
        if (family == "DeviceRGB" || family == "CalRGB" || family == "Lab")
        {
            return 3;
        }
        if (family == "DeviceCMYK")
        {
            return 4;
        }
        if (family == "ICCBased" && array && array->getCount() >= 2)
        {
            const PDFObject profile = work.getObject(array->getItem(1));
            const PDFObject count = profile.isStream() ? work.getObject(profile.getStream()->getDictionary()->get("N")) : PDFObject();
            return (count.isInt() && count.getInteger() >= 1 && count.getInteger() <= 4) ? int(count.getInteger()) : 0;
        }
        if (family == "DeviceN" && array && array->getCount() >= 2)
        {
            const PDFObject names = work.getObject(array->getItem(1));
            return (names.isArray() && names.getArray()->getCount() >= 1 && names.getArray()->getCount() <= 32) ? int(names.getArray()->getCount()) : 0;
        }
        return 0;
    }

    /// The filters of a stream by their names, in their order
    static std::vector<QByteArray> getFilters(const PDFContentCommandWork& work, const PDFDictionary* dictionary)
    {
        std::vector<QByteArray> filters;
        const PDFObject filter = work.getObject(dictionary->get("Filter"));
        if (filter.isName())
        {
            filters.push_back(filter.getString());
        }
        else if (filter.isArray())
        {
            const PDFArray* array = filter.getArray();
            for (size_t i = 0; i < array->getCount() && i < 16; ++i)
            {
                const PDFObject item = work.getObject(array->getItem(i));
                filters.push_back(item.isName() ? item.getString() : QByteArray());
            }
        }
        return filters;
    }

    /// The sample rectangle of a part of the unit square of an image of \p size samples, rounded OUTWARD to whole
    /// samples (the first row of the samples is the top of the image, 8.9.5); empty, when nothing is left
    static QRect getSampleRectangle(const QRectF& part, QSize size)
    {
        const double tolerance = CROP_TOLERANCE;
        const int left = qBound(0, int(std::floor(part.left() * size.width() + tolerance)), size.width());
        const int right = qBound(0, int(std::ceil(part.right() * size.width() - tolerance)), size.width());
        const int top = qBound(0, int(std::floor((1.0 - part.bottom()) * size.height() + tolerance)), size.height());
        const int bottom = qBound(0, int(std::ceil((1.0 - part.top()) * size.height() - tolerance)), size.height());
        if (right <= left || bottom <= top)
        {
            return QRect();
        }
        return QRect(left, top, right - left, bottom - top);
    }

    /// The part of the unit square of the samples of a sample rectangle: the matrix S = [w 0 0 h x y]
    static QTransform getSampleMatrix(const QRect& samples, QSize size)
    {
        const double x = double(samples.left()) / size.width();
        const double width = double(samples.width()) / size.width();
        const double height = double(samples.height()) / size.height();
        const double y = 1.0 - double(samples.top() + samples.height()) / size.height();
        return QTransform(width, 0.0, 0.0, height, x, y);
    }

    /// The samples of a sample rectangle of decoded samples (rows from the top, each row on a whole byte): every
    /// component of every pixel of the rectangle, bits of 1, 2, 4, 8 or 16 bits a component. One pass over the
    /// copied samples.
    static QByteArray copySamples(const QByteArray& data, QSize size, int components, int bitsPerComponent, const QRect& rectangle)
    {
        const qint64 rowBits = qint64(size.width()) * components * bitsPerComponent;
        const qint64 sourceStride = (rowBits + 7) / 8;
        const qint64 targetBits = qint64(rectangle.width()) * components * bitsPerComponent;
        const qint64 targetStride = (targetBits + 7) / 8;
        QByteArray result(qsizetype(targetStride * rectangle.height()), char(0));

        for (int row = 0; row < rectangle.height(); ++row)
        {
            const uchar* source = reinterpret_cast<const uchar*>(data.constData()) + (rectangle.top() + row) * sourceStride;
            uchar* target = reinterpret_cast<uchar*>(result.data()) + row * targetStride;
            if (bitsPerComponent % 8 == 0)
            {
                const qint64 bytesPerPixel = qint64(components) * bitsPerComponent / 8;
                std::memcpy(target, source + rectangle.left() * bytesPerPixel, size_t(bytesPerPixel * rectangle.width()));
                continue;
            }

            // Bits: the sample i of the row starts at the bit (left x components + i) x bits
            const qint64 firstBit = qint64(rectangle.left()) * components * bitsPerComponent;
            for (qint64 bit = 0; bit < targetBits; ++bit)
            {
                const qint64 sourceBit = firstBit + bit;
                const int value = (source[sourceBit / 8] >> (7 - int(sourceBit % 8))) & 1;
                if (value)
                {
                    target[bit / 8] = uchar(target[bit / 8] | (1 << (7 - int(bit % 8))));
                }
            }
        }
        return result;
    }

    /// The keys of the old image, which PDFImageOptimizer::mergeImageDictionary keeps, but which describe the OLD
    /// samples, removed from the merged dictionary of a new image: /Alternates and /OPI (8.9.5.4, 14.11.7: other
    /// versions of the old picture) and /F, /FFilter, /FDecodeParms (7.3.8.2, Table 5: with /F the bytes of the stream
    /// "shall be ignored" and the data are read from the file - the new samples would never be shown)
    static void removeOldSampleKeys(PDFDictionaryBuilder* merged)
    {
        for (const char* key : { "Alternates", "OPI", "F", "FFilter", "FDecodeParms" })
        {
            merged->removeEntry(key);
        }
    }

    /// The stream of the samples of a cropped image (Flate, no predictor): \p encoded has the keys, which the merge drops
    /// from the original (/Width, /Height, /BitsPerComponent, /ColorSpace, /Decode, /ImageMask), every other key of the
    /// original goes through PDFImageOptimizer::mergeImageDictionary, the keys of removeOldSampleKeys are removed
    static PDFObject createCroppedStream(PDFDictionaryBuilder encoded, const PDFDictionary& original, QByteArray data, const char* filter)
    {
        encoded.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName(filter));
        encoded.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
        PDFDictionaryBuilder merged = PDFImageOptimizer::mergeImageDictionary(*encoded.getDictionary(), original);
        removeOldSampleKeys(&merged);
        return PDFObject::createStream(PDFStream(std::move(merged), std::move(data)));
    }

    /// The image of an inline image (8.9.7) as the stream of an image XObject: the entries between BI and ID with their
    /// full names (Table 91: the abbreviated keys; Table 92: the abbreviated color spaces and filters, also the base
    /// of /Indexed), a color space named in the resources of the container resolved from them, the data from the byte
    /// after the whitespace behind ID up to EI (the operation ends with EI). A null object, when it cannot be read.
    static PDFObject getInlineImageStream(const PDFContentCommandWork::Container* container, const QByteArray& rawBytes)
    {
        const qsizetype begin = rawBytes.indexOf("BI");
        const qsizetype end = rawBytes.lastIndexOf("EI");
        if (begin < 0 || end < begin + 2)
        {
            return PDFObject();
        }

        static const std::pair<const char*, const char*> keys[] = { { "BPC", "BitsPerComponent" }, { "CS", "ColorSpace" }, { "D", "Decode" },
                                                                    { "DP", "DecodeParms" }, { "F", "Filter" }, { "H", "Height" }, { "IM", "ImageMask" },
                                                                    { "I", "Interpolate" }, { "W", "Width" }, { "L", "Length" } };
        static const std::pair<const char*, const char*> values[] = { { "G", "DeviceGray" }, { "RGB", "DeviceRGB" }, { "CMYK", "DeviceCMYK" }, { "I", "Indexed" },
                                                                      { "AHx", "ASCIIHexDecode" }, { "A85", "ASCII85Decode" }, { "LZW", "LZWDecode" },
                                                                      { "Fl", "FlateDecode" }, { "RL", "RunLengthDecode" }, { "CCF", "CCITTFaxDecode" },
                                                                      { "DCT", "DCTDecode" } };
        const auto fullName = [](const PDFObject& object, const std::pair<const char*, const char*>* table, size_t count)
        {
            if (object.isName())
            {
                for (size_t i = 0; i < count; ++i)
                {
                    if (object.getString() == table[i].first)
                    {
                        return PDFObject::createName(table[i].second);
                    }
                }
            }
            return object;
        };

        try
        {
            // The operator ID: the first command outside of arrays and dictionaries behind BI
            PDFLexicalAnalyzer analyzer(rawBytes.constData() + begin + 2, rawBytes.constData() + end);
            qsizetype dataBegin = -1;
            int nesting = 0;
            while (!analyzer.isAtEnd())
            {
                const PDFLexicalAnalyzer::Token token = analyzer.fetch();
                if (token.type == PDFLexicalAnalyzer::TokenType::EndOfFile)
                {
                    break;
                }
                if (token.type == PDFLexicalAnalyzer::TokenType::ArrayStart || token.type == PDFLexicalAnalyzer::TokenType::DictionaryStart)
                {
                    ++nesting;
                }
                else if (token.type == PDFLexicalAnalyzer::TokenType::ArrayEnd || token.type == PDFLexicalAnalyzer::TokenType::DictionaryEnd)
                {
                    nesting = qMax(0, nesting - 1);
                }
                else if (token.type == PDFLexicalAnalyzer::TokenType::Command && nesting == 0)
                {
                    if (token.data.toByteArray() == "ID")
                    {
                        dataBegin = begin + 2 + qsizetype(analyzer.pos()) + 1;
                    }
                    break;
                }
            }
            if (dataBegin < 0 || dataBegin > end)
            {
                return PDFObject();
            }

            PDFParser parser(rawBytes.constData() + begin + 2, rawBytes.constData() + dataBegin - 3, nullptr, PDFParser::None);
            PDFDictionaryBuilder dictionary;
            while (parser.lookahead().type != PDFLexicalAnalyzer::TokenType::EndOfFile)
            {
                const PDFObject key = parser.getObject();
                PDFObject value = parser.getObject();
                if (!key.isName())
                {
                    return PDFObject();
                }

                QByteArray name = key.getString();
                for (const std::pair<const char*, const char*>& item : keys)
                {
                    name = name == item.first ? QByteArray(item.second) : name;
                }

                // 8.9.7: "Entries other than those listed [in Table 91] shall be ignored" - a reader draws the inline
                // image without them (/SMask, /Mask, /OC, /Metadata, /Alternates, ...), so the image object must not
                // get them. Of Table 91 the image object takes: /Width, /Height, /BitsPerComponent, /ColorSpace,
                // /Decode, /ImageMask (the samples), /Filter, /DecodeParms (how the data are decoded), /Intent,
                // /Interpolate (how the image is shown); not /Length (/L: the bytes of the inline data - the stream
                // has its own).
                bool isOfImageObject = false;
                for (const char* item : { "Width", "Height", "BitsPerComponent", "ColorSpace", "Decode", "ImageMask", "Filter", "DecodeParms", "Intent", "Interpolate" })
                {
                    isOfImageObject = isOfImageObject || name == item;
                }
                if (!isOfImageObject)
                {
                    continue;
                }

                if (name == "ColorSpace" || name == "Filter")
                {
                    if (value.isArray())
                    {
                        // [/I /RGB 255 <...>] or [/Fl /DCT]: the abbreviated names of the array
                        PDFArrayBuilder array;
                        for (size_t i = 0; i < value.getArray()->getCount(); ++i)
                        {
                            array.appendItem(fullName(value.getArray()->getItem(i), values, std::size(values)));
                        }
                        value = PDFObject::createArray(std::move(array));
                    }
                    else
                    {
                        value = fullName(value, values, std::size(values));
                    }

                    // Another name of a color space: of the resources of the container (8.9.7)
                    if (name == "ColorSpace" && value.isName() && !value.getString().startsWith("Device") && value.getString() != "Pattern")
                    {
                        const PDFObject resource = container->editor->getResources().getObject(PDFContentResourceCategory::ColorSpace, value.getString());
                        if (resource.isNull())
                        {
                            return PDFObject();
                        }
                        value = resource;
                    }
                }
                dictionary.setEntry(PDFInplaceOrMemoryString(std::move(name)), std::move(value));
            }

            QByteArray data = rawBytes.mid(dataBegin, end - dataBegin);
            return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(data)));
        }
        catch (const PDFException&)
        {
            return PDFObject();
        }
    }

    /// The keys of a cropped image, which the merge drops from the original and the crop writes again
    static PDFDictionaryBuilder getCroppedKeys(const PDFContentCommandWork& work, const PDFDictionary* original, QSize size)
    {
        PDFDictionaryBuilder encoded;
        encoded.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        encoded.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
        encoded.setEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(size.width()));
        encoded.setEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(size.height()));
        for (const char* key : { "BitsPerComponent", "ColorSpace", "Decode", "ImageMask" })
        {
            const PDFObject value = original->get(key);
            if (!value.isNull())
            {
                encoded.setEntry(PDFInplaceOrMemoryString(key), value);
            }
        }
        Q_UNUSED(work);
        return encoded;
    }

    /// The samples of an image stream cropped to a part of its unit square (rounded outward on its own grid): a new
    /// stream; a null object and a text, when the image cannot be cropped so (pdfcontentcommands_images.h, Discard)
    static PDFObject cropImageStream(const PDFContentCommandWork& work, const PDFObject& image, const QRectF& part, bool isMask, QRect* samplesRectangle, QSize* samplesSize, QString* errorText)
    {
        const PDFStream* stream = image.getStream();
        const PDFDictionary* dictionary = stream->getDictionary();

        const PDFObject widthObject = work.getObject(dictionary->get("Width"));
        const PDFObject heightObject = work.getObject(dictionary->get("Height"));
        const PDFInteger width = widthObject.isInt() ? widthObject.getInteger() : 0;
        const PDFInteger height = heightObject.isInt() ? heightObject.getInteger() : 0;
        if (width < 1 || height < 1 || width > std::numeric_limits<int>::max() || height > std::numeric_limits<int>::max() ||
            width * height > PDFImagePageFactory::MAXIMUM_PIXEL_COUNT)
        {
            *errorText = PDFContentImageCommands::tr("The image is too large to discard its cropped pixels.");
            return PDFObject();
        }
        const QSize size{ int(width), int(height) };

        const std::vector<QByteArray> filters = getFilters(work, dictionary);
        for (const QByteArray& filter : filters)
        {
            if (filter == "JPXDecode" || filter == "CCITTFaxDecode" || filter == "JBIG2Decode")
            {
                *errorText = PDFContentImageCommands::tr("The cropped pixels of a JPEG 2000, CCITT or JBIG2 image cannot be discarded; the crop keeps them.");
                return PDFObject();
            }
        }
        const PDFObject smaskInData = work.getObject(dictionary->get("SMaskInData"));
        if (smaskInData.isInt() && smaskInData.getInteger() != 0)
        {
            *errorText = PDFContentImageCommands::tr("The cropped pixels of a JPEG 2000, CCITT or JBIG2 image cannot be discarded; the crop keeps them.");
            return PDFObject();
        }

        const int components = isMask ? 1 : getComponentCount(work, dictionary);
        const PDFObject bitsObject = work.getObject(dictionary->get("BitsPerComponent"));
        const PDFObject imageMask = work.getObject(dictionary->get("ImageMask"));
        const int bitsPerComponent = (imageMask.isBool() && imageMask.getBool()) ? 1 : (bitsObject.isInt() ? int(bitsObject.getInteger()) : 0);
        if (components < 1 || (bitsPerComponent != 1 && bitsPerComponent != 2 && bitsPerComponent != 4 && bitsPerComponent != 8 && bitsPerComponent != 16))
        {
            *errorText = PDFContentImageCommands::tr("The samples of the image cannot be cropped.");
            return PDFObject();
        }

        const QRect rectangle = getSampleRectangle(part, size);
        if (rectangle.isEmpty())
        {
            *errorText = PDFContentImageCommands::tr("The crop leaves no sample of the image.");
            return PDFObject();
        }
        *samplesRectangle = rectangle;
        *samplesSize = size;

        PDFDictionaryBuilder encoded = getCroppedKeys(work, dictionary, rectangle.size());
        const bool isJpeg = filters.size() == 1 && filters.front() == "DCTDecode";
        if (!filters.empty() && filters.back() == "DCTDecode")
        {
            // "A JPEG stays a JPEG" (zadani_jadro.md 4.9): its samples by the JPEG decoder of Qt, cropped, coded again
            if (!isJpeg || bitsPerComponent != 8 || (components != 1 && components != 3))
            {
                *errorText = PDFContentImageCommands::tr("The cropped pixels of this JPEG image cannot be discarded; the crop keeps them.");
                return PDFObject();
            }

            QImage picture = QImage::fromData(*stream->getContent(), "JPEG");
            if (picture.isNull() || picture.size() != size)
            {
                *errorText = PDFContentImageCommands::tr("The samples of the image cannot be decoded.");
                return PDFObject();
            }

            picture = picture.copy(rectangle).convertToFormat(components == 1 ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
            QByteArray coded;
            QBuffer buffer(&coded);
            buffer.open(QBuffer::WriteOnly);
            QImageWriter writer(&buffer, "jpeg");
            writer.setQuality(PDFContentImageFactory::JPEG_DISCARD_QUALITY);
            if (!writer.write(picture))
            {
                *errorText = PDFContentImageCommands::tr("The samples of the image cannot be decoded.");
                return PDFObject();
            }
            buffer.close();
            return createCroppedStream(std::move(encoded), *dictionary, std::move(coded), "DCTDecode");
        }

        // The samples by the filters of the document, in the color space of the image (never converted)
        const qint64 stride = (qint64(size.width()) * components * bitsPerComponent + 7) / 8;
        const qint64 expected = stride * size.height();
        if (expected > 4 * PDFImagePageFactory::MAXIMUM_PIXEL_COUNT)
        {
            *errorText = PDFContentImageCommands::tr("The image is too large to discard its cropped pixels.");
            return PDFObject();
        }

        // Hostile data: only the samples of the declared size are decoded (the filters stop there; a filter in front of
        // the last one is bounded by the limit of the image), never a whole decompression bomb
        const PDFDocument* document = work.getSession()->getDocument();
        if (!document)
        {
            *errorText = PDFContentImageCommands::tr("The samples of the image cannot be decoded.");
            return PDFObject();
        }
        const PDFObjectFetcher fetcher = [document](const PDFObject& object) -> const PDFObject& { return document->getObject(object); };
        const PDFLimitedStreamDecoder::Result decoded = PDFLimitedStreamDecoder::decodePrefix(stream, fetcher, document->getStorage().getSecurityHandler(), expected,
                                                                                               4 * PDFImagePageFactory::MAXIMUM_PIXEL_COUNT, nullptr);
        const QByteArray samples = decoded.status == PDFLimitedStreamDecoder::Status::Decoded ? decoded.data : QByteArray();
        if (samples.size() < expected)
        {
            *errorText = PDFContentImageCommands::tr("The samples of the image cannot be decoded.");
            return PDFObject();
        }

        QByteArray cropped = copySamples(samples, size, components, bitsPerComponent, rectangle);
        return createCroppedStream(std::move(encoded), *dictionary, PDFFlateDecodeFilter::compress(cropped), "FlateDecode");
    }
};

/// The fields of the JSON of the commands of the images
class PDFContentImageCommandsJson
{
public:
    PDFContentImageCommandsJson() = delete;

    /// A boolean field; without a default it is required
    static bool readBool(const QJsonObject& object, const char* key, std::optional<bool> defaultValue, const QString& path, std::vector<QString>* errors, bool* value)
    {
        const QJsonValue item = object.value(QLatin1String(key));
        if (item.isUndefined() && defaultValue)
        {
            *value = *defaultValue;
            return true;
        }
        if (!item.isBool())
        {
            PDFContentCommandJson::addError(errors, path, key, PDFContentImageCommands::tr("A boolean value is expected."));
            return false;
        }
        *value = item.toBool();
        return true;
    }

    /// The field "image": the index of a file of the replay (PDFContentEditSession::getScriptFile); the data are its
    /// bytes. An index without a file (also -1, the index a command of the GUI writes) is an error.
    static bool readFile(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors, PDFInteger* index, QByteArray* data)
    {
        if (!PDFContentCommandJson::readInteger(object.value(QLatin1String(PDFContentImageCommands::KEY_IMAGE)), -1, std::numeric_limits<int>::max(), index))
        {
            PDFContentCommandJson::addError(errors, path, PDFContentImageCommands::KEY_IMAGE, PDFContentImageCommands::tr("The index of a file of the script is expected."));
            return false;
        }

        *data = (session && *index >= 0) ? session->getScriptFile(*index) : QByteArray();
        if (data->isNull())
        {
            PDFContentCommandJson::addError(errors, path, PDFContentImageCommands::KEY_IMAGE, PDFContentImageCommands::tr("No file of the script has the index %1.").arg(*index));
            return false;
        }
        return true;
    }
};

/// The crop group of an image (pdfcontentcommands_images.h, "Crop again")
class PDFContentImageCommandsCrop
{
public:
    PDFContentImageCommandsCrop() = delete;

    /// The path of a crop: one rectangle of addRectangle ("re"), or one parallelogram of five segments (m, three l, h:
    /// the rectangle mapped by a matrix with a rotation or a shear)
    static bool isCropPath(const PDFContentPath& path)
    {
        if (path.isRectangle())
        {
            return true;
        }

        using Type = PDFContentPath::SegmentType;
        const std::vector<PDFContentPath::Segment>& segments = path.getSegments();
        if (segments.size() != 5 || segments[0].type != Type::MoveTo || segments[1].type != Type::LineTo || segments[2].type != Type::LineTo ||
            segments[3].type != Type::LineTo || segments[4].type != Type::Close)
        {
            return false;
        }

        // A parallelogram: the diagonals halve each other
        const QPointF first = segments[0].points[0] + segments[2].points[0];
        const QPointF second = segments[1].points[0] + segments[3].points[0];
        const double scale = qMax(1.0, qMax(std::abs(first.x()) + std::abs(first.y()), std::abs(second.x()) + std::abs(second.y())));
        return std::abs(first.x() - second.x()) <= 1.0e-6 * scale && std::abs(first.y() - second.y()) <= 1.0e-6 * scale;
    }

    /// The index of the clipping path among the children of a crop group (its first child, which is no state run); -1
    /// for none
    static PDFInteger getClipIndex(const PDFContentCommandWork::Container* container, PDFContentNodeId groupId)
    {
        const PDFInteger count = PDFContentCommandWork::getChildCount(container, groupId);
        for (PDFInteger i = 0; i < count; ++i)
        {
            const PDFContentNode::Data* data = container->editor->getNodeData(container->editor->getChildId(groupId, i));
            if (data && data->kind != PDFContentNodeKind::StateRun)
            {
                return i;
            }
        }
        return -1;
    }
};

/// AddImage, JSON "add_image": an image of a source, or a vector picture as one group of paths
class PDFContentAddImageCommand : public PDFContentPlaceCommand
{
public:
    using ImageHelper = PDFContentImageCommandsHelper;

    explicit PDFContentAddImageCommand(PDFContentNodeReference parent,
                                       PDFInteger index,
                                       PDFContentImageSourcePointer image,
                                       PDFContentVectorPicturePointer picture,
                                       const QTransform& matrix,
                                       bool isInterpolated,
                                       PDFInteger imageIndex) :
        m_parent(parent),
        m_index(index),
        m_image(std::move(image)),
        m_picture(std::move(picture)),
        m_matrix(matrix),
        m_isInterpolated(isInterpolated),
        m_imageIndex(imageIndex)
    {
        setPlace(nullptr, m_parent.container);
    }

    virtual QString getText() const override { return PDFContentImageCommands::tr("Add Image"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_ADD_IMAGE; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_PARENT), writeId(m_parent));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_INDEX), qint64(m_index));
        object.insert(QLatin1String(PDFContentImageCommands::KEY_IMAGE), qint64(m_imageIndex));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_MATRIX), PDFContentJson::writeMatrix(m_matrix));
        object.insert(QLatin1String(PDFContentImageCommands::KEY_INTERPOLATE), m_isInterpolated);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentImageCommands;
        bool result = Json::checkKeys(object, { Json::KEY_PARENT, Json::KEY_INDEX, Keys::KEY_IMAGE, Json::KEY_MATRIX, Keys::KEY_INTERPOLATE }, path, errors);

        PDFContentNodeReference parent;
        PDFInteger index = -1;
        result = Json::readTarget(object, session, path, errors, &parent, &index) && result;

        QTransform matrix;
        result = Json::readMatrix(object, true, path, errors, &matrix) && result;

        bool isInterpolated = false;
        result = PDFContentImageCommandsJson::readBool(object, Keys::KEY_INTERPOLATE, false, path, errors, &isInterpolated) && result;

        PDFInteger imageIndex = -1;
        QByteArray data;
        result = PDFContentImageCommandsJson::readFile(object, session, path, errors, &imageIndex, &data) && result;
        if (!result)
        {
            return nullptr;
        }

        QString errorText;
        if (PDFContentImageFactory::isSvg(data))
        {
            PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(data, QString(), &errorText);
            if (!picture)
            {
                Json::addError(errors, path, Keys::KEY_IMAGE, errorText);
                return nullptr;
            }
            return std::make_shared<PDFContentAddImageCommand>(parent, index, nullptr, std::move(picture), matrix, false, imageIndex);
        }

        PDFContentImageSourcePointer image = PDFContentImageFactory::read(data, QString(), &errorText);
        if (!image)
        {
            Json::addError(errors, path, Keys::KEY_IMAGE, errorText);
            return nullptr;
        }
        return std::make_shared<PDFContentAddImageCommand>(parent, index, std::move(image), nullptr, matrix, isInterpolated, imageIndex);
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!m_image && !m_picture)
        {
            *errorText = PDFContentImageCommands::tr("There is no image to place.");
            return false;
        }
        if (!ImageHelper::isRegular(m_matrix))
        {
            *errorText = PDFContentImageCommands::tr("The matrix of the image is not a regular matrix of finite numbers.");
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

        PDFInteger index = -1;
        State state;
        QTransform inverse;
        if (!ImageHelper::getPlace(work, container, m_parent.node, m_index, &index, &state, &inverse, errorText))
        {
            return false;
        }

        const PDFInteger count = Work::getChildCount(container, m_parent.node);
        const PDFContentNodeId anchor = index < count ? container->editor->getChildId(m_parent.node, index) : PDFContentNodeId();
        if (!checkPlace(container, m_parent.node, anchor, errorText))
        {
            return false;
        }

        // The override: the unit square (the space of the picture) to the default space of the container inside of
        // the wrap, R-2 with the identity as the source matrix
        const QTransform overrideMatrix = m_matrix * inverse;
        if (!ImageHelper::isRegular(overrideMatrix))
        {
            *errorText = PDFContentImageCommands::tr("The matrix of the image is not a regular matrix of finite numbers.");
            return false;
        }

        return m_image ? addImage(work, container, index, state, overrideMatrix, errorText)
                       : addPicture(work, container, index, state, overrideMatrix, errorText);
    }

private:
    bool addImage(Work& work, Work::Container* container, PDFInteger index, const State& state, const QTransform& overrideMatrix, QString* errorText)
    {
        const PDFObjectReference reference = PDFContentImageFactory::addToSession(work.getSession(), *m_image, m_isInterpolated);
        if (!reference.isValid())
        {
            *errorText = PDFContentImageCommands::tr("There is no image to place.");
            return false;
        }

        PDFContentNode::Data data;
        data.kind = Kind::Image;
        // The matrix of the caller has the orientation of the source in (the head of pdfcontentcommands_images.h)
        data.imageOrientation = m_image->getOrientationMatrix();
        data.id = work.getSession()->allocateNodeId();
        data.state = state.resolved;
        data.symbolicState = state.symbolic;
        QByteArray name;
        data.prefix = PDFContentOperationSpan{ ImageHelper::addPaintOperation(work, container, reference, &name), 1 };
        data.xobject = reference;
        data.resourceName = name;

        // The box at the state of the place, as the tree builder measures an image (the unit square under the CTM);
        // the override moves it (PDFContentContainer::getDrawnBoundingBox): the unit square mapped by the matrix
        data.boundingBox = state.resolved->getCurrentTransformationMatrix().mapRect(ImageHelper::getUnitSquare());

        PDFContentStateOverride override;
        override.transform = overrideMatrix;
        ImageHelper::addPlaceProperties(state, PDFReal(1.0), std::nullopt, &override);
        data.override = std::move(override);

        const PDFContentNodeId id = data.id;
        if (!work.insertNode(container, std::move(data), m_parent.node, index, errorText))
        {
            return false;
        }
        work.refreshLeaks(container, m_parent.node);
        work.setAddedNodeAsObject(container, id);
        return true;
    }

    bool addPicture(Work& work, Work::Container* container, PDFInteger index, const State& state, const QTransform& overrideMatrix, QString* errorText)
    {
        if (m_picture->paths.empty())
        {
            *errorText = PDFContentImageCommands::tr("The SVG file draws nothing, which can be placed.");
            return false;
        }
        if (m_picture->paths.size() + 1 > PDFContentCommand::MAXIMUM_NODES_OF_COMMAND)
        {
            *errorText = PDFTranslationContext::tr("The change would create more than %Ln object(s) at once.", nullptr, int(PDFContentCommand::MAXIMUM_NODES_OF_COMMAND));
            return false;
        }

        QRectF groupBox;
        for (const PDFContentVectorPath& path : m_picture->paths)
        {
            groupBox = groupBox.united(path.path.transformed(m_matrix).getBoundingBox());
        }

        PDFContentNodeId groupId;
        if (!work.insertGroup(container, m_parent.node, index, state, groupBox, &groupId, errorText))
        {
            return false;
        }

        // One Path node per path; the state of each is the state of the group (the group changes no state)
        for (const PDFContentVectorPath& path : m_picture->paths)
        {
            PDFContentNode::Data data;
            data.kind = Kind::Path;
            data.id = work.getSession()->allocateNodeId();
            data.state = state.resolved;
            data.symbolicState = state.symbolic;
            data.path = path.path;
            data.paint.fill = path.fillColor.has_value();
            data.paint.stroke = path.strokeColor.has_value();
            data.paint.fillEvenOdd = path.isFillEvenOdd;
            data.isModified = true;
            data.boundingBox = path.path.transformed(m_matrix).getBoundingBox();

            PDFContentStateOverride override;
            override.transform = overrideMatrix;
            override.properties[Property::LineWidth] = ImageHelper::createReal(path.lineWidth);
            override.properties[Property::LineCap] = ImageHelper::createInteger(path.lineCap);
            override.properties[Property::LineJoin] = ImageHelper::createInteger(path.lineJoin);
            override.properties[Property::MiterLimit] = ImageHelper::createReal(path.miterLimit);
            PDFContentStateValue dash;
            dash.kind = PDFContentStateValue::Kind::Dash;
            dash.dash = path.dash;
            override.properties[Property::DashPattern] = std::move(dash);
            if (path.fillColor)
            {
                override.properties[Property::FillColor] = ImageHelper::createRgbColor(*path.fillColor);
            }
            if (path.strokeColor)
            {
                override.properties[Property::StrokeColor] = ImageHelper::createRgbColor(*path.strokeColor);
            }
            ImageHelper::addPlaceProperties(state,
                                            path.fillColor ? std::optional<PDFReal>(path.fillOpacity) : std::nullopt,
                                            path.strokeColor ? std::optional<PDFReal>(path.strokeOpacity) : std::nullopt,
                                            &override);
            data.override = std::move(override);

            if (!work.insertNode(container, std::move(data), groupId, -1, errorText))
            {
                return false;
            }
        }

        work.refreshLeaks(container, m_parent.node);
        work.setAddedNodeAsObject(container, groupId);
        return true;
    }

    PDFContentNodeReference m_parent;
    PDFInteger m_index = -1;
    PDFContentImageSourcePointer m_image;
    PDFContentVectorPicturePointer m_picture;
    QTransform m_matrix;
    bool m_isInterpolated = false;
    PDFInteger m_imageIndex = -1;

    static const bool s_isRegistered;
};

/// ReplaceImage, JSON "replace_image"
class PDFContentReplaceImageCommand : public PDFContentModelCommand
{
public:
    using ImageHelper = PDFContentImageCommandsHelper;

    explicit PDFContentReplaceImageCommand(PDFContentNodeReference image, PDFContentImageSourcePointer source, bool isInterpolated, PDFInteger imageIndex) :
        m_image(image),
        m_source(std::move(source)),
        m_isInterpolated(isInterpolated),
        m_imageIndex(imageIndex)
    {
        setPlace(nullptr, m_image.container);
    }

    virtual QString getText() const override { return PDFContentImageCommands::tr("Replace Image"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_REPLACE_IMAGE; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_image));
        object.insert(QLatin1String(PDFContentImageCommands::KEY_IMAGE), qint64(m_imageIndex));
        object.insert(QLatin1String(PDFContentImageCommands::KEY_INTERPOLATE), m_isInterpolated);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentImageCommands;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Keys::KEY_IMAGE, Keys::KEY_INTERPOLATE }, path, errors);

        PDFContentNodeReference image;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &image) && result;

        bool isInterpolated = false;
        result = PDFContentImageCommandsJson::readBool(object, Keys::KEY_INTERPOLATE, false, path, errors, &isInterpolated) && result;

        PDFInteger imageIndex = -1;
        QByteArray data;
        result = PDFContentImageCommandsJson::readFile(object, session, path, errors, &imageIndex, &data) && result;
        if (!result)
        {
            return nullptr;
        }

        if (PDFContentImageFactory::isSvg(data))
        {
            Json::addError(errors, path, Keys::KEY_IMAGE, Keys::tr("An SVG file replaces no image: place it and delete the image."));
            return nullptr;
        }

        QString errorText;
        PDFContentImageSourcePointer source = PDFContentImageFactory::read(data, QString(), &errorText);
        if (!source)
        {
            Json::addError(errors, path, Keys::KEY_IMAGE, errorText);
            return nullptr;
        }
        return std::make_shared<PDFContentReplaceImageCommand>(image, std::move(source), isInterpolated, imageIndex);
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        if (!m_source || !m_source->getImage().isStream())
        {
            *errorText = PDFContentImageCommands::tr("There is no image to place.");
            return false;
        }

        Work::Container* container = nullptr;
        const PDFContentNodePointer node = work.getNode(m_image, &container, errorText);
        if (!node)
        {
            return false;
        }
        setPlace(work.getSession(), m_image.container);

        if (node->getKind() != Kind::Image)
        {
            *errorText = PDFContentImageCommands::tr("The object is not an image.");
            return false;
        }

        // The keys of the old image, which the merge keeps (an inline image: /Intent and /I only)
        const PDFContentNode::Data& old = node->getData();
        PDFDictionaryBuilder inlineKeys;
        const PDFDictionary* original = nullptr;
        PDFObject oldImage;
        if (old.isInlineImage)
        {
            if (old.prefix.count == 0)
            {
                *errorText = PDFContentImageCommands::tr("The object is not an image.");
                return false;
            }
            inlineKeys = ImageHelper::getInlineKeptKeys(container->editor->getOperations().getOperation(old.prefix.first).getRawBytes());
            original = inlineKeys.getDictionary();
        }
        else
        {
            oldImage = ImageHelper::getImageObject(work, container, old);
            if (oldImage.isNull())
            {
                *errorText = PDFContentImageCommands::tr("The image of the object cannot be read.");
                return false;
            }
            original = oldImage.getStream()->getDictionary();
            const PDFObject imageMask = work.getObject(original->get("ImageMask"));
            if (imageMask.isBool() && imageMask.getBool())
            {
                *errorText = PDFContentImageCommands::tr("An image mask paints with the fill color; a picture cannot replace it.");
                return false;
            }
        }

        // The objects of the source as new objects of the session (the profile, the mask, then the image)
        PDFContentEditSession* session = work.getSession();
        const PDFObjectReference iccProfile = m_source->getIccProfile().isNull() ? PDFObjectReference() : session->addNewObject(m_source->getIccProfile());
        const PDFObjectReference softMask = m_source->getSoftMask().isNull() ? PDFObjectReference() : session->addNewObject(m_source->getSoftMask());
        const PDFObject newImage = PDFContentImageFactory::createImageObject(*m_source, softMask, iccProfile, false);
        const PDFStream* newStream = newImage.getStream();

        PDFDictionaryBuilder merged = PDFImageOptimizer::mergeImageDictionary(*newStream->getDictionary(), *original);
        ImageHelper::removeOldSampleKeys(&merged);
        // /Metadata (14.3.2: the metadata of the OLD picture - its author, its rights, its title) and /AF (14.13: its
        // associated files, with /AFRelationship /Source the file it was made from) describe a picture, which is no
        // longer there
        merged.removeEntry("Metadata");
        merged.removeEntry("AF");
        if (m_isInterpolated)
        {
            merged.setEntry(PDFInplaceOrMemoryString("Interpolate"), PDFObject::createBool(true));
        }
        else
        {
            merged.removeEntry("Interpolate");
        }

        QByteArray content = *newStream->getContent();
        const PDFObjectReference reference = session->addNewObject(PDFObject::createStream(PDFStream(std::move(merged), std::move(content))));

        // The node keeps its place and its state; its image is a new XObject under a new name (R-4: the old entry
        // stays). The new image stands upright in the frame the old one is SEEN in. The samples of the old image stand
        // upright after its orientation matrix O_old (Data::imageOrientation: of a JPEG written unchanged, which
        // EXIF turns; the identity for an image of the document), so the old image is drawn by O_old x G, G = the
        // frame of the upright picture. The new one must be drawn by O_new x G = (O_new x O_old^-1) x (O_old x G):
        // the matrix O_new x O_old^-1 - both map the unit square onto itself - goes in front of the matrix of the
        // node, and the node remembers O_new. (O alone in front, whatever the old image was, would turn a second
        // photo by the orientation of the first.)
        PDFContentNode::Data data = old;
        QByteArray name;
        data.prefix = PDFContentOperationSpan{ ImageHelper::addPaintOperation(work, container, reference, &name), 1 };
        data.isInlineImage = false;
        data.xobject = reference;
        data.resourceName = name;
        data.imageOrientation = m_source->getOrientationMatrix();
        const QTransform orientation = data.imageOrientation * old.imageOrientation.inverted();
        if (orientation.isIdentity())
        {
            work.setNodeData(container, old.id, std::move(data));
            return true;
        }

        PDFContentStateOverride override = old.override.value_or(PDFContentStateOverride());
        override.transform = orientation * override.transform;
        data.override = std::move(override);
        return work.setOverride(container, std::move(data), errorText);
    }

private:
    PDFContentNodeReference m_image;
    PDFContentImageSourcePointer m_source;
    bool m_isInterpolated = false;
    PDFInteger m_imageIndex = -1;

    static const bool s_isRegistered;
};

/// CropImage, JSON "crop_image"
class PDFContentCropImageCommand : public PDFContentModelCommand
{
public:
    using ImageHelper = PDFContentImageCommandsHelper;

    explicit PDFContentCropImageCommand(PDFContentNodeReference image, const QRectF& rectangle, bool isDiscard) :
        m_image(image),
        m_rectangle(rectangle),
        m_isDiscard(isDiscard)
    {
        setPlace(nullptr, m_image.container);
    }

    virtual QString getText() const override { return PDFContentImageCommands::tr("Crop Image"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_CROP_IMAGE; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_image));
        object.insert(QLatin1String(PDFContentImageCommands::KEY_RECT), PDFContentJson::writeRect(m_rectangle));
        object.insert(QLatin1String(PDFContentImageCommands::KEY_DISCARD), m_isDiscard);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentImageCommands;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Keys::KEY_RECT, Keys::KEY_DISCARD }, path, errors);

        PDFContentNodeReference image;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &image) && result;

        const std::optional<QRectF> rectangle = PDFContentJson::readRect(object.value(QLatin1String(Keys::KEY_RECT)));
        if (!rectangle)
        {
            Json::addError(errors, path, Keys::KEY_RECT, Keys::tr("A rectangle of the unit square of the image is expected."));
            result = false;
        }

        bool isDiscard = false;
        result = PDFContentImageCommandsJson::readBool(object, Keys::KEY_DISCARD, false, path, errors, &isDiscard) && result;
        return result ? PDFContentImageCommands::createCropImage(image, *rectangle, isDiscard) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        Work::Container* container = nullptr;
        const PDFContentNodePointer node = work.getNode(m_image, &container, errorText);
        if (!node)
        {
            return false;
        }
        setPlace(work.getSession(), m_image.container);

        if (node->getKind() != Kind::Image)
        {
            *errorText = PDFContentImageCommands::tr("The object is not an image.");
            return false;
        }

        const QRectF part = m_rectangle.normalized().intersected(ImageHelper::getUnitSquare());
        if (!std::isfinite(m_rectangle.left()) || !std::isfinite(m_rectangle.top()) || !std::isfinite(m_rectangle.width()) || !std::isfinite(m_rectangle.height()))
        {
            *errorText = PDFContentImageCommands::tr("A rectangle of the unit square of the image is expected.");
            return false;
        }
        if (part.width() <= 0.0 || part.height() <= 0.0)
        {
            // Refused as unchanged (the contract): nothing of the model is touched
            return true;
        }

        const PDFContentNode::Data& data = node->getData();
        const QTransform matrix = data.override ? data.override->transform : QTransform();
        if (!ImageHelper::isRegular(matrix))
        {
            *errorText = PDFContentImageCommands::tr("The matrix of the image is not a regular matrix of finite numbers.");
            return false;
        }

        const PDFContentNodeId groupId = PDFContentImageCommands::getCropGroup(*container->source, m_image.node);
        return m_isDiscard ? discard(work, container, node, groupId, part, matrix, errorText)
                           : crop(work, container, node, groupId, part, matrix, errorText);
    }

private:
    static bool isSameRectangle(const QRectF& left, const QRectF& right)
    {
        const double tolerance = ImageHelper::CROP_TOLERANCE;
        return std::abs(left.left() - right.left()) <= tolerance && std::abs(left.top() - right.top()) <= tolerance &&
               std::abs(left.right() - right.right()) <= tolerance && std::abs(left.bottom() - right.bottom()) <= tolerance;
    }

    /// The image moves in front of its crop group, the group with its clipping path is erased
    static bool removeCropGroup(Work& work, Work::Container* container, PDFContentNodeId imageId, PDFContentNodeId groupId, QString* errorText)
    {
        const PDFContentNodeId parentId = container->editor->getParentId(groupId);
        const PDFInteger groupIndex = Work::getIndex(container, groupId);
        if (!parentId.isValid() || groupIndex < 0 || !work.moveNode(container, imageId, parentId, groupIndex, errorText))
        {
            if (errorText->isEmpty())
            {
                *errorText = PDFContentImageCommands::tr("The crop of the image cannot be removed.");
            }
            return false;
        }
        work.eraseNode(container, groupId);
        work.refreshLeaks(container, parentId);
        return true;
    }

    /// The clipping path of a crop: the rectangle of the unit square mapped by the matrix of the image (W, n)
    static PDFContentPath getClipPath(const QRectF& part, const QTransform& matrix)
    {
        PDFContentPath path;
        path.addRectangle(part);
        return path.transformed(matrix);
    }

    bool crop(Work& work, Work::Container* container, const PDFContentNodePointer& node, PDFContentNodeId groupId, const QRectF& part, const QTransform& matrix, QString* errorText)
    {
        const bool isWhole = isSameRectangle(part, ImageHelper::getUnitSquare());
        if (groupId.isValid())
        {
            if (isWhole)
            {
                return removeCropGroup(work, container, m_image.node, groupId, errorText);
            }

            const std::optional<QRectF> current = PDFContentImageCommands::getCropRectangle(*container->source, m_image.node);
            if (current && isSameRectangle(*current, part))
            {
                return true;
            }

            // Crop again: the path of the clipping path of the group is replaced
            const PDFContentNodeId clipId = container->editor->getChildId(groupId, PDFContentImageCommandsCrop::getClipIndex(container, groupId));
            const PDFContentNode::Data* clipData = container->editor->getNodeData(clipId);
            if (!clipData)
            {
                *errorText = PDFContentImageCommands::tr("The crop of the image cannot be changed.");
                return false;
            }
            PDFContentNode::Data clip = *clipData;
            clip.path = getClipPath(part, matrix);
            clip.isModified = true;
            clip.boundingBox = clip.state ? clip.path.transformed(clip.state->getCurrentTransformationMatrix()).getBoundingBox() : QRectF();
            work.setNodeData(container, clipId, std::move(clip));
            return true;
        }

        if (isWhole)
        {
            return true;
        }

        // A new clipping group at the place of the image: q <rectangle> W n <image> Q (contract 2 of
        // pdfcontentcommands_shapes.h, made by the primitives of the engine)
        const PDFContentNodeId parentId = node->getParentId();
        const PDFInteger index = Work::getIndex(container, m_image.node);
        const State state{ node->getState(), node->getSymbolicState() };
        if (!state.isValid() || index < 0)
        {
            *errorText = PDFTranslationContext::tr("The graphics state behind the object is not known.");
            return false;
        }

        PDFContentNodeId newGroupId;
        if (!work.insertGroup(container, parentId, index, state, node->getBoundingBox(), &newGroupId, errorText))
        {
            return false;
        }

        PDFContentNode::Data clip;
        clip.kind = Kind::Path;
        clip.id = work.getSession()->allocateNodeId();
        clip.state = state.resolved;
        clip.symbolicState = state.symbolic;
        clip.path = getClipPath(part, matrix);
        clip.paint.clip = PDFContentPathPaint::Clip::NonZero;
        clip.isModified = true;
        clip.hasClipEffect = true;
        clip.leak.isClipChanged = true;
        clip.leak.endState = state.resolved;
        clip.leak.endSymbolicState = state.symbolic;
        clip.boundingBox = clip.path.transformed(state.resolved->getCurrentTransformationMatrix()).getBoundingBox();
        if (!work.insertNode(container, std::move(clip), newGroupId, 0, errorText) || !work.moveNode(container, m_image.node, newGroupId, -1, errorText))
        {
            return false;
        }
        work.refreshLeaks(container, parentId);
        return true;
    }

    bool discard(Work& work, Work::Container* container, const PDFContentNodePointer& node, PDFContentNodeId groupId, const QRectF& part, const QTransform& matrix, QString* errorText)
    {
        const PDFContentNode::Data& old = node->getData();
        if (isSameRectangle(part, ImageHelper::getUnitSquare()) && !groupId.isValid())
        {
            return true;
        }

        // An inline image becomes an XObject (its samples are read from its operation, 8.9.7)
        PDFObject image;
        if (old.isInlineImage)
        {
            if (old.prefix.count > 0)
            {
                image = ImageHelper::getInlineImageStream(container, container->editor->getOperations().getOperation(old.prefix.first).getRawBytes());
            }
        }
        else
        {
            image = ImageHelper::getImageObject(work, container, old);
        }
        if (image.isNull())
        {
            *errorText = PDFContentImageCommands::tr("The image of the object cannot be read.");
            return false;
        }

        QRect samples;
        QSize size;
        PDFObject cropped = ImageHelper::cropImageStream(work, image, part, false, &samples, &size, errorText);
        if (cropped.isNull())
        {
            return false;
        }

        // The masks of the image: /SMask, a /Mask stream - cropped on their own grids (a color key array stays)
        PDFContentEditSession* session = work.getSession();
        const PDFDictionary* dictionary = image.getStream()->getDictionary();
        PDFDictionaryBuilder croppedDictionary(*cropped.getStream()->getDictionary());
        for (const char* key : { "SMask", "Mask" })
        {
            const PDFObject value = dictionary->get(key);
            const PDFObject mask = work.getObject(value);
            if (mask.isArray() && std::strcmp(key, "Mask") == 0)
            {
                croppedDictionary.setEntry(PDFInplaceOrMemoryString(key), value);
                continue;
            }
            if (!mask.isStream())
            {
                continue;
            }

            QRect maskSamples;
            QSize maskSize;
            const PDFObject croppedMask = ImageHelper::cropImageStream(work, mask, part, true, &maskSamples, &maskSize, errorText);
            if (croppedMask.isNull())
            {
                return false;
            }
            croppedDictionary.setEntry(PDFInplaceOrMemoryString(key), PDFObject::createReference(session->addNewObject(croppedMask)));
        }

        QByteArray content = *cropped.getStream()->getContent();
        const PDFObjectReference reference = session->addNewObject(PDFObject::createStream(PDFStream(std::move(croppedDictionary), std::move(content))));

        // The node draws the new image where the kept samples were: S x M (R-4: the old image and its entry stay)
        PDFContentNode::Data data = old;
        QByteArray name;
        data.prefix = PDFContentOperationSpan{ ImageHelper::addPaintOperation(work, container, reference, &name), 1 };
        data.isInlineImage = false;
        data.xobject = reference;
        data.resourceName = name;
        PDFContentStateOverride override = old.override.value_or(PDFContentStateOverride());
        override.transform = ImageHelper::getSampleMatrix(samples, size) * matrix;
        data.override = std::move(override);
        if (!work.setOverride(container, std::move(data), errorText))
        {
            return false;
        }

        return !groupId.isValid() || removeCropGroup(work, container, m_image.node, groupId, errorText);
    }

    PDFContentNodeReference m_image;
    QRectF m_rectangle;
    bool m_isDiscard = false;

    static const bool s_isRegistered;
};

/// SetImageProperties, JSON "set_image_properties"
class PDFContentSetImagePropertiesCommand : public PDFContentModelCommand
{
public:
    using ImageHelper = PDFContentImageCommandsHelper;

    explicit PDFContentSetImagePropertiesCommand(PDFContentNodeReference image, bool isInterpolated) :
        m_image(image),
        m_isInterpolated(isInterpolated)
    {
        setPlace(nullptr, m_image.container);
    }

    virtual QString getText() const override { return PDFContentImageCommands::tr("Smooth Image"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_IMAGE_PROPERTIES; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentJson::KEY_ID), writeId(m_image));
        object.insert(QLatin1String(PDFContentImageCommands::KEY_INTERPOLATE), m_isInterpolated);
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        using Json = PDFContentCommandJson;
        using Keys = PDFContentImageCommands;
        bool result = Json::checkKeys(object, { PDFContentJson::KEY_ID, Keys::KEY_INTERPOLATE }, path, errors);

        PDFContentNodeReference image;
        result = Json::readNode(object.value(QLatin1String(PDFContentJson::KEY_ID)), session, path, PDFContentJson::KEY_ID, errors, &image) && result;

        bool isInterpolated = false;
        result = PDFContentImageCommandsJson::readBool(object, Keys::KEY_INTERPOLATE, std::nullopt, path, errors, &isInterpolated) && result;
        return result ? PDFContentImageCommands::createSetImageProperties(image, isInterpolated) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        Work::Container* container = nullptr;
        const PDFContentNodePointer node = work.getNode(m_image, &container, errorText);
        if (!node)
        {
            return false;
        }
        setPlace(work.getSession(), m_image.container);

        const PDFContentNode::Data& data = node->getData();
        if (data.kind != Kind::Image)
        {
            *errorText = PDFContentImageCommands::tr("The object is not an image.");
            return false;
        }
        if (data.isInlineImage)
        {
            *errorText = PDFContentImageCommands::tr("An inline image is too small to be smoothed; replace it first.");
            return false;
        }
        if (!data.xobject.isValid())
        {
            *errorText = PDFContentImageCommands::tr("The image is no object of its own, so its smoothing cannot be changed.");
            return false;
        }

        // The property of the image object, which every use shares (Table 87): the object is replaced for the document
        const PDFObject image = ImageHelper::getImageObject(work, container, data);
        if (image.isNull())
        {
            *errorText = PDFContentImageCommands::tr("The image of the object cannot be read.");
            return false;
        }

        const PDFStream* stream = image.getStream();
        const PDFObject current = work.getObject(stream->getDictionary()->get("Interpolate"));
        const bool isInterpolated = current.isBool() && current.getBool();
        if (isInterpolated == m_isInterpolated)
        {
            // Refused as unchanged: nothing is touched
            return true;
        }

        PDFDictionaryBuilder dictionary(*stream->getDictionary());
        if (m_isInterpolated)
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("Interpolate"), PDFObject::createBool(true));
        }
        else
        {
            dictionary.removeEntry("Interpolate");
        }

        QByteArray content = *stream->getContent();
        return work.replaceObject(data.xobject, PDFObject::createStream(PDFStream(std::move(dictionary), std::move(content))), errorText);
    }

private:
    PDFContentNodeReference m_image;
    bool m_isInterpolated = false;

    static const bool s_isRegistered;
};

// ------------------------------------------------------------------------------------------------- factory functions

PDFContentCommandPointer PDFContentImageCommands::createAddImage(PDFContentNodeReference parent, PDFInteger index, PDFContentImageSourcePointer image, const QTransform& matrix, bool isInterpolated)
{
    if (!image)
    {
        return nullptr;
    }
    return std::make_shared<PDFContentAddImageCommand>(parent, index, std::move(image), nullptr, matrix, isInterpolated, -1);
}

PDFContentCommandPointer PDFContentImageCommands::createAddVectorPicture(PDFContentNodeReference parent, PDFInteger index, PDFContentVectorPicturePointer picture, const QTransform& matrix)
{
    if (!picture)
    {
        return nullptr;
    }
    return std::make_shared<PDFContentAddImageCommand>(parent, index, nullptr, std::move(picture), matrix, false, -1);
}

PDFContentCommandPointer PDFContentImageCommands::createReplaceImage(PDFContentNodeReference image, PDFContentImageSourcePointer source, bool isInterpolated)
{
    if (!source)
    {
        return nullptr;
    }
    return std::make_shared<PDFContentReplaceImageCommand>(image, std::move(source), isInterpolated, -1);
}

PDFContentCommandPointer PDFContentImageCommands::createCropImage(PDFContentNodeReference image, const QRectF& rectangle, bool isDiscard)
{
    return std::make_shared<PDFContentCropImageCommand>(image, rectangle, isDiscard);
}

PDFContentCommandPointer PDFContentImageCommands::createSetImageProperties(PDFContentNodeReference image, bool isInterpolated)
{
    return std::make_shared<PDFContentSetImagePropertiesCommand>(image, isInterpolated);
}

PDFContentNodeId PDFContentImageCommands::getCropGroup(const PDFContentContainer& container, PDFContentNodeId imageId)
{
    const PDFContentNodePointer image = container.getNode(imageId);
    const PDFContentNodePointer parent = image ? container.getParent(imageId) : PDFContentNodePointer();
    if (!image || image->getKind() != PDFContentNodeKind::Image || !parent || parent->getKind() != PDFContentNodeKind::Group || container.isUnclosed(parent->getId()))
    {
        return PDFContentNodeId();
    }

    // The children besides the state runs: the clipping path, then the image (each child once)
    std::vector<PDFContentNodePointer> children;
    for (const PDFContentNodePointer& child : parent->getChildren())
    {
        if (child->getKind() != PDFContentNodeKind::StateRun)
        {
            children.push_back(child);
            if (children.size() > 2)
            {
                return PDFContentNodeId();
            }
        }
    }

    if (children.size() != 2 || children[1]->getId() != imageId || children[0]->getKind() != PDFContentNodeKind::Path || !children[0]->getData().paint.isClippingPath())
    {
        return PDFContentNodeId();
    }

    return PDFContentImageCommandsCrop::isCropPath(children[0]->getData().path) ? parent->getId() : PDFContentNodeId();
}

std::optional<QRectF> PDFContentImageCommands::getCropRectangle(const PDFContentContainer& container, PDFContentNodeId imageId)
{
    const PDFContentNodePointer image = container.getNode(imageId);
    if (!image || image->getKind() != PDFContentNodeKind::Image)
    {
        return std::nullopt;
    }

    const QTransform matrix = image->getOverride() ? image->getOverride()->transform : QTransform();
    QTransform inverse;
    if (!PDFContentCommandHelper::invertMatrix(matrix, &inverse))
    {
        return std::nullopt;
    }

    const PDFContentNodeId groupId = getCropGroup(container, imageId);
    if (!groupId.isValid())
    {
        return PDFContentImageCommandsHelper::getUnitSquare();
    }

    const PDFContentNodePointer group = container.getNode(groupId);
    for (const PDFContentNodePointer& child : group->getChildren())
    {
        if (child->getKind() == PDFContentNodeKind::Path)
        {
            return child->getData().path.transformed(inverse).getBoundingBox();
        }
    }
    return PDFContentImageCommandsHelper::getUnitSquare();
}

// ------------------------------------------------------------------------------------------------- JSON types

const bool PDFContentAddImageCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_ADD_IMAGE, &PDFContentAddImageCommand::fromJson);
const bool PDFContentReplaceImageCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_REPLACE_IMAGE, &PDFContentReplaceImageCommand::fromJson);
const bool PDFContentCropImageCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_CROP_IMAGE, &PDFContentCropImageCommand::fromJson);
const bool PDFContentSetImagePropertiesCommand::s_isRegistered = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_IMAGE_PROPERTIES, &PDFContentSetImagePropertiesCommand::fromJson);

}   // namespace pdf
