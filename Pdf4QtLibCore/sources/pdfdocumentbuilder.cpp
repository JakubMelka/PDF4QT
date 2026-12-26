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

#include "pdfdocumentbuilder.h"
#include "pdfencoding.h"
#include "pdfconstants.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfobjectutils.h"
#include "pdfnametreeloader.h"
#include "pdfparser.h"
#include "pdfstreamfilters.h"
#include "pdfannotationmanipulator.h"
#include "pdfannotationproperties.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFontMetricsF>
#include <QUuid>
#include <QPainter>
#include <QPdfWriter>

#include <cmath>
#include <set>

#include "pdfdbgheap.h"

namespace pdf
{

PDFObjectReference PDFDocumentBuilder::createSignatureField(QString fieldName,
                                                            PDFObjectReference signatureValue,
                                                            PDFObjectReference page,
                                                            PDFObjectReference appearanceStream,
                                                            QRectF rect)
{
    // The generated widget helpers concatenate direct arrays. Resolve /Annots
    // first so that an existing indirect array is not replaced by the new widget.
    const PDFDictionary* pageDictionary = m_storage.getDictionaryFromObject(m_storage.getObjectByReference(page));
    if (pageDictionary && pageDictionary->get("Annots").isReference())
    {
        PDFObjectFactory annotations;
        annotations.beginDictionary();
        annotations.beginDictionaryItem("Annots");
        annotations << m_storage.getObject(pageDictionary->get("Annots"));
        annotations.endDictionaryItem();
        annotations.endDictionary();
        mergeTo(page, annotations.takeObject());
    }

    const PDFObjectReference field = createFormFieldSignature(fieldName, {}, signatureValue);
    if (!pageDictionary)
    {
        // A document without a page (plan of step 6 of phase 2, 7.2: an invisible signature is
        // allowed): an invisible widget without /P (Table 166: /P is optional) on no page
        PDFObjectFactory widget;
        widget.beginDictionary();
        widget.beginDictionaryItem("Type");
        widget << WrapName("Annot");
        widget.endDictionaryItem();
        widget.beginDictionaryItem("Subtype");
        widget << WrapName("Widget");
        widget.endDictionaryItem();
        widget.beginDictionaryItem("Rect");
        widget << std::array{ 0.0, 0.0, 0.0, 0.0 };
        widget.endDictionaryItem();
        widget.endDictionary();
        mergeTo(field, widget.takeObject());
    }
    else if (m_storage.getObjectByReference(appearanceStream).isStream() && !rect.isEmpty())
    {
        createFormFieldWidget(field, page, appearanceStream, rect);
    }
    else
    {
        createInvisibleFormFieldWidget(field, page);
    }

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("F");
    factory << PDFInteger(PDFAnnotation::Print);
    factory.endDictionaryItem();
    factory.endDictionary();
    mergeTo(field, factory.takeObject());

    const PDFDictionary* catalog = m_storage.getDictionaryFromObject(m_storage.getObjectByReference(getCatalogReference()));
    const PDFObject acroFormObject = catalog->get("AcroForm");
    const PDFDictionary* existingForm = m_storage.getDictionaryFromObject(acroFormObject);
    PDFDictionaryBuilder form = existingForm ? PDFDictionaryBuilder(*existingForm) : PDFDictionaryBuilder();
    const PDFObject fieldsObject = m_storage.getObject(form.get("Fields"));
    PDFArrayBuilder fields = fieldsObject.isArray() ? PDFArrayBuilder(*fieldsObject.getArray()) : PDFArrayBuilder();
    fields.appendItem(PDFObject::createReference(field));
    form.setEntry(PDFInplaceOrMemoryString("Fields"), PDFObject::createArray(std::move(fields)));

    const PDFObject flags = m_storage.getObject(form.get("SigFlags"));
    form.setEntry(PDFInplaceOrMemoryString("SigFlags"), PDFObject::createInteger((flags.isInt() ? flags.getInteger() : 0) | 3));
    if (!existingForm)
    {
        form.setEntry(PDFInplaceOrMemoryString("NeedAppearances"), PDFObject::createBool(false));
    }

    PDFObject updatedForm = PDFObject::createDictionary(std::move(form));
    if (existingForm && acroFormObject.isReference())
    {
        setObject(acroFormObject.getReference(), std::move(updatedForm));
    }
    else
    {
        setCatalogAcroForm(addObject(std::move(updatedForm)));
    }
    return field;
}

QByteArray PDFDocumentBuilder::formatPDFReal(PDFReal value)
{
    // PDF has no NaN and no infinity, one rule of the written numbers
    QByteArray text = std::isfinite(value) ? QByteArray::number(value, 'f', 6) : PDFDocumentWriter::getRealNumberText(value);

    while (text.endsWith('0'))
    {
        text.chop(1);
    }

    if (text.endsWith('.'))
    {
        text.chop(1);
    }

    if (text.isEmpty() || text == "-0")
    {
        text = "0";
    }

    return text;
}

void PDFDocumentBuilder::appendPDFPoint(QByteArray& data, const QPointF& point)
{
    data.append(formatPDFReal(point.x()));
    data.append(' ');
    data.append(formatPDFReal(point.y()));
}

QColor PDFDocumentBuilder::getAnnotationDrawColor(const std::vector<PDFReal>& color, PDFReal opacity)
{
    switch (color.size())
    {
        case 1:
        {
            const PDFReal gray = color.front();
            return QColor::fromRgbF(gray, gray, gray, opacity);
        }

        case 3:
        {
            return QColor::fromRgbF(color[0], color[1], color[2], opacity);
        }

        case 4:
        {
            return QColor::fromCmykF(color[0], color[1], color[2], color[3], opacity);
        }

        default:
            break;
    }

    QColor black(Qt::black);
    black.setAlphaF(opacity);
    return black;
}

QByteArray PDFDocumentBuilder::getBlendModeNameForAppearance(BlendMode blendMode)
{
    const QString blendModeName = PDFBlendModeInfo::getBlendModeName(blendMode);
    if (blendModeName.isEmpty() || blendModeName == "Unknown")
    {
        return "Multiply";
    }

    return blendModeName.toLatin1();
}

void PDFDocumentBuilder::appendHighlightQuadrilateralPath(QByteArray& data, const PDFAnnotationQuadrilaterals::Quadrilateral& quadrilateral)
{
    appendPDFPoint(data, quadrilateral[0]);
    data.append(" m ");
    appendPDFPoint(data, quadrilateral[1]);
    data.append(" l ");
    appendPDFPoint(data, quadrilateral[3]);
    data.append(" l ");
    appendPDFPoint(data, quadrilateral[2]);
    data.append(" l h f\n");
}

PDFFreeTextStyle PDFDocumentBuilder::createDefaultFreeTextStyle(TextAlignment alignment) const
{
    PDFFreeTextStyle style;
    style.textAlignment = alignment;
    return style;
}

QByteArray PDFDocumentBuilder::normalizeFreeTextFontName(QString fontName)
{
    fontName = fontName.simplified();
    if (fontName.isEmpty())
    {
        return "Helvetica";
    }

    const QByteArray utf8 = fontName.toUtf8();
    QByteArray result;
    result.reserve(utf8.size() * 3);

    for (const unsigned char c : utf8)
    {
        const bool allowed = (c >= 'a' && c <= 'z') ||
                             (c >= 'A' && c <= 'Z') ||
                             (c >= '0' && c <= '9') ||
                             c == '-' ||
                             c == '_';
        if (allowed)
        {
            result.append(char(c));
        }
        else
        {
            result.append('#');
            const char* hex = "0123456789ABCDEF";
            result.append(hex[(c >> 4) & 0x0F]);
            result.append(hex[c & 0x0F]);
        }
    }

    return result.isEmpty() ? QByteArray("Helvetica") : result;
}

QString PDFDocumentBuilder::decodeFreeTextFontName(QByteArray fontName)
{
    if (fontName.startsWith('/'))
    {
        fontName.remove(0, 1);
    }

    QByteArray decoded;
    decoded.reserve(fontName.size());

    auto fromHex = [](char c) -> int
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };

    for (int i = 0; i < fontName.size(); ++i)
    {
        if (fontName[i] == '#' && i + 2 < fontName.size())
        {
            const int h1 = fromHex(fontName[i + 1]);
            const int h2 = fromHex(fontName[i + 2]);
            if (h1 >= 0 && h2 >= 0)
            {
                decoded.append(char((h1 << 4) | h2));
                i += 2;
                continue;
            }
        }

        decoded.append(fontName[i]);
    }

    const QString result = QString::fromUtf8(decoded);
    return result.isEmpty() ? QStringLiteral("Helvetica") : result;
}

QByteArray PDFDocumentBuilder::createFreeTextDefaultAppearance(const PDFFreeTextStyle& style)
{
    const QByteArray fontName = normalizeFreeTextFontName(style.fontFamily);
    const PDFReal fontSize = qMax(style.fontSize, PDFReal(1.0));

    QByteArray defaultAppearance;
    defaultAppearance.append('/');
    defaultAppearance.append(fontName);
    defaultAppearance.append(' ');
    defaultAppearance.append(QByteArray::number(fontSize, 'f', 3));
    defaultAppearance.append(" Tf ");

    const QColor color = style.textColor.isValid() ? style.textColor : QColor(Qt::black);
    defaultAppearance.append(QByteArray::number(color.redF(), 'f', 6));
    defaultAppearance.append(' ');
    defaultAppearance.append(QByteArray::number(color.greenF(), 'f', 6));
    defaultAppearance.append(' ');
    defaultAppearance.append(QByteArray::number(color.blueF(), 'f', 6));
    defaultAppearance.append(" rg");

    return defaultAppearance;
}

QRectF PDFDocumentBuilder::resizeFreeTextRectangleToContents(QRectF rectangle,
                                                              const QString& contents,
                                                              const PDFFreeTextStyle& style,
                                                              PDFReal padding) const
{
    rectangle = rectangle.normalized();
    if (!rectangle.isValid())
    {
        return rectangle;
    }

    const QString text = contents.isEmpty() ? QStringLiteral(" ") : contents;

    QFont font(style.fontFamily);
    font.setPixelSize(qMax(int(std::ceil(style.fontSize)), 1));
    QFontMetricsF metrics(font);

    PDFReal maxLineWidth = 0.0;
    const QStringList lines = text.split('\n');
    for (const QString& line : lines)
    {
        maxLineWidth = qMax(maxLineWidth, metrics.horizontalAdvance(line.isEmpty() ? QStringLiteral(" ") : line));
    }

    const PDFReal paddedWidth = qMax<PDFReal>(rectangle.width(), maxLineWidth + 2.0 * padding);
    const PDFReal wrappedWidth = qMax<PDFReal>(paddedWidth - 2.0 * padding, 1.0);
    const QRectF constrainedRect(0.0, 0.0, wrappedWidth, 1000000.0);
    const QRectF textRect = metrics.boundingRect(constrainedRect, int(Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop), text);
    const PDFReal paddedHeight = qMax<PDFReal>(rectangle.height(), textRect.height() + 2.0 * padding);

    rectangle.setSize(QSizeF(paddedWidth, paddedHeight));
    return rectangle;
}

PDFAnnotationDefaultAppearance PDFDocumentBuilder::getDefaultFreeTextAppearance(const PDFDictionary* dictionary)
{
    if (!dictionary)
    {
        return PDFAnnotationDefaultAppearance();
    }

    QByteArray appearanceString;
    const PDFObject& appearanceObject = dictionary->get("DA");
    if (appearanceObject.isString())
    {
        appearanceString = appearanceObject.getString();
    }

    return PDFAnnotationDefaultAppearance::parse(appearanceString);
}

QColor PDFDocumentBuilder::readColorFromPDFObject(const PDFObjectStorage* storage, PDFObject object, QColor defaultColor)
{
    if (object.isArray())
    {
        const PDFArray* array = object.getArray();
        std::vector<PDFReal> components;
        components.reserve(array->getCount());
        for (size_t i = 0; i < array->getCount(); ++i)
        {
            const PDFObject& item = array->getItem(i);
            if (item.isReal())
            {
                components.push_back(item.getReal());
            }
            else if (item.isInt())
            {
                components.push_back(item.getInteger());
            }
            else
            {
                return defaultColor;
            }
        }

        if (components.size() == 3)
        {
            return QColor::fromRgbF(qBound(0.0, components[0], 1.0),
                                    qBound(0.0, components[1], 1.0),
                                    qBound(0.0, components[2], 1.0));
        }
        if (components.size() == 1)
        {
            const PDFReal gray = qBound(0.0, components[0], 1.0);
            return QColor::fromRgbF(gray, gray, gray);
        }
    }

    if (storage)
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        const std::vector<PDFReal> components = loader.readNumberArray(object, { });
        if (components.size() == 3)
        {
            return QColor::fromRgbF(qBound(0.0, components[0], 1.0),
                                    qBound(0.0, components[1], 1.0),
                                    qBound(0.0, components[2], 1.0));
        }
        if (components.size() == 1)
        {
            const PDFReal gray = qBound(0.0, components[0], 1.0);
            return QColor::fromRgbF(gray, gray, gray);
        }
    }

    return defaultColor;
}

PDFObject PDFDocumentBuilder::createPDFColor(const QColor& color)
{
    const QColor effectiveColor = color.isValid() ? color : QColor(Qt::black);
    PDFObjectFactory factory;
    factory << std::initializer_list<PDFReal>{ effectiveColor.redF(), effectiveColor.greenF(), effectiveColor.blueF() };
    return factory.takeObject();
}

void PDFObjectFactory::beginArray()
{
    m_items.emplace_back(ItemType::Array, PDFArrayBuilder());
}

void PDFObjectFactory::endArray()
{
    Item topItem = qMove(m_items.back());
    Q_ASSERT(topItem.type == ItemType::Array);
    m_items.pop_back();
    addObject(PDFObject::createArray(qMove(std::get<PDFArrayBuilder>(topItem.object))));
}

void PDFObjectFactory::beginDictionary()
{
    m_items.emplace_back(ItemType::Dictionary, PDFDictionaryBuilder());
}

void PDFObjectFactory::endDictionary()
{
    Item topItem = qMove(m_items.back());
    Q_ASSERT(topItem.type == ItemType::Dictionary);
    m_items.pop_back();
    addObject(PDFObject::createDictionary(qMove(std::get<PDFDictionaryBuilder>(topItem.object))));
}

void PDFObjectFactory::beginDictionaryItem(const QByteArray& name)
{
    m_items.emplace_back(ItemType::DictionaryItem, name, PDFObject());
}

void PDFObjectFactory::endDictionaryItem()
{
    Item topItem = qMove(m_items.back());
    Q_ASSERT(topItem.type == ItemType::DictionaryItem);
    m_items.pop_back();

    Item& dictionaryItem = m_items.back();
    Q_ASSERT(dictionaryItem.type == ItemType::Dictionary);
    std::get<PDFDictionaryBuilder>(dictionaryItem.object).addEntry(PDFInplaceOrMemoryString(qMove(topItem.itemName)), qMove(std::get<PDFObject>(topItem.object)));
}

PDFObjectFactory& PDFObjectFactory::operator<<(const PDFDestination& destination)
{
    if (!destination.isValid())
    {
        *this << PDFObject();
        return *this;
    }

    if (destination.isNamedDestination())
    {
        *this << WrapName(destination.getName());
    }
    else
    {
        beginArray();

        // Destination
        if (destination.getPageReference().isValid())
        {
            *this << destination.getPageReference();
        }
        else
        {
            *this << destination.getPageIndex();
        }

        // Type
        QByteArray type;

        switch (destination.getDestinationType())
        {
            case DestinationType::XYZ:
                type = "XYZ";
                break;

            case DestinationType::Fit:
                type = "Fit";
                break;

            case DestinationType::FitH:
                type = "FitH";
                break;

            case DestinationType::FitV:
                type = "FitV";
                break;

            case DestinationType::FitR:
                type = "FitR";
                break;

            case DestinationType::FitB:
                type = "FitB";
                break;

            case DestinationType::FitBH:
                type = "FitBH";
                break;

            case DestinationType::FitBV:
                type = "FitBV";
                break;

            default:
                Q_ASSERT(false);
                break;
        }

        *this << WrapName(type);

        auto appendNumberOrNull = [this](PDFReal value)
        {
            if (std::isfinite(value))
            {
                *this << value;
            }
            else
            {
                *this << PDFObject();
            }
        };

        switch (destination.getDestinationType())
        {
            case DestinationType::XYZ:
                appendNumberOrNull(destination.getLeft());
                appendNumberOrNull(destination.getTop());
                appendNumberOrNull(destination.getZoom());
                break;

            case DestinationType::FitH:
                appendNumberOrNull(destination.getTop());
                break;

            case DestinationType::FitV:
                appendNumberOrNull(destination.getLeft());
                break;

            case DestinationType::FitR:
                appendNumberOrNull(destination.getLeft());
                appendNumberOrNull(destination.getBottom());
                appendNumberOrNull(destination.getRight());
                appendNumberOrNull(destination.getTop());
                break;

            case DestinationType::FitBH:
                appendNumberOrNull(destination.getTop());
                break;

            case DestinationType::FitBV:
                appendNumberOrNull(destination.getLeft());
                break;

            default:
                break;
        }

        endArray();
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(FileAttachmentIcon icon)
{
    switch (icon)
    {
        case FileAttachmentIcon::Graph:
            *this << WrapName("Graph");
            break;

        case FileAttachmentIcon::Paperclip:
            *this << WrapName("Paperclip");
            break;

        case FileAttachmentIcon::PushPin:
            *this << WrapName("PushPin");
            break;

        case FileAttachmentIcon::Tag:
            *this << WrapName("Tag");
            break;

        default:
            Q_ASSERT(false);
            break;
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(Stamp stamp)
{
    switch (stamp)
    {
        case Stamp::Approved:
            *this << WrapName("Approved");
            break;

        case Stamp::AsIs:
            *this << WrapName("AsIs");
            break;

        case Stamp::Confidential:
            *this << WrapName("Confidential");
            break;

        case Stamp::Departmental:
            *this << WrapName("Departmental");
            break;

        case Stamp::Draft:
            *this << WrapName("Draft");
            break;

        case Stamp::Experimental:
            *this << WrapName("Experimental");
            break;

        case Stamp::Expired:
            *this << WrapName("Expired");
            break;

        case Stamp::Final:
            *this << WrapName("Final");
            break;

        case Stamp::ForComment:
            *this << WrapName("ForComment");
            break;

        case Stamp::ForPublicRelease:
            *this << WrapName("ForPublicRelease");
            break;

        case Stamp::NotApproved:
            *this << WrapName("NotApproved");
            break;

        case Stamp::NotForPublicRelease:
            *this << WrapName("NotForPublicRelease");
            break;

        case Stamp::Sold:
            *this << WrapName("Sold");
            break;

        case Stamp::TopSecret:
            *this << WrapName("TopSecret");
            break;

        default:
            Q_ASSERT(false);
            break;
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(const PDFObject& object)
{
    addObject(object);
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(AnnotationBorderStyle style)
{
    switch (style)
    {
        case AnnotationBorderStyle::Solid:
            *this << WrapName("S");
            break;

        case AnnotationBorderStyle::Dashed:
            *this << WrapName("D");
            break;

        case AnnotationBorderStyle::Beveled:
            *this << WrapName("B");
            break;

        case AnnotationBorderStyle::Inset:
            *this << WrapName("I");
            break;

        case AnnotationBorderStyle::Underline:
            *this << WrapName("U");
            break;

        default:
            Q_ASSERT(false);
            break;
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(PDFDictionaryBuilder dictionary)
{
    *this << PDFObject::createDictionary(std::move(dictionary));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(const QDateTime& dateTime)
{
    addObject(PDFObject::createString(PDFEncoding::convertDateTimeToString(dateTime)));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(const QPointF& point)
{
    *this << point.x();
    *this << point.y();
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(AnnotationLineEnding lineEnding)
{
    switch (lineEnding)
    {
        case AnnotationLineEnding::Square:
            *this << WrapName("Square");
            break;

        case AnnotationLineEnding::Circle:
            *this << WrapName("Circle");
            break;

        case AnnotationLineEnding::Diamond:
            *this << WrapName("Diamond");
            break;

        case AnnotationLineEnding::OpenArrow:
            *this << WrapName("OpenArrow");
            break;

        case AnnotationLineEnding::ClosedArrow:
            *this << WrapName("ClosedArrow");
            break;

        case AnnotationLineEnding::Butt:
            *this << WrapName("Butt");
            break;

        case AnnotationLineEnding::ROpenArrow:
            *this << WrapName("ROpenArrow");
            break;

        case AnnotationLineEnding::RClosedArrow:
            *this << WrapName("RClosedArrow");
            break;

        case AnnotationLineEnding::Slash:
            *this << WrapName("Slash");
            break;

        case AnnotationLineEnding::None:
        default:
            *this << WrapName("None");
            break;
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(WrapString string)
{
    addObject(PDFObject::createString(qMove(string.string)));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(WrapFreeTextAlignment alignment)
{
    if (alignment.alignment.testFlag(Qt::AlignLeft))
    {
        *this << 0;
    }
    else if (alignment.alignment.testFlag(Qt::AlignHCenter))
    {
        *this << 1;
    }
    else if (alignment.alignment.testFlag(Qt::AlignRight))
    {
        *this << 2;
    }
    else
    {
        // Default is left alignment
        *this << 0;
    }
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(LinkHighlightMode mode)
{
    switch (mode)
    {
        case LinkHighlightMode::None:
        {
            *this << WrapName("N");
            break;
        }

        case LinkHighlightMode::Invert:
        {
            *this << WrapName("I");
            break;
        }

        case LinkHighlightMode::Outline:
        {
            *this << WrapName("O");
            break;
        }

        case LinkHighlightMode::Push:
        {
            *this << WrapName("P");
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(TextAnnotationIcon icon)
{
    switch (icon)
    {
        case TextAnnotationIcon::Comment:
        {
            *this << WrapName("Comment");
            break;
        }

        case TextAnnotationIcon::Help:
        {
            *this << WrapName("Help");
            break;
        }

        case TextAnnotationIcon::Insert:
        {
            *this << WrapName("Insert");
            break;
        }

        case TextAnnotationIcon::Key:
        {
            *this << WrapName("Key");
            break;
        }

        case TextAnnotationIcon::NewParagraph:
        {
            *this << WrapName("NewParagraph");
            break;
        }

        case TextAnnotationIcon::Note:
        {
            *this << WrapName("Note");
            break;
        }

        case TextAnnotationIcon::Paragraph:
        {
            *this << WrapName("Paragraph");
            break;
        }

        default:
        {
            Q_ASSERT(false);
        }
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(PageRotation pageRotation)
{
    switch (pageRotation)
    {
        case pdf::PageRotation::None:
            *this << PDFInteger(0);
            break;
        case pdf::PageRotation::Rotate90:
            *this << PDFInteger(90);
            break;
        case pdf::PageRotation::Rotate180:
            *this << PDFInteger(180);
            break;
        case pdf::PageRotation::Rotate270:
            *this << PDFInteger(270);
            break;

        default:
            Q_ASSERT(false);
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(WrapEmptyArray)
{
    beginArray();
    endArray();
    return *this;
}

PDFObject PDFObjectFactory::createTextString(QString textString)
{
    if (!PDFEncoding::canConvertToEncoding(textString, PDFEncoding::Encoding::PDFDoc, nullptr))
    {
        // Use unicode encoding
        QByteArray ba;

        {
            QTextStream textStream(&ba, QIODevice::WriteOnly);
            textStream.setEncoding(QStringConverter::Utf16BE);
            textStream.setGenerateByteOrderMark(true);
            textStream << textString;
        }

        return PDFObject::createString(qMove(ba));
    }
    else
    {
        // Use PDF document encoding
        return PDFObject::createString(PDFEncoding::convertToEncoding(textString, PDFEncoding::Encoding::PDFDoc));
    }
}

PDFObjectFactory& PDFObjectFactory::operator<<(QString textString)
{
    addObject(createTextString(textString));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(WrapAnnotationColor color)
{
    if (color.color.isValid())
    {
        // Jakub Melka: we will decide, if we have gray/rgb/cmyk color
        QColor value = color.color;
        if (value.spec() == QColor::Cmyk)
        {
            *this << std::initializer_list<PDFReal>{ value.cyanF(), value.magentaF(), value.yellowF(), value.blackF() };
        }
        else if (qIsGray(value.rgb()))
        {
            *this << std::initializer_list<PDFReal>{ value.redF() };
        }
        else
        {
            *this << std::initializer_list<PDFReal>{ value.redF(), value.greenF(), value.blueF() };
        }
    }
    else
    {
        addObject(PDFObject::createNull());
    }

    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(WrapCurrentDateTime)
{
    addObject(PDFObject::createString(PDFEncoding::convertDateTimeToString(QDateTime::currentDateTime())));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(const QRectF& value)
{
    *this << std::initializer_list<PDFReal>{ value.left(), value.top(), value.right(), value.bottom() };
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(int value)
{
    *this << PDFInteger(value);
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(PDFFormSubmitFlags flags)
{
    *this << PDFInteger(flags);
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(WrapName wrapName)
{
    addObject(PDFObject::createName(qMove(wrapName.name)));
    return *this;
}

PDFObject PDFObjectFactory::takeObject()
{
    Q_ASSERT(m_items.size() == 1);
    Q_ASSERT(m_items.back().type == ItemType::Object);
    PDFObject result = qMove(std::get<PDFObject>(m_items.back().object));
    m_items.clear();
    return result;
}

void PDFObjectFactory::addObject(PDFObject object)
{
    if (m_items.empty())
    {
        m_items.emplace_back(ItemType::Object, qMove(object));
        return;
    }

    Item& topItem = m_items.back();
    switch (topItem.type)
    {
        case ItemType::Object:
            // Just override the object
            topItem.object = qMove(object);
            break;

        case ItemType::Dictionary:
            // Do not do anything - we are inside dictionary
            break;

        case ItemType::DictionaryItem:
            // Add item to dictionary item
            topItem.object = qMove(object);
            break;

        case ItemType::Array:
            std::get<PDFArrayBuilder>(topItem.object).appendItem(qMove(object));
            break;

        default:
            Q_ASSERT(false);
            break;
    }
}

PDFObjectFactory& PDFObjectFactory::operator<<(std::nullptr_t)
{
    addObject(PDFObject::createNull());
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(bool value)
{
    addObject(PDFObject::createBool(value));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(PDFReal value)
{
    addObject(PDFObject::createReal(value));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(PDFInteger value)
{
    addObject(PDFObject::createInteger(value));
    return *this;
}

PDFObjectFactory& PDFObjectFactory::operator<<(PDFObjectReference value)
{
    addObject(PDFObject::createReference(value));
    return *this;
}

PDFDocumentBuilder::PDFDocumentBuilder() :
    m_version(1, 7)
{
    createDocument();
}

PDFDocumentBuilder::PDFDocumentBuilder(const PDFDocument* document) :
    m_storage(document->getStorage()),
    m_version(document->getInfo()->version)
{

}

PDFDocumentBuilder::PDFDocumentBuilder(const PDFObjectStorage& storage, PDFVersion version) :
    m_storage(storage),
    m_version(version)
{

}

void PDFDocumentBuilder::reset()
{
    *this = PDFDocumentBuilder();
}

void PDFDocumentBuilder::createDocument()
{
    if (!m_storage.getObjects().empty())
    {
        reset();
    }

    addObject(PDFObject::createNull());
    PDFObjectReference catalog = createCatalog();
    PDFObject trailerDictionary = createTrailerDictionary(catalog);
    m_storage.updateTrailerDictionary(trailerDictionary);
    m_storage.setSecurityHandler(PDFSecurityHandlerPointer(new PDFNoneSecurityHandler()));
}

void PDFDocumentBuilder::setDocument(const PDFDocument* document)
{
    m_storage = document->getStorage();
    m_version = document->getInfo()->version;
}

PDFDocument PDFDocumentBuilder::build()
{
    updateTrailerDictionary(m_storage.getObjects().size());
    return PDFDocument(PDFObjectStorage(m_storage), m_version, QByteArray());
}

void PDFDocumentBuilder::replaceObjectsByReferences(PDFDictionaryBuilder& dictionary)
{
    for (size_t i = 0; i < dictionary.getCount(); ++i)
    {
        const PDFObject& object = dictionary.getValue(i);
        if (!object.isReference())
        {
            auto key = dictionary.getKey(i);
            dictionary.setEntry(key, PDFObject::createReference(addObject(replaceNestedStreamsByReferences(object))));
        }
    }
}

PDFObject PDFDocumentBuilder::replaceNestedStreamsByReferences(const PDFObject& object)
{
    auto processChild = [this](const PDFObject& child) -> PDFObject
    {
        if (child.isStream())
        {
            return PDFObject::createReference(addObject(replaceNestedStreamsByReferences(child)));
        }

        if (child.isDictionary() || child.isArray())
        {
            return replaceNestedStreamsByReferences(child);
        }

        return child;
    };

    switch (object.getType())
    {
        case PDFObject::Type::Dictionary:
        {
            const PDFDictionary* dictionary = object.getDictionary();
            std::vector<PDFDictionary::DictionaryEntry> entries;
            entries.reserve(dictionary->getCount());
            for (size_t i = 0; i < dictionary->getCount(); ++i)
            {
                entries.emplace_back(dictionary->getKey(i), processChild(dictionary->getValue(i)));
            }
            return PDFObject::createDictionary(qMove(entries));
        }

        case PDFObject::Type::Array:
        {
            const PDFArray* array = object.getArray();
            std::vector<PDFObject> items;
            items.reserve(array->getCount());
            for (size_t i = 0; i < array->getCount(); ++i)
            {
                items.emplace_back(processChild(array->getItem(i)));
            }
            return PDFObject::createArray(qMove(items));
        }

        case PDFObject::Type::Stream:
        {
            const PDFStream* stream = object.getStream();
            PDFObject processedDictionary = replaceNestedStreamsByReferences(PDFObject::createDictionary(PDFDictionaryBuilder(*stream->getDictionary())));
            Q_ASSERT(processedDictionary.isDictionary());
            return PDFObject::createStream(PDFStream(PDFDictionaryBuilder(*processedDictionary.getDictionary()), QByteArray(*stream->getContent())));
        }

        default:
            return object;
    }
}

QByteArray PDFDocumentBuilder::getDecodedStream(const PDFStream* stream) const
{
    return m_storage.getDecodedStream(stream);
}

std::array<PDFReal, 4> PDFDocumentBuilder::getAnnotationReductionRectangle(const QRectF& boundingRect, const QRectF& innerRect) const
{
    // Jakub Melka: the differences are stored in the order left, bottom, right, top
    // of the PDF coordinate system. The rectangles are in the page space, where the
    // y axis points upwards, so QRectF::top() is the bottom edge and QRectF::bottom()
    // is the top edge (the same convention is used, when the entry RD is parsed).
    return { qAbs(innerRect.left() - boundingRect.left()), qAbs(innerRect.top() - boundingRect.top()), qAbs(boundingRect.right() - innerRect.right()), qAbs(boundingRect.bottom() - innerRect.bottom()) };
}

PDFPageContentStreamBuilder::PDFPageContentStreamBuilder(PDFDocumentBuilder* builder,
                                                         PDFContentStreamBuilder::CoordinateSystem coordinateSystem,
                                                         Mode mode) :
    m_documentBuilder(builder),
    m_contentStreamBuilder(nullptr),
    m_coordinateSystem(coordinateSystem),
    m_mode(mode)
{

}

QPainter* PDFPageContentStreamBuilder::begin(PDFObjectReference page)
{
    if (m_contentStreamBuilder)
    {
        // Invalid call to begin function
        return nullptr;
    }

    const PDFObjectStorage* storage = m_documentBuilder->getStorage();
    const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(storage->getObject(page));
    if (!pageDictionary)
    {
        return nullptr;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    QRectF mediaBox = loader.readRectangle(pageDictionary->get("MediaBox"), QRectF());
    if (!mediaBox.isValid())
    {
        return nullptr;
    }

    m_pageReference = page;
    m_contentStreamBuilder = new PDFContentStreamBuilder(mediaBox.size(), m_coordinateSystem);
    return m_contentStreamBuilder->begin();
}

QPainter* PDFPageContentStreamBuilder::beginNewPage(QRectF mediaBox)
{
    return begin(m_documentBuilder->appendPage(mediaBox));
}

void PDFPageContentStreamBuilder::end(QPainter* painter)
{
    if (!m_contentStreamBuilder)
    {
        return;
    }

    PDFContentStreamBuilder::ContentStream contentStream = m_contentStreamBuilder->end(painter);

    delete m_contentStreamBuilder;
    m_contentStreamBuilder = nullptr;

    // Update page's content stream

    std::vector<PDFObject> copiedObjects = m_documentBuilder->copyFrom({ contentStream.resources, contentStream.contents }, contentStream.document.getStorage(), true);
    Q_ASSERT(copiedObjects.size() == 2);

    PDFObjectReference resourcesReference = copiedObjects[0].getReference();
    PDFObjectReference contentsReference = copiedObjects[1].getReference();

    if (m_mode == Mode::Replace)
    {
        PDFObjectFactory pageUpdateFactory;

        pageUpdateFactory.beginDictionary();

        pageUpdateFactory.beginDictionaryItem("Contents");
        pageUpdateFactory << contentsReference;
        pageUpdateFactory.endDictionaryItem();

        pageUpdateFactory.beginDictionaryItem("Resources");
        pageUpdateFactory << resourcesReference;
        pageUpdateFactory.endDictionaryItem();

        pageUpdateFactory.endDictionary();

        m_documentBuilder->mergeTo(m_pageReference, pageUpdateFactory.takeObject());
    }
    else
    {
        std::vector<PDFObjectReference> contentReferences;
        PDFObject pageObject = m_documentBuilder->getObjectByReference(m_pageReference);

        if (pageObject.isDictionary())
        {
            const PDFDictionary* pageDictionary = pageObject.getDictionary();
            const PDFObject& oldContents = pageDictionary->get("Contents");
            const PDFObject& oldContentsObject = m_documentBuilder->getObject(oldContents);

            if (oldContentsObject.isStream())
            {
                if (oldContents.isReference())
                {
                    contentReferences.push_back(oldContents.getReference());
                }
            }
            else if (oldContentsObject.isArray())
            {
                const PDFArray* contentsArray = oldContentsObject.getArray();
                for (const PDFObject& object : *contentsArray)
                {
                    if (object.isReference())
                    {
                        contentReferences.push_back(object.getReference());
                    }
                }
            }

            PDFObject oldResourcesObject = getPageResources(pageDictionary);
            oldResourcesObject = removeDictionaryReferencesFromResources(oldResourcesObject);
            replaceResources(contentsReference, resourcesReference, oldResourcesObject);

            // A page without resources (a new empty page) keeps the resources of the new content
            // as they are: a merge with a null object would replace them by null (the fonts of a
            // text placed after an empty content were lost, P4 of step 4 of phase 2)
            if (oldResourcesObject.isDictionary())
            {
                m_documentBuilder->mergeTo(resourcesReference, oldResourcesObject);
            }
        }

        switch (m_mode)
        {
            case Mode::PlaceBefore:
                contentReferences.insert(contentReferences.begin(), contentsReference);
                break;

            case Mode::PlaceAfter:
                contentReferences.push_back(contentsReference);
                break;

            default:
                Q_ASSERT(false);
                break;
        }

        PDFObjectFactory pageUpdateFactory;

        pageUpdateFactory.beginDictionary();

        pageUpdateFactory.beginDictionaryItem("Contents");
        pageUpdateFactory << contentReferences;
        pageUpdateFactory.endDictionaryItem();

        pageUpdateFactory.beginDictionaryItem("Resources");
        pageUpdateFactory << resourcesReference;
        pageUpdateFactory.endDictionaryItem();

        pageUpdateFactory.endDictionary();

        m_documentBuilder->mergeTo(m_pageReference, pageUpdateFactory.takeObject());
    }
}

PDFObject PDFPageContentStreamBuilder::getPageResources(const PDFDictionary* pageDictionary) const
{
    // /Resources is inheritable (Table 31): the nearest node of the page tree, which has it. One
    // walk with a visited set and a depth limit: a cycle of /Parent ends at the second visit.
    PDFObjectWalk walk(PDFObjectWalk::DEFAULT_MAXIMUM_DEPTH);
    const PDFDictionary* node = pageDictionary;
    for (int depth = 0; node; ++depth)
    {
        const PDFObject resources = m_documentBuilder->getObject(node->get("Resources"));
        if (resources.isDictionary())
        {
            return resources;
        }

        const PDFObject& parent = node->get("Parent");
        if (!parent.isReference() || !walk.enter(parent, depth + 1))
        {
            break;
        }
        node = m_documentBuilder->getDictionaryFromObject(m_documentBuilder->getObject(parent));
    }
    return PDFObject();
}

PDFObject PDFPageContentStreamBuilder::removeDictionaryReferencesFromResources(PDFObject resources)
{
    PDFObjectFactory resourcesBuilder;

    resources = m_documentBuilder->getObject(resources);
    if (resources.isDictionary())
    {
        resourcesBuilder.beginDictionary();

        const PDFDictionary* resourcesDictionary = resources.getDictionary();
        const size_t count = resourcesDictionary->getCount();
        for (size_t i = 0; i < count; ++i)
        {
            PDFObject object = m_documentBuilder->getObject(resourcesDictionary->getValue(i));

            if (object.isNull())
            {
                continue;
            }

            resourcesBuilder.beginDictionaryItem(resourcesDictionary->getKey(i).getString());
            resourcesBuilder << object;
            resourcesBuilder.endDictionaryItem();
        }

        resourcesBuilder.endDictionary();
        resources = resourcesBuilder.takeObject();
    }

    return resources;
}

void PDFPageContentStreamBuilder::replaceResources(PDFObjectReference contentStreamReference,
                                                   PDFObjectReference resourcesReference,
                                                   PDFObject oldResources)
{
    PDFObject newResources = m_documentBuilder->getObjectByReference(resourcesReference);
    oldResources = m_documentBuilder->getObject(oldResources);
    PDFObject contentStreamObject = m_documentBuilder->getObjectByReference(contentStreamReference);

    std::vector<std::pair<QByteArray, QByteArray>> renamings;

    if (oldResources.isDictionary() && newResources.isDictionary())
    {
        PDFObjectFactory renamedResourcesDictionary;

        renamedResourcesDictionary.beginDictionary();

        const PDFDictionary* oldResourcesDictionary = oldResources.getDictionary();
        const PDFDictionary* newResourcesDictionary = newResources.getDictionary();
        const size_t count = newResourcesDictionary->getCount();
        for (size_t i = 0; i < count; ++i)
        {
            const PDFInplaceOrMemoryString& key = newResourcesDictionary->getKey(i);
            QByteArray keyString = key.getString();

            // Process current resource key
            renamedResourcesDictionary.beginDictionaryItem(keyString);

            if (oldResourcesDictionary->hasKey(keyString))
            {
                const PDFObject& newResourcesSubdictionaryObject = m_documentBuilder->getObject(newResourcesDictionary->getValue(i));
                const PDFObject& oldResourcesSubdictionaryObject = m_documentBuilder->getObject(oldResourcesDictionary->get(keyString));
                if (oldResourcesSubdictionaryObject.isDictionary() && newResourcesSubdictionaryObject.isDictionary())
                {
                    // Jakub Melka: Rename items, which are in both dictionaries
                    const PDFDictionary* oldSd = oldResourcesSubdictionaryObject.getDictionary();
                    const PDFDictionary* newSd = newResourcesSubdictionaryObject.getDictionary();

                    renamedResourcesDictionary.beginDictionary();

                    const size_t subcount = newSd->getCount();
                    for (size_t j = 0; j < subcount; ++j)
                    {
                        const PDFInplaceOrMemoryString& subkey = newSd->getKey(j);
                        QByteArray subkeyString = subkey.getString();
                        if (oldSd->hasKey(subkeyString))
                        {
                            // Jakub Melka: we must rename the item
                            QByteArray newSubkeyString = subkeyString;
                            int k = 0;
                            while (oldSd->hasKey(newSubkeyString))
                            {
                                newSubkeyString = subkeyString + "_" + QByteArray::number(++k);
                            }
                            renamings.emplace_back(std::make_pair(subkeyString, newSubkeyString));
                            subkeyString = newSubkeyString;
                        }

                        renamedResourcesDictionary.beginDictionaryItem(subkeyString);
                        renamedResourcesDictionary << newSd->getValue(j);
                        renamedResourcesDictionary.endDictionaryItem();
                    }

                    renamedResourcesDictionary.endDictionary();
                }
                else
                {
                    renamedResourcesDictionary << newResourcesDictionary->getValue(i);
                }
            }
            else
            {
                renamedResourcesDictionary << newResourcesDictionary->getValue(i);
            }

            renamedResourcesDictionary.endDictionaryItem();
        }

        renamedResourcesDictionary.endDictionary();
        m_documentBuilder->setObject(resourcesReference, renamedResourcesDictionary.takeObject());
    }

    if (contentStreamObject.isStream())
    {
        QByteArray decodedStream = m_documentBuilder->getDecodedStream(contentStreamObject.getStream());
        decodedStream = decodedStream.trimmed();

        // Append save/restore state
        if (!decodedStream.startsWith("q "))
        {
            decodedStream.prepend("q ");
            decodedStream.append(" Q");
        }

        // Replace all occurences in the stream
        for (const auto& item : renamings)
        {
            QByteArray oldName = item.first;
            QByteArray newName = item.second;

            oldName.prepend('/');
            newName.prepend('/');

            int currentPos = 0;
            int oldNameIndex = decodedStream.indexOf(oldName, currentPos);
            while (oldNameIndex != -1)
            {
                const int whiteSpacePosition = oldNameIndex + oldName.size();
                if (whiteSpacePosition < decodedStream.size() && !PDFLexicalAnalyzer::isWhitespace(decodedStream[whiteSpacePosition]))
                {
                    currentPos = oldNameIndex + 1;
                    oldNameIndex = decodedStream.indexOf(oldName, currentPos);
                    continue;
                }

                decodedStream.replace(oldNameIndex, oldName.length(), newName);
                currentPos = oldNameIndex + 1;
                oldNameIndex = decodedStream.indexOf(oldName, currentPos);
            }
        }

        PDFArrayBuilder array;
        array.appendItem(PDFObject::createName("FlateDecode"));

        // Compress the content stream
        QByteArray compressedData = PDFFlateDecodeFilter::compress(decodedStream);
        PDFDictionaryBuilder updatedDictionary(*contentStreamObject.getStream()->getDictionary());
        updatedDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(compressedData.size()));
        updatedDictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createArray(qMove(array)));
        PDFObject newContentStream = PDFObject::createStream(PDFStream(qMove(updatedDictionary), qMove(compressedData)));
        m_documentBuilder->setObject(contentStreamReference, std::move(newContentStream));
    }
}

void PDFDocumentBuilder::updateAnnotationAppearanceStreams(PDFObjectReference annotationReference, bool missingOnly)
{
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&m_storage, annotationReference);
    if (!annotation)
    {
        return;
    }

    if (const PDFHighlightAnnotation* highlightAnnotation = dynamic_cast<const PDFHighlightAnnotation*>(annotation.data()))
    {
        // Generate highlight appearance stream manually, so BM/opacity is explicit
        // and consistent in external viewers.
        if (updateHighlightAnnotationAppearanceStream(annotationReference, highlightAnnotation))
        {
            return;
        }
    }

    // Jakub Melka: the entry P of the annotation is optional, so the page
    // is searched in the page tree, if the annotation does not refer to it.
    const PDFDictionary* pageDictionary = m_storage.getDictionaryFromObject(m_storage.getObject(annotation->getPageReference()));
    if (!pageDictionary)
    {
        pageDictionary = m_storage.getDictionaryFromObject(m_storage.getObject(PDFAnnotationManipulator::findAnnotationPage(&m_storage, annotationReference)));
    }

    // The media box is inheritable, so it can be defined by a node
    // of the page tree instead of the page itself.
    PDFDocumentDataLoaderDecorator loader(&m_storage);
    QRectF mediaBox;
    std::set<const PDFDictionary*> visitedNodes;
    while (pageDictionary && !mediaBox.isValid() && visitedNodes.insert(pageDictionary).second)
    {
        mediaBox = loader.readRectangle(pageDictionary->get("MediaBox"), QRectF());
        pageDictionary = m_storage.getDictionaryFromObject(pageDictionary->get("Parent"));
    }

    if (!mediaBox.isValid())
    {
        return;
    }

    std::vector<PDFAppeareanceStreams::Key> keys = annotation->getDrawKeys(m_formManager);
    if (missingOnly)
    {
        const std::vector<PDFAppeareanceStreams::Key> existingKeys = annotation->getAppearanceStreams().getAppearanceKeys();
        keys.erase(std::remove_if(keys.begin(), keys.end(), [&existingKeys](const PDFAppeareanceStreams::Key& key) { return std::find(existingKeys.cbegin(), existingKeys.cend(), key) != existingKeys.cend(); }), keys.end());
    }

    std::map<PDFAppeareanceStreams::Key, PDFObjectReference> appearanceStreams;
    const QByteArray blendModeName = getAppearanceStreamBlendMode(annotationReference);

    QRectF boundingRectangle;
    for (const PDFAppeareanceStreams::Key& key : keys)
    {
        PDFContentStreamBuilder builder(mediaBox.size(), PDFContentStreamBuilder::CoordinateSystem::PDF);

        AnnotationDrawParameters parameters;
        parameters.annotation = annotation.data();
        parameters.key = key;
        parameters.painter = builder.begin();
        parameters.formManager = m_formManager;
        annotation->draw(parameters);
        PDFContentStreamBuilder::ContentStream contentStream = builder.end(parameters.painter);

        if (!parameters.boundingRectangle.isValid() || !contentStream.pageObject.isValid())
        {
            // Invalid stream, do nothing
            continue;
        }

        boundingRectangle = boundingRectangle.united(parameters.boundingRectangle);

        const PDFObjectReference formReference = createAppearanceStream(contentStream, parameters.boundingRectangle);
        if (!formReference.isValid())
        {
            continue;
        }

        if (!blendModeName.isEmpty())
        {
            const PDFDictionary* formDictionary = getDictionaryFromObject(getObjectByReference(formReference));
            const PDFObject resources = formDictionary ? formDictionary->get("Resources") : PDFObject();
            setAppearanceStreamBlendMode(formReference, resources.isReference() ? resources.getReference() : PDFObjectReference(), blendModeName);
        }
        appearanceStreams[key] = formReference;
    }

    if (!appearanceStreams.empty())
    {
        PDFObjectFactory asDictionaryFactory;
        asDictionaryFactory.beginDictionary();

        auto it = appearanceStreams.cbegin();
        while (it != appearanceStreams.cend())
        {
            const PDFAppeareanceStreams::Key& key = it->first;

            auto itEnd = std::next(it);
            while (itEnd != appearanceStreams.cend() && itEnd->first.first == key.first)
            {
                ++itEnd;
            }

            QByteArray name;
            switch (key.first)
            {
                case PDFAppeareanceStreams::Appearance::Normal:
                    name = "N";
                    break;
                case PDFAppeareanceStreams::Appearance::Rollover:
                    name = "R";
                    break;
                case PDFAppeareanceStreams::Appearance::Down:
                    name = "D";
                    break;

                default:
                    Q_ASSERT(false);
                    break;
            }

            asDictionaryFactory.beginDictionaryItem(name);
            const size_t streamCount = std::distance(it, itEnd);
            if (streamCount == 1 && it->first.second.isEmpty())
            {
                // Single appearance stream without the appearance state. Stream of the appearance
                // state is always written to the dictionary of the states, so its name is not lost
                // and it is merged with the streams of the other states of the annotation.
                asDictionaryFactory << it->second;
            }
            else
            {
                asDictionaryFactory.beginDictionary();
                for (; it != itEnd; ++it)
                {
                    asDictionaryFactory.beginDictionaryItem(it->first.second);
                    asDictionaryFactory << it->second;
                    asDictionaryFactory.endDictionaryItem();
                }
                asDictionaryFactory.endDictionary();
            }
            asDictionaryFactory.endDictionaryItem();

            it = itEnd;
        }

        asDictionaryFactory.endDictionary();

        PDFObjectFactory annotationFactory;
        annotationFactory.beginDictionary();

        annotationFactory.beginDictionaryItem("Rect");
        annotationFactory << boundingRectangle;
        annotationFactory.endDictionaryItem();

        annotationFactory.beginDictionaryItem("AP");
        annotationFactory << asDictionaryFactory.takeObject();
        annotationFactory.endDictionaryItem();

        annotationFactory.endDictionary();

        mergeTo(annotationReference, annotationFactory.takeObject());
    }
}

QByteArray PDFDocumentBuilder::getAppearanceStreamBlendMode(PDFObjectReference annotationReference) const
{
    const PDFDictionary* annotationDictionary = getDictionaryFromObject(getObjectByReference(annotationReference));
    if (!annotationDictionary)
    {
        return QByteArray();
    }

    const QByteArray name = PDFAnnotationPropertyEditor::readBlendMode(&m_storage, annotationDictionary->get("BM"));
    const BlendMode blendMode = PDFBlendModeInfo::getBlendMode(name);
    if (blendMode == BlendMode::Invalid || blendMode == BlendMode::Normal || blendMode == BlendMode::Compatible)
    {
        return QByteArray();
    }
    return name;
}

PDFObjectReference PDFDocumentBuilder::createAppearanceStream(const PDFContentStreamBuilder::ContentStream& contentStream, const QRectF& boundingBox)
{
    if (!contentStream.pageObject.isValid() || !boundingBox.isValid())
    {
        return PDFObjectReference();
    }

    std::vector<PDFObject> copiedObjects = copyFrom({ contentStream.resources, contentStream.contents }, contentStream.document.getStorage(), true);
    if (copiedObjects.size() != 2 || !copiedObjects[1].isReference())
    {
        return PDFObjectReference();
    }

    const PDFObjectReference formReference = copiedObjects[1].getReference();

    // The form XObject of the appearance (8.10.2, Table 93)
    PDFObjectFactory formFactory;
    formFactory.beginDictionary();
    formFactory.beginDictionaryItem("Type");
    formFactory << WrapName("XObject");
    formFactory.endDictionaryItem();
    formFactory.beginDictionaryItem("Subtype");
    formFactory << WrapName("Form");
    formFactory.endDictionaryItem();
    formFactory.beginDictionaryItem("BBox");
    formFactory << boundingBox;
    formFactory.endDictionaryItem();
    formFactory.beginDictionaryItem("Resources");
    formFactory << copiedObjects[0];
    formFactory.endDictionaryItem();
    formFactory.endDictionary();
    mergeTo(formReference, formFactory.takeObject());
    return formReference;
}

PDFObjectReference PDFDocumentBuilder::addObjectStructureElement(PDFObjectReference object, PDFObjectReference page, const QByteArray& structureType)
{
    const PDFDictionary* catalog = getDictionaryFromObject(getObjectByReference(getCatalogReference()));
    const PDFObject rootObject = catalog ? catalog->get("StructTreeRoot") : PDFObject();
    const PDFDictionary* root = getDictionaryFromObject(rootObject);
    if (!root || !rootObject.isReference() || !object.isValid())
    {
        return PDFObjectReference();
    }
    const PDFObjectReference rootReference = rootObject.getReference();

    // The new key: after every key of the tree and /ParentTreeNextKey (14.7.5.4)
    PDFInteger key = 0;
    const PDFObject nextKey = getObject(root->get("ParentTreeNextKey"));
    if (nextKey.isInt())
    {
        key = qMax<PDFInteger>(0, nextKey.getInteger());
    }
    for (const auto& [entryKey, value] : PDFObjectUtils::readNumberTree(&m_storage, root->get("ParentTree")))
    {
        Q_UNUSED(value);
        key = qMax(key, entryKey + 1);
    }

    // The parent: the only top element of the tree (/Document), else the root itself
    PDFObjectReference parentReference = rootReference;
    const PDFObject& kids = root->get("K");
    if (kids.isReference())
    {
        const PDFDictionary* kid = getDictionaryFromObject(getObject(kids));
        const PDFObject& type = kid ? kid->get("Type") : PDFObject();
        if (kid && (type.isNull() || (type.isName() && type.getString() == "StructElem")) && kid->get("S").isName())
        {
            parentReference = kids.getReference();
        }
    }

    PDFObjectFactory objectReference;
    objectReference.beginDictionary();
    objectReference.beginDictionaryItem("Type");
    objectReference << WrapName("OBJR");
    objectReference.endDictionaryItem();
    objectReference.beginDictionaryItem("Obj");
    objectReference << object;
    objectReference.endDictionaryItem();
    objectReference.beginDictionaryItem("Pg");
    objectReference << page;
    objectReference.endDictionaryItem();
    objectReference.endDictionary();

    PDFDictionaryBuilder element;
    element.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("StructElem"));
    element.addEntry(PDFInplaceOrMemoryString("S"), PDFObject::createName(structureType));
    element.addEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(parentReference));
    element.addEntry(PDFInplaceOrMemoryString("Pg"), PDFObject::createReference(page));
    element.addEntry(PDFInplaceOrMemoryString("K"), objectReference.takeObject());
    const PDFObjectReference elementReference = addObject(PDFObject::createDictionary(std::move(element)));

    // The element is the last kid of its parent
    const PDFDictionary* parent = getDictionaryFromObject(getObjectByReference(parentReference));
    PDFDictionaryBuilder updatedParent(*parent);
    const PDFObject parentKids = getObject(parent->get("K"));
    PDFArrayBuilder newKids;
    if (parentKids.isArray())
    {
        newKids = PDFArrayBuilder(*parentKids.getArray());
    }
    else if (!parent->get("K").isNull())
    {
        newKids.appendItem(parent->get("K"));
    }
    newKids.appendItem(PDFObject::createReference(elementReference));
    updatedParent.setEntry(PDFInplaceOrMemoryString("K"), PDFObject::createArray(std::move(newKids)));
    setObject(parentReference, PDFObject::createDictionary(std::move(updatedParent)));

    // /ParentTree: the key goes after every key - into the leaf of the root, or a new last kid
    const PDFDictionary* updatedRoot = getDictionaryFromObject(getObjectByReference(rootReference));
    PDFDictionaryBuilder rootBuilder(*updatedRoot);
    const PDFObject parentTreeObject = updatedRoot->get("ParentTree");
    const PDFDictionary* parentTree = getDictionaryFromObject(parentTreeObject);
    const PDFObject newEntry[2] = { PDFObject::createInteger(key), PDFObject::createReference(elementReference) };

    PDFDictionaryBuilder tree = parentTree ? PDFDictionaryBuilder(*parentTree) : PDFDictionaryBuilder();
    const PDFObject treeKids = parentTree ? getObject(parentTree->get("Kids")) : PDFObject();
    if (treeKids.isArray())
    {
        PDFDictionaryBuilder leaf;
        leaf.addEntry(PDFInplaceOrMemoryString("Limits"), PDFObject::createArray(PDFArrayBuilder(std::vector<PDFObject>{ PDFObject::createInteger(key), PDFObject::createInteger(key) })));
        leaf.addEntry(PDFInplaceOrMemoryString("Nums"), PDFObject::createArray(PDFArrayBuilder(std::vector<PDFObject>{ newEntry[0], newEntry[1] })));
        PDFArrayBuilder kidsBuilder(*treeKids.getArray());
        kidsBuilder.appendItem(PDFObject::createReference(addObject(PDFObject::createDictionary(std::move(leaf)))));
        tree.setEntry(PDFInplaceOrMemoryString("Kids"), PDFObject::createArray(std::move(kidsBuilder)));
    }
    else
    {
        const PDFObject nums = parentTree ? getObject(parentTree->get("Nums")) : PDFObject();
        PDFArrayBuilder numsBuilder = nums.isArray() ? PDFArrayBuilder(*nums.getArray()) : PDFArrayBuilder();
        numsBuilder.appendItem(newEntry[0]);
        numsBuilder.appendItem(newEntry[1]);
        tree.setEntry(PDFInplaceOrMemoryString("Nums"), PDFObject::createArray(std::move(numsBuilder)));
    }

    if (parentTreeObject.isReference())
    {
        setObject(parentTreeObject.getReference(), PDFObject::createDictionary(std::move(tree)));
    }
    else
    {
        rootBuilder.setEntry(PDFInplaceOrMemoryString("ParentTree"), PDFObject::createReference(addObject(PDFObject::createDictionary(std::move(tree)))));
    }
    rootBuilder.setEntry(PDFInplaceOrMemoryString("ParentTreeNextKey"), PDFObject::createInteger(key + 1));
    setObject(rootReference, PDFObject::createDictionary(std::move(rootBuilder)));

    PDFObjectFactory objectUpdate;
    objectUpdate.beginDictionary();
    objectUpdate.beginDictionaryItem("StructParent");
    objectUpdate << key;
    objectUpdate.endDictionaryItem();
    objectUpdate.endDictionary();
    mergeTo(object, objectUpdate.takeObject());

    // ISO 14289-1, 7.18.3: a page with annotations has /Tabs /S (the tab order is the order of the structure,
    // Table 31 of ISO 32000-2); a page, which has it already, is not changed
    const PDFDictionary* pageDictionary = getDictionaryFromObject(getObjectByReference(page));
    const PDFObject tabs = pageDictionary ? getObject(pageDictionary->get("Tabs")) : PDFObject();
    if (pageDictionary && !(tabs.isName() && tabs.getString() == "S"))
    {
        PDFObjectFactory pageUpdate;
        pageUpdate.beginDictionary();
        pageUpdate.beginDictionaryItem("Tabs");
        pageUpdate << WrapName("S");
        pageUpdate.endDictionaryItem();
        pageUpdate.endDictionary();
        mergeTo(page, pageUpdate.takeObject());
    }
    return elementReference;
}

void PDFDocumentBuilder::setAppearanceStreamBlendMode(PDFObjectReference formReference, PDFObjectReference resourcesReference, const QByteArray& blendModeName)
{
    static constexpr const char* GRAPHIC_STATE_NAME = "PDF4QTBlendMode";

    const PDFObject& formObject = getObjectByReference(formReference);
    const PDFStream* formStream = formObject.isStream() ? formObject.getStream() : nullptr;
    const PDFDictionary* resources = getDictionaryFromObject(getObjectByReference(resourcesReference));
    if (!formStream || !resources)
    {
        return;
    }

    PDFObjectFactory extGStateFactory;
    extGStateFactory.beginDictionary();
    extGStateFactory.beginDictionaryItem("Type");
    extGStateFactory << WrapName("ExtGState");
    extGStateFactory.endDictionaryItem();
    extGStateFactory.beginDictionaryItem("BM");
    extGStateFactory << WrapName(blendModeName);
    extGStateFactory.endDictionaryItem();
    extGStateFactory.endDictionary();
    const PDFObjectReference extGStateReference = addObject(extGStateFactory.takeObject());

    // The graphic states of QPdfWriter (its opacity) are kept, a new dictionary is written
    // into the resources, so a dictionary shared by other objects is never changed
    const PDFDictionary* graphicStates = getDictionaryFromObject(resources->get("ExtGState"));
    PDFDictionaryBuilder graphicStatesBuilder = graphicStates ? PDFDictionaryBuilder(*graphicStates) : PDFDictionaryBuilder();
    graphicStatesBuilder.setEntry(PDFInplaceOrMemoryString(GRAPHIC_STATE_NAME), PDFObject::createReference(extGStateReference));
    PDFDictionaryBuilder resourcesBuilder(*resources);
    resourcesBuilder.setEntry(PDFInplaceOrMemoryString("ExtGState"), PDFObject::createDictionary(std::move(graphicStatesBuilder)));
    setObject(resourcesReference, PDFObject::createDictionary(std::move(resourcesBuilder)));

    // The mode is set before the content; the graphic states of the content set only the opacity
    QByteArray content = getDecodedStream(formStream);
    content.prepend(QByteArray("q /") + GRAPHIC_STATE_NAME + " gs\n");
    content.append("\nQ\n");

    PDFArrayBuilder filters;
    filters.appendItem(PDFObject::createName("FlateDecode"));
    QByteArray compressedData = PDFFlateDecodeFilter::compress(content);
    PDFDictionaryBuilder streamDictionary(*formStream->getDictionary());
    streamDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(compressedData.size()));
    streamDictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createArray(std::move(filters)));
    streamDictionary.removeEntry("DecodeParms");
    setObject(formReference, PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(compressedData))));
}

bool PDFDocumentBuilder::updateHighlightAnnotationAppearanceStream(PDFObjectReference annotationReference,
                                                                   const PDFHighlightAnnotation* annotation)
{
    if (!annotation || annotation->getType() != AnnotationType::Highlight)
    {
        return false;
    }

    const PDFAnnotationQuadrilaterals& highlightArea = annotation->getHiglightArea();
    const PDFAnnotationQuadrilaterals::Quadrilaterals& quadrilaterals = highlightArea.getQuadrilaterals();
    if (quadrilaterals.empty())
    {
        return false;
    }

    QRectF boundingRectangle = highlightArea.getPath().boundingRect();
    if (!boundingRectangle.isValid() || boundingRectangle.isEmpty())
    {
        boundingRectangle = annotation->getRectangle();
    }

    if (!boundingRectangle.isValid() || boundingRectangle.isEmpty())
    {
        return false;
    }

    QColor color = getAnnotationDrawColor(annotation->getColor(), annotation->getStrokeOpacity());
    if (!color.isValid())
    {
        color = QColor(Qt::yellow);
    }

    const PDFReal strokeOpacity = qBound<PDFReal>(0.0, annotation->getStrokeOpacity(), 1.0);
    const PDFReal fillOpacity = qBound<PDFReal>(0.0, annotation->getFillOpacity(), 1.0);

    BlendMode blendMode = annotation->getBlendMode();
    const PDFDictionary* annotationDictionary = getDictionaryFromObject(getObjectByReference(annotationReference));
    const bool hasExplicitBlendMode = annotationDictionary && annotationDictionary->hasKey("BM");
    if (!hasExplicitBlendMode &&
        (blendMode == BlendMode::Normal || blendMode == BlendMode::Compatible || blendMode == BlendMode::Invalid))
    {
        blendMode = BlendMode::Multiply;
    }

    const QByteArray blendModeName = getBlendModeNameForAppearance(blendMode);

    QByteArray content;
    content.reserve(int(quadrilaterals.size()) * 96 + 64);
    content.append("q\n");
    content.append("/GS0 gs\n");
    content.append(formatPDFReal(color.redF()));
    content.append(' ');
    content.append(formatPDFReal(color.greenF()));
    content.append(' ');
    content.append(formatPDFReal(color.blueF()));
    content.append(" rg\n");
    for (const PDFAnnotationQuadrilaterals::Quadrilateral& quadrilateral : quadrilaterals)
    {
        appendHighlightQuadrilateralPath(content, quadrilateral);
    }
    content.append("Q\n");

    PDFObjectFactory extGStateFactory;
    extGStateFactory.beginDictionary();
    extGStateFactory.beginDictionaryItem("Type");
    extGStateFactory << WrapName("ExtGState");
    extGStateFactory.endDictionaryItem();
    extGStateFactory.beginDictionaryItem("CA");
    extGStateFactory << strokeOpacity;
    extGStateFactory.endDictionaryItem();
    extGStateFactory.beginDictionaryItem("ca");
    extGStateFactory << fillOpacity;
    extGStateFactory.endDictionaryItem();
    extGStateFactory.beginDictionaryItem("BM");
    extGStateFactory << WrapName(blendModeName);
    extGStateFactory.endDictionaryItem();
    extGStateFactory.endDictionary();
    const PDFObjectReference extGStateReference = addObject(extGStateFactory.takeObject());

    PDFObjectFactory resourcesFactory;
    resourcesFactory.beginDictionary();
    resourcesFactory.beginDictionaryItem("ExtGState");
    resourcesFactory.beginDictionary();
    resourcesFactory.beginDictionaryItem("GS0");
    resourcesFactory << extGStateReference;
    resourcesFactory.endDictionaryItem();
    resourcesFactory.endDictionary();
    resourcesFactory.endDictionaryItem();
    resourcesFactory.endDictionary();
    PDFObject resourcesObject = resourcesFactory.takeObject();

    PDFObjectFactory formDictionaryFactory;
    formDictionaryFactory.beginDictionary();
    formDictionaryFactory.beginDictionaryItem("Type");
    formDictionaryFactory << WrapName("XObject");
    formDictionaryFactory.endDictionaryItem();
    formDictionaryFactory.beginDictionaryItem("Subtype");
    formDictionaryFactory << WrapName("Form");
    formDictionaryFactory.endDictionaryItem();
    formDictionaryFactory.beginDictionaryItem("BBox");
    formDictionaryFactory << boundingRectangle;
    formDictionaryFactory.endDictionaryItem();
    formDictionaryFactory.beginDictionaryItem("Resources");
    formDictionaryFactory << resourcesObject;
    formDictionaryFactory.endDictionaryItem();
    formDictionaryFactory.beginDictionaryItem("Length");
    formDictionaryFactory << PDFInteger(content.size());
    formDictionaryFactory.endDictionaryItem();
    formDictionaryFactory.endDictionary();

    PDFObject formDictionaryObject = formDictionaryFactory.takeObject();
    const PDFDictionary* formDictionary = formDictionaryObject.getDictionary();
    if (!formDictionary)
    {
        return false;
    }

    PDFObject formObject = PDFObject::createStream(PDFStream(PDFDictionaryBuilder(*formDictionary), qMove(content)));
    const PDFObjectReference formReference = addObject(qMove(formObject));

    PDFObjectFactory annotationFactory;
    annotationFactory.beginDictionary();
    annotationFactory.beginDictionaryItem("BM");
    annotationFactory << WrapName(blendModeName);
    annotationFactory.endDictionaryItem();
    annotationFactory.beginDictionaryItem("CA");
    annotationFactory << strokeOpacity;
    annotationFactory.endDictionaryItem();
    annotationFactory.beginDictionaryItem("ca");
    annotationFactory << fillOpacity;
    annotationFactory.endDictionaryItem();
    annotationFactory.beginDictionaryItem("Rect");
    annotationFactory << boundingRectangle;
    annotationFactory.endDictionaryItem();
    annotationFactory.beginDictionaryItem("AP");
    annotationFactory.beginDictionary();
    annotationFactory.beginDictionaryItem("N");
    annotationFactory << formReference;
    annotationFactory.endDictionaryItem();
    annotationFactory.endDictionary();
    annotationFactory.endDictionaryItem();
    annotationFactory.endDictionary();

    mergeTo(annotationReference, annotationFactory.takeObject());
    return true;
}

PDFObjectReference PDFDocumentBuilder::addObject(PDFObject object)
{
    return m_storage.addObject(PDFObjectManipulator::removeNullObjects(object));
}

void PDFDocumentBuilder::mergeTo(PDFObjectReference reference, PDFObject object)
{
    m_storage.setObject(reference, PDFObjectManipulator::merge(m_storage.getObject(reference), qMove(object), PDFObjectManipulator::RemoveNullObjects));
}

void PDFDocumentBuilder::setObject(PDFObjectReference reference, PDFObject object)
{
    m_storage.setObject(reference, qMove(object));
}

std::vector<PDFObjectReference> PDFDocumentBuilder::createDocumentParts(const std::vector<size_t>& parts)
{
    std::vector<PDFObjectReference> documentParts;

    PDFObjectReference root = createDocumentPartRoot();
    std::vector<PDFObjectReference> pages = getPages();

    PDFObjectFactory objectFactory;
    objectFactory.beginDictionary();
    objectFactory.beginDictionaryItem("DParts");
    objectFactory.beginArray();

    documentParts.reserve(parts.size());

    size_t start = 0;
    for (std::size_t count : parts)
    {
        if (count == 0)
        {
            continue;
        }

        auto itStart = std::next(pages.cbegin(), start);
        auto itEnd = std::next(itStart, count);

        PDFObjectReference item = createDocumentPartItem(*itStart, *std::prev(itEnd), root);
        for (auto it = itStart; it != itEnd; ++it)
        {
            setPageDocumentPart(*it, item);
        }

        documentParts.push_back(item);

        objectFactory.beginArray();
        objectFactory << item;
        objectFactory.endArray();

        start += count;
    }

    objectFactory.endArray();
    objectFactory.endDictionaryItem();
    objectFactory.endDictionary();

    mergeTo(root, objectFactory.takeObject());
    return documentParts;
}

void PDFDocumentBuilder::appendTo(PDFObjectReference reference, PDFObject object)
{
    m_storage.setObject(reference, PDFObjectManipulator::merge(m_storage.getObject(reference), qMove(object), PDFObjectManipulator::ConcatenateArrays));
}

QRectF PDFDocumentBuilder::getPopupWindowRect(const QRectF& rectangle) const
{
    QRectF rect = rectangle.translated(rectangle.width() * 1.25, 0);
    rect.setSize(QSizeF(100, 100));
    return rect;
}

QString PDFDocumentBuilder::getProducerString() const
{
    return PDF_LIBRARY_NAME;
}

PDFObjectReference PDFDocumentBuilder::getPageTreeRoot() const
{
    if (const PDFDictionary* trailerDictionary = getDictionaryFromObject(m_storage.getTrailerDictionary()))
    {
        if (const PDFDictionary* catalogDictionary = getDictionaryFromObject(trailerDictionary->get("Root")))
        {
            PDFObject pagesRoot = catalogDictionary->get("Pages");
            if (pagesRoot.isReference())
            {
                return pagesRoot.getReference();
            }
        }
    }

    return PDFObjectReference();
}

PDFInteger PDFDocumentBuilder::getPageTreeRootChildCount() const
{
    if (const PDFDictionary* pageTreeRootDictionary = getDictionaryFromObject(getObjectByReference(getPageTreeRoot())))
    {
        PDFObject childCountObject = getObject(pageTreeRootDictionary->get("Count"));
        if (childCountObject.isInt())
        {
            return childCountObject.getInteger();
        }
    }

    return 0;
}

PDFObjectReference PDFDocumentBuilder::getDocumentInfo() const
{
    if (const PDFDictionary* trailerDictionary = getDictionaryFromObject(m_storage.getTrailerDictionary()))
    {
        PDFObject object = trailerDictionary->get("Info");
        if (object.isReference())
        {
            return object.getReference();
        }
    }

    return PDFObjectReference();
}

void PDFDocumentBuilder::copyAnnotation(PDFObjectReference pageReference, PDFObjectReference annotationReference)
{
    PDFObjectReference copiedAnnotation = addObject(getObjectByReference(annotationReference));

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("P");
    factory << pageReference;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Popup");
    factory << PDFObject();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("IRT");
    factory << PDFObject();
    factory.endDictionaryItem();
    factory.endDictionary();

    mergeTo(copiedAnnotation, factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("Annots");
    factory.beginArray();
    factory << copiedAnnotation;
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    PDFObject pageAnnots = factory.takeObject();
    appendTo(pageReference, pageAnnots);
}

PDFObject PDFDocumentBuilder::createDocumentId(const QDateTime& now, size_t objectCount)
{
    // ISO 32000-2, 14.4: a new file gets a new identifier, both strings are the same
    QCryptographicHash hash(QCryptographicHash::Md5);
    hash.addData(QUuid::createUuid().toRfc4122());
    hash.addData(now.toString(Qt::ISODateWithMs).toUtf8());
    hash.addData(QByteArray::number(qint64(objectCount)));
    const QByteArray identifier = hash.result();

    PDFArrayBuilder array;
    array.appendItem(PDFObject::createString(identifier));
    array.appendItem(PDFObject::createString(identifier));
    return PDFObject::createArray(std::move(array));
}

QByteArray PDFDocumentBuilder::ensureDocumentId()
{
    // The reader reads /ID only as a direct array of the trailer (Table 15: "an array of two byte
    // strings"); the first string is what the key of revisions 2 - 4 is computed of
    QByteArray first;
    QByteArray second;
    const PDFDictionary* trailer = getDictionaryFromObject(m_storage.getTrailerDictionary());
    const PDFObject idObject = trailer ? trailer->get("ID") : PDFObject();
    if (idObject.isArray() && idObject.getArray()->getCount() >= 1)
    {
        const PDFArray* idArray = idObject.getArray();
        if (idArray->getItem(0).isString())
        {
            first = idArray->getItem(0).getString();
        }
        if (idArray->getCount() >= 2 && idArray->getItem(1).isString())
        {
            second = idArray->getItem(1).getString();
        }
    }

    const bool isValid = !first.isEmpty() && !second.isEmpty() && idObject.getArray()->getCount() == 2;
    if (isValid)
    {
        return first;
    }

    PDFObject newId;
    if (first.isEmpty())
    {
        // No identifier: a new one (14.4)
        newId = createDocumentId(QDateTime::currentDateTimeUtc(), m_storage.getObjects().size());
        first = newId.getArray()->getItem(0).getString();
    }
    else
    {
        // /ID[0] is permanent (14.4), only the damaged rest is repaired: the second string is the
        // first one again, as in a file, which has never been changed
        PDFArrayBuilder array;
        array.appendItem(PDFObject::createString(first));
        array.appendItem(PDFObject::createString(second.isEmpty() ? first : second));
        newId = PDFObject::createArray(std::move(array));
    }

    PDFDictionaryBuilder updatedTrailer;
    updatedTrailer.addEntry(PDFInplaceOrMemoryString("ID"), std::move(newId));
    m_storage.updateTrailerDictionary(PDFObject::createDictionary(std::move(updatedTrailer)));
    return first;
}

void PDFDocumentBuilder::setSecurityHandler(PDFSecurityHandlerPointer handler)
{
    if (!handler)
    {
        handler.reset(new PDFNoneSecurityHandler());
    }

    // B85: /ID is required with /Encrypt (Table 15). Only for a handler, whose key does not depend
    // on it: the key of revisions 2 - 4 was computed of /ID[0] already (R5-5, ensureDocumentId)
    if (handler->getMode() != EncryptionMode::None)
    {
        const PDFStandardSecurityHandler* standardHandler = dynamic_cast<const PDFStandardSecurityHandler*>(handler.data());
        const bool isKeyOfId = standardHandler && standardHandler->getRevision() <= 4;
        if (!isKeyOfId)
        {
            ensureDocumentId();
        }
    }

    // B86: the old encryption dictionary, which nothing else refers to afterwards, goes
    PDFObjectReference oldEncryptReference;
    if (const PDFDictionary* trailer = getDictionaryFromObject(m_storage.getTrailerDictionary()))
    {
        const PDFObject& oldEncrypt = trailer->get("Encrypt");
        if (oldEncrypt.isReference())
        {
            oldEncryptReference = oldEncrypt.getReference();
        }
    }

    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Encrypt");

    PDFObject encryptionDictionaryObject = handler->createEncryptionDictionaryObject();
    Q_ASSERT(!encryptionDictionaryObject.isReference());

    if (!encryptionDictionaryObject.isNull())
    {
        encryptionDictionaryObject = PDFObject::createReference(addObject(encryptionDictionaryObject));
    }

    objectBuilder << encryptionDictionaryObject;

    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedTrailerDictionary = objectBuilder.takeObject();
    m_storage.updateTrailerDictionary(qMove(updatedTrailerDictionary));

    m_storage.setSecurityHandler(qMove(handler));

    if (oldEncryptReference.isValid())
    {
        removeObjectIfUnreferenced(oldEncryptReference);
    }
}

void PDFDocumentBuilder::removeObjectIfUnreferenced(PDFObjectReference reference)
{
    // A reference counts by its object number: an object of the same number in another
    // generation is the same entry of the cross-reference table
    const PDFObjectStorage::PDFObjects& objects = m_storage.getObjects();
    if (reference.objectNumber <= 0 || size_t(reference.objectNumber) >= objects.size() || objects[reference.objectNumber].object.isNull())
    {
        return;
    }

    auto isReferenced = [&reference](const PDFObject& object)
    {
        for (const PDFObjectReference& item : PDFObjectUtils::getDirectReferences(object))
        {
            if (item.objectNumber == reference.objectNumber)
            {
                return true;
            }
        }
        return false;
    };

    if (isReferenced(m_storage.getTrailerDictionary()))
    {
        return;
    }

    for (size_t i = 0; i < objects.size(); ++i)
    {
        if (PDFInteger(i) != reference.objectNumber && isReferenced(objects[i].object))
        {
            return;
        }
    }

    m_storage.setObject(PDFObjectReference(reference.objectNumber, objects[reference.objectNumber].generation), PDFObject());
}

PDFObjectReference PDFDocumentBuilder::getCatalogReference() const
{
    if (const PDFDictionary* trailerDictionary = getDictionaryFromObject(m_storage.getTrailerDictionary()))
    {
        PDFObject object = trailerDictionary->get("Root");
        if (object.isReference())
        {
            return object.getReference();
        }
    }

    return PDFObjectReference();
}

void PDFDocumentBuilder::removeAnnotation(PDFObjectReference page, PDFObjectReference annotation)
{
    PDFDocumentDataLoaderDecorator loader(&m_storage);

    std::vector<PDFObjectReference> annots;
    if (const PDFDictionary* pageDictionary = m_storage.getDictionaryFromObject(m_storage.getObjectByReference(page)))
    {
        annots = loader.readReferenceArrayFromDictionary(pageDictionary, "Annots");
    }

    // Jakub Melka: a markup annotation can own other annotations - a popup annotation
    // (the /Popup entry) and the annotations, which are replies to it (their /IRT entry
    // points back to it). All of them are stored as separate annotations in the page's
    // annotation array and all of them must be removed together with their owner,
    // otherwise orphaned annotations referencing a non-existing annotation would remain
    // in the document. A reply can own a popup and further replies, so the owned
    // annotations are collected transitively.
    std::set<PDFObjectReference> removedAnnotations = { annotation };

    bool isModified = true;
    while (isModified)
    {
        isModified = false;

        for (PDFObjectReference currentAnnotation : annots)
        {
            if (removedAnnotations.count(currentAnnotation))
            {
                continue;
            }

            const PDFDictionary* dictionary = m_storage.getDictionaryFromObject(m_storage.getObjectByReference(currentAnnotation));
            if (!dictionary)
            {
                continue;
            }

            const PDFObject& inReplyTo = dictionary->get("IRT");
            if (inReplyTo.isReference() && removedAnnotations.count(inReplyTo.getReference()))
            {
                removedAnnotations.insert(currentAnnotation);
                isModified = true;
            }
        }

        // Popup annotations are usually not a part of the annotation array of the page,
        // so they are collected from the owning annotations, not from the array.
        for (PDFObjectReference currentAnnotation : std::vector<PDFObjectReference>(removedAnnotations.cbegin(), removedAnnotations.cend()))
        {
            const PDFDictionary* dictionary = m_storage.getDictionaryFromObject(m_storage.getObjectByReference(currentAnnotation));
            if (!dictionary)
            {
                continue;
            }

            const PDFObject& popupObject = dictionary->get("Popup");
            if (popupObject.isReference() && !removedAnnotations.count(popupObject.getReference()))
            {
                removedAnnotations.insert(popupObject.getReference());
                isModified = true;
            }
        }
    }

    if (!annots.empty())
    {
        auto isRemoved = [&removedAnnotations](PDFObjectReference reference)
        {
            return removedAnnotations.count(reference) > 0;
        };
        annots.erase(std::remove_if(annots.begin(), annots.end(), isRemoved), annots.end());

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Annots");
        if (!annots.empty())
        {
            factory << annots;
        }
        else
        {
            factory << PDFObject();
        }
        factory.endDictionaryItem();
        factory.endDictionary();

        mergeTo(page, factory.takeObject());
    }

    for (PDFObjectReference removedAnnotation : removedAnnotations)
    {
        setObject(removedAnnotation, PDFObject());
    }
}

void PDFDocumentBuilder::updateDocumentInfo(PDFObject info)
{
    PDFObjectReference infoReference = getDocumentInfo();
    if (!infoReference.isValid())
    {
        PDFObjectFactory objectFactory;
        objectFactory.beginDictionary();
        objectFactory.endDictionary();
        infoReference = addObject(objectFactory.takeObject());

        // Update the trailer dictionary
        objectFactory.beginDictionary();
        objectFactory.beginDictionaryItem("Info");
        objectFactory << infoReference;
        objectFactory.endDictionaryItem();
        objectFactory.endDictionary();
        m_storage.updateTrailerDictionary(objectFactory.takeObject());
    }

    mergeTo(infoReference, info);
}

void PDFDocumentBuilder::setDocumentInfo(PDFObjectReference infoReference)
{
    // Update the trailer dictionary
    PDFObjectFactory objectFactory;
    objectFactory.beginDictionary();
    objectFactory.beginDictionaryItem("Info");
    objectFactory << infoReference;
    objectFactory.endDictionaryItem();
    objectFactory.endDictionary();
    m_storage.updateTrailerDictionary(objectFactory.takeObject());
}

void PDFDocumentBuilder::setCatalogMetadata(QByteArray metadataXML)
{
    const PDFInteger metadataLength = metadataXML.size();

    PDFObjectReference metadataReference;
    const PDFObject& catalogObject = getObjectByReference(getCatalogReference());
    if (const PDFDictionary* catalogDictionary = getDictionaryFromObject(catalogObject))
    {
        const PDFObject& metadataObject = catalogDictionary->get("Metadata");
        if (metadataObject.isReference())
        {
            metadataReference = metadataObject.getReference();
        }
    }

    PDFDictionaryBuilder metadataDictionary;
    metadataDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Metadata"));
    metadataDictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("XML"));
    metadataDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(metadataLength));

    PDFObject metadataStream = PDFObject::createStream(PDFStream(qMove(metadataDictionary), qMove(metadataXML)));
    if (metadataReference.isValid())
    {
        setObject(metadataReference, qMove(metadataStream));
    }
    else
    {
        metadataReference = addObject(qMove(metadataStream));
    }

    PDFObjectFactory objectBuilder;
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Metadata");
    objectBuilder << metadataReference;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    mergeTo(getCatalogReference(), objectBuilder.takeObject());
}

QRectF PDFDocumentBuilder::getPolygonsBoundingRect(const Polygons& polygons) const
{
    QRectF rect;

    for (const QPolygonF& polygon : polygons)
    {
        rect = rect.united(polygon.boundingRect());
    }

    return rect;
}

PDFObjectReference PDFDocumentBuilder::createOutlineItem(const PDFOutlineItem* root, bool writeOutlineData)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();

    if (writeOutlineData)
    {
        // Title
        objectBuilder.beginDictionaryItem("Title");
        objectBuilder << root->getTitle();
        objectBuilder.endDictionaryItem();

        // Destination
        const PDFActionGoTo* actionGoTo = dynamic_cast<const PDFActionGoTo*>(root->getAction());
        if (actionGoTo)
        {
            objectBuilder.beginDictionaryItem("Dest");
            objectBuilder << actionGoTo->getDestination();
            objectBuilder.endDictionaryItem();
        }
        const PDFActionGoToDp* actionGoToDp = dynamic_cast<const PDFActionGoToDp*>(root->getAction());
        if (actionGoToDp)
        {
            objectBuilder.beginDictionaryItem("A");

            objectBuilder.beginDictionary();
            objectBuilder.beginDictionaryItem("S");
            objectBuilder << WrapName("GoToDp");
            objectBuilder.endDictionaryItem();
            objectBuilder.beginDictionaryItem("Dp");
            objectBuilder << actionGoToDp->getDocumentPart();
            objectBuilder.endDictionaryItem();
            objectBuilder.endDictionary();

            objectBuilder.endDictionaryItem();
        }

        // Color
        if (root->getTextColor().isValid() && root->getTextColor() != Qt::black)
        {
            objectBuilder.beginDictionaryItem("C");
            objectBuilder << root->getTextColor();
            objectBuilder.endDictionaryItem();
        }

        // Flags
        PDFInteger flags = 0;
        if (root->isFontItalics())
        {
            flags += 1;
        }
        if (root->isFontBold())
        {
            flags += 2;
        }

        if (flags > 0)
        {
            objectBuilder.beginDictionaryItem("F");
            objectBuilder << flags;
            objectBuilder.endDictionaryItem();
        }
    }

    // Create descendands
    std::vector<PDFObjectReference> children;
    children.reserve(root->getChildCount());
    for (size_t i = 0; i < root->getChildCount(); ++i)
    {
        children.push_back(createOutlineItem(root->getChild(i), true));
    }

    if (!children.empty())
    {
        // First/Last pointers
        objectBuilder.beginDictionaryItem("First");
        objectBuilder << children.front();
        objectBuilder.endDictionaryItem();
        objectBuilder.beginDictionaryItem("Last");
        objectBuilder << children.back();
        objectBuilder.endDictionaryItem();
    }

    size_t totalCount = root->getTotalCount();
    if (totalCount > 0)
    {
        objectBuilder.beginDictionaryItem("Count");
        objectBuilder << PDFInteger(totalCount);
        objectBuilder.endDictionaryItem();
    }

    objectBuilder.endDictionary();
    PDFObjectReference parentReference = addObject(objectBuilder.takeObject());

    for (size_t i = 0; i < children.size(); ++i)
    {
        PDFObjectFactory fixPointersObjectBuilder;
        fixPointersObjectBuilder.beginDictionary();

        fixPointersObjectBuilder.beginDictionaryItem("Parent");
        fixPointersObjectBuilder << parentReference;
        fixPointersObjectBuilder.endDictionaryItem();

        if (i > 0)
        {
            fixPointersObjectBuilder.beginDictionaryItem("Prev");
            fixPointersObjectBuilder << children[i - 1];
            fixPointersObjectBuilder.endDictionaryItem();
        }

        if (i + 1 < children.size())
        {
            fixPointersObjectBuilder.beginDictionaryItem("Next");
            fixPointersObjectBuilder << children[i + 1];
            fixPointersObjectBuilder.endDictionaryItem();
        }

        fixPointersObjectBuilder.endDictionary();
        mergeTo(children[i], fixPointersObjectBuilder.takeObject());
    }

    return parentReference;
}

void PDFDocumentBuilder::flattenPageTree()
{
    PDFObjectReference pageTreeRoot = getPageTreeRoot();
    PDFObject pageTree = PDFObject::createReference(pageTreeRoot);
    std::vector<PDFPage> pages = PDFPage::parse(&m_storage, pageTree);
    std::vector<PDFObjectReference> pageReferences;

    // First, fill inheritable attributes to pages and correct parent
    for (const PDFPage& page : pages)
    {
        PDFObjectFactory objectBuilder;

        objectBuilder.beginDictionary();

        objectBuilder.beginDictionaryItem("Parent");
        objectBuilder << pageTreeRoot;
        objectBuilder.endDictionaryItem();

        objectBuilder.beginDictionaryItem("MediaBox");
        objectBuilder << page.getMediaBox();
        objectBuilder.endDictionaryItem();

        if (page.getCropBox().isValid())
        {
            objectBuilder.beginDictionaryItem("CropBox");
            objectBuilder << page.getCropBox();
            objectBuilder.endDictionaryItem();
        }

        if (!page.getResources().isNull())
        {
            objectBuilder.beginDictionaryItem("Resources");
            objectBuilder << page.getResources();
            objectBuilder.endDictionaryItem();
        }

        if (page.getPageRotation() != PageRotation::None)
        {
            PDFInteger angle = 0;
            switch (page.getPageRotation())
            {
                case PageRotation::Rotate90:
                    angle = 90;
                    break;

                case PageRotation::Rotate180:
                    angle = 180;
                    break;

                case PageRotation::Rotate270:
                    angle = 270;
                    break;

                default:
                    break;
            }

            objectBuilder.beginDictionaryItem("Rotate");
            objectBuilder << angle;
            objectBuilder.endDictionaryItem();
        }

        objectBuilder.endDictionary();
        mergeTo(page.getPageReference(), objectBuilder.takeObject());
        pageReferences.push_back(page.getPageReference());
    }

    setPages(pageReferences);
}

void PDFDocumentBuilder::setPages(const std::vector<PDFObjectReference>& pageReferences)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();

    objectBuilder.beginDictionaryItem("Kids");
    objectBuilder.beginArray();
    for (const PDFObjectReference& pageReference : pageReferences)
    {
        objectBuilder << pageReference;
    }
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();

    objectBuilder.beginDictionaryItem("Count");
    objectBuilder << PDFInteger(pageReferences.size());
    objectBuilder.endDictionaryItem();

    objectBuilder.endDictionary();

    mergeTo(getPageTreeRoot(), objectBuilder.takeObject());
}

std::vector<PDFObjectReference> PDFDocumentBuilder::getPages() const
{
    std::vector<PDFObjectReference> result;

    if (const PDFDictionary* pageTreeRoot = m_storage.getDictionaryFromObject(m_storage.getObject(getPageTreeRoot())))
    {
        PDFDocumentDataLoaderDecorator loader(&m_storage);
        result = loader.readReferenceArrayFromDictionary(pageTreeRoot, "Kids");
    }

    return result;
}

void PDFDocumentBuilder::setOutline(const PDFOutlineItem* root)
{
    setOutline(createOutlineItem(root, false));
}

std::vector<PDFObject> PDFDocumentBuilder::copyFrom(const std::vector<PDFObject>& objects, const PDFObjectStorage& storage, bool createReferences)
{
    // 1) Collect all references, which we must copy. If object is referenced, then
    //    we must also collect references of referenced object.
    std::set<PDFObjectReference> references = PDFObjectUtils::getReferences(objects, storage);

    // 2) Make room for new objects, together with mapping
    std::map<PDFObjectReference, PDFObjectReference> referenceMapping;
    for (const PDFObjectReference& reference : references)
    {
        referenceMapping[reference] = addObject(PDFObject::createNull());
    }

    // 3) Copy objects from other object to this one
    for (const PDFObjectReference& sourceReference : references)
    {
        const PDFObjectReference targetReference = referenceMapping.at(sourceReference);
        m_storage.setObject(targetReference, PDFObjectUtils::replaceReferences(storage.getObject(sourceReference), referenceMapping));
    }

    std::vector<PDFObject> result;
    result.reserve(objects.size());

    for (const PDFObject& object : objects)
    {
        if (object.isReference())
        {
            result.push_back(PDFObject::createReference(referenceMapping.at(object.getReference())));
        }
        else
        {
            PDFObject replacedObject = PDFObjectUtils::replaceReferences(object, referenceMapping);

            if (createReferences)
            {
                result.push_back(PDFObject::createReference(addObject(qMove(replacedObject))));
            }
            else
            {
                result.emplace_back(qMove(replacedObject));
            }
        }
    }

    return result;
}

std::vector<PDFObject> PDFDocumentBuilder::createObjectsFromReferences(const std::vector<PDFObjectReference>& references)
{
    std::vector<PDFObject> result;
    std::transform(references.cbegin(), references.cend(), std::back_inserter(result), [](const PDFObjectReference& reference) { return PDFObject::createReference(reference); });
    return result;
}

std::vector<PDFObjectReference> PDFDocumentBuilder::createReferencesFromObjects(const std::vector<PDFObject>& objects)
{
    std::vector<PDFObjectReference> result;
    std::transform(objects.cbegin(), objects.cend(), std::back_inserter(result), [](const PDFObject& object) { Q_ASSERT(object.isReference()); return object.getReference(); });
    return result;
}

const PDFFormManager* PDFDocumentBuilder::getFormManager() const
{
    return m_formManager;
}

void PDFDocumentBuilder::setFormManager(const PDFFormManager* formManager)
{
    m_formManager = formManager;
}

PDFContentStreamBuilder::PDFContentStreamBuilder(QSizeF size, CoordinateSystem coordinateSystem) :
    m_size(size),
    m_coordinateSystem(coordinateSystem),
    m_buffer(nullptr),
    m_pdfWriter(nullptr),
    m_painter(nullptr)
{

}

PDFContentStreamBuilder::~PDFContentStreamBuilder()
{
    Q_ASSERT(!m_buffer);
    Q_ASSERT(!m_pdfWriter);
    Q_ASSERT(!m_painter);
}

QPainter* PDFContentStreamBuilder::begin()
{
    Q_ASSERT(!m_buffer);
    Q_ASSERT(!m_pdfWriter);
    Q_ASSERT(!m_painter);

    m_buffer = new QBuffer();
    m_buffer->open(QBuffer::ReadWrite);

    m_pdfWriter = new QPdfWriter(m_buffer);
    m_pdfWriter->setPdfVersion(QPdfWriter::PdfVersion_1_6);
    m_pdfWriter->setPageSize(QPageSize(m_size, QPageSize::Point));
    m_pdfWriter->setResolution(72);
    m_pdfWriter->setPageMargins(QMarginsF());

    m_painter = new QPainter(m_pdfWriter);

    // B154: QPdfEngine writes an image by JPEG (DCTDecode, lossy) whenever it is smaller than the
    // lossless data; an image drawn into a content stream keeps its pixels exactly (FlateDecode).
    // The redaction compares the pixels of its images (R6-5), a page rebuilt twice does not lose
    // quality twice. The hint survives save() / restore() of the painter.
    m_painter->setRenderHint(QPainter::LosslessImageRendering, true);

    // B149: QPdfEngine flips the y axis by the height of its page in whole points
    // (QPageLayout::fullRectPoints, the page matrix "1 0 0 -1 0 H"), not by the height of m_size - the
    // height rounded, or the height of a standard size within 3 points (QPageSize::FuzzyMatch). The
    // content stream is taken without the page of the writer, so the transformation is made of that
    // height: a point keeps its exact coordinates of the page of m_size (the shift was up to 0.5 pt of
    // the rounding, 2 pt of a size near A4)
    const qreal writerPageHeight = m_pdfWriter->pageLayout().fullRectPoints().height();
    if (m_coordinateSystem == CoordinateSystem::PDF)
    {
        m_painter->translate(0, writerPageHeight);
        m_painter->scale(1.0, -1.0);
    }
    else
    {
        m_painter->translate(0, writerPageHeight - m_size.height());
    }

    return m_painter;
}

PDFContentStreamBuilder::ContentStream PDFContentStreamBuilder::end(QPainter* painter)
{
    ContentStream result;
    Q_ASSERT(m_painter == painter);

    m_painter->end();
    delete m_painter;
    m_painter = nullptr;

    delete m_pdfWriter;
    m_pdfWriter = nullptr;

    QByteArray bufferData = m_buffer->buffer();
    m_buffer->close();
    delete m_buffer;
    m_buffer = nullptr;

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    result.document = reader.readFromBuffer(bufferData);

    if (result.document.getCatalog()->getPageCount() > 0)
    {
        const PDFPage* page = result.document.getCatalog()->getPage(0);
        result.pageObject = page->getPageReference();
        result.resources = page->getResources();
        result.contents = page->getContents();
    }

    return result;
}

PDFDocumentModifier::PDFDocumentModifier(const PDFDocument* originalDocument) :
    m_originalDocument(originalDocument),
    m_builder(originalDocument)
{

}

bool PDFDocumentModifier::finalize()
{
    PDFDocument document = m_builder.build();
    if (document != *m_originalDocument)
    {
        m_modifiedDocument.reset(new PDFDocument(qMove(document)));
        return true;
    }

    return false;
}

/* START GENERATED CODE */

PDFObjectReference PDFDocumentBuilder::appendPage(QRectF mediaBox)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Page");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Parent");
    objectBuilder << getPageTreeRoot();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionary();
    objectBuilder.endDictionary();
    objectBuilder.beginDictionaryItem("MediaBox");
    objectBuilder << mediaBox;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference pageReference = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Kids");
    objectBuilder << std::initializer_list<PDFObjectReference>{ pageReference };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Count");
    objectBuilder << getPageTreeRootChildCount() + 1;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedTreeRoot = objectBuilder.takeObject();
    appendTo(getPageTreeRoot(), updatedTreeRoot);
    return pageReference;
}


PDFObjectReference PDFDocumentBuilder::createAcroForm(PDFObjectReferenceVector fields)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Fields");
    objectBuilder << fields;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("NeedAppearances");
    objectBuilder << false;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("SigFlags");
    objectBuilder << 0;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("XFA");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference acroForm = addObject(objectBuilder.takeObject());
    setCatalogAcroForm(acroForm);
    return acroForm;
}


PDFObjectReference PDFDocumentBuilder::createActionGoTo(PDFDestination destination)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("GoTo");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << destination;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionGoToDocumentPart(PDFObjectReference documentPart)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("GoToDp");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Dp");
    objectBuilder << documentPart;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionGoToEmbedded(PDFObjectReference fileSpecification,
                                                                PDFDestination destination,
                                                                bool newWindow)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("GoToE");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << fileSpecification;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << destination;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("NewWindow");
    objectBuilder << newWindow;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionGoToRemote(PDFObjectReference fileSpecification,
                                                              PDFDestination destination,
                                                              bool newWindow)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("GoToR");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << fileSpecification;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << destination;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("NewWindow");
    objectBuilder << newWindow;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionHide(PDFObjectReference annotation,
                                                        bool hide)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Hide");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << annotation;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("H");
    objectBuilder << hide;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionHide(QString field,
                                                        bool hide)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Hide");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << field;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("H");
    objectBuilder << hide;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionImportData(PDFObjectReference fileSpecification)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("ImportData");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << fileSpecification;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionJavaScript(QString code)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("JavaScript");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("JS");
    objectBuilder << code;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionLaunch(PDFObjectReference fileSpecification,
                                                          bool newWindow)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Launch");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << fileSpecification;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("NewWindow");
    objectBuilder << newWindow;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionLaunchWin(QByteArray fileName,
                                                             QByteArray defaultDirectory,
                                                             QByteArray action,
                                                             QByteArray parameters,
                                                             bool newWindow)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Launch");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Win");
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << fileName;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << defaultDirectory;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("O");
    objectBuilder << action;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << parameters;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("NewWindow");
    objectBuilder << newWindow;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionNamed(QByteArray name)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Named");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("N");
    objectBuilder << WrapName(name);
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionNavigateFirstPage()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Named");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("N");
    objectBuilder << WrapName("FirstPage");
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionNavigateLastPage()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Named");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("N");
    objectBuilder << WrapName("LastPage");
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionNavigateNextPage()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Named");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("N");
    objectBuilder << WrapName("NextPage");
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionNavigatePrevPage()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Named");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("N");
    objectBuilder << WrapName("PrevPage");
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionResetForm()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("ResetForm");
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionResetFormExcludedFields(PDFObjectReferenceVector fields)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("ResetForm");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Fields");
    objectBuilder << fields;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Flags");
    objectBuilder << 1;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionResetFormFields(PDFObjectReferenceVector fields)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("ResetForm");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Fields");
    objectBuilder << fields;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionSubmitForm(QString URL,
                                                              PDFFormSubmitFlags flags)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("SubmitForm");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("UF");
    objectBuilder << URL;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Flags");
    objectBuilder << flags;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionSubmitForm(QString URL,
                                                              PDFObjectReferenceVector fields,
                                                              PDFFormSubmitFlags flags)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("SubmitForm");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("UF");
    objectBuilder << URL;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Fields");
    objectBuilder << fields;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Flags");
    objectBuilder << flags;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionThread(PDFObjectReference thread,
                                                          PDFObjectReference bead)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Thread");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << thread;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("B");
    objectBuilder << bead;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionThread(PDFObjectReference fileSpecification,
                                                          PDFInteger thread,
                                                          PDFInteger bead)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Thread");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << fileSpecification;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << thread;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("B");
    objectBuilder << bead;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionThread(PDFObjectReference fileSpecification,
                                                          PDFInteger thread)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Thread");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << fileSpecification;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << thread;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionThread(PDFObjectReference thread)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("Thread");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("D");
    objectBuilder << thread;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createActionURI(QString URL)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Action");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << WrapName("URI");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("URI");
    objectBuilder << URL;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference actionReference = addObject(objectBuilder.takeObject());
    return actionReference;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationCaret(PDFObjectReference page,
                                                             QRectF rectangle,
                                                             PDFReal borderWidth,
                                                             QColor color,
                                                             QString title,
                                                             QString subject,
                                                             QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Caret");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, borderWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(color);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationCircle(PDFObjectReference page,
                                                              QRectF rectangle,
                                                              PDFReal borderWidth,
                                                              QColor fillColor,
                                                              QColor strokeColor,
                                                              QString title,
                                                              QString subject,
                                                              QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Circle");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, borderWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << WrapAnnotationColor(fillColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationFileAttachment(PDFObjectReference page,
                                                                      QPointF position,
                                                                      PDFObjectReference fileSpecification,
                                                                      FileAttachmentIcon icon,
                                                                      QString title,
                                                                      QString description)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("FileAttachment");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << QRectF(position, QSizeF(32, 32));
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("FS");
    objectBuilder << fileSpecification;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Name");
    objectBuilder << icon;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << description;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationReference = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationReference;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationReference);
    return annotationReference;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationFreeText(PDFObjectReference page,
                                                                QRectF boundingRectangle,
                                                                QRectF textRectangle,
                                                                QString title,
                                                                QString subject,
                                                                QString contents,
                                                                TextAlignment textAlignment,
                                                                QPointF startPoint,
                                                                QPointF kneePoint,
                                                                QPointF endPoint,
                                                                AnnotationLineEnding startLineType,
                                                                AnnotationLineEnding endLineType)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("FreeText");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << boundingRectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Q");
    objectBuilder << WrapFreeTextAlignment(textAlignment);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("DA");
    objectBuilder << WrapString(createFreeTextDefaultAppearance(createDefaultFreeTextStyle(textAlignment)));
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("RD");
    objectBuilder << getAnnotationReductionRectangle(boundingRectangle, textRectangle);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CL");
    objectBuilder.beginArray();
    objectBuilder << startPoint;
    objectBuilder << kneePoint;
    objectBuilder << endPoint;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("LE");
    objectBuilder.beginArray();
    objectBuilder << startLineType;
    objectBuilder << endLineType;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationFreeText(PDFObjectReference page,
                                                                QRectF rectangle,
                                                                QString title,
                                                                QString subject,
                                                                QString contents,
                                                                TextAlignment textAlignment)
{
    return createAnnotationFreeText(page, rectangle, title, subject, contents, createDefaultFreeTextStyle(textAlignment), false);
}


PDFObjectReference PDFDocumentBuilder::createAnnotationFreeText(PDFObjectReference page,
                                                                QRectF rectangle,
                                                                QString title,
                                                                QString subject,
                                                                QString contents,
                                                                const PDFFreeTextStyle& style,
                                                                bool autoResizeToContents,
                                                                PDFReal padding)
{
    PDFObjectFactory objectBuilder;
    const QRectF finalRectangle = autoResizeToContents ? resizeFreeTextRectangleToContents(rectangle, contents, style, padding) : rectangle;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("FreeText");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << finalRectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Q");
    objectBuilder << WrapFreeTextAlignment(style.textAlignment);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("DA");
    objectBuilder << WrapString(createFreeTextDefaultAppearance(style));
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationFreeText(PDFObjectReference page,
                                                                QRectF boundingRectangle,
                                                                QRectF textRectangle,
                                                                QString title,
                                                                QString subject,
                                                                QString contents,
                                                                TextAlignment textAlignment,
                                                                QPointF startPoint,
                                                                QPointF endPoint,
                                                                AnnotationLineEnding startLineType,
                                                                AnnotationLineEnding endLineType)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("FreeText");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << boundingRectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Q");
    objectBuilder << WrapFreeTextAlignment(textAlignment);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("DA");
    objectBuilder << WrapString(createFreeTextDefaultAppearance(createDefaultFreeTextStyle(textAlignment)));
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("RD");
    objectBuilder << getAnnotationReductionRectangle(boundingRectangle, textRectangle);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CL");
    objectBuilder.beginArray();
    objectBuilder << startPoint;
    objectBuilder << endPoint;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("LE");
    objectBuilder.beginArray();
    objectBuilder << startLineType;
    objectBuilder << endLineType;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationHighlight(PDFObjectReference page,
                                                                 QRectF rectangle,
                                                                 QColor color,
                                                                 QString title,
                                                                 QString subject,
                                                                 QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Highlight");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("BM");
    objectBuilder << WrapName("Multiply");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationHighlight(PDFObjectReference page,
                                                                 QRectF rectangle,
                                                                 QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Highlight");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("BM");
    objectBuilder << WrapName("Multiply");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationHighlight(PDFObjectReference page,
                                                                 QPolygonF quadrilaterals,
                                                                 QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Highlight");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("BM");
    objectBuilder << WrapName("Multiply");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder << quadrilaterals;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationInk(PDFObjectReference page,
                                                           QPolygonF inkPoints,
                                                           PDFReal borderWidth,
                                                           QColor strokeColor,
                                                           QString title,
                                                           QString subject,
                                                           QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Ink");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << inkPoints.boundingRect();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("InkList");
    objectBuilder.beginArray();
    objectBuilder << inkPoints;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, borderWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationInk(PDFObjectReference page,
                                                           Polygons inkPoints,
                                                           PDFReal borderWidth,
                                                           QColor strokeColor,
                                                           QString title,
                                                           QString subject,
                                                           QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Ink");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << getPolygonsBoundingRect(inkPoints);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("InkList");
    objectBuilder << inkPoints;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, borderWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationLine(PDFObjectReference page,
                                                            QRectF boundingRect,
                                                            QPointF startPoint,
                                                            QPointF endPoint,
                                                            PDFReal lineWidth,
                                                            QColor fillColor,
                                                            QColor strokeColor,
                                                            QString title,
                                                            QString subject,
                                                            QString contents,
                                                            AnnotationLineEnding startLineType,
                                                            AnnotationLineEnding endLineType)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Line");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << boundingRect;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("L");
    objectBuilder.beginArray();
    objectBuilder << startPoint.x();
    objectBuilder << startPoint.y();
    objectBuilder << endPoint.x();
    objectBuilder << endPoint.y();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("LE");
    objectBuilder.beginArray();
    objectBuilder << startLineType;
    objectBuilder << endLineType;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, lineWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << WrapAnnotationColor(fillColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationLine(PDFObjectReference page,
                                                            QRectF boundingRect,
                                                            QPointF startPoint,
                                                            QPointF endPoint,
                                                            PDFReal lineWidth,
                                                            QColor fillColor,
                                                            QColor strokeColor,
                                                            QString title,
                                                            QString subject,
                                                            QString contents,
                                                            AnnotationLineEnding startLineType,
                                                            AnnotationLineEnding endLineType,
                                                            PDFReal leaderLineLength,
                                                            PDFReal leaderLineOffset,
                                                            PDFReal leaderLineExtension,
                                                            bool displayContents,
                                                            bool displayedContentsTopAlign)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Line");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << boundingRect;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("L");
    objectBuilder.beginArray();
    objectBuilder << startPoint.x();
    objectBuilder << startPoint.y();
    objectBuilder << endPoint.x();
    objectBuilder << endPoint.y();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("LE");
    objectBuilder.beginArray();
    objectBuilder << startLineType;
    objectBuilder << endLineType;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, lineWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << WrapAnnotationColor(fillColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("LL");
    objectBuilder << leaderLineLength;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("LLO");
    objectBuilder << leaderLineOffset;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("LLE");
    objectBuilder << leaderLineExtension;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Cap");
    objectBuilder << displayContents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CP");
    objectBuilder << (displayedContentsTopAlign ? WrapName("Top") : WrapName("Inline"));
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationLink(PDFObjectReference page,
                                                            QRectF linkRectangle,
                                                            QString URL,
                                                            LinkHighlightMode highlightMode)
{
    PDFObjectFactory objectBuilder;

    return createAnnotationLink(page, linkRectangle, createActionURI(URL), highlightMode);
}


PDFObjectReference PDFDocumentBuilder::createAnnotationLink(PDFObjectReference page,
                                                            QRectF linkRectangle,
                                                            PDFObjectReference action,
                                                            LinkHighlightMode highlightMode)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Link");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << linkRectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("A");
    objectBuilder << action;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("H");
    objectBuilder << highlightMode;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationReference = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationReference;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationReference);
    return annotationReference;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationPolygon(PDFObjectReference page,
                                                               QPolygonF polygon,
                                                               PDFReal borderWidth,
                                                               QColor fillColor,
                                                               QColor strokeColor,
                                                               QString title,
                                                               QString subject,
                                                               QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Polygon");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << polygon.boundingRect();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Vertices");
    objectBuilder << polygon;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, borderWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << WrapAnnotationColor(fillColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationPolyline(PDFObjectReference page,
                                                                QPolygonF polyline,
                                                                PDFReal borderWidth,
                                                                QColor fillColor,
                                                                QColor strokeColor,
                                                                QString title,
                                                                QString subject,
                                                                QString contents,
                                                                AnnotationLineEnding startLineType,
                                                                AnnotationLineEnding endLineType)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("PolyLine");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << polyline.boundingRect();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Vertices");
    objectBuilder << polyline;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, borderWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << WrapAnnotationColor(fillColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("");
    objectBuilder.beginArray();
    objectBuilder << startLineType;
    objectBuilder << endLineType;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationPopup(PDFObjectReference page,
                                                             PDFObjectReference parentAnnotation,
                                                             QRectF rectangle,
                                                             bool opened)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Popup");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Parent");
    objectBuilder << parentAnnotation;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Open");
    objectBuilder << opened;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference popupAnnotation = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Popup");
    objectBuilder << popupAnnotation;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject upgradedParentAnnotation = objectBuilder.takeObject();
    mergeTo(parentAnnotation, upgradedParentAnnotation);
    updateAnnotationAppearanceStreams(popupAnnotation);
    return popupAnnotation;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationRedact(PDFObjectReference page,
                                                              QRectF rectangle,
                                                              QColor fillColor,
                                                              QColor strokeColor)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Redact");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << strokeColor;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << fillColor;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationRedact(PDFObjectReference page,
                                                              QPolygonF quadrilaterals,
                                                              QColor fillColor,
                                                              QColor strokeColor)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Redact");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << quadrilaterals.boundingRect();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << strokeColor;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << fillColor;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder << quadrilaterals;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationSquare(PDFObjectReference page,
                                                              QRectF rectangle,
                                                              PDFReal borderWidth,
                                                              QColor fillColor,
                                                              QColor strokeColor,
                                                              QString title,
                                                              QString subject,
                                                              QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Square");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder << std::initializer_list<PDFReal>{ 0.0, 0.0, borderWidth };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(strokeColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("IC");
    objectBuilder << WrapAnnotationColor(fillColor);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationSquiggly(PDFObjectReference page,
                                                                QRectF rectangle,
                                                                QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Squiggly");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationSquiggly(PDFObjectReference page,
                                                                QPolygonF quadrilaterals,
                                                                QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Squiggly");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder << quadrilaterals;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationSquiggly(PDFObjectReference page,
                                                                QRectF rectangle,
                                                                QColor color,
                                                                QString title,
                                                                QString subject,
                                                                QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Squiggly");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationStamp(PDFObjectReference page,
                                                             QRectF rectangle,
                                                             Stamp stampType,
                                                             QString title,
                                                             QString subject,
                                                             QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Stamp");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Name");
    objectBuilder << stampType;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationStrikeout(PDFObjectReference page,
                                                                 QRectF rectangle,
                                                                 QColor color,
                                                                 QString title,
                                                                 QString subject,
                                                                 QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("StrikeOut");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationStrikeout(PDFObjectReference page,
                                                                 QRectF rectangle,
                                                                 QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("StrikeOut");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationStrikeout(PDFObjectReference page,
                                                                 QPolygonF quadrilaterals,
                                                                 QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("StrikeOut");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder << quadrilaterals;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationText(PDFObjectReference page,
                                                            QRectF rectangle,
                                                            TextAnnotationIcon iconType,
                                                            QString title,
                                                            QString subject,
                                                            QString contents,
                                                            bool open)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Text");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Name");
    objectBuilder << iconType;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("F");
    objectBuilder << 4;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Open");
    objectBuilder << open;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    PDFObjectReference popupAnnotation = createAnnotationPopup(page, annotationObject, getPopupWindowRect(rectangle), false);

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Popup");
    objectBuilder << popupAnnotation;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updateAnnotationPopup = objectBuilder.takeObject();
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder << popupAnnotation;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    mergeTo(annotationObject, updateAnnotationPopup);
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationUnderline(PDFObjectReference page,
                                                                 QRectF rectangle,
                                                                 QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Underline");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationUnderline(PDFObjectReference page,
                                                                 QPolygonF quadrilaterals,
                                                                 QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Underline");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder << quadrilaterals;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createAnnotationUnderline(PDFObjectReference page,
                                                                 QRectF rectangle,
                                                                 QColor color,
                                                                 QString title,
                                                                 QString subject,
                                                                 QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Underline");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rectangle;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << color;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder.beginArray();
    objectBuilder << rectangle.bottomLeft();
    objectBuilder << rectangle.bottomRight();
    objectBuilder << rectangle.topLeft();
    objectBuilder << rectangle.topRight();
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference annotationObject = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder.beginArray();
    objectBuilder << annotationObject;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageAnnots = objectBuilder.takeObject();
    appendTo(page, pageAnnots);
    updateAnnotationAppearanceStreams(annotationObject);
    return annotationObject;
}


PDFObjectReference PDFDocumentBuilder::createCatalog()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Catalog");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Pages");
    objectBuilder << createCatalogPageTreeRoot();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference catalogReference = addObject(objectBuilder.takeObject());
    return catalogReference;
}


PDFObjectReference PDFDocumentBuilder::createCatalogPageTreeRoot()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Pages");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Kids");
    objectBuilder << WrapEmptyArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Count");
    objectBuilder << 0;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference pageTreeRoot = addObject(objectBuilder.takeObject());
    return pageTreeRoot;
}


PDFObjectReference PDFDocumentBuilder::createDocumentPartItem(PDFObjectReference startPage,
                                                              PDFObjectReference endPage,
                                                              PDFObjectReference parent)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("DPart");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Parent");
    objectBuilder << parent;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Start");
    objectBuilder << startPage;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("End");
    objectBuilder << endPage;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference documentPart = addObject(objectBuilder.takeObject());
    return documentPart;
}


PDFObjectReference PDFDocumentBuilder::createDocumentPartRoot()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("DPart");
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference rootNodeReference = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("DPartRoot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("DPartRootNode");
    objectBuilder << rootNodeReference;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference documentPartReference = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Parent");
    objectBuilder << documentPartReference;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedRootNode = objectBuilder.takeObject();
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("DPartRoot");
    objectBuilder << documentPartReference;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(rootNodeReference, updatedRootNode);
    mergeTo(getCatalogReference(), updatedCatalog);
    return rootNodeReference;
}


PDFObjectReference PDFDocumentBuilder::createFileSpecification(QString fileName,
                                                               QString description)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("UF");
    objectBuilder << fileName;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Desc");
    objectBuilder << description;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference fileSpecification = addObject(objectBuilder.takeObject());
    return fileSpecification;
}


PDFObjectReference PDFDocumentBuilder::createFileSpecification(QString fileName)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("UF");
    objectBuilder << fileName;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference fileSpecification = addObject(objectBuilder.takeObject());
    return fileSpecification;
}


PDFObjectReference PDFDocumentBuilder::createFormFieldSignature(QString fieldName,
                                                                PDFObjectReferenceVector kids,
                                                                PDFObjectReference signatureValue)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("FT");
    objectBuilder << WrapName("Sig");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Kids");
    objectBuilder << kids;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << fieldName;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("V");
    objectBuilder << signatureValue;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference formFieldSignature = addObject(objectBuilder.takeObject());
    return formFieldSignature;
}


void PDFDocumentBuilder::createFormFieldWidget(PDFObjectReference formField,
                                               PDFObjectReference page,
                                               PDFObjectReference appearanceStream,
                                               QRectF rect)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Widget");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << rect;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("AP");
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("N");
    objectBuilder << appearanceStream;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject widgetObject = objectBuilder.takeObject();
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder << std::array{ formField };
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageObject = objectBuilder.takeObject();
    mergeTo(formField, widgetObject);
    appendTo(page, pageObject);
}


void PDFDocumentBuilder::createInvisibleFormFieldWidget(PDFObjectReference formField,
                                                        PDFObjectReference page)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("P");
    objectBuilder << page;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << std::array{ 0.0, 0.0, 0.0, 0.0 };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Subtype");
    objectBuilder << WrapName("Widget");
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName("Annot");
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject widgetObject = objectBuilder.takeObject();
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Annots");
    objectBuilder << std::array{ formField };
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject pageObject = objectBuilder.takeObject();
    mergeTo(formField, widgetObject);
    appendTo(page, pageObject);
}


PDFObjectReference PDFDocumentBuilder::createSignatureDictionary(QByteArray filter,
                                                                 QByteArray subfilter,
                                                                 QByteArray contents,
                                                                 QDateTime signingTime,
                                                                 PDFInteger byteRangeItem,
                                                                 QByteArray type)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Type");
    objectBuilder << WrapName(type);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Filter");
    objectBuilder << WrapName(filter);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("SubFilter");
    objectBuilder << WrapName(subfilter);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("ByteRange");
    objectBuilder << std::array{ byteRangeItem, byteRangeItem, byteRangeItem, byteRangeItem };
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << WrapString(contents);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("M");
    objectBuilder << signingTime;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference signatureDictionary = addObject(objectBuilder.takeObject());
    return signatureDictionary;
}


PDFObject PDFDocumentBuilder::createTrailerDictionary(PDFObjectReference catalog)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Producer");
    objectBuilder << getProducerString();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("ModDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObjectReference infoDictionary = addObject(objectBuilder.takeObject());
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Size");
    objectBuilder << 1;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Root");
    objectBuilder << catalog;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Info");
    objectBuilder << infoDictionary;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject trailerDictionary = objectBuilder.takeObject();
    return trailerDictionary;
}


void PDFDocumentBuilder::removeDocumentActions()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("OpenAction");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("AA");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::removeEncryption()
{
    PDFObjectFactory objectBuilder;

    setSecurityHandler(nullptr);
}


void PDFDocumentBuilder::removeOutline()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Outlines");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::removeStructureTree()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("StructTreeRoot");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("MarkInfo");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::removeThreads()
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Threads");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::setAnnotationAppearanceState(PDFObjectReference annotation,
                                                      QByteArray appearanceState)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("AS");
    objectBuilder << WrapName(appearanceState);
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationBorder(PDFObjectReference annotation,
                                             PDFReal hRadius,
                                             PDFReal vRadius,
                                             PDFReal width)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Border");
    objectBuilder.beginArray();
    objectBuilder << hRadius;
    objectBuilder << vRadius;
    objectBuilder << width;
    objectBuilder.endArray();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationBorderStyle(PDFObjectReference annotation,
                                                  AnnotationBorderStyle style,
                                                  PDFReal width)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("BS");
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("W");
    objectBuilder << width;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("S");
    objectBuilder << style;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationColor(PDFObjectReference annotation,
                                            QColor color)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("C");
    objectBuilder << WrapAnnotationColor(color);
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationContents(PDFObjectReference annotation,
                                               QString contents)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Contents");
    objectBuilder << contents;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationFillOpacity(PDFObjectReference annotation,
                                                  PDFReal opacity)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("ca");
    objectBuilder << opacity;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationOpacity(PDFObjectReference annotation,
                                              PDFReal opacity)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("CA");
    objectBuilder << opacity;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationOpenState(PDFObjectReference annotation,
                                                bool isOpen)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Open");
    objectBuilder << isOpen;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationQuadPoints(PDFObjectReference annotation,
                                                 QPolygonF quadrilaterals)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("QuadPoints");
    objectBuilder << quadrilaterals;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationRedactText(PDFObjectReference annotation,
                                                 QString overlayText,
                                                 bool repeat)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("OverlayText");
    objectBuilder << overlayText;
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("Repeat");
    objectBuilder << repeat;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationRichText(PDFObjectReference annotation,
                                               QString richText)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("RC");
    objectBuilder << richText;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationSubject(PDFObjectReference annotation,
                                              QString subject)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Subj");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setAnnotationTitle(PDFObjectReference annotation,
                                            QString title)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("T");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
}


void PDFDocumentBuilder::setFreeTextAnnotationStyle(PDFObjectReference annotation,
                                                    const PDFFreeTextStyle& style)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Q");
    objectBuilder << WrapFreeTextAlignment(style.textAlignment);
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("DA");
    objectBuilder << WrapString(createFreeTextDefaultAppearance(style));
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();

    PDFObject annotationObject = objectBuilder.takeObject();
    mergeTo(annotation, annotationObject);
    updateAnnotationAppearanceStreams(annotation);
}


void PDFDocumentBuilder::resizeFreeTextAnnotationToContents(PDFObjectReference annotation,
                                                            const PDFFreeTextStyle& style,
                                                            PDFReal padding)
{
    const PDFObject& annotationObject = getObjectByReference(annotation);
    const PDFDictionary* annotationDictionary = getDictionaryFromObject(annotationObject);
    if (!annotationDictionary)
    {
        return;
    }

    PDFDocumentDataLoaderDecorator loader(&m_storage);
    const QRectF currentRect = loader.readRectangle(annotationDictionary->get("Rect"), QRectF());
    if (!currentRect.isValid())
    {
        return;
    }

    const QString contents = loader.readTextString(annotationDictionary->get("Contents"), QString());
    const QRectF resizedRect = resizeFreeTextRectangleToContents(currentRect, contents, style, padding);

    PDFObjectFactory objectBuilder;
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Rect");
    objectBuilder << resizedRect;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();

    mergeTo(annotation, objectBuilder.takeObject());
    updateAnnotationAppearanceStreams(annotation);
}


void PDFDocumentBuilder::setCatalogAcroForm(PDFObjectReference acroForm)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("AcroForm");
    objectBuilder << acroForm;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::setCatalogNames(PDFObjectReference names)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Names");
    objectBuilder << ((names.isValid()) ? PDFObject::createReference(names) : PDFObject());
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::setCatalogOptionalContentProperties(PDFObjectReference ocProperties)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("OCProperties");
    objectBuilder << ocProperties;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::setDocumentAuthor(QString author)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Author");
    objectBuilder << author;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject info = objectBuilder.takeObject();
    updateDocumentInfo(qMove(info));
}


void PDFDocumentBuilder::setDocumentCreationDate(QDateTime creationDate)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("CreationDate");
    objectBuilder << creationDate;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject info = objectBuilder.takeObject();
    updateDocumentInfo(qMove(info));
}


void PDFDocumentBuilder::setDocumentCreator(QString creator)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Creator");
    objectBuilder << creator;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject info = objectBuilder.takeObject();
    updateDocumentInfo(qMove(info));
}


void PDFDocumentBuilder::setDocumentKeywords(QString keywords)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Keywords");
    objectBuilder << keywords;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject info = objectBuilder.takeObject();
    updateDocumentInfo(qMove(info));
}


void PDFDocumentBuilder::setDocumentProducer(QString producer)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Producer");
    objectBuilder << producer;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject info = objectBuilder.takeObject();
    updateDocumentInfo(qMove(info));
}


void PDFDocumentBuilder::setDocumentSubject(QString subject)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Subject");
    objectBuilder << subject;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject info = objectBuilder.takeObject();
    updateDocumentInfo(qMove(info));
}


void PDFDocumentBuilder::setDocumentTitle(QString title)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Title");
    objectBuilder << title;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject info = objectBuilder.takeObject();
    updateDocumentInfo(qMove(info));
}


void PDFDocumentBuilder::setFormFieldChoiceIndices(PDFObjectReference formField,
                                                   PDFIntegerVector indices)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("I");
    objectBuilder << indices;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject formFieldObject = objectBuilder.takeObject();
    mergeTo(formField, formFieldObject);
}


void PDFDocumentBuilder::setFormFieldChoiceTopIndex(PDFObjectReference formField,
                                                    PDFInteger topIndex)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("TI");
    objectBuilder << topIndex;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject formFieldObject = objectBuilder.takeObject();
    mergeTo(formField, formFieldObject);
}


void PDFDocumentBuilder::setFormFieldValue(PDFObjectReference formField,
                                           PDFObject value)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("V");
    objectBuilder << value;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject formFieldObject = objectBuilder.takeObject();
    mergeTo(formField, formFieldObject);
}


void PDFDocumentBuilder::setLanguage(QLocale locale)
{
    PDFObjectFactory objectBuilder;

    setLanguage(locale.name());
}


void PDFDocumentBuilder::setLanguage(QString language)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Lang");
    objectBuilder << language;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::setOutline(PDFObjectReference outline)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Outlines");
    objectBuilder << outline;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedCatalog = objectBuilder.takeObject();
    mergeTo(getCatalogReference(), updatedCatalog);
}


void PDFDocumentBuilder::setPageArtBox(PDFObjectReference page,
                                       QRectF box)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("ArtBox");
    objectBuilder << box;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(page, updatedPageObject);
}


void PDFDocumentBuilder::setPageBleedBox(PDFObjectReference page,
                                         QRectF box)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("BleedBox");
    objectBuilder << box;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(page, updatedPageObject);
}


void PDFDocumentBuilder::setPageCropBox(PDFObjectReference page,
                                        QRectF box)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("CropBox");
    objectBuilder << box;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(page, updatedPageObject);
}


void PDFDocumentBuilder::setPageDocumentPart(PDFObjectReference page,
                                             PDFObjectReference documentPart)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("DPart");
    objectBuilder << documentPart;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPage = objectBuilder.takeObject();
    mergeTo(page, updatedPage);
}


void PDFDocumentBuilder::setPageMediaBox(PDFObjectReference page,
                                         QRectF box)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("MediaBox");
    objectBuilder << box;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(page, updatedPageObject);
}


void PDFDocumentBuilder::setPageRotation(PDFObjectReference page,
                                         PageRotation rotation)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Rotate");
    objectBuilder << rotation;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(page, updatedPageObject);
}


void PDFDocumentBuilder::setPageTrimBox(PDFObjectReference page,
                                        QRectF box)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("TrimBox");
    objectBuilder << box;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(page, updatedPageObject);
}


void PDFDocumentBuilder::setPageUserUnit(PDFObjectReference page,
                                         PDFReal unit)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("UserUnit");
    objectBuilder << unit;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(page, updatedPageObject);
}


void PDFDocumentBuilder::setSignatureContactInfo(PDFObjectReference signatureDictionary,
                                                 QString contactInfoText)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("ContactInfo");
    objectBuilder << contactInfoText;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedSignatureDictionary = objectBuilder.takeObject();
    mergeTo(signatureDictionary, updatedSignatureDictionary);
}


void PDFDocumentBuilder::setSignatureReason(PDFObjectReference signatureDictionary,
                                            QString reasonText)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Reason");
    objectBuilder << reasonText;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedSignatureDictionary = objectBuilder.takeObject();
    mergeTo(signatureDictionary, updatedSignatureDictionary);
}


void PDFDocumentBuilder::updateTrailerDictionary(PDFInteger objectCount)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Size");
    objectBuilder << objectCount;
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject trailerDictionary = objectBuilder.takeObject();
    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Producer");
    objectBuilder << getProducerString();
    objectBuilder.endDictionaryItem();
    objectBuilder.beginDictionaryItem("ModDate");
    objectBuilder << WrapCurrentDateTime();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedInfoDictionary = objectBuilder.takeObject();
    m_storage.updateTrailerDictionary(qMove(trailerDictionary));
    updateDocumentInfo(qMove(updatedInfoDictionary));
}


void PDFDocumentBuilder::removePageThumbnail(PDFObjectReference pageReference)
{
    PDFObjectFactory objectBuilder;

    objectBuilder.beginDictionary();
    objectBuilder.beginDictionaryItem("Thumb");
    objectBuilder << PDFObject();
    objectBuilder.endDictionaryItem();
    objectBuilder.endDictionary();
    PDFObject updatedPageObject = objectBuilder.takeObject();
    mergeTo(pageReference, updatedPageObject);
}


/* END GENERATED CODE */

PDFObjectReference PDFDocumentBuilder::createSignatureDictionary(QByteArray filter,
                                                                 QByteArray subfilter,
                                                                 QByteArray contents,
                                                                 QDateTime signingTime,
                                                                 PDFInteger byteRangeItem)
{
    return createSignatureDictionary(filter, subfilter, contents, signingTime, byteRangeItem, "Sig");
}

}   // namespace pdf
