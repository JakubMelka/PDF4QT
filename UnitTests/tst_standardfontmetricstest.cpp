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

// Edit Content, stage E2, package P21: the widths of the glyphs of the 14 standard fonts from the AFM files of Adobe
// (GUI_overhaul/edit_tool/zadani.md 12.4; zadani_overeni.md chapter 8).
//
// The data (skeleton of stage E2, real tests - the package keeps them): the resources ":/afm" of Pdf4QtLibCore are
// the 15 files of the archive Core14_AFMs.zip of Adobe, byte for byte - the 14 AFM files and their license file
// MustRead.html, which the license forbids to separate from them. The expected sizes and SHA-256 values are those of
// the members of the archive (https://download.macromedia.com/pub/developer/opentype/tech-notes/Core14_AFMs.zip,
// SHA-256 8c892c3c49553cfd2d2a27c4495b4bb12e2875115be7fd127ed3876df19d8654; Pdf4QtLibCore/afm/README.txt), not of a
// run of this program.
//
// The tests of PDFStandardFontMetrics (package P21): the expected widths are read by hand from the AFM files (the
// lines "C ... ; WX ... ; N ... ;"), the glyph names of the codes from ISO 32000-2, Annex D.

#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdffont.h"
#include "pdfnametounicode.h"
#include "pdfstandardfontmetrics.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QtTest>

#include <algorithm>
#include <memory>
#include <thread>
#include <vector>

// A width in text space units is WX x 0.001: compared as a number (QCOMPARE of two doubles is fuzzy)
#define COMPARE_WIDTH(actual, expected) \
    do \
    { \
        const std::optional<pdf::PDFReal> actualWidth = (actual); \
        const std::optional<pdf::PDFReal> expectedWidth = (expected); \
        QVERIFY(actualWidth.has_value()); \
        QCOMPARE(*actualWidth, *expectedWidth); \
    } while (false)

class StandardFontMetricsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void resourceFileIsTheFileOfTheArchive_data();
    void resourceFileIsTheFileOfTheArchive();
    void resourceFolderHoldsTheArchiveOnly();
    void glyphWidthsByName();
    void codeWidthsOfFonts();
    void parserOfHandWrittenData();
    void threadsReadWithoutLock();
    void codeWidthsByNamesOfTheEncoding();
    void everyCodeOfTheLatinEncodingsHasWidth();

private:
    pdf::PDFFontPointer createFont(std::vector<std::pair<const char*, pdf::PDFObject>> entries);
    static pdf::PDFObject createDifferences(std::vector<std::pair<int, const char*>> differences);

    std::vector<std::unique_ptr<pdf::PDFDocument>> m_documents;
};

void StandardFontMetricsTest::initTestCase()
{
    // The resources of afm.qrc are a part of the library Pdf4QtLibCore: a program, which calls no function of the
    // library, does not load it (the linker drops the import) and finds no ":/afm". The placeholder calls nothing of
    // PDFStandardFontMetrics yet, so the library is loaded by a call of the table, by which the glyph names of the AFM
    // files are read: the glyph "A" of the Adobe Glyph List is U+0041.
    QCOMPARE(pdf::PDFNameToUnicode::getUnicodeForName(QByteArrayLiteral("A")), QChar(u'A'));
}

void StandardFontMetricsTest::resourceFileIsTheFileOfTheArchive_data()
{
    QTest::addColumn<int>("size");
    QTest::addColumn<QByteArray>("sha256");

    QTest::newRow("Courier.afm") << 15677 << QByteArrayLiteral("521e0d7c7521efd4be78a5a9c5398e4c67d0771e396115b0346bc4ef74ada53d");
    QTest::newRow("Courier-Bold.afm") << 15675 << QByteArrayLiteral("ad0150d4bedcc8877742bf94251fcec13e348dd599d4603f679d92027d1e6e99");
    QTest::newRow("Courier-BoldOblique.afm") << 15741 << QByteArrayLiteral("cb82e69ef5f6d421e8f404fe00bb0d993425aae79725331d0ebf847e94e97e92");
    QTest::newRow("Courier-Oblique.afm") << 15783 << QByteArrayLiteral("b27103b2a2ef6030c110626597e2ab47bb8279075a039ab9170facb0aa1f70e1");
    QTest::newRow("Helvetica.afm") << 77343 << QByteArrayLiteral("da33f1870474c8e68bfe3e2353ff107ab6c6eea1f9836ce2aaf1e1a07b17982f");
    QTest::newRow("Helvetica-Bold.afm") << 72096 << QByteArrayLiteral("b880d96baf56d0cc059f258f60b4d764ef49b555ab9db294b959c0016dee41f2");
    QTest::newRow("Helvetica-BoldOblique.afm") << 72192 << QByteArrayLiteral("69984a35ca26973a39f261cf83e0d367ea2e6517c590b0b030d4d4a219d9c269");
    QTest::newRow("Helvetica-Oblique.afm") << 77443 << QByteArrayLiteral("b4609b71b660a392ac09df35060271a876c2ce66617dd83bf826f742bb9d9721");
    QTest::newRow("MustRead.html") << 937 << QByteArrayLiteral("be71e055bb2551a6fc8b60dcf094bf40357858980abde86f76cc9a3c144d5403");
    QTest::newRow("Symbol.afm") << 9953 << QByteArrayLiteral("3d2128a820375a10de9bc8bf6cfb15ded482c01ca0f95cc0b3277f37ec8bde66");
    QTest::newRow("Times-Bold.afm") << 66839 << QByteArrayLiteral("b4a000ed85cb22c6cdd985aa0fd3f6f78ed5079b7c6860dc4f0234e0d0e3c522");
    QTest::newRow("Times-BoldItalic.afm") << 62026 << QByteArrayLiteral("93c4744ba955215de02c4aae0b777133442ada2f7ab5a2af30a040b792b3c55d");
    QTest::newRow("Times-Italic.afm") << 68995 << QByteArrayLiteral("ed37fa2e6a67b5b17dfd47f36fc7e90df32891a4408860dbc8d4cbbe9959e242");
    QTest::newRow("Times-Roman.afm") << 62879 << QByteArrayLiteral("768e1cabea085d489a63da3e80b96bc5abf0ec98d3073c9b4d6ba76e7bccba64");
    QTest::newRow("ZapfDingbats.afm") << 9752 << QByteArrayLiteral("a32565c90afd1b57a7008fc567b78d95cf1c22adff5e086094d666d88b039859");
}

void StandardFontMetricsTest::resourceFileIsTheFileOfTheArchive()
{
    // zadani.md 12.4: the data go into the library unchanged, byte for byte (a changed file would have to say so
    // inside of itself), and MustRead.html travels in the same .qrc. The name of the row is the name of the file.
    QFETCH(int, size);
    QFETCH(QByteArray, sha256);

    QFile file(QStringLiteral(":/afm/") + QString::fromLatin1(QTest::currentDataTag()));
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
    const QByteArray data = file.readAll();
    QCOMPARE(data.size(), qsizetype(size));
    QCOMPARE(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(), sha256);
}

void StandardFontMetricsTest::resourceFolderHoldsTheArchiveOnly()
{
    // The 14 fonts of ISO 32000-2, 9.6.2.2 (the standard Type 1 fonts) by their PostScript names, and the license
    // file: nothing is missing and nothing else is carried under the name of the data of Adobe
    QStringList expected = { QStringLiteral("Courier-Bold.afm"), QStringLiteral("Courier-BoldOblique.afm"), QStringLiteral("Courier-Oblique.afm"), QStringLiteral("Courier.afm"),
                             QStringLiteral("Helvetica-Bold.afm"), QStringLiteral("Helvetica-BoldOblique.afm"), QStringLiteral("Helvetica-Oblique.afm"), QStringLiteral("Helvetica.afm"),
                             QStringLiteral("MustRead.html"), QStringLiteral("Symbol.afm"),
                             QStringLiteral("Times-Bold.afm"), QStringLiteral("Times-BoldItalic.afm"), QStringLiteral("Times-Italic.afm"), QStringLiteral("Times-Roman.afm"),
                             QStringLiteral("ZapfDingbats.afm") };
    QStringList actual = QDir(QStringLiteral(":/afm")).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    expected.sort();
    actual.sort();
    QCOMPARE(actual, expected);
    QCOMPARE(actual.filter(QStringLiteral(".afm")).size(), 14);
}

pdf::PDFFontPointer StandardFontMetricsTest::createFont(std::vector<std::pair<const char*, pdf::PDFObject>> entries)
{
    // A font dictionary of the given entries in a document of one page (the font reads its
    // indirect values through the document)
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 200, 200));
    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Type"), pdf::PDFObject::createName("Font"));
    for (auto& entry : entries)
    {
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString(entry.first), std::move(entry.second));
    }
    const pdf::PDFObjectReference reference = builder.addObject(pdf::PDFObject::createDictionary(std::move(dictionary)));
    m_documents.push_back(std::make_unique<pdf::PDFDocument>(builder.build()));
    return pdf::PDFFont::createFont(m_documents.back()->getObjectByReference(reference), "F" + QByteArray::number(qulonglong(m_documents.size())), m_documents.back().get());
}

pdf::PDFObject StandardFontMetricsTest::createDifferences(std::vector<std::pair<int, const char*>> differences)
{
    pdf::PDFArrayBuilder array;
    for (const auto& item : differences)
    {
        array.appendItem(pdf::PDFObject::createInteger(item.first));
        array.appendItem(pdf::PDFObject::createName(item.second));
    }
    pdf::PDFDictionaryBuilder encoding;
    encoding.addEntry(pdf::PDFInplaceOrMemoryString("Type"), pdf::PDFObject::createName("Encoding"));
    encoding.addEntry(pdf::PDFInplaceOrMemoryString("BaseEncoding"), pdf::PDFObject::createName("WinAnsiEncoding"));
    encoding.addEntry(pdf::PDFInplaceOrMemoryString("Differences"), pdf::PDFObject::createArray(std::move(array)));
    return pdf::PDFObject::createDictionary(std::move(encoding));
}

void StandardFontMetricsTest::glyphWidthsByName()
{
    using Metrics = pdf::PDFStandardFontMetrics;
    using Type = pdf::StandardFontType;

    // Helvetica.afm: "C 32 ; WX 278 ; N space", "C 65 ; WX 667 ; N A", "C 87 ; WX 944 ; N W",
    // "C -1 ; WX 556 ; N Euro" (an unencoded glyph has its width too)
    QCOMPARE(Metrics::getGlyphWidth(Type::Helvetica, "space"), std::optional<pdf::PDFReal>(278.0));
    QCOMPARE(Metrics::getGlyphWidth(Type::Helvetica, "A"), std::optional<pdf::PDFReal>(667.0));
    QCOMPARE(Metrics::getGlyphWidth(Type::Helvetica, "W"), std::optional<pdf::PDFReal>(944.0));
    QCOMPARE(Metrics::getGlyphWidth(Type::Helvetica, "Euro"), std::optional<pdf::PDFReal>(556.0));

    // Times-Roman.afm: space 250, A 722; Symbol.afm: alpha 631; ZapfDingbats.afm: a1 974
    QCOMPARE(Metrics::getGlyphWidth(Type::TimesRoman, "space"), std::optional<pdf::PDFReal>(250.0));
    QCOMPARE(Metrics::getGlyphWidth(Type::TimesRoman, "A"), std::optional<pdf::PDFReal>(722.0));
    QCOMPARE(Metrics::getGlyphWidth(Type::Symbol, "alpha"), std::optional<pdf::PDFReal>(631.0));
    QCOMPARE(Metrics::getGlyphWidth(Type::ZapfDingbats, "a1"), std::optional<pdf::PDFReal>(974.0));

    // A name, which the file does not have, has no width; nor has the invalid font
    QVERIFY(!Metrics::getGlyphWidth(Type::Helvetica, "alpha").has_value());
    QVERIFY(!Metrics::getGlyphWidth(Type::Invalid, "A").has_value());
    QCOMPARE(Metrics::getGlyphCount(Type::Invalid), size_t(0));

    // Every glyph of the four Courier fonts is 600 wide: 315 glyphs each (the lines "C ..." of the files)
    for (const Type type : { Type::Courier, Type::CourierBold, Type::CourierOblique, Type::CourierBoldOblique })
    {
        QCOMPARE(Metrics::getGlyphCount(type), size_t(315));
        const QByteArray name = Metrics::getFontName(type);
        QFile file(QStringLiteral(":/afm/%1.afm").arg(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::ReadOnly));
        for (const auto& item : Metrics::parseWidths(file.readAll()))
        {
            QCOMPARE(Metrics::getGlyphWidth(type, item.first), std::optional<pdf::PDFReal>(600.0));
        }
    }

    QCOMPARE(Metrics::getGlyphCount(Type::Helvetica), size_t(315));
    QCOMPARE(Metrics::getGlyphCount(Type::Symbol), size_t(190));
    QCOMPARE(Metrics::getFontName(Type::TimesRomanBoldItalics), QByteArrayLiteral("Times-BoldItalic"));
}

void StandardFontMetricsTest::codeWidthsOfFonts()
{
    using Metrics = pdf::PDFStandardFontMetrics;

    // Helvetica without /Widths, WinAnsiEncoding: 32 -> space 0.278, 65 -> A 0.667, 128 -> Euro 0.556;
    // the code 1 has no character in WinAnsiEncoding (ISO 32000-2, Annex D.2; no glyph name): no width
    const pdf::PDFFontPointer helvetica = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                       { "BaseFont", pdf::PDFObject::createName("Helvetica") },
                                                       { "Encoding", pdf::PDFObject::createName("WinAnsiEncoding") } });
    QVERIFY(helvetica);
    QVERIFY(Metrics::isUsedFor(helvetica.data()));
    COMPARE_WIDTH(Metrics::getCodeWidth(helvetica.data(), 32), std::optional<pdf::PDFReal>(0.278));
    COMPARE_WIDTH(Metrics::getCodeWidth(helvetica.data(), 65), std::optional<pdf::PDFReal>(0.667));
    COMPARE_WIDTH(Metrics::getCodeWidth(helvetica.data(), 128), std::optional<pdf::PDFReal>(0.556));
    QVERIFY(!Metrics::getCodeWidth(helvetica.data(), 1).has_value());
    QVERIFY(!Metrics::getCodeWidth(helvetica.data(), 256).has_value());

    // /Differences: the name decides (65 -> W 0.944); a name, which the AFM file has not, has no width
    const pdf::PDFFontPointer differences = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                         { "BaseFont", pdf::PDFObject::createName("Helvetica") },
                                                         { "Encoding", createDifferences({ { 65, "W" }, { 66, "notAGlyph" } }) } });
    QVERIFY(differences);
    COMPARE_WIDTH(Metrics::getCodeWidth(differences.data(), 65), std::optional<pdf::PDFReal>(0.944));
    QVERIFY(!Metrics::getCodeWidth(differences.data(), 66).has_value());

    // A font with /Widths uses its dictionary, never the table
    const pdf::PDFFontPointer withWidths = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                        { "BaseFont", pdf::PDFObject::createName("Helvetica") },
                                                        { "Encoding", pdf::PDFObject::createName("WinAnsiEncoding") },
                                                        { "FirstChar", pdf::PDFObject::createInteger(65) },
                                                        { "LastChar", pdf::PDFObject::createInteger(65) },
                                                        { "Widths", pdf::PDFObject::createArray(pdf::PDFArrayBuilder({ pdf::PDFObject::createInteger(500) })) } });
    QVERIFY(withWidths);
    QVERIFY(!Metrics::isUsedFor(withWidths.data()));
    QVERIFY(!Metrics::getCodeWidth(withWidths.data(), 65).has_value());

    // An alternative name of a standard font (ArialMT is Helvetica for the reader): the table of Helvetica
    const pdf::PDFFontPointer arial = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                   { "BaseFont", pdf::PDFObject::createName("ArialMT") },
                                                   { "Encoding", pdf::PDFObject::createName("WinAnsiEncoding") } });
    QVERIFY(arial);
    COMPARE_WIDTH(Metrics::getCodeWidth(arial.data(), 65), std::optional<pdf::PDFReal>(0.667));

    // Only the subtype Type1 (zadani.md 12.4): a TrueType font of the same name does not use the table
    const pdf::PDFFontPointer trueType = createFont({ { "Subtype", pdf::PDFObject::createName("TrueType") },
                                                      { "BaseFont", pdf::PDFObject::createName("Helvetica") },
                                                      { "Encoding", pdf::PDFObject::createName("WinAnsiEncoding") } });
    QVERIFY(trueType);
    QVERIFY(!Metrics::isUsedFor(trueType.data()));

    // Courier: StandardEncoding by default, every code with a glyph is 600
    const pdf::PDFFontPointer courier = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                     { "BaseFont", pdf::PDFObject::createName("Courier") } });
    QVERIFY(courier);
    COMPARE_WIDTH(Metrics::getCodeWidth(courier.data(), 39), std::optional<pdf::PDFReal>(0.6));
    COMPARE_WIDTH(Metrics::getCodeWidth(courier.data(), 97), std::optional<pdf::PDFReal>(0.6));

    // Not a standard font name: no table
    const pdf::PDFFontPointer other = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                   { "BaseFont", pdf::PDFObject::createName("MyFont") },
                                                   { "Encoding", pdf::PDFObject::createName("WinAnsiEncoding") } });
    QVERIFY(other);
    QVERIFY(!Metrics::isUsedFor(other.data()));
}

void StandardFontMetricsTest::parserOfHandWrittenData()
{
    using Metrics = pdf::PDFStandardFontMetrics;

    // Lines outside of StartCharMetrics ... EndCharMetrics are not glyphs; the keys may come in any
    // order; W0X is a width; a line without N or without a width is no glyph; the first width of a name counts
    const QByteArray data = "StartFontMetrics 4.1\r\nC 1 ; WX 111 ; N before ;\r\nStartCharMetrics 5\r\n"
                            "C 32 ; WX 250 ; N space ; B 0 0 0 0 ;\r\n"
                            "N swapped ; C 33 ; WX 333 ;\n"
                            "C 34 ; W0X 444 ; N zero ;\r"
                            "C 35 ; N nowidth ;\r\n"
                            "C 36 ; WX 555 ;\r\n"
                            "C 37 ; WX 666 ; N space ;\r\n"
                            "EndCharMetrics\r\nC 38 ; WX 777 ; N after ;\r\n";
    const std::map<QByteArray, pdf::PDFReal> widths = Metrics::parseWidths(data);
    const std::map<QByteArray, pdf::PDFReal> expected = { { "space", 250.0 }, { "swapped", 333.0 }, { "zero", 444.0 } };
    QCOMPARE(widths, expected);

    // Too large an input gives nothing
    QVERIFY(Metrics::parseWidths(QByteArray(Metrics::MAXIMUM_DATA_SIZE + 1, ' ')).empty());
}

void StandardFontMetricsTest::threadsReadWithoutLock()
{
    // The data are read once and immutable: more threads read the same widths
    std::vector<std::optional<pdf::PDFReal>> results(8);
    std::vector<std::thread> threads;
    for (size_t i = 0; i < results.size(); ++i)
    {
        threads.emplace_back([&results, i]() { results[i] = pdf::PDFStandardFontMetrics::getGlyphWidth(pdf::StandardFontType::TimesRomanBold, "A"); });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }

    // Times-Bold.afm: "C 65 ; WX 722 ; N A"
    for (const std::optional<pdf::PDFReal>& result : results)
    {
        QCOMPARE(result, std::optional<pdf::PDFReal>(722.0));
    }
}

void StandardFontMetricsTest::codeWidthsByNamesOfTheEncoding()
{
    using Metrics = pdf::PDFStandardFontMetrics;

    // R9-11 (zadani.md 12.4: code -> the encoding of the font -> the glyph name -> the width). The glyph name of a
    // code without /Differences is its name in the base encoding (ISO 32000-2, Annex D.2, Table D.2), not the first
    // name of the Adobe Glyph List of its character (middot): the octal code 267 (0xB7) of WinAnsiEncoding and 264
    // (0xB4) of StandardEncoding are periodcentered - Helvetica.afm "C 180 ; WX 278 ; N periodcentered".
    const pdf::PDFFontPointer winAnsi = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                     { "BaseFont", pdf::PDFObject::createName("Helvetica") },
                                                     { "Encoding", pdf::PDFObject::createName("WinAnsiEncoding") } });
    QVERIFY(winAnsi);
    COMPARE_WIDTH(Metrics::getCodeWidth(winAnsi.data(), 0xB7), std::optional<pdf::PDFReal>(0.278));

    // The notes 5 and 6 of Table D.2: 240 (0xA0) of WinAnsiEncoding is the space ("C 32 ; WX 278 ; N space"), 255
    // (0xAD) the hyphen ("C 45 ; WX 333 ; N hyphen"), not nbspace and sfthyphen, which no AFM file has; 225 (0x95) is
    // the bullet ("C 183 ; WX 350 ; N bullet"), and so is the unused 201 (0x81) by note 3 ("all unused codes greater
    // than 40 map to the bullet character"; the glyph a reader shows for it)
    COMPARE_WIDTH(Metrics::getCodeWidth(winAnsi.data(), 0xA0), std::optional<pdf::PDFReal>(0.278));
    COMPARE_WIDTH(Metrics::getCodeWidth(winAnsi.data(), 0xAD), std::optional<pdf::PDFReal>(0.333));
    COMPARE_WIDTH(Metrics::getCodeWidth(winAnsi.data(), 0x95), std::optional<pdf::PDFReal>(0.35));
    COMPARE_WIDTH(Metrics::getCodeWidth(winAnsi.data(), 0x81), std::optional<pdf::PDFReal>(0.35));

    // StandardEncoding (the encoding of Helvetica without /Encoding): 264 (0xB4) periodcentered, 251 (0xA9)
    // quotesingle ("C 169 ; WX 191 ; N quotesingle")
    const pdf::PDFFontPointer standard = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                      { "BaseFont", pdf::PDFObject::createName("Helvetica") } });
    QVERIFY(standard);
    COMPARE_WIDTH(Metrics::getCodeWidth(standard.data(), 0xB4), std::optional<pdf::PDFReal>(0.278));
    COMPARE_WIDTH(Metrics::getCodeWidth(standard.data(), 0xA9), std::optional<pdf::PDFReal>(0.191));

    // MacRomanEncoding: 341 (0xE1) periodcentered, 312 (0xCA) the space of note 6; Times-Roman.afm "C 180 ; WX 250 ;
    // N periodcentered", "C 32 ; WX 250 ; N space"
    const pdf::PDFFontPointer macRoman = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                      { "BaseFont", pdf::PDFObject::createName("Times-Roman") },
                                                      { "Encoding", pdf::PDFObject::createName("MacRomanEncoding") } });
    QVERIFY(macRoman);
    COMPARE_WIDTH(Metrics::getCodeWidth(macRoman.data(), 0xE1), std::optional<pdf::PDFReal>(0.25));
    COMPARE_WIDTH(Metrics::getCodeWidth(macRoman.data(), 0xCA), std::optional<pdf::PDFReal>(0.25));

    // A name of /Differences decides for its code (/middot is no glyph of Helvetica.afm: no width); the other codes
    // keep the names of the base encoding WinAnsiEncoding (0xB7 periodcentered), also when /Differences is there
    const pdf::PDFFontPointer differences = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                         { "BaseFont", pdf::PDFObject::createName("Helvetica") },
                                                         { "Encoding", createDifferences({ { 0xB4, "middot" }, { 65, "W" } }) } });
    QVERIFY(differences);
    QVERIFY(!Metrics::getCodeWidth(differences.data(), 0xB4).has_value());
    COMPARE_WIDTH(Metrics::getCodeWidth(differences.data(), 65), std::optional<pdf::PDFReal>(0.944));
    COMPARE_WIDTH(Metrics::getCodeWidth(differences.data(), 0xB7), std::optional<pdf::PDFReal>(0.278));

    // The table itself (Table D.2, codes octal): periodcentered at STD 264, MAC 341, WIN 267; quotesingle at STD 251,
    // MAC and WIN 047; the duplicates of the notes 5 and 6; nothing for an unused code and for another encoding
    using Encoding = pdf::PDFEncoding::Encoding;
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::Standard, 0264)), QByteArrayLiteral("periodcentered"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::MacRoman, 0341)), QByteArrayLiteral("periodcentered"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::WinAnsi, 0267)), QByteArrayLiteral("periodcentered"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::Standard, 0251)), QByteArrayLiteral("quotesingle"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::WinAnsi, 047)), QByteArrayLiteral("quotesingle"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::WinAnsi, 0240)), QByteArrayLiteral("space"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::WinAnsi, 0255)), QByteArrayLiteral("hyphen"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::MacRoman, 0312)), QByteArrayLiteral("space"));
    QCOMPARE(QByteArray(pdf::PDFEncoding::getLatinGlyphName(Encoding::MacRoman, 0377)), QByteArrayLiteral("caron"));
    QVERIFY(!pdf::PDFEncoding::getLatinGlyphName(Encoding::WinAnsi, 0201));
    QVERIFY(!pdf::PDFEncoding::getLatinGlyphName(Encoding::Standard, 0240));
    QVERIFY(!pdf::PDFEncoding::getLatinGlyphName(Encoding::Symbol, 0101));
    QVERIFY(!pdf::PDFEncoding::getLatinGlyphName(Encoding::Custom, 0101));
}

void StandardFontMetricsTest::everyCodeOfTheLatinEncodingsHasWidth()
{
    using Metrics = pdf::PDFStandardFontMetrics;

    // Every code, which Table D.2 of ISO 32000-2, Annex D.2 assigns in StandardEncoding, MacRomanEncoding and
    // WinAnsiEncoding, has a width in Helvetica.afm, Times-Roman.afm and Courier.afm (each of them has all the 229
    // names of the Latin character set; no exception). The assigned codes, by hand from the table (octal):
    //  - StandardEncoding: 040 - 176 and 241 - 257, 261 - 264, 266 - 275, 277, 301 - 310, 312, 313, 315 - 320, 341,
    //    343, 350 - 353, 361, 365, 370 - 373 (149 codes);
    //  - MacRomanEncoding: 040 - 377 but 177, 255, 260, 262, 263, 266 - 272, 275, 303, 305, 306, 327, 360 (312 is
    //    the space of note 6; 208 codes);
    //  - WinAnsiEncoding: 040 - 377 but 177, 201, 215, 217, 220, 235 (240 and 255 by the notes 5 and 6; 218 codes).
    std::vector<int> standardCodes;
    for (int code = 040; code <= 0176; ++code)
    {
        standardCodes.push_back(code);
    }
    for (const auto& range : { std::make_pair(0241, 0257), std::make_pair(0261, 0264), std::make_pair(0266, 0275), std::make_pair(0277, 0277),
                               std::make_pair(0301, 0310), std::make_pair(0312, 0313), std::make_pair(0315, 0320), std::make_pair(0341, 0341),
                               std::make_pair(0343, 0343), std::make_pair(0350, 0353), std::make_pair(0361, 0361), std::make_pair(0365, 0365),
                               std::make_pair(0370, 0373) })
    {
        for (int code = range.first; code <= range.second; ++code)
        {
            standardCodes.push_back(code);
        }
    }

    const std::vector<int> macRomanUnused = { 0177, 0255, 0260, 0262, 0263, 0266, 0267, 0270, 0271, 0272, 0275, 0303, 0305, 0306, 0327, 0360 };
    const std::vector<int> winAnsiUnused = { 0177, 0201, 0215, 0217, 0220, 0235 };
    std::vector<int> macRomanCodes;
    std::vector<int> winAnsiCodes;
    for (int code = 040; code <= 0377; ++code)
    {
        if (std::find(macRomanUnused.cbegin(), macRomanUnused.cend(), code) == macRomanUnused.cend())
        {
            macRomanCodes.push_back(code);
        }
        if (std::find(winAnsiUnused.cbegin(), winAnsiUnused.cend(), code) == winAnsiUnused.cend())
        {
            winAnsiCodes.push_back(code);
        }
    }
    QCOMPARE(standardCodes.size(), size_t(149));
    QCOMPARE(macRomanCodes.size(), size_t(208));
    QCOMPARE(winAnsiCodes.size(), size_t(218));

    for (const char* fontName : { "Helvetica", "Times-Roman", "Courier" })
    {
        for (const auto& [encodingName, codes] : { std::make_pair("StandardEncoding", standardCodes),
                                                   std::make_pair("MacRomanEncoding", macRomanCodes),
                                                   std::make_pair("WinAnsiEncoding", winAnsiCodes) })
        {
            const pdf::PDFFontPointer font = createFont({ { "Subtype", pdf::PDFObject::createName("Type1") },
                                                          { "BaseFont", pdf::PDFObject::createName(fontName) },
                                                          { "Encoding", pdf::PDFObject::createName(encodingName) } });
            QVERIFY(font);
            QVERIFY(Metrics::isUsedFor(font.data()));
            for (const int code : codes)
            {
                QVERIFY2(Metrics::getCodeWidth(font.data(), unsigned(code)).has_value(), qPrintable(QStringLiteral("%1 %2 %3").arg(QString::fromLatin1(fontName), QString::fromLatin1(encodingName)).arg(code, 0, 8)));
            }

            // A code below 040 is assigned by no encoding of the table: no width
            QVERIFY(!Metrics::getCodeWidth(font.data(), 037).has_value());
        }
    }
}

QTEST_MAIN(StandardFontMetricsTest)

#include "tst_standardfontmetricstest.moc"
