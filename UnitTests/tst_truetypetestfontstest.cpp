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

// The builder of the TrueType fonts of the tests (truetypetestfonts.h) and the families registered from the font of
// the repository (contenttestfonts.h). The rows of the subset of a font and of its embedding stand on both, so the
// builder has rows of its own: every expected byte is worked out here by hand from the formats named in the head of
// truetypetestfonts.h (OpenType 1.9.1, Apple's TrueType Reference Manual), the file of the expected subset was
// computed by a second, independent program, and FreeType - through the fonts of the library - reads what the builder
// writes. The facts of the font of the repository were read from the file by an independent reader of the "cmap" and
// "hmtx" tables; a row compares them with what Qt and the reader of the builder give.

#include "contenttestfonts.h"
#include "truetypetestfonts.h"

#include "pdfcontentfonts.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfparser.h"
#include "pdftruetypesubsetter.h"

#include <QFont>
#include <QFontDatabase>
#include <QRawFont>
#include <QRectF>
#include <QtTest>

#include <cmath>
#include <set>
#include <vector>

using Fonts = pdftest::TrueTypeTestFonts;
using Families = pdftest::ContentTestFonts;

/// Helpers of the rows
class TrueTypeTestFontsTestHelper
{
public:
    /// The tags of the tables, which one set has and the other one lacks, or which differ
    static std::set<QByteArray> getChangedTables(const Fonts::Tables& first, const Fonts::Tables& second)
    {
        std::set<QByteArray> changed;
        for (const auto& item : first)
        {
            const auto it = second.find(item.first);
            if (it == second.end() || it->second != item.second)
            {
                changed.insert(item.first);
            }
        }
        for (const auto& item : second)
        {
            if (!first.count(item.first))
            {
                changed.insert(item.first);
            }
        }
        return changed;
    }

    /// The boxes of the outlines of two-byte codes shown in a Type 0 font (/Identity-H, /CIDToGIDMap /Identity: the
    /// code is the glyph index) with \p fontFile as its /FontFile2, realized by FreeType in the size 100 - with a
    /// font of 1000 units per em a unit of the font is 0.1 here. A code without an outline gives a null rectangle.
    /// \returns false with \p error, when the library refuses the font
    static bool showCodes(const QByteArray& fontFile, const QByteArray& codes, std::vector<QRectF>* boxes, QString* error)
    {
        boxes->clear();

        pdf::PDFDocumentBuilder builder;
        builder.createDocument();

        pdf::PDFDictionaryBuilder streamDictionary;
        streamDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(pdf::PDFInteger(fontFile.size())));
        streamDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length1"), pdf::PDFObject::createInteger(pdf::PDFInteger(fontFile.size())));
        QByteArray data = fontFile;
        const pdf::PDFObjectReference reference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(streamDictionary), std::move(data))));
        pdf::PDFDocument document = builder.build();

        const QByteArray fontDictionary = "<< /Type /Font /Subtype /Type0 /BaseFont /TestFont /Encoding /Identity-H /DescendantFonts [ << /Type /Font "
                                          "/Subtype /CIDFontType2 /BaseFont /TestFont /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> "
                                          "/FontDescriptor << /Type /FontDescriptor /FontName /TestFont /Flags 4 /FontBBox [0 0 800 700] /ItalicAngle 0 "
                                          "/Ascent 800 /Descent -200 /CapHeight 700 /StemV 80 /FontFile2 " + QByteArray::number(qlonglong(reference.objectNumber)) + " " +
                                          QByteArray::number(qlonglong(reference.generation)) + " R >> /DW 1000 /CIDToGIDMap /Identity >> ] >>";

        try
        {
            pdf::PDFParser parser(fontDictionary, nullptr, pdf::PDFParser::None);
            pdf::PDFRenderErrorReporterDummy reporter;
            const pdf::PDFFontPointer font = pdf::PDFFont::createFont(parser.getObject(), "F1", &document);
            const pdf::PDFRealizedFontPointer realizedFont = pdf::PDFRealizedFont::createRealizedFont(font, 100.0, &reporter);
            if (!realizedFont)
            {
                *error = QStringLiteral("no realized font");
                return false;
            }

            pdf::TextSequence sequence;
            realizedFont->fillTextSequence(codes, sequence, &reporter);
            for (const pdf::TextSequenceItem& item : sequence.items)
            {
                boxes->push_back((item.glyph && !item.glyph->isEmpty()) ? item.glyph->getBoundingRect() : QRectF());
            }
        }
        catch (const pdf::PDFException& exception)
        {
            *error = exception.getMessage();
            return false;
        }
        return true;
    }

    /// Two rectangles are the same up to the precision of the 26.6 numbers of FreeType
    static bool isSameBox(const QRectF& box, qreal left, qreal bottom, qreal right, qreal top)
    {
        const qreal epsilon = 0.01;
        return std::abs(box.left() - left) < epsilon && std::abs(box.top() - bottom) < epsilon && std::abs(box.right() - right) < epsilon && std::abs(box.bottom() - top) < epsilon;
    }

    static QByteArray describe(const QRectF& box)
    {
        return QStringLiteral("[%1 %2 %3 %4]").arg(box.left()).arg(box.top()).arg(box.right()).arg(box.bottom()).toLatin1();
    }
};

using Helper = TrueTypeTestFontsTestHelper;

class TrueTypeTestFontsTest : public QObject
{
    Q_OBJECT

private slots:
    void numbers();
    void checksum();
    void simpleGlyphBytes();
    void compositeGlyphBytes();
    void basicFontTables();
    void longLocaAndAlignment();
    void nameTableBytes();
    void os2PostAndFvarTables();
    void fontFileLayout();
    void fontFileRoundTrip();
    void fontFileRefused();
    void withTableReplaces();
    void basicSubsetFileByHand();
    void fontsOfTheRows();
    void damagedFonts_data();
    void damagedFonts();
    void freeTypeReadsBuiltFonts();
    void repositoryFontFacts();
    void registeredFamilyResolves();
    void synthesizedStyleOfRegisteredFamily();
    void familiesWithRestrictions();
    void variableFamily();
    void damagedFamily();
};

void TrueTypeTestFontsTest::numbers()
{
    QByteArray data;
    Fonts::appendU16(&data, 0x1234);
    Fonts::appendU16(&data, -200);
    Fonts::appendU32(&data, 0xB1B0AFBAu);
    QCOMPARE(data.toHex(), QByteArray("1234ff38b1b0afba"));

    QCOMPARE(Fonts::readU16(data, 0), 0x1234);
    QCOMPARE(Fonts::readU16(data, 2), 0xFF38);
    QCOMPARE(Fonts::readI16(data, 2), -200);
    QCOMPARE(Fonts::readU32(data, 4), quint32(0xB1B0AFBAu));

    // Outside of the data: 0, never a read past the end
    QCOMPARE(Fonts::readU16(data, 7), 0);
    QCOMPARE(Fonts::readU16(data, -1), 0);
    QCOMPARE(Fonts::readU32(data, 5), quint32(0));

    QCOMPARE(Fonts::withU16(data, 2, 0x00C8).toHex(), QByteArray("123400c8b1b0afba"));
    QCOMPARE(Fonts::withU32(data, 0, 0x5F0F3CF5u).toHex(), QByteArray("5f0f3cf5b1b0afba"));
    QCOMPARE(Fonts::withU16(data, 7, 1), data);
    QCOMPARE(Fonts::withU32(data, 5, 1), data);
}

void TrueTypeTestFontsTest::checksum()
{
    // The sum of the 32-bit words modulo 2^32; the last word padded with zeros
    QCOMPARE(Fonts::getChecksum(QByteArray()), quint32(0));
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("0000000100000002")), quint32(3));
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("FFFFFFFF00000002")), quint32(1));
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("01")), quint32(0x01000000));
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("0000000112")), quint32(0x12000001));
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("B0002B")), quint32(0xB0002B00u));

    // The tables of the expected subset, as its records name them: "cvt " 00 64 00 C8, "loca" 0 18 36 54 68 (ten
    // bytes: 0000 0012 + 0024 0036 + 0044 0000), "hmtx" 01F4 0032 + 012C 0064 + 0258 0000 + 0384 0064
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("006400C8")), quint32(0x006400C8));
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("00000012002400360044")), quint32(0x00680048));
    QCOMPARE(Fonts::getChecksum(QByteArray::fromHex("01F40032012C00640258000003840064")), quint32(0x08FC00FA));
}

void TrueTypeTestFontsTest::simpleGlyphBytes()
{
    // The bar [100 0 200 700]: one contour, the box, the last point 3, no instructions, four flags "on the curve",
    // the x coordinates as differences (100, 0, +100, 0), the y coordinates (0, +700, 0, -700): 34 bytes
    const Fonts::Glyph bar = Fonts::createRectangleGlyph(100, 0, 200, 700, 300);
    QCOMPARE(bar.advance, 300);
    QCOMPARE(bar.leftSideBearing, 100);
    QCOMPARE(Fonts::createGlyphData(bar).toHex().toUpper(),
             QByteArray("0001" "0064" "0000" "00C8" "02BC" "0003" "0000" "01010101" "0064" "0000" "0064" "0000" "0000" "02BC" "0000" "FD44"));

    // A glyph without an outline has no bytes
    QVERIFY(Fonts::createGlyphData(Fonts::createEmptyGlyph(250)).isEmpty());

    // Two contours, a point off the curve, instructions: the ends of the contours 2 and 5, three instruction bytes,
    // the flags 01 00 01 01 01 01; x: 0 10 20 | 30 30 40 as differences 0 10 10 10 0 10; y: 0 20 0 | 0 10 0 as
    // differences 0 20 -20 0 10 -10; the box 0 0 40 20
    Fonts::Glyph glyph;
    glyph.contours.push_back({ Fonts::Point{ 0, 0, true }, Fonts::Point{ 10, 20, false }, Fonts::Point{ 20, 0, true } });
    glyph.contours.push_back({ Fonts::Point{ 30, 0, true }, Fonts::Point{ 30, 10, true }, Fonts::Point{ 40, 0, true } });
    glyph.instructions = QByteArray::fromHex("B0002B");
    QCOMPARE(Fonts::createGlyphData(glyph).toHex().toUpper(),
             QByteArray("0002" "0000" "0000" "0028" "0014" "0002" "0005" "0003" "B0002B" "010001010101"
                        "0000" "000A" "000A" "000A" "0000" "000A" "0000" "0014" "FFEC" "0000" "000A" "FFF6"));
}

void TrueTypeTestFontsTest::compositeGlyphBytes()
{
    // The pair of the basic font: numberOfContours -1, the box 100 0 800 700; the glyph 2 at (0, 0) with the flags
    // ARG_1_AND_2_ARE_WORDS | ARGS_ARE_XY_VALUES | MORE_COMPONENTS = 0x0023; the glyph 3 at (300, 0) with 0x0003
    const Fonts::Description basic = Fonts::createBasicDescription();
    QCOMPARE(Fonts::createGlyphData(basic.glyphs[4]).toHex().toUpper(),
             QByteArray("FFFF" "0064" "0000" "0320" "02BC" "0023" "0002" "0000" "0000" "0003" "0003" "012C" "0000"));

    // The four sizes of a component record and the instructions behind the last one (56 bytes):
    //   6   0x0022 (XY | MORE), the glyph 1, the bytes 10 and 20
    //   10  0x002B (WORDS | XY | SCALE | MORE), the glyph 2, 300 and 0, the scale 1.0
    //   10  0x0062 (XY | MORE | X_AND_Y_SCALE), the glyph 1, the bytes 30 and 40, two scales
    //   16  0x0183 (WORDS | XY | TWO_BY_TWO | INSTRUCTIONS), the glyph 2, 600 and 0, four scales
    //   the count 2, the instructions 4B 4B
    const Fonts::Description sizes = Fonts::createComponentSizesDescription();
    const QByteArray data = Fonts::createGlyphData(sizes.glyphs[3]);
    QCOMPARE(data.size(), qsizetype(56));
    QCOMPARE(data.toHex().toUpper(),
             QByteArray("FFFF" "0000" "0000" "044C" "02E4"
                        "0022" "0001" "0A" "14"
                        "002B" "0002" "012C" "0000" "4000"
                        "0062" "0001" "1E" "28" "4000" "4000"
                        "0183" "0002" "0258" "0000" "4000" "0000" "0000" "4000"
                        "0002" "4B4B"));

    // The offsets the rows of the subsetter name: the glyph indices at 12, 18, 28, 38, the instructions at 54
    QCOMPARE(Fonts::readU16(data, 12), 1);
    QCOMPARE(Fonts::readU16(data, 18), 2);
    QCOMPARE(Fonts::readU16(data, 28), 1);
    QCOMPARE(Fonts::readU16(data, 38), 2);
    QCOMPARE(data.mid(54), QByteArray::fromHex("4B4B"));
}

void TrueTypeTestFontsTest::basicFontTables()
{
    const Fonts::Tables tables = Fonts::createTables(Fonts::createBasicDescription());
    const std::set<QByteArray> expectedTags = { "cvt ", "fpgm", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "prep" };
    std::set<QByteArray> tags;
    for (const auto& item : tables)
    {
        tags.insert(item.first);
    }
    QVERIFY(tags == expectedTags);

    // The glyphs are 34, 0, 34, 34, 26 and 34 bytes long (a rectangle 34, the pair 26; no padding with the alignment
    // 2): the offsets 0, 34, 34, 68, 102, 128, 162, in "loca" divided by two
    QCOMPARE(tables.at("glyf").size(), qsizetype(162));
    QCOMPARE(tables.at("loca").toHex().toUpper(), QByteArray("0000" "0011" "0011" "0022" "0033" "0040" "0051"));

    // Five long metrics (500 50, 250 0, 300 100, 600 0, 900 100) and the left side bearing 10 of the glyph 5
    QCOMPARE(tables.at("hmtx").toHex().toUpper(), QByteArray("01F40032" "00FA0000" "012C0064" "02580000" "03840064" "000A"));

    // "head": the versions, checkSumAdjustment 0 (the font file sets it), the magic number, the flags 0x000B, 1000
    // units per em, the dates 0, the box 0 0 800 700, macStyle 0, lowestRecPPEM 8, fontDirectionHint 2, "loca" of
    // 16-bit values, glyphDataFormat 0
    QCOMPARE(tables.at("head").toHex().toUpper(),
             QByteArray("00010000" "00010000" "00000000" "5F0F3CF5" "000B" "03E8" "0000000000000000" "0000000000000000"
                        "0000" "0000" "0320" "02BC" "0000" "0008" "0002" "0000" "0000"));

    // "hhea": the ascender 800, the descender -200, lineGap 0, advanceWidthMax 900, minLeftSideBearing 0 (the box),
    // minRightSideBearing 0, xMaxExtent 800, the caret 1 / 0 / 0, four reserved words, metricDataFormat 0, five long
    // metrics
    QCOMPARE(tables.at("hhea").toHex().toUpper(),
             QByteArray("00010000" "0320" "FF38" "0000" "0384" "0000" "0000" "0320" "0001" "0000" "0000" "0000" "0000" "0000" "0000" "0000" "0005"));

    // "maxp": six glyphs, four points and one contour at most, a composite of two components (eight points, two
    // contours), two zones, one function definition ("fpgm"), 16 stack elements, no instructions of a glyph, two
    // components, the depth 1
    QCOMPARE(tables.at("maxp").toHex().toUpper(),
             QByteArray("00010000" "0006" "0004" "0001" "0008" "0002" "0002" "0000" "0000" "0001" "0000" "0010" "0000" "0002" "0001"));

    QCOMPARE(tables.at("cvt ").toHex().toUpper(), QByteArray("006400C8"));
    QCOMPARE(tables.at("fpgm").toHex().toUpper(), QByteArray("B0002C2D"));
    QCOMPARE(tables.at("prep").toHex().toUpper(), QByteArray("B0002B"));
}

void TrueTypeTestFontsTest::longLocaAndAlignment()
{
    // "loca" of 32-bit offsets: the offsets themselves; "head" names the format
    Fonts::Description description = Fonts::createBasicDescription();
    description.isLongLoca = true;
    Fonts::Tables tables = Fonts::createTables(description);
    QCOMPARE(tables.at("loca").toHex().toUpper(), QByteArray("00000000" "00000022" "00000022" "00000044" "00000066" "00000080" "000000A2"));
    QCOMPARE(Fonts::readU16(tables.at("head"), 50), 1);
    QCOMPARE(tables.at("glyf"), Fonts::createTables(Fonts::createBasicDescription()).at("glyf"));

    // The alignment 4: 34 -> 36, 0, 36, 36, 26 -> 28, 36: the offsets 0, 36, 36, 72, 108, 136, 172
    description = Fonts::createBasicDescription();
    description.glyphAlignment = 4;
    tables = Fonts::createTables(description);
    QCOMPARE(tables.at("glyf").size(), qsizetype(172));
    QCOMPARE(tables.at("loca").toHex().toUpper(), QByteArray("0000" "0012" "0012" "0024" "0036" "0044" "0056"));
    QCOMPARE(tables.at("glyf").mid(34, 2), QByteArray(2, '\0'));

    // One long metric per glyph without numberOfHMetrics: six records
    description = Fonts::createBasicDescription();
    description.numberOfHMetrics = -1;
    tables = Fonts::createTables(description);
    QCOMPARE(tables.at("hmtx").toHex().toUpper(), QByteArray("01F40032" "00FA0000" "012C0064" "02580000" "03840064" "0384000A"));
    QCOMPARE(Fonts::readU16(tables.at("hhea"), 34), 6);
}

void TrueTypeTestFontsTest::nameTableBytes()
{
    // The format 0, five records, the strings behind them (6 + 5 x 12 = 66 = 0x42); a record: platform 3, encoding 1,
    // language 0x0409, the name, the length and the offset of its UTF-16BE string. The strings: "AB" (4 bytes at 0),
    // "R" (2 at 4), "AB R test" (18 at 6), "AB R" (8 at 24), "AB-R" (8 at 32)
    const QByteArray table = Fonts::createNameTable(QStringLiteral("AB"), QStringLiteral("R"), QStringLiteral("AB-R"));
    QCOMPARE(table.size(), qsizetype(106));
    QCOMPARE(table.left(66).toHex().toUpper(),
             QByteArray("0000" "0005" "0042"
                        "0003" "0001" "0409" "0001" "0004" "0000"
                        "0003" "0001" "0409" "0002" "0002" "0004"
                        "0003" "0001" "0409" "0003" "0012" "0006"
                        "0003" "0001" "0409" "0004" "0008" "0018"
                        "0003" "0001" "0409" "0006" "0008" "0020"));
    QCOMPARE(table.mid(66, 6).toHex().toUpper(), QByteArray("00410042" "0052"));
    QCOMPARE(table.mid(66 + 32).toHex().toUpper(), QByteArray("00410042" "002D0052"));

    // A character outside of Latin-1 is one UTF-16 unit
    const QByteArray czech = Fonts::createNameTable(QString(QChar(0x0160)), QStringLiteral("R"), QStringLiteral("S"));
    QCOMPARE(czech.mid(66, 2).toHex().toUpper(), QByteArray("0160"));
}

void TrueTypeTestFontsTest::os2PostAndFvarTables()
{
    const QByteArray os2 = Fonts::createOs2Table(700, 8, 0x0020, 0x0802, 660);
    QCOMPARE(os2.size(), qsizetype(96));
    QCOMPARE(Fonts::readU16(os2, 0), 2);
    QCOMPARE(Fonts::readU16(os2, 4), 700);
    QCOMPARE(Fonts::readU16(os2, 6), 5);
    QCOMPARE(Fonts::readU16(os2, 8), 8);
    QCOMPARE(Fonts::readU16(os2, 30), 0x0802);
    QCOMPARE(Fonts::readU16(os2, 62), 0x0020);
    QCOMPARE(Fonts::readU16(os2, 88), 660);

    // Every other byte is zero: the named fields are 02 BC, 00 05, 00 08, 08 02, 00 20, 02 94 and the version 00 02
    int nonZeroBytes = 0;
    for (const char byte : os2)
    {
        nonZeroBytes += byte != 0 ? 1 : 0;
    }
    QCOMPARE(nonZeroBytes, 10);

    // -12 degrees as a 16.16 number is 0xFFF40000; underlinePosition -100, underlineThickness 50
    QCOMPARE(Fonts::createPostTable(quint32(-12 * 65536), true).toHex().toUpper(),
             QByteArray("00030000" "FFF40000" "FF9C" "0032" "00000001" "00000000000000000000000000000000"));
    QCOMPARE(Fonts::createPostTable(0, false).mid(4, 12).toHex().toUpper(), QByteArray("00000000" "FF9C" "0032" "00000000"));

    // "fvar": the version 1.0, the axes at 16, one axis of 20 bytes, no instance (the size of one: 4 x 1 + 4)
    QCOMPARE(Fonts::createFvarTable().toHex().toUpper(),
             QByteArray("0001" "0000" "0010" "0002" "0001" "0014" "0000" "0008" "77676874" "01900000" "01900000" "01900000" "0000" "0100"));
}

void TrueTypeTestFontsTest::fontFileLayout()
{
    // Three tables of 4, 3 and 5 bytes with the tags in another order than given: the offset table (numTables 3,
    // searchRange 16 x 2 = 32, entrySelector 1, rangeShift 48 - 32 = 16), three records ascending by the tag (the
    // tables begin at 12 + 48 = 60, each at a multiple of four), the tables padded - the last one too: 60 + 4 + 4 + 8
    Fonts::Tables tables;
    tables["prep"] = QByteArray::fromHex("B0002B");
    tables["cvt "] = QByteArray::fromHex("006400C8");
    tables["fpgm"] = QByteArray::fromHex("0102030405");
    const QByteArray file = Fonts::createFontFile(tables);
    QCOMPARE(file.toHex().toUpper(),
             QByteArray("00010000" "0003" "0020" "0001" "0010"
                        "63767420" "006400C8" "0000003C" "00000004"
                        "6670676D" "06020304" "00000040" "00000005"
                        "70726570" "B0002B00" "00000048" "00000003"
                        "006400C8" "0102030405000000" "B0002B00"));

    // Nine tables: searchRange 16 x 8, entrySelector 3, rangeShift 16; "head" gets its checkSumAdjustment, so the
    // words of the whole file sum up to 0xB1B0AFBA, and its checksum in the record is the one with the adjustment 0
    const Fonts::Tables basic = Fonts::createTables(Fonts::createBasicDescription());
    const QByteArray basicFile = Fonts::createFontFile(basic);
    QCOMPARE(basicFile.left(12).toHex().toUpper(), QByteArray("00010000" "0009" "0080" "0003" "0010"));
    QCOMPARE(basicFile.size() % 4, qsizetype(0));
    QCOMPARE(Fonts::getChecksum(basicFile), quint32(0xB1B0AFBAu));

    qsizetype expectedOffset = 12 + 16 * 9;
    QByteArray previousTag;
    for (int i = 0; i < 9; ++i)
    {
        const qsizetype record = 12 + 16 * i;
        const QByteArray tag = basicFile.mid(record, 4);
        QVERIFY2(previousTag < tag, tag.constData());
        previousTag = tag;
        QVERIFY2(basic.count(tag) == 1, tag.constData());
        QCOMPARE(qsizetype(Fonts::readU32(basicFile, record + 8)), expectedOffset);
        QCOMPARE(qsizetype(Fonts::readU32(basicFile, record + 12)), basic.at(tag).size());
        QCOMPARE(Fonts::readU32(basicFile, record + 4), Fonts::getChecksum(basic.at(tag)));
        expectedOffset += (basic.at(tag).size() + 3) / 4 * 4;
    }
    QCOMPARE(basicFile.size(), expectedOffset);
    QVERIFY(Fonts::readU32(basic.at("head"), 8) == 0);

    // A file without "head" has no adjustment and is written all the same
    QCOMPARE(Fonts::createFontFile(Fonts::createDamagedTables(Fonts::Damage::NoHead)).left(6).toHex().toUpper(), QByteArray("00010000" "0008"));
}

void TrueTypeTestFontsTest::fontFileRoundTrip()
{
    const Fonts::Tables tables = Fonts::createTables(Fonts::createBasicDescription());
    const QByteArray file = Fonts::createFontFile(tables);

    Fonts::Tables read;
    QVERIFY(Fonts::readFontFile(file, &read));

    // Every table comes back without its padding; "head" with the adjustment of the file
    const std::set<QByteArray> expectedChanged = { "head" };
    QVERIFY(Helper::getChangedTables(tables, read) == expectedChanged);
    QCOMPARE(read.at("prep").size(), qsizetype(3));
    QCOMPARE(Fonts::withU32(read.at("head"), 8, 0), tables.at("head"));
    QVERIFY(Fonts::readU32(read.at("head"), 8) != 0);

    // Written again, the file is the same
    QCOMPARE(Fonts::createFontFile(read), file);
}

void TrueTypeTestFontsTest::fontFileRefused()
{
    const QByteArray file = Fonts::createFontFile(Fonts::createTables(Fonts::createBasicDescription()));
    Fonts::Tables tables;

    // Shorter than the offset table
    tables["x"] = QByteArray("x");
    QVERIFY(!Fonts::readFontFile(file.left(11), &tables));
    QVERIFY(tables.empty());

    // The records end behind the file
    QVERIFY(!Fonts::readFontFile(file.left(12 + 16 * 9 - 1), &tables));

    // The last table ("prep", 3 bytes and one of padding) ends behind the file: without two bytes of the file
    QVERIFY(Fonts::readFontFile(file.left(file.size() - 1), &tables));
    QVERIFY(!Fonts::readFontFile(file.left(file.size() - 2), &tables));
    QVERIFY(tables.empty());

    // An offset and a length, whose sum does not fit 32 bits: the record of "cvt " (the first one) with the offset
    // 0xFFFFFFFF and the length 2
    QByteArray overflowing = Fonts::withU32(file, 12 + 8, 0xFFFFFFFFu);
    overflowing = Fonts::withU32(overflowing, 12 + 12, 2);
    QVERIFY(!Fonts::readFontFile(overflowing, &tables));

    // More than 256 tables
    QByteArray many(12 + 16 * 257, '\0');
    many = Fonts::withU16(many, 4, 257);
    QVERIFY(!Fonts::readFontFile(many, &tables));
    many = Fonts::withU16(many, 4, 256);
    QVERIFY(Fonts::readFontFile(many, &tables));

    // withTable of such a file gives nothing
    QVERIFY(Fonts::withTable(file.left(11), "name", QByteArray("x")).isEmpty());
}

void TrueTypeTestFontsTest::withTableReplaces()
{
    const Fonts::Tables basic = Fonts::createTables(Fonts::createBasicDescription());
    const QByteArray file = Fonts::createFontFile(basic);

    // A table added: ten tables, the others as they were, the file still sums up to the magic number
    const QByteArray name = Fonts::createNameTable(QStringLiteral("Test Sans"), QStringLiteral("Regular"), QStringLiteral("TestSans-Regular"));
    const QByteArray withName = Fonts::withTable(file, "name", name);
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(withName, &tables));
    QCOMPARE(tables.size(), size_t(10));
    QCOMPARE(tables.at("name"), name);
    const std::set<QByteArray> expectedAdded = { "head", "name" };
    QVERIFY(Helper::getChangedTables(basic, tables) == expectedAdded);
    QCOMPARE(Fonts::getChecksum(withName), quint32(0xB1B0AFBAu));

    // A table replaced
    const QByteArray withCvt = Fonts::withTable(file, "cvt ", QByteArray::fromHex("0001000200030004"));
    QVERIFY(Fonts::readFontFile(withCvt, &tables));
    QCOMPARE(tables.size(), size_t(9));
    QCOMPARE(tables.at("cvt ").toHex(), QByteArray("0001000200030004"));
    QCOMPARE(Fonts::getChecksum(withCvt), quint32(0xB1B0AFBAu));

    // A table removed: eight tables - searchRange 128, entrySelector 3, rangeShift 0
    const QByteArray withoutPrep = Fonts::withTable(file, "prep", QByteArray());
    QVERIFY(Fonts::readFontFile(withoutPrep, &tables));
    QCOMPARE(tables.size(), size_t(8));
    QVERIFY(!tables.count("prep"));
    QCOMPARE(withoutPrep.left(12).toHex().toUpper(), QByteArray("00010000" "0008" "0080" "0003" "0000"));
    QCOMPARE(Fonts::getChecksum(withoutPrep), quint32(0xB1B0AFBAu));
}

void TrueTypeTestFontsTest::basicSubsetFileByHand()
{
    // The expected subset of the basic font for the wanted glyph 4 (the row basicSubsetBytes of the subsetter). The
    // literal was computed by a second program, which shares no code with the builder; here its parts are compared
    // with the values worked out by hand, and the builder gives the same file from the description of the subset.
    const QByteArray file = Fonts::getBasicSubsetFile();
    QCOMPARE(file.size(), qsizetype(456));
    QCOMPARE(file.left(12).toHex().toUpper(), QByteArray("00010000" "0009" "0080" "0003" "0010"));

    struct Record
    {
        const char* tag;
        quint32 offset;
        quint32 length;
    };
    const Record records[] = { { "cvt ", 156, 4 }, { "fpgm", 160, 4 }, { "glyf", 164, 136 }, { "head", 300, 54 }, { "hhea", 356, 36 },
                               { "hmtx", 392, 16 }, { "loca", 408, 10 }, { "maxp", 420, 32 }, { "prep", 452, 3 } };
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(file, &tables));
    QCOMPARE(tables.size(), size_t(9));
    for (int i = 0; i < 9; ++i)
    {
        const qsizetype record = 12 + 16 * i;
        QCOMPARE(file.mid(record, 4), QByteArray(records[i].tag));
        QCOMPARE(Fonts::readU32(file, record + 8), records[i].offset);
        QCOMPARE(Fonts::readU32(file, record + 12), records[i].length);
        QByteArray table = tables.at(records[i].tag);
        if (QByteArray(records[i].tag) == "head")
        {
            table = Fonts::withU32(table, 8, 0);
        }
        QCOMPARE(Fonts::readU32(file, record + 4), Fonts::getChecksum(table));
    }
    QCOMPARE(Fonts::getChecksum(file), quint32(0xB1B0AFBAu));
    QCOMPARE(file.right(1), QByteArray(1, '\0'));

    // "glyf": the glyph 0 [50 0 450 700], the bar, the box [0 0 500 500] - 34 bytes and two of padding each -, the
    // pair with the components renumbered to 1 and 2 (26 bytes and two of padding)
    const QByteArray glyf = tables.at("glyf");
    QCOMPARE(glyf.mid(0, 36).toHex().toUpper(),
             QByteArray("0001" "0032" "0000" "01C2" "02BC" "0003" "0000" "01010101" "0032" "0000" "0190" "0000" "0000" "02BC" "0000" "FD44" "0000"));
    QCOMPARE(glyf.mid(36, 36).toHex().toUpper(),
             QByteArray("0001" "0064" "0000" "00C8" "02BC" "0003" "0000" "01010101" "0064" "0000" "0064" "0000" "0000" "02BC" "0000" "FD44" "0000"));
    QCOMPARE(glyf.mid(72, 36).toHex().toUpper(),
             QByteArray("0001" "0000" "0000" "01F4" "01F4" "0003" "0000" "01010101" "0000" "0000" "01F4" "0000" "0000" "01F4" "0000" "FE0C" "0000"));
    QCOMPARE(glyf.mid(108).toHex().toUpper(),
             QByteArray("FFFF" "0064" "0000" "0320" "02BC" "0023" "0001" "0000" "0000" "0003" "0002" "012C" "0000" "0000"));

    QCOMPARE(tables.at("loca").toHex().toUpper(), QByteArray("0000" "0012" "0024" "0036" "0044"));
    QCOMPARE(tables.at("hmtx").toHex().toUpper(), QByteArray("01F40032" "012C0064" "02580000" "03840064"));
    QCOMPARE(tables.at("cvt ").toHex().toUpper(), QByteArray("006400C8"));
    QCOMPARE(tables.at("fpgm").toHex().toUpper(), QByteArray("B0002C2D"));
    QCOMPARE(tables.at("prep").toHex().toUpper(), QByteArray("B0002B"));

    // "head", "hhea", "maxp": those of the basic font (the row basicFontTables) with indexToLocFormat 0, four long
    // metrics and four glyphs - and nothing else changed
    const Fonts::Tables basic = Fonts::createTables(Fonts::createBasicDescription());
    QCOMPARE(Fonts::withU32(tables.at("head"), 8, 0), basic.at("head"));
    QCOMPARE(tables.at("hhea"), Fonts::withU16(basic.at("hhea"), 34, 4));
    QCOMPARE(tables.at("maxp"), Fonts::withU16(basic.at("maxp"), 4, 4));

    // The builder writes the same file from the description of the subset
    QCOMPARE(Fonts::createFontFile(Fonts::createTables(Fonts::createBasicSubsetDescription())), file);
}

void TrueTypeTestFontsTest::fontsOfTheRows()
{
    // The chain: the glyphs 2 ... depth + 1 are composites of the glyph before them
    const Fonts::Description chain = Fonts::createChainDescription(3);
    QCOMPARE(chain.glyphs.size(), size_t(5));
    QVERIFY(chain.glyphs[0].components.empty());
    QVERIFY(chain.glyphs[1].components.empty());
    QCOMPARE(chain.glyphs[2].components.size(), size_t(1));
    QCOMPARE(chain.glyphs[2].components[0].glyph, 1);
    QCOMPARE(chain.glyphs[3].components[0].glyph, 2);
    QCOMPARE(chain.glyphs[4].components[0].glyph, 3);
    QCOMPARE(Fonts::createChainDescription(0).glyphs.size(), size_t(2));
    QCOMPARE(Fonts::createChainDescription(17).glyphs.size(), size_t(19));

    // The cycles: 1 -> 2 -> 1, and 1 -> 1 beside a rectangle
    const Fonts::Description cycle = Fonts::createCycleDescription(false);
    QCOMPARE(cycle.glyphs.size(), size_t(3));
    QCOMPARE(cycle.glyphs[1].components[0].glyph, 2);
    QCOMPARE(cycle.glyphs[2].components[0].glyph, 1);
    const Fonts::Description selfCycle = Fonts::createCycleDescription(true);
    QCOMPARE(selfCycle.glyphs[1].components[0].glyph, 1);
    QVERIFY(selfCycle.glyphs[2].components.empty());

    // The shared component: the glyphs 2 and 3 name the glyph 4, the glyph 1 is used by nobody
    const Fonts::Description shared = Fonts::createSharedComponentDescription();
    QCOMPARE(shared.glyphs.size(), size_t(5));
    QCOMPARE(shared.glyphs[2].components[0].glyph, 4);
    QCOMPARE(shared.glyphs[3].components[0].glyph, 4);
    QVERIFY(shared.glyphs[1].components.empty() && shared.glyphs[4].components.empty());

    // The description of the subset: the glyphs 0, 2, 3, 4 of the basic font, the components 1 and 2
    const Fonts::Description subset = Fonts::createBasicSubsetDescription();
    QCOMPARE(subset.glyphs.size(), size_t(4));
    QCOMPARE(subset.glyphs[3].components[0].glyph, 1);
    QCOMPARE(subset.glyphs[3].components[1].glyph, 2);
    QCOMPARE(subset.glyphAlignment, 4);
}

void TrueTypeTestFontsTest::damagedFonts_data()
{
    // The table, which differs from the basic font, and what it is afterwards: its length (-1: the table is missing,
    // -2: not tested), or its bytes as hexadecimal digits, or one 16-bit number at an offset. In the basic font "loca"
    // is 0000 0011 0011 0022 0033 0040 0051 and the glyph 4 the bytes [102, 128) of "glyf" (the row basicFontTables).
    QTest::addColumn<int>("damage");
    QTest::addColumn<QByteArray>("tag");
    QTest::addColumn<int>("length");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<int>("offset");
    QTest::addColumn<int>("number");

    const QByteArray none;
    QTest::newRow("NoGlyf") << int(Fonts::Damage::NoGlyf) << QByteArray("glyf") << -1 << none << -1 << 0;
    QTest::newRow("Variable") << int(Fonts::Damage::Variable) << QByteArray("fvar") << 36 << none << 8 << 1;
    QTest::newRow("NoHead") << int(Fonts::Damage::NoHead) << QByteArray("head") << -1 << none << -1 << 0;
    QTest::newRow("NoHhea") << int(Fonts::Damage::NoHhea) << QByteArray("hhea") << -1 << none << -1 << 0;
    QTest::newRow("NoMaxp") << int(Fonts::Damage::NoMaxp) << QByteArray("maxp") << -1 << none << -1 << 0;
    QTest::newRow("NoHmtx") << int(Fonts::Damage::NoHmtx) << QByteArray("hmtx") << -1 << none << -1 << 0;
    QTest::newRow("NoLoca") << int(Fonts::Damage::NoLoca) << QByteArray("loca") << -1 << none << -1 << 0;
    QTest::newRow("HeadTruncated") << int(Fonts::Damage::HeadTruncated) << QByteArray("head") << 53 << none << -1 << 0;
    QTest::newRow("HeadMagic") << int(Fonts::Damage::HeadMagic) << QByteArray("head") << 54 << none << 14 << 0x3CF4;
    QTest::newRow("HeadUnitsPerEmZero") << int(Fonts::Damage::HeadUnitsPerEmZero) << QByteArray("head") << 54 << none << 18 << 0;
    QTest::newRow("HeadLocaFormat") << int(Fonts::Damage::HeadLocaFormat) << QByteArray("head") << 54 << none << 50 << 2;
    QTest::newRow("MaxpTruncated") << int(Fonts::Damage::MaxpTruncated) << QByteArray("maxp") << 31 << none << -1 << 0;
    QTest::newRow("MaxpVersion") << int(Fonts::Damage::MaxpVersion) << QByteArray("maxp") << 32 << none << 2 << 0x5000;
    QTest::newRow("MaxpNoGlyphs") << int(Fonts::Damage::MaxpNoGlyphs) << QByteArray("maxp") << 32 << none << 4 << 0;
    QTest::newRow("HheaTruncated") << int(Fonts::Damage::HheaTruncated) << QByteArray("hhea") << 35 << none << -1 << 0;
    QTest::newRow("HheaNoMetrics") << int(Fonts::Damage::HheaNoMetrics) << QByteArray("hhea") << 36 << none << 34 << 0;
    QTest::newRow("HheaTooManyMetrics") << int(Fonts::Damage::HheaTooManyMetrics) << QByteArray("hhea") << 36 << none << 34 << 7;
    QTest::newRow("HmtxTruncated") << int(Fonts::Damage::HmtxTruncated) << QByteArray("hmtx") << 21 << none << -1 << 0;
    QTest::newRow("LocaTruncated") << int(Fonts::Damage::LocaTruncated) << QByteArray("loca") << 13 << none << -1 << 0;

    // The end of the glyph 5 at 164 = 2 x 0x52, two bytes behind the 162 bytes of "glyf"
    QTest::newRow("LocaPastGlyf") << int(Fonts::Damage::LocaPastGlyf) << QByteArray("loca") << 14 << QByteArray("00000011001100220033004000" "52") << -1 << 0;
    // The glyph 3 from 104 = 2 x 0x34 to 102
    QTest::newRow("LocaDescending") << int(Fonts::Damage::LocaDescending) << QByteArray("loca") << 14 << QByteArray("000000110011003400330040" "0051") << -1 << 0;
    // "glyf" ends 12 bytes behind the start of the glyph 5 (128): 140 bytes
    QTest::newRow("GlyfTruncated") << int(Fonts::Damage::GlyfTruncated) << QByteArray("glyf") << 140 << none << -1 << 0;
    // The glyph 2 from 34 to 42 = 2 x 0x15: eight bytes
    QTest::newRow("GlyphHeaderTruncated") << int(Fonts::Damage::GlyphHeaderTruncated) << QByteArray("loca") << 14 << QByteArray("000000110011001500330040" "0051") << -1 << 0;
    // The glyph 4 from 102 to 124 = 2 x 0x3E: the header (10), the first record (8), the flags and the index of the
    // second one (4) - its arguments are outside
    QTest::newRow("ComponentPastGlyph") << int(Fonts::Damage::ComponentPastGlyph) << QByteArray("loca") << 14 << QByteArray("00000011001100220033003E" "0051") << -1 << 0;
    // The flags of the second record (at 102 + 10 + 8 = 120) with MORE_COMPONENTS: 0x0023
    QTest::newRow("ComponentMoreWithoutRecord") << int(Fonts::Damage::ComponentMoreWithoutRecord) << QByteArray("glyf") << 162 << none << 120 << 0x0023;
    // The index of the second record (at 122) is 6
    QTest::newRow("ComponentIndex") << int(Fonts::Damage::ComponentIndex) << QByteArray("glyf") << 162 << none << 122 << 6;
    // The flags of the second record with WE_HAVE_INSTRUCTIONS: 0x0103; the glyph ends behind the record (128)
    QTest::newRow("ComponentInstructionsCount") << int(Fonts::Damage::ComponentInstructionsCount) << QByteArray("glyf") << 162 << none << 120 << 0x0103;
}

void TrueTypeTestFontsTest::damagedFonts()
{
    QFETCH(int, damage);
    QFETCH(QByteArray, tag);
    QFETCH(int, length);
    QFETCH(QByteArray, bytes);
    QFETCH(int, offset);
    QFETCH(int, number);

    const Fonts::Tables basic = Fonts::createTables(Fonts::createBasicDescription());
    const Fonts::Tables damaged = Fonts::createDamagedTables(Fonts::Damage(damage));

    // One table differs, and only it
    const std::set<QByteArray> expectedChanged = { tag };
    const std::set<QByteArray> changed = Helper::getChangedTables(basic, damaged);
    QVERIFY2(changed == expectedChanged, QByteArray::number(qlonglong(changed.size())).constData());

    if (length == -1)
    {
        QVERIFY(!damaged.count(tag));
        return;
    }

    const QByteArray table = damaged.at(tag);
    QCOMPARE(table.size(), qsizetype(length));
    if (!bytes.isEmpty())
    {
        QCOMPARE(table.toHex().toUpper(), bytes);
    }
    if (offset >= 0)
    {
        QCOMPARE(Fonts::readU16(table, offset), number);
    }

    // A truncated table is the start of the whole one
    if (basic.count(tag) && table.size() < basic.at(tag).size())
    {
        QCOMPARE(table, basic.at(tag).left(table.size()));
    }
}

void TrueTypeTestFontsTest::freeTypeReadsBuiltFonts()
{
    // The last defect changes two tables (the row of the data above tests one): the flags 0x0103 and the glyph 4 from
    // 102 to 130 = 2 x 0x41 - the count 00 01 (the first bytes of the glyph 5) inside, its instruction byte outside
    const Fonts::Tables basic = Fonts::createTables(Fonts::createBasicDescription());
    const Fonts::Tables past = Fonts::createDamagedTables(Fonts::Damage::ComponentInstructionsPast);
    const std::set<QByteArray> expectedChanged = { "glyf", "loca" };
    QVERIFY(Helper::getChangedTables(basic, past) == expectedChanged);
    QCOMPARE(Fonts::readU16(past.at("glyf"), 120), 0x0103);
    QCOMPARE(past.at("loca").toHex().toUpper(), QByteArray("000000110011002200330041" "0051"));
    QCOMPARE(Fonts::readU16(past.at("glyf"), 128), 1);

    // An independent reader accepts the fonts of the builder: FreeType through a Type 0 font of the library, whose
    // codes are the glyph indices. The size 100 makes a unit of these fonts (1000 per em) 0.1.
    //   the basic font: the space without an outline, the bar [100 0 200 700], the box [0 0 500 500], the pair = the
    //   bar and the box moved by 300: [100 0 800 700], the extra glyph [10 10 400 400]. (The code 0 is the CID 0: the
    //   library draws no glyph for it - "treated as default whitespace" -, so the glyph 0 cannot be asked for this way.)
    std::vector<QRectF> boxes;
    QString error;
    QVERIFY2(Helper::showCodes(Fonts::createFontFile(basic), QByteArray::fromHex("000000010002000300040005"), &boxes, &error), qPrintable(error));
    QCOMPARE(boxes.size(), size_t(6));
    QVERIFY2(boxes[0].isNull(), Helper::describe(boxes[0]).constData());
    QVERIFY2(boxes[1].isNull(), Helper::describe(boxes[1]).constData());
    QVERIFY2(Helper::isSameBox(boxes[2], 10, 0, 20, 70), Helper::describe(boxes[2]).constData());
    QVERIFY2(Helper::isSameBox(boxes[3], 0, 0, 50, 50), Helper::describe(boxes[3]).constData());
    QVERIFY2(Helper::isSameBox(boxes[4], 10, 0, 80, 70), Helper::describe(boxes[4]).constData());
    QVERIFY2(Helper::isSameBox(boxes[5], 1, 1, 40, 40), Helper::describe(boxes[5]).constData());

    //   the expected subset (the row basicSubsetFileByHand): the glyphs 0, 2, 3, 4 as 0, 1, 2, 3 - the pair is still
    //   the bar and the box, through its renumbered components
    QVERIFY2(Helper::showCodes(Fonts::getBasicSubsetFile(), QByteArray::fromHex("0000000100020003"), &boxes, &error), qPrintable(error));
    QCOMPARE(boxes.size(), size_t(4));
    QVERIFY2(boxes[0].isNull(), Helper::describe(boxes[0]).constData());
    QVERIFY2(Helper::isSameBox(boxes[1], 10, 0, 20, 70), Helper::describe(boxes[1]).constData());
    QVERIFY2(Helper::isSameBox(boxes[2], 0, 0, 50, 50), Helper::describe(boxes[2]).constData());
    QVERIFY2(Helper::isSameBox(boxes[3], 10, 0, 80, 70), Helper::describe(boxes[3]).constData());

    //   the four sizes of a component record: the glyph 1 (the bar) moved by (10, 20), the glyph 2 (the box) by
    //   (300, 0), the bar by (30, 40), the box by (600, 0), every scale 1.0: from 110 to 1100, from 0 to 740
    QVERIFY2(Helper::showCodes(Fonts::createFontFile(Fonts::createTables(Fonts::createComponentSizesDescription())), QByteArray::fromHex("0003"), &boxes, &error), qPrintable(error));
    QCOMPARE(boxes.size(), size_t(1));
    QVERIFY2(Helper::isSameBox(boxes[0], 11, 0, 110, 74), Helper::describe(boxes[0]).constData());

    //   a chain of four composites ends in the box [0 0 500 500]
    QVERIFY2(Helper::showCodes(Fonts::createFontFile(Fonts::createTables(Fonts::createChainDescription(4))), QByteArray::fromHex("0005"), &boxes, &error), qPrintable(error));
    QCOMPARE(boxes.size(), size_t(1));
    QVERIFY2(Helper::isSameBox(boxes[0], 0, 0, 50, 50), Helper::describe(boxes[0]).constData());
}

void TrueTypeTestFontsTest::repositoryFontFacts()
{
    // The facts of LiberationSans-Regular.ttf the head of contenttestfonts.h names for the rows of the embedding
    const QByteArray file = Families::getRepositoryFontFile();
    QVERIFY(!file.isEmpty());
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(file, &tables));

    const QByteArray head = tables["head"];
    QCOMPARE(Fonts::readU16(head, 18), 2048);
    QCOMPARE(Fonts::readI16(head, 36), -1114);
    QCOMPARE(Fonts::readI16(head, 38), -621);
    QCOMPARE(Fonts::readI16(head, 40), 2666);
    QCOMPARE(Fonts::readI16(head, 42), 2007);
    QCOMPARE(Fonts::readU16(head, 44), 0);
    QCOMPARE(Fonts::readU16(head, 50), 1);
    QCOMPARE(Fonts::readU16(tables["maxp"], 4), 2620);
    QCOMPARE(Fonts::readI16(tables["hhea"], 4), 1854);
    QCOMPARE(Fonts::readI16(tables["hhea"], 6), -434);
    QCOMPARE(Fonts::readU16(tables["hhea"], 34), 2620);

    const QByteArray os2 = tables["OS/2"];
    QVERIFY(Fonts::readU16(os2, 0) >= 2);
    QCOMPARE(Fonts::readU16(os2, 4), 400);
    QCOMPARE(Fonts::readU16(os2, 8), 0);
    QCOMPARE(Fonts::readU16(os2, 30), 0x0805);
    QCOMPARE(Fonts::readU16(os2, 62), 0x0040);
    QCOMPARE(Fonts::readU16(os2, 88), 1409);
    QCOMPARE(Fonts::readU32(tables["post"], 4), quint32(0));
    QCOMPARE(Fonts::readU32(tables["post"], 12), quint32(0));
    QVERIFY(!tables.count("fvar"));
    QVERIFY(tables.count("glyf") && tables.count("cvt ") && tables.count("fpgm") && tables.count("prep"));

    // The glyphs of the characters (the "cmap" through Qt) and their advances (the long metric of the glyph)
    struct Character
    {
        char32_t codePoint;
        quint32 glyph;
        int advance;        ///< -1: not named
    };
    const Character characters[] = { { 0x0020, 3, 569 }, { 0x0041, 36, 1366 }, { 0x0042, 37, 1366 }, { 0x0043, 38, 1479 }, { 0x005A, 61, 1251 },
                                     { 0x0061, 68, 1139 }, { 0x0062, 69, 1139 }, { 0x0067, 74, 1139 }, { 0x002D, 16, 682 }, { 0x00A0, 98, 569 },
                                     { 0x00AD, 111, 682 }, { 0x00C1, 131, 1366 }, { 0x0416, 967, -1 }, { 0x20AC, 2088, -1 } };
    const QRawFont rawFont(file, 1000.0);
    QVERIFY(rawFont.isValid());
    for (const Character& character : characters)
    {
        const QList<quint32> glyphs = rawFont.glyphIndexesForString(QString::fromUcs4(&character.codePoint, 1));
        QCOMPARE(glyphs.size(), qsizetype(1));
        QCOMPARE(glyphs[0], character.glyph);
        if (character.advance >= 0)
        {
            QCOMPARE(Fonts::readU16(tables["hmtx"], 4 * qsizetype(character.glyph)), character.advance);
        }
    }

    // The space has no outline; "Á", the no-break space and the soft hyphen are composite glyphs ("loca" of 32-bit
    // offsets; numberOfContours -1)
    const QByteArray loca = tables["loca"];
    QCOMPARE(Fonts::readU32(loca, 4 * 3), Fonts::readU32(loca, 4 * 4));
    for (const int glyph : { 131, 98, 111 })
    {
        QCOMPARE(Fonts::readI16(tables["glyf"], qsizetype(Fonts::readU32(loca, 4 * qsizetype(glyph)))), -1);
    }
    QVERIFY(Fonts::readI16(tables["glyf"], qsizetype(Fonts::readU32(loca, 4 * 36))) > 0);
}

void TrueTypeTestFontsTest::registeredFamilyResolves()
{
    // The file of a family: the font of the repository with another "name" table and nothing else changed
    const QByteArray file = Families::createFamilyFile(Families::getEmbeddableFamily(), -1);
    Fonts::Tables source;
    Fonts::Tables tables;
    QVERIFY(Fonts::readFontFile(Families::getRepositoryFontFile(), &source));
    QVERIFY(Fonts::readFontFile(file, &tables));
    const std::set<QByteArray> expectedChanged = { "head", "name" };
    QVERIFY(Helper::getChangedTables(source, tables) == expectedChanged);
    QCOMPARE(tables["name"], Fonts::createNameTable(QStringLiteral("PDF4QT Test Sans"), QStringLiteral("Regular"), QStringLiteral("PDF4QTTestSans-Regular")));
    QCOMPARE(Fonts::getChecksum(file), quint32(0xB1B0AFBAu));

    QVERIFY(Families::registerEmbeddableFamily());
    QVERIFY(Families::registerEmbeddableFamily());
    QCOMPARE(QFontDatabase::families().count(Families::getEmbeddableFamily()), qsizetype(1));

    // A regular request of the family is the face of the file: its tables, its glyphs
    const QRawFont rawFont = Families::getRawFont(Families::getEmbeddableFamily(), false, false);
    QVERIFY(rawFont.isValid());
    QCOMPARE(rawFont.familyName(), Families::getEmbeddableFamily());
    QCOMPARE(rawFont.fontTable("glyf"), tables["glyf"]);
    QCOMPARE(rawFont.fontTable("hmtx"), tables["hmtx"]);
    QCOMPARE(rawFont.fontTable("name"), tables["name"]);
    QCOMPARE(rawFont.fontTable("OS/2"), tables["OS/2"]);
    QVERIFY(rawFont.fontTable("fvar").isEmpty());
    QCOMPARE(int(rawFont.unitsPerEm()), 2048);
    QCOMPARE(rawFont.glyphIndexesForString(QStringLiteral("A")), QList<quint32>{ 36 });
    QCOMPARE(rawFont.weight(), 400);
    QCOMPARE(rawFont.style(), QFont::StyleNormal);

    // The fsType of today's code: the face may be embedded and subset
    QVERIFY(pdf::PDFContentFontProvider::isEmbeddingPermitted(rawFont.fontTable("OS/2")));
    QVERIFY(pdf::PDFContentFontProvider::isSubsettingPermitted(rawFont.fontTable("OS/2")));
}

void TrueTypeTestFontsTest::synthesizedStyleOfRegisteredFamily()
{
    // The family has the regular face only. A bold and an italic request of it resolve to the same file - the system
    // synthesizes the style -, and the raw font says so by its weight and its style, while its tables stay those
    // of the regular face. The rule of the embedding (pdfcontentfontembedding.h, "the synthesized style") stands on
    // exactly these facts: such a request stays a Type 3 font.
    QVERIFY(Families::registerEmbeddableFamily());

    const QRawFont regular = Families::getRawFont(Families::getEmbeddableFamily(), false, false);
    const QRawFont bold = Families::getRawFont(Families::getEmbeddableFamily(), true, false);
    const QRawFont italic = Families::getRawFont(Families::getEmbeddableFamily(), false, true);
    QVERIFY(regular.isValid() && bold.isValid() && italic.isValid());

    for (const QRawFont* rawFont : { &bold, &italic })
    {
        QCOMPARE(rawFont->familyName(), Families::getEmbeddableFamily());
        QCOMPARE(rawFont->fontTable("glyf"), regular.fontTable("glyf"));
        const QByteArray head = rawFont->fontTable("head");
        const QByteArray os2 = rawFont->fontTable("OS/2");
        QCOMPARE(Fonts::readU16(head, 44), 0);          // macStyle: neither bold nor italic
        QCOMPARE(Fonts::readU16(os2, 4), 400);          // usWeightClass
        QCOMPARE(Fonts::readU16(os2, 62), 0x0040);      // fsSelection: REGULAR
    }

    QVERIFY2(bold.weight() >= 600, QByteArray::number(bold.weight()).constData());
    QCOMPARE(bold.style(), QFont::StyleNormal);
    QVERIFY(italic.style() != QFont::StyleNormal);
    QVERIFY2(italic.weight() < 600, QByteArray::number(italic.weight()).constData());
}

void TrueTypeTestFontsTest::familiesWithRestrictions()
{
    // The same face with fsType 0x0002 (no embedding) and 0x0100 (no subsetting): the file differs in that number
    // only, and today's checks of the provider refuse each for its reason
    Fonts::Tables embeddable;
    QVERIFY(Fonts::readFontFile(Families::createFamilyFile(Families::getRestrictedFamily(), -1), &embeddable));

    Fonts::Tables restricted;
    QVERIFY(Fonts::readFontFile(Families::createFamilyFile(Families::getRestrictedFamily(), 0x0002), &restricted));
    const std::set<QByteArray> expectedChanged = { "OS/2", "head" };
    QVERIFY(Helper::getChangedTables(embeddable, restricted) == expectedChanged);
    QCOMPARE(restricted["OS/2"], Fonts::withU16(embeddable["OS/2"], 8, 0x0002));

    QVERIFY(Families::registerRestrictedFamily());
    QVERIFY(Families::registerNoSubsettingFamily());

    const QRawFont restrictedFont = Families::getRawFont(Families::getRestrictedFamily(), false, false);
    QCOMPARE(restrictedFont.familyName(), Families::getRestrictedFamily());
    QCOMPARE(Fonts::readU16(restrictedFont.fontTable("OS/2"), 8), 0x0002);
    QVERIFY(!pdf::PDFContentFontProvider::isEmbeddingPermitted(restrictedFont.fontTable("OS/2")));
    QVERIFY(pdf::PDFContentFontProvider::isSubsettingPermitted(restrictedFont.fontTable("OS/2")));

    const QRawFont noSubsettingFont = Families::getRawFont(Families::getNoSubsettingFamily(), false, false);
    QCOMPARE(noSubsettingFont.familyName(), Families::getNoSubsettingFamily());
    QCOMPARE(Fonts::readU16(noSubsettingFont.fontTable("OS/2"), 8), 0x0100);
    QVERIFY(pdf::PDFContentFontProvider::isEmbeddingPermitted(noSubsettingFont.fontTable("OS/2")));
    QVERIFY(!pdf::PDFContentFontProvider::isSubsettingPermitted(noSubsettingFont.fontTable("OS/2")));
}

void TrueTypeTestFontsTest::variableFamily()
{
    // The same face with an "fvar" table and nothing else changed: for a reader of the tables a variable font
    Fonts::Tables plain;
    Fonts::Tables variable;
    QVERIFY(Fonts::readFontFile(Families::createFamilyFile(Families::getVariableFamily(), -1), &plain));
    QVERIFY(Fonts::readFontFile(Families::createVariableFamilyFile(), &variable));
    const std::set<QByteArray> expectedChanged = { "fvar", "head" };
    QVERIFY(Helper::getChangedTables(plain, variable) == expectedChanged);
    QCOMPARE(variable["fvar"], Fonts::createFvarTable());
    QCOMPARE(Fonts::getChecksum(Families::createVariableFamilyFile()), quint32(0xB1B0AFBAu));

    // The system takes the file (it has no "gvar" table: the face is drawn as it is) and a regular request of the
    // family is that face, with its "fvar" table and without a synthesized style
    QVERIFY(Families::registerVariableFamily());
    QVERIFY(Families::registerVariableFamily());
    const QRawFont rawFont = Families::getRawFont(Families::getVariableFamily(), false, false);
    QVERIFY(rawFont.isValid());
    QCOMPARE(rawFont.familyName(), Families::getVariableFamily());
    QCOMPARE(rawFont.fontTable("fvar"), Fonts::createFvarTable());
    QCOMPARE(rawFont.fontTable("glyf"), variable["glyf"]);
    QCOMPARE(rawFont.glyphIndexesForString(QStringLiteral("A")), QList<quint32>{ 36 });
    QCOMPARE(rawFont.weight(), 400);
    QCOMPARE(rawFont.style(), QFont::StyleNormal);
    QVERIFY(pdf::PDFContentFontProvider::isEmbeddingPermitted(rawFont.fontTable("OS/2")));
    QVERIFY(pdf::PDFContentFontProvider::isSubsettingPermitted(rawFont.fontTable("OS/2")));
}

void TrueTypeTestFontsTest::damagedFamily()
{
    // The file of the damaged family differs from the plain file of the same name in "glyf" (and the checksum of
    // "head") only, and in "glyf" in the two bytes of the first component index of the glyph 131: 2620 (0x0A3C, the
    // numGlyphs of the font - repositoryFontFacts) in place of a real glyph
    Fonts::Tables plain;
    Fonts::Tables damaged;
    QVERIFY(Fonts::readFontFile(Families::createFamilyFile(Families::getDamagedFamily(), -1), &plain));
    const QByteArray file = Families::createDamagedFamilyFile();
    QVERIFY(Fonts::readFontFile(file, &damaged));
    const std::set<QByteArray> expectedChanged = { "glyf", "head" };
    QVERIFY(Helper::getChangedTables(plain, damaged) == expectedChanged);
    QCOMPARE(Fonts::getChecksum(file), quint32(0xB1B0AFBAu));

    const qsizetype start = qsizetype(Fonts::readU32(plain["loca"], 4 * 131));
    QCOMPARE(Families::getDamagedGlyph(), quint32(131));
    QCOMPARE(damaged["glyf"].size(), plain["glyf"].size());
    QCOMPARE(Fonts::readU16(damaged["glyf"], start + 12), 2620);
    QVERIFY(Fonts::readU16(plain["glyf"], start + 12) < 2620);
    QCOMPARE(Fonts::withU16(damaged["glyf"], start + 12, Fonts::readU16(plain["glyf"], start + 12)), plain["glyf"]);

    // The subsetter: the face is accepted, a subset of "A" (the glyph 36) is made, a subset of "Á" (131) is refused
    // for the component index, and a subset of every other glyph of the face is made - no other glyph reaches 131
    pdf::PDFTrueTypeTables tables(damaged.begin(), damaged.end());
    pdf::PDFTrueTypeFaceInfo info;
    QCOMPARE(pdf::PDFTrueTypeSubsetter::readFaceInfo(tables, &info), pdf::PDFTrueTypeSubsetError::None);
    QCOMPARE(info.numGlyphs, quint16(2620));

    pdf::PDFTrueTypeSubset subset;
    QCOMPARE(pdf::PDFTrueTypeSubsetter::createSubset(tables, { 36 }, &subset), pdf::PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 36 }));

    pdf::PDFTrueTypeSubset refused;
    QCOMPARE(pdf::PDFTrueTypeSubsetter::createSubset(tables, { 131 }, &refused), pdf::PDFTrueTypeSubsetError::InvalidGlyph);
    QCOMPARE(pdf::PDFTrueTypeSubsetter::createSubset(tables, { 36, 131 }, &refused), pdf::PDFTrueTypeSubsetError::InvalidGlyph);
    QVERIFY(refused.fontFile.isEmpty());

    std::vector<quint16> others;
    for (quint16 glyph = 0; glyph < 2620; ++glyph)
    {
        if (glyph != 131)
        {
            others.push_back(glyph);
        }
    }
    pdf::PDFTrueTypeSubset all;
    QCOMPARE(pdf::PDFTrueTypeSubsetter::createSubset(tables, others, &all), pdf::PDFTrueTypeSubsetError::None);
    QCOMPARE(all.sourceGlyphs.size(), size_t(2619));

    // The system takes the file; a regular request of the family is that face, "Á" is its glyph 131
    QVERIFY(Families::registerDamagedFamily());
    QVERIFY(Families::registerDamagedFamily());
    const QRawFont rawFont = Families::getRawFont(Families::getDamagedFamily(), false, false);
    QVERIFY(rawFont.isValid());
    QCOMPARE(rawFont.familyName(), Families::getDamagedFamily());
    QCOMPARE(rawFont.fontTable("glyf"), damaged["glyf"]);
    QCOMPARE(rawFont.glyphIndexesForString(QString(Families::getDamagedCharacter())), QList<quint32>{ 131 });
    QCOMPARE(rawFont.glyphIndexesForString(QStringLiteral("A")), QList<quint32>{ 36 });
}

QTEST_MAIN(TrueTypeTestFontsTest)

#include "tst_truetypetestfontstest.moc"
