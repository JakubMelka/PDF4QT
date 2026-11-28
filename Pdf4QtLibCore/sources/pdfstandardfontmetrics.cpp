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

// Edit Content, stage E2, package P21 (the core of the text): the widths of the 14 standard fonts
// from the AFM files of Adobe (zadani.md 12.4). The files are read from the resources of the
// library as they are; only the lines of the character metrics are parsed (Adobe Font Metrics File
// Format Specification 4.1, section 8: "C integer ; WX number ; N name ; B ... ;").

#include "pdfstandardfontmetrics.h"

#include <QFile>

#include <array>
#include <cmath>

namespace pdf
{

/// Private helpers of the AFM widths (static; the data are a function-local static)
class PDFStandardFontMetricsHelper
{
public:
    PDFStandardFontMetricsHelper() = delete;

    /// The widths of the 14 fonts, indexed by StandardFontType (index 0 = Invalid stays empty)
    struct Data
    {
        std::array<std::map<QByteArray, PDFReal>, 15> widths;
    };

    /// The data, read once (the initialization of a function-local static is thread-safe; the
    /// data are immutable afterwards)
    static const Data& getData();

    /// Index of a font type into Data::widths; 0 for Invalid and an unknown value
    static size_t getIndex(StandardFontType font);

private:
    static Data load();
};

const PDFStandardFontMetricsHelper::Data& PDFStandardFontMetricsHelper::getData()
{
    static const Data data = load();
    return data;
}

size_t PDFStandardFontMetricsHelper::getIndex(StandardFontType font)
{
    const int index = static_cast<int>(font);
    return (index > 0 && index <= static_cast<int>(StandardFontType::ZapfDingbats)) ? static_cast<size_t>(index) : 0;
}

PDFStandardFontMetricsHelper::Data PDFStandardFontMetricsHelper::load()
{
    Data data;
    for (int index = 1; index <= static_cast<int>(StandardFontType::ZapfDingbats); ++index)
    {
        const QByteArray name = PDFStandardFontMetrics::getFontName(static_cast<StandardFontType>(index));
        QFile file(QStringLiteral(":/afm/%1.afm").arg(QString::fromLatin1(name)));
        if (name.isEmpty() || !file.open(QIODevice::ReadOnly))
        {
            continue;
        }

        data.widths[static_cast<size_t>(index)] = PDFStandardFontMetrics::parseWidths(file.read(PDFStandardFontMetrics::MAXIMUM_DATA_SIZE + 1));
    }
    return data;
}

QByteArray PDFStandardFontMetrics::getFontName(StandardFontType font)
{
    switch (font)
    {
        case StandardFontType::TimesRoman:
            return QByteArrayLiteral("Times-Roman");
        case StandardFontType::TimesRomanBold:
            return QByteArrayLiteral("Times-Bold");
        case StandardFontType::TimesRomanItalics:
            return QByteArrayLiteral("Times-Italic");
        case StandardFontType::TimesRomanBoldItalics:
            return QByteArrayLiteral("Times-BoldItalic");
        case StandardFontType::Helvetica:
            return QByteArrayLiteral("Helvetica");
        case StandardFontType::HelveticaBold:
            return QByteArrayLiteral("Helvetica-Bold");
        case StandardFontType::HelveticaOblique:
            return QByteArrayLiteral("Helvetica-Oblique");
        case StandardFontType::HelveticaBoldOblique:
            return QByteArrayLiteral("Helvetica-BoldOblique");
        case StandardFontType::Courier:
            return QByteArrayLiteral("Courier");
        case StandardFontType::CourierBold:
            return QByteArrayLiteral("Courier-Bold");
        case StandardFontType::CourierOblique:
            return QByteArrayLiteral("Courier-Oblique");
        case StandardFontType::CourierBoldOblique:
            return QByteArrayLiteral("Courier-BoldOblique");
        case StandardFontType::Symbol:
            return QByteArrayLiteral("Symbol");
        case StandardFontType::ZapfDingbats:
            return QByteArrayLiteral("ZapfDingbats");
        case StandardFontType::Invalid:
            break;
    }

    return QByteArray();
}

std::optional<PDFReal> PDFStandardFontMetrics::getGlyphWidth(StandardFontType font, const QByteArray& glyphName)
{
    const size_t index = PDFStandardFontMetricsHelper::getIndex(font);
    if (index == 0)
    {
        return std::nullopt;
    }

    const std::map<QByteArray, PDFReal>& widths = PDFStandardFontMetricsHelper::getData().widths[index];
    auto it = widths.find(glyphName);
    if (it == widths.cend())
    {
        return std::nullopt;
    }
    return it->second;
}

size_t PDFStandardFontMetrics::getGlyphCount(StandardFontType font)
{
    const size_t index = PDFStandardFontMetricsHelper::getIndex(font);
    return index > 0 ? PDFStandardFontMetricsHelper::getData().widths[index].size() : 0;
}

bool PDFStandardFontMetrics::isUsedFor(const PDFFont* font)
{
    if (!font || font->getFontType() != FontType::Type1)
    {
        return false;
    }

    const PDFSimpleFont* simpleFont = dynamic_cast<const PDFSimpleFont*>(font);
    if (!simpleFont || simpleFont->getStandardFontType() == StandardFontType::Invalid)
    {
        return false;
    }

    // A font with /Widths uses its dictionary (a width of any code), never the table
    for (size_t code = 0; code <= 255; ++code)
    {
        if (simpleFont->hasGlyphAdvance(code))
        {
            return false;
        }
    }

    return true;
}

std::optional<PDFReal> PDFStandardFontMetrics::getCodeWidth(const PDFFont* font, unsigned int code)
{
    if (code > 255 || !isUsedFor(font))
    {
        return std::nullopt;
    }

    const PDFSimpleFont* simpleFont = static_cast<const PDFSimpleFont*>(font);

    // The glyph name of the code (zadani.md 12.4): a name of /Differences, else the name of the code in
    // the base encoding by Annex D.2 of ISO 32000-2 - the names of the font come from the characters of
    // the encoding (the first name of the Adobe Glyph List: middot for periodcentered, R9-11)
    QByteArray glyphName = (*simpleFont->getGlyphNames())[code];
    if (!simpleFont->isDifferencesGlyphName(code))
    {
        if (const char* baseName = PDFEncoding::getLatinGlyphName(simpleFont->getBaseEncodingType(), static_cast<unsigned char>(code)))
        {
            glyphName = QByteArray(baseName);
        }
    }

    if (glyphName.isEmpty() || glyphName == ".notdef")
    {
        return std::nullopt;
    }

    const std::optional<PDFReal> width = getGlyphWidth(simpleFont->getStandardFontType(), glyphName);
    if (!width)
    {
        return std::nullopt;
    }

    // WX is in thousandths of the text space unit (the unit of /Widths, ISO 32000-2, 9.6.2.1)
    return *width * 0.001;
}

std::map<QByteArray, PDFReal> PDFStandardFontMetrics::parseWidths(const QByteArray& afmData)
{
    std::map<QByteArray, PDFReal> widths;
    if (afmData.size() > MAXIMUM_DATA_SIZE)
    {
        return widths;
    }

    bool isInsideMetrics = false;

    // One pass over the lines (the line ends of the files are CR LF; LF and CR alone are line ends too)
    qsizetype position = 0;
    const qsizetype size = afmData.size();
    while (position < size)
    {
        qsizetype end = position;
        while (end < size && afmData[end] != '\n' && afmData[end] != '\r')
        {
            ++end;
        }

        const QByteArray line = afmData.mid(position, end - position).trimmed();
        position = end + 1;

        if (line.startsWith("StartCharMetrics"))
        {
            isInsideMetrics = true;
            continue;
        }

        if (line.startsWith("EndCharMetrics"))
        {
            isInsideMetrics = false;
            continue;
        }

        if (!isInsideMetrics || line.isEmpty())
        {
            continue;
        }

        // "C 32 ; WX 278 ; N space ; B 0 0 0 0 ;": keys and values separated by semicolons
        std::optional<PDFReal> width;
        QByteArray name;
        for (const QByteArray& part : line.split(';'))
        {
            const QList<QByteArray> tokens = part.simplified().split(' ');
            if (tokens.size() < 2)
            {
                continue;
            }

            const QByteArray& key = tokens.front();
            if ((key == "WX" || key == "W0X") && !width)
            {
                bool isNumber = false;
                const PDFReal value = tokens[1].toDouble(&isNumber);
                if (isNumber && std::isfinite(value))
                {
                    width = value;
                }
            }
            else if (key == "N" && name.isEmpty() && tokens[1].size() <= MAXIMUM_NAME_LENGTH)
            {
                name = tokens[1];
            }
        }

        if (width && !name.isEmpty())
        {
            // The first width of a name counts
            widths.emplace(name, *width);
        }
    }

    return widths;
}

}   // namespace pdf
