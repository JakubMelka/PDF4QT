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

// PDFTrueTypeSubsetter: the subset of a font with TrueType outlines (contract 1 of pdftruetypesubsetter.h, where the
// rows are named with their expected values). The fonts of the rows are built by truetypetestfonts.h - a small valid
// font from a description, its damaged variants - and the expected bytes are worked out by hand from the formats
// (OpenType 1.9.1, Apple's TrueType Reference Manual), never copied from a run; a real font of the repository is read
// back by an independent reader (FreeType through the fonts of the library).

#include "contenttestfonts.h"
#include "truetypetestfonts.h"

#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfparser.h"
#include "pdftruetypesubsetter.h"

#include <QPainterPath>
#include <QRawFont>
#include <QTransform>
#include <QtTest>

#include <algorithm>
#include <set>
#include <vector>

using namespace pdf;
using Fonts = pdftest::TrueTypeTestFonts;
using Families = pdftest::ContentTestFonts;

/// Helpers of the rows
class TrueTypeSubsetterTestHelper
{
public:
    /// A glyph shown by the library: its outline (the elements of its path) and its advance
    struct ShownGlyph
    {
        bool hasOutline = false;
        std::vector<QPainterPath::Element> elements;
        double advance = 0.0;
    };

    /// A record of a "name" table built by a row
    struct NameRecord
    {
        int platform = 3;
        int encoding = 1;
        int language = 0x0409;
        int nameId = 6;
        QByteArray string;
        int length = -1;    ///< -1: the length of the string
    };

    /// The tables of the basic font
    static Fonts::Tables basic()
    {
        return Fonts::createTables(Fonts::createBasicDescription());
    }

    /// A subset, which a refused call must leave as it is
    static PDFTrueTypeSubset createMarkedSubset()
    {
        PDFTrueTypeSubset subset;
        subset.fontFile = QByteArrayLiteral("unchanged");
        subset.sourceGlyphs = { 7 };
        subset.advances = { 9 };
        return subset;
    }

    static bool isMarkedSubset(const PDFTrueTypeSubset& subset)
    {
        return subset.fontFile == QByteArrayLiteral("unchanged") && subset.sourceGlyphs == std::vector<quint16>{ 7 } && subset.advances == std::vector<quint16>{ 9 };
    }

    /// The values of a face, which a refused call must leave as they are
    static PDFTrueTypeFaceInfo createMarkedInfo()
    {
        PDFTrueTypeFaceInfo info;
        info.unitsPerEm = 77;
        info.familyName = QStringLiteral("unchanged");
        return info;
    }

    static bool isMarkedInfo(const PDFTrueTypeFaceInfo& info)
    {
        return info.unitsPerEm == 77 && info.numGlyphs == 0 && info.familyName == QStringLiteral("unchanged") && info.postScriptName.isEmpty();
    }

    /// The subset of the tables; empty, when it is refused - the reason then in \p error
    static PDFTrueTypeSubset createSubset(const Fonts::Tables& tables, const std::vector<quint16>& wanted, PDFTrueTypeSubsetError* error)
    {
        PDFTrueTypeSubset subset;
        *error = PDFTrueTypeSubsetter::createSubset(tables, wanted, &subset);
        return subset;
    }

    /// Empty, when createSubset refuses the tables with the reason and leaves the subset as it was, and - for the
    /// checks 1 - 5 (\p isFaceCheck) - readFaceInfo refuses them with the same reason and leaves the values; else what
    /// differs
    static QByteArray checkRefused(const Fonts::Tables& tables, const std::vector<quint16>& wanted, PDFTrueTypeSubsetError expected, bool isFaceCheck)
    {
        PDFTrueTypeSubset subset = createMarkedSubset();
        const PDFTrueTypeSubsetError error = PDFTrueTypeSubsetter::createSubset(tables, wanted, &subset);
        if (error != expected)
        {
            return QByteArray("createSubset: ") + PDFTrueTypeSubsetter::getErrorName(error) + " instead of " + PDFTrueTypeSubsetter::getErrorName(expected);
        }
        if (!isMarkedSubset(subset))
        {
            return QByteArray("createSubset changed the subset");
        }

        if (isFaceCheck)
        {
            PDFTrueTypeFaceInfo info = createMarkedInfo();
            const PDFTrueTypeSubsetError infoError = PDFTrueTypeSubsetter::readFaceInfo(tables, &info);
            if (infoError != expected)
            {
                return QByteArray("readFaceInfo: ") + PDFTrueTypeSubsetter::getErrorName(infoError) + " instead of " + PDFTrueTypeSubsetter::getErrorName(expected);
            }
            if (!isMarkedInfo(info))
            {
                return QByteArray("readFaceInfo changed the values");
            }
        }
        return QByteArray();
    }

    /// The checks of a damaged basic font (\p isFaceCheck: one of the checks 1 - 5)
    static QByteArray checkDamage(Fonts::Damage damage, const std::vector<quint16>& wanted, PDFTrueTypeSubsetError expected, bool isFaceCheck)
    {
        return checkRefused(Fonts::createDamagedTables(damage), wanted, expected, isFaceCheck);
    }

    /// The tables of a font file written by the subsetter (read by the reader of the builder)
    static Fonts::Tables readTables(const QByteArray& fontFile)
    {
        Fonts::Tables tables;
        Fonts::readFontFile(fontFile, &tables);
        return tables;
    }

    /// The range [start, end) of a glyph in "glyf" by "loca" and the format of "head"
    static std::pair<qsizetype, qsizetype> getGlyphRange(const Fonts::Tables& tables, int glyph)
    {
        const QByteArray& loca = tables.at("loca");
        if (Fonts::readU16(tables.at("head"), 50) == 1)
        {
            return { qsizetype(Fonts::readU32(loca, 4 * glyph)), qsizetype(Fonts::readU32(loca, 4 * glyph + 4)) };
        }
        return { 2 * qsizetype(Fonts::readU16(loca, 2 * glyph)), 2 * qsizetype(Fonts::readU16(loca, 2 * glyph + 2)) };
    }

    /// The bytes of a glyph in "glyf"
    static QByteArray getGlyph(const Fonts::Tables& tables, int glyph)
    {
        const std::pair<qsizetype, qsizetype> range = getGlyphRange(tables, glyph);
        return tables.at("glyf").mid(range.first, range.second - range.first);
    }

    /// The data padded with zeros to a multiple of four
    static QByteArray padded(QByteArray data)
    {
        while (data.size() % 4 != 0)
        {
            data.append('\0');
        }
        return data;
    }

    /// The glyph indices of the components of a composite glyph (a reader of the row, independent of the library)
    static std::vector<int> getComponents(const QByteArray& glyph)
    {
        std::vector<int> components;
        if (glyph.size() < 10 || Fonts::readI16(glyph, 0) >= 0)
        {
            return components;
        }

        qsizetype position = 10;
        int flags = 0;
        do
        {
            flags = Fonts::readU16(glyph, position);
            components.push_back(Fonts::readU16(glyph, position + 2));
            position += 4 + ((flags & Fonts::ARG_1_AND_2_ARE_WORDS) ? 4 : 2);
            position += (flags & Fonts::WE_HAVE_A_SCALE) ? 2 : ((flags & Fonts::WE_HAVE_AN_X_AND_Y_SCALE) ? 4 : ((flags & Fonts::WE_HAVE_A_TWO_BY_TWO) ? 8 : 0));
        }
        while ((flags & Fonts::MORE_COMPONENTS) && position < glyph.size() && components.size() < 100);
        return components;
    }

    /// The glyphs of two-byte codes shown in a Type 0 font (/Identity-H, /CIDToGIDMap /Identity: the code is the
    /// glyph index) with \p fontFile as its /FontFile2, realized by FreeType in the size 100 (the model is
    /// TrueTypeTestFontsTestHelper::showCodes of tst_truetypetestfontstest.cpp)
    /// \returns false with \p error, when the library refuses the font or does not give one item per code
    static bool showGlyphs(const QByteArray& fontFile, const std::vector<int>& codes, std::vector<ShownGlyph>* shown, QString* error)
    {
        shown->clear();

        PDFDocumentBuilder builder;
        builder.createDocument();

        PDFDictionaryBuilder streamDictionary;
        streamDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(PDFInteger(fontFile.size())));
        streamDictionary.addEntry(PDFInplaceOrMemoryString("Length1"), PDFObject::createInteger(PDFInteger(fontFile.size())));
        QByteArray data = fontFile;
        const PDFObjectReference reference = builder.addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(data))));
        PDFDocument document = builder.build();

        const QByteArray fontDictionary = "<< /Type /Font /Subtype /Type0 /BaseFont /TestFont /Encoding /Identity-H /DescendantFonts [ << /Type /Font "
                                          "/Subtype /CIDFontType2 /BaseFont /TestFont /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> "
                                          "/FontDescriptor << /Type /FontDescriptor /FontName /TestFont /Flags 4 /FontBBox [0 0 800 700] /ItalicAngle 0 "
                                          "/Ascent 800 /Descent -200 /CapHeight 700 /StemV 80 /FontFile2 " + QByteArray::number(qlonglong(reference.objectNumber)) + " " +
                                          QByteArray::number(qlonglong(reference.generation)) + " R >> /DW 1000 /CIDToGIDMap /Identity >> ] >>";

        QByteArray codeBytes;
        for (const int code : codes)
        {
            Fonts::appendU16(&codeBytes, code);
        }

        try
        {
            PDFParser parser(fontDictionary, nullptr, PDFParser::None);
            PDFRenderErrorReporterDummy reporter;
            const PDFFontPointer font = PDFFont::createFont(parser.getObject(), "F1", &document);
            const PDFRealizedFontPointer realizedFont = PDFRealizedFont::createRealizedFont(font, 100.0, &reporter);
            if (!realizedFont)
            {
                *error = QStringLiteral("no realized font");
                return false;
            }

            TextSequence sequence;
            realizedFont->fillTextSequence(codeBytes, sequence, &reporter);
            for (const TextSequenceItem& item : sequence.items)
            {
                ShownGlyph glyph;
                glyph.advance = item.advance;
                if (item.glyph && !item.glyph->isEmpty())
                {
                    glyph.hasOutline = true;
                    const QPainterPath path = item.glyph->createPath(QTransform());
                    for (int i = 0; i < path.elementCount(); ++i)
                    {
                        glyph.elements.push_back(path.elementAt(i));
                    }
                }
                shown->push_back(glyph);
            }
        }
        catch (const PDFException& exception)
        {
            *error = exception.getMessage();
            return false;
        }

        if (shown->size() != codes.size())
        {
            *error = QStringLiteral("%1 items for %2 codes").arg(shown->size()).arg(codes.size());
            return false;
        }
        return true;
    }

    /// Empty, when the two glyphs are the same (the same elements, the same advance); else what differs
    static QByteArray compareShown(const ShownGlyph& first, const ShownGlyph& second)
    {
        if (first.hasOutline != second.hasOutline)
        {
            return QByteArray("an outline on one side only");
        }
        if (first.advance != second.advance)
        {
            return QByteArray("advance ") + QByteArray::number(first.advance) + " / " + QByteArray::number(second.advance);
        }
        if (first.elements.size() != second.elements.size())
        {
            return QByteArray("elements ") + QByteArray::number(qlonglong(first.elements.size())) + " / " + QByteArray::number(qlonglong(second.elements.size()));
        }
        for (size_t i = 0; i < first.elements.size(); ++i)
        {
            const QPainterPath::Element& a = first.elements[i];
            const QPainterPath::Element& b = second.elements[i];
            if (a.type != b.type || a.x != b.x || a.y != b.y)
            {
                return QByteArray("element ") + QByteArray::number(qlonglong(i));
            }
        }
        return QByteArray();
    }

    /// A "name" table of the format 0 from records (the strings in the order of the records)
    static QByteArray createNameTable(const std::vector<NameRecord>& records)
    {
        QByteArray header;
        QByteArray recordBytes;
        QByteArray strings;
        for (const NameRecord& record : records)
        {
            for (const int value : { record.platform, record.encoding, record.language, record.nameId, record.length >= 0 ? record.length : int(record.string.size()), int(strings.size()) })
            {
                Fonts::appendU16(&recordBytes, value);
            }
            strings.append(record.string);
        }
        Fonts::appendU16(&header, 0);
        Fonts::appendU16(&header, int(records.size()));
        Fonts::appendU16(&header, int(6 + recordBytes.size()));
        return header + recordBytes + strings;
    }

    /// The string in UTF-16BE
    static QByteArray utf16(const QString& text)
    {
        QByteArray data;
        for (const QChar character : text)
        {
            Fonts::appendU16(&data, int(character.unicode()));
        }
        return data;
    }

    /// The values of the basic font with a "name" table
    static PDFTrueTypeFaceInfo readWithName(const QByteArray& name, PDFTrueTypeSubsetError* error)
    {
        Fonts::Tables tables = basic();
        tables["name"] = name;
        PDFTrueTypeFaceInfo info;
        *error = PDFTrueTypeSubsetter::readFaceInfo(tables, &info);
        return info;
    }

    /// The values of the basic font with an "OS/2" table
    static PDFTrueTypeFaceInfo readWithOs2(const QByteArray& os2, PDFTrueTypeSubsetError* error)
    {
        Fonts::Tables tables = basic();
        tables["OS/2"] = os2;
        PDFTrueTypeFaceInfo info;
        *error = PDFTrueTypeSubsetter::readFaceInfo(tables, &info);
        return info;
    }

    /// A simple glyph of one contour of \p points points (a zigzag: every coordinate difference fits 16 bits)
    static Fonts::Glyph createLargeGlyph(int points)
    {
        Fonts::Glyph glyph;
        std::vector<Fonts::Point> contour;
        for (int i = 0; i < points; ++i)
        {
            contour.push_back(Fonts::Point{ i, (i % 2) * 100, true });
        }
        glyph.contours.push_back(contour);
        glyph.advance = 1000;
        return glyph;
    }
};

using Helper = TrueTypeSubsetterTestHelper;

class TrueTypeSubsetterTest : public QObject
{
    Q_OBJECT

private slots:
    void tableTags();
    void errorNames();

    void basicSubsetBytes();
    void subsetOfNothingHasGlyphZero();
    void wantedTwiceAndUnordered();
    void emptyGlyphKept();
    void sharedComponentOnce();
    void componentRecordSizes();
    void longLocaWhenLarge();
    void shortLocaFromLongSource();
    void hintingTablesCopied();
    void fileChecksum();
    void chainDepthAccepted();
    void chainDepthRefused();
    void cycleRefused();
    void depthIsPropertyOfGlyph();
    void depthOfSharedComponent();
    void os2Copied();

    void refusedNoGlyf();
    void refusedVariable();
    void refusedNoHead();
    void refusedNoHhea();
    void refusedNoMaxp();
    void refusedNoHmtx();
    void refusedNoLoca();
    void refusedHeadTruncated();
    void refusedHeadMagic();
    void refusedHeadUnitsPerEmZero();
    void refusedHeadLocaFormat();
    void refusedMaxpTruncated();
    void refusedMaxpVersion();
    void refusedMaxpNoGlyphs();
    void refusedHheaTruncated();
    void refusedHheaNoMetrics();
    void refusedHheaTooManyMetrics();
    void refusedHmtxTruncated();
    void refusedLocaTruncated();
    void refusedLocaPastGlyf();
    void refusedLocaDescending();
    void refusedGlyfTruncated();
    void refusedGlyphHeaderTruncated();
    void refusedComponentPastGlyph();
    void refusedComponentMoreWithoutRecord();
    void refusedComponentIndex();
    void refusedComponentInstructionsCount();
    void refusedComponentInstructionsPast();
    void refusedTooManyComponents();
    void untouchedDefect();
    void refusedGlyphIndex();
    void refusedTooManyGlyphs();
    void refusedTableTooLarge();
    void refusedSubsetTooLarge();
    void refusedOrder();

    void faceInfoBasic();
    void faceInfoWithoutOptionalTables();
    void faceInfoShortOs2();
    void faceInfoNameClasses();

    void realFontOutlines();
    void realFontEveryGlyph();

    void glyphMetricsOfBasicFont();
    void glyphMetricsRefused();
};

void TrueTypeSubsetterTest::tableTags()
{
    // The tables the two functions read, in the order of the contract; a tag is four bytes ("cvt " with its space,
    // "OS/2" with its slash) - QRawFont::fontTable takes it as it is
    const std::vector<QByteArray> expected = { "head", "hhea", "maxp", "hmtx", "loca", "glyf", "cvt ", "fpgm", "prep", "OS/2", "post", "name", "fvar" };
    const std::vector<QByteArray> tags = PDFTrueTypeSubsetter::getTableTags();
    QVERIFY(tags == expected);
    for (const QByteArray& tag : tags)
    {
        QCOMPARE(tag.size(), qsizetype(4));
    }

    // Every table the builder of the test fonts writes is one of them
    for (const auto& item : Fonts::createTables(Fonts::createBasicDescription()))
    {
        QVERIFY2(std::find(tags.cbegin(), tags.cend(), item.first) != tags.cend(), item.first.constData());
    }
}

void TrueTypeSubsetterTest::errorNames()
{
    // The names of the reasons are those of the enumeration: a failed row and a log name the check of the contract
    struct Name
    {
        PDFTrueTypeSubsetError error;
        const char* name;
    };
    const Name names[] = { { PDFTrueTypeSubsetError::None, "None" },
                           { PDFTrueTypeSubsetError::NoGlyphOutlines, "NoGlyphOutlines" },
                           { PDFTrueTypeSubsetError::VariableFont, "VariableFont" },
                           { PDFTrueTypeSubsetError::TableTooLarge, "TableTooLarge" },
                           { PDFTrueTypeSubsetError::MissingTable, "MissingTable" },
                           { PDFTrueTypeSubsetError::InvalidTable, "InvalidTable" },
                           { PDFTrueTypeSubsetError::TooManyGlyphs, "TooManyGlyphs" },
                           { PDFTrueTypeSubsetError::InvalidGlyphIndex, "InvalidGlyphIndex" },
                           { PDFTrueTypeSubsetError::InvalidGlyph, "InvalidGlyph" },
                           { PDFTrueTypeSubsetError::CompositeCycle, "CompositeCycle" },
                           { PDFTrueTypeSubsetError::CompositeTooDeep, "CompositeTooDeep" },
                           { PDFTrueTypeSubsetError::SubsetTooLarge, "SubsetTooLarge" } };
    std::set<QByteArray> seen;
    for (const Name& name : names)
    {
        QCOMPARE(QByteArray(PDFTrueTypeSubsetter::getErrorName(name.error)), QByteArray(name.name));
        seen.insert(name.name);
    }
    QCOMPARE(seen.size(), size_t(12));
}

void TrueTypeSubsetterTest::basicSubsetBytes()
{
    // The glyph 4 (the pair) is a composite of the glyphs 2 and 3: the subset holds the glyphs 0, 2, 3, 4 as 0 - 3,
    // the components renumbered to 1 and 2. The expected file is worked out by hand in truetypetestfonts.h (456
    // bytes; its parts are checked by the row basicSubsetFileByHand of UnitTestsTrueTypeTestFonts).
    PDFTrueTypeSubset subset = Helper::createMarkedSubset();
    QCOMPARE(PDFTrueTypeSubsetter::createSubset(Helper::basic(), { 4 }, &subset), PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.fontFile.size(), qsizetype(456));
    QCOMPARE(subset.fontFile.toHex().toUpper(), Fonts::getBasicSubsetFile().toHex().toUpper());
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 2, 3, 4 }));
    QVERIFY(subset.advances == std::vector<quint16>({ 500, 300, 600, 900 }));
}

void TrueTypeSubsetterTest::subsetOfNothingHasGlyphZero()
{
    // Nothing wanted: the glyph 0 alone (34 bytes, padded to 36: "loca" 0 and 36 / 2 = 18), one long metric
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(Helper::basic(), { }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0 }));
    QVERIFY(subset.advances == std::vector<quint16>({ 500 }));

    const Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(tables.size(), size_t(9));
    QCOMPARE(Fonts::readU16(tables.at("maxp"), 4), 1);
    QCOMPARE(Fonts::readU16(tables.at("hhea"), 34), 1);
    QCOMPARE(tables.at("loca").toHex().toUpper(), QByteArray("0000" "0012"));
    QCOMPARE(tables.at("hmtx").toHex().toUpper(), QByteArray("01F4" "0032"));
    QCOMPARE(tables.at("glyf").size(), qsizetype(36));
}

void TrueTypeSubsetterTest::wantedTwiceAndUnordered()
{
    // The list { 5, 3, 5, 0 }: each glyph once, ascending. The glyph 5 is behind the five long metrics: the advance of
    // the last record (900, the glyph 4) and the bearing 10 from the trailing array.
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(Helper::basic(), { 5, 3, 5, 0 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 3, 5 }));
    QVERIFY(subset.advances == std::vector<quint16>({ 500, 600, 900 }));

    const Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(tables.at("hmtx").toHex().toUpper(), QByteArray("01F40032" "02580000" "0384000A"));
    QCOMPARE(Fonts::readU16(tables.at("hhea"), 34), 3);
}

void TrueTypeSubsetterTest::emptyGlyphKept()
{
    // The space has no outline: it is in the subset with an empty range (18, 18) and its metric (250, 0)
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(Helper::basic(), { 1 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 1 }));
    QVERIFY(subset.advances == std::vector<quint16>({ 500, 250 }));

    const Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(tables.at("loca").toHex().toUpper(), QByteArray("0000" "0012" "0012"));
    QCOMPARE(tables.at("hmtx").toHex().toUpper(), QByteArray("01F40032" "00FA0000"));
    QCOMPARE(Fonts::readU16(tables.at("maxp"), 4), 2);
}

void TrueTypeSubsetterTest::sharedComponentOnce()
{
    // The glyphs 2 and 3 share the component 4: it is in the subset once, as the glyph 3, and both composites name it
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(Fonts::createTables(Fonts::createSharedComponentDescription()), { 2, 3 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 2, 3, 4 }));
    QVERIFY(subset.advances == std::vector<quint16>({ 500, 600, 700, 600 }));

    const Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(Fonts::readU16(tables.at("maxp"), 4), 4);
    QVERIFY(Helper::getComponents(Helper::getGlyph(tables, 1)) == std::vector<int>({ 3 }));
    QVERIFY(Helper::getComponents(Helper::getGlyph(tables, 2)) == std::vector<int>({ 3 }));
    QVERIFY(Helper::getComponents(Helper::getGlyph(tables, 3)).empty());
    QCOMPARE(Fonts::readI16(Helper::getGlyph(tables, 3), 0), 1);
}

void TrueTypeSubsetterTest::componentRecordSizes()
{
    // The four sizes of a component record (6, 10, 10, 16 bytes) and the instructions behind the last one: the glyph
    // 3 is 56 bytes (a multiple of four: no padding), its components the glyphs 1, 2, 1, 2 - unchanged numbers here
    const Fonts::Description description = Fonts::createComponentSizesDescription();
    const QByteArray source = Fonts::createGlyphData(description.glyphs[3]);
    QCOMPARE(source.size(), qsizetype(56));

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    PDFTrueTypeSubset subset = Helper::createSubset(Fonts::createTables(description), { 3 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 1, 2, 3 }));
    Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(Helper::getGlyph(tables, 3), source);

    // An unused rectangle inserted as the glyph 1: the composite is the glyph 4 and names the glyphs 2, 3, 2, 3; in
    // the subset { 0, 2, 3, 4 } it names 1, 2, 1, 2 at the offsets 12, 18, 28, 38, every other byte as in the source
    Fonts::Description shifted = description;
    shifted.glyphs.insert(shifted.glyphs.begin() + 1, Fonts::createRectangleGlyph(10, 10, 20, 20, 100));
    for (Fonts::Component& component : shifted.glyphs[4].components)
    {
        component.glyph += 1;
    }
    const QByteArray shiftedSource = Fonts::createGlyphData(shifted.glyphs[4]);
    QCOMPARE(Fonts::readU16(shiftedSource, 12), 2);
    QCOMPARE(Fonts::readU16(shiftedSource, 38), 3);

    subset = Helper::createSubset(Fonts::createTables(shifted), { 4 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 2, 3, 4 }));
    tables = Helper::readTables(subset.fontFile);
    const QByteArray glyph = Helper::getGlyph(tables, 3);
    QCOMPARE(glyph.size(), qsizetype(56));
    QCOMPARE(Fonts::readU16(glyph, 12), 1);
    QCOMPARE(Fonts::readU16(glyph, 18), 2);
    QCOMPARE(Fonts::readU16(glyph, 28), 1);
    QCOMPARE(Fonts::readU16(glyph, 38), 2);
    QCOMPARE(glyph.mid(54), QByteArray::fromHex("4B4B"));
    QByteArray expected = shiftedSource;
    expected = Fonts::withU16(expected, 12, 1);
    expected = Fonts::withU16(expected, 18, 2);
    expected = Fonts::withU16(expected, 28, 1);
    expected = Fonts::withU16(expected, 38, 2);
    QCOMPARE(glyph, expected);
}

void TrueTypeSubsetterTest::longLocaWhenLarge()
{
    // 41 glyphs: the glyph 0 and 40 simple glyphs of one contour of 800 points - 10 + 2 + 2 + 800 + 3200 = 4014
    // bytes each, padded to 4016 in the subset. The source "glyf" (34 + 40 x 4014 = 160594) needs 32-bit offsets.
    Fonts::Description description;
    description.glyphs.push_back(Fonts::createRectangleGlyph(50, 0, 450, 700, 500));
    for (int i = 0; i < 40; ++i)
    {
        description.glyphs.push_back(Helper::createLargeGlyph(800));
    }
    description.isLongLoca = true;
    const Fonts::Tables source = Fonts::createTables(description);
    QCOMPARE(source.at("glyf").size(), qsizetype(160594));
    QCOMPARE(Helper::getGlyph(source, 1).size(), qsizetype(4014));

    // All wanted: 36 + 40 x 4016 = 160676 > 131070 - the format 1, 42 entries, the last one 160676
    std::vector<quint16> wanted;
    for (quint16 glyph = 1; glyph <= 40; ++glyph)
    {
        wanted.push_back(glyph);
    }
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    PDFTrueTypeSubset subset = Helper::createSubset(source, wanted, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(tables.at("glyf").size(), qsizetype(160676));
    QCOMPARE(Fonts::readU16(tables.at("head"), 50), 1);
    QCOMPARE(tables.at("loca").size(), qsizetype(42 * 4));
    QCOMPARE(Fonts::readU32(tables.at("loca"), 41 * 4), quint32(160676));
    QCOMPARE(Fonts::readU32(tables.at("loca"), 1 * 4), quint32(36));
    QCOMPARE(Fonts::readU32(tables.at("loca"), 2 * 4), quint32(36 + 4016));

    // The glyphs 1 ... 32: 36 + 32 x 4016 = 128548 <= 131070 - the format 0, 34 entries, the last one 128548 / 2
    wanted.resize(32);
    subset = Helper::createSubset(source, wanted, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    tables = Helper::readTables(subset.fontFile);
    QCOMPARE(tables.at("glyf").size(), qsizetype(128548));
    QCOMPARE(Fonts::readU16(tables.at("head"), 50), 0);
    QCOMPARE(tables.at("loca").size(), qsizetype(34 * 2));
    QCOMPARE(Fonts::readU16(tables.at("loca"), 33 * 2), 64274);
    QCOMPARE(Fonts::readU16(tables.at("loca"), 2 * 2), (36 + 4016) / 2);
}

void TrueTypeSubsetterTest::shortLocaFromLongSource()
{
    // The format of the source "loca" does not reach the subset: the subset of { 4 } is the same file
    Fonts::Description description = Fonts::createBasicDescription();
    description.isLongLoca = true;
    const Fonts::Tables source = Fonts::createTables(description);
    QCOMPARE(Fonts::readU16(source.at("head"), 50), 1);

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(source, { 4 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.fontFile.toHex().toUpper(), Fonts::getBasicSubsetFile().toHex().toUpper());
}

void TrueTypeSubsetterTest::hintingTablesCopied()
{
    // Without "fpgm": eight tables (16 x 8 = 128, 3, 0), "cvt " and "prep" byte for byte, no record of "fpgm"
    Fonts::Description description = Fonts::createBasicDescription();
    description.fpgm.clear();
    const Fonts::Tables source = Fonts::createTables(description);
    QVERIFY(!source.count("fpgm"));

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    PDFTrueTypeSubset subset = Helper::createSubset(source, { 4 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.fontFile.left(12).toHex().toUpper(), QByteArray("00010000" "0008" "0080" "0003" "0000"));
    Fonts::Tables tables = Helper::readTables(subset.fontFile);
    const std::set<QByteArray> expectedTags = { "cvt ", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "prep" };
    std::set<QByteArray> tags;
    for (const auto& item : tables)
    {
        tags.insert(item.first);
    }
    QVERIFY(tags == expectedTags);
    QCOMPARE(tables.at("cvt ").toHex().toUpper(), QByteArray("006400C8"));
    QCOMPARE(tables.at("prep").toHex().toUpper(), QByteArray("B0002B"));

    // An empty table is no table: an empty "fpgm" in the map gives the same file
    Fonts::Tables withEmpty = source;
    withEmpty["fpgm"] = QByteArray();
    PDFTrueTypeSubset second = Helper::createSubset(withEmpty, { 4 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(second.fontFile, subset.fontFile);

    // With all three of the basic font: nine tables, "fpgm" byte for byte
    subset = Helper::createSubset(Helper::basic(), { 4 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    tables = Helper::readTables(subset.fontFile);
    QCOMPARE(tables.size(), size_t(9));
    QCOMPARE(tables.at("fpgm").toHex().toUpper(), QByteArray("B0002C2D"));

    // With "OS/2" too: ten tables (16 x 8 = 128, 3, 160 - 128 = 32), the three hinting tables byte for byte
    Fonts::Tables withOs2 = Helper::basic();
    withOs2["OS/2"] = Fonts::createOs2Table(400, 0, 0x0040, 0x0805, 700);
    subset = Helper::createSubset(withOs2, { 4 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.fontFile.left(12).toHex().toUpper(), QByteArray("00010000" "000A" "0080" "0003" "0020"));
    tables = Helper::readTables(subset.fontFile);
    QCOMPARE(tables.size(), size_t(10));
    QCOMPARE(tables.at("cvt ").toHex().toUpper(), QByteArray("006400C8"));
    QCOMPARE(tables.at("fpgm").toHex().toUpper(), QByteArray("B0002C2D"));
    QCOMPARE(tables.at("prep").toHex().toUpper(), QByteArray("B0002B"));
}

void TrueTypeSubsetterTest::fileChecksum()
{
    // Three subsets: of the basic font, of the basic font read back from its file (its "head" carries the
    // checkSumAdjustment of that file, which must not reach the sums of the subset), of the font of the repository
    const QByteArray repositoryFile = Families::getRepositoryFontFile();
    QVERIFY(!repositoryFile.isEmpty());
    Fonts::Tables repository;
    QVERIFY(Fonts::readFontFile(repositoryFile, &repository));
    QVERIFY(Fonts::readU32(repository.at("head"), 8) != 0);

    Fonts::Tables readBack;
    QVERIFY(Fonts::readFontFile(Fonts::createFontFile(Helper::basic()), &readBack));
    QVERIFY(Fonts::readU32(readBack.at("head"), 8) != 0);

    // The font of the repository has "OS/2" and the three hinting tables: ten tables in its subset (the offset table
    // 000A 0080 0003 0020); the basic font has no "OS/2": nine
    struct Case
    {
        Fonts::Tables tables;
        std::vector<quint16> wanted;
        int tableCount = 0;
        QByteArray offsetTable;
    };
    const Case cases[] = { { Helper::basic(), { 4 }, 9, "00010000" "0009" "0080" "0003" "0010" },
                           { readBack, { 4, 5 }, 9, "00010000" "0009" "0080" "0003" "0010" },
                           { repository, { 36, 74, 131 }, 10, "00010000" "000A" "0080" "0003" "0020" } };
    for (const Case& item : cases)
    {
        PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
        const PDFTrueTypeSubset subset = Helper::createSubset(item.tables, item.wanted, &error);
        QCOMPARE(error, PDFTrueTypeSubsetError::None);
        const QByteArray& file = subset.fontFile;
        QCOMPARE(file.left(12).toHex().toUpper(), item.offsetTable);

        // The words of the whole file sum up to 0xB1B0AFBA
        QCOMPARE(Fonts::getChecksum(file), quint32(0xB1B0AFBAu));

        // The records: ascending tags, offsets at multiples of four, the tables one behind the other, the checksum
        // of each (of "head" with checkSumAdjustment 0)
        const int count = Fonts::readU16(file, 4);
        QCOMPARE(count, item.tableCount);
        qsizetype expectedOffset = 12 + 16 * qsizetype(count);
        QByteArray previousTag;
        for (int i = 0; i < count; ++i)
        {
            const qsizetype record = 12 + 16 * qsizetype(i);
            const QByteArray tag = file.mid(record, 4);
            QVERIFY2(previousTag < tag, tag.constData());
            previousTag = tag;

            const qsizetype offset = qsizetype(Fonts::readU32(file, record + 8));
            const qsizetype length = qsizetype(Fonts::readU32(file, record + 12));
            QCOMPARE(offset % 4, qsizetype(0));
            QCOMPARE(offset, expectedOffset);
            QByteArray table = file.mid(offset, length);
            if (tag == "head")
            {
                table = Fonts::withU32(table, 8, 0);
            }
            QCOMPARE(Fonts::readU32(file, record + 4), Fonts::getChecksum(table));
            expectedOffset = offset + (length + 3) / 4 * 4;
        }
        QCOMPARE(file.size(), expectedOffset);
    }
}

void TrueTypeSubsetterTest::chainDepthAccepted()
{
    // The glyph 17 of a chain of 16 composites: the simple glyph 1 is at the depth 16 - accepted, the glyphs 0 ... 17
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(Fonts::createTables(Fonts::createChainDescription(16)), { 17 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.sourceGlyphs.size(), size_t(18));
    QCOMPARE(Fonts::readU16(Helper::readTables(subset.fontFile).at("maxp"), 4), 18);
}

void TrueTypeSubsetterTest::chainDepthRefused()
{
    // The glyph 18 of a chain of 17 composites: the glyph 1 is at the depth 17
    QByteArray message = Helper::checkRefused(Fonts::createTables(Fonts::createChainDescription(17)), { 18 }, PDFTrueTypeSubsetError::CompositeTooDeep, false);
    QVERIFY2(message.isEmpty(), message.constData());

    // The glyph 17 of the same chain is at the limit
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    Helper::createSubset(Fonts::createTables(Fonts::createChainDescription(17)), { 17 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
}

void TrueTypeSubsetterTest::cycleRefused()
{
    // 1 -> 2 -> 1, and 1 -> 1; the rectangle 2 beside the self-cycle is not part of it
    QByteArray message = Helper::checkRefused(Fonts::createTables(Fonts::createCycleDescription(false)), { 1 }, PDFTrueTypeSubsetError::CompositeCycle, false);
    QVERIFY2(message.isEmpty(), message.constData());
    message = Helper::checkRefused(Fonts::createTables(Fonts::createCycleDescription(false)), { 2 }, PDFTrueTypeSubsetError::CompositeCycle, false);
    QVERIFY2(message.isEmpty(), message.constData());
    message = Helper::checkRefused(Fonts::createTables(Fonts::createCycleDescription(true)), { 1 }, PDFTrueTypeSubsetError::CompositeCycle, false);
    QVERIFY2(message.isEmpty(), message.constData());

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(Fonts::createTables(Fonts::createCycleDescription(true)), { 2 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 2 }));
}

void TrueTypeSubsetterTest::depthIsPropertyOfGlyph()
{
    // R71's font: the glyph 1 a rectangle, 2 a composite of 1, 3 a composite of 2, 4 a composite of 2, each glyph
    // 5 ... 19 a composite of the glyph before it. The heights (the longest chain below): 1: 0, 2: 1, 3: 2, 4: 2,
    // 5: 3, ..., 18: 16, 19: 17. The glyph 19 is too deep (17 > 16) whatever else is wanted - also when the glyph 3
    // or 2 is walked first (ascending), finished, and met again by the chain of 19 as "done before"
    Fonts::Description description;
    description.glyphs.push_back(Fonts::createRectangleGlyph(50, 0, 450, 700, 500));
    description.glyphs.push_back(Fonts::createRectangleGlyph(0, 0, 500, 500, 600));
    description.glyphs.push_back(Fonts::createCompositeGlyph({ Fonts::Component{ 1, 0, 0, true, Fonts::Component::Scale::None } }, 0, 0, 500, 500, 600));
    description.glyphs.push_back(Fonts::createCompositeGlyph({ Fonts::Component{ 2, 0, 0, true, Fonts::Component::Scale::None } }, 0, 0, 500, 500, 600));
    description.glyphs.push_back(Fonts::createCompositeGlyph({ Fonts::Component{ 2, 0, 0, true, Fonts::Component::Scale::None } }, 0, 0, 500, 500, 600));
    for (int glyph = 5; glyph <= 19; ++glyph)
    {
        description.glyphs.push_back(Fonts::createCompositeGlyph({ Fonts::Component{ glyph - 1, 0, 0, true, Fonts::Component::Scale::None } }, 0, 0, 500, 500, 600));
    }
    const Fonts::Tables tables = Fonts::createTables(description);
    QCOMPARE(Fonts::readU16(tables.at("maxp"), 4), 20);

    for (const std::vector<quint16>& wanted : { std::vector<quint16>{ 19 }, std::vector<quint16>{ 3, 19 }, std::vector<quint16>{ 2, 19 } })
    {
        const QByteArray message = Helper::checkRefused(tables, wanted, PDFTrueTypeSubsetError::CompositeTooDeep, false);
        QVERIFY2(message.isEmpty(), (QByteArray::number(wanted.front()) + ": " + message).constData());
    }

    // The glyph 18 (the height 16) is at the limit: alone and with 3 the same answer, None; 0 ... 18 without 3 and with
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    PDFTrueTypeSubset subset = Helper::createSubset(tables, { 18 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.sourceGlyphs.size(), size_t(18));
    subset = Helper::createSubset(tables, { 3, 18 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.sourceGlyphs.size(), size_t(19));
}

void TrueTypeSubsetterTest::depthOfSharedComponent()
{
    // R72's font: the glyph 1 a rectangle, 2 a composite of 1, 3 and 4 rectangles, 5 a composite of 2, each glyph
    // 6 ... 20 a composite of the glyph before it. The heights: 2: 1, 5: 2, ..., 19: 16, 20: 17. { 20 } and { 2, 20 }
    // give the same answer (the glyph 2, walked first, is met by the chain of 20 at the depth 16 with its height 1)
    Fonts::Description description;
    description.glyphs.push_back(Fonts::createRectangleGlyph(50, 0, 450, 700, 500));
    description.glyphs.push_back(Fonts::createRectangleGlyph(0, 0, 500, 500, 600));
    description.glyphs.push_back(Fonts::createCompositeGlyph({ Fonts::Component{ 1, 0, 0, true, Fonts::Component::Scale::None } }, 0, 0, 500, 500, 600));
    description.glyphs.push_back(Fonts::createRectangleGlyph(0, 0, 400, 400, 500));
    description.glyphs.push_back(Fonts::createRectangleGlyph(0, 0, 300, 300, 400));
    description.glyphs.push_back(Fonts::createCompositeGlyph({ Fonts::Component{ 2, 0, 0, true, Fonts::Component::Scale::None } }, 0, 0, 500, 500, 600));
    for (int glyph = 6; glyph <= 20; ++glyph)
    {
        description.glyphs.push_back(Fonts::createCompositeGlyph({ Fonts::Component{ glyph - 1, 0, 0, true, Fonts::Component::Scale::None } }, 0, 0, 500, 500, 600));
    }
    const Fonts::Tables tables = Fonts::createTables(description);
    QCOMPARE(Fonts::readU16(tables.at("maxp"), 4), 21);

    for (const std::vector<quint16>& wanted : { std::vector<quint16>{ 20 }, std::vector<quint16>{ 2, 20 } })
    {
        const QByteArray message = Helper::checkRefused(tables, wanted, PDFTrueTypeSubsetError::CompositeTooDeep, false);
        QVERIFY2(message.isEmpty(), (QByteArray::number(wanted.front()) + ": " + message).constData());
    }

    // The glyph 19 (the height 16) alone and with 2: None, the glyphs 0, 1, 2, 5 ... 19
    for (const std::vector<quint16>& wanted : { std::vector<quint16>{ 19 }, std::vector<quint16>{ 2, 19 } })
    {
        PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
        const PDFTrueTypeSubset subset = Helper::createSubset(tables, wanted, &error);
        QCOMPARE(error, PDFTrueTypeSubsetError::None);
        QCOMPARE(subset.sourceGlyphs.size(), size_t(18));
    }
}

void TrueTypeSubsetterTest::os2Copied()
{
    // The basic font with an "OS/2" table of the version 2 (fsType 8, Editable): the subset of { 4 } is the file of
    // getBasicSubsetFile with "OS/2" as the first of ten tables - worked out by an independent computation of the
    // rules (a script of the agent, not a run of the library: the tables written out by hand, the records, the
    // checksums), 568 bytes: the offset table 00010000 000A 0080 0003 0020 (ten tables: 16 x 8, 3, 160 - 128), the
    // record of "OS/2" at 172 with 96 bytes, the other tables 96 bytes further than in the file without it
    static constexpr const char* EXPECTED =
        "00010000000A0080000300204F532F320456084A000000AC0000006063767420006400C80000010C000000046670676D"
        "B0002C2D0000011000000004676C79660D301174000001140000008868656164623E43A10000019C0000003668686561"
        "064202C1000001D400000024686D747808FC00FA000001F8000000106C6F636100680048000002080000000A6D617870"
        "001B000F000002140000002070726570B0002B0000000234000000030002000001900005000800000000000000000000"
        "000000000000000000000805000000000000000000000000000000000000000000000000000000000000004000000000"
        "000000000000000000000000000000000000000002BC000000000000006400C8B0002C2D00010032000001C202BC0003"
        "0000010101010032000001900000000002BC0000FD44000000010064000000C802BC0003000001010101006400000064"
        "0000000002BC0000FD44000000010000000001F401F400030000010101010000000001F40000000001F40000FE0C0000"
        "FFFF00640000032002BC002300010000000000030002012C000000000001000000010000E5AA2A905F0F3CF5000B03E8"
        "0000000000000000000000000000000000000000032002BC000000080002000000000000000100000320FF3800000384"
        "00000000032000010000000000000000000000000000000401F40032012C006402580000038400640000001200240036"
        "004400000001000000040004000100080002000200000000000100000010000000020001B0002B00";

    Fonts::Tables source = Helper::basic();
    source["OS/2"] = Fonts::createOs2Table(400, 8, 0x0040, 0x0805, 700);
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(source, { 4 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.fontFile.size(), qsizetype(568));
    QCOMPARE(subset.fontFile.toHex().toUpper(), QByteArray(EXPECTED));

    // The subset read back: its "OS/2" is the source table, and readFaceInfo of it gives the fsType of the source
    const Fonts::Tables written = Helper::readTables(subset.fontFile);
    QCOMPARE(written.size(), size_t(10));
    QCOMPARE(written.at("OS/2"), source.at("OS/2"));
    QCOMPARE(subset.fontFile.mid(12, 4), QByteArray("OS/2"));
    PDFTrueTypeFaceInfo info;
    QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(written, &info), PDFTrueTypeSubsetError::None);
    QCOMPARE(int(info.fsType), 8);
    QCOMPARE(int(info.weightClass), 400);

    // Without "OS/2" in the source (or with an empty one) the subset has none: the file of getBasicSubsetFile
    Fonts::Tables withEmpty = Helper::basic();
    withEmpty["OS/2"] = QByteArray();
    for (const Fonts::Tables& tables : { Helper::basic(), withEmpty })
    {
        const PDFTrueTypeSubset plain = Helper::createSubset(tables, { 4 }, &error);
        QCOMPARE(error, PDFTrueTypeSubsetError::None);
        QCOMPARE(plain.fontFile, Fonts::getBasicSubsetFile());
        QVERIFY(!Helper::readTables(plain.fontFile).count("OS/2"));
    }
}

// ---- the refusals: the checks 1 - 5 (both functions) ----

void TrueTypeSubsetterTest::refusedNoGlyf()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::NoGlyf, { 4 }, PDFTrueTypeSubsetError::NoGlyphOutlines, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedVariable()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::Variable, { 4 }, PDFTrueTypeSubsetError::VariableFont, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedNoHead()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::NoHead, { 4 }, PDFTrueTypeSubsetError::MissingTable, true);
    QVERIFY2(message.isEmpty(), message.constData());

    // An empty table is no table
    Fonts::Tables tables = Helper::basic();
    tables["head"] = QByteArray();
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::MissingTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedNoHhea()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::NoHhea, { 4 }, PDFTrueTypeSubsetError::MissingTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedNoMaxp()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::NoMaxp, { 4 }, PDFTrueTypeSubsetError::MissingTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedNoHmtx()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::NoHmtx, { 4 }, PDFTrueTypeSubsetError::MissingTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedNoLoca()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::NoLoca, { 4 }, PDFTrueTypeSubsetError::MissingTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedHeadTruncated()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::HeadTruncated, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedHeadMagic()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::HeadMagic, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedHeadUnitsPerEmZero()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::HeadUnitsPerEmZero, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());

    // The range is 16 ... 16384: 15 and 16385 refused, 16 and 16384 accepted
    for (const int unitsPerEm : { 15, 16385 })
    {
        Fonts::Tables tables = Helper::basic();
        tables["head"] = Fonts::withU16(tables["head"], 18, unitsPerEm);
        message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
        QVERIFY2(message.isEmpty(), message.constData());
    }
    for (const int unitsPerEm : { 16, 16384 })
    {
        Fonts::Tables tables = Helper::basic();
        tables["head"] = Fonts::withU16(tables["head"], 18, unitsPerEm);
        PDFTrueTypeFaceInfo info;
        QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(tables, &info), PDFTrueTypeSubsetError::None);
        QCOMPARE(int(info.unitsPerEm), unitsPerEm);
    }
}

void TrueTypeSubsetterTest::refusedHeadLocaFormat()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::HeadLocaFormat, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());

    // -1 (0xFFFF as an i16) is no format either
    Fonts::Tables tables = Helper::basic();
    tables["head"] = Fonts::withU16(tables["head"], 50, 0xFFFF);
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedMaxpTruncated()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::MaxpTruncated, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedMaxpVersion()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::MaxpVersion, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedMaxpNoGlyphs()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::MaxpNoGlyphs, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedHheaTruncated()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::HheaTruncated, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedHheaNoMetrics()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::HheaNoMetrics, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedHheaTooManyMetrics()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::HheaTooManyMetrics, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());

    // The same with an "hmtx" long enough for 4 x 7 + 2 x (6 - 7) = 26 bytes (28): only numberOfHMetrics > numGlyphs
    // refuses it
    Fonts::Tables tables = Fonts::createDamagedTables(Fonts::Damage::HheaTooManyMetrics);
    tables["hmtx"].append(QByteArray(6, '\0'));
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());

    // numberOfHMetrics = numGlyphs (6) is valid
    tables = Helper::basic();
    tables["hhea"] = Fonts::withU16(tables["hhea"], 34, 6);
    tables["hmtx"].append(QByteArray(2, '\0'));
    PDFTrueTypeFaceInfo info;
    QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(tables, &info), PDFTrueTypeSubsetError::None);
}

void TrueTypeSubsetterTest::refusedHmtxTruncated()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::HmtxTruncated, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedLocaTruncated()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::LocaTruncated, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());

    // The format 1 needs 4 x 7 = 28 bytes: 27 refused
    Fonts::Description description = Fonts::createBasicDescription();
    description.isLongLoca = true;
    Fonts::Tables tables = Fonts::createTables(description);
    QCOMPARE(tables["loca"].size(), qsizetype(28));
    tables["loca"].chop(1);
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::InvalidTable, true);
    QVERIFY2(message.isEmpty(), message.constData());
}

// ---- the refusals: a glyph of the subset (createSubset) ----

void TrueTypeSubsetterTest::refusedLocaPastGlyf()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::LocaPastGlyf, { 5 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedLocaDescending()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::LocaDescending, { 3 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
    message = Helper::checkDamage(Fonts::Damage::LocaDescending, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedGlyfTruncated()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::GlyfTruncated, { 5 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedGlyphHeaderTruncated()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::GlyphHeaderTruncated, { 2 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
    message = Helper::checkDamage(Fonts::Damage::GlyphHeaderTruncated, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());

    // One byte is too short as well; ten bytes (only the header) are a glyph
    Fonts::Tables tables = Helper::basic();
    tables["loca"] = Fonts::withU16(tables["loca"], 6, (34 + 2) / 2);
    message = Helper::checkRefused(tables, { 2 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedComponentPastGlyph()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::ComponentPastGlyph, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedComponentMoreWithoutRecord()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::ComponentMoreWithoutRecord, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedComponentIndex()
{
    QByteArray message = Helper::checkDamage(Fonts::Damage::ComponentIndex, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());

    // The same, when "loca" holds one more entry than numGlyphs needs ("at least" is valid): the glyph 6 would have
    // a range there (an empty one), but it is not a glyph of the font
    Fonts::Tables tables = Fonts::createDamagedTables(Fonts::Damage::ComponentIndex);
    tables["loca"].append(tables["loca"].right(2));
    QCOMPARE(tables["loca"].size(), qsizetype(16));
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedComponentInstructionsCount()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::ComponentInstructionsCount, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedComponentInstructionsPast()
{
    const QByteArray message = Helper::checkDamage(Fonts::Damage::ComponentInstructionsPast, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedTooManyComponents()
{
    // MAXIMUM_COMPONENTS records of 6 bytes (8-bit arguments) are a glyph; one more is not
    const int limit = PDFTrueTypeSubsetter::MAXIMUM_COMPONENTS;
    for (const int count : { limit, limit + 1 })
    {
        Fonts::Description description = Fonts::createBasicDescription();
        std::vector<Fonts::Component> components(size_t(count), Fonts::Component{ 2, 0, 0, false, Fonts::Component::Scale::None });
        description.glyphs[4] = Fonts::createCompositeGlyph(components, 100, 0, 200, 700, 900);
        const Fonts::Tables tables = Fonts::createTables(description);
        QCOMPARE(Helper::getGlyph(tables, 4).size(), qsizetype(10 + 6 * count));

        if (count == limit)
        {
            PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
            const PDFTrueTypeSubset subset = Helper::createSubset(tables, { 4 }, &error);
            QCOMPARE(error, PDFTrueTypeSubsetError::None);
            QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 2, 4 }));
        }
        else
        {
            const QByteArray message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::InvalidGlyph, false);
            QVERIFY2(message.isEmpty(), message.constData());
        }
    }
}

void TrueTypeSubsetterTest::untouchedDefect()
{
    // A defect of a glyph nobody asked for refuses nothing: the glyph 5 ends behind "glyf", or "glyf" is cut inside of
    // the glyph 5 - the subset of { 4 } is the expected file all the same
    for (const Fonts::Damage damage : { Fonts::Damage::LocaPastGlyf, Fonts::Damage::GlyfTruncated })
    {
        PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
        const PDFTrueTypeSubset subset = Helper::createSubset(Fonts::createDamagedTables(damage), { 4 }, &error);
        QCOMPARE(error, PDFTrueTypeSubsetError::None);
        QCOMPARE(subset.fontFile, Fonts::getBasicSubsetFile());
    }
}

void TrueTypeSubsetterTest::refusedGlyphIndex()
{
    // The basic font has the glyphs 0 ... 5
    const QByteArray message = Helper::checkRefused(Helper::basic(), { 1, 6 }, PDFTrueTypeSubsetError::InvalidGlyphIndex, false);
    QVERIFY2(message.isEmpty(), message.constData());

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    Helper::createSubset(Helper::basic(), { 5 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
}

void TrueTypeSubsetterTest::refusedTooManyGlyphs()
{
    const size_t limit = PDFTrueTypeSubsetter::MAXIMUM_WANTED_GLYPHS;
    QCOMPARE(limit, size_t(65535));

    const QByteArray message = Helper::checkRefused(Helper::basic(), std::vector<quint16>(limit + 1, 0), PDFTrueTypeSubsetError::TooManyGlyphs, false);
    QVERIFY2(message.isEmpty(), message.constData());

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(Helper::basic(), std::vector<quint16>(limit, 0), &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0 }));
}

void TrueTypeSubsetterTest::refusedTableTooLarge()
{
    // A table copied into every subset (the three hinting tables, "OS/2") of MAXIMUM_HINTING_TABLE_SIZE + 1 bytes is
    // refused, of exactly that size accepted and copied
    const qsizetype limit = PDFTrueTypeSubsetter::MAXIMUM_HINTING_TABLE_SIZE;
    QCOMPARE(limit, qsizetype(128 * 1024));

    for (const char* tag : { "cvt ", "fpgm", "prep", "OS/2" })
    {
        Fonts::Tables tables = Helper::basic();
        tables[tag] = QByteArray(limit + 1, '\x01');
        const QByteArray message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::TableTooLarge, true);
        QVERIFY2(message.isEmpty(), (QByteArray(tag) + ": " + message).constData());

        tables[tag] = QByteArray(limit, '\x01');
        PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
        const PDFTrueTypeSubset subset = Helper::createSubset(tables, { 4 }, &error);
        QCOMPARE(error, PDFTrueTypeSubsetError::None);
        QCOMPARE(Helper::readTables(subset.fontFile).at(tag), tables[tag]);
    }
}

void TrueTypeSubsetterTest::refusedSubsetTooLarge()
{
    // A small damaged font, whose subset would be large: "glyf" is one glyph of 65536 bytes (numberOfContours 0 -
    // a simple glyph is copied, not read) and "loca" (the format 1) is 0, 65536, 0, 65536, ... - every even glyph is
    // the whole "glyf", every odd one descends (InvalidGlyph, when it is asked for). MAXIMUM_SUBSET_SIZE (4 MiB) is
    // 64 copies of the glyph; the source has 2 x 64 + 3 = 131 glyphs and about 66 KiB; no row allocates the large
    // file, the subsetter refuses before it would (the largest file made here is 4 copies, 256 KiB).
    const qsizetype glyphSize = 65536;
    QCOMPARE(PDFTrueTypeSubsetter::MAXIMUM_SUBSET_SIZE, qsizetype(4) * 1024 * 1024);
    const int copiesAtLimit = int(PDFTrueTypeSubsetter::MAXIMUM_SUBSET_SIZE / glyphSize);
    QCOMPARE(copiesAtLimit, 64);
    const int numGlyphs = 2 * copiesAtLimit + 3;
    Fonts::Tables tables = Helper::basic();
    QByteArray glyf(glyphSize, '\0');
    glyf = Fonts::withU16(glyf, 6, 100);
    glyf = Fonts::withU16(glyf, 8, 100);
    tables["glyf"] = glyf;
    QByteArray loca;
    for (int i = 0; i <= numGlyphs; ++i)
    {
        Fonts::appendU32(&loca, (i % 2 == 0) ? 0u : quint32(glyphSize));
    }
    tables["loca"] = loca;
    QByteArray hmtx;
    Fonts::appendU16(&hmtx, 500);
    Fonts::appendU16(&hmtx, 0);
    hmtx.append(QByteArray(2 * (numGlyphs - 1), '\0'));
    tables["hmtx"] = hmtx;
    tables["head"] = Fonts::withU16(tables["head"], 50, 1);
    tables["hhea"] = Fonts::withU16(tables["hhea"], 34, 1);
    tables["maxp"] = Fonts::withU16(tables["maxp"], 4, numGlyphs);

    // The glyph 0 and the even glyphs 2, 4, 6: four copies of the glyph - "glyf" 4 x 65536, the format 1
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    PDFTrueTypeSubset subset = Helper::createSubset(tables, { 2, 4, 6 }, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(subset.sourceGlyphs == std::vector<quint16>({ 0, 2, 4, 6 }));
    const Fonts::Tables written = Helper::readTables(subset.fontFile);
    QCOMPARE(written.at("glyf").size(), 4 * glyphSize);
    QCOMPARE(Fonts::readU16(written.at("head"), 50), 1);
    QCOMPARE(Helper::getGlyph(written, 3), glyf);

    // 64 copies (the glyph 0 and the glyphs 2 ... 126): "glyf" is exactly MAXIMUM_SUBSET_SIZE, the file with the
    // other tables is longer - refused after the walk. 65 copies (up to the glyph 128): "glyf" alone is longer -
    // refused during the walk.
    for (const int copies : { copiesAtLimit, copiesAtLimit + 1 })
    {
        std::vector<quint16> wanted;
        for (int i = 1; i < copies; ++i)
        {
            wanted.push_back(quint16(2 * i));
        }
        const QByteArray message = Helper::checkRefused(tables, wanted, PDFTrueTypeSubsetError::SubsetTooLarge, false);
        QVERIFY2(message.isEmpty(), (QByteArray::number(copies) + ": " + message).constData());
    }

    // The check during the walk comes before a defect of a glyph later in the walk order (contract 1, check 11): the
    // 65 copies and the odd glyph 129 (its "loca" descends: 65536, 0) - SubsetTooLarge at the glyph 128, the walk
    // never reaches 129. The glyph 129 alone (with the glyph 0) is InvalidGlyph.
    std::vector<quint16> wanted;
    for (int i = 1; i <= copiesAtLimit; ++i)
    {
        wanted.push_back(quint16(2 * i));
    }
    QCOMPARE(int(wanted.back()), 128);
    wanted.push_back(quint16(2 * copiesAtLimit + 1));
    QByteArray message = Helper::checkRefused(tables, wanted, PDFTrueTypeSubsetError::SubsetTooLarge, false);
    QVERIFY2(message.isEmpty(), message.constData());
    message = Helper::checkRefused(tables, { quint16(2 * copiesAtLimit + 1) }, PDFTrueTypeSubsetError::InvalidGlyph, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

void TrueTypeSubsetterTest::refusedOrder()
{
    // The first check, which fails, gives the reason: 1 before 2, 2 before 4, 3 before 4, 4 before 5, 6 before 7,
    // 7 before 8
    Fonts::Tables tables = Fonts::createDamagedTables(Fonts::Damage::NoGlyf);
    tables["fvar"] = Fonts::createFvarTable();
    QByteArray message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::NoGlyphOutlines, true);
    QVERIFY2(message.isEmpty(), message.constData());

    tables = Fonts::createDamagedTables(Fonts::Damage::NoHead);
    tables["fvar"] = Fonts::createFvarTable();
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::VariableFont, true);
    QVERIFY2(message.isEmpty(), message.constData());

    tables = Fonts::createDamagedTables(Fonts::Damage::NoHead);
    tables["prep"] = QByteArray(PDFTrueTypeSubsetter::MAXIMUM_HINTING_TABLE_SIZE + 1, '\x01');
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::TableTooLarge, true);
    QVERIFY2(message.isEmpty(), message.constData());

    tables = Fonts::createDamagedTables(Fonts::Damage::NoHead);
    tables["maxp"].chop(1);
    message = Helper::checkRefused(tables, { 4 }, PDFTrueTypeSubsetError::MissingTable, true);
    QVERIFY2(message.isEmpty(), message.constData());

    message = Helper::checkRefused(Helper::basic(), std::vector<quint16>(PDFTrueTypeSubsetter::MAXIMUM_WANTED_GLYPHS + 1, 6), PDFTrueTypeSubsetError::TooManyGlyphs, false);
    QVERIFY2(message.isEmpty(), message.constData());

    message = Helper::checkRefused(Fonts::createDamagedTables(Fonts::Damage::LocaPastGlyf), { 5, 6 }, PDFTrueTypeSubsetError::InvalidGlyphIndex, false);
    QVERIFY2(message.isEmpty(), message.constData());
}

// ---- the values of a face ----

void TrueTypeSubsetterTest::faceInfoBasic()
{
    Fonts::Tables tables = Helper::basic();
    tables["OS/2"] = Fonts::createOs2Table(700, 8, 0x0020, 0x0802, 660);
    tables["post"] = Fonts::createPostTable(quint32(-12 * 65536), true);
    tables["name"] = Fonts::createNameTable(QStringLiteral("Test Sans"), QStringLiteral("Bold"), QStringLiteral("TestSans-Bold"));

    PDFTrueTypeFaceInfo info = Helper::createMarkedInfo();
    QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(tables, &info), PDFTrueTypeSubsetError::None);
    QCOMPARE(int(info.unitsPerEm), 1000);
    QCOMPARE(int(info.numGlyphs), 6);
    QCOMPARE(int(info.xMin), 0);
    QCOMPARE(int(info.yMin), 0);
    QCOMPARE(int(info.xMax), 800);
    QCOMPARE(int(info.yMax), 700);
    QCOMPARE(int(info.macStyle), 0);
    QCOMPARE(int(info.ascender), 800);
    QCOMPARE(int(info.descender), -200);
    QCOMPARE(int(info.weightClass), 700);
    QCOMPARE(int(info.fsType), 8);
    QCOMPARE(int(info.fsSelection), 0x0020);
    QCOMPARE(int(info.familyClass), 0x0802);
    QVERIFY(info.hasCapHeight);
    QCOMPARE(int(info.capHeight), 660);
    QCOMPARE(info.italicAngle, -12.0);
    QVERIFY(info.isFixedPitch);
    QCOMPARE(info.postScriptName, QStringLiteral("TestSans-Bold"));
    QCOMPARE(info.familyName, QStringLiteral("Test Sans"));

    // A negative box, macStyle bold and italic, a fractional angle (-11.5 = 0xFFF48000)
    tables["head"] = Fonts::withU16(tables["head"], 36, -100);
    tables["head"] = Fonts::withU16(tables["head"], 38, -250);
    tables["head"] = Fonts::withU16(tables["head"], 44, 3);
    tables["post"] = Fonts::createPostTable(0xFFF48000u, false);
    QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(tables, &info), PDFTrueTypeSubsetError::None);
    QCOMPARE(int(info.xMin), -100);
    QCOMPARE(int(info.yMin), -250);
    QCOMPARE(int(info.macStyle), 3);
    QCOMPARE(info.italicAngle, -11.5);
    QVERIFY(!info.isFixedPitch);
}

void TrueTypeSubsetterTest::faceInfoWithoutOptionalTables()
{
    // Without "OS/2", "post", "name": the defaults of the contract
    PDFTrueTypeFaceInfo info = Helper::createMarkedInfo();
    QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(Helper::basic(), &info), PDFTrueTypeSubsetError::None);
    QCOMPARE(int(info.unitsPerEm), 1000);
    QCOMPARE(int(info.numGlyphs), 6);
    QCOMPARE(int(info.weightClass), 0);
    QCOMPARE(int(info.fsType), 0);
    QCOMPARE(int(info.fsSelection), 0);
    QCOMPARE(int(info.familyClass), 0);
    QVERIFY(!info.hasCapHeight);
    QCOMPARE(int(info.capHeight), 0);
    QCOMPARE(info.italicAngle, 0.0);
    QVERIFY(!info.isFixedPitch);
    QVERIFY(info.postScriptName.isEmpty());
    QVERIFY(info.familyName.isEmpty());

    // A "post" of 15 bytes is too short: the angle 0, not fixed
    Fonts::Tables tables = Helper::basic();
    tables["post"] = Fonts::createPostTable(quint32(-12 * 65536), true).left(15);
    QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(tables, &info), PDFTrueTypeSubsetError::None);
    QCOMPARE(info.italicAngle, 0.0);
    QVERIFY(!info.isFixedPitch);
    tables["post"] = Fonts::createPostTable(quint32(-12 * 65536), true).left(16);
    QCOMPARE(PDFTrueTypeSubsetter::readFaceInfo(tables, &info), PDFTrueTypeSubsetError::None);
    QCOMPARE(info.italicAngle, -12.0);
    QVERIFY(info.isFixedPitch);
}

void TrueTypeSubsetterTest::faceInfoShortOs2()
{
    const QByteArray os2 = Fonts::createOs2Table(700, 8, 0x0020, 0x0802, 660);
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;

    // 10 bytes (the version 2): usWeightClass (4) and fsType (8) are inside, the rest is not
    PDFTrueTypeFaceInfo info = Helper::readWithOs2(os2.left(10), &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(int(info.weightClass), 700);
    QCOMPARE(int(info.fsType), 8);
    QCOMPARE(int(info.familyClass), 0);
    QCOMPARE(int(info.fsSelection), 0);
    QVERIFY(!info.hasCapHeight);

    // 9 bytes: fsType is not inside
    info = Helper::readWithOs2(os2.left(9), &error);
    QCOMPARE(int(info.weightClass), 700);
    QCOMPARE(int(info.fsType), 0);

    // 63 bytes: sFamilyClass (30) inside, fsSelection (62) not
    info = Helper::readWithOs2(os2.left(63), &error);
    QCOMPARE(int(info.familyClass), 0x0802);
    QCOMPARE(int(info.fsSelection), 0);
    info = Helper::readWithOs2(os2.left(64), &error);
    QCOMPARE(int(info.fsSelection), 0x0020);

    // The version 2: sCapHeight needs 90 bytes
    info = Helper::readWithOs2(os2.left(89), &error);
    QVERIFY(!info.hasCapHeight);
    info = Helper::readWithOs2(os2.left(90), &error);
    QVERIFY(info.hasCapHeight);
    QCOMPARE(int(info.capHeight), 660);

    // The version 1 has no sCapHeight, even with 96 bytes
    info = Helper::readWithOs2(Fonts::withU16(os2, 0, 1), &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(int(info.fsSelection), 0x0020);
    QVERIFY(!info.hasCapHeight);
    QCOMPARE(int(info.capHeight), 0);
}

void TrueTypeSubsetterTest::faceInfoNameClasses()
{
    using Record = Helper::NameRecord;
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const Record macintosh{ 1, 0, 0, 6, QByteArray("Mac-Name"), -1 };
    const Record windows{ 3, 1, 0x0409, 6, Helper::utf16(QStringLiteral("Win-Name")), -1 };

    // (d) in front of (a): (a) wins; the family (nameID 1) is not there
    PDFTrueTypeFaceInfo info = Helper::readWithName(Helper::createNameTable({ macintosh, windows }), &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(info.postScriptName, QStringLiteral("Win-Name"));
    QVERIFY(info.familyName.isEmpty());

    // Only (d): its bytes, a byte above 0x7E or below 0x20 as "?" (41 62 7F 80 1F 7E: "A", "b", three times "?", "~")
    info = Helper::readWithName(Helper::createNameTable({ Record{ 1, 0, 0, 6, QByteArray::fromHex("41627F801F7E"), -1 } }), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("Ab???~"));

    // A Macintosh record of another encoding is not used
    info = Helper::readWithName(Helper::createNameTable({ Record{ 1, 1, 0, 6, QByteArray("X"), -1 } }), &error);
    QVERIFY(info.postScriptName.isEmpty());

    // The classes (a) > (b) > (c) > (d), whatever the order of the records; in one class the first record
    const Record classB{ 3, 10, 0x0405, 6, Helper::utf16(QStringLiteral("B")), -1 };
    const Record classC{ 0, 3, 0, 6, Helper::utf16(QStringLiteral("C")), -1 };
    info = Helper::readWithName(Helper::createNameTable({ macintosh, classC, classB }), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("B"));
    info = Helper::readWithName(Helper::createNameTable({ macintosh, classC }), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("C"));
    info = Helper::readWithName(Helper::createNameTable({ classB, windows, Record{ 3, 1, 0x0409, 6, Helper::utf16(QStringLiteral("Second")), -1 } }), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("Win-Name"));

    // (a) - (c) are UTF-16BE: a character outside of Latin-1 and a surrogate pair stay as they are
    info = Helper::readWithName(Helper::createNameTable({ Record{ 3, 1, 0x0409, 1, QByteArray::fromHex("0160D83DDE00"), -1 } }), &error);
    QCOMPARE(info.familyName, QString(QChar(0x0160)) + QChar(0xD83D) + QChar(0xDE00));

    // The string of (a) ends behind the table: skipped, (d) taken
    info = Helper::readWithName(Helper::createNameTable({ macintosh, Record{ 3, 1, 0x0409, 6, Helper::utf16(QStringLiteral("AB")), 6 } }), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("Mac-Name"));

    // An odd UTF-16 length: skipped
    info = Helper::readWithName(Helper::createNameTable({ macintosh, Record{ 3, 1, 0x0409, 6, Helper::utf16(QStringLiteral("AB")), 3 } }), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("Mac-Name"));

    // A string longer than MAXIMUM_NAME_LENGTH bytes: skipped; of exactly that length: taken
    const int maximumLength = PDFTrueTypeSubsetter::MAXIMUM_NAME_LENGTH;
    info = Helper::readWithName(Helper::createNameTable({ macintosh, Record{ 3, 1, 0x0409, 6, Helper::utf16(QString(maximumLength / 2 + 1, QLatin1Char('L'))), -1 } }), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("Mac-Name"));
    info = Helper::readWithName(Helper::createNameTable({ macintosh, Record{ 3, 1, 0x0409, 6, Helper::utf16(QString(maximumLength / 2, QLatin1Char('L'))), -1 } }), &error);
    QCOMPARE(info.postScriptName, QString(maximumLength / 2, QLatin1Char('L')));

    // A record outside of the table: the count 2, one record and its string of 3 bytes (the table ends at 6 + 12 +
    // 3 = 21, the second record would lie at 18 ... 30)
    QByteArray table = Helper::createNameTable({ Record{ 1, 0, 0, 6, QByteArray("abc"), -1 } });
    table = Fonts::withU16(table, 2, 2);
    QCOMPARE(table.size(), qsizetype(21));
    info = Helper::readWithName(table, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(info.postScriptName, QStringLiteral("abc"));

    // A record of (a), whose last field (the offset) is cut by the end of the table, is skipped too: the count 2,
    // stringOffset 0, a record of (d) with 3 bytes at 18 (the first bytes of the second record: 00 03 00, "???"),
    // the second record (3 / 1 / 0x0409, the nameID 6, the length 2) without the last byte of its offset
    table = Helper::createNameTable({ Record{ 1, 0, 0, 6, QByteArray(), 3 }, Record{ 3, 1, 0x0409, 6, QByteArray(), 2 } });
    table = Fonts::withU16(table, 4, 0);
    table = Fonts::withU16(table, 6 + 10, 18);
    table.chop(1);
    QCOMPARE(table.size(), qsizetype(29));
    QCOMPARE(table.mid(18, 3).toHex(), QByteArray("000300"));
    info = Helper::readWithName(table, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(info.postScriptName, QStringLiteral("???"));

    // MAXIMUM_NAME_RECORDS records: read; one more: no name at all
    const int maximumRecords = PDFTrueTypeSubsetter::MAXIMUM_NAME_RECORDS;
    std::vector<Record> records(size_t(maximumRecords - 1), Record{ 3, 1, 0x0409, 2, QByteArray(), -1 });
    records.push_back(windows);
    info = Helper::readWithName(Helper::createNameTable(records), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("Win-Name"));
    records.insert(records.begin(), Record{ 3, 1, 0x0409, 2, QByteArray(), -1 });
    QCOMPARE(records.size(), size_t(maximumRecords + 1));
    info = Helper::readWithName(Helper::createNameTable(records), &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QVERIFY(info.postScriptName.isEmpty());

    // The format 2 is not known: no name
    info = Helper::readWithName(Fonts::withU16(Helper::createNameTable({ windows }), 0, 2), &error);
    QVERIFY(info.postScriptName.isEmpty());
    info = Helper::readWithName(Fonts::withU16(Helper::createNameTable({ windows }), 0, 1), &error);
    QCOMPARE(info.postScriptName, QStringLiteral("Win-Name"));
}

// ---- a font of the repository, read back by FreeType ----

void TrueTypeSubsetterTest::realFontOutlines()
{
    const QByteArray file = Families::getRepositoryFontFile();
    QVERIFY(!file.isEmpty());
    Fonts::Tables source;
    QVERIFY(Fonts::readFontFile(file, &source));

    // The glyphs of "A", "g", "Á", U+00A0 (contenttestfonts.h: 36, 74, 131, 98)
    const QRawFont rawFont(file, 100.0);
    QVERIFY(rawFont.isValid());
    const QList<quint32> indices = rawFont.glyphIndexesForString(QString(QChar(0x0041)) + QChar(0x0067) + QChar(0x00C1) + QChar(0x00A0));
    QCOMPARE(indices, QList<quint32>({ 36, 74, 131, 98 }));
    std::vector<quint16> wanted;
    for (const quint32 index : indices)
    {
        wanted.push_back(quint16(index));
    }

    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(source, wanted, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.sourceGlyphs.front(), quint16(0));
    QVERIFY(std::is_sorted(subset.sourceGlyphs.cbegin(), subset.sourceGlyphs.cend()));
    QCOMPARE(subset.advances.size(), subset.sourceGlyphs.size());

    // The glyph of "Á" is a composite one in the source, and its components are in the subset
    const QByteArray composite = Helper::getGlyph(source, 131);
    QCOMPARE(Fonts::readI16(composite, 0), -1);
    const std::vector<int> components = Helper::getComponents(composite);
    QVERIFY(!components.empty());
    for (const int component : components)
    {
        QVERIFY2(std::binary_search(subset.sourceGlyphs.cbegin(), subset.sourceGlyphs.cend(), quint16(component)), QByteArray::number(component).constData());
    }

    // The advances the subset names are those of "hmtx" (contenttestfonts.h: "A" 1366, "g" 1139, U+00A0 569, "Á" 1366)
    const std::vector<std::pair<quint16, quint16>> advances = { { 36, 1366 }, { 74, 1139 }, { 98, 569 }, { 131, 1366 } };
    for (const auto& item : advances)
    {
        const auto it = std::lower_bound(subset.sourceGlyphs.cbegin(), subset.sourceGlyphs.cend(), item.first);
        QVERIFY(it != subset.sourceGlyphs.cend() && *it == item.first);
        QCOMPARE(subset.advances[size_t(it - subset.sourceGlyphs.cbegin())], item.second);
    }

    // Both files shown by the same reader: every glyph i >= 1 of the subset (the code i) is the glyph
    // sourceGlyphs[i] of the whole file (the code sourceGlyphs[i]) - the same elements, the same advance
    std::vector<int> subsetCodes;
    std::vector<int> sourceCodes;
    for (size_t i = 1; i < subset.sourceGlyphs.size(); ++i)
    {
        subsetCodes.push_back(int(i));
        sourceCodes.push_back(int(subset.sourceGlyphs[i]));
    }
    std::vector<Helper::ShownGlyph> subsetGlyphs;
    std::vector<Helper::ShownGlyph> sourceGlyphs;
    QString message;
    QVERIFY2(Helper::showGlyphs(subset.fontFile, subsetCodes, &subsetGlyphs, &message), qPrintable(message));
    QVERIFY2(Helper::showGlyphs(file, sourceCodes, &sourceGlyphs, &message), qPrintable(message));
    int outlines = 0;
    for (size_t i = 0; i < subsetCodes.size(); ++i)
    {
        const QByteArray difference = Helper::compareShown(subsetGlyphs[i], sourceGlyphs[i]);
        QVERIFY2(difference.isEmpty(), (QByteArray("glyph ") + QByteArray::number(sourceCodes[i]) + ": " + difference).constData());
        QVERIFY(subsetGlyphs[i].advance > 0.0);
        outlines += subsetGlyphs[i].hasOutline ? 1 : 0;
    }

    // U+00A0 (the glyph 98) is a composite of the space (the glyph 3, no outline - read by the reader of the row): both
    // are in the subset without an outline, every other glyph has one
    QVERIFY(Helper::getComponents(Helper::getGlyph(source, 98)) == std::vector<int>({ 3 }));
    QVERIFY(Helper::getGlyph(source, 3).isEmpty());
    QVERIFY(std::binary_search(subset.sourceGlyphs.cbegin(), subset.sourceGlyphs.cend(), quint16(3)));
    QCOMPARE(outlines, int(subsetCodes.size()) - 2);

    // The glyph 0 (the library draws nothing for the code 0) by its bytes
    const Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(Helper::getGlyph(tables, 0), Helper::padded(Helper::getGlyph(source, 0)));
}

void TrueTypeSubsetterTest::realFontEveryGlyph()
{
    const QByteArray file = Families::getRepositoryFontFile();
    QVERIFY(!file.isEmpty());
    Fonts::Tables source;
    QVERIFY(Fonts::readFontFile(file, &source));
    const int numGlyphs = Fonts::readU16(source.at("maxp"), 4);
    QCOMPARE(numGlyphs, 2620);

    std::vector<quint16> wanted;
    for (int glyph = numGlyphs - 1; glyph >= 0; --glyph)
    {
        wanted.push_back(quint16(glyph));
    }
    PDFTrueTypeSubsetError error = PDFTrueTypeSubsetError::None;
    const PDFTrueTypeSubset subset = Helper::createSubset(source, wanted, &error);
    QCOMPARE(error, PDFTrueTypeSubsetError::None);
    QCOMPARE(subset.sourceGlyphs.size(), size_t(numGlyphs));

    // Every glyph is itself: the same numbers, the source bytes padded to four, the same metrics (2620 long ones)
    const Fonts::Tables tables = Helper::readTables(subset.fontFile);
    QCOMPARE(Fonts::readU16(tables.at("maxp"), 4), numGlyphs);
    QCOMPARE(tables.at("hmtx"), source.at("hmtx"));
    for (int glyph = 0; glyph < numGlyphs; ++glyph)
    {
        QCOMPARE(int(subset.sourceGlyphs[size_t(glyph)]), glyph);
        const QByteArray subsetGlyph = Helper::getGlyph(tables, glyph);
        if (subsetGlyph != Helper::padded(Helper::getGlyph(source, glyph)))
        {
            QFAIL(QByteArray("glyph " + QByteArray::number(glyph)).constData());
        }
        QCOMPARE(subsetGlyph.size() % 4, qsizetype(0));
    }
}

// A QGuiApplication: the rows of the real font ask QRawFont for the glyphs of its characters
// ---- the metrics of one glyph ----

void TrueTypeSubsetterTest::glyphMetricsOfBasicFont()
{
    // The basic font (truetypetestfonts.h): the advance of "hmtx" and the box of the glyph header, by hand
    struct Case
    {
        quint16 glyph;
        int advance;
        bool hasOutline;
        int xMin;
        int yMin;
        int xMax;
        int yMax;
    };
    const Case cases[] = {
        { 0, 500, true, 50, 0, 450, 700 },      // .notdef: the rectangle [50 0 450 700]
        { 1, 250, false, 0, 0, 0, 0 },          // the space: no outline, the box 0
        { 3, 600, true, 0, 0, 500, 500 },       // a simple glyph
        { 4, 900, true, 100, 0, 800, 700 },     // the composite: the box of its header, the components not read
        { 5, 900, true, 10, 10, 400, 400 },     // behind the five long metrics: the advance of the last record (the glyph 4)
    };

    for (const Case& item : cases)
    {
        PDFTrueTypeGlyphMetrics metrics;
        metrics.advance = 7;
        metrics.xMin = 7;
        QCOMPARE(PDFTrueTypeSubsetter::readGlyphMetrics(Helper::basic(), item.glyph, &metrics), PDFTrueTypeSubsetError::None);
        const QByteArray name = QByteArray::number(item.glyph);
        QVERIFY2(int(metrics.advance) == item.advance, name.constData());
        QVERIFY2(metrics.hasOutline == item.hasOutline, name.constData());
        QVERIFY2(int(metrics.xMin) == item.xMin && int(metrics.yMin) == item.yMin && int(metrics.xMax) == item.xMax && int(metrics.yMax) == item.yMax, name.constData());
    }

    // A composite, whose second component names a glyph the font has not (Damage::ComponentIndex): the metrics read
    // the header only, so they are given; the subset of the same glyph is refused
    PDFTrueTypeGlyphMetrics metrics;
    QCOMPARE(PDFTrueTypeSubsetter::readGlyphMetrics(Fonts::createDamagedTables(Fonts::Damage::ComponentIndex), 4, &metrics), PDFTrueTypeSubsetError::None);
    QCOMPARE(int(metrics.advance), 900);
    QCOMPARE(int(metrics.xMax), 800);
}

void TrueTypeSubsetterTest::glyphMetricsRefused()
{
    // A refusal leaves the metrics as they were: the checks 1 - 5 of the face, the index, the range of the glyph
    struct Case
    {
        Fonts::Tables tables;
        quint16 glyph;
        PDFTrueTypeSubsetError expected;
        const char* name;
    };
    const Case cases[] = {
        { Fonts::createDamagedTables(Fonts::Damage::NoHead), 0, PDFTrueTypeSubsetError::MissingTable, "no head" },
        { Fonts::createDamagedTables(Fonts::Damage::Variable), 0, PDFTrueTypeSubsetError::VariableFont, "fvar" },
        { Fonts::createDamagedTables(Fonts::Damage::HmtxTruncated), 0, PDFTrueTypeSubsetError::InvalidTable, "hmtx" },
        { Helper::basic(), 6, PDFTrueTypeSubsetError::InvalidGlyphIndex, "index 6" },
        { Helper::basic(), 65535, PDFTrueTypeSubsetError::InvalidGlyphIndex, "index 65535" },
        { Fonts::createDamagedTables(Fonts::Damage::GlyphHeaderTruncated), 2, PDFTrueTypeSubsetError::InvalidGlyph, "8 bytes" },
        { Fonts::createDamagedTables(Fonts::Damage::LocaDescending), 3, PDFTrueTypeSubsetError::InvalidGlyph, "descending" },
        { Fonts::createDamagedTables(Fonts::Damage::LocaPastGlyf), 5, PDFTrueTypeSubsetError::InvalidGlyph, "past glyf" },
        { Fonts::createDamagedTables(Fonts::Damage::GlyfTruncated), 5, PDFTrueTypeSubsetError::InvalidGlyph, "glyf cut" },
    };

    for (const Case& item : cases)
    {
        PDFTrueTypeGlyphMetrics metrics;
        metrics.advance = 7;
        metrics.yMax = 9;
        metrics.hasOutline = true;
        const PDFTrueTypeSubsetError error = PDFTrueTypeSubsetter::readGlyphMetrics(item.tables, item.glyph, &metrics);
        QVERIFY2(error == item.expected, (QByteArray(item.name) + ": " + PDFTrueTypeSubsetter::getErrorName(error)).constData());
        QVERIFY2(metrics.advance == 7 && metrics.yMax == 9 && metrics.hasOutline && metrics.xMin == 0, item.name);
    }

    // The glyphs next to the damaged ones are read (a defect of another glyph refuses nothing)
    PDFTrueTypeGlyphMetrics metrics;
    QCOMPARE(PDFTrueTypeSubsetter::readGlyphMetrics(Fonts::createDamagedTables(Fonts::Damage::LocaPastGlyf), 4, &metrics), PDFTrueTypeSubsetError::None);
    QCOMPARE(int(metrics.xMin), 100);
}

QTEST_MAIN(TrueTypeSubsetterTest)

#include "tst_truetypesubsettertest.moc"
