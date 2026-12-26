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

// The color spaces of a document (PDFDocumentColorSpaceList) and the section Color spaces of Document Report
// (owner 2026-12-24): what is a use, one row for one content, the descriptions, the limits. Every document is
// written here byte by byte, the expected values come from ISO 32000-2 (8.6, 11.6.6, 14.11.5), never from a run.

#include "pdfcms.h"
#include "pdfdocumentcolorspacelist.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentreport.h"
#include "pdfoperationcontrol.h"

#include <QColorSpace>
#include <QJsonArray>
#include <QtTest>

#include <atomic>

using namespace pdf;

/// Documents made of their objects
class DocumentColorSpacesTestHelper
{
public:
    DocumentColorSpacesTestHelper() = delete;

    using Kind = PDFDocumentColorSpaceKind;
    using Space = PDFDocumentColorSpace;

    /// A page of a document: its content and the entries of its dictionary
    struct Page
    {
        QByteArray content;
        QByteArray resources;
        QByteArray entries;
        QByteArray contents;    ///< The value of /Contents in place of the content (more streams)
    };

    static QByteArray stream(const QByteArray& entries, const QByteArray& data)
    {
        return "<< " + entries + " /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream";
    }

    /// The number of the first object of \p objects of createDocument
    static int firstObject(size_t pageCount) { return int(3 + 2 * pageCount); }

    /// A document of the pages (the object 3 + 2 i is a page, the next one its content), then the objects
    static PDFDocument createDocument(const std::vector<Page>& pages, const std::vector<QByteArray>& objects = std::vector<QByteArray>(), const QByteArray& catalogEntries = QByteArray())
    {
        std::vector<QByteArray> all;
        QByteArray kids;
        for (size_t i = 0; i < pages.size(); ++i)
        {
            kids += QByteArray::number(qint64(3 + 2 * i)) + " 0 R ";
        }
        all.push_back("<< /Type /Catalog /Pages 2 0 R " + catalogEntries + " >>");
        all.push_back("<< /Type /Pages /Kids [ " + kids + "] /Count " + QByteArray::number(qint64(pages.size())) + " >>");
        for (size_t i = 0; i < pages.size(); ++i)
        {
            const QByteArray contents = pages[i].contents.isEmpty() ? QByteArray::number(qint64(4 + 2 * i)) + " 0 R" : pages[i].contents;
            all.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents " + contents + " /Resources << " + pages[i].resources + " >> " + pages[i].entries + " >>");
            all.push_back(stream(QByteArray(), pages[i].content));
        }
        all.insert(all.end(), objects.cbegin(), objects.cend());

        QByteArray data("%PDF-1.7\n");
        std::vector<qint64> offsets;
        for (size_t i = 0; i < all.size(); ++i)
        {
            offsets.push_back(data.size());
            data += QByteArray::number(qint64(i + 1)) + " 0 obj\n" + all[i] + "\nendobj\n";
        }
        const qint64 xref = data.size();
        data += "xref\n0 " + QByteArray::number(qint64(all.size() + 1)) + "\n0000000000 65535 f \n";
        for (const qint64 offset : offsets)
        {
            data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
        }
        data += "trailer\n<< /Size " + QByteArray::number(qint64(all.size() + 1)) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";

        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
        PDFDocument document = reader.readFromBuffer(data);
        return reader.getReadingResult() == PDFDocumentReader::Result::OK ? document : PDFDocument();
    }

    static PDFDocumentColorSpaceList read(const PDFDocument& document) { return PDFDocumentColorSpaceList::read(&document, nullptr); }

    /// The spaces of the kind
    static std::vector<Space> find(const PDFDocumentColorSpaceList& list, Kind kind)
    {
        std::vector<Space> result;
        for (const Space& space : list.spaces)
        {
            if (space.kind == kind)
            {
                result.push_back(space);
            }
        }
        return result;
    }

    /// "kind:pages:uses" of every space ("0:0,2:2" = DeviceGray on the pages 0 and 2, the use 2)
    static QStringList describe(const PDFDocumentColorSpaceList& list)
    {
        QStringList result;
        for (const Space& space : list.spaces)
        {
            QStringList pages;
            for (const PDFInteger pageIndex : space.pageIndices)
            {
                pages << QString::number(pageIndex);
            }
            result << QStringLiteral("%1:%2:%3").arg(int(space.kind)).arg(pages.join(QLatin1Char(','))).arg(space.uses);
        }
        return result;
    }

    static QString row(Kind kind, const QString& pages, quint32 uses) { return QStringLiteral("%1:%2:%3").arg(int(kind)).arg(pages).arg(uses); }

    /// An exponential function from white to the CMYK color (7.10.3): a tint transform
    static QByteArray tint(const QByteArray& color) { return "<< /FunctionType 2 /Domain [0 1] /C0 [0 0 0 0] /C1 [" + color + "] /N 1 >>"; }

    /// A stream of an ICC profile
    static QByteArray profile(const QColorSpace& colorSpace, int components = 3) { return stream("/N " + QByteArray::number(components), colorSpace.iccProfile()); }

    static const QByteArray PAINT;
};

const QByteArray DocumentColorSpacesTestHelper::PAINT = " 10 10 50 50 re f ";

/// Stops after a number of the questions
class DocumentColorSpacesTestControl : public PDFOperationControl
{
public:
    explicit DocumentColorSpacesTestControl(int allowedChecks) : m_allowedChecks(allowedChecks) { }

    virtual bool isOperationCanceled() const override { return ++m_checks > m_allowedChecks; }

private:
    int m_allowedChecks;
    mutable std::atomic<int> m_checks = 0;
};

class DocumentColorSpacesTest : public QObject
{
    Q_OBJECT

private slots:
    void deviceOperators_data();
    void deviceOperators();
    void profileInfo();
    void descriptions();
    void oneRowForOneContent();
    void inheritedColorAndCycle();
    void uses();
    void inlineImages();
    void patternsGlyphsAppearances();
    void defaultSpacesAndOutputIntents();
    void unreadableContent();
    void damagedContent_data();
    void damagedContent();
    void contentOfMoreStreams();
    void colorsOfType3Texts();
    void shapesHaveNoColor();
    void hostileDocument();
    void sharedResourcesAreBounded();
    void cancellation();
    void emptyDocument();
    void reportSection();
};

void DocumentColorSpacesTest::deviceOperators_data()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // 8.6.8, Table 73: g, rg, k set the color space and the color; 8.4.2, Table 51: the initial color is black of
    // DeviceGray; 9.3.6, Table 104: the rendering mode 3 paints nothing
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QStringList>("expected");
    const quint32 content = PDFDocumentColorSpace::UseContent;
    QTest::newRow("rg") << QByteArray("1 0 0 rg" + H::PAINT) << QStringList{ H::row(K::DeviceRGB, "0", content) };
    QTest::newRow("k") << QByteArray("0 1 0 0 k" + H::PAINT) << QStringList{ H::row(K::DeviceCMYK, "0", content) };
    QTest::newRow("G") << QByteArray("0.5 G 0 0 m 9 9 l S") << QStringList{ H::row(K::DeviceGray, "0", content) };
    QTest::newRow("fill and stroke") << QByteArray("1 0 0 rg 0 0 0 1 K 0 0 9 9 re B") << QStringList{ H::row(K::DeviceRGB, "0", content), H::row(K::DeviceCMYK, "0", content) };
    QTest::newRow("initial color") << H::PAINT << QStringList{ H::row(K::DeviceGray, "0", content) };
    QTest::newRow("set but not used") << QByteArray("1 0 0 RG 0 1 0 0 k" + H::PAINT) << QStringList{ H::row(K::DeviceCMYK, "0", content) };
    QTest::newRow("restored") << QByteArray("0 1 0 0 k q 1 0 0 rg Q" + H::PAINT) << QStringList{ H::row(K::DeviceCMYK, "0", content) };
    QTest::newRow("restored twice") << QByteArray("0 1 0 0 k q 1 0 0 rg q 0 g Q Q" + H::PAINT) << QStringList{ H::row(K::DeviceCMYK, "0", content) };
    QTest::newRow("cs of a device space") << QByteArray("/DeviceRGB cs 1 0 0 sc" + H::PAINT) << QStringList{ H::row(K::DeviceRGB, "0", content) };
    QTest::newRow("invisible text") << QByteArray("BT /F1 12 Tf 3 Tr (x) Tj ET") << QStringList();
    QTest::newRow("stroked text") << QByteArray("1 0 0 rg 0 0 0 1 K BT /F1 12 Tf 1 Tr (x) Tj ET") << QStringList{ H::row(K::DeviceCMYK, "0", content) };
    QTest::newRow("only a clip") << QByteArray("1 0 0 rg 0 0 9 9 re W n") << QStringList();
    QTest::newRow("a name of a string") << QByteArray("(1 0 0 rg f) pop") << QStringList();
}

void DocumentColorSpacesTest::deviceOperators()
{
    using H = DocumentColorSpacesTestHelper;
    QFETCH(QByteArray, content);
    QFETCH(QStringList, expected);
    const PDFDocument document = H::createDocument({ { content, QByteArray(), QByteArray() } });
    const PDFDocumentColorSpaceList list = H::read(document);
    QCOMPARE(H::describe(list), expected);
    QVERIFY(!list.isLimitReached);
    QCOMPARE(PDFDocumentColorSpaceList::hasColorSpace(&document, nullptr), !expected.isEmpty());
}

void DocumentColorSpacesTest::profileInfo()
{
    // ISO 15076-1: the header and the description; sRGB is decided by the primaries and the curves
    // (IEC 61966-2-1), Adobe RGB (1998) has another green, a pure gamma 2.2 of the same primaries another curve
    const PDFICCProfileInfo srgb = PDFCMSManager::getICCProfileInfo(QColorSpace(QColorSpace::SRgb).iccProfile());
    QVERIFY(srgb.isValid);
    QVERIFY(srgb.isSRGB);
    QCOMPARE(srgb.colorModel, QStringLiteral("RGB"));
    QCOMPARE(srgb.componentCount, 3);
    QVERIFY(!srgb.description.isEmpty());
    QVERIFY2(srgb.version.toDouble() >= 2.0 && srgb.version.toDouble() < 5.0, qPrintable(srgb.version));

    QVERIFY(!PDFCMSManager::getICCProfileInfo(QColorSpace(QColorSpace::AdobeRgb).iccProfile()).isSRGB);
    QColorSpace gamma(QColorSpace::Primaries::SRgb, 2.2f);
    gamma.setDescription(QStringLiteral("Not sRGB at all"));
    const PDFICCProfileInfo gammaInfo = PDFCMSManager::getICCProfileInfo(gamma.iccProfile());
    QVERIFY(gammaInfo.isValid);
    QVERIFY(!gammaInfo.isSRGB);
    QCOMPARE(gammaInfo.description, QStringLiteral("Not sRGB at all"));

    QVERIFY(!PDFCMSManager::getICCProfileInfo(QByteArray()).isValid);
    QVERIFY(!PDFCMSManager::getICCProfileInfo(QByteArray(200, 'x')).isValid);
}

void DocumentColorSpacesTest::descriptions()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // One page paints with each space of 8.6.5 and 8.6.6
    const int profile = H::firstObject(1);
    const QByteArray spaces = "/Icc [/ICCBased " + QByteArray::number(profile) + " 0 R] "
                              "/Cal [/CalRGB << /WhitePoint [0.9505 1 1.089] >>] "
                              "/Gray [/CalGray << /WhitePoint [0.9642 1 0.8249] /Gamma 2.2 >>] "
                              "/Lab [/Lab << /WhitePoint [0.9642 1 0.8249] /Range [-100 100 -100 100] >>] "
                              "/Idx [/Indexed /DeviceRGB 2 <FF000000FF000000FF>] "
                              "/Spot [/Separation /Gold /DeviceCMYK " + H::tint("0 0 1 0") + "] "
                              "/Two [/DeviceN [/Gold /None] /DeviceCMYK " + QByteArray::number(profile + 1) + " 0 R] "
                              "/NCh [/DeviceN [/Gold /Varnish] /DeviceCMYK " + QByteArray::number(profile + 1) + " 0 R << /Subtype /NChannel >>] "
                              "/Bad [/Nonsense 1 2]";
    QByteArray content;
    for (const char* name : { "Icc", "Cal", "Gray", "Lab", "Idx", "Spot", "Two", "NCh", "Bad" })
    {
        content += QByteArray("/") + name + " cs" + H::PAINT;
    }

    // The first colorant is the yellow, the second the black of CMYK (7.10.5: x y -> 0 0 x y)
    const QByteArray function = H::stream("/FunctionType 4 /Domain [0 1 0 1] /Range [0 1 0 1 0 1 0 1]", "{ 0 0 4 2 roll }");
    const PDFDocument document = H::createDocument({ { content, "/ColorSpace << " + spaces + " >>", QByteArray() } }, { H::profile(QColorSpace(QColorSpace::SRgb)), function });
    const PDFDocumentColorSpaceList list = H::read(document);

    const std::vector<PDFDocumentColorSpace> icc = H::find(list, K::IccBased);
    QCOMPARE(icc.size(), size_t(1));
    QCOMPARE(icc[0].componentCount, 3);
    QVERIFY(icc[0].profile && icc[0].profile->isSRGB);
    QCOMPARE(icc[0].uses, quint32(PDFDocumentColorSpace::UseContent));

    // The white points as written (Table 63, 64, 65)
    for (const auto& [kind, x, z, components] : { std::tuple(K::CalRGB, 0.9505, 1.089, 3), std::tuple(K::CalGray, 0.9642, 0.8249, 1), std::tuple(K::Lab, 0.9642, 0.8249, 3) })
    {
        const std::vector<PDFDocumentColorSpace> found = H::find(list, kind);
        QCOMPARE(found.size(), size_t(1));
        QVERIFY(found[0].whitePoint);
        QVERIFY(qAbs((*found[0].whitePoint)[0] - x) < 1e-5 && qAbs((*found[0].whitePoint)[1] - 1.0) < 1e-5 && qAbs((*found[0].whitePoint)[2] - z) < 1e-5);
        QCOMPARE(found[0].componentCount, components);
    }

    // 8.6.6.3: hival 2 = three colors of the base
    const std::vector<PDFDocumentColorSpace> indexed = H::find(list, K::Indexed);
    QCOMPARE(indexed.size(), size_t(1));
    QCOMPARE(indexed[0].colorCount, 3);
    QCOMPARE(indexed[0].componentCount, 1);
    QVERIFY(indexed[0].base && indexed[0].base->kind == K::DeviceRGB);

    // 8.6.6.4: the full tint of Gold is 100 % yellow of the alternate space - a yellow in RGB
    const std::vector<PDFDocumentColorSpace> spot = H::find(list, K::Separation);
    QCOMPARE(spot.size(), size_t(1));
    QCOMPARE(spot[0].colorants.size(), size_t(1));
    QCOMPARE(spot[0].colorants[0].name, QStringLiteral("Gold"));
    const QColor gold = spot[0].colorants[0].color;
    QVERIFY(gold.isValid());
    QVERIFY2(gold.red() > 200 && gold.green() > 180 && gold.blue() < 100, qPrintable(gold.name()));
    QVERIFY(spot[0].base && spot[0].base->kind == K::DeviceCMYK);

    // 8.6.6.5: the colorants of DeviceN, each with its own color at the full tint; None marks nothing
    const std::vector<PDFDocumentColorSpace> deviceN = H::find(list, K::DeviceN);
    QCOMPARE(deviceN.size(), size_t(1));
    QCOMPARE(deviceN[0].componentCount, 2);
    QCOMPARE(deviceN[0].colorants[0].color, gold);
    QCOMPARE(deviceN[0].colorants[1].name, QStringLiteral("None"));
    QVERIFY(!deviceN[0].colorants[1].color.isValid());
    const std::vector<PDFDocumentColorSpace> nChannel = H::find(list, K::NChannel);
    QCOMPARE(nChannel.size(), size_t(1));
    QCOMPARE(nChannel[0].colorants[1].name, QStringLiteral("Varnish"));
    QVERIFY2(nChannel[0].colorants[1].color.lightness() < 80, qPrintable(nChannel[0].colorants[1].color.name()));

    // A damaged space is a row, too; the DeviceRGB of the base is a part of its space, no row
    QCOMPARE(H::find(list, K::Unknown).size(), size_t(1));
    QVERIFY(H::find(list, K::DeviceRGB).empty());
    QVERIFY(H::find(list, K::DeviceCMYK).empty());
}

void DocumentColorSpacesTest::oneRowForOneContent()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // The same profile as another object with another filter, the same separation as a direct array: one row
    // with both pages. The same name with another tint transform is another space (8.6.6.4).
    const int first = H::firstObject(3);
    const QByteArray icc = QColorSpace(QColorSpace::SRgb).iccProfile();
    const std::vector<QByteArray> objects = { H::stream("/N 3", icc), H::stream("/N 3 /Filter /ASCIIHexDecode", icc.toHex() + ">"), "[/Separation /Gold /DeviceCMYK " + QByteArray::number(first + 3) + " 0 R]",
                                              H::tint("0 0 1 0") };
    const QByteArray a = "/ColorSpace << /A [/ICCBased " + QByteArray::number(first) + " 0 R] /B " + QByteArray::number(first + 2) + " 0 R >>";
    const QByteArray b = "/ColorSpace << /A [/ICCBased " + QByteArray::number(first + 1) + " 0 R] /B [/Separation /Gold /DeviceCMYK " + H::tint("0 0 1 0") + "] >>";
    const QByteArray c = "/ColorSpace << /B [/Separation /Gold /DeviceCMYK " + H::tint("0 1 0 0") + "] >>";
    const QByteArray content = "/A cs" + H::PAINT + "/B cs" + H::PAINT;
    const PDFDocument document = H::createDocument({ { content, a, QByteArray() }, { content, b, QByteArray() }, { "/B cs" + H::PAINT, c, QByteArray() } }, objects);
    const PDFDocumentColorSpaceList list = H::read(document);

    const quint32 use = PDFDocumentColorSpace::UseContent;
    QCOMPARE(H::describe(list), QStringList({ H::row(K::IccBased, "0,1", use), H::row(K::Separation, "0,1", use), H::row(K::Separation, "2", use) }));
    const std::vector<PDFDocumentColorSpace> gold = H::find(list, K::Separation);
    QVERIFY(gold[0].colorants[0].color != gold[1].colorants[0].color);
}

void DocumentColorSpacesTest::inheritedColorAndCycle()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // 8.10.1: a form begins with the graphics state of the time of Do. Fm1 fills with the color of its caller and
    // draws Fm2, which draws Fm1 again (a cycle); Fm2 is drawn by the page 2 directly, too (a node of two paths)
    const int first = H::firstObject(4);
    const QByteArray resources = "/Resources << /XObject << /Fm1 " + QByteArray::number(first) + " 0 R /Fm2 " + QByteArray::number(first + 1) + " 0 R >> >>";
    const std::vector<QByteArray> objects = { H::stream("/Type /XObject /Subtype /Form /BBox [0 0 99 99] " + resources, H::PAINT + "/Fm2 Do"),
                                              H::stream("/Type /XObject /Subtype /Form /BBox [0 0 99 99] " + resources, "0 1 0 0 K 0 0 m 9 9 l S /Fm1 Do") };
    const QByteArray pageResources = "/XObject << /Fm1 " + QByteArray::number(first) + " 0 R /Fm2 " + QByteArray::number(first + 1) + " 0 R >>";
    const PDFDocument document = H::createDocument({ { "1 0 0 rg /Fm1 Do", pageResources, QByteArray() },
                                                     { "/Fm1 Do", pageResources, QByteArray() },
                                                     { "1 0 0 rg q 0 1 0 rg /Fm2 Do Q", pageResources, QByteArray() },
                                                     { "1 0 0 rg 0 0 5 5 re W n", pageResources, QByteArray() } }, objects);
    const PDFDocumentColorSpaceList list = H::read(document);

    // The page 1 (index 0) and 3 paint red and green by their forms, the page 2 the initial black; the stroke of Fm2 is
    // on all of them; the last page has the forms in its resources, but draws nothing
    const quint32 use = PDFDocumentColorSpace::UseContent;
    QCOMPARE(H::describe(list), QStringList({ H::row(K::DeviceGray, "1", use), H::row(K::DeviceRGB, "0,2", use), H::row(K::DeviceCMYK, "0,1,2", use) }));
    QVERIFY(!list.isLimitReached);
}

void DocumentColorSpacesTest::uses()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;
    using S = PDFDocumentColorSpace;

    // All pages have the same resources; each space belongs to the page, whose content draws it
    const int first = H::firstObject(5);
    auto reference = [first](int index) { return QByteArray::number(first + index) + " 0 R"; };
    const QByteArray image = "/Type /XObject /Subtype /Image /Width 1 /Height 1 /BitsPerComponent 8 ";
    // A JP2 file (ISO 15444-1, I.5.3): ihdr with 3 components, colr with the enumerated space 16 (sRGB)
    const QByteArray jpeg2000 = QByteArray::fromHex("0000000C6A5020200D0A870A" "0000002D6A703268" "0000001669686472" "0000000100000001" "0003" "07070000" "0000000F636F6C72" "010000" "00000010");
    const std::vector<QByteArray> objects = { H::stream(image + "/ColorSpace /DeviceRGB /SMask " + reference(1), "abc"),
                                              H::stream(image + "/ColorSpace /DeviceGray", "a"),
                                              H::stream("/Type /XObject /Subtype /Image /Width 1 /Height 1 /ImageMask true", "a"),
                                              "<< /ShadingType 2 /ColorSpace [/Separation /Gold /DeviceCMYK " + H::tint("0 0 1 0") + "] /Coords [0 0 9 9] /Function " + H::tint("1") + " >>",
                                              H::stream("/Type /XObject /Subtype /Form /BBox [0 0 9 9] /Group << /S /Transparency /CS /DeviceCMYK >>", "0 g" + H::PAINT),
                                              H::stream("/Type /XObject /Subtype /Image /Width 1 /Height 1 /Filter /JPXDecode", jpeg2000) };
    const QByteArray resources = "/XObject << /Im " + reference(0) + " /Mask " + reference(2) + " /Fm " + reference(4) + " /Jpx " + reference(5) + " >> /Shading << /Sh " + reference(3) +
                                 " >> /ColorSpace << /Unused [/Lab << /WhitePoint [0.9642 1 0.8249] >>] >>";
    std::vector<H::Page> pages;
    for (const char* content : { "/Im Do", "1 0 0 rg /Mask Do", "/Sh sh", "/Fm Do", "/Jpx Do" })
    {
        pages.push_back({ content, resources, QByteArray() });
    }
    const PDFDocument document = H::createDocument(pages, objects);
    const PDFDocumentColorSpaceList list = H::read(document);

    // The soft mask of the image is no color (11.6.5.3); the stencil mask is painted by the current color (8.9.6.2)
    QCOMPARE(H::describe(list), QStringList({ H::row(K::DeviceGray, "3", S::UseContent), H::row(K::DeviceRGB, "0,1", S::UseImage | S::UseContent), H::row(K::DeviceCMYK, "3", S::UseTransparencyGroup),
                                              H::row(K::Lab, "0,1,2,3,4", S::UseResourceOnly), H::row(K::Separation, "2", S::UseShading), H::row(K::Jpeg2000, "4", S::UseImage) }));
    const std::vector<S> jpx = H::find(list, K::Jpeg2000);
    QCOMPARE(jpx[0].componentCount, 3);
    QCOMPARE(jpx[0].model, QStringLiteral("sRGB"));
}

void DocumentColorSpacesTest::inlineImages()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // 8.9.7, Table 91, 92: the abbreviations; the data of an image are no operators ("EI 1 0 0 rg f " is 14
    // bytes of a gray picture), the content goes on behind EI
    const QByteArray gray = "BI /W 14 /H 1 /BPC 8 /CS /G ID EI 1 0 0 rg f  EI ";
    const QByteArray indexed = "BI /W 1 /H 1 /BPC 8 /CS [/I /RGB 1 <FF000000FF00>] ID a EI ";
    const QByteArray named = "BI /W 1 /H 1 /BPC 8 /CS /Named ID abcd EI ";
    const QByteArray mask = "0 1 0 0 k BI /W 8 /H 1 /IM true ID a EI ";
    const PDFDocument document = H::createDocument({ { gray, QByteArray(), QByteArray() }, { indexed + "1 0 0 rg" + H::PAINT, QByteArray(), QByteArray() },
                                                     { named, "/ColorSpace << /Named [/ICCBased 11 0 R] >>", QByteArray() }, { mask, QByteArray(), QByteArray() } }, { H::profile(QColorSpace(QColorSpace::SRgb)) });
    const PDFDocumentColorSpaceList list = H::read(document);
    const quint32 image = PDFDocumentColorSpace::UseImage;
    const quint32 content = PDFDocumentColorSpace::UseContent;
    QCOMPARE(H::describe(list), QStringList({ H::row(K::DeviceGray, "0", image), H::row(K::DeviceRGB, "1", content), H::row(K::DeviceCMYK, "3", content), H::row(K::IccBased, "2", image),
                                              H::row(K::Indexed, "1", image) }));
    QCOMPARE(H::find(list, K::Indexed)[0].colorCount, 2);
}

void DocumentColorSpacesTest::patternsGlyphsAppearances()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // Page 1: a colored tiling pattern (its own colors, 8.7.3.2); page 2: an uncolored one with the color of the
    // underlying space (8.7.3.3: its color operators are ignored); page 3: a Type 3 glyph of d1 (9.6.4, Table 111:
    // the same), painted by the color of the text; page 4: an annotation with an appearance stream
    const int first = H::firstObject(4);
    auto reference = [first](int index) { return QByteArray::number(first + index) + " 0 R"; };
    const QByteArray cell = " /BBox [0 0 9 9] /XStep 9 /YStep 9 /TilingType 1 /Resources << >>";
    const std::vector<QByteArray> objects = { H::stream("/Type /Pattern /PatternType 1 /PaintType 1" + cell, "0 1 0 0 k" + H::PAINT),
                                              H::stream("/Type /Pattern /PatternType 1 /PaintType 2" + cell, "0 g" + H::PAINT),
                                              "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 9 9] /FontMatrix [0.001 0 0 0.001 0 0] /CharProcs << /a " + reference(3) +
                                                  " >> /Encoding << /Differences [97 /a] >> /FirstChar 97 /LastChar 97 /Widths [9] >>",
                                              H::stream(QByteArray(), "9 0 0 0 9 9 d1 0 g" + H::PAINT),
                                              "<< /Type /Annot /Subtype /Square /Rect [0 0 9 9] /AP << /N " + reference(5) + " >> >>",
                                              H::stream("/Type /XObject /Subtype /Form /BBox [0 0 9 9]", "0 0 1 RG 0 0 m 9 9 l S") };
    const PDFDocument document = H::createDocument({ { "/Pattern cs /P1 scn" + H::PAINT, "/Pattern << /P1 " + reference(0) + " >>", QByteArray() },
                                                     { "/U cs 1 0 0 /P2 scn" + H::PAINT, "/Pattern << /P2 " + reference(1) + " >> /ColorSpace << /U [/Pattern /DeviceRGB] >>", QByteArray() },
                                                     { "1 0 0 rg BT /T3 9 Tf (a) Tj ET", "/Font << /T3 " + reference(2) + " >>", QByteArray() },
                                                     { QByteArray(), QByteArray(), "/Annots [" + reference(4) + "]" } }, objects);
    const PDFDocumentColorSpaceList list = H::read(document);
    const quint32 content = PDFDocumentColorSpace::UseContent;
    QCOMPARE(H::describe(list), QStringList({ H::row(K::DeviceRGB, "2,3", content), H::row(K::DeviceCMYK, "0", content), H::row(K::Pattern, "0", content), H::row(K::Pattern, "1", content) }));
    const std::vector<PDFDocumentColorSpace> patterns = H::find(list, K::Pattern);
    QVERIFY(!patterns[0].base);
    QVERIFY(patterns[1].base && patterns[1].base->kind == K::DeviceRGB);
}

void DocumentColorSpacesTest::defaultSpacesAndOutputIntents()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;
    using S = PDFDocumentColorSpace;

    // 8.6.5.6: DefaultRGB stands for DeviceRGB of the page - both are named; 14.11.5: the output intent has the
    // same profile, a second one only the name of a printing condition (PDF/X, Table 401)
    const int profile = H::firstObject(1);
    const QByteArray reference = QByteArray::number(profile) + " 0 R";
    const QByteArray intents = "/OutputIntents [ << /Type /OutputIntent /S /GTS_PDFA1 /OutputConditionIdentifier (sRGB) /DestOutputProfile " + reference +
                               " >> << /Type /OutputIntent /S /GTS_PDFX /OutputConditionIdentifier (FOGRA39) >> ]";
    const PDFDocument document = H::createDocument({ { "1 0 0 rg" + H::PAINT, "/ColorSpace << /DefaultRGB [/ICCBased " + reference + "] >>", QByteArray() } }, { H::profile(QColorSpace(QColorSpace::SRgb)) }, intents);
    const PDFDocumentColorSpaceList list = H::read(document);
    QCOMPARE(H::describe(list), QStringList({ H::row(K::DeviceRGB, "0", S::UseContent), H::row(K::IccBased, "0", S::UseDefaultRGB | S::UseOutputIntent), H::row(K::OutputCondition, QString(), S::UseOutputIntent) }));
    QCOMPARE(H::find(list, K::IccBased)[0].outputIntents, QStringList(QStringLiteral("PDF/A: sRGB")));
    QCOMPARE(H::find(list, K::OutputCondition)[0].outputIntents, QStringList(QStringLiteral("PDF/X: FOGRA39")));

    // Only an output intent, a blank page: the document has a color space
    const PDFDocument blank = H::createDocument({ { QByteArray(), QByteArray(), QByteArray() } }, { H::profile(QColorSpace(QColorSpace::SRgb)) }, intents);
    QVERIFY(PDFDocumentColorSpaceList::hasColorSpace(&blank, nullptr));
}

void DocumentColorSpacesTest::unreadableContent()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // A form, whose content cannot be decoded, may use everything of its resources; the list says it is not sure
    const int first = H::firstObject(1);
    const std::vector<QByteArray> objects = { H::stream("/Type /XObject /Subtype /Form /BBox [0 0 9 9] /Filter /FlateDecode /Resources << /ColorSpace << /A [/Lab << /WhitePoint [0.9642 1 0.8249] >>] >> >>", "not flate") };
    const PDFDocument document = H::createDocument({ { "/Fm Do", "/XObject << /Fm " + QByteArray::number(first) + " 0 R >>", QByteArray() } }, objects);
    const PDFDocumentColorSpaceList list = H::read(document);
    QCOMPARE(H::describe(list), QStringList(H::row(K::Lab, "0", PDFDocumentColorSpace::UseContent)));
    QVERIFY(list.isLimitReached);
}

void DocumentColorSpacesTest::damagedContent_data()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // The renderer skips what it cannot read and draws the rest, so the rest counts: a color of a print, which is on the
    // paper, is never "Nothing (only in the resources)"
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QStringList>("expected");
    const QString rgb = H::row(K::DeviceRGB, "0", PDFDocumentColorSpace::UseContent);
    const QString gray = H::row(K::DeviceGray, "0", PDFDocumentColorSpace::UseContent);
    const QString image = H::row(K::DeviceCMYK, "0", PDFDocumentColorSpace::UseImage);
    QTest::newRow("a parenthesis alone") << QByteArray("q ) Q 1 0 0 rg" + H::PAINT) << QStringList{ rgb };
    QTest::newRow("a damaged hexadecimal string") << QByteArray("<4G> Tj 1 0 0 rg" + H::PAINT) << QStringList{ gray, rgb };
    QTest::newRow("an image without EI") << QByteArray("BI /W 1 /H 1 /BPC 8 /CS /G ID a 1 0 0 rg" + H::PAINT) << QStringList{ rgb };
    QTest::newRow("an image without ID") << QByteArray("BI /W 1 /H 1 1 0 0 rg" + H::PAINT) << QStringList{ rgb };

    // 8.9.7: EI right behind the data; the length by the size of the picture (4 bytes) or by /L of PDF 2.0
    QTest::newRow("EI without a space") << QByteArray("BI /W 1 /H 1 /BPC 8 /CS /CMYK ID abcdEI 1 0 0 rg" + H::PAINT) << QStringList{ H::row(K::DeviceRGB, "0", PDFDocumentColorSpace::UseContent), image };
    QTest::newRow("a length of an encoded image") << QByteArray("BI /W 1 /H 1 /BPC 8 /CS /CMYK /F /Fl /L 20 ID ab EI 0 0 9 9 re f xEI 1 0 0 rg" + H::PAINT) << QStringList{ rgb, image };
}

void DocumentColorSpacesTest::damagedContent()
{
    using H = DocumentColorSpacesTestHelper;
    QFETCH(QByteArray, content);
    QFETCH(QStringList, expected);
    QCOMPARE(H::describe(H::read(H::createDocument({ { content, QByteArray(), QByteArray(), QByteArray() } }))), expected);
}

void DocumentColorSpacesTest::contentOfMoreStreams()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // 7.8.2: a page of more streams is one content, the color of the first one is the color of the second one. Page 1:
    // two good streams; page 2: the first one ends inside of a string, the second one is read all the same; page 3: the
    // first one cannot be decoded - the second one counts, and everything of the resources may be used
    const int first = H::firstObject(3);
    auto reference = [first](int index) { return QByteArray::number(first + index) + " 0 R "; };
    const std::vector<QByteArray> objects = { H::stream(QByteArray(), "0 1 0 0 k q"), H::stream(QByteArray(), "Q" + H::PAINT), H::stream(QByteArray(), "(no end"),
                                              H::stream(QByteArray(), "1 0 0 rg" + H::PAINT), H::stream("/Filter /FlateDecode", "not flate") };
    const QByteArray resources = "/ColorSpace << /A [/Lab << /WhitePoint [0.9642 1 0.8249] >>] >>";
    const PDFDocument document = H::createDocument({ { QByteArray(), QByteArray(), QByteArray(), "[" + reference(0) + reference(1) + "]" },
                                                     { QByteArray(), QByteArray(), QByteArray(), "[" + reference(2) + reference(3) + "]" },
                                                     { QByteArray(), resources, QByteArray(), "[" + reference(4) + reference(3) + "]" } }, objects);
    const PDFDocumentColorSpaceList list = H::read(document);
    const quint32 use = PDFDocumentColorSpace::UseContent;
    QCOMPARE(H::describe(list), QStringList({ H::row(K::DeviceRGB, "1,2", use), H::row(K::DeviceCMYK, "0", use), H::row(K::Lab, "2", use) }));
    QVERIFY(list.isLimitReached);
}

void DocumentColorSpacesTest::colorsOfType3Texts()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // 9.6.4: a glyph of a Type 3 font is a content, which begins with the graphics state of the text. The font F1 has a
    // glyph of d1 (a shape filled by "f" and by a stencil mask), F2 a glyph of d0 with its own color. Page 1: the
    // rendering mode 1 changes nothing for the glyph, it is filled by RGB, not stroked by CMYK; page 2: the glyph has
    // its own color, the initial black of the page paints nothing; page 3: the mode 3 hides the text (9.6.4)
    const int first = H::firstObject(4);
    auto reference = [first](int index) { return QByteArray::number(first + index) + " 0 R"; };
    auto font = [&reference](int glyph) { return "<< /Type /Font /Subtype /Type3 /FontBBox [0 0 9 9] /FontMatrix [0.001 0 0 0.001 0 0] /CharProcs << /a " + reference(glyph) +
                                                 " >> /Encoding << /Differences [97 /a] >> /FirstChar 97 /LastChar 97 /Widths [9] /Resources << /XObject << /M " + reference(4) + " >> >> >>"; };
    const std::vector<QByteArray> objects = { font(2), font(3), H::stream(QByteArray(), "9 0 0 0 9 9 d1 /M Do"), H::stream(QByteArray(), "9 0 d0 0 0 1 rg" + H::PAINT),
                                              H::stream("/Type /XObject /Subtype /Image /Width 1 /Height 1 /ImageMask true", "a") };
    const QByteArray fonts = "/Font << /F1 " + reference(0) + " /F2 " + reference(1) + " >>";
    const PDFDocument document = H::createDocument({ { "1 0 0 rg 0 1 0 0 K BT /F1 9 Tf 1 Tr (a) Tj ET", fonts, QByteArray(), QByteArray() }, { "BT /F2 9 Tf (a) Tj ET", fonts, QByteArray(), QByteArray() },
                                                     { "0 1 0 0 k BT /F1 9 Tf 3 Tr (a) Tj ET", fonts, QByteArray(), QByteArray() }, { "0 1 0 0 k BT /F1 9 Tf 0 Tc 3.0 Tr (a) Tj ET", fonts, QByteArray(), QByteArray() } }, objects);
    QCOMPARE(H::describe(H::read(document)), QStringList(H::row(K::DeviceRGB, "0,1", PDFDocumentColorSpace::UseContent)));
}

void DocumentColorSpacesTest::shapesHaveNoColor()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // 8.7.3.3: an uncolored tiling pattern has only a shape, also when its shape is a stencil mask or a form: the page has
    // the color of the underlying space, no gray of the cell. An image behind two filters has its color space inside
    const int first = H::firstObject(2);
    auto reference = [first](int index) { return QByteArray::number(first + index) + " 0 R"; };
    const std::vector<QByteArray> objects = { H::stream("/Type /Pattern /PatternType 1 /PaintType 2 /BBox [0 0 9 9] /XStep 9 /YStep 9 /TilingType 1 /Resources << /XObject << /M " + reference(1) + " /Fm " + reference(2) + " >> >>",
                                                        "/M Do /Fm Do"),
                                              H::stream("/Type /XObject /Subtype /Image /Width 1 /Height 1 /ImageMask true", "a"), H::stream("/Type /XObject /Subtype /Form /BBox [0 0 9 9]", H::PAINT),
                                              H::stream("/Type /XObject /Subtype /Image /Width 1 /Height 1 /Filter [/ASCIIHexDecode /JPXDecode]", "FF4FFF51>") };
    const PDFDocument document = H::createDocument({ { "/U cs 0 1 0 0 /P scn" + H::PAINT, "/Pattern << /P " + reference(0) + " >> /ColorSpace << /U [/Pattern /DeviceCMYK] >>", QByteArray(), QByteArray() },
                                                     { "/Im Do", "/XObject << /Im " + reference(3) + " >>", QByteArray(), QByteArray() } }, objects);
    QCOMPARE(H::describe(H::read(document)), QStringList({ H::row(K::Pattern, "0", PDFDocumentColorSpace::UseContent), H::row(K::Jpeg2000, "1", PDFDocumentColorSpace::UseImage) }));
}

void DocumentColorSpacesTest::sharedResourcesAreBounded()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // 2500 pages share one dictionary of 2000 spaces, which nothing uses: 5 million entries from a file of a megabyte.
    // The spaces end at the bound, the color of the pages is on all of them, and the list says that it is not whole
    constexpr int pageCount = 2500;
    constexpr int spaceCount = 2000;
    QVERIFY(qint64(pageCount) * spaceCount > PDFDocumentColorSpaceList::MAXIMUM_RESOURCE_ENTRIES);
    QByteArray spaces = "<< ";
    for (int i = 0; i < spaceCount; ++i)
    {
        spaces += "/C" + QByteArray::number(i) + " [/Indexed /DeviceGray 0 <" + QByteArray::number(i).rightJustified(4, '0') + ">] ";
    }
    const std::vector<H::Page> pages(pageCount, { "1 0 0 rg" + H::PAINT, "/ColorSpace " + QByteArray::number(H::firstObject(pageCount)) + " 0 R", QByteArray(), QByteArray() });
    const PDFDocumentColorSpaceList list = H::read(H::createDocument(pages, { spaces + ">>" }));
    QVERIFY(list.isLimitReached);
    const std::vector<PDFDocumentColorSpace> rgb = H::find(list, K::DeviceRGB);
    QCOMPARE(rgb.size(), size_t(1));
    QCOMPARE(rgb[0].pageIndices.size(), size_t(pageCount));
    qint64 entries = 0;
    for (const PDFDocumentColorSpace& space : H::find(list, K::Indexed))
    {
        QCOMPARE(space.uses, quint32(PDFDocumentColorSpace::UseResourceOnly));
        entries += qint64(space.pageIndices.size());
    }
    QVERIFY(entries > 0 && entries <= PDFDocumentColorSpaceList::MAXIMUM_RESOURCE_ENTRIES);

    // A content of 300 000 images without an end: each search for EI would go to the end of the content
    QByteArray images;
    for (int i = 0; i < 300000; ++i)
    {
        images += "BI /W 1 ID a ";
    }
    QElapsedTimer timer;
    timer.start();
    const PDFDocumentColorSpaceList damaged = H::read(H::createDocument({ { images + "1 0 0 rg" + H::PAINT, QByteArray(), QByteArray(), QByteArray() } }));
    QCOMPARE(H::describe(damaged), QStringList(H::row(K::DeviceRGB, "0", PDFDocumentColorSpace::UseContent)));
    QVERIFY2(timer.elapsed() < 20000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")), qPrintable(QString::number(timer.elapsed())));
}

void DocumentColorSpacesTest::hostileDocument()
{
    using H = DocumentColorSpacesTestHelper;
    using K = PDFDocumentColorSpaceKind;

    // More spaces than MAXIMUM_COLOR_SPACES, each used: the list ends and says so
    QByteArray spaces;
    QByteArray content;
    const int count = PDFDocumentColorSpaceList::MAXIMUM_COLOR_SPACES + 500;
    for (int i = 0; i < count; ++i)
    {
        spaces += "/C" + QByteArray::number(i) + " [/Separation /S" + QByteArray::number(i) + " /DeviceGray << /FunctionType 2 /Domain [0 1] /C0 [1] /C1 [0] /N 1 >>] ";
        content += "/C" + QByteArray::number(i) + " cs 0 0 1 1 re f ";
    }
    const PDFDocumentColorSpaceList many = H::read(H::createDocument({ { content, "/ColorSpace << " + spaces + " >>", QByteArray() } }));
    QCOMPARE(int(many.spaces.size()), PDFDocumentColorSpaceList::MAXIMUM_COLOR_SPACES);
    QVERIFY(many.isLimitReached);

    // A chain of 200 alternate spaces (8.6.6.4: an alternate is no special space) is not read by a recursion without
    // an end; a name of 100 000 characters is cut; names, which refer to each other, end
    QByteArray chain = "/DeviceGray";
    for (int i = 0; i < 200; ++i)
    {
        chain = "[/Separation /N" + QByteArray::number(i) + " " + chain + " << /FunctionType 2 /Domain [0 1] /C0 [1] /C1 [0] /N 1 >>]";
    }
    const QByteArray longName(100000, 'n');
    const QByteArray resources = "/ColorSpace << /Chain " + chain + " /Long [/Separation /" + longName + " /DeviceGray << /FunctionType 2 /Domain [0 1] /C0 [1] /C1 [0] /N 1 >>] /X /Y /Y /X >>";
    const PDFDocumentColorSpaceList deep = H::read(H::createDocument({ { "/Chain cs" + H::PAINT + "/Long cs" + H::PAINT + "/X cs" + H::PAINT, resources, QByteArray() } }));
    QCOMPARE(H::describe(deep), QStringList({ H::row(K::Separation, "0", PDFDocumentColorSpace::UseContent), H::row(K::Unknown, "0", PDFDocumentColorSpace::UseContent) }));
    QVERIFY(H::find(deep, K::Separation)[0].colorants[0].name.size() <= 512);

    // q without an end (a content of a million of them) needs no memory of a million states, and Q finds its way back
    QByteArray saves;
    for (int i = 0; i < 1000000; ++i)
    {
        saves += "q ";
    }
    const PDFDocumentColorSpaceList saved = H::read(H::createDocument({ { "0 1 0 0 k " + saves + "1 0 0 rg" + H::PAINT, QByteArray(), QByteArray() } }));
    QCOMPARE(H::describe(saved), QStringList(H::row(K::DeviceRGB, "0", PDFDocumentColorSpace::UseContent)));
}

void DocumentColorSpacesTest::cancellation()
{
    using H = DocumentColorSpacesTestHelper;

    // A canceled reading gives nothing, whenever it is canceled
    std::vector<H::Page> pages(20, { "1 0 0 rg" + H::PAINT, "/ColorSpace << /A [/Lab << /WhitePoint [0.9642 1 0.8249] >>] >>", QByteArray() });
    const PDFDocument document = H::createDocument(pages);
    for (const int allowedChecks : { 0, 1, 10, 30, 60 })
    {
        const DocumentColorSpacesTestControl control(allowedChecks);
        const PDFDocumentColorSpaceList list = PDFDocumentColorSpaceList::read(&document, &control);
        QVERIFY(list.isCanceled);
        QVERIFY(list.spaces.empty());
    }
    const DocumentColorSpacesTestControl patient(1000000);
    const PDFDocumentColorSpaceList list = PDFDocumentColorSpaceList::read(&document, &patient);
    QVERIFY(!list.isCanceled);
    QCOMPARE(list.spaces.size(), size_t(2));
}

void DocumentColorSpacesTest::emptyDocument()
{
    using H = DocumentColorSpacesTestHelper;

    // Blank pages and no document: no color space, the section is gray with its reason (484:20505)
    const PDFDocument blank = H::createDocument(std::vector<H::Page>(30, H::Page()));
    QCOMPARE(blank.getCatalog()->getPageCount(), size_t(30));
    QVERIFY(H::read(blank).spaces.empty());
    QVERIFY(!PDFDocumentColorSpaceList::hasColorSpace(&blank, nullptr));
    QVERIFY(PDFDocumentColorSpaceList::read(nullptr, nullptr).spaces.empty());
    QCOMPARE(PDFDocumentReport::getEmptySectionReason(&blank, PDFDocumentReportSection::ColorSpaces, true), QStringLiteral("The document uses no color space."));

    // The last page decides, too (the pages are read by growing parts)
    std::vector<H::Page> pages(30, H::Page());
    pages.back().content = H::PAINT;
    const PDFDocument painted = H::createDocument(pages);
    QVERIFY(PDFDocumentReport::getEmptySectionReason(&painted, PDFDocumentReportSection::ColorSpaces, true).isEmpty());
    QCOMPARE(H::describe(H::read(painted)), QStringList(H::row(PDFDocumentColorSpaceKind::DeviceGray, "29", PDFDocumentColorSpace::UseContent)));
}

void DocumentColorSpacesTest::reportSection()
{
    using H = DocumentColorSpacesTestHelper;

    // The section of the report: before Inks, off at first; its data and its texts
    const std::vector<PDFDocumentReportSection> sections = PDFDocumentReport::getSections();
    const auto it = std::find(sections.cbegin(), sections.cend(), PDFDocumentReportSection::ColorSpaces);
    QVERIFY(it != sections.cend() && *std::next(it) == PDFDocumentReportSection::Inks);

    const QByteArray spaces = "/ColorSpace << /Spot [/Separation /Gold [/Lab << /WhitePoint [0.9642 1 0.8249] >>] << /FunctionType 2 /Domain [0 1] /C0 [100 0 0] /C1 [80 0 80] /N 1 >>] >>";
    const QByteArray intents = "/OutputIntents [ << /Type /OutputIntent /S /GTS_PDFX /OutputConditionIdentifier (FOGRA39) >> ]";
    const PDFDocument document = H::createDocument({ { "1 0 0 rg" + H::PAINT, QByteArray(), QByteArray() }, { "/Spot cs" + H::PAINT, spaces, QByteArray() } }, std::vector<QByteArray>(), intents);

    PDFDocumentReport::Options options;
    options.sections = { PDFDocumentReportSection::ColorSpaces };
    QJsonObject data;
    const PDFDocumentToolTableSection report = PDFDocumentReport::createReport(&document, options, nullptr, nullptr, nullptr, &data);
    const QJsonArray items = data.value(QStringLiteral("colorSpaces")).toObject().value(QStringLiteral("spaces")).toArray();
    QCOMPARE(items.size(), 3);
    QCOMPARE(items[0].toObject().value(QStringLiteral("type")).toString(), QStringLiteral("deviceRGB"));
    QCOMPARE(items[0].toObject().value(QStringLiteral("uses")).toArray(), QJsonArray({ QStringLiteral("content") }));
    QCOMPARE(items[0].toObject().value(QStringLiteral("pages")).toString(), QStringLiteral("1"));

    QCOMPARE(report.sections.size(), size_t(1));
    QCOMPARE(report.sections[0].title, QStringLiteral("Color spaces"));
    const PDFDocumentToolTable& table = report.sections[0].items.front().table;
    QCOMPARE(table.rows.size(), size_t(3));
    auto getRow = [&table](size_t row)
    {
        QStringList cells;
        for (size_t column = 0; column < table.columns.size(); ++column)
        {
            cells << PDFDocumentToolTableWriter::getCellText(table.rows[row][column], table.columns[column], nullptr, PDFDocumentToolDateFormat::Iso);
        }
        return cells;
    };
    QCOMPARE(getRow(0), QStringList({ "DeviceRGB", "3", QString(), QString(), "Page content", "1" }));
    const QStringList gold = getRow(1);
    QCOMPARE(gold[0], QStringLiteral("Separation"));
    QCOMPARE(gold[1], QStringLiteral("1"));
    QCOMPARE(gold[2], QStringLiteral("Alternate: Lab"));
    static const QRegularExpression goldText(QStringLiteral("^Gold \\(#[0-9A-F]{6}\\)$"));
    QVERIFY2(goldText.match(gold[3]).hasMatch(), qPrintable(gold[3]));
    QCOMPARE(gold[5], QStringLiteral("2"));
    QCOMPARE(getRow(2), QStringList({ "No profile", QString(), QString(), QString(), "Output intent (PDF/X: FOGRA39)", "Whole document" }));
}

QTEST_MAIN(DocumentColorSpacesTest)

#include "tst_documentcolorspacestest.moc"
