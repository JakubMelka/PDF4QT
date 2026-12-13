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

// Edit Content, stage E2, package P21: the text model, the canonical rewriting of a text object, typing, the
// fallback fonts and the commands of the text (GUI_overhaul/edit_tool/zadani_jadro.md 4.7, zadani.md 12.4,
// zadani_overeni.md chapter 8, the row of UnitTestsContentText).
//
// The expected values are written by hand from ISO 32000-2 (9.4.4: tx = ((w0 - Tj / 1000) x Tfs + Tc + Tw) x Th,
// Tw only for the single-byte code 32) and from the widths of the test fonts of contenttestdocuments.h (/F1: space
// 300, A 700, B 650, the codes 33 ... 64 500) and of the AFM files (Helvetica: space 278, A 667), never taken from
// a run. A position "after a reading of the written content" is the position the tree builder of the core gives
// for the content the document writer has written (PDFContentDocumentWriter::writePagePreview).

#include "contenttestfonts.h"

#include "pdfcontentcommands_text.h"
#include "pdfcontentdisplay.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfonts.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontenttext.h"
#include "pdfcontenttextwriter.h"
#include "pdfdocumentbuilder.h"

#include "contenttestdocuments.h"

#include <QElapsedTimer>
#include <QFont>
#include <QFontDatabase>
#include <QPainterPath>
#include <QProcess>
#include <QRawFont>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>
#include <memory>

using namespace pdf;
using pdftest::ContentTestDocuments;

/// A session over a document of the test with its page loaded
class ContentTextFixture : public pdftest::ContentSessionFixture
{
public:
    explicit ContentTextFixture(const PDFDocument& document) :
        ContentSessionFixture(document),
        m_isLoaded(loadContainer(m_session->getPageKey(0)))
    {

    }

    explicit ContentTextFixture(QByteArray content) :
        ContentTextFixture(ContentTestDocuments::createFontsDocument(std::move(content)))
    {

    }

    bool isLoaded() const { return m_isLoaded; }
    PDFContentContainerKey page() const { return m_session->getPageKey(0); }
    PDFContentContainerPointer container() const { return m_session->getContainer(page()); }

    /// The nodes of a kind in the order of the tree
    std::vector<PDFContentNodeId> nodes(PDFContentNodeKind kind) const { return getNodeIds(page(), kind); }

    PDFContentNodeReference text(size_t index = 0) const
    {
        const std::vector<PDFContentNodeId> texts = nodes(PDFContentNodeKind::TextObject);
        return index < texts.size() ? PDFContentNodeReference{ page(), texts[index] } : PDFContentNodeReference();
    }

    PDFContentTextModel model(size_t index = 0) const { return PDFContentTextCommands::getModel(m_session.get(), text(index)); }

    /// Stage E7: the document of createFontsDocument, whose /F1 has the /FontFamily of the variable family of
    /// contenttestfonts.h (registered here) - a character typed into its text, which /F1 has no code for, goes to a
    /// Type 3 fallback font on every machine (the embedding refuses a variable font: pdfcontentfontembedding.h,
    /// contract 2); the rows about the Type 3 fallback fonts keep their subject with it
    static PDFDocument createType3FallbackDocument(QByteArray content)
    {
        if (!pdftest::ContentTestFonts::registerVariableFamily())
        {
            return PDFDocument();
        }

        return ContentTestDocuments::createDocument(std::move(content), [](PDFDocumentBuilder* builder)
        {
            PDFDictionaryBuilder resources = ContentTestDocuments::createFontResources(builder);
            const PDFObject font = builder->getObject(resources.get("Font").getDictionary()->get("F1"));
            const PDFObject descriptor = font.getDictionary()->get("FontDescriptor");
            PDFDictionaryBuilder changed(*builder->getObject(descriptor).getDictionary());
            changed.setEntry(PDFInplaceOrMemoryString("FontFamily"), PDFObject::createString(pdftest::ContentTestFonts::getVariableFamily().toUtf8()));
            builder->setObject(descriptor.getReference(), PDFObject::createDictionary(std::move(changed)));
            return resources;
        });
    }

    /// The document written from the snapshot of the session (the preview of the page)
    std::unique_ptr<ContentTextFixture> reread(PDFContentWriteResult* result = nullptr) const
    {
        const PDFDocumentPointer written = writePagePreview(result);
        return written ? std::make_unique<ContentTextFixture>(*written) : nullptr;
    }

private:
    bool m_isLoaded = false;
};

class ContentTextTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void modelPositionsByWidths();
    void modelPositionsOfStandardFontByAfm();
    void editabilityOfTexts();
    void caretHitWordsAndText();
    void rewriteKeepsPositionsOfUntouchedGlyphs();
    void oneShowPerLineAndRun();
    void endStateEqualsLeak();
    void typingIntoSimpleFont();
    void typingIntoType0Font();
    void glyphMissingInProgramGoesToFallback();
    void fallbackFontObjects();
    void characterWithoutFontFailsPage();
    void enterSplitsLine();
    void wrapAndAlignment();
    void undoMergesByWords();
    void refusedCharacters();
    void glyphUnicodeOutsideOfBmpAndCompleteMap();
    void glyphUnicodeOfType0Font();
    void actualTextOfWrap();
    void convertToPathsAddsSpan();
    void renderingModeRefusedForType3();
    void splitAndMergeTexts();
    void setTextPropertiesOfRange();
    void addText();
    void embeddingPermission();
    void jsonOfCommands();
    void longLine();
    void untouchedTextKeepsOperations();
    void clippingTextRewrittenInPlace();
    void wordSpacingOnlyForSingleByteSpace();
    void codeWithoutGlyphGoesToFallback();
    void rightToLeftTextRefused();
    void jsonRoundTripOfEveryType();
    void refusalsWithTheirTexts();
    void hugeToUnicodeRange();
    void cyclicEncoding();
    void enterAndTypingAfterIt();
    void displayOfFallbackGlyph();
    void textCommandsWithoutSystemFont();
    void lineSpacingSetsLeadingAndPitch();
    void joinLinesIsInverseOfEnter();
    void manyRunsAndWrapsCost();
    void hardLineEndWithWrap();
    void hardLineEndOfOtherContent();
    void showOperatorsKeepPositions_data();
    void showOperatorsKeepPositions();
    void propertyChangeKeepsGapsInLine();
    void fontChangeInsideLine();
    void insertedLinesAtOnce();
    void insertedLinesCost();
    void unusualFontsKeepPositions();
    void documentType3FontIsNoFallback();

private:
    /// A glyph item of the font /F1 of the fonts document (ContentTestDocuments::addSimpleFontObject) in a run, its
    /// width by hand from simpleFontWidth (thousandths of the text space unit)
    static PDFContentTextModelItem createF1Glyph(size_t run, char code)
    {
        PDFContentTextModelItem item;
        item.kind = PDFContentTextModelItem::Kind::Glyph;
        item.codeBytes = QByteArray(1, code);
        item.code = static_cast<unsigned char>(code);
        item.cid = item.code;
        item.text = QString(QChar::fromLatin1(code));
        item.width = ContentTestDocuments::simpleFontWidth(code) * 0.001;
        item.isWordSpace = code == ' ';
        item.hasOutline = true;
        item.run = run;
        return item;
    }

    /// The smallest time of \p repeats calls of \p function, in nanoseconds
    static qint64 measure(int repeats, const std::function<void()>& function)
    {
        qint64 best = std::numeric_limits<qint64>::max();
        for (int i = 0; i < repeats; ++i)
        {
            QElapsedTimer timer;
            timer.start();
            function();
            best = std::min(best, timer.nsecsElapsed());
        }
        return std::max<qint64>(best, 1);
    }

    /// The factor of the time limits (PDF4QT_TEST_TIMEOUT_FACTOR, at least 1)
    static qint64 timeFactor() { return qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")); }

    /// The text matrices of the glyphs of the text shows of a container as the tree builder laid
    /// them out (PDFContentNode::Data::textItems: the layout of ISO 32000-2, 9.4.4 of stage E0, not
    /// the model of this package)
    static std::vector<QTransform> treeMatrices(const ContentTextFixture& fixture)
    {
        std::vector<QTransform> result;
        for (const PDFContentNodeId id : fixture.nodes(PDFContentNodeKind::TextShow))
        {
            for (const PDFContentTextItem& item : fixture.container()->getNode(id)->getData().textItems)
            {
                if (item.kind == PDFContentTextItem::Kind::Glyph)
                {
                    result.push_back(item.textMatrix);
                }
            }
        }
        return result;
    }

    /// A simple font (Type 1, Helvetica, not embedded) with /FirstChar 65 /LastChar 66 /Widths
    /// [700 650] and a /ToUnicode of one entry
    static PDFObject addToUnicodeFont(PDFDocumentBuilder* builder, const QByteArray& entry)
    {
        const QByteArray toUnicode = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CMapName /Test def\n/CMapType 2 def\n"
                                     "1 begincodespacerange\n<00> <FF>\nendcodespacerange\n" + entry + "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
        return ContentTestDocuments::addObject(builder, ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                                                        { "Subtype", PDFObject::createName("Type1") },
                                                                                                        { "BaseFont", PDFObject::createName("Helvetica") },
                                                                                                        { "FirstChar", PDFObject::createInteger(65) },
                                                                                                        { "LastChar", PDFObject::createInteger(66) },
                                                                                                        { "Widths", ContentTestDocuments::createIntegerArrayObject({ 700, 650 }) },
                                                                                                        { "Encoding", PDFObject::createName("WinAnsiEncoding") },
                                                                                                        { "ToUnicode", ContentTestDocuments::addStreamObject(builder, {}, toUnicode) } }));
    }

    static PDFDocument createFontDocument(QByteArray content, const std::function<PDFObject(PDFDocumentBuilder*)>& createFont)
    {
        return ContentTestDocuments::createDocument(std::move(content), [&createFont](PDFDocumentBuilder* builder)
        {
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("Font"), ContentTestDocuments::createDictionaryObject({ { "X", createFont(builder) } }));
            return resources;
        });
    }

    static bool isNear(PDFReal value, PDFReal expected) { return std::abs(value - expected) <= 0.001; }
    static bool isAt(const QTransform& matrix, PDFReal x, PDFReal y) { return isNear(matrix.dx(), x) && isNear(matrix.dy(), y); }

    /// The text matrices of the glyphs of a model
    static std::vector<QTransform> glyphMatrices(const PDFContentTextModel& model)
    {
        std::vector<QTransform> result;
        for (const PDFContentTextModelItem& item : model.getItems())
        {
            if (item.isGlyph())
            {
                result.push_back(item.textMatrix);
            }
        }
        return result;
    }
};

void ContentTextTest::modelPositionsByWidths()
{
    // /F1 at 10, Tm 1 0 0 1 20 30: A at 20 (tx 7), B at 27 (tx 6.5), the number -500 moves by 5
    // (ISO 32000-2, 9.4.4: -(-500) / 1000 x 10), C (code 67, /Differences /Euro, width 600) at 38.5
    ContentTextFixture fixture("BT /F1 10 Tf 1 0 0 1 20 30 Tm [(AB) -500 (C)] TJ ET");
    QVERIFY(fixture.isLoaded());

    const PDFContentTextModel model = fixture.model();
    QVERIFY(model.isValid());
    QVERIFY(model.isEditable());
    QCOMPARE(model.getItemCount(), size_t(4));
    QCOMPARE(model.getGlyphCount(), size_t(3));

    const std::vector<PDFContentTextModelItem>& items = model.getItems();
    QVERIFY(isAt(items[0].textMatrix, 20, 30));
    QVERIFY(isNear(items[0].advance, 7.0));
    QVERIFY(isAt(items[1].textMatrix, 27, 30));
    QVERIFY(isNear(items[1].advance, 6.5));
    QCOMPARE(items[2].kind, PDFContentTextModelItem::Kind::Spacer);
    QVERIFY(isNear(items[2].advance, 5.0));
    QVERIFY(isAt(items[3].textMatrix, 38.5, 30));
    QCOMPARE(items[3].text, QString(QChar(0x20AC)));
    QCOMPARE(model.getLines().size(), size_t(1));

    // The spacer moves by 5, which is at least a quarter of the font size: one space of the text
    QCOMPARE(model.getText(), QString("AB ") + QChar(0x20AC));
    const std::vector<size_t> textItems = model.getTextItems();
    QCOMPARE(textItems, (std::vector<size_t>{ 0, 1, 2, 3 }));

    // A jump of Td along the base line is a spacer too: B starts at 27 + 3 = 30
    ContentTextFixture jump("BT /F1 10 Tf 20 30 Td (A) Tj 10 0 Td (B) Tj ET");
    const PDFContentTextModel jumpModel = jump.model();
    QCOMPARE(jumpModel.getItemCount(), size_t(3));
    QCOMPARE(jumpModel.getItems()[1].kind, PDFContentTextModelItem::Kind::Spacer);
    QVERIFY(isNear(jumpModel.getItems()[1].advance, 3.0));
    QVERIFY(isAt(jumpModel.getItems()[2].textMatrix, 30, 30));
}

void ContentTextTest::modelPositionsOfStandardFontByAfm()
{
    // Helvetica without /Widths (zadani.md 12.4): the widths of the AFM file - A 667, space 278.
    // (A A) at 10: A at 0, space at 6.67, A at 9.45; the text is editable.
    const PDFDocument document = ContentTestDocuments::createDocument("BT /H 10 Tf (A A) Tj (A) Tj ET", [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), ContentTestDocuments::createDictionaryObject({ { "H", ContentTestDocuments::addStandardFontObject(builder, "Helvetica") } }));
        return resources;
    });
    ContentTextFixture fixture(document);
    QVERIFY(fixture.isLoaded());

    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getEditability(), PDFContentTextEditability::Editable);
    QVERIFY(model.getRuns().front().usesStandardMetrics);
    const std::vector<QTransform> matrices = glyphMatrices(model);
    QCOMPARE(matrices.size(), size_t(4));
    QVERIFY(isAt(matrices[0], 0, 0));
    QVERIFY(isAt(matrices[1], 6.67, 0));
    QVERIFY(isAt(matrices[2], 9.45, 0));

    // The second show continues where the model's first one ended (16.12), not where the tree
    // builder put it without widths
    QVERIFY(isAt(matrices[3], 16.12, 0));

    // After an edit (a B typed at the end, B 667) the written content reads back at the positions
    // of the standard: the reader knows the widths of Helvetica
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 4, 0, QStringLiteral("B"), std::nullopt)));
    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    const std::vector<QTransform> rereadMatrices = glyphMatrices(reread->model());
    QCOMPARE(rereadMatrices.size(), size_t(5));
    QVERIFY(isAt(rereadMatrices[3], 16.12, 0));
    QVERIFY(isAt(rereadMatrices[4], 22.79, 0));
}

void ContentTextTest::editabilityOfTexts()
{
    // A code of Helvetica without a glyph name (the code 1 has no character in WinAnsiEncoding,
    // ISO 32000-2, Annex D.2): no width
    const PDFDocument document = ContentTestDocuments::createDocument("BT /H 10 Tf (A\x01) Tj ET", [](PDFDocumentBuilder* builder)
    {
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), ContentTestDocuments::createDictionaryObject({ { "H", ContentTestDocuments::addStandardFontObject(builder, "Helvetica") } }));
        return resources;
    });
    ContentTextFixture noWidths(document);
    QCOMPARE(noWidths.model().getEditability(), PDFContentTextEditability::NoWidths);
    QVERIFY(!PDFContentTextModel::getEditabilityText(PDFContentTextEditability::NoWidths).isEmpty());

    // Typing is refused with the reason
    QString errorText;
    QVERIFY(!noWidths.execute(PDFContentTextCommands::createReplaceText(noWidths.text(), 0, 0, QStringLiteral("A"), std::nullopt), &errorText));
    QCOMPARE(errorText, PDFContentTextModel::getEditabilityText(PDFContentTextEditability::NoWidths));

    // A font of the vertical writing mode
    ContentTextFixture vertical("BT /FV 10 Tf <00410042> Tj ET");
    QCOMPARE(vertical.model().getEditability(), PDFContentTextEditability::Vertical);

    // A text without ET
    ContentTextFixture unclosed("BT /F1 10 Tf (AB) Tj");
    QCOMPARE(unclosed.model().getEditability(), PDFContentTextEditability::NotClosed);

    // A marked point inside of the text: the model does not rewrite it
    ContentTextFixture point("BT /F1 10 Tf (A) Tj /X MP (B) Tj ET");
    QCOMPARE(point.model().getEditability(), PDFContentTextEditability::UnknownContent);

    // Not a text
    ContentTextFixture path("0 0 10 10 re f");
    const PDFContentTextModel empty = PDFContentTextModel::create(*path.container(), path.nodes(PDFContentNodeKind::Path).front());
    QVERIFY(!empty.isValid());
    QCOMPARE(empty.getEditability(), PDFContentTextEditability::NotText);
}

void ContentTextTest::caretHitWordsAndText()
{
    // Two lines of /F1 10: "AB A" at (0, 100), "BA" at (0, 80)
    ContentTextFixture fixture("BT /F1 10 Tf 0 100 Td (AB A) Tj 0 -20 Td (BA) Tj ET");
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getLines().size(), size_t(2));
    QCOMPARE(model.getItemCount(), size_t(6));
    QCOMPARE(model.getText(), QStringLiteral("AB A\nBA"));

    // The caret behind B (position 2) is at x 13.5, from the descent -2.07 to the ascent 7.18 of
    // the font descriptor (-207, 718) at the size 10
    const QLineF caret = model.getCaretLine(2);
    QVERIFY(isNear(caret.x1(), 13.5));
    QVERIFY(isNear(caret.y1(), 100 - 2.07));
    QVERIFY(isNear(caret.y2(), 100 + 7.18));

    // The position 4 is the end of the first line (behind A at 16.5 + 7) and the start of the second
    QVERIFY(isNear(model.getCaretLine(4).x1(), 23.5));
    QVERIFY(isNear(model.getCaretLine(4, true).y1(), 80 - 2.07));
    QCOMPARE(model.getLineOfPosition(4), size_t(0));
    QCOMPARE(model.getLineStart(5), size_t(4));
    QCOMPARE(model.getLineEnd(1), size_t(4));

    // A click near x 12 on the first line is nearest to the boundary at 13.5 (behind B); on the
    // second line near x 1 at the position 4
    QCOMPARE(model.hitTest(QPointF(12, 101)), size_t(2));
    QCOMPARE(model.hitTest(QPointF(1, 79)), size_t(4));
    QCOMPARE(model.getItemAt(QPointF(3, 101)), std::optional<size_t>(0));

    // Words: "AB" and "A" on the first line, "BA" on the second
    QCOMPARE(model.getWordAt(1), std::make_pair(size_t(0), size_t(2)));
    QCOMPARE(model.getNextWordEnd(2), size_t(4));
    QCOMPARE(model.getPreviousWordStart(4), size_t(3));
    QCOMPARE(model.getNextWordEnd(4), size_t(6));

    // The state of a range for the card
    const PDFContentTextRangeState state = model.getRangeState(0, 6);
    QCOMPARE(state.glyphCount, size_t(6));
    QCOMPARE(state.fontSize, std::optional<PDFReal>(10.0));
    QCOMPARE(state.fontName, std::optional<QString>(QStringLiteral("Helvetica")));
    QVERIFY(!state.hasType3);
}

void ContentTextTest::rewriteKeepsPositionsOfUntouchedGlyphs()
{
    // Tc 2, Tw 3, Tz 50 (Th 0.5). Line 1 at (100, 100): A tx (7 + 2) x 0.5 = 4.5, the space (code
    // 32, width 300) (3 + 2 + 3) x 0.5 = 4, B at 108.5. Line 2 at (100, 80): C (600) at 100, tx 4;
    // D (550) at 104, tx 3.75. A typed behind D is at 107.75.
    ContentTextFixture fixture("BT /F1 10 Tf 2 Tc 3 Tw 50 Tz 100 100 Td (A B) Tj 0 -20 Td (CD) Tj ET");
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getItemCount(), size_t(5));

    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 5, 0, QStringLiteral("A"), std::nullopt)));

    // The model of the session, the content read back and the layout of the tree builder of that
    // content (stage E0, independent of the model) give the same positions by the standard
    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    for (const std::vector<QTransform>& matrices : { glyphMatrices(fixture.model()), glyphMatrices(reread->model()), treeMatrices(*reread) })
    {
        QCOMPARE(matrices.size(), size_t(6));
        QVERIFY(isAt(matrices[0], 100, 100));
        QVERIFY(isAt(matrices[1], 104.5, 100));
        QVERIFY(isAt(matrices[2], 108.5, 100));
        QVERIFY(isAt(matrices[3], 100, 80));
        QVERIFY(isAt(matrices[4], 104, 80));
        QVERIFY(isAt(matrices[5], 107.75, 80));
    }
    QCOMPARE(reread->model().getText(), QStringLiteral("A B\n") + QChar(0x20AC) + QStringLiteral(" A"));

    // TJ numbers, a rise and a scaled text matrix: the untouched glyphs keep their places. Tm
    // [2 0 0 2 10 10]: A at 10 (text space 0), the number -250 moves by 2.5 x 2, B (code 66, 650)
    // at text space 7 + 2.5 = 9.5 -> 10 + 19 = 29; the typed A behind B at 9.5 + 6.5 = 16 -> 42
    ContentTextFixture scaled("BT /F1 10 Tf 3 Ts 2 0 0 2 10 10 Tm [(A) -250 (B)] TJ ET");
    QVERIFY(scaled.execute(PDFContentTextCommands::createReplaceText(scaled.text(), 3, 0, QStringLiteral("A"), std::nullopt)));
    const std::unique_ptr<ContentTextFixture> scaledReread = scaled.reread();
    const std::vector<QTransform> tree = treeMatrices(*scaledReread);
    QCOMPARE(tree.size(), size_t(3));
    QVERIFY(isAt(tree[0], 10, 10));
    QVERIFY(isAt(tree[1], 29, 10));
    QVERIFY(isAt(tree[2], 42, 10));
    QCOMPARE(scaledReread->model().getRangeState(0, 3).rise, std::optional<PDFReal>(3.0));
}

void ContentTextTest::oneShowPerLineAndRun()
{
    // Three shows on one line in one state are one TJ after the rewrite; a change of the font in
    // the line (/F2 in the middle) is a new Tf and a new TJ; the second line is one more
    ContentTextFixture fixture("BT /F1 10 Tf 0 100 Td (A) Tj (B) Tj /F2 10 Tf (B) Tj /F1 10 Tf (A) Tj 0 -20 Td (AB) Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 0, 0, QStringLiteral("A"), std::nullopt)));

    const PDFContentTextModel model = fixture.model();
    const PDFContentTextWriteResult result = PDFContentTextWriter::write(*fixture.container(), model);
    QVERIFY(result.isSuccess);
    QCOMPARE(result.showCount, size_t(4));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextShow).size(), size_t(4));

    // The bytes: one Tf per change of the font (/F1 at the start - the page sets no font before
    // BT -, /F2, /F1 again), no Tf where it does not change (the second line)
    PDFContentResources resources = fixture.container()->getResources();
    QString errorText;
    const QByteArray bytes = PDFContentTextWriter::toBytes(result, &resources, &errorText);
    QVERIFY2(!bytes.isEmpty(), qPrintable(errorText));
    QCOMPARE(bytes.count(" Tf"), qsizetype(3));
    QCOMPARE(bytes.count("TJ"), qsizetype(4));
    QVERIFY(bytes.startsWith("BT"));
    QVERIFY(bytes.trimmed().endsWith("ET"));
}

void ContentTextTest::endStateEqualsLeak()
{
    // The text leaves the red fill color and Tc 2 behind (ISO 32000-2, 9.3.1: the text state
    // outside of BT ... ET); the path behind it is red, and so is it after the text is rewritten
    // (R-3). The text begins in black: the new show of the text sets red again.
    ContentTextFixture fixture("BT /F1 10 Tf 1 0 0 rg 2 Tc (AB) Tj ET 0 0 10 10 re f");
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 0, QStringLiteral("A"), std::nullopt)));

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    const std::vector<PDFContentNodeId> paths = reread->nodes(PDFContentNodeKind::Path);
    QCOMPARE(paths.size(), size_t(1));
    const PDFContentNodePointer path = reread->container()->getNode(paths.front());
    QCOMPARE(path->getState()->getState().getFillColor(), QColor(Qt::red));
    QCOMPARE(path->getState()->getState().getTextCharacterSpacing(), 2.0);

    // The glyphs of the text are red too
    const PDFContentTextModel model = reread->model();
    QCOMPARE(model.getRangeState(0, 3).fillColor, std::optional<QColor>(QColor(Qt::red)));

    // The red color is set behind the last show of the text: no glyph is red, the leak is - the
    // rewrite sets it at its end, so the path behind stays red
    ContentTextFixture trailing("BT /F1 10 Tf (AB) Tj 1 0 0 rg ET 0 0 10 10 re f");
    QVERIFY(trailing.execute(PDFContentTextCommands::createReplaceText(trailing.text(), 2, 0, QStringLiteral("A"), std::nullopt)));
    const std::unique_ptr<ContentTextFixture> trailingReread = trailing.reread();
    const PDFContentNodePointer trailingPath = trailingReread->container()->getNode(trailingReread->nodes(PDFContentNodeKind::Path).front());
    QCOMPARE(trailingPath->getState()->getState().getFillColor(), QColor(Qt::red));
    QCOMPARE(trailingReread->model().getRangeState(0, 3).fillColor, std::optional<QColor>(QColor(Qt::black)));
}

void ContentTextTest::typingIntoSimpleFont()
{
    // Step 1: A is a code of /F1 with its glyph and its width; the Euro (code 67 by /Differences)
    // too - it decodes back to the same character
    ContentTextFixture fixture("BT /F1 10 Tf 20 30 Td (AB) Tj ET");
    const QString euro(QChar(0x20AC));
    const std::vector<PDFContentTextEncoding> encodings = PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 1, QStringLiteral("A") + euro);
    QCOMPARE(encodings, (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::Font, PDFContentTextEncoding::Font }));

    // Inserted between A and B: B moves by the advances of the new glyphs (7 + 6), nothing else moves
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QStringLiteral("A") + euro, std::nullopt)));
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), QStringLiteral("AA") + euro + QStringLiteral("B"));
    QCOMPARE(model.getItems()[2].codeBytes, QByteArray("C"));
    const std::vector<QTransform> matrices = glyphMatrices(model);
    QVERIFY(isAt(matrices[0], 20, 30));
    QVERIFY(isAt(matrices[1], 27, 30));
    QVERIFY(isAt(matrices[2], 34, 30));
    QVERIFY(isAt(matrices[3], 40, 30));
    QCOMPARE(model.getRuns().size(), size_t(1));

    // A deletion moves the rest of the line back: B at 27 after the two new glyphs are gone
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 2, QString(), std::nullopt)));
    QVERIFY(isAt(glyphMatrices(fixture.model())[1], 27, 30));
    QCOMPARE(fixture.model().getText(), QStringLiteral("AB"));
}

void ContentTextTest::typingIntoType0Font()
{
    // /F0 (Identity-H, /W: A 700, B 650; /ToUnicode <0042> -> B): B is the code <0042> of two bytes
    ContentTextFixture fixture("BT /F0 10 Tf 0 0 Td <0041> Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QStringLiteral("B"), std::nullopt)));

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    const PDFContentTextModel model = reread->model();
    QCOMPARE(model.getText(), QStringLiteral("AB"));
    QCOMPARE(model.getItems()[1].codeBytes, QByteArray("\x00\x42", 2));
    QVERIFY(isAt(glyphMatrices(model)[1], 7, 0));
}

void ContentTextTest::glyphMissingInProgramGoesToFallback()
{
    // /T3 has a glyph procedure of the code 32, /TN only its width: a space typed into /TN goes to
    // a fallback font (condition 2 of step 1), into /T3 it stays in the font
    ContentTextFixture plain("BT /T3 10 Tf (A) Tj ET");
    QCOMPARE(PDFContentTextCommands::classifyText(plain.session(), plain.text(), 1, QStringLiteral(" ")), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::Font }));

    ContentTextFixture missing("BT /TN 10 Tf (A) Tj ET");
    const PDFContentTextModel model = missing.model();
    QVERIFY(!model.getRuns().empty());
    QVERIFY(model.encodeInRun(0, U' ').isEmpty());
    QVERIFY(!model.encodeInRun(0, U'A').isEmpty());
    QCOMPARE(PDFContentTextCommands::classifyText(missing.session(), missing.text(), 1, QStringLiteral(" ")), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::Fallback }));
}

void ContentTextTest::fallbackFontObjects()
{
    // The Cyrillic letter Zhe is no code of /F1 (WinAnsiEncoding): a fallback font of the session
    // (a Type 3 font, QE.1), a new state run, the first code 33, a /ToUnicode with <21> -> <0416>. Stage E7: /F1 names
    // the variable family, which stays Type 3 (ContentTextFixture::createType3FallbackDocument)
    ContentTextFixture fixture(ContentTextFixture::createType3FallbackDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET"));
    const QString zhe(QChar(0x0416));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, zhe + zhe, std::nullopt)));

    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), QStringLiteral("A") + zhe + zhe);
    QVERIFY2(!model.getItems()[1].isWithoutFont, "no font of the system has the letter");
    QCOMPARE(model.getRuns().size(), size_t(2));
    const PDFContentTextModelItem& item = model.getItems()[1];
    QCOMPARE(item.codeBytes, QByteArray("!"));
    QCOMPARE(model.getItems()[2].codeBytes, QByteArray("!"));
    const PDFContentTextRun& run = model.getRuns()[item.run];
    QVERIFY(run.isFallback);
    QVERIFY(run.isType3);
    QVERIFY(model.getRangeState(1, 1).hasType3);

    // The font object: /Subtype /Type3, /FirstChar 33, /LastChar 33, /FontMatrix 0.001, the
    // ToUnicode maps the code 0x21 to U+0416
    const PDFObject fontObject = fixture.session()->getNewObject(run.fontObject.getReference());
    QVERIFY(fontObject.isDictionary());
    const PDFDictionary* dictionary = fontObject.getDictionary();
    QCOMPARE(dictionary->get("Subtype"), PDFObject::createName("Type3"));
    QCOMPARE(dictionary->get("FirstChar"), PDFObject::createInteger(33));
    QCOMPARE(dictionary->get("LastChar"), PDFObject::createInteger(33));
    const PDFObject toUnicode = fixture.session()->getNewObject(dictionary->get("ToUnicode").getReference());
    QVERIFY(toUnicode.isStream());
    QVERIFY(toUnicode.getStream()->getContent()->contains("<21> <0416>"));

    // A second character of the same request: the same font, a new version with both glyphs
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 3, 0, QString(QChar(0x0414)), std::nullopt)));
    const PDFContentTextModel second = fixture.model();
    QCOMPARE(second.getItems()[3].codeBytes, QByteArray("\""));
    const PDFContentTextRun& secondRun = second.getRuns()[second.getItems()[3].run];
    QVERIFY(secondRun.fontObject != run.fontObject);
    const PDFObject secondFont = fixture.session()->getNewObject(secondRun.fontObject.getReference());
    QCOMPARE(secondFont.getDictionary()->get("LastChar"), PDFObject::createInteger(34));

    // Every fallback glyph of the text names the newest version (one font per text)
    QCOMPARE(second.getRuns()[second.getItems()[1].run].fontObject, secondRun.fontObject);

    // The written page reads back with the text
    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    QCOMPARE(reread->model().getText(), QStringLiteral("A") + zhe + zhe + QChar(0x0414));
}

void ContentTextTest::characterWithoutFontFailsPage()
{
    // A character of the private use plane 16, which no font of the system has: step 3 - the glyph
    // stays in the model, the page is not written
    ContentTextFixture fixture("BT /F1 10 Tf (A) Tj ET");
    const char32_t codePoint = 0x10FFFD;
    const QString text = QString::fromUcs4(&codePoint, 1);
    QCOMPARE(PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 1, text), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::WithoutFont }));

    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, text, std::nullopt)));
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getItemCount(), size_t(2));
    QVERIFY(model.getItems()[1].isWithoutFont);
    QVERIFY(model.getRangeState(0, 2).hasGlyphWithoutFont);

    PDFContentWriteResult result;
    fixture.reread(&result);
    QCOMPARE(result.status, PDFContentWriteResult::Status::PageErrors);
    QVERIFY(result.errors.count(0));

    // The error of its own (FX4 item 2): one error of the page, named by the text object (the object of the tool GUI's
    // "Page N - <object>: text"), what and what to do - not the error of a node, which cannot be restyled as a whole
    QCOMPARE(result.errors.at(0).size(), size_t(1));
    const PDFContentWriteError& error = result.errors.at(0).front();
    QVERIFY(error.container == fixture.page());
    QVERIFY(error.nodeId == fixture.text().node);
    QCOMPARE(error.text, QString(QChar(0x201C)).prepend(QStringLiteral("No font contains the character ")) + text +
                         QChar(0x201D) + QStringLiteral(", so it cannot be written. Select it and choose another font in the Text card, or delete it."));

    // Removed again, the page is written
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QString(), std::nullopt)));
    fixture.reread(&result);
    QCOMPARE(result.status, PDFContentWriteResult::Status::Success);
}

void ContentTextTest::enterSplitsLine()
{
    // "AB" at (20, 30) and "A" at (20, 10) in /F1 10, TL 0: Enter between A and B puts B on a new
    // line at (20, 18) (1.2 x 10 below), the line behind moves down by 12 to (20, -2)
    ContentTextFixture fixture("BT /F1 10 Tf 20 30 Td (AB) Tj 0 -20 Td (A) Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QStringLiteral("\n"), std::nullopt)));

    for (const PDFContentTextModel& model : { fixture.model(), fixture.reread()->model() })
    {
        const std::vector<QTransform> matrices = glyphMatrices(model);
        QCOMPARE(matrices.size(), size_t(3));
        QVERIFY(isAt(matrices[0], 20, 30));
        QVERIFY(isAt(matrices[1], 20, 18));
        QVERIFY(isAt(matrices[2], 20, -2));
    }

    // TL 15 is the leading of Enter; a character typed after Enter starts the new line
    ContentTextFixture leading("BT /F1 10 Tf 15 TL 20 30 Td (AB) Tj ET");
    QVERIFY(leading.execute(PDFContentTextCommands::createReplaceText(leading.text(), 2, 0, QStringLiteral("\nA"), std::nullopt)));
    const std::vector<QTransform> matrices = glyphMatrices(leading.reread()->model());
    QCOMPARE(matrices.size(), size_t(3));
    QVERIFY(isAt(matrices[2], 20, 15));
}

void ContentTextTest::wrapAndAlignment()
{
    // "AB AB AB" in /F1 10 at (0, 100): AB 13.5, the space 3. Width 30: the first line takes
    // "AB AB " (visible 30), "AB" goes to the second line 12 below (1.2 x 10)
    for (const auto& [alignment, secondX] : { std::make_pair(PDFContentTextAlignment::Left, 0.0),
                                              std::make_pair(PDFContentTextAlignment::Center, 8.25),
                                              std::make_pair(PDFContentTextAlignment::Right, 16.5) })
    {
        ContentTextFixture fixture("BT /F1 10 Tf 0 100 Td (AB AB AB) Tj ET");
        PDFContentTextProperties properties;
        properties.wrap = PDFContentTextWrapOptions{ true, 30.0, alignment };
        QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 8, properties)));

        const PDFContentTextModel model = fixture.reread()->model();
        QCOMPARE(model.getLines().size(), size_t(2));
        const std::vector<QTransform> matrices = glyphMatrices(model);
        QCOMPARE(matrices.size(), size_t(8));
        QVERIFY(isAt(matrices[0], 0, 100));
        QVERIFY(isAt(matrices[3], 16.5, 100));
        QVERIFY(isAt(matrices[6], secondX, 88));
    }

    // A wrapped text breaks again when it is typed into: "A " in front makes the first line
    // "A AB " and pushes the second AB down
    ContentTextFixture typed("BT /F1 10 Tf 0 100 Td (AB AB AB) Tj ET");
    const PDFContentTextWrapOptions wrap{ true, 30.0, PDFContentTextAlignment::Left };
    QVERIFY(typed.execute(PDFContentTextCommands::createReplaceText(typed.text(), 0, 0, QStringLiteral("A "), wrap)));
    const PDFContentTextModel model = typed.model();
    QCOMPARE(model.getText(), QStringLiteral("A AB \nAB AB"));
}

void ContentTextTest::undoMergesByWords()
{
    // "A", "B", " " typed behind AB merge into one step (a word and its space); the next "A" after
    // the space is a new step (zadani_gui.md 4.17)
    ContentTextFixture fixture("BT /F1 10 Tf (AB) Tj ET");
    size_t position = 2;
    for (const QString& character : { QStringLiteral("A"), QStringLiteral("B"), QStringLiteral(" "), QStringLiteral("A") })
    {
        QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), position++, 0, character, std::nullopt)));
    }
    QCOMPARE(fixture.model().getText(), QStringLiteral("ABAB A"));

    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model().getText(), QStringLiteral("ABAB "));
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model().getText(), QStringLiteral("AB"));
    QVERIFY(fixture.session()->redo().has_value());
    QCOMPARE(fixture.model().getText(), QStringLiteral("ABAB "));

    // Backspace twice is one step
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 4, 1, QString(), std::nullopt)));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 3, 1, QString(), std::nullopt)));
    QCOMPARE(fixture.model().getText(), QStringLiteral("ABA"));
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model().getText(), QStringLiteral("ABAB "));
}

void ContentTextTest::refusedCharacters()
{
    QVERIFY(PDFContentTextModel::isRefusedCharacter(U'\x01'));
    QVERIFY(PDFContentTextModel::isRefusedCharacter(U'\t'));
    QVERIFY(PDFContentTextModel::isRefusedCharacter(0x202E));
    QVERIFY(PDFContentTextModel::isRefusedCharacter(0x200F));
    QVERIFY(PDFContentTextModel::isRefusedCharacter(0x2066));
    QVERIFY(PDFContentTextModel::isRefusedCharacter(0xD800));
    QVERIFY(PDFContentTextModel::isRefusedCharacter(0xFFFE));
    QVERIFY(PDFContentTextModel::isRefusedCharacter(0x110000));
    QVERIFY(!PDFContentTextModel::isRefusedCharacter(U'A'));
    QVERIFY(!PDFContentTextModel::isRefusedCharacter(0x1F600));

    ContentTextFixture fixture("BT /F1 10 Tf (AB) Tj ET");
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QString(QChar(0x202E)), std::nullopt), &errorText));
    QVERIFY(!errorText.isEmpty());
    QVERIFY(!fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QString(QChar(0xD800)), std::nullopt)));
    QVERIFY(!fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QString(PDFContentTextModel::MAXIMUM_TEXT_LENGTH + 1, QChar(u'A')), std::nullopt)));
    QVERIFY(!fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 3, 0, QStringLiteral("A"), std::nullopt)));
    QCOMPARE(fixture.model().getText(), QStringLiteral("AB"));
}

void ContentTextTest::glyphUnicodeOutsideOfBmpAndCompleteMap()
{
    // A of /F1 (no /ToUnicode) gets U+1F600: the new /ToUnicode is the complete map (B keeps U+0042,
    // the Euro of the code 67 U+20AC) with the value outside of the basic plane as a surrogate pair
    ContentTextFixture fixture("BT /F1 10 Tf (ABC) Tj ET");
    const char32_t smile = 0x1F600;
    const QString text = QString::fromUcs4(&smile, 1);
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 0, text)));

    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), text + QStringLiteral("B") + QChar(0x20AC));
    // FX10: the font of the document is replaced at its reference; the map is a new stream it names
    const PDFObject font = fixture.session()->getReplacedObject(model.getRuns()[model.getItems()[0].run].fontObject.getReference());
    QVERIFY(font.isDictionary());
    const PDFObject toUnicode = fixture.session()->getNewObject(font.getDictionary()->get("ToUnicode").getReference());
    const QByteArray data = *toUnicode.getStream()->getContent();
    QVERIFY(data.contains("<41> <D83DDE00>"));
    QVERIFY(data.contains("<42> <0042>"));
    QVERIFY(data.contains("<43> <20AC>"));
    QVERIFY(data.contains("<20> <0020>"));

    // Read back from the written page
    QCOMPARE(fixture.reread()->model().getText(), text + QStringLiteral("B") + QChar(0x20AC));

    // A spacer has no Unicode value to set
    ContentTextFixture spacer("BT /F1 10 Tf [(A) -500 (B)] TJ ET");
    QVERIFY(!spacer.execute(PDFContentTextCommands::createSetGlyphUnicode(spacer.text(), 1, QStringLiteral("X"))));
}

void ContentTextTest::glyphUnicodeOfType0Font()
{
    // /F0 has /ToUnicode: the entry of <0042> is added to it (the others stay)
    ContentTextFixture fixture("BT /F0 10 Tf <00410042> Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 1, QStringLiteral("Z"))));
    QCOMPARE(fixture.model().getText(), QStringLiteral("AZ"));
    QCOMPARE(fixture.reread()->model().getText(), QStringLiteral("AZ"));
}

void ContentTextTest::actualTextOfWrap()
{
    // A /Span, whose /ActualText said its text, says the new text; one with another text is kept
    ContentTextFixture fixture("BT /F1 10 Tf /Span <</ActualText (AB)>> BDC (AB) Tj EMC /Span <</ActualText (XY)>> BDC (A) Tj EMC ET");
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getWraps().size(), size_t(2));
    QVERIFY(model.getRangeState(0, 1).isInActualText);

    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QStringLiteral("A"), std::nullopt)));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 1, QStringLiteral("B"), std::nullopt)));

    const PDFContentTextModel reread = fixture.reread()->model();
    QCOMPARE(reread.getText(), QStringLiteral("AAB"));
    QCOMPARE(reread.getWraps().size(), size_t(2));
    QCOMPARE(reread.getWraps()[0].actualText, std::optional<QString>(QStringLiteral("AA")));
    QCOMPARE(reread.getWraps()[1].actualText, std::optional<QString>(QStringLiteral("XY")));
    QCOMPARE(reread.getWraps()[0].firstItem, size_t(0));
    QCOMPARE(reread.getWraps()[0].itemCount, size_t(2));
}

void ContentTextTest::convertToPathsAddsSpan()
{
    // A text in tagged content becomes a group of paths inside /Span << /ActualText (AB) >> inside
    // of the sequence; the sequence keeps its MCID
    ContentTextFixture fixture("/P <</MCID 0>> BDC BT /F1 10 Tf 0 0 Td (AB) Tj ET EMC");
    QVERIFY(fixture.execute(PDFContentTextCommands::createConvertTextToPaths({ fixture.text() })));
    QVERIFY(fixture.nodes(PDFContentNodeKind::TextObject).empty());

    const std::vector<PDFContentNodeId> marked = fixture.nodes(PDFContentNodeKind::MarkedContent);
    QCOMPARE(marked.size(), size_t(2));
    const PDFContentNodePointer outer = fixture.container()->getNode(marked[0]);
    const PDFContentNodePointer span = fixture.container()->getNode(marked[1]);
    QCOMPARE(outer->getData().mcid, std::optional<PDFInteger>(0));
    QCOMPARE(span->getData().tag, QByteArray("Span"));
    QCOMPARE(span->getData().actualText, std::optional<QString>(QStringLiteral("AB")));
    QCOMPARE(span->getParentId(), outer->getId());
    QCOMPARE(fixture.nodes(PDFContentNodeKind::Group).size(), size_t(1));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::Path).size(), size_t(2));

    // Read back: the /Span with its /ActualText and the two filled paths
    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    const std::vector<PDFContentNodeId> rereadMarked = reread->nodes(PDFContentNodeKind::MarkedContent);
    QCOMPARE(rereadMarked.size(), size_t(2));
    QCOMPARE(reread->container()->getNode(rereadMarked[1])->getData().actualText, std::optional<QString>(QStringLiteral("AB")));
    QCOMPARE(reread->nodes(PDFContentNodeKind::Path).size(), size_t(2));

    // An untagged text gets no /Span; undo gives the text back
    ContentTextFixture untagged("BT /F1 10 Tf (AB) Tj ET");
    QVERIFY(untagged.execute(PDFContentTextCommands::createConvertTextToPaths({ untagged.text() })));
    QVERIFY(untagged.nodes(PDFContentNodeKind::MarkedContent).empty());
    QVERIFY(untagged.session()->undo().has_value());
    QCOMPARE(untagged.model().getText(), QStringLiteral("AB"));
}

void ContentTextTest::renderingModeRefusedForType3()
{
    // ISO 32000-2, 9.3.6: the rendering mode does not apply to a Type 3 font
    ContentTextFixture fixture("BT /T3 10 Tf (AB) Tj ET");
    QVERIFY(fixture.model().getRangeState(0, 2).hasType3);
    PDFContentTextProperties properties;
    properties.renderingMode = TextRenderingMode::Stroke;
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 2, properties), &errorText));
    QVERIFY(!errorText.isEmpty());

    // /F1 takes it
    ContentTextFixture simple("BT /F1 10 Tf (AB) Tj ET");
    QVERIFY(simple.execute(PDFContentTextCommands::createSetTextProperties(simple.text(), 0, 2, properties)));
    QCOMPARE(simple.reread()->model().getRangeState(0, 2).renderingMode, std::optional<TextRenderingMode>(TextRenderingMode::Stroke));
}

void ContentTextTest::splitAndMergeTexts()
{
    // "AB" at (20, 30) split behind A: two text objects, B stays at 27
    ContentTextFixture fixture("BT /F1 10 Tf 20 30 Td (AB) Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createSplitText(fixture.text(), 1)));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(2));
    {
        const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
        QCOMPARE(reread->model(0).getText(), QStringLiteral("A"));
        QCOMPARE(reread->model(1).getText(), QStringLiteral("B"));
        QVERIFY(isAt(glyphMatrices(reread->model(1))[0], 27, 30));
    }

    // Merged again: one text "AB", B at 27
    QVERIFY(fixture.execute(PDFContentTextCommands::createMergeTexts({ fixture.text(1), fixture.text(0) })));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(1));
    const PDFContentTextModel merged = fixture.reread()->model();
    QCOMPARE(merged.getText(), QStringLiteral("AB"));
    QVERIFY(isAt(glyphMatrices(merged)[1], 27, 30));

    // At the start the split is refused
    QVERIFY(!fixture.execute(PDFContentTextCommands::createSplitText(fixture.text(), 0)));
}

void ContentTextTest::setTextPropertiesOfRange()
{
    // B of "AB" at the size 20: A keeps its place and size, B starts at 7, and the written show of B
    // has its own Tf; the fill color red for the range
    ContentTextFixture fixture("BT /F1 10 Tf 0 0 Td (AB) Tj ET");
    PDFContentTextProperties properties;
    properties.fontSize = 20.0;
    PDFContentColorValue red;
    red.deviceSpace = "DeviceRGB";
    red.components = { 1.0, 0.0, 0.0 };
    properties.fillColor = red;
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 1, 1, properties)));

    const PDFContentTextModel model = fixture.reread()->model();
    QCOMPARE(model.getRangeState(0, 1).fontSize, std::optional<PDFReal>(10.0));
    QCOMPARE(model.getRangeState(1, 1).fontSize, std::optional<PDFReal>(20.0));
    QCOMPARE(model.getRangeState(1, 1).fillColor, std::optional<QColor>(QColor(Qt::red)));
    QCOMPARE(model.getRangeState(0, 1).fillColor, std::optional<QColor>(QColor(Qt::black)));
    QVERIFY(!model.getRangeState(0, 2).fontSize.has_value());
    QVERIFY(isAt(glyphMatrices(model)[1], 7, 0));

    // A non-device color is refused
    PDFContentTextProperties pattern;
    PDFContentColorValue color;
    color.deviceSpace = "DeviceRGB";
    color.components = { 2.0, 0.0, 0.0 };
    pattern.fillColor = color;
    QVERIFY(!fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 1, pattern)));
}

void ContentTextTest::addText()
{
    // A new text in a fallback font at (50, 60) of the page: one text object, the text read back
    // (stage E7: in the variable family, which stays Type 3 on every machine)
    ContentTextFixture fixture("0 0 10 10 re f");
    QVERIFY(pdftest::ContentTestFonts::registerVariableFamily());
    PDFContentNewTextOptions options;
    options.font.family = pdftest::ContentTestFonts::getVariableFamily();
    options.fontSize = 12.0;
    QVERIFY(fixture.execute(PDFContentTextCommands::createAddText(PDFContentNodeReference{ fixture.page(), fixture.container()->getRoot()->getId() }, -1, QPointF(50, 60), QStringLiteral("Hi\nyou"), options)));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(1));

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    const PDFContentTextModel model = reread->model();
    QCOMPARE(model.getText(), QStringLiteral("Hi\nyou"));
    QCOMPARE(model.getLines().size(), size_t(2));
    QVERIFY(isAt(glyphMatrices(model)[0], 50, 60));
    QVERIFY(isAt(glyphMatrices(model)[2], 50, 60 - 14.4));
    QVERIFY(model.getRuns().front().isType3);

    // The text leaks nothing: the path behind it... and an empty text is refused
    QVERIFY(!fixture.execute(PDFContentTextCommands::createAddText(PDFContentNodeReference{ fixture.page(), fixture.container()->getRoot()->getId() }, -1, QPointF(0, 0), QString(), options)));
}

void ContentTextTest::embeddingPermission()
{
    // OpenType, OS/2: fsType is the uint16 at the offset 8 (big endian); 0x0002 Restricted License
    // embedding and 0x0200 Bitmap embedding only forbid the outlines; 0x0000, 0x0004, 0x0008 permit
    auto table = [](quint16 fsType)
    {
        QByteArray data(16, '\0');
        data[8] = char(fsType >> 8);
        data[9] = char(fsType & 0xFF);
        return data;
    };

    QVERIFY(PDFContentFontProvider::isEmbeddingPermitted(table(0x0000)));
    QVERIFY(!PDFContentFontProvider::isEmbeddingPermitted(table(0x0002)));
    QVERIFY(PDFContentFontProvider::isEmbeddingPermitted(table(0x0004)));
    QVERIFY(PDFContentFontProvider::isEmbeddingPermitted(table(0x0008)));
    QVERIFY(!PDFContentFontProvider::isEmbeddingPermitted(table(0x0200)));
    QVERIFY(!PDFContentFontProvider::isEmbeddingPermitted(table(0x020A)));
    QVERIFY(PDFContentFontProvider::isEmbeddingPermitted(QByteArray(9, '\x02')));
}

void ContentTextTest::jsonOfCommands()
{
    // The JSON types are registered, a command reads back from its JSON
    const std::vector<QByteArray> types = PDFContentCommandFactory::getTypes();
    for (const char* type : { PDFContentCommandFactory::TYPE_REPLACE_TEXT, PDFContentCommandFactory::TYPE_SET_TEXT, PDFContentCommandFactory::TYPE_SET_TEXT_PROPERTIES,
                              PDFContentCommandFactory::TYPE_ADD_TEXT, PDFContentCommandFactory::TYPE_MERGE_TEXTS, PDFContentCommandFactory::TYPE_SPLIT_TEXT,
                              PDFContentCommandFactory::TYPE_CONVERT_TEXT_TO_PATHS, PDFContentCommandFactory::TYPE_SET_GLYPH_UNICODE, PDFContentCommandFactory::TYPE_JOIN_LINES })
    {
        QVERIFY2(std::find(types.cbegin(), types.cend(), QByteArray(type)) != types.cend(), type);
    }

    ContentTextFixture fixture("BT /F1 10 Tf (AB) Tj ET");
    const PDFContentCommandPointer command = PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QStringLiteral("A"), PDFContentTextWrapOptions{ true, 40.0, PDFContentTextAlignment::Right });
    QVERIFY(fixture.execute(command));
    const QJsonObject json = command->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("replace_text"));
    QCOMPARE(json.value("first").toInt(), 1);
    QCOMPARE(json.value("count").toInt(), 1);
    QCOMPARE(json.value("text").toString(), QStringLiteral("A"));
    QCOMPARE(json.value("wrap").toObject().value("alignment").toString(), QStringLiteral("right"));

    std::vector<QString> errors;
    const PDFContentCommandPointer read = PDFContentCommandFactory::fromJson(json, fixture.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY(read);
    QCOMPARE(read->toJson(), json);

    // An unknown key and a missing text are errors with their path
    QJsonObject wrong = json;
    wrong.insert("color", 1);
    wrong.remove("text");
    errors.clear();
    QVERIFY(!PDFContentCommandFactory::fromJson(wrong, fixture.session(), QStringLiteral("operations.items[0]"), &errors));
    QCOMPARE(errors.size(), size_t(2));
}

void ContentTextTest::longLine()
{
    // 100 000 glyphs in one line (zadani_overeni.md 6.2, glyphs without a limit): the model has them
    // all, a typed glyph rewrites the line as one show. The cost (R9-19) is linear: building the model, typing (the
    // rewrite) and building it again for 100 000 glyphs take less than 30 times the time of 10 000 glyphs (linear: 10
    // times; a quadratic step: 100 times).
    auto run = [](int count, qint64* time)
    {
        QByteArray content = "BT /F1 1 Tf (";
        content.append(QByteArray(count, 'A'));
        content.append(") Tj ET");
        ContentTextFixture fixture(content);

        QElapsedTimer timer;
        timer.start();
        QCOMPARE(fixture.model().getItemCount(), size_t(count));
        QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), size_t(count), 0, QStringLiteral("B"), std::nullopt)));
        QCOMPARE(fixture.nodes(PDFContentNodeKind::TextShow).size(), size_t(1));
        const PDFContentTextModel model = fixture.model();
        *time = std::max<qint64>(timer.nsecsElapsed(), 1);
        QCOMPARE(model.getItemCount(), size_t(count + 1));
        QVERIFY(isAt(model.getItems().back().textMatrix, 0.7 * count, 0));
    };

    qint64 smallTime = std::numeric_limits<qint64>::max();
    for (int i = 0; i < 3; ++i)
    {
        qint64 time = 0;
        run(10000, &time);
        smallTime = std::min(smallTime, time);
    }
    qint64 largeTime = 0;
    run(100000, &largeTime);
    if (QTest::currentTestFailed())
    {
        return;
    }
    QVERIFY2(largeTime < 30 * timeFactor() * smallTime, qPrintable(QStringLiteral("%1 ns against %2 ns").arg(largeTime).arg(smallTime)));
}

void ContentTextTest::untouchedTextKeepsOperations()
{
    // Reading a model changes nothing; only a changed text is rewritten: the other text keeps its
    // original operations
    ContentTextFixture fixture("BT /F1 10 Tf (AB) Tj ET BT /F1 10 Tf (A) Tj ET");
    const PDFContentTextModel model = fixture.model(1);
    QCOMPARE(model.getText(), QStringLiteral("A"));
    QVERIFY(fixture.container()->isUnchanged());

    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(0), 0, 0, QStringLiteral("B"), std::nullopt)));
    const PDFContentNodePointer second = fixture.container()->getNode(fixture.text(1).node);
    QVERIFY(!second->isModified());
    const PDFContentOperationList& operations = fixture.container()->getOperations();
    QVERIFY(second->getPrefix().first < operations.getOriginalCount());
    QVERIFY(!operations.getOperation(second->getPrefix().first).isModified());
}

void ContentTextTest::clippingTextRewrittenInPlace()
{
    // A text of the rendering mode 7 adds to the clipping path from its ET on (ISO 32000-2, 9.3.6):
    // it is rewritten in place without q ... Q (R-1), so the path behind it stays clipped - the
    // root keeps a text object and a path, no group
    ContentTextFixture fixture("BT /F1 10 Tf 7 Tr 0 0 Td (AB) Tj ET 0 0 10 10 re f");
    QVERIFY(fixture.model().isClipping());
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 0, QStringLiteral("A"), std::nullopt)));

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    const PDFContentNodePointer root = reread->container()->getRoot();
    QCOMPARE(root->getChildren().size(), size_t(2));
    QCOMPARE(root->getChildren()[0]->getKind(), PDFContentNodeKind::TextObject);
    QVERIFY(root->getChildren()[0]->hasClipEffect());
    QCOMPARE(root->getChildren()[1]->getKind(), PDFContentNodeKind::Path);
    QVERIFY(reread->nodes(PDFContentNodeKind::Group).empty());
    QCOMPARE(reread->model().getText(), QStringLiteral("ABA"));
}

void ContentTextTest::wordSpacingOnlyForSingleByteSpace()
{
    // ISO 32000-2, 9.3.3: Tw applies to the single-byte code 32 only. /F2 has /Differences
    // [32 /A 65 /space]: in "A A" (bytes 65 32 65) the code 65 is the glyph space (width 700) - no
    // Tw -, the code 32 is the glyph A (width 300) - Tw 5. At 10: 0, 7, 7 + 3 + 5 = 15.
    ContentTextFixture fixture("BT /F2 10 Tf 5 Tw (A A) Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 3, 0, QString(), std::nullopt)) == false);
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 0, 1, QString(), std::nullopt)));

    // Deleted the first glyph: the rest moves back by 7 (0, 8)
    const std::vector<QTransform> tree = treeMatrices(*fixture.reread());
    QCOMPARE(tree.size(), size_t(2));
    QVERIFY(isAt(tree[0], 0, 0));
    QVERIFY(isAt(tree[1], 8, 0));

    // A Type 0 font: the two-byte code <0020> is a space, but no single-byte code 32 - no Tw. A at
    // 0 (700), the space at 7 (250); B typed behind it at 9.5, not at 14.5
    ContentTextFixture type0("BT /F0 10 Tf 5 Tw <00410020> Tj ET");
    QVERIFY(type0.execute(PDFContentTextCommands::createReplaceText(type0.text(), 2, 0, QStringLiteral("B"), std::nullopt)));
    const std::vector<QTransform> type0Tree = treeMatrices(*type0.reread());
    QCOMPARE(type0Tree.size(), size_t(3));
    QVERIFY(isAt(type0Tree[1], 7, 0));
    QVERIFY(isAt(type0Tree[2], 9.5, 0));
}

void ContentTextTest::codeWithoutGlyphGoesToFallback()
{
    // The code 65 of /X is the character U+E000 by /Differences [65 /uniE000]: encodeCharacter gives
    // the code, it decodes back to U+E000 and /Widths has a width - but the font program (the
    // substitute of Helvetica, not embedded) has no glyph for it, the glyph index is 0: the
    // character is not written in /X (condition 2 of step 1). B (66) is written there.
    const PDFDocument document = createFontDocument("BT /X 10 Tf (B) Tj ET", [](PDFDocumentBuilder* builder)
    {
        PDFObject differences = ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("Encoding") },
                                                                               { "BaseEncoding", PDFObject::createName("WinAnsiEncoding") },
                                                                               { "Differences", ContentTestDocuments::createArrayObject({ PDFObject::createInteger(65), PDFObject::createName("uniE000") }) } });
        return ContentTestDocuments::addObject(builder, ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                                                        { "Subtype", PDFObject::createName("Type1") },
                                                                                                        { "BaseFont", PDFObject::createName("Helvetica") },
                                                                                                        { "FirstChar", PDFObject::createInteger(65) },
                                                                                                        { "LastChar", PDFObject::createInteger(66) },
                                                                                                        { "Widths", ContentTestDocuments::createIntegerArrayObject({ 700, 650 }) },
                                                                                                        { "Encoding", differences } }));
    });
    ContentTextFixture fixture(document);
    const PDFContentTextModel model = fixture.model();
    QVERIFY(model.isEditable());
    QCOMPARE(model.encodeInRun(0, U'B'), QByteArray("B"));
    QVERIFY(model.encodeInRun(0, 0xE000).isEmpty());
    QVERIFY(model.getRuns().front().textState.font->encodeCharacter(0xE000) == QByteArray("A"));
    const std::vector<PDFContentTextEncoding> encodings = PDFContentTextCommands::classifyText(fixture.session(), fixture.text(), 1, QString(QChar(0xE000)));
    QCOMPARE(encodings.size(), size_t(1));
    QVERIFY(encodings.front() != PDFContentTextEncoding::Font);
}

void ContentTextTest::rightToLeftTextRefused()
{
    // The code 65 of /X is the Hebrew letter Alef by /ToUnicode: right-to-left text is shown and
    // moved, not typed into (zadani_jadro.md 4.7)
    const PDFDocument document = createFontDocument("BT /X 10 Tf (AB) Tj ET", [](PDFDocumentBuilder* builder) { return addToUnicodeFont(builder, "1 beginbfchar\n<41> <05D0>\nendbfchar\n"); });
    ContentTextFixture fixture(document);
    QCOMPARE(fixture.model().getEditability(), PDFContentTextEditability::RightToLeft);
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 0, 0, QStringLiteral("B"), std::nullopt), &errorText));
    QCOMPARE(errorText, PDFContentTextModel::getEditabilityText(PDFContentTextEditability::RightToLeft));

    // Vertical: refused the same way
    ContentTextFixture vertical("BT /FV 10 Tf <0041> Tj ET");
    QVERIFY(!vertical.execute(PDFContentTextCommands::createReplaceText(vertical.text(), 0, 0, QStringLiteral("B"), std::nullopt), &errorText));
    QCOMPARE(errorText, PDFContentTextModel::getEditabilityText(PDFContentTextEditability::Vertical));

    // The text can still be deleted as a whole
    QVERIFY(fixture.execute(PDFContentCommandFactory::createDelete({ fixture.text() })));
}

void ContentTextTest::jsonRoundTripOfEveryType()
{
    // Every command of the file: its JSON reads back to a command with the same JSON
    ContentTextFixture fixture("BT /F1 10 Tf 0 100 Td (AB) Tj ET BT /F1 10 Tf 0 50 Td (BA) Tj ET");
    const PDFContentNodeReference root{ fixture.page(), fixture.container()->getRoot()->getId() };

    PDFContentTextProperties properties;
    properties.fontSize = 12.0;
    properties.characterSpacing = 1.0;
    properties.leading = 14.0;
    properties.renderingMode = TextRenderingMode::Stroke;
    PDFContentColorValue red;
    red.deviceSpace = "DeviceRGB";
    red.components = { 1.0, 0.0, 0.0 };
    properties.fillColor = red;

    PDFContentNewTextOptions options;
    options.fontSize = 9.0;
    options.wrap = PDFContentTextWrapOptions{ true, 100.0, PDFContentTextAlignment::Center };

    const std::vector<std::pair<QByteArray, PDFContentCommandPointer>> commands = {
        { "replace_text", PDFContentTextCommands::createReplaceText(fixture.text(0), 1, 1, QStringLiteral("A"), std::nullopt) },
        { "set_text", PDFContentTextCommands::createSetText(fixture.text(0), QStringLiteral("BB"), PDFContentTextWrapOptions{ false, 10.0, PDFContentTextAlignment::Left }) },
        { "set_text_properties", PDFContentTextCommands::createSetTextProperties(fixture.text(0), 0, 2, properties) },
        { "add_text", PDFContentTextCommands::createAddText(root, -1, QPointF(10, 20), QStringLiteral("New"), options) },
        { "merge_texts", PDFContentTextCommands::createMergeTexts({ fixture.text(0), fixture.text(1) }) },
        { "split_text", PDFContentTextCommands::createSplitText(fixture.text(0), 1) },
        { "convert_text_to_paths", PDFContentTextCommands::createConvertTextToPaths({ fixture.text(0) }) },
        { "join_lines", PDFContentTextCommands::createJoinLines(fixture.text(0), 1, PDFContentTextWrapOptions{ true, 30.0, PDFContentTextAlignment::Right }) },
        { "set_glyph_unicode", PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0), 0, QStringLiteral("Z")) }
    };

    for (const auto& [type, command] : commands)
    {
        QCOMPARE(command->getType(), type);
        const QJsonObject json = command->toJson();
        QCOMPARE(json.value("type").toString(), QString::fromLatin1(type));
        std::vector<QString> errors;
        const PDFContentCommandPointer read = PDFContentCommandFactory::fromJson(json, fixture.session(), QStringLiteral("operations.items[0]"), &errors);
        QVERIFY2(read, qPrintable(errors.empty() ? QString::fromLatin1(type) : errors.front()));
        QCOMPARE(read->toJson(), json);
        QVERIFY(!read->getText().isEmpty());
    }

    // The read command applies as the original would: set_glyph_unicode from its JSON
    std::vector<QString> errors;
    const PDFContentCommandPointer unicode = PDFContentCommandFactory::fromJson(commands.back().second->toJson(), fixture.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY(fixture.execute(unicode));
    QCOMPARE(fixture.model(0).getText(), QStringLiteral("ZB"));
}

void ContentTextTest::refusalsWithTheirTexts()
{
    ContentTextFixture fixture("BT /F1 10 Tf (AB) Tj ET BT /T3 10 Tf (A) Tj ET");
    auto refusal = [&fixture](const PDFContentCommandPointer& command)
    {
        QString errorText;
        return fixture.execute(command, &errorText) ? QString() : errorText;
    };

    QCOMPARE(refusal(PDFContentTextCommands::createReplaceText(fixture.text(0), 1, 5, QString(), std::nullopt)), PDFContentTextCommands::tr("The range is not inside of the text."));
    QCOMPARE(refusal(PDFContentTextCommands::createReplaceText(fixture.text(0), 1, 0, QString(), std::nullopt)), PDFContentTextCommands::tr("There is nothing to change."));
    QCOMPARE(refusal(PDFContentTextCommands::createReplaceText(fixture.text(0), 1, 0, QStringLiteral("A"), PDFContentTextWrapOptions{ true, 0.0, PDFContentTextAlignment::Left })),
             PDFContentTextCommands::tr("The width of a wrapped text must be a positive number."));
    QCOMPARE(refusal(PDFContentTextCommands::createSplitText(fixture.text(0), 2)), PDFContentTextCommands::tr("A text is split at a place between two of its characters."));
    QCOMPARE(refusal(PDFContentTextCommands::createMergeTexts({ fixture.text(0) })), PDFContentTextCommands::tr("At least two texts are needed to merge them."));
    QCOMPARE(refusal(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0), 0, QStringLiteral("A"))), PDFContentTextCommands::tr("The glyph has this Unicode value already."));
    QCOMPARE(refusal(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(0), 0, QString())),
             PDFContentTextCommands::tr("The Unicode value of a glyph must be one to %Ln character(s) without a line break.", nullptr, int(PDFFont::MAXIMUM_ENCODING_TEXT_LENGTH)));
    PDFContentTextProperties mode;
    mode.renderingMode = TextRenderingMode::Stroke;
    QCOMPARE(refusal(PDFContentTextCommands::createSetTextProperties(fixture.text(1), 0, 1, mode)), PDFContentTextCommands::tr("The rendering mode has no effect on a text in a Type 3 font."));
    QCOMPARE(refusal(PDFContentTextCommands::createSetTextProperties(fixture.text(0), 0, 1, PDFContentTextProperties())), PDFContentTextCommands::tr("There is nothing to change."));
    PDFContentTextProperties zero;
    zero.fontSize = 0.0;
    QCOMPARE(refusal(PDFContentTextCommands::createSetTextProperties(fixture.text(0), 0, 1, zero)), PDFContentTextCommands::tr("The font size must not be 0 and the horizontal scaling must be positive."));
    const PDFContentNodeReference root{ fixture.page(), fixture.container()->getRoot()->getId() };
    QCOMPARE(refusal(PDFContentTextCommands::createAddText(root, -1, QPointF(0, 0), QString(), PDFContentNewTextOptions())), PDFContentTextCommands::tr("A new text cannot be empty."));
    QCOMPARE(refusal(PDFContentTextCommands::createAddText(fixture.text(0), -1, QPointF(0, 0), QStringLiteral("A"), PDFContentNewTextOptions())), PDFContentTextCommands::tr("A text cannot be placed there."));

    // A refusal as unchanged is told so; the model is unchanged after every refusal
    const PDFContentCommandPointer nothing = PDFContentTextCommands::createReplaceText(fixture.text(0), 0, 0, QString(), std::nullopt);
    QVERIFY(!fixture.execute(nothing));
    QVERIFY(nothing->isRefusedAsUnchanged());
    QVERIFY(fixture.container()->isUnchanged());

    // A text, which clips, is not converted to paths
    ContentTextFixture clip("BT /F1 10 Tf 7 Tr (AB) Tj ET");
    QString errorText;
    QVERIFY(!clip.execute(PDFContentTextCommands::createConvertTextToPaths({ clip.text() }), &errorText));
    QCOMPARE(errorText, PDFContentTextCommands::tr("A text, which adds to the clipping path, cannot be converted to paths."));

    // A Type 3 glyph procedure of the document has no outline
    QVERIFY(!fixture.execute(PDFContentTextCommands::createConvertTextToPaths({ fixture.text(1) }), &errorText));
    QCOMPARE(errorText, PDFContentTextCommands::tr("A glyph of the text has no outline, so the text cannot be converted to paths."));
}

void ContentTextTest::hugeToUnicodeRange()
{
    // A /ToUnicode with a range over every one-byte code (hostile input: one range maps 256 codes):
    // the model reads the two glyphs only, the complete map of SetGlyphUnicode has the 256 codes of
    // a simple font at most
    // (<00> <FF> <0100>: the code c is U+0100 + c, so A (0x41) is U+0141, B U+0142)
    const PDFDocument document = createFontDocument("BT /X 10 Tf (AB) Tj ET", [](PDFDocumentBuilder* builder) { return addToUnicodeFont(builder, "1 beginbfrange\n<00> <FF> <0100>\nendbfrange\n"); });
    ContentTextFixture fixture(document);
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getItemCount(), size_t(2));
    QCOMPARE(model.getText(), QString(QChar(0x0141)) + QChar(0x0142));

    QVERIFY(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 1, QStringLiteral("Q"))));
    QCOMPARE(fixture.reread()->model().getText(), QString(QChar(0x0141)) + QStringLiteral("Q"));
}

void ContentTextTest::cyclicEncoding()
{
    // /Encoding names a dictionary, whose /BaseEncoding is a reference to the dictionary itself (a
    // cycle the font reads once: not a name, so no base encoding); the model is read and the text
    // typed into
    const PDFDocument document = createFontDocument("BT /X 10 Tf (AB) Tj ET", [](PDFDocumentBuilder* builder)
    {
        const PDFObjectReference encoding = builder->addObject(PDFObject());
        builder->setObject(encoding, ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("Encoding") },
                                                                                    { "BaseEncoding", PDFObject::createReference(encoding) },
                                                                                    { "Differences", ContentTestDocuments::createArrayObject({ PDFObject::createInteger(65), PDFObject::createName("A") }) } }));
        return ContentTestDocuments::addObject(builder, ContentTestDocuments::createDictionaryObject({ { "Type", PDFObject::createName("Font") },
                                                                                                        { "Subtype", PDFObject::createName("Type1") },
                                                                                                        { "BaseFont", PDFObject::createName("Helvetica") },
                                                                                                        { "FirstChar", PDFObject::createInteger(65) },
                                                                                                        { "LastChar", PDFObject::createInteger(66) },
                                                                                                        { "Widths", ContentTestDocuments::createIntegerArrayObject({ 700, 650 }) },
                                                                                                        { "Encoding", PDFObject::createReference(encoding) } }));
    });
    ContentTextFixture fixture(document);
    QVERIFY(fixture.isLoaded());
    const PDFContentTextModel model = fixture.model();
    QVERIFY(model.isValid());
    QCOMPARE(model.getItemCount(), size_t(2));

    // R9-19: the cycle is read once and the text stays editable (zadani_overeni.md 6.2: a cyclic /Encoding is hostile
    // input, which is read, not refused): A (code 65, /Differences /A, width 700) typed behind B at 7 + 6.5 = 13.5
    QCOMPARE(model.getEditability(), PDFContentTextEditability::Editable);
    QCOMPARE(model.getText(), QStringLiteral("AB"));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 0, QStringLiteral("A"), std::nullopt)));
    QCOMPARE(fixture.model().getItemCount(), size_t(3));
    QCOMPARE(fixture.model().getText(), QStringLiteral("ABA"));
    QVERIFY(isAt(glyphMatrices(fixture.model())[2], 13.5, 0));
}

void ContentTextTest::enterAndTypingAfterIt()
{
    // Enter at the start of a line keeps an empty line there (a zero spacer, written as [0] TJ),
    // the line moves down by 12; a character typed behind Enter starts the new line
    ContentTextFixture fixture("BT /F1 10 Tf 20 30 Td (AB) Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 0, 0, QStringLiteral("\n"), std::nullopt)));
    const PDFContentTextModel model = fixture.reread()->model();
    QCOMPARE(model.getLines().size(), size_t(2));
    QCOMPARE(model.getText(), QStringLiteral("\nAB"));
    const std::vector<QTransform> matrices = glyphMatrices(model);
    QVERIFY(isAt(matrices[0], 20, 18));

    // Everything deleted: the text keeps its run and its place, typing starts there again
    ContentTextFixture empty("BT /F1 10 Tf 20 30 Td (AB) Tj ET");
    QVERIFY(empty.execute(PDFContentTextCommands::createReplaceText(empty.text(), 0, 2, QString(), std::nullopt)));
    QCOMPARE(empty.model().getGlyphCount(), size_t(0));
    QVERIFY(empty.execute(PDFContentTextCommands::createReplaceText(empty.text(), 0, 0, QStringLiteral("B"), std::nullopt)));
    const std::vector<QTransform> rereadMatrices = treeMatrices(*empty.reread());
    QCOMPARE(rereadMatrices.size(), size_t(1));
    QVERIFY(isAt(rereadMatrices[0], 20, 30));
}

void ContentTextTest::displayOfFallbackGlyph()
{
    // A typed character in a fallback font (a Type 3 font of the session, QE.1) is drawn by the outline of its glyph
    // procedure. "A" of /F1 (w0 0.7) at (20, 30) in 10 pt; the Cyrillic letter Zhe typed behind it is the code 33 of a
    // fallback font at x = 20 + 0.7 x 10 = 27. The glyph space of the font has 1000 units per em (/FontMatrix 0.001,
    // ISO 32000-2, 9.6.4), so the box of the glyph is the box of its procedure x 0.001 x 10, moved to (27, 30) (9.4.4).
    // Stage E7: /F1 names the variable family, which stays Type 3 (ContentTextFixture::createType3FallbackDocument).
    ContentTextFixture fixture(ContentTextFixture::createType3FallbackDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET"));
    const QString zhe(QChar(0x0416));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, zhe, std::nullopt)));
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getItemCount(), size_t(2));
    QVERIFY2(!model.getItems()[1].isWithoutFont, "no font of the system has the letter");
    const PDFObjectReference font = model.getRuns()[model.getItems()[1].run].fontObject.getReference();

    // The procedure of the provider in the glyph space of the font, built here by hand (no matrix)
    const std::optional<PDFContentPath> procedure = fixture.session()->getFontProvider()->getGlyphPath(font, 33);
    QVERIFY(procedure && !procedure->isEmpty());
    QPainterPath procedurePath;
    for (const PDFContentPath::Segment& segment : procedure->getSegments())
    {
        switch (segment.type)
        {
            case PDFContentPath::SegmentType::MoveTo:
                procedurePath.moveTo(segment.points[0]);
                break;
            case PDFContentPath::SegmentType::LineTo:
                procedurePath.lineTo(segment.points[0]);
                break;
            case PDFContentPath::SegmentType::CurveTo:
                procedurePath.cubicTo(segment.points[0], segment.points[1], segment.points[2]);
                break;
            case PDFContentPath::SegmentType::Close:
                procedurePath.closeSubpath();
                break;
        }
    }
    const QRectF procedureBox = procedurePath.boundingRect();
    const QRectF expected(27.0 + 0.01 * procedureBox.left(), 30.0 + 0.01 * procedureBox.top(), 0.01 * procedureBox.width(), 0.01 * procedureBox.height());
    auto isNear = [](const QRectF& left, const QRectF& right)
    {
        return std::abs(left.left() - right.left()) < 1e-6 && std::abs(left.top() - right.top()) < 1e-6 &&
               std::abs(left.right() - right.right()) < 1e-6 && std::abs(left.bottom() - right.bottom()) < 1e-6;
    };

    // Without the provider of the session (a caller in another thread): drawn as a Type 3 glyph of the document (stage
    // E2, FX11) - the outline its procedure "w 0 d0", the path, "f" paints, the same box, co-owned by the text, filled
    // by the nonzero winding number rule ("f")
    PDFContentDisplayContext context;
    context.document = fixture.session()->getDocument();
    const PDFContentDisplayTextPointer collected = PDFContentDisplay::getText(*fixture.container(), fixture.text().node, context);
    QVERIFY(collected);
    QCOMPARE(collected->glyphs.size(), size_t(2));
    const PDFContentDisplayGlyph& collectedGlyph = collected->glyphs[1];
    QVERIFY(collectedGlyph.outline && !collectedGlyph.outline->isEmpty());
    QCOMPARE(collected->glyphOutlines.size(), size_t(1));
    QCOMPARE(collected->glyphOutlines.front().get(), collectedGlyph.outline);
    QCOMPARE(collectedGlyph.outline->createPath(collectedGlyph.matrix).fillRule(), Qt::WindingFill);
    const QRectF collectedBox = collectedGlyph.matrix.mapRect(collectedGlyph.outline->getBoundingRect());
    QVERIFY2(isNear(collectedBox, expected), qPrintable(QStringLiteral("box %1 %2 %3 %4").arg(collectedBox.left()).arg(collectedBox.top()).arg(collectedBox.right()).arg(collectedBox.bottom())));

    // With it: the outline, co-owned by the text, filled by the nonzero winding number rule as the procedure ("f")
    context.fontProvider = fixture.session()->getFontProvider();
    const PDFContentDisplayTextPointer text = PDFContentDisplay::getText(*fixture.container(), fixture.text().node, context);
    QVERIFY(text);
    QCOMPARE(text->glyphs.size(), size_t(2));
    const PDFContentDisplayGlyph& glyph = text->glyphs[1];
    QVERIFY(glyph.outline && !glyph.outline->isEmpty());
    QCOMPARE(text->glyphOutlines.size(), size_t(1));
    QCOMPARE(text->glyphOutlines.front().get(), glyph.outline);
    QCOMPARE(glyph.outline->createPath(glyph.matrix).fillRule(), Qt::WindingFill);
    const QRectF box = glyph.matrix.mapRect(glyph.outline->getBoundingRect());
    QVERIFY2(isNear(box, expected), qPrintable(QStringLiteral("box %1 %2 %3 %4, expected %5 %6 %7 %8").arg(box.left()).arg(box.top()).arg(box.right()).arg(box.bottom())
                                                    .arg(expected.left()).arg(expected.top()).arg(expected.right()).arg(expected.bottom())));
    QVERIFY(text->runs[glyph.run].isType3);

    // The box of its show is the box of the outline, not of the cell (the selection frame, the hit)
    const PDFContentDisplayBox showBox = PDFContentDisplay::getBoundingBox(*fixture.container(), text->runs[glyph.run].node, context);
    QVERIFY(showBox.isValid);
    QVERIFY(isNear(showBox.box, expected));
}

void ContentTextTest::textCommandsWithoutSystemFont()
{
    // A machine or a container without any font must not end the process: a new text is refused with its text (no
    // font can write its first character), a character typed into a text, which its font cannot write, is a glyph
    // "without a font" (zadani_jadro.md 4.7, step 3) and the page is not written. The row runs this program again as
    // a child, whose platform offscreen gets an empty folder of fonts (the main of this program gives the others the
    // fonts of Windows), so the environment of the other rows stays as it is.
    if (!qEnvironmentVariableIsSet("PDF4QT_TEST_CHILD_WITHOUT_FONTS"))
    {
        QTemporaryDir fontFolder;
        QVERIFY(fontFolder.isValid());
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PDF4QT_TEST_CHILD_WITHOUT_FONTS"), QStringLiteral("1"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        environment.insert(QStringLiteral("QT_QPA_FONTDIR"), fontFolder.path());

        // On Linux the platform offscreen reads the fonts through fontconfig, not QT_QPA_FONTDIR: an empty configuration
        // of fontconfig in the same folder gives it no font either (harmless where fontconfig is not used)
        QFile fontConfig(fontFolder.filePath(QStringLiteral("fonts.conf")));
        QVERIFY(fontConfig.open(QIODevice::WriteOnly));
        QVERIFY(fontConfig.write(QByteArrayLiteral("<?xml version=\"1.0\"?><!DOCTYPE fontconfig SYSTEM \"fonts.dtd\"><fontconfig></fontconfig>")) > 0);
        fontConfig.close();
        environment.insert(QStringLiteral("FONTCONFIG_FILE"), fontConfig.fileName());
        environment.insert(QStringLiteral("FONTCONFIG_PATH"), fontFolder.path());

        QProcess child;
        child.setProcessEnvironment(environment);
        child.setProcessChannelMode(QProcess::MergedChannels);
        QTemporaryDir resultFolder;
        QVERIFY(resultFolder.isValid());
        const QString resultFile = resultFolder.filePath(QStringLiteral("result.txt"));
        child.start(QCoreApplication::applicationFilePath(), { QStringLiteral("textCommandsWithoutSystemFont"), QStringLiteral("-o"), resultFile + QStringLiteral(",txt") });
        const int factor = qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
        QVERIFY(child.waitForStarted(30000 * factor));
        QVERIFY(child.waitForFinished(120000 * factor));
        QFile result(resultFile);
        const QByteArray output = child.readAll() + (result.open(QIODevice::ReadOnly) ? result.readAll() : QByteArray());
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
        QVERIFY2(output.contains("PASS   : ContentTextTest::textCommandsWithoutSystemFont()"), output.constData());
        return;
    }

    // The child: the platform has no font. Not "the list of the families is empty" - the fontconfig database of Qt on
    // Linux always lists "Serif", "Sans Serif" and "Monospace" without a file - but no family of the list, nor the
    // default font, nor a family of the cascade of the provider resolves to a font with a font file: a raw font with
    // an sfnt table "head" (required in every TrueType and OpenType file; Qt's box engine, which stands for a font
    // that does not exist, has no table). The test is written in the tests (contenttestfonts.h), not taken from the
    // product.
    QStringList families = QFontDatabase::families();
    families << QString() << QStringLiteral("Arial") << QStringLiteral("Segoe UI") << QStringLiteral("DejaVu Sans") << QStringLiteral("Sans Serif");
    for (const QString& family : std::as_const(families))
    {
        QVERIFY2(!pdftest::ContentTestFonts::isFontWithFile(family), qPrintable(QStringLiteral("The family \"%1\" resolves to a font file").arg(family)));
    }

    ContentTextFixture fixture("BT /F1 10 Tf 20 30 Td (A) Tj ET");
    QVERIFY(fixture.isLoaded());
    PDFContentEditSession* session = fixture.session();
    const PDFInteger nextNewObjectNumber = session->getNextNewObjectNumber();

    // Add Text without a family (the default of the tool, the default font of the system: on Linux without fonts
    // the access violation in the family of the font) and with a family by name: refused with the text of the
    // command, nothing added
    const PDFContentNodeReference root{ fixture.page(), fixture.container()->getRoot()->getId() };
    QString errorText;
    QVERIFY(!fixture.execute(PDFContentTextCommands::createAddText(root, -1, QPointF(10, 10), QStringLiteral("x"), PDFContentNewTextOptions()), &errorText));
    QCOMPARE(errorText, QStringLiteral("No font of the system can write the text."));

    PDFContentNewTextOptions options;
    options.font.family = QStringLiteral("Arial");
    QVERIFY(!fixture.execute(PDFContentTextCommands::createAddText(root, -1, QPointF(10, 10), QStringLiteral("x"), options), &errorText));
    QCOMPARE(errorText, QStringLiteral("No font of the system can write the text."));
    QCOMPARE(fixture.nodes(PDFContentNodeKind::TextObject).size(), size_t(1));

    // The provider has no glyph of any request, its encoding encodes nothing
    PDFContentFontProvider* provider = session->getFontProvider();
    QVERIFY(provider);
    QVERIFY(!provider->hasGlyph(U'x', PDFContentFontRequest()));
    QVERIFY(!provider->hasGlyph(U'x', options.font));
    const std::vector<PDFContentFallbackGlyph> encoded = provider->encode(session, std::u32string(U"xЖ"), PDFContentFontRequest());
    QCOMPARE(encoded.size(), size_t(2));
    QVERIFY(!encoded[0].isEncoded);
    QVERIFY(!encoded[1].isEncoded);

    // The write of the page: the text of its one error, when the page is refused with exactly one error; else what
    // happened instead
    auto getPageRefusal = [&fixture]() -> QString
    {
        PDFContentWriteResult result;
        fixture.reread(&result);
        if (result.status != PDFContentWriteResult::Status::PageErrors || result.errors.size() != 1 || !result.errors.count(0) || result.errors.at(0).size() != 1)
        {
            return QStringLiteral("not one refusal of the page, status %1").arg(int(result.status));
        }
        return result.errors.at(0).front().text;
    };

    // The error of a page with a character "without a font" (step 3 of typing, characterWithoutFontFailsPage)
    auto getWithoutFontError = [](const QString& character)
    {
        return QString(QChar(0x201C)).prepend(QStringLiteral("No font contains the character ")) + character + QChar(0x201D) +
               QStringLiteral(", so it cannot be written. Select it and choose another font in the Text card, or delete it.");
    };

    // The letter Zhe, which /F1 (WinAnsiEncoding) cannot write and only a fallback font could give (fallbackFontObjects):
    // a glyph "without a font" in the run of /F1, no fallback run, no Type 3 font, no new object; the page is refused
    const QString zhe(QChar(0x0416));
    QCOMPARE(PDFContentTextCommands::classifyText(session, fixture.text(), 1, zhe), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::WithoutFont }));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, zhe, std::nullopt)));
    {
        const PDFContentTextModel model = fixture.model();
        QCOMPARE(model.getItemCount(), size_t(2));
        QCOMPARE(model.getText(), QStringLiteral("A") + zhe);
        QVERIFY(model.getItems()[1].isWithoutFont);
        QCOMPARE(model.getRuns().size(), size_t(1));
        QVERIFY(!model.getRuns().front().isFallback);
        QVERIFY(!model.getRangeState(0, 2).hasType3);
        QVERIFY(model.getRangeState(0, 2).hasGlyphWithoutFont);
    }
    QCOMPARE(session->getNextNewObjectNumber(), nextNewObjectNumber);
    QCOMPARE(getPageRefusal(), getWithoutFontError(zhe));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QString(), std::nullopt)));

    // A character, which no font has (U+10FFFD, the private use plane 16): never an invented box glyph
    const char32_t privateUse = 0x10FFFD;
    const QString privateUseText = QString::fromUcs4(&privateUse, 1);
    QCOMPARE(PDFContentTextCommands::classifyText(session, fixture.text(), 1, privateUseText), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::WithoutFont }));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, privateUseText, std::nullopt)));
    {
        const PDFContentTextModel model = fixture.model();
        QCOMPARE(model.getItemCount(), size_t(2));
        QVERIFY(model.getItems()[1].isWithoutFont);
        QCOMPARE(model.getRuns().size(), size_t(1));
        QVERIFY(!model.getRangeState(0, 2).hasType3);
    }
    QCOMPARE(session->getNextNewObjectNumber(), nextNewObjectNumber);
    QCOMPARE(getPageRefusal(), getWithoutFontError(privateUseText));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 1, QString(), std::nullopt)));

    // A character of the font of the text needs no system font: B (/F1, width 650) is typed and the page is written
    QCOMPARE(PDFContentTextCommands::classifyText(session, fixture.text(), 1, QStringLiteral("B")), (std::vector<PDFContentTextEncoding>{ PDFContentTextEncoding::Font }));
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 1, 0, QStringLiteral("B"), std::nullopt)));
    PDFContentWriteResult result;
    const std::unique_ptr<ContentTextFixture> reread = fixture.reread(&result);
    QCOMPARE(result.status, PDFContentWriteResult::Status::Success);
    QVERIFY(reread);
    QCOMPARE(reread->model().getText(), QStringLiteral("AB"));
    QCOMPARE(session->getNextNewObjectNumber(), nextNewObjectNumber);
}

void ContentTextTest::lineSpacingSetsLeadingAndPitch()
{
    // Line spacing (FX4 item 5, the row of the card Text): "AB" at (20, 100), "A" at (20, 80), "B" at (20, 60) in /F1 10
    // (three lines 20 apart, TL 0). Line spacing 15 for the whole text: TL 15 of every run, the lines at 100, 85, 70.
    ContentTextFixture fixture("BT /F1 10 Tf 20 100 Td (AB) Tj 0 -20 Td (A) Tj 0 -20 Td (B) Tj ET");
    QCOMPARE(fixture.model().getLines().size(), size_t(3));
    QCOMPARE(fixture.model().getRangeState(0, 4).leading, std::optional<PDFReal>(0.0));

    PDFContentTextProperties properties;
    properties.leading = 15.0;
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 4, properties)));
    for (const PDFContentTextModel& model : { fixture.model(), fixture.reread()->model() })
    {
        const std::vector<QTransform> matrices = glyphMatrices(model);
        QCOMPARE(matrices.size(), size_t(4));
        QVERIFY(isAt(matrices[0], 20, 100));
        QVERIFY(isAt(matrices[1], 27, 100));
        QVERIFY(isAt(matrices[2], 20, 85));
        QVERIFY(isAt(matrices[3], 20, 70));
        QCOMPARE(model.getRangeState(0, 4).leading, std::optional<PDFReal>(15.0));
    }

    // The tree builder reads the same positions from the written content (TL written, the positioning by Td)
    const std::vector<QTransform> tree = treeMatrices(*fixture.reread());
    QCOMPARE(tree.size(), size_t(4));
    QVERIFY(isAt(tree[2], 20, 85));
    QVERIFY(isAt(tree[3], 20, 70));

    // Enter behind B uses TL 15: the new line at 70 - 15 = 55
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 4, 0, QStringLiteral("\nA"), std::nullopt)));
    const std::vector<QTransform> entered = glyphMatrices(fixture.model());
    QCOMPARE(entered.size(), size_t(5));
    QVERIFY(isAt(entered[4], 20, 55));

    // A range of the last line only: that line gets the distance 30 from the line before, the lines before stay
    ContentTextFixture partial("BT /F1 10 Tf 20 100 Td (AB) Tj 0 -20 Td (A) Tj 0 -20 Td (B) Tj ET");
    properties.leading = 30.0;
    QVERIFY(partial.execute(PDFContentTextCommands::createSetTextProperties(partial.text(), 3, 1, properties)));
    const std::vector<QTransform> moved = glyphMatrices(partial.model());
    QVERIFY(isAt(moved[0], 20, 100));
    QVERIFY(isAt(moved[2], 20, 80));
    QVERIFY(isAt(moved[3], 20, 50));
    QCOMPARE(partial.model().getRangeState(2, 1).leading, std::optional<PDFReal>(0.0));
    QCOMPARE(partial.model().getRangeState(3, 1).leading, std::optional<PDFReal>(30.0));

    // A range of the middle line: it gets the distance 30 (to 70), the line behind moves with it and keeps its 20 (to 50)
    ContentTextFixture middle("BT /F1 10 Tf 20 100 Td (AB) Tj 0 -20 Td (A) Tj 0 -20 Td (B) Tj ET");
    QVERIFY(middle.execute(PDFContentTextCommands::createSetTextProperties(middle.text(), 2, 1, properties)));
    const std::vector<QTransform> middleMatrices = glyphMatrices(middle.model());
    QVERIFY(isAt(middleMatrices[0], 20, 100));
    QVERIFY(isAt(middleMatrices[2], 20, 70));
    QVERIFY(isAt(middleMatrices[3], 20, 50));

    // Refused: not positive, not finite
    QString errorText;
    properties.leading = 0.0;
    QVERIFY(!partial.execute(PDFContentTextCommands::createSetTextProperties(partial.text(), 0, 4, properties), &errorText));
    QCOMPARE(errorText, QStringLiteral("The line spacing must be positive."));
    properties.leading = std::numeric_limits<PDFReal>::infinity();
    QVERIFY(!partial.execute(PDFContentTextCommands::createSetTextProperties(partial.text(), 0, 4, properties), &errorText));
    QCOMPARE(errorText, QStringLiteral("A property of the text is not a finite number."));

    // JSON: the key "leading"
    properties.leading = 12.5;
    const QJsonObject json = PDFContentTextCommands::createSetTextProperties(partial.text(), 0, 4, properties)->toJson();
    QCOMPARE(json.value("leading").toDouble(), 12.5);
    std::vector<QString> errors;
    const PDFContentCommandPointer read = PDFContentCommandFactory::fromJson(json, partial.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY(read);
    QCOMPARE(read->toJson(), json);
}

void ContentTextTest::joinLinesIsInverseOfEnter()
{
    // FX4 item 7: "AB" at (20, 100), "A" at (20, 80), "B" at (20, 60) in /F1 10 (A 0.7, B 0.65). Joining the second line
    // (position 2) to the first: its A continues behind B at 20 + 7 + 6.5 = 33.5 on y 100, the line behind moves up by
    // the distance 20 of the joined lines to (20, 80).
    ContentTextFixture fixture("BT /F1 10 Tf 20 100 Td (AB) Tj 0 -20 Td (A) Tj 0 -20 Td (B) Tj ET");
    const size_t undoBefore = fixture.session()->getUndoStack()->getPosition();
    QVERIFY(fixture.execute(PDFContentTextCommands::createJoinLines(fixture.text(), 2, std::nullopt)));
    for (const PDFContentTextModel& model : { fixture.model(), fixture.reread()->model() })
    {
        QCOMPARE(model.getLines().size(), size_t(2));
        QCOMPARE(model.getText(), QStringLiteral("ABA\nB"));
        const std::vector<QTransform> matrices = glyphMatrices(model);
        QCOMPARE(matrices.size(), size_t(4));
        QVERIFY(isAt(matrices[0], 20, 100));
        QVERIFY(isAt(matrices[2], 33.5, 100));
        QVERIFY(isAt(matrices[3], 20, 80));
    }

    // Its own undo step (never merged): the next join is another one; undo gives the three lines back
    QVERIFY(fixture.execute(PDFContentTextCommands::createJoinLines(fixture.text(), 3, std::nullopt)));
    QCOMPARE(fixture.session()->getUndoStack()->getPosition(), undoBefore + 2);
    QCOMPARE(fixture.model().getText(), QStringLiteral("ABAB"));
    QVERIFY(isAt(glyphMatrices(fixture.model())[3], 40.5, 100));
    QVERIFY(fixture.session()->undo().has_value());
    QVERIFY(fixture.session()->undo().has_value());
    QCOMPARE(fixture.model().getLines().size(), size_t(3));
    QVERIFY(isAt(glyphMatrices(fixture.model())[3], 20, 60));

    // Not the start of a line (inside of a line, the first line, behind the text): refused as unchanged
    QString errorText;
    for (const size_t position : { size_t(0), size_t(1), size_t(4), size_t(100) })
    {
        QVERIFY(!fixture.execute(PDFContentTextCommands::createJoinLines(fixture.text(), position, std::nullopt), &errorText));
        QCOMPARE(errorText, QStringLiteral("There is no line break here."));
    }

    // The inverse of Enter: Enter between A and B and the join at the new line give the positions back (B at 27)
    ContentTextFixture enter("BT /F1 10 Tf 20 100 Td (AB) Tj 0 -20 Td (A) Tj ET");
    QVERIFY(enter.execute(PDFContentTextCommands::createReplaceText(enter.text(), 1, 0, QStringLiteral("\n"), std::nullopt)));
    QCOMPARE(enter.model().getLines().size(), size_t(3));
    QVERIFY(enter.execute(PDFContentTextCommands::createJoinLines(enter.text(), 1, std::nullopt)));
    for (const PDFContentTextModel& model : { enter.model(), enter.reread()->model() })
    {
        QCOMPARE(model.getText(), QStringLiteral("AB\nA"));
        const std::vector<QTransform> matrices = glyphMatrices(model);
        QVERIFY(isAt(matrices[1], 27, 100));
        QVERIFY(isAt(matrices[2], 20, 80));
    }

    // An empty line (Enter at the end: its zero spacer) joined to the line before: the spacer goes, the line behind moves
    // up by 12 (1.2 x 10) back to 80
    QVERIFY(enter.execute(PDFContentTextCommands::createReplaceText(enter.text(), 2, 0, QStringLiteral("\n"), std::nullopt)));
    const size_t withEmpty = enter.model().getItemCount();
    QCOMPARE(enter.model().getLines().size(), size_t(3));
    QVERIFY(isAt(glyphMatrices(enter.model())[2], 20, 68));
    QVERIFY(enter.execute(PDFContentTextCommands::createJoinLines(enter.text(), enter.model().getLines()[1].firstItem, std::nullopt)));
    QCOMPARE(enter.model().getItemCount(), withEmpty - 1);
    QCOMPARE(enter.model().getLines().size(), size_t(2));
    QVERIFY(isAt(glyphMatrices(enter.model())[2], 20, 80));

    // A line joined to an empty line before it: it takes the place of the empty line (A from 68 to 88), the spacer goes
    QVERIFY(enter.execute(PDFContentTextCommands::createReplaceText(enter.text(), 2, 0, QStringLiteral("\n"), std::nullopt)));
    QCOMPARE(enter.model().getItemCount(), withEmpty);
    // (the model itself drops the spacer; the writer would not write a zero spacer either)
    QCOMPARE(enter.model().joinedLine(enter.model().getLines()[2].firstItem).getItemCount(), withEmpty - 1);
    QVERIFY(enter.execute(PDFContentTextCommands::createJoinLines(enter.text(), enter.model().getLines()[2].firstItem, std::nullopt)));
    for (const PDFContentTextModel& model : { enter.model(), enter.reread()->model() })
    {
        QCOMPARE(model.getItemCount(), withEmpty - 1);
        QCOMPARE(model.getLines().size(), size_t(2));
        QVERIFY(isAt(glyphMatrices(model)[2], 20, 88));
    }

    // Join, Enter at the same place, join again (the rewritten content of the joined line is joined again)
    ContentTextFixture again("BT /F1 20 Tf 20 100 Td (AB DA) Tj 0 -24 Td (B) Tj ET");
    QVERIFY(again.execute(PDFContentTextCommands::createJoinLines(again.text(), 5, std::nullopt)));
    QVERIFY(again.execute(PDFContentTextCommands::createReplaceText(again.text(), 5, 0, QStringLiteral("\n"), std::nullopt)));
    QCOMPARE(again.model().getLines().size(), size_t(2));
    QVERIFY2(again.execute(PDFContentTextCommands::createJoinLines(again.text(), again.model().getLines()[1].firstItem, std::nullopt), &errorText), qPrintable(errorText));
    QCOMPARE(again.model().getLines().size(), size_t(1));
    QCOMPARE(again.model().getGlyphCount(), size_t(6));
    QVERIFY(isAt(glyphMatrices(again.model()).back(), 78, 100));

    // JSON
    const QJsonObject json = PDFContentTextCommands::createJoinLines(enter.text(), 2, std::nullopt)->toJson();
    QCOMPARE(json.value("type").toString(), QStringLiteral("join_lines"));
    QCOMPARE(json.value("position").toInt(), 2);
}

void ContentTextTest::manyRunsAndWrapsCost()
{
    // R9-3 (zadani_overeni.md 6.2: the cost is bounded, the GUI thread is not blocked). A text object of n shows, each in
    // its own character spacing ("k Tc (A) Tj"), has n runs; one of n glyphs, each in its own marked content with
    // /ActualText, has n wraps. The model of the first and the state of the whole range of the second are linear in n:
    // the time of n = 100 000 is less than 60 times the time of n = 5 000 (linear: 20 times; a comparison with every run
    // for each show, or a pass over every wrap for each item: 400 times).
    auto createRuns = [](int count)
    {
        QByteArray content = "BT /F1 1 Tf ";
        for (int k = 0; k < count; ++k)
        {
            content.append(QByteArray::number(k) + " Tc (A) Tj ");
        }
        content.append("ET");
        return content;
    };
    auto createWraps = [](int count)
    {
        QByteArray content = "BT /F1 1 Tf ";
        for (int k = 0; k < count; ++k)
        {
            content.append("/Span <</ActualText (A)>> BDC (A) Tj EMC ");
        }
        content.append("ET");
        return content;
    };

    ContentTextFixture smallRuns(createRuns(5000));
    ContentTextFixture largeRuns(createRuns(100000));
    QVERIFY(smallRuns.isLoaded() && largeRuns.isLoaded());
    const PDFContentNodeId smallRunsId = smallRuns.text().node;
    const PDFContentNodeId largeRunsId = largeRuns.text().node;
    QCOMPARE(PDFContentTextModel::create(*smallRuns.container(), smallRunsId).getRuns().size(), size_t(5000));
    QCOMPARE(PDFContentTextModel::create(*largeRuns.container(), largeRunsId).getRuns().size(), size_t(100000));

    const qint64 smallRunsTime = measure(3, [&]() { PDFContentTextModel::create(*smallRuns.container(), smallRunsId); });
    const qint64 largeRunsTime = measure(2, [&]() { PDFContentTextModel::create(*largeRuns.container(), largeRunsId); });
    QVERIFY2(largeRunsTime < 60 * timeFactor() * smallRunsTime, qPrintable(QStringLiteral("runs: %1 ns against %2 ns").arg(largeRunsTime).arg(smallRunsTime)));

    // Two equal states are one run (the hash finds the earlier run): 0 Tc, 1 Tc, 0 Tc gives two runs
    ContentTextFixture equalRuns("BT /F1 10 Tf 0 Tc (A) Tj 1 Tc (A) Tj 0 Tc (B) Tj ET");
    const PDFContentTextModel equalModel = equalRuns.model();
    QCOMPARE(equalModel.getRuns().size(), size_t(2));
    QCOMPARE(equalModel.getItems()[2].run, equalModel.getItems()[0].run);

    ContentTextFixture smallWraps(createWraps(5000));
    ContentTextFixture largeWraps(createWraps(100000));
    const PDFContentTextModel smallWrapModel = smallWraps.model();
    const PDFContentTextModel largeWrapModel = largeWraps.model();
    QCOMPARE(smallWrapModel.getWraps().size(), size_t(5000));
    QCOMPARE(largeWrapModel.getWraps().size(), size_t(100000));

    const PDFContentTextRangeState largeState = largeWrapModel.getRangeState(0, largeWrapModel.getItemCount());
    QVERIFY(largeState.isInActualText);
    QCOMPARE(largeState.glyphCount, size_t(100000));

    const qint64 smallWrapsTime = measure(5, [&]() { smallWrapModel.getRangeState(0, smallWrapModel.getItemCount()); });
    const qint64 largeWrapsTime = measure(2, [&]() { largeWrapModel.getRangeState(0, largeWrapModel.getItemCount()); });
    QVERIFY2(largeWrapsTime < 60 * timeFactor() * smallWrapsTime, qPrintable(QStringLiteral("wraps: %1 ns against %2 ns").arg(largeWrapsTime).arg(smallWrapsTime)));

    // The sweep is exact: a range of the glyph behind the last wrap is in no wrap, a range of the last glyph of a wrap is
    ContentTextFixture partly("BT /F1 10 Tf (A) Tj /Span <</ActualText (B)>> BDC (B) Tj EMC (A) Tj ET");
    const PDFContentTextModel partlyModel = partly.model();
    QVERIFY(!partlyModel.getRangeState(0, 1).isInActualText);
    QVERIFY(partlyModel.getRangeState(1, 1).isInActualText);
    QVERIFY(!partlyModel.getRangeState(2, 1).isInActualText);
    QVERIFY(partlyModel.getRangeState(0, 3).isInActualText);
    QVERIFY(!partlyModel.getRangeState(1, 0).isInActualText);
}

void ContentTextTest::hardLineEndWithWrap()
{
    // R9-4 (zadani_jadro.md 4.7: Enter splits the line): with the wrap on (width 100), "AB" at (0, 100) in /F1 10 gets
    // " ", Enter, "BA". The line "AB " ends with a space, but Enter made a hard line end: two lines, "AB " at (0, 100)
    // (A 7, B 6.5, the space 3), "BA" at (0, 88) (1.2 x 10 below) - also after the write and a reading of the content.
    const PDFContentTextWrapOptions wrap{ true, 100.0, PDFContentTextAlignment::Left };
    ContentTextFixture fixture("BT /F1 10 Tf 0 100 Td (AB) Tj ET");
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), 2, 0, QStringLiteral(" \nBA"), wrap)));

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    for (const PDFContentTextModel& model : { fixture.model(), reread->model() })
    {
        QCOMPARE(model.getText(), QStringLiteral("AB \nBA"));
        const std::vector<QTransform> matrices = glyphMatrices(model);
        QCOMPARE(matrices.size(), size_t(5));
        QVERIFY(isAt(matrices[2], 13.5, 100));
        QVERIFY(isAt(matrices[3], 0, 88));
        QVERIFY(isAt(matrices[4], 6.5, 88));
    }
    const std::vector<QTransform> tree = treeMatrices(*reread);
    QCOMPARE(tree.size(), size_t(5));
    QVERIFY(isAt(tree[3], 0, 88));

    // The hard line end is in the content: typing with the wrap after the reading keeps the two lines (it does not join
    // "BA" to the line, which ends with a space) - in the session of the read document and in the first session
    for (ContentTextFixture* target : { reread.get(), &fixture })
    {
        QVERIFY(target->execute(PDFContentTextCommands::createReplaceText(target->text(), 5, 0, QStringLiteral("A"), wrap)));
        QCOMPARE(target->model().getText(), QStringLiteral("AB \nBAA"));
        QVERIFY(isAt(glyphMatrices(target->model())[5], 13.5, 88));
    }

    // The hard line end belongs to the start of the line: an item inserted in front of its first item takes it, so does
    // the item, which follows the removed first item (the line "BAA" of the read text begins at the item 3)
    const PDFContentTextModel readModel = reread->model();
    QVERIFY(readModel.getItems()[3].isParagraphStart);
    QVERIFY(!readModel.getItems()[4].isParagraphStart);
    const PDFContentTextModel front = readModel.inserted(3, { createF1Glyph(readModel.getItems()[3].run, 'B') }, true);
    QVERIFY(front.getItems()[3].isParagraphStart);
    QVERIFY(!front.getItems()[4].isParagraphStart);
    QCOMPARE(front.wrapped(100.0, 0, 0.0).getText(), QStringLiteral("AB \nBBAA"));
    const PDFContentTextModel removed = readModel.removed(3, 1);
    QVERIFY(removed.getItems()[3].isParagraphStart);
    QCOMPARE(removed.wrapped(100.0, 0, 0.0).getText(), QStringLiteral("AB \nAA"));

    // Undo and redo restore the content: after the redo the line end is hard again
    ContentTextFixture undone("BT /F1 10 Tf 0 100 Td (AB) Tj ET");
    QVERIFY(undone.execute(PDFContentTextCommands::createReplaceText(undone.text(), 2, 0, QStringLiteral(" \nBA"), wrap)));
    QVERIFY(undone.session()->undo().has_value());
    QCOMPARE(undone.model().getText(), QStringLiteral("AB"));
    QVERIFY(undone.session()->redo().has_value());
    QCOMPARE(undone.model().getText(), QStringLiteral("AB \nBA"));
    PDFContentTextProperties larger;
    larger.fontSize = 12.0;
    larger.wrap = wrap;
    QVERIFY(undone.execute(PDFContentTextCommands::createSetTextProperties(undone.text(), 0, 1, larger)));
    QCOMPARE(undone.model().getText(), QStringLiteral("AB \nBA"));

    // A wrapped paragraph is one paragraph after the write and a reading: "AB AB AB" wrapped to 30 is "AB AB " and "AB"
    // (the second line is begun by the wrap); "A " typed in front of the read text wraps the whole again: "A AB " (7 + 3 +
    // 13.5 + 3 = 26.5), "AB AB" at (0, 88)
    ContentTextFixture paragraph("BT /F1 10 Tf 0 100 Td (AB AB AB) Tj ET");
    const PDFContentTextWrapOptions narrow{ true, 30.0, PDFContentTextAlignment::Left };
    PDFContentTextProperties properties;
    properties.wrap = narrow;
    QVERIFY(paragraph.execute(PDFContentTextCommands::createSetTextProperties(paragraph.text(), 0, 8, properties)));
    const std::unique_ptr<ContentTextFixture> paragraphReread = paragraph.reread();
    QCOMPARE(paragraphReread->model().getText(), QStringLiteral("AB AB \nAB"));
    QVERIFY(paragraphReread->execute(PDFContentTextCommands::createReplaceText(paragraphReread->text(), 0, 0, QStringLiteral("A "), narrow)));
    const PDFContentTextModel rewrapped = paragraphReread->model();
    QCOMPARE(rewrapped.getText(), QStringLiteral("A AB \nAB AB"));
    QVERIFY(isAt(glyphMatrices(rewrapped)[5], 0, 88));

    // Enter in the middle of a wrapped line, then Enter at the end of the text: three hard lines, each kept by the wrap
    ContentTextFixture twice("BT /F1 10 Tf 0 100 Td (AB AB) Tj ET");
    QVERIFY(twice.execute(PDFContentTextCommands::createReplaceText(twice.text(), 3, 0, QStringLiteral("\n"), wrap)));
    QVERIFY(twice.execute(PDFContentTextCommands::createReplaceText(twice.text(), twice.model().getItemCount(), 0, QStringLiteral("\nB"), wrap)));
    const std::unique_ptr<ContentTextFixture> twiceReread = twice.reread();
    QCOMPARE(twiceReread->model().getText(), QStringLiteral("AB \nAB\nB"));
    QVERIFY(twiceReread->execute(PDFContentTextCommands::createReplaceText(twiceReread->text(), 0, 0, QStringLiteral("B"), wrap)));
    QCOMPARE(twiceReread->model().getText(), QStringLiteral("BAB \nAB\nB"));
}

void ContentTextTest::hardLineEndOfOtherContent()
{
    // R9-4, a text this tool did not write (pdfcontenttextwriter.h): a line begun by Tm ends the paragraph before it, a
    // line begun by Td continues the line before, which ends with a space (the rule of the wrap). "A" typed with the
    // wrap (width 100) behind "BA": Tm keeps the two lines, Td joins them into "AB BAA".
    const PDFContentTextWrapOptions wrap{ true, 100.0, PDFContentTextAlignment::Left };
    ContentTextFixture byMatrix("BT /F1 10 Tf 0 100 Td (AB ) Tj 1 0 0 1 0 88 Tm (BA) Tj ET");
    QVERIFY(byMatrix.execute(PDFContentTextCommands::createReplaceText(byMatrix.text(), 5, 0, QStringLiteral("A"), wrap)));
    QCOMPARE(byMatrix.model().getText(), QStringLiteral("AB \nBAA"));

    ContentTextFixture byOffset("BT /F1 10 Tf 0 100 Td (AB ) Tj 0 -12 Td (BA) Tj ET");
    QVERIFY(byOffset.execute(PDFContentTextCommands::createReplaceText(byOffset.text(), 5, 0, QStringLiteral("A"), wrap)));
    QCOMPARE(byOffset.model().getText(), QStringLiteral("AB BAA"));
    QVERIFY(isAt(glyphMatrices(byOffset.model())[3], 16.5, 100));

    // A Tm inside of a line (on the base line of the show before) is no line end: only the first item of a line has it
    ContentTextFixture inside("BT /F1 10 Tf 0 100 Td (AB ) Tj 1 0 0 1 16.5 100 Tm (BA) Tj ET");
    const PDFContentTextModel insideModel = inside.model();
    QCOMPARE(insideModel.getLines().size(), size_t(1));
    QVERIFY(!insideModel.getItems()[3].isParagraphStart);
    QVERIFY(byMatrix.model().getItems()[3].isParagraphStart);

    // Without the wrap nothing is joined (the lines keep their places)
    ContentTextFixture unwrapped("BT /F1 10 Tf 0 100 Td (AB ) Tj 0 -12 Td (BA) Tj ET");
    QVERIFY(unwrapped.execute(PDFContentTextCommands::createReplaceText(unwrapped.text(), 5, 0, QStringLiteral("A"), std::nullopt)));
    QCOMPARE(unwrapped.model().getText(), QStringLiteral("AB \nBAA"));
}

void ContentTextTest::showOperatorsKeepPositions_data()
{
    // R9-5 and the row (3) of the depth of R9: a text with ', ", T* or TD gets one glyph typed at its end; the glyphs,
    // which were there, keep their places by ISO 32000-2, 9.4.2 - 9.4.4, read back from the written content by the tree
    // builder of stage E0 (independent of the model) to 0.001 unit. /F1 10: A 7, B 6.5, the space 3 (code 32).
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("typed");
    QTest::addColumn<QList<QPointF>>("positions");

    // " sets Tw 3 and Tc 2 before it shows (Table 107: aw Tw ac Tc string '): the line at 100 - 12; B 6.5 + 2 = 8.5, the
    // space 3 + 2 + 3 = 8, so B at 16.5; the typed A takes the state of the run in front of it (A at 16.5 + 8.5 = 25)
    QTest::newRow("quotedbl") << QByteArray("BT /F1 10 Tf 12 TL 0 100 Td (A) Tj 3 2 (B B) \" ET") << QStringLiteral("A")
                              << QList<QPointF>{ { 0, 100 }, { 0, 88 }, { 8.5, 88 }, { 16.5, 88 }, { 25, 88 } };

    // ' = T* and Tj: B at (0, 88), A at 6.5, the typed B at 13.5
    QTest::newRow("quote") << QByteArray("BT /F1 10 Tf 12 TL 0 100 Td (A) Tj (BA) ' ET") << QStringLiteral("B")
                           << QList<QPointF>{ { 0, 100 }, { 0, 88 }, { 6.5, 88 }, { 13.5, 88 } };

    // T* by TL 14: (0, 86)
    QTest::newRow("T*") << QByteArray("BT /F1 10 Tf 14 TL 0 100 Td (A) Tj T* (BA) Tj ET") << QStringLiteral("B")
                        << QList<QPointF>{ { 0, 100 }, { 0, 86 }, { 6.5, 86 }, { 13.5, 86 } };

    // 5 -15 TD = 15 TL and 5 -15 Td: (5, 85); T* then by TL 15: (5, 70); the typed B at 5 + 7 = 12
    QTest::newRow("TD") << QByteArray("BT /F1 10 Tf 0 100 Td (A) Tj 5 -15 TD (BA) Tj T* (A) Tj ET") << QStringLiteral("B")
                        << QList<QPointF>{ { 0, 100 }, { 5, 85 }, { 11.5, 85 }, { 5, 70 }, { 12, 70 } };

    // " with the same spacings as the state (0 0): no change of the state, the line at 88
    QTest::newRow("quotedbl unchanged") << QByteArray("BT /F1 10 Tf 12 TL 0 100 Td (A) Tj 0 0 (BA) \" ET") << QStringLiteral("B")
                                        << QList<QPointF>{ { 0, 100 }, { 0, 88 }, { 6.5, 88 }, { 13.5, 88 } };
}

void ContentTextTest::showOperatorsKeepPositions()
{
    QFETCH(QByteArray, content);
    QFETCH(QString, typed);
    QFETCH(QList<QPointF>, positions);

    ContentTextFixture fixture(content);
    QVERIFY(fixture.isLoaded());
    QVERIFY(fixture.model().isEditable());
    QVERIFY(fixture.execute(PDFContentTextCommands::createReplaceText(fixture.text(), fixture.model().getItemCount(), 0, typed, std::nullopt)));

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    const std::vector<QTransform> tree = treeMatrices(*reread);
    QCOMPARE(tree.size(), size_t(positions.size()));
    for (qsizetype i = 0; i < positions.size(); ++i)
    {
        QVERIFY2(isAt(tree[size_t(i)], positions[i].x(), positions[i].y()), qPrintable(QStringLiteral("glyph %1 at %2 %3").arg(i).arg(tree[size_t(i)].dx()).arg(tree[size_t(i)].dy())));
    }
}

void ContentTextTest::propertyChangeKeepsGapsInLine()
{
    // R9-14 (zadani_jadro.md 4.7: only the rest of the line behind the change moves, by the changed advances). Two shows
    // on one base line of /F1 10, the second placed by "30 0.004 Td" (on the line: |0.004| <= 0.001 x 10; not a pure
    // move along the base line, so no spacer): A at (0, 100), B at (30, 100.004). A gets the size 20: its advance 0.7 x 20
    // = 14 grows by 7, B moves by 7 to (37, 100.004) - the gap of the Td stays.
    ContentTextFixture fixture("BT /F1 10 Tf 0 100 Td (A) Tj 30 0.004 Td (B) Tj ET");
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getItemCount(), size_t(2));
    QCOMPARE(model.getLines().size(), size_t(1));

    PDFContentTextProperties properties;
    properties.fontSize = 20.0;
    QVERIFY(fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 0, 1, properties)));

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    for (const std::vector<QTransform>& matrices : { glyphMatrices(fixture.model()), treeMatrices(*reread) })
    {
        QCOMPARE(matrices.size(), size_t(2));
        QVERIFY(isAt(matrices[0], 0, 100));
        QVERIFY(isAt(matrices[1], 37, 100.004));
    }

    // A gap of a Tm of another scale in the line: "2 0 0 2 40 100 Tm" puts B at 40 (its text space is twice as large);
    // the character spacing 1 of the A (advance 7 + 1 = 8) moves B by 1 to 41
    ContentTextFixture scaled("BT /F1 10 Tf 0 100 Td (A) Tj 2 0 0 2 40 100 Tm (B) Tj ET");
    QCOMPARE(scaled.model().getLines().size(), size_t(1));
    PDFContentTextProperties spacing;
    spacing.characterSpacing = 1.0;
    QVERIFY(scaled.execute(PDFContentTextCommands::createSetTextProperties(scaled.text(), 0, 1, spacing)));
    const std::vector<QTransform> scaledTree = treeMatrices(*scaled.reread());
    QCOMPARE(scaledTree.size(), size_t(2));
    QVERIFY(isAt(scaledTree[0], 0, 100));
    QVERIFY(isAt(scaledTree[1], 41, 100));
    QVERIFY(isNear(scaledTree[1].m11(), 2.0));
}

void ContentTextTest::fontChangeInsideLine()
{
    // The row (9) of the depth of R9: the font of the middle glyph of "ABA" (/F1 10) changed (a fallback font of the
    // system, QE.1): the A in front keeps its place (0, 100), B stays at 7, and the A behind moves to 7 + w x 10, where w
    // is the width of the new glyph, which the written font gives (/Widths of the written Type 3 font x its FontMatrix,
    // ISO 32000-2, 9.6.4) - read back by the tree builder, not taken from the model
    ContentTextFixture fixture("BT /F1 10 Tf 0 100 Td (ABA) Tj ET");
    PDFContentTextProperties properties;
    properties.font = PDFContentFontRequest{ QStringLiteral("Arial"), false, false, PDFFontPointer() };
    QString errorText;
    if (!fixture.execute(PDFContentTextCommands::createSetTextProperties(fixture.text(), 1, 1, properties), &errorText))
    {
        QSKIP("no font of the system for the fallback font");
    }

    const std::unique_ptr<ContentTextFixture> reread = fixture.reread();
    QVERIFY(reread);
    std::vector<PDFContentTextItem> glyphs;
    for (const PDFContentNodeId id : reread->nodes(PDFContentNodeKind::TextShow))
    {
        for (const PDFContentTextItem& item : reread->container()->getNode(id)->getData().textItems)
        {
            if (item.kind == PDFContentTextItem::Kind::Glyph)
            {
                glyphs.push_back(item);
            }
        }
    }
    QCOMPARE(glyphs.size(), size_t(3));
    QVERIFY(glyphs[1].width.has_value());
    QVERIFY(isAt(glyphs[0].textMatrix, 0, 100));
    QVERIFY(isAt(glyphs[1].textMatrix, 7, 100));
    QVERIFY(isAt(glyphs[2].textMatrix, 7 + *glyphs[1].width * 10.0, 100));
    QVERIFY(*glyphs[1].width > 0.0);

    // The model of the session (what the canvas shows before a reload) has the same places
    const std::vector<QTransform> matrices = glyphMatrices(fixture.model());
    QCOMPARE(matrices.size(), size_t(3));
    QVERIFY(isAt(matrices[1], 7, 100));
    QVERIFY(isAt(matrices[2], 7 + *glyphs[1].width * 10.0, 100));
}

void ContentTextTest::insertedLinesAtOnce()
{
    // R9-13: PDFContentTextModel::insertedLines, a text with line breaks in one pass, as Enter does it line by line.
    // "AB" at (20, 30) and "A" at (20, 10) in /F1 10 (TL 0: the leading 1.2 x 10 = 12).
    ContentTextFixture fixture("BT /F1 10 Tf 20 30 Td (AB) Tj 0 -20 Td (A) Tj ET");
    const PDFContentTextModel model = fixture.model();

    // "A", Enter, "BB", Enter inserted behind the first A: "AA" at 30, "BB" at (20, 18), the B, which was behind the
    // place, begins the third line at (20, 6), the last line moves down by 24 to (20, -14); the caret behind the text is
    // in front of that B (4)
    size_t end = 0;
    const PDFContentTextModel inserted = model.insertedLines(1, { { createF1Glyph(0, 'A') }, { createF1Glyph(0, 'B'), createF1Glyph(0, 'B') }, { } }, false, &end);
    QCOMPARE(end, size_t(4));
    QCOMPARE(inserted.getText(), QStringLiteral("AA\nBB\nB\nA"));
    QCOMPARE(inserted.getLines().size(), size_t(4));
    const std::vector<QTransform> matrices = glyphMatrices(inserted);
    QCOMPARE(matrices.size(), size_t(6));
    QVERIFY(isAt(matrices[0], 20, 30));
    QVERIFY(isAt(matrices[1], 27, 30));
    QVERIFY(isAt(matrices[2], 20, 18));
    QVERIFY(isAt(matrices[3], 26.5, 18));
    QVERIFY(isAt(matrices[4], 20, 6));
    QVERIFY(isAt(matrices[5], 20, -14));

    // The new lines begin after a hard line end, the line, which was there, does not (Td in the content)
    const std::vector<PDFContentTextModelItem>& items = inserted.getItems();
    QVERIFY(!items[0].isParagraphStart);
    QVERIFY(items[2].isParagraphStart);
    QVERIFY(items[4].isParagraphStart);
    QVERIFY(!items[5].isParagraphStart);

    // Enter twice at the end of the first line: two empty lines (line markers) at 18 and 6, the caret at the start of the
    // second one (3); the line "A" moves to (20, -14)
    const PDFContentTextModel empty = model.insertedLines(2, { { }, { }, { } }, false, &end);
    QCOMPARE(end, size_t(3));
    QCOMPARE(empty.getText(), QStringLiteral("AB\n\n\nA"));
    QCOMPARE(empty.getItemCount(), size_t(5));
    QVERIFY(isAt(empty.getItems()[2].textMatrix, 20, 18));
    QVERIFY(isAt(empty.getItems()[3].textMatrix, 20, 6));
    QVERIFY(isAt(empty.getItems()[4].textMatrix, 20, -14));

    // Enter at the start of the text, then "A": the first line stays as an empty line at 30, "A" begins the next one at
    // (20, 18) and "AB" continues it (A at 27, B at 34)
    const PDFContentTextModel front = model.insertedLines(0, { { }, { createF1Glyph(0, 'A') } }, false, &end);
    QCOMPARE(end, size_t(2));
    QCOMPARE(front.getText(), QStringLiteral("\nAAB\nA"));
    QVERIFY(isAt(front.getItems()[0].textMatrix, 20, 30));
    QVERIFY(isAt(front.getItems()[1].textMatrix, 20, 18));
    QVERIFY(isAt(front.getItems()[3].textMatrix, 34, 18));
    QVERIFY(isAt(front.getItems()[4].textMatrix, 20, -2));

    // The same as the commands: Enter and typing by ReplaceText give these positions after the write (the leading TL 15)
    ContentTextFixture typed("BT /F1 10 Tf 15 TL 20 30 Td (AB) Tj ET");
    const PDFContentTextModel typedModel = typed.model().insertedLines(2, { { }, { createF1Glyph(0, 'A') } }, false, &end);
    QVERIFY(typed.execute(PDFContentTextCommands::createReplaceText(typed.text(), 2, 0, QStringLiteral("\nA"), std::nullopt)));
    QCOMPARE(glyphMatrices(typedModel).size(), size_t(3));
    QVERIFY(isAt(glyphMatrices(typedModel)[2], 20, 15));
    QVERIFY(isAt(glyphMatrices(typed.reread()->model())[2], 20, 15));

    // Nothing to insert: the model unchanged; one line only: as inserted
    QCOMPARE(model.insertedLines(1, { { } }, false, &end).getItemCount(), size_t(3));
    QCOMPARE(end, size_t(1));
    QCOMPARE(model.insertedLines(1, { { createF1Glyph(0, 'B') } }, false, &end).getText(), QStringLiteral("ABB\nA"));
    QCOMPARE(end, size_t(2));
}

void ContentTextTest::insertedLinesCost()
{
    // R9-13 (zadani_overeni.md 6.2: the cost proportional to the input): "A", Enter, "A", Enter, ... inserted in the
    // middle of a line of 20 000 glyphs at once. 65 536 characters (32 768 lines) cost less than 8 times 4 096 characters
    // (2 048 lines): one pass over the model is about 2.2 times (20 000 + 32 768 against 20 000 + 2 048 items); a copy of
    // the model per line break 16 times.
    QByteArray content = "BT /F1 1 Tf (";
    content.append(QByteArray(20000, 'A'));
    content.append(") Tj ET");
    ContentTextFixture fixture(content);
    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getItemCount(), size_t(20000));

    auto createLines = [](size_t count)
    {
        return std::vector<std::vector<PDFContentTextModelItem>>(count, std::vector<PDFContentTextModelItem>{ createF1Glyph(0, 'A') });
    };

    // The result: 20 000 + 32 768 items in 32 768 lines; the last line is the last new A and the 10 000 glyphs behind the
    // place (at y = -32 767 x 1.2, x = 0.7 + k x 0.7)
    size_t end = 0;
    const PDFContentTextModel large = model.insertedLines(10000, createLines(32768), false, &end);
    QCOMPARE(large.getItemCount(), size_t(52768));
    QCOMPARE(large.getLines().size(), size_t(32768));
    QCOMPARE(end, size_t(42768));
    QVERIFY(isAt(large.getItems()[42767].textMatrix, 0, -32767 * 1.2));
    QVERIFY(isAt(large.getItems().back().textMatrix, 0.7 * 10000, -32767 * 1.2));

    const std::vector<std::vector<PDFContentTextModelItem>> smallLines = createLines(2048);
    const std::vector<std::vector<PDFContentTextModelItem>> largeLines = createLines(32768);
    const qint64 smallTime = measure(3, [&]() { size_t position = 0; model.insertedLines(10000, smallLines, false, &position); });
    const qint64 largeTime = measure(3, [&]() { size_t position = 0; model.insertedLines(10000, largeLines, false, &position); });
    QVERIFY2(largeTime < 8 * timeFactor() * smallTime, qPrintable(QStringLiteral("%1 ns against %2 ns").arg(largeTime).arg(smallTime)));
}

void ContentTextTest::unusualFontsKeepPositions()
{
    // The row (12) of the depth of R9 (zadani_jadro.md 5.2): positions by ISO 32000-2, 9.4.4 of fonts and sizes, which
    // a layout gets wrong easily - the model, and the content written after a typed glyph read back by the tree builder.
    //  - A negative font size: tx = w0 x Tfs = 0.7 x -10 = -7: A at 0, B at -7, the typed A at -7 - 6.5 = -13.5.
    ContentTextFixture negative("BT /F1 -10 Tf 0 100 Td (AB) Tj ET");
    QVERIFY(negative.model().isEditable());
    QVERIFY(negative.execute(PDFContentTextCommands::createReplaceText(negative.text(), 2, 0, QStringLiteral("A"), std::nullopt)));
    for (const std::vector<QTransform>& matrices : { glyphMatrices(negative.model()), treeMatrices(*negative.reread()) })
    {
        QCOMPARE(matrices.size(), size_t(3));
        QVERIFY(isAt(matrices[0], 0, 100));
        QVERIFY(isAt(matrices[1], -7, 100));
        QVERIFY(isAt(matrices[2], -13.5, 100));
    }

    //  - /MissingWidth of the font descriptor (400) for a code outside of /FirstChar 32 ... /LastChar 68 (9.8.1, Table
    //    120): E (69) at 7 moves by 4; the typed E too: A at 0, E at 7, E at 11, B at 15
    ContentTextFixture missing("BT /F1 10 Tf 0 100 Td (AEB) Tj ET");
    QVERIFY(missing.model().isEditable());
    QVERIFY(isNear(missing.model().getItems()[1].advance, 4.0));
    QVERIFY(missing.execute(PDFContentTextCommands::createReplaceText(missing.text(), 2, 0, QStringLiteral("E"), std::nullopt)));
    for (const std::vector<QTransform>& matrices : { glyphMatrices(missing.model()), treeMatrices(*missing.reread()) })
    {
        QCOMPARE(matrices.size(), size_t(4));
        QVERIFY(isAt(matrices[1], 7, 100));
        QVERIFY(isAt(matrices[2], 11, 100));
        QVERIFY(isAt(matrices[3], 15, 100));
    }

    //  - A Type 3 font of the document with /FontMatrix [0.01 0 0 0.01 0 0] (9.6.4): w0 = /Widths x 0.01 - A 0.6, B 0.8
    //    at the size 10: A at 0, B at 6, the typed A at 14
    ContentTextFixture type3("BT /T3 10 Tf 0 100 Td (AB) Tj ET");
    QVERIFY(type3.model().isEditable());
    QVERIFY(type3.execute(PDFContentTextCommands::createReplaceText(type3.text(), 2, 0, QStringLiteral("A"), std::nullopt)));
    QCOMPARE(type3.model().getRuns().size(), size_t(1));
    for (const std::vector<QTransform>& matrices : { glyphMatrices(type3.model()), treeMatrices(*type3.reread()) })
    {
        QCOMPARE(matrices.size(), size_t(3));
        QVERIFY(isAt(matrices[1], 6, 100));
        QVERIFY(isAt(matrices[2], 14, 100));
    }
}

void ContentTextTest::documentType3FontIsNoFallback()
{
    // R9-9 (coordinator's addition for FX7): a fallback font is a Type 3 font of the provider of the session - a new
    // object, whose /FontName has the tag PDFContentFontProvider::FONT_NAME_TAG. The Type 3 font /T3 of the document gets
    // a new font object by SetGlyphUnicode (a provisional reference), but it stays a font of the document: no fallback
    // run, no fallback notice (PDFContentTextRangeState::hasFallback). FX10: the font keeps its reference of the
    // document (the session replaces the object at it).
    ContentTextFixture fixture("BT /T3 10 Tf 0 100 Td (AB) Tj ET");
    QVERIFY(!fixture.model().getRuns().front().isFallback);
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentTextCommands::createSetGlyphUnicode(fixture.text(), 1, QStringLiteral("Q")), &errorText), qPrintable(errorText));

    const PDFContentTextModel model = fixture.model();
    QCOMPARE(model.getText(), QStringLiteral("AQ"));
    const PDFContentTextRun& run = model.getRuns()[model.getItems()[1].run];
    QVERIFY(run.isType3);
    QVERIFY(run.fontObject.isReference());
    QVERIFY(run.fontObject.getReference().generation != PDFContentEditSession::NEW_OBJECT_GENERATION);
    // /T3 names its /ToUnicode by a reference: the map is the replaced object
    const PDFObject toUnicode = fixture.session()->getObject(run.fontObject).getDictionary()->get("ToUnicode");
    QVERIFY(toUnicode.isReference());
    QVERIFY(fixture.session()->getReplacedObject(toUnicode.getReference()).isStream());
    QVERIFY(!run.isFallback);
    QVERIFY(!model.getRangeState(0, 2).hasFallback);

    // A fallback font of the provider (the Cyrillic Zhe, no code of /F1) is one: its /FontName begins with the tag
    // (stage E7: a Type 3 one - /F1 names the variable family, ContentTextFixture::createType3FallbackDocument)
    ContentTextFixture typed(ContentTextFixture::createType3FallbackDocument("BT /F1 10 Tf 20 30 Td (A) Tj ET"));
    QVERIFY(typed.execute(PDFContentTextCommands::createReplaceText(typed.text(), 1, 0, QString(QChar(0x0416)), std::nullopt)));
    const PDFContentTextModel typedModel = typed.model();
    const PDFContentTextRun& fallbackRun = typedModel.getRuns()[typedModel.getItems()[1].run];
    QVERIFY(fallbackRun.isFallback);
    QVERIFY(fallbackRun.textState.font->getFontDescriptor()->fontName.startsWith(PDFContentFontProvider::FONT_NAME_TAG));
    QVERIFY(typedModel.getRangeState(1, 1).hasFallback);
}

int main(int argc, char** argv)
{
    // The fallback fonts come from the fonts of the system. The platform offscreen of the test runs
    // looks for them in the folder of Qt only on Windows: the folder of the system is given to it
    // (on Linux it uses fontconfig and finds them itself).
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR"))
    {
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR").isEmpty() ? QByteArray("C:/Windows/Fonts") : qgetenv("WINDIR") + "/Fonts");
    }
#endif

    QGuiApplication application(argc, argv);
    ContentTextTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_contenttexttest.moc"
