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

// Edit Content, stage E2, package P23: the search in the text of a content - matches over lines and objects, whole
// words, case, a replacement inside of a TJ, Replace All as one step (GUI_overhaul/edit_tool/zadani_jadro.md 4.7,
// zadani_overeni.md chapter 8, the row of UnitTestsContentSearch).
//
// The font of the pages is the simple font of contenttestdocuments.h without /Differences (WinAnsiEncoding): every
// lowercase letter and the capitals after D have /MissingWidth 400, so a glyph of the size 10 advances by 0.4 x 10 = 4
// (ISO 32000-2, 9.4.4: tx = (w0 x Tfs + Tc + Tw) x Th with Tc = Tw = 0, Th = 1); the descriptor has /Ascent 718,
// /Descent -207. The texts the model reads (PDFContentTextModel::getText) are written in the comments.
//
// FX9 (R11-15): the bodies of the text model of P21 are in - a row verifies them (a regression fails, never skips).

#include "contenttestdocuments.h"

#include "pdfcms.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentsearch.h"
#include "pdfcontenttext.h"
#include "pdfcontentundostack.h"
#include "pdfdocument.h"

#include <QtTest>

#include <memory>

using namespace pdf;

using Documents = pdftest::ContentTestDocuments;
using Search = PDFContentTextSearch;

/// A session over a page with the simple font /F1
class ContentSearchFixture : public pdftest::ContentSessionFixture
{
public:
    explicit ContentSearchFixture(const QByteArray& content) :
        ContentSessionFixture(Documents::createDocument(content, &ContentSearchFixture::createResources)),
        m_key(loadPage(0))
    {

    }

    static PDFDictionaryBuilder createResources(PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        const PDFObject font = Documents::addSimpleFontObjectWithDifferences(builder, Documents::createArrayObject({ }));
        resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", font } }));
        return resources;
    }

    const PDFContentContainerKey& key() const { return m_key; }
    PDFContentContainerPointer container() const { return m_session->getContainer(m_key); }

    /// The model of the n-th text object (in the order of the content)
    PDFContentTextModel model(size_t index) const
    {
        const std::vector<PDFContentNodeId> texts = Search::getTextObjects(*container());
        return index < texts.size() ? PDFContentTextCommands::getModel(m_session.get(), PDFContentNodeReference{ m_key, texts[index] }) : PDFContentTextModel();
    }

    /// The bodies of the model of P21 are there: the first text object has a model with its text
    bool hasTextModel() const
    {
        const PDFContentContainerPointer page = container();
        if (!page)
        {
            return false;
        }
        const std::vector<PDFContentNodeId> texts = Search::getTextObjects(*page);
        return !texts.empty() && !PDFContentTextModel::create(*page, texts.front()).getText().isEmpty();
    }

private:
    PDFContentContainerKey m_key;
};

class ContentSearchTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void textObjectsInContentOrder();
    void wordCharacters();
    void replacementOrder();
    void caseAndWholeWords();
    void matchAcrossLines();
    void matchAcrossObjects();
    void queryLimits();
    void replaceInsideTJ();
    void replaceChecksTheText();
    void replaceAllIsOneStep();

    // FX9 (review R11)
    void findInSessionWalksForms();
    void replaceManyPartsInOneCommand();
};

/// FX9: a page using forms - /Fm1 twice (moved by 0 100 and by 100 0), /Fm1 uses /Fm2 (moved by 50 0), /Fm3 uses itself;
/// every content shows "revenue" once in /F1 10 (pdfcontentsearch.h, findInSession)
class ContentSearchFormFixture
{
public:
    ContentSearchFormFixture() :
        m_document(new PDFDocument(Documents::createDocument(QByteArrayLiteral("q 1 0 0 1 0 100 cm /Fm1 Do Q\n"
                                                                               "BT /F1 10 Tf 10 180 Td (revenue) Tj ET\n"
                                                                               "q 1 0 0 1 100 0 cm /Fm1 Do Q\n"
                                                                               "/Fm3 Do\n"),
                                                             [this](PDFDocumentBuilder* builder) { return createResources(builder); }))),
        m_session(new PDFContentEditSession(m_document, PDFCMSPointer(), nullptr))
    {

    }

    PDFDictionaryBuilder createResources(PDFDocumentBuilder* builder)
    {
        const PDFObject font = Documents::addSimpleFontObjectWithDifferences(builder, Documents::createArrayObject({ }));
        const PDFObjectReference fm1 = builder->addObject(PDFObject());
        const PDFObjectReference fm2 = builder->addObject(PDFObject());
        const PDFObjectReference fm3 = builder->addObject(PDFObject());
        const auto form = [&font](const QByteArray& content, const PDFObject& xobjects)
        {
            PDFDictionaryBuilder dictionary;
            dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
            dictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
            dictionary.addEntry(PDFInplaceOrMemoryString("BBox"), Documents::createIntegerArrayObject({ 0, 0, 200, 200 }));
            dictionary.addEntry(PDFInplaceOrMemoryString("Resources"), Documents::createDictionaryObject({ { "Font", Documents::createDictionaryObject({ { "F1", font } }) }, { "XObject", xobjects } }));
            dictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
            return PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(content)));
        };
        builder->setObject(fm1, form(QByteArrayLiteral("BT /F1 10 Tf 10 20 Td (revenue) Tj ET q 1 0 0 1 50 0 cm /Fm2 Do Q"), Documents::createDictionaryObject({ { "Fm2", PDFObject::createReference(fm2) } })));
        builder->setObject(fm2, form(QByteArrayLiteral("BT /F1 10 Tf 0 0 Td (revenue) Tj ET"), Documents::createDictionaryObject({ })));
        builder->setObject(fm3, form(QByteArrayLiteral("BT /F1 10 Tf 5 5 Td (revenue) Tj ET /Fm3 Do"), Documents::createDictionaryObject({ { "Fm3", PDFObject::createReference(fm3) } })));
        m_fm1 = PDFContentContainerKey::createForm(fm1);
        m_fm2 = PDFContentContainerKey::createForm(fm2);
        m_fm3 = PDFContentContainerKey::createForm(fm3);

        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), Documents::createDictionaryObject({ { "F1", font } }));
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Fm1", PDFObject::createReference(fm1) }, { "Fm3", PDFObject::createReference(fm3) } }));
        return resources;
    }

    bool load(const PDFContentContainerKey& key)
    {
        QString errorText;
        return m_session->loadContainer(key, nullptr, &errorText);
    }

    PDFContentEditSession* session() const { return m_session.get(); }
    PDFContentContainerKey page() const { return m_session->getPageKey(0); }

    PDFContentContainerKey m_fm1;
    PDFContentContainerKey m_fm2;
    PDFContentContainerKey m_fm3;

private:
    PDFDocumentPointer m_document;
    std::unique_ptr<PDFContentEditSession> m_session;
};

void ContentSearchTest::findInSessionWalksForms()
{
    // R11-4: the text of the forms the page uses is found at each use (/Fm1 twice, its /Fm2 at each use of /Fm1), in the
    // order of the content, mapped by the matrix of each use; /Fm3, which uses itself, once; a form not loaded is named
    using Fixture = ContentSearchFormFixture;
    Fixture fixture;
    QVERIFY(fixture.load(fixture.page()));
    QVERIFY(fixture.load(fixture.m_fm1));
    QVERIFY(fixture.load(fixture.m_fm3));

    // /Fm2 is not loaded: named, its matches missing
    std::vector<PDFContentContainerKey> missing;
    bool isTruncated = true;
    std::vector<PDFContentTextSearchMatch> matches = Search::findInSession(fixture.session(), fixture.page(), QStringLiteral("revenue"), PDFContentTextSearchOptions(), 0, &missing, &isTruncated);
    QCOMPARE(missing, std::vector<PDFContentContainerKey>({ fixture.m_fm2 }));
    QCOMPARE(matches.size(), size_t(4));
    QVERIFY(!isTruncated);

    QVERIFY(fixture.load(fixture.m_fm2));
    matches = Search::findInSession(fixture.session(), fixture.page(), QStringLiteral("revenue"), PDFContentTextSearchOptions(), 0, &missing, &isTruncated);
    QVERIFY(missing.empty());
    QCOMPARE(matches.size(), size_t(6));

    // In the order of the content (the first use of /Fm1 stands in front of the text of the page). The origins of the texts
    // by hand: /Fm1 at its uses (10 + 0, 20 + 100) and (10 + 100, 20 + 0); /Fm2 through them (0 + 50 + 0, 0 + 100) and
    // (0 + 50 + 100, 0); the page (10, 180); /Fm3 (5, 5). The box of a match starts at its origin in x and lies at its
    // origin in y plus the same descent (one font, one size).
    const std::vector<QPointF> origins = { QPointF(10, 120), QPointF(50, 100), QPointF(10, 180), QPointF(110, 20), QPointF(150, 0), QPointF(5, 5) };
    const std::vector<PDFContentContainerKey> containers = { fixture.m_fm1, fixture.m_fm2, fixture.page(), fixture.m_fm1, fixture.m_fm2, fixture.m_fm3 };
    for (size_t i = 0; i < matches.size(); ++i)
    {
        QVERIFY2(qAbs(matches[i].boundingRect.left() - origins[i].x()) < 0.001, qPrintable(QString::number(i)));
        QVERIFY2(qAbs((matches[i].boundingRect.top() - matches[0].boundingRect.top()) - (origins[i].y() - origins[0].y())) < 0.001, qPrintable(QString::number(i)));
        QCOMPARE(matches[i].container, containers[i]);
        QCOMPARE(matches[i].isInForm(), i != 2);
        QVERIFY(qAbs(matches[i].boundingRect.width() - matches[0].boundingRect.width()) < 0.001);
    }
    QCOMPARE(matches[0].formUse, matches[1].formUse);
    QCOMPARE(matches[3].formUse, matches[4].formUse);
    QVERIFY(matches[0].formUse != matches[3].formUse);
    QVERIFY(matches[5].formUse != matches[0].formUse);

    // The uses are nodes of the page: a hidden use hides the text of its form
    const PDFContentContainerPointer page = fixture.session()->getContainer(fixture.page());
    QCOMPARE(page->getNode(matches[3].formUse)->getKind(), PDFContentNodeKind::FormUse);
    fixture.session()->setNodeHidden(PDFContentNodeReference{ fixture.page(), matches[3].formUse }, true);
    matches = Search::findInSession(fixture.session(), fixture.page(), QStringLiteral("revenue"), PDFContentTextSearchOptions(), 0, &missing, &isTruncated);
    QCOMPARE(matches.size(), size_t(4));

    // The limit of the matches counts the matches of the forms
    matches = Search::findInSession(fixture.session(), fixture.page(), QStringLiteral("revenue"), PDFContentTextSearchOptions(), 2, &missing, &isTruncated);
    QCOMPARE(matches.size(), size_t(2));
    QVERIFY(isTruncated);
}

void ContentSearchTest::replaceManyPartsInOneCommand()
{
    // R11-9: the parts of one text object replaced by one command (the positions are those of the text before it); a part,
    // whose text is not there any more, is left out; the JSON type replace_text_parts goes there and back
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td (one revenue two revenue three) Tj ET"));
    QVERIFY(fixture.container());
    QVERIFY(fixture.hasTextModel());
    const std::vector<PDFContentTextSearchMatch> matches = Search::find(*fixture.container(), QStringLiteral("revenue"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(2));

    std::vector<std::pair<PDFContentTextSearchPart, QString>> parts = Search::getReplacementOrder(matches, QStringLiteral("R"));
    PDFContentTextSearchPart stale = parts.front().first;
    stale.text = QStringLiteral("changed");
    parts.emplace_back(stale, QStringLiteral("X"));
    std::vector<bool> isIncluded;
    const PDFContentCommandPointer command = Search::createReplaceCommand(fixture.session(), fixture.key(), parts, &isIncluded, nullptr);
    QVERIFY(command);
    QCOMPARE(isIncluded, std::vector<bool>({ true, true, false }));
    QCOMPARE(command->getType(), QByteArray("replace_text_parts"));

    std::vector<QString> errors;
    const PDFContentCommandPointer read = PDFContentCommandFactory::fromJson(command->toJson(), fixture.session(), QStringLiteral("$"), &errors);
    QVERIFY(errors.empty());
    QVERIFY(read);
    QCOMPARE(read->toJson(), command->toJson());

    QString errorText;
    QVERIFY2(fixture.session()->execute(read, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.model(0).getText(), QStringLiteral("one R two R three"));
    QCOMPARE(fixture.session()->getUndoStack()->getCount(), size_t(1));

    // Overlapping ranges are refused (the text stays)
    const PDFContentNodeReference text{ fixture.key(), Search::getTextObjects(*fixture.container()).front() };
    const PDFContentCommandPointer overlapping = PDFContentTextCommands::createReplaceTextParts(text, { { size_t(0), size_t(3), QStringLiteral("a") }, { size_t(2), size_t(2), QStringLiteral("b") } });
    QVERIFY(!fixture.session()->execute(overlapping, &errorText));
    QCOMPARE(fixture.model(0).getText(), QStringLiteral("one R two R three"));
}

void ContentSearchTest::textObjectsInContentOrder()
{
    // Three text objects: inside of a group, inside of marked content, at the root; a path and a state run between them.
    // The builder numbers the nodes depth first from 1 (pdfcontentnode.h), so the content order is the order of the ids.
    ContentSearchFixture fixture(QByteArrayLiteral("q BT /F1 10 Tf (a) Tj ET Q\n"
                                                   "0 0 1 rg\n"
                                                   "/P <</MCID 0>> BDC BT /F1 10 Tf (b) Tj ET EMC\n"
                                                   "0 0 10 10 re f\n"
                                                   "BT /F1 10 Tf (c) Tj ET\n"));
    QVERIFY(fixture.container());

    const std::vector<PDFContentNodeId> texts = Search::getTextObjects(*fixture.container());
    QCOMPARE(texts.size(), size_t(3));
    for (const PDFContentNodeId& id : texts)
    {
        QCOMPARE(fixture.container()->getNode(id)->getKind(), PDFContentNodeKind::TextObject);
    }
    QVERIFY(texts[0] < texts[1]);
    QVERIFY(texts[1] < texts[2]);

    // The first one lies inside of the group, the second one inside of the marked content
    QCOMPARE(fixture.container()->getParent(texts[0])->getKind(), PDFContentNodeKind::Group);
    QCOMPARE(fixture.container()->getParent(texts[1])->getKind(), PDFContentNodeKind::MarkedContent);
    QCOMPARE(fixture.container()->getParent(texts[2])->getKind(), PDFContentNodeKind::Root);
}

void ContentSearchTest::wordCharacters()
{
    // A word is a run of letters, digits and marks (PDFContentTextModel::getWordAt)
    QVERIFY(Search::isWordCharacter(U'a'));
    QVERIFY(Search::isWordCharacter(U'Z'));
    QVERIFY(Search::isWordCharacter(U'7'));
    QVERIFY(Search::isWordCharacter(0x00E9));      // é
    QVERIFY(Search::isWordCharacter(0x0301));      // combining acute accent (a mark)
    QVERIFY(Search::isWordCharacter(0x1D400));     // mathematical bold capital A (outside of the BMP)
    QVERIFY(!Search::isWordCharacter(U' '));
    QVERIFY(!Search::isWordCharacter(U'-'));
    QVERIFY(!Search::isWordCharacter(U'.'));
    QVERIFY(!Search::isWordCharacter(0xFFFD));     // the glyph without a Unicode value
}

void ContentSearchTest::replacementOrder()
{
    // Matches by hand: m1 over the objects A (at 0) and B (at 0), m2 in A at 10, m3 in C at 5. The parts of one object
    // from its end (a replacement never moves a part still to be replaced), the objects in the order of the matches; the
    // first part of a match gets the replacement, the other parts of it are deleted.
    const PDFContentNodeId a{ 5 };
    const PDFContentNodeId b{ 9 };
    const PDFContentNodeId c{ 3 };
    const auto part = [](PDFContentNodeId id, qsizetype start)
    {
        PDFContentTextSearchPart result;
        result.textObject = id;
        result.textStart = start;
        result.textLength = 2;
        return result;
    };

    std::vector<PDFContentTextSearchMatch> matches(3);
    matches[0].parts = { part(a, 0), part(b, 0) };
    matches[1].parts = { part(a, 10) };
    matches[2].parts = { part(c, 5) };

    const auto order = Search::getReplacementOrder(matches, QStringLiteral("R"));
    QCOMPARE(order.size(), size_t(4));
    QCOMPARE(order[0].first.textObject, a);
    QCOMPARE(order[0].first.textStart, qsizetype(10));
    QCOMPARE(order[0].second, QStringLiteral("R"));
    QCOMPARE(order[1].first.textObject, a);
    QCOMPARE(order[1].first.textStart, qsizetype(0));
    QCOMPARE(order[1].second, QStringLiteral("R"));
    QCOMPARE(order[2].first.textObject, b);
    QCOMPARE(order[2].second, QString());
    QCOMPARE(order[3].first.textObject, c);
    QCOMPARE(order[3].second, QStringLiteral("R"));
}

void ContentSearchTest::caseAndWholeWords()
{
    // The text "Revenue revenue revenues": "revenue" starts at the code units 0, 8 and 16
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td (Revenue revenue revenues) Tj ET"));
    QVERIFY(fixture.container());
    QVERIFY(fixture.hasTextModel());
    QCOMPARE(fixture.model(0).getText(), QStringLiteral("Revenue revenue revenues"));

    const auto starts = [&fixture](bool isCaseSensitive, bool isWholeWords)
    {
        PDFContentTextSearchOptions options;
        options.isCaseSensitive = isCaseSensitive;
        options.isWholeWords = isWholeWords;
        QList<qsizetype> result;
        for (const PDFContentTextSearchMatch& match : Search::find(*fixture.container(), QStringLiteral("revenue"), options))
        {
            result << match.parts.front().textStart;
        }
        return result;
    };

    QCOMPARE(starts(false, false), (QList<qsizetype>{ 0, 8, 16 }));
    QCOMPARE(starts(false, true), (QList<qsizetype>{ 0, 8 }));         // "revenues" is another word
    QCOMPARE(starts(true, false), (QList<qsizetype>{ 8, 16 }));        // "Revenue" differs in case
    QCOMPARE(starts(true, true), (QList<qsizetype>{ 8 }));

    // The match of "Revenue": the seven glyphs 0 ... 6, each 4 wide from x = 10 (Td) on the base line y = 100
    const std::vector<PDFContentTextSearchMatch> matches = Search::find(*fixture.container(), QStringLiteral("REVENUE"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(3));
    const PDFContentTextSearchPart& first = matches.front().parts.front();
    QCOMPARE(first.firstItem, size_t(0));
    QCOMPARE(first.itemCount, size_t(7));
    QCOMPARE(first.text, QStringLiteral("Revenue"));
    QCOMPARE(first.quads.size(), size_t(7));
    QCOMPARE(matches.front().text, QStringLiteral("Revenue"));
    QVERIFY(qAbs(matches.front().boundingRect.left() - 10.0) < 0.001);
    QVERIFY(qAbs(matches.front().boundingRect.right() - 38.0) < 0.001);
}

void ContentSearchTest::matchAcrossLines()
{
    // One text object of two lines (Td 0 -14: another base line): the text "Regional\nrevenue"; the line break is white
    // space, so "regional revenue" matches it - one part from the glyph 0 to the glyph 14 (no item for the break)
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td (Regional) Tj 0 -14 Td (revenue) Tj ET"));
    QVERIFY(fixture.container());
    QVERIFY(fixture.hasTextModel());
    QCOMPARE(fixture.model(0).getText(), QStringLiteral("Regional\nrevenue"));

    const std::vector<PDFContentTextSearchMatch> matches = Search::find(*fixture.container(), QStringLiteral("regional   revenue"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(1));
    QCOMPARE(matches[0].parts.size(), size_t(1));
    QCOMPARE(matches[0].parts[0].text, QStringLiteral("Regional\nrevenue"));
    QCOMPARE(matches[0].parts[0].firstItem, size_t(0));
    QCOMPARE(matches[0].parts[0].itemCount, size_t(15));
    QCOMPARE(matches[0].parts[0].quads.size(), size_t(15));
    QCOMPARE(matches[0].text, QStringLiteral("Regional revenue"));

    // The second line lies 14 lower: the box goes from the descent of the second line (86 - 2.07) to the ascent of the
    // first one (100 + 7.18)
    QVERIFY(qAbs(matches[0].boundingRect.bottom() - 107.18) < 0.001);
    QVERIFY(qAbs(matches[0].boundingRect.top() - 83.93) < 0.001);
}

void ContentSearchTest::matchAcrossObjects()
{
    // "Reve" ends at 10 + 4 x 4 = 26, where the second object starts with "nue": one word over two objects; the third
    // object "gains" starts far away - a space between
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td (Reve) Tj ET\n"
                                                   "BT /F1 10 Tf 26 100 Td (nue) Tj ET\n"
                                                   "BT /F1 10 Tf 10 50 Td (gains) Tj ET\n"));
    QVERIFY(fixture.container());
    QVERIFY(fixture.hasTextModel());

    std::vector<PDFContentTextSearchMatch> matches = Search::find(*fixture.container(), QStringLiteral("revenue"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(1));
    QCOMPARE(matches[0].parts.size(), size_t(2));
    QCOMPARE(matches[0].parts[0].text, QStringLiteral("Reve"));
    QCOMPARE(matches[0].parts[1].text, QStringLiteral("nue"));
    QVERIFY(matches[0].parts[0].textObject < matches[0].parts[1].textObject);

    // The far object: the space between the objects
    matches = Search::find(*fixture.container(), QStringLiteral("revenue gains"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(1));
    QCOMPARE(matches[0].parts.size(), size_t(3));
    QCOMPARE(matches[0].text, QStringLiteral("Revenue gains"));
    QCOMPARE(Search::find(*fixture.container(), QStringLiteral("revenuegains"), PDFContentTextSearchOptions()).size(), size_t(0));

    // Whole words: "nue" alone is no word (it goes on "Reve")
    PDFContentTextSearchOptions wholeWords;
    wholeWords.isWholeWords = true;
    QCOMPARE(Search::find(*fixture.container(), QStringLiteral("nue"), wholeWords).size(), size_t(0));
    QCOMPARE(Search::find(*fixture.container(), QStringLiteral("nue"), PDFContentTextSearchOptions()).size(), size_t(1));
}

void ContentSearchTest::queryLimits()
{
    // A text of 1 100 letters "a"; a query of 1 024 letters matches once (the rest is shorter), one of 1 025 is refused
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td (") + QByteArray(1100, 'a') + QByteArrayLiteral(") Tj ET"));
    QVERIFY(fixture.container());

    // White space only and an empty query find nothing (also without the model)
    QCOMPARE(Search::find(*fixture.container(), QStringLiteral("   "), PDFContentTextSearchOptions()).size(), size_t(0));
    QCOMPARE(Search::find(*fixture.container(), QString(), PDFContentTextSearchOptions()).size(), size_t(0));

    QVERIFY(fixture.hasTextModel());
    QCOMPARE(Search::find(*fixture.container(), QString(Search::MAXIMUM_QUERY_LENGTH, QLatin1Char('a')), PDFContentTextSearchOptions()).size(), size_t(1));
    QCOMPARE(Search::find(*fixture.container(), QString(Search::MAXIMUM_QUERY_LENGTH + 1, QLatin1Char('a')), PDFContentTextSearchOptions()).size(), size_t(0));

    // The matches do not overlap and stop at the maximum: "aa" in 1 100 letters is 550 matches, two are asked for
    bool isTruncated = false;
    const std::vector<PDFContentTextSearchMatch> two = Search::find(*fixture.container(), Search::getTextObjects(*fixture.container()), QStringLiteral("aa"),
                                                                     PDFContentTextSearchOptions(), 2, nullptr, &isTruncated);
    QCOMPARE(two.size(), size_t(2));
    QVERIFY(isTruncated);
    QCOMPARE(two[1].parts.front().textStart, qsizetype(2));
    QCOMPARE(Search::find(*fixture.container(), QStringLiteral("aa"), PDFContentTextSearchOptions()).size(), size_t(550));
}

void ContentSearchTest::replaceInsideTJ()
{
    // The TJ [(Rev) -50 (enue gains)]: the number -50 moves 0.05 x 10 = 0.5 to the right, less than a space (0.25 x 10),
    // so the text is "Revenue gains" and the match "revenue" covers the glyphs R e v, the spacer and e n u e (8 items)
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td [(Rev) -50 (enue gains)] TJ ET"));
    QVERIFY(fixture.container());
    QVERIFY(fixture.hasTextModel());
    QCOMPARE(fixture.model(0).getText(), QStringLiteral("Revenue gains"));

    const std::vector<PDFContentTextSearchMatch> matches = Search::find(*fixture.container(), QStringLiteral("revenue"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(1));
    QCOMPARE(matches[0].parts[0].firstItem, size_t(0));
    QCOMPARE(matches[0].parts[0].itemCount, size_t(8));
    QCOMPARE(matches[0].parts[0].quads.size(), size_t(7));

    QString errorText;
    const PDFContentCommandPointer command = Search::createReplaceCommand(fixture.session(), fixture.key(), { { matches[0].parts[0], QStringLiteral("sales") } }, nullptr, &errorText);
    QVERIFY(command);
    QVERIFY2(fixture.session()->execute(command, &errorText), qPrintable(errorText));

    // The rest of the line moves, the line keeps its start (Td 10 100)
    const PDFContentTextModel model = fixture.model(0);
    QCOMPARE(model.getText(), QStringLiteral("sales gains"));
    const QPointF origin = model.getMatrix().map(model.getItems().front().textMatrix.map(QPointF(0.0, 0.0)));
    QVERIFY(qAbs(origin.x() - 10.0) < 0.001);
    QVERIFY(qAbs(origin.y() - 100.0) < 0.001);

    // CLF (RC1-1): the same range by the single replace (replace_text over the items of the match, the command of a
    // selection typed over), the same result
    ContentSearchFixture single(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td [(Rev) -50 (enue gains)] TJ ET"));
    QVERIFY(single.container());
    const std::vector<PDFContentTextSearchMatch> singleMatches = Search::find(*single.container(), QStringLiteral("revenue"), PDFContentTextSearchOptions());
    QCOMPARE(singleMatches.size(), size_t(1));
    const PDFContentTextSearchPart& part = singleMatches[0].parts[0];
    QCOMPARE(part.firstItem, size_t(0));
    QCOMPARE(part.itemCount, size_t(8));
    const PDFContentCommandPointer replaceText = PDFContentTextCommands::createReplaceText(PDFContentNodeReference{ single.key(), part.textObject }, part.firstItem, part.itemCount,
                                                                                           QStringLiteral("sales"), std::nullopt);
    QVERIFY(replaceText);
    QCOMPARE(replaceText->getType(), QByteArray(PDFContentCommandFactory::TYPE_REPLACE_TEXT));
    QVERIFY2(single.session()->execute(replaceText, &errorText), qPrintable(errorText));

    const PDFContentTextModel singleModel = single.model(0);
    QCOMPARE(singleModel.getText(), QStringLiteral("sales gains"));
    const QPointF singleOrigin = singleModel.getMatrix().map(singleModel.getItems().front().textMatrix.map(QPointF(0.0, 0.0)));
    QVERIFY(qAbs(singleOrigin.x() - 10.0) < 0.001);
    QVERIFY(qAbs(singleOrigin.y() - 100.0) < 0.001);
}

void ContentSearchTest::replaceChecksTheText()
{
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td (one revenue) Tj ET"));
    QVERIFY(fixture.container());
    QVERIFY(fixture.hasTextModel());

    std::vector<PDFContentTextSearchMatch> matches = Search::find(*fixture.container(), QStringLiteral("revenue"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(1));

    // The text at the place of the part is not the text of the part any more: nothing is replaced, a reason is given
    PDFContentTextSearchPart changed = matches[0].parts[0];
    changed.text = QStringLiteral("revenuX");
    QString errorText;
    QVERIFY(!Search::createReplaceCommand(fixture.session(), fixture.key(), { { changed, QStringLiteral("x") } }, nullptr, &errorText));
    QVERIFY(!errorText.isEmpty());

    // A part beyond the text and a text object, which does not exist
    PDFContentTextSearchPart beyond = matches[0].parts[0];
    beyond.textStart = 100;
    QVERIFY(!Search::createReplaceCommand(fixture.session(), fixture.key(), { { beyond, QStringLiteral("x") } }, nullptr, nullptr));
    PDFContentTextSearchPart gone = matches[0].parts[0];
    gone.textObject = PDFContentNodeId{ 999999 };
    QVERIFY(!Search::createReplaceCommand(fixture.session(), fixture.key(), { { gone, QStringLiteral("x") } }, nullptr, nullptr));
}

void ContentSearchTest::replaceAllIsOneStep()
{
    // Two matches in two objects and two in one object: Replace All is one macro of the undo stack; undo gives back
    // every text
    ContentSearchFixture fixture(QByteArrayLiteral("BT /F1 10 Tf 10 100 Td (revenue one revenue) Tj ET\n"
                                                   "BT /F1 10 Tf 10 50 Td (two revenue) Tj ET\n"));
    QVERIFY(fixture.container());
    QVERIFY(fixture.hasTextModel());

    const std::vector<PDFContentTextSearchMatch> matches = Search::find(*fixture.container(), QStringLiteral("revenue"), PDFContentTextSearchOptions());
    QCOMPARE(matches.size(), size_t(3));

    QVERIFY(Search::createReplaceCommand(fixture.session(), fixture.key(), { { matches.front().parts.front(), QStringLiteral("x") } }, nullptr, nullptr));

    // Every part in the order of getReplacementOrder finds its text still in place (a part replaced first would move it)
    PDFContentUndoStack* stack = fixture.session()->getUndoStack();
    const size_t countBefore = stack->getCount();
    stack->beginMacro(QStringLiteral("Replace All"));
    for (const auto& item : Search::getReplacementOrder(matches, QStringLiteral("sales")))
    {
        QString errorText;
        const PDFContentCommandPointer command = Search::createReplaceCommand(fixture.session(), fixture.key(), { item }, nullptr, &errorText);
        QVERIFY2(command, qPrintable(errorText));
        QVERIFY2(fixture.session()->execute(command, &errorText), qPrintable(errorText));
    }
    stack->endMacro();

    QCOMPARE(fixture.model(0).getText(), QStringLiteral("sales one sales"));
    QCOMPARE(fixture.model(1).getText(), QStringLiteral("two sales"));
    QCOMPARE(stack->getCount(), countBefore + 1);

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model(0).getText(), QStringLiteral("revenue one revenue"));
    QCOMPARE(fixture.model(1).getText(), QStringLiteral("two revenue"));
    QVERIFY(!stack->canUndo() || stack->getPosition() == countBefore);
}

QTEST_MAIN(ContentSearchTest)

#include "tst_contentsearchtest.moc"
