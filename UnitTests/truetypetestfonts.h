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

#ifndef TRUETYPETESTFONTS_H
#define TRUETYPETESTFONTS_H

// A builder of TrueType font files for the tests of the embedding of fonts (Edit Content): a small valid font from
// a description, its damaged variants, and a reader and a writer of the table directory, with which a test changes
// a font of the repository (another family name, another fsType, one more table). Nothing here calls the library:
// the writer and the reader are an independent implementation of the formats, so a row may compare the library with
// them. The header needs only Qt6::Core.
//
// The formats (OpenType 1.9.1; Apple's TrueType Reference Manual), every number big-endian:
//
//   The font file: the offset table (12 bytes: sfntVersion 0x00010000, numTables, searchRange = 16 x the largest
//   power of two not above numTables, entrySelector = the exponent of that power, rangeShift = 16 x numTables -
//   searchRange), the table records (16 bytes each, ascending by their tag: tag, checksum, offset, length without
//   the padding), the tables in the order of their records, each beginning at a multiple of four and padded with
//   zero bytes to a multiple of four (the last one too). The checksum of a table is the sum of its 32-bit words
//   (the table padded with zeros) modulo 2^32; the one of "head" is computed with checkSumAdjustment 0;
//   checkSumAdjustment is 0xB1B0AFBA minus the sum of the words of the whole file (with checkSumAdjustment 0).
//
//   "head" (54 bytes): version 0x00010000 (0), fontRevision (4), checkSumAdjustment (8), magicNumber 0x5F0F3CF5 (12),
//   flags (16), unitsPerEm (18), created (20), modified (28), xMin (36), yMin (38), xMax (40), yMax (42), macStyle
//   (44), lowestRecPPEM (46), fontDirectionHint (48), indexToLocFormat (50: 0 = "loca" of 16-bit values, which are
//   the offsets divided by two, 1 = of 32-bit offsets), glyphDataFormat (52).
//   "hhea" (36 bytes): version (0), ascender (4), descender (6), lineGap (8), advanceWidthMax (10),
//   minLeftSideBearing (12), minRightSideBearing (14), xMaxExtent (16), caretSlopeRise (18), caretSlopeRun (20),
//   caretOffset (22), four reserved words (24), metricDataFormat (32), numberOfHMetrics (34).
//   "maxp" (32 bytes): version 0x00010000 (0), numGlyphs (4), maxPoints (6), maxContours (8), maxCompositePoints
//   (10), maxCompositeContours (12), maxZones (14), maxTwilightPoints (16), maxStorage (18), maxFunctionDefs (20),
//   maxInstructionDefs (22), maxStackElements (24), maxSizeOfInstructions (26), maxComponentElements (28),
//   maxComponentDepth (30).
//   "hmtx": numberOfHMetrics pairs (advanceWidth, leftSideBearing), then one leftSideBearing for each further glyph
//   (its advance is the last advanceWidth).
//   "loca": numGlyphs + 1 offsets into "glyf"; the glyph i is the bytes [offset i, offset i + 1), none = no outline.
//   "glyf", a glyph: numberOfContours (0), xMin (2), yMin (4), xMax (6), yMax (8). A simple glyph (numberOfContours
//   >= 0): the last point index of each contour, instructionLength, the instructions, one flag byte per point, the
//   x coordinates, the y coordinates (here: the flag 0x01 for a point on the curve, 0x00 for one off it, every
//   coordinate a 16-bit difference to the point before; no repeated flag, no short coordinate). A composite glyph
//   (numberOfContours -1): component records - flags (2 bytes), glyphIndex (2 bytes), two arguments (16-bit with the
//   flag ARG_1_AND_2_ARE_WORDS 0x0001, else 8-bit), then a scale of 2 bytes (WE_HAVE_A_SCALE 0x0008), of 4 bytes
//   (WE_HAVE_AN_X_AND_Y_SCALE 0x0040) or of 8 bytes (WE_HAVE_A_TWO_BY_TWO 0x0080); every record but the last one has
//   MORE_COMPONENTS 0x0020; with WE_HAVE_INSTRUCTIONS 0x0100 in the last record a 16-bit count and the instructions
//   follow it. The arguments are offsets (ARGS_ARE_XY_VALUES 0x0002).
//   "name" (format 0): format, count, stringOffset; records of 12 bytes (platformID, encodingID, languageID, nameID,
//   length, offset from stringOffset); the strings. Here: platform 3 (Windows), encoding 1, language 0x0409, UTF-16BE;
//   the names 1 (family), 2 (style), 3 (unique name), 4 (full name), 6 (PostScript name).
//   "OS/2": version (0), xAvgCharWidth (2), usWeightClass (4), usWidthClass (6), fsType (8), ..., sFamilyClass (30),
//   panose (32, 10 bytes), ..., fsSelection (62), ..., sTypoAscender (68), sTypoDescender (70), ..., sxHeight (86),
//   sCapHeight (88); 96 bytes in the version 2.
//   "post" (version 3.0, 32 bytes): version 0x00030000 (0), italicAngle as a 16.16 fixed number (4),
//   underlinePosition (8), underlineThickness (10), isFixedPitch (12), four words of memory use (16).
//   "cmap": version 0, numTables, the encoding records (platformID, encodingID, the offset of the subtable from the
//   start of the table); here ONE record, platform 3 (Windows), encoding 1 (Unicode BMP), and its subtable of the format
//   4: format 4, length, language 0, segCountX2, searchRange = 2 x the largest power of two not above segCount,
//   entrySelector = the exponent of that power, rangeShift = segCountX2 - searchRange, endCode[segCount], a reserved
//   0, startCode[segCount], idDelta[segCount], idRangeOffset[segCount] (all 0 here: the glyph is the code plus idDelta
//   modulo 65536); one segment per code point, ascending, and the last segment 0xFFFF - 0xFFFF with idDelta 1.

#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <algorithm>
#include <map>
#include <vector>

namespace pdftest
{

class TrueTypeTestFonts
{
public:
    /// The tables of a face by their tags (four bytes)
    using Tables = std::map<QByteArray, QByteArray>;

    /// Flags of a component record
    static constexpr int ARG_1_AND_2_ARE_WORDS = 0x0001;
    static constexpr int ARGS_ARE_XY_VALUES = 0x0002;
    static constexpr int WE_HAVE_A_SCALE = 0x0008;
    static constexpr int MORE_COMPONENTS = 0x0020;
    static constexpr int WE_HAVE_AN_X_AND_Y_SCALE = 0x0040;
    static constexpr int WE_HAVE_A_TWO_BY_TWO = 0x0080;
    static constexpr int WE_HAVE_INSTRUCTIONS = 0x0100;

    struct Point
    {
        int x = 0;
        int y = 0;
        bool isOnCurve = true;
    };

    /// A component of a composite glyph
    struct Component
    {
        enum class Scale
        {
            None,       ///< No scale
            Uniform,    ///< WE_HAVE_A_SCALE: one F2Dot14 number
            XY,         ///< WE_HAVE_AN_X_AND_Y_SCALE: two
            TwoByTwo    ///< WE_HAVE_A_TWO_BY_TWO: four
        };

        int glyph = 0;                  ///< The index of the component glyph
        int dx = 0;
        int dy = 0;
        bool isWordArguments = true;    ///< 16-bit arguments; false: 8-bit (dx and dy must fit)
        Scale scale = Scale::None;      ///< The scale is 1.0 (0x4000) for each number, the off-diagonal ones 0
    };

    /// A glyph: without contours and components it has no outline (no bytes in "glyf")
    struct Glyph
    {
        std::vector<std::vector<Point>> contours;   ///< A simple glyph
        std::vector<Component> components;          ///< A composite glyph, when not empty (the contours are not used)
        QByteArray instructions;                    ///< Of a simple glyph, or behind the last component (WE_HAVE_INSTRUCTIONS)
        int xMin = 0;                               ///< The box of a composite glyph (the box of a simple one is computed)
        int yMin = 0;
        int xMax = 0;
        int yMax = 0;
        int advance = 0;
        int leftSideBearing = 0;
    };

    /// A font. The values of the tables not named here are fixed: fontRevision 1.0, flags 0x000B, lowestRecPPEM 8,
    /// fontDirectionHint 2, created and modified 0, lineGap 0, the caret slope 1 / 0, minRightSideBearing 0.
    struct Description
    {
        int unitsPerEm = 1000;
        int ascender = 800;
        int descender = -200;
        int macStyle = 0;
        std::vector<Glyph> glyphs;
        int numberOfHMetrics = -1;      ///< -1: one long metric per glyph; else the glyphs behind it have the advance of the last long metric in the file (their own advance is not written)
        bool isLongLoca = false;        ///< "loca" of 32-bit offsets
        int glyphAlignment = 2;         ///< Every glyph is padded with zeros to a multiple of it (2 or 4)
        QByteArray cvt;                 ///< Written, when not empty
        QByteArray fpgm;
        QByteArray prep;
    };

    // ---- numbers ----

    static void appendU16(QByteArray* data, int value)
    {
        data->append(char((value >> 8) & 0xFF));
        data->append(char(value & 0xFF));
    }

    static void appendU32(QByteArray* data, quint32 value)
    {
        data->append(char((value >> 24) & 0xFF));
        data->append(char((value >> 16) & 0xFF));
        data->append(char((value >> 8) & 0xFF));
        data->append(char(value & 0xFF));
    }

    /// The 16-bit number at an offset; 0 outside of the data
    static int readU16(const QByteArray& data, qsizetype offset)
    {
        if (offset < 0 || offset + 2 > data.size())
        {
            return 0;
        }
        return (int(quint8(data[offset])) << 8) | int(quint8(data[offset + 1]));
    }

    /// The signed 16-bit number at an offset; 0 outside of the data
    static int readI16(const QByteArray& data, qsizetype offset)
    {
        const int value = readU16(data, offset);
        return value >= 0x8000 ? value - 0x10000 : value;
    }

    /// The 32-bit number at an offset; 0 outside of the data
    static quint32 readU32(const QByteArray& data, qsizetype offset)
    {
        if (offset < 0 || offset + 4 > data.size())
        {
            return 0;
        }
        return (quint32(quint8(data[offset])) << 24) | (quint32(quint8(data[offset + 1])) << 16) | (quint32(quint8(data[offset + 2])) << 8) | quint32(quint8(data[offset + 3]));
    }

    /// The data with a 16-bit number written at an offset (inside of the data)
    static QByteArray withU16(QByteArray data, qsizetype offset, int value)
    {
        if (offset >= 0 && offset + 2 <= data.size())
        {
            data[offset] = char((value >> 8) & 0xFF);
            data[offset + 1] = char(value & 0xFF);
        }
        return data;
    }

    /// The data with a 32-bit number written at an offset (inside of the data)
    static QByteArray withU32(QByteArray data, qsizetype offset, quint32 value)
    {
        if (offset >= 0 && offset + 4 <= data.size())
        {
            data[offset] = char((value >> 24) & 0xFF);
            data[offset + 1] = char((value >> 16) & 0xFF);
            data[offset + 2] = char((value >> 8) & 0xFF);
            data[offset + 3] = char(value & 0xFF);
        }
        return data;
    }

    /// The checksum of a table: the sum of its 32-bit words (padded with zeros) modulo 2^32
    static quint32 getChecksum(const QByteArray& data)
    {
        quint32 sum = 0;
        for (qsizetype i = 0; i < data.size(); i += 4)
        {
            quint32 word = 0;
            for (qsizetype j = 0; j < 4; ++j)
            {
                word = (word << 8) | (i + j < data.size() ? quint32(quint8(data[i + j])) : 0u);
            }
            sum += word;
        }
        return sum;
    }

    // ---- glyphs ----

    /// A contour of four points on the curve: (x0, y0) (x0, y1) (x1, y1) (x1, y0)
    static std::vector<Point> createRectangleContour(int x0, int y0, int x1, int y1)
    {
        return { Point{ x0, y0, true }, Point{ x0, y1, true }, Point{ x1, y1, true }, Point{ x1, y0, true } };
    }

    /// A simple glyph of one rectangle
    static Glyph createRectangleGlyph(int x0, int y0, int x1, int y1, int advance)
    {
        Glyph glyph;
        glyph.contours.push_back(createRectangleContour(x0, y0, x1, y1));
        glyph.advance = advance;
        glyph.leftSideBearing = x0;
        return glyph;
    }

    /// A glyph without an outline
    static Glyph createEmptyGlyph(int advance)
    {
        Glyph glyph;
        glyph.advance = advance;
        return glyph;
    }

    /// A composite glyph of components without a scale, with 16-bit arguments
    static Glyph createCompositeGlyph(const std::vector<Component>& components, int xMin, int yMin, int xMax, int yMax, int advance)
    {
        Glyph glyph;
        glyph.components = components;
        glyph.xMin = xMin;
        glyph.yMin = yMin;
        glyph.xMax = xMax;
        glyph.yMax = yMax;
        glyph.advance = advance;
        glyph.leftSideBearing = xMin;
        return glyph;
    }

    /// The bytes of a glyph in "glyf" without padding; empty for a glyph without an outline
    static QByteArray createGlyphData(const Glyph& glyph)
    {
        QByteArray data;
        if (!glyph.components.empty())
        {
            appendU16(&data, 0xFFFF);
            appendU16(&data, glyph.xMin);
            appendU16(&data, glyph.yMin);
            appendU16(&data, glyph.xMax);
            appendU16(&data, glyph.yMax);
            for (size_t i = 0; i < glyph.components.size(); ++i)
            {
                const Component& component = glyph.components[i];
                const bool isLast = i + 1 == glyph.components.size();
                int flags = ARGS_ARE_XY_VALUES;
                flags |= component.isWordArguments ? ARG_1_AND_2_ARE_WORDS : 0;
                flags |= isLast ? 0 : MORE_COMPONENTS;
                flags |= (isLast && !glyph.instructions.isEmpty()) ? WE_HAVE_INSTRUCTIONS : 0;
                switch (component.scale)
                {
                    case Component::Scale::None:
                        break;
                    case Component::Scale::Uniform:
                        flags |= WE_HAVE_A_SCALE;
                        break;
                    case Component::Scale::XY:
                        flags |= WE_HAVE_AN_X_AND_Y_SCALE;
                        break;
                    case Component::Scale::TwoByTwo:
                        flags |= WE_HAVE_A_TWO_BY_TWO;
                        break;
                }

                appendU16(&data, flags);
                appendU16(&data, component.glyph);
                if (component.isWordArguments)
                {
                    appendU16(&data, component.dx);
                    appendU16(&data, component.dy);
                }
                else
                {
                    data.append(char(component.dx & 0xFF));
                    data.append(char(component.dy & 0xFF));
                }

                switch (component.scale)
                {
                    case Component::Scale::None:
                        break;
                    case Component::Scale::Uniform:
                        appendU16(&data, 0x4000);
                        break;
                    case Component::Scale::XY:
                        appendU16(&data, 0x4000);
                        appendU16(&data, 0x4000);
                        break;
                    case Component::Scale::TwoByTwo:
                        appendU16(&data, 0x4000);
                        appendU16(&data, 0);
                        appendU16(&data, 0);
                        appendU16(&data, 0x4000);
                        break;
                }
            }

            if (!glyph.instructions.isEmpty())
            {
                appendU16(&data, int(glyph.instructions.size()));
                data.append(glyph.instructions);
            }
            return data;
        }

        if (glyph.contours.empty())
        {
            return data;
        }

        std::vector<Point> points;
        std::vector<int> ends;
        for (const std::vector<Point>& contour : glyph.contours)
        {
            points.insert(points.end(), contour.cbegin(), contour.cend());
            ends.push_back(int(points.size()) - 1);
        }

        int xMin = points.empty() ? 0 : points.front().x;
        int yMin = points.empty() ? 0 : points.front().y;
        int xMax = xMin;
        int yMax = yMin;
        for (const Point& point : points)
        {
            xMin = std::min(xMin, point.x);
            yMin = std::min(yMin, point.y);
            xMax = std::max(xMax, point.x);
            yMax = std::max(yMax, point.y);
        }

        appendU16(&data, int(glyph.contours.size()));
        appendU16(&data, xMin);
        appendU16(&data, yMin);
        appendU16(&data, xMax);
        appendU16(&data, yMax);
        for (const int end : ends)
        {
            appendU16(&data, end);
        }
        appendU16(&data, int(glyph.instructions.size()));
        data.append(glyph.instructions);
        for (const Point& point : points)
        {
            data.append(char(point.isOnCurve ? 0x01 : 0x00));
        }

        int previous = 0;
        for (const Point& point : points)
        {
            appendU16(&data, point.x - previous);
            previous = point.x;
        }
        previous = 0;
        for (const Point& point : points)
        {
            appendU16(&data, point.y - previous);
            previous = point.y;
        }
        return data;
    }

    // ---- tables ----

    /// The tables "head", "hhea", "maxp", "hmtx", "loca", "glyf" of a description, and "cvt ", "fpgm", "prep", when it
    /// has them. The maxima of "maxp" are computed plainly: maxPoints and maxContours over the simple glyphs,
    /// maxComponentElements over the composite ones, maxCompositePoints = maxComponentElements x maxPoints,
    /// maxCompositeContours = maxComponentElements x maxContours, maxComponentDepth 1 with a composite glyph (the
    /// real nesting is not computed), maxZones 2, maxFunctionDefs 1 with "fpgm", maxStackElements 16,
    /// maxSizeOfInstructions the longest instructions of a glyph; the others 0. The box of "head" is the union of
    /// the boxes of the glyphs with an outline; advanceWidthMax the largest advance in the file, minLeftSideBearing
    /// the smallest left side bearing of a glyph with an outline, xMaxExtent the xMax of "head".
    static Tables createTables(const Description& description)
    {
        Tables tables;
        const int glyphCount = int(description.glyphs.size());
        const int longMetrics = (description.numberOfHMetrics < 0 || description.numberOfHMetrics > glyphCount) ? glyphCount : description.numberOfHMetrics;

        QByteArray glyf;
        QByteArray loca;
        QByteArray hmtx;
        int xMin = 0;
        int yMin = 0;
        int xMax = 0;
        int yMax = 0;
        bool hasBox = false;
        int maxPoints = 0;
        int maxContours = 0;
        int maxComponents = 0;
        int maxInstructions = 0;
        int advanceMax = 0;
        int minLeftSideBearing = 0;
        bool hasBearing = false;

        auto appendOffset = [&description, &loca](qsizetype offset)
        {
            if (description.isLongLoca)
            {
                appendU32(&loca, quint32(offset));
            }
            else
            {
                appendU16(&loca, int(offset / 2));
            }
        };

        for (int i = 0; i < glyphCount; ++i)
        {
            const Glyph& glyph = description.glyphs[size_t(i)];
            QByteArray data = createGlyphData(glyph);
            appendOffset(glyf.size());

            if (!data.isEmpty())
            {
                const int glyphXMin = readI16(data, 2);
                const int glyphYMin = readI16(data, 4);
                const int glyphXMax = readI16(data, 6);
                const int glyphYMax = readI16(data, 8);
                xMin = hasBox ? std::min(xMin, glyphXMin) : glyphXMin;
                yMin = hasBox ? std::min(yMin, glyphYMin) : glyphYMin;
                xMax = hasBox ? std::max(xMax, glyphXMax) : glyphXMax;
                yMax = hasBox ? std::max(yMax, glyphYMax) : glyphYMax;
                hasBox = true;
                minLeftSideBearing = hasBearing ? std::min(minLeftSideBearing, glyph.leftSideBearing) : glyph.leftSideBearing;
                hasBearing = true;
            }

            if (glyph.components.empty())
            {
                int points = 0;
                for (const std::vector<Point>& contour : glyph.contours)
                {
                    points += int(contour.size());
                }
                maxPoints = std::max(maxPoints, points);
                maxContours = std::max(maxContours, int(glyph.contours.size()));
            }
            else
            {
                maxComponents = std::max(maxComponents, int(glyph.components.size()));
            }
            maxInstructions = std::max(maxInstructions, int(glyph.instructions.size()));

            const int alignment = description.glyphAlignment > 1 ? description.glyphAlignment : 2;
            while (data.size() % alignment != 0)
            {
                data.append('\0');
            }
            glyf.append(data);

            if (i < longMetrics)
            {
                appendU16(&hmtx, glyph.advance);
                appendU16(&hmtx, glyph.leftSideBearing);
                advanceMax = std::max(advanceMax, glyph.advance);
            }
            else
            {
                appendU16(&hmtx, glyph.leftSideBearing);
            }
        }
        appendOffset(glyf.size());

        QByteArray head;
        appendU32(&head, 0x00010000);
        appendU32(&head, 0x00010000);
        appendU32(&head, 0);
        appendU32(&head, 0x5F0F3CF5);
        appendU16(&head, 0x000B);
        appendU16(&head, description.unitsPerEm);
        head.append(QByteArray(16, '\0'));
        for (const int value : { xMin, yMin, xMax, yMax, description.macStyle, 8, 2, description.isLongLoca ? 1 : 0, 0 })
        {
            appendU16(&head, value);
        }

        QByteArray hhea;
        appendU32(&hhea, 0x00010000);
        for (const int value : { description.ascender, description.descender, 0, advanceMax, minLeftSideBearing, 0, xMax, 1, 0, 0, 0, 0, 0, 0, 0, longMetrics })
        {
            appendU16(&hhea, value);
        }

        QByteArray maxp;
        appendU32(&maxp, 0x00010000);
        for (const int value : { glyphCount, maxPoints, maxContours, maxComponents * maxPoints, maxComponents * maxContours, 2, 0, 0, description.fpgm.isEmpty() ? 0 : 1, 0, 16,
                                 maxInstructions, maxComponents, maxComponents > 0 ? 1 : 0 })
        {
            appendU16(&maxp, value);
        }

        tables["glyf"] = glyf;
        tables["head"] = head;
        tables["hhea"] = hhea;
        tables["hmtx"] = hmtx;
        tables["loca"] = loca;
        tables["maxp"] = maxp;
        if (!description.cvt.isEmpty())
        {
            tables["cvt "] = description.cvt;
        }
        if (!description.fpgm.isEmpty())
        {
            tables["fpgm"] = description.fpgm;
        }
        if (!description.prep.isEmpty())
        {
            tables["prep"] = description.prep;
        }
        return tables;
    }

    /// A "name" table: the Windows names 1 (family), 2 (style), 3 (family, style and "test"), 4 (family and style),
    /// 6 (PostScript name) in English
    static QByteArray createNameTable(const QString& family, const QString& style, const QString& postScriptName)
    {
        const std::vector<std::pair<int, QString>> names = { { 1, family },
                                                             { 2, style },
                                                             { 3, family + QLatin1Char(' ') + style + QStringLiteral(" test") },
                                                             { 4, family + QLatin1Char(' ') + style },
                                                             { 6, postScriptName } };
        QByteArray records;
        QByteArray strings;
        for (const auto& name : names)
        {
            QByteArray text;
            for (const QChar character : name.second)
            {
                appendU16(&text, int(character.unicode()));
            }
            for (const int value : { 3, 1, 0x0409, name.first, int(text.size()), int(strings.size()) })
            {
                appendU16(&records, value);
            }
            strings.append(text);
        }

        QByteArray table;
        appendU16(&table, 0);
        appendU16(&table, int(names.size()));
        appendU16(&table, int(6 + records.size()));
        return table + records + strings;
    }

    /// An "OS/2" table of the version 2 (96 bytes) with the fields named; every other field is 0
    static QByteArray createOs2Table(int weightClass, int fsType, int fsSelection, int familyClass, int capHeight)
    {
        QByteArray table(96, '\0');
        table = withU16(table, 0, 2);
        table = withU16(table, 4, weightClass);
        table = withU16(table, 6, 5);
        table = withU16(table, 8, fsType);
        table = withU16(table, 30, familyClass);
        table = withU16(table, 62, fsSelection);
        table = withU16(table, 88, capHeight);
        return table;
    }

    /// A "post" table of the version 3.0 (32 bytes)
    /// \param italicAngle As a 16.16 fixed number (-12 degrees: quint32(-12 * 65536))
    static QByteArray createPostTable(quint32 italicAngle, bool isFixedPitch)
    {
        QByteArray table;
        appendU32(&table, 0x00030000);
        appendU32(&table, italicAngle);
        appendU16(&table, -100);
        appendU16(&table, 50);
        appendU32(&table, isFixedPitch ? 1u : 0u);
        table.append(QByteArray(16, '\0'));
        return table;
    }

    /// An "fvar" table with one axis "wght" from 400 to 400 and no instance (the smallest table of a variable font)
    static QByteArray createFvarTable()
    {
        QByteArray table;
        appendU16(&table, 1);
        appendU16(&table, 0);
        appendU16(&table, 16);          // axesArrayOffset
        appendU16(&table, 2);           // reserved
        appendU16(&table, 1);           // axisCount
        appendU16(&table, 20);          // axisSize
        appendU16(&table, 0);           // instanceCount
        appendU16(&table, 8);           // instanceSize: 4 x axisCount + 4
        table.append("wght");
        appendU32(&table, 400u << 16);
        appendU32(&table, 400u << 16);
        appendU32(&table, 400u << 16);
        appendU16(&table, 0);
        appendU16(&table, 256);
        return table;
    }

    /// A "cmap" table of one subtable (3, 1) of the format 4 (see the head of the file): each code point of the basic
    /// multilingual plane (below 0xFFFF) to its glyph; the code points ascending, each once
    static QByteArray createCmapTable(const std::map<int, int>& glyphs)
    {
        const int segmentCount = int(glyphs.size()) + 1;
        int power = 1;
        int exponent = 0;
        while (power * 2 <= segmentCount)
        {
            power *= 2;
            ++exponent;
        }

        QByteArray endCodes;
        QByteArray startCodes;
        QByteArray deltas;
        QByteArray rangeOffsets;
        for (const auto& item : glyphs)
        {
            appendU16(&endCodes, item.first);
            appendU16(&startCodes, item.first);
            appendU16(&deltas, (item.second - item.first) & 0xFFFF);
            appendU16(&rangeOffsets, 0);
        }
        appendU16(&endCodes, 0xFFFF);
        appendU16(&startCodes, 0xFFFF);
        appendU16(&deltas, 1);
        appendU16(&rangeOffsets, 0);

        QByteArray subtable;
        for (const int value : { 4, 16 + 8 * segmentCount, 0, 2 * segmentCount, 2 * power, exponent, 2 * segmentCount - 2 * power })
        {
            appendU16(&subtable, value);
        }
        subtable.append(endCodes);
        appendU16(&subtable, 0);
        subtable.append(startCodes);
        subtable.append(deltas);
        subtable.append(rangeOffsets);

        QByteArray table;
        appendU16(&table, 0);
        appendU16(&table, 1);
        appendU16(&table, 3);
        appendU16(&table, 1);
        appendU32(&table, 12);
        return table + subtable;
    }

    // ---- the font file ----

    /// The font file of tables (see the head of the file). "head", when it has its 54 bytes, gets its
    /// checkSumAdjustment; a table of another content is written as it is (a damaged font is a font too).
    static QByteArray createFontFile(const Tables& tables)
    {
        const int count = int(tables.size());
        int power = 1;
        int exponent = 0;
        while (power * 2 <= count)
        {
            power *= 2;
            ++exponent;
        }

        QByteArray header;
        appendU32(&header, 0x00010000);
        appendU16(&header, count);
        appendU16(&header, power * 16);
        appendU16(&header, exponent);
        appendU16(&header, count * 16 - power * 16);

        QByteArray directory;
        QByteArray body;
        qsizetype offset = 12 + 16 * qsizetype(count);
        qsizetype headOffset = -1;
        for (const auto& item : tables)
        {
            QByteArray data = item.second;
            if (item.first == "head" && data.size() >= 12)
            {
                data = withU32(data, 8, 0);
                headOffset = offset;
            }

            directory.append(item.first.leftJustified(4, ' ', true));
            appendU32(&directory, getChecksum(data));
            appendU32(&directory, quint32(offset));
            appendU32(&directory, quint32(data.size()));
            while (data.size() % 4 != 0)
            {
                data.append('\0');
            }
            body.append(data);
            offset += data.size();
        }

        QByteArray file = header + directory + body;
        if (headOffset >= 0)
        {
            file = withU32(file, headOffset + 8, quint32(0xB1B0AFBAu - getChecksum(file)));
        }
        return file;
    }

    /// The tables of a font file (a file of one face); false for a file, whose directory or a table of it is outside
    /// of the file, and for more than 256 tables
    static bool readFontFile(const QByteArray& file, Tables* tables)
    {
        tables->clear();
        if (file.size() < 12)
        {
            return false;
        }

        const int count = readU16(file, 4);
        if (count > 256 || 12 + 16 * qsizetype(count) > file.size())
        {
            return false;
        }

        for (int i = 0; i < count; ++i)
        {
            const qsizetype record = 12 + 16 * qsizetype(i);
            const quint32 offset = readU32(file, record + 8);
            const quint32 length = readU32(file, record + 12);
            if (quint64(offset) + quint64(length) > quint64(file.size()))
            {
                tables->clear();
                return false;
            }
            (*tables)[file.mid(record, 4)] = file.mid(qsizetype(offset), qsizetype(length));
        }
        return true;
    }

    /// A font file with one table replaced or added (an empty \p data removes it); empty for a file readFontFile
    /// refuses. For a font of the repository under another family name: tag "name", createNameTable.
    static QByteArray withTable(const QByteArray& file, const QByteArray& tag, const QByteArray& data)
    {
        Tables tables;
        if (!readFontFile(file, &tables))
        {
            return QByteArray();
        }

        if (data.isEmpty())
        {
            tables.erase(tag);
        }
        else
        {
            tables[tag] = data;
        }
        return createFontFile(tables);
    }

    // ---- the fonts of the rows ----

    /// The basic font: 1000 units per em, "loca" of 16-bit values, five long metrics, "cvt " 00 64 00 C8, "fpgm"
    /// B0 00 2C 2D (PUSHB 0, FDEF, ENDF), "prep" B0 00 2B (PUSHB 0, CALL: three bytes, so the last table is padded).
    ///
    ///   glyph 0  .notdef   the rectangle [50 0 450 700]                     advance 500, left side bearing 50
    ///   glyph 1  space     no outline                                       advance 250, left side bearing 0
    ///   glyph 2  bar       the rectangle [100 0 200 700]                    advance 300, left side bearing 100
    ///   glyph 3  box       the rectangle [0 0 500 500]                      advance 600, left side bearing 0
    ///   glyph 4  pair      composite: glyph 2 at (0, 0), glyph 3 at (300, 0); the box [100 0 800 700]
    ///                                                                       advance 900, left side bearing 100
    ///   glyph 5  extra     the rectangle [10 10 400 400]                    no long metric: the advance of the glyph 4
    ///                                                                       (900), left side bearing 10
    static Description createBasicDescription()
    {
        Description description;
        description.glyphs.push_back(createRectangleGlyph(50, 0, 450, 700, 500));
        description.glyphs.push_back(createEmptyGlyph(250));
        description.glyphs.push_back(createRectangleGlyph(100, 0, 200, 700, 300));
        description.glyphs.push_back(createRectangleGlyph(0, 0, 500, 500, 600));
        description.glyphs.push_back(createCompositeGlyph({ Component{ 2, 0, 0, true, Component::Scale::None }, Component{ 3, 300, 0, true, Component::Scale::None } }, 100, 0, 800, 700, 900));
        description.glyphs.push_back(createRectangleGlyph(10, 10, 400, 400, 900));
        description.numberOfHMetrics = 5;
        description.cvt = QByteArray::fromHex("006400C8");
        description.fpgm = QByteArray::fromHex("B0002C2D");
        description.prep = QByteArray::fromHex("B0002B");
        return description;
    }

    /// The subset of the basic font for the wanted glyph 4, as a description: the glyphs 0, 2, 3, 4 of the basic
    /// font as the glyphs 0, 1, 2, 3 (the components of the last one renumbered to 1 and 2), four long metrics,
    /// every glyph padded to a multiple of four. createFontFile(createTables(...)) of it is getBasicSubsetFile.
    static Description createBasicSubsetDescription()
    {
        const Description basic = createBasicDescription();
        Description description = basic;
        description.glyphs = { basic.glyphs[0], basic.glyphs[2], basic.glyphs[3], basic.glyphs[4] };
        description.glyphs[3].components[0].glyph = 1;
        description.glyphs[3].components[1].glyph = 2;
        description.numberOfHMetrics = -1;
        description.glyphAlignment = 4;
        return description;
    }

    /// The font file of the subset of the basic font for the wanted glyph 4, byte by byte (456 bytes). Worked out
    /// by hand from the rules of the head of the file; the parts:
    ///   the offset table        00010000 0009 0080 0003 0010 (nine tables: 16 x 8, 3, 144 - 128)
    ///   the records             "cvt " 156 / 4, "fpgm" 160 / 4, "glyf" 164 / 136, "head" 300 / 54, "hhea" 356 / 36,
    ///                           "hmtx" 392 / 16, "loca" 408 / 10, "maxp" 420 / 32, "prep" 452 / 3
    ///   "glyf"                  the glyph 0 (34 bytes + 2), the bar (34 + 2), the box (34 + 2), the pair (26 + 2)
    ///   "loca"                  0, 18, 36, 54, 68 (the offsets 0, 36, 72, 108, 136 divided by two)
    ///   "hmtx"                  500 50, 300 100, 600 0, 900 100
    ///   "head", "hhea", "maxp"  those of the basic font with numGlyphs 4 and numberOfHMetrics 4
    static QByteArray getBasicSubsetFile()
    {
        return QByteArray::fromHex(BASIC_SUBSET_FILE);
    }

    /// A font of composite glyphs nested \p depth deep: the glyph 0 (.notdef, a rectangle), the glyph 1 (a
    /// rectangle), the glyphs 2 ... depth + 1, each a composite of the glyph before it. The glyph depth + 1 has the
    /// simple glyph 1 \p depth levels below it (depth 0: the font has the two simple glyphs only).
    static Description createChainDescription(int depth)
    {
        Description description;
        description.glyphs.push_back(createRectangleGlyph(50, 0, 450, 700, 500));
        description.glyphs.push_back(createRectangleGlyph(0, 0, 500, 500, 600));
        for (int i = 0; i < depth; ++i)
        {
            description.glyphs.push_back(createCompositeGlyph({ Component{ i + 1, 0, 0, true, Component::Scale::None } }, 0, 0, 500, 500, 600));
        }
        return description;
    }

    /// A font with a cycle of components: the glyph 0 (.notdef), the glyph 1 a composite of the glyph 2 and the
    /// glyph 2 a composite of the glyph 1; with \p isSelf the glyph 1 is a composite of itself and the glyph 2 a
    /// rectangle
    static Description createCycleDescription(bool isSelf)
    {
        Description description;
        description.glyphs.push_back(createRectangleGlyph(50, 0, 450, 700, 500));
        description.glyphs.push_back(createCompositeGlyph({ Component{ isSelf ? 1 : 2, 0, 0, true, Component::Scale::None } }, 0, 0, 500, 500, 600));
        if (isSelf)
        {
            description.glyphs.push_back(createRectangleGlyph(0, 0, 500, 500, 600));
        }
        else
        {
            description.glyphs.push_back(createCompositeGlyph({ Component{ 1, 0, 0, true, Component::Scale::None } }, 0, 0, 500, 500, 600));
        }
        return description;
    }

    /// A font, whose glyphs 2 and 3 are composites sharing the component glyph 4 (a rectangle); the glyph 0 is
    /// .notdef, the glyph 1 a rectangle no composite uses
    static Description createSharedComponentDescription()
    {
        Description description;
        description.glyphs.push_back(createRectangleGlyph(50, 0, 450, 700, 500));
        description.glyphs.push_back(createRectangleGlyph(100, 0, 200, 700, 300));
        description.glyphs.push_back(createCompositeGlyph({ Component{ 4, 0, 0, true, Component::Scale::None } }, 0, 0, 500, 500, 600));
        description.glyphs.push_back(createCompositeGlyph({ Component{ 4, 100, 0, true, Component::Scale::None } }, 100, 0, 600, 500, 700));
        description.glyphs.push_back(createRectangleGlyph(0, 0, 500, 500, 600));
        return description;
    }

    /// A font, whose glyph 3 is a composite of four components of the four record sizes and with instructions:
    /// the glyph 1 with 8-bit arguments and no scale (6 bytes), the glyph 2 with 16-bit arguments and one scale
    /// (10 bytes), the glyph 1 with 8-bit arguments and two scales (10 bytes), the glyph 2 with 16-bit arguments and
    /// four scales (16 bytes), then the count 2 and the instructions 4B 4B. The glyphs 0, 1, 2 are rectangles.
    static Description createComponentSizesDescription()
    {
        Description description;
        description.glyphs.push_back(createRectangleGlyph(50, 0, 450, 700, 500));
        description.glyphs.push_back(createRectangleGlyph(100, 0, 200, 700, 300));
        description.glyphs.push_back(createRectangleGlyph(0, 0, 500, 500, 600));
        Glyph composite = createCompositeGlyph({ Component{ 1, 10, 20, false, Component::Scale::None },
                                                 Component{ 2, 300, 0, true, Component::Scale::Uniform },
                                                 Component{ 1, 30, 40, false, Component::Scale::XY },
                                                 Component{ 2, 600, 0, true, Component::Scale::TwoByTwo } }, 0, 0, 1100, 740, 1200);
        composite.instructions = QByteArray::fromHex("4B4B");
        description.glyphs.push_back(composite);
        return description;
    }

    // ---- damaged fonts ----

    /// The defects of a font file a reader must refuse without reading past a table. Each is the basic font
    /// (createBasicDescription) with one change. In the basic font the glyph 0 is the bytes [0, 34) of "glyf", the
    /// glyph 1 has none, the glyph 2 is [34, 68), the glyph 3 [68, 102), the glyph 4 [102, 128) and the glyph 5
    /// [128, 162); "loca" is 0, 17, 17, 34, 51, 64, 81. A defect of a glyph is met only by a reader, which reads that
    /// glyph: the comment names the glyph to ask for.
    enum class Damage
    {
        NoGlyf,                     ///< No "glyf" table (a font with other outlines)
        Variable,                   ///< An "fvar" table (createFvarTable)
        NoHead,                     ///< No "head" table
        NoHhea,
        NoMaxp,
        NoHmtx,
        NoLoca,
        HeadTruncated,              ///< "head" of 53 bytes
        HeadMagic,                  ///< magicNumber 0x5F0F3CF4
        HeadUnitsPerEmZero,         ///< unitsPerEm 0
        HeadLocaFormat,             ///< indexToLocFormat 2
        MaxpTruncated,              ///< "maxp" of 31 bytes
        MaxpVersion,                ///< The version 0x00005000 (a font without TrueType outlines)
        MaxpNoGlyphs,               ///< numGlyphs 0
        HheaTruncated,              ///< "hhea" of 35 bytes
        HheaNoMetrics,              ///< numberOfHMetrics 0
        HheaTooManyMetrics,         ///< numberOfHMetrics 7 (the font has 6 glyphs)
        HmtxTruncated,              ///< "hmtx" one byte shorter than 4 x 5 + 2 x 1
        LocaTruncated,              ///< "loca" one byte shorter than 2 x 7
        LocaPastGlyf,               ///< The last offset of "loca" (the end of the glyph 5) is 2 bytes behind the end of "glyf" (ask for the glyph 5)
        LocaDescending,             ///< The offset of the glyph 3 is above the offset of the glyph 4: the glyph 3 ends in front of its start (ask for the glyph 3 or 4)
        GlyfTruncated,              ///< "glyf" is cut 12 bytes behind the start of the glyph 5, whose offsets stay (ask for the glyph 5)
        GlyphHeaderTruncated,       ///< The glyph 2 is 8 bytes long, shorter than the header of a glyph (ask for the glyph 2 or 4)
        ComponentPastGlyph,         ///< The glyph 4 ends 4 bytes into its second component record: the arguments are outside of it (ask for the glyph 4)
        ComponentMoreWithoutRecord, ///< The last component of the glyph 4 has MORE_COMPONENTS and the glyph ends behind it (ask for the glyph 4)
        ComponentIndex,             ///< The second component of the glyph 4 names the glyph 6 - the font has the glyphs 0 ... 5 (ask for the glyph 4)
        ComponentInstructionsCount, ///< The last component of the glyph 4 has WE_HAVE_INSTRUCTIONS and the glyph ends behind the record: the count of the instructions is outside of it (ask for the glyph 4)
        ComponentInstructionsPast   ///< As before, and the glyph 4 is 2 bytes longer: the count (00 01, the first bytes of the glyph 5) is inside, its one instruction byte outside (ask for the glyph 4)
    };

    /// The tables of the basic font with one defect
    static Tables createDamagedTables(Damage damage)
    {
        Description description = createBasicDescription();
        switch (damage)
        {
            case Damage::ComponentIndex:
                description.glyphs[4].components[1].glyph = 6;
                break;
            default:
                break;
        }

        Tables tables = createTables(description);
        const qsizetype glyph2 = 2 * readU16(tables["loca"], 4);
        const qsizetype glyph4 = 2 * readU16(tables["loca"], 8);
        const qsizetype glyph5 = 2 * readU16(tables["loca"], 10);

        switch (damage)
        {
            case Damage::NoGlyf:
                tables.erase("glyf");
                break;
            case Damage::Variable:
                tables["fvar"] = createFvarTable();
                break;
            case Damage::NoHead:
                tables.erase("head");
                break;
            case Damage::NoHhea:
                tables.erase("hhea");
                break;
            case Damage::NoMaxp:
                tables.erase("maxp");
                break;
            case Damage::NoHmtx:
                tables.erase("hmtx");
                break;
            case Damage::NoLoca:
                tables.erase("loca");
                break;
            case Damage::HeadTruncated:
                tables["head"].chop(1);
                break;
            case Damage::HeadMagic:
                tables["head"] = withU32(tables["head"], 12, 0x5F0F3CF4);
                break;
            case Damage::HeadUnitsPerEmZero:
                tables["head"] = withU16(tables["head"], 18, 0);
                break;
            case Damage::HeadLocaFormat:
                tables["head"] = withU16(tables["head"], 50, 2);
                break;
            case Damage::MaxpTruncated:
                tables["maxp"].chop(1);
                break;
            case Damage::MaxpVersion:
                tables["maxp"] = withU32(tables["maxp"], 0, 0x00005000);
                break;
            case Damage::MaxpNoGlyphs:
                tables["maxp"] = withU16(tables["maxp"], 4, 0);
                break;
            case Damage::HheaTruncated:
                tables["hhea"].chop(1);
                break;
            case Damage::HheaNoMetrics:
                tables["hhea"] = withU16(tables["hhea"], 34, 0);
                break;
            case Damage::HheaTooManyMetrics:
                tables["hhea"] = withU16(tables["hhea"], 34, 7);
                break;
            case Damage::HmtxTruncated:
                tables["hmtx"].chop(1);
                break;
            case Damage::LocaTruncated:
                tables["loca"].chop(1);
                break;
            case Damage::LocaPastGlyf:
                tables["loca"] = withU16(tables["loca"], 12, int(tables["glyf"].size() / 2) + 1);
                break;
            case Damage::LocaDescending:
                tables["loca"] = withU16(tables["loca"], 6, int(glyph4 / 2) + 1);
                break;
            case Damage::GlyfTruncated:
                tables["glyf"].truncate(glyph5 + 12);
                break;
            case Damage::GlyphHeaderTruncated:
                tables["loca"] = withU16(tables["loca"], 6, int((glyph2 + 8) / 2));
                break;
            case Damage::ComponentPastGlyph:
                tables["loca"] = withU16(tables["loca"], 10, int((glyph4 + 22) / 2));
                break;
            case Damage::ComponentMoreWithoutRecord:
                tables["glyf"] = withU16(tables["glyf"], glyph4 + 18, ARG_1_AND_2_ARE_WORDS | ARGS_ARE_XY_VALUES | MORE_COMPONENTS);
                break;
            case Damage::ComponentIndex:
                break;
            case Damage::ComponentInstructionsCount:
                tables["glyf"] = withU16(tables["glyf"], glyph4 + 18, ARG_1_AND_2_ARE_WORDS | ARGS_ARE_XY_VALUES | WE_HAVE_INSTRUCTIONS);
                break;
            case Damage::ComponentInstructionsPast:
                tables["glyf"] = withU16(tables["glyf"], glyph4 + 18, ARG_1_AND_2_ARE_WORDS | ARGS_ARE_XY_VALUES | WE_HAVE_INSTRUCTIONS);
                tables["loca"] = withU16(tables["loca"], 10, int(glyph5 / 2) + 1);
                break;
        }
        return tables;
    }

private:
    static constexpr const char* BASIC_SUBSET_FILE =
        "00010000000900800003001063767420006400C80000009C000000046670676DB0002C2D000000A000000004676C7966"
        "0D301174000000A40000008868656164623E43A10000012C0000003668686561064202C10000016400000024686D7478"
        "08FC00FA00000188000000106C6F636100680048000001980000000A6D617870001B000F000001A40000002070726570"
        "B0002B00000001C400000003006400C8B0002C2D00010032000001C202BC000300000101010100320000019000000000"
        "02BC0000FD44000000010064000000C802BC00030000010101010064000000640000000002BC0000FD44000000010000"
        "000001F401F400030000010101010000000001F40000000001F40000FE0C0000FFFF00640000032002BC002300010000"
        "000000030002012C0000000000010000000100003DAA6F625F0F3CF5000B03E800000000000000000000000000000000"
        "00000000032002BC000000080002000000000000000100000320FF380000038400000000032000010000000000000000"
        "000000000000000401F40032012C00640258000003840064000000120024003600440000000100000004000400010008"
        "0002000200000000000100000010000000020001B0002B00";
};

}   // namespace pdftest

#endif // TRUETYPETESTFONTS_H
