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

// Edit Content, stage E7, package P71c: the card Text and the texts of the tool with the embedded fonts.
//
// =====================================================================================================================
// CONTRACT 6 - the GUI and the texts
// =====================================================================================================================
//
// (The files, which carry this contract, are a card, an editor, resources and documents, not headers: it is written
// here, in the test, which proves it, and step by step in GUI_overhaul/phase2_briefs/pe7_p71c.md. The fonts are the
// contracts 2 - 5 of pdfcontentfontembedding.h and pdfcontentfonts.h.)
//
// WHAT THE CORE GIVES. A new text, and a character the font of an edited text cannot write, is written in an
// EMBEDDED SUBSET OF A TRUETYPE FONT (a Type 0 font: its glyphs are outlines, every rendering mode of ISO 32000-2,
// 9.3.6 applies to it), when the face of the system font can be embedded so; else in a TYPE 3 FONT made from the
// outlines, as before the stage (its glyphs are small pictures: the rendering mode has no effect on them). A text is
// Type 3 now for one of these reasons: the system font has other outlines than TrueType ones (CFF), it is a variable
// font, the family has no face of the bold or italic style asked for (the system would fake it), the subsetter refuses
// the face or a glyph of it (a damaged font, a hinting table above its limit - the face then stays Type 3 for the rest
// of the session), the session has too many faces in use (pdfcontentfonts.h, MAXIMUM_EMBEDDED_FACES), the character
// came from another font of the computer, which is one of those, the text was written by an earlier version of the
// tool, or the document itself uses a Type 3 font.
//
//   1 THE ROWS *Rendering* AND *Add to the clipping path* of the card Text (editContentTextRendering,
//     editContentTextClip) are ENABLED, WHEN NO GLYPH THE CARD ACTS ON IS IN A TYPE 3 FONT, and disabled with the note
//     (editContentTextType3Note) otherwise - the condition the card has today, PDFContentTextRangeState::hasType3 of
//     the range (a glyph of the range is in a run with PDFContentTextRun::isType3), which SetTextProperties refuses a
//     rendering mode by. Nothing of it changes for a text, which exists:
//       - typing with a selection: the selected characters; typing without one: the character in front of the caret
//         (what the card SHOWS; what it sets then is pending for the NEXT typed character, which may go to a Type 3
//         font all the same - rule 3 b below applies to it);
//       - texts selected as wholes: all of their characters, of every selected text (a MIXED selection - one Type 3
//         glyph among embedded ones, or one Type 3 text among others - disables the rows: the command would be
//         refused for the whole range).
//     A run of an embedded font of the session is no Type 3 run (contract 3), so the rows are enabled for it without
//     a change of the card.
//   2 A NEW TEXT BEFORE ITS FIRST CHARACTER (the editor has a pending new text and is not typing; today the card says
//     "Type 3" for it without asking): the rows are enabled, when PDFContentFontProvider::isEmbeddable of the request
//     { family = PDFAppEditContentTextEditor::getNewTextFamily() } is true - the provider of the session of the
//     context -, and disabled with the note otherwise. (A family, whose license forbids embedding, is not embeddable:
//     the rows stay disabled until the first character, which another font of the computer writes; then point 1
//     decides. The note of point 4 says so.)
//   3 A RENDERING MODE CHOSEN BEFORE THE FIRST CHARACTER is a pending property of the new text like the spacing. Two
//     rules keep the screen and the page true:
//       a  when a pending property is set while the new text is pending and the request of the new text is not
//          embeddable afterwards (the user chose another family), the pending rendering mode is forgotten: the
//          disabled rows show Fill and no clipping, and that is what the text gets;
//       b  the first character is written by AddText and the other pending properties by ONE SetTextProperties in the
//          same undo step; when the new text has a glyph in a Type 3 font all the same (the family lacks the
//          character and another font wrote it, or the subsetter refused its glyph), the rendering mode is left out of
//          that command - the command would be refused as a whole and the other properties (the spacing, the rise)
//          would be lost with it. The same rule holds for TYPING into a text without a selection
//          (PDFAppEditContentTextEditor::replace - typing, paste, the input method; the only other place, which
//          applies pending properties): after ReplaceText, when the typed characters have a glyph in a Type 3 font,
//          the rendering mode is left out of the SetTextProperties of THIS command only, a command without any other
//          property is not run (it would be refused - "There is nothing to change." - with the notice of a refused
//          change at every such key press), and the typing and the properties stay one undo step (one macro).
//          WHAT THE CARD SHOWS AFTERWARDS: the pending properties are those of the next typed character(s), and every
//          typing ends them (replace and createNewText clear them) - the mode the Type 3 character could not take is not
//          kept for a later character either. The card then acts on the typed character in front of the caret and shows
//          it as it is: the rows disabled with the note of a text, which exists, Rendering its own mode (Fill, the row 0)
//          and no clipping.
//   4 THE NOTE of the disabled rows, one label with one of two texts:
//       for a text, which exists (point 1):
//         "This text, or a part of it, uses a Type 3 font, whose glyphs are drawn as small pictures: it cannot be
//          stroked or added to the clipping path, so Rendering and Add to the clipping path are not available. A new
//          text gets such a font, when its system font cannot be embedded with TrueType outlines (for example a font
//          with other outlines, a variable font, a bold or italic style the family does not have, a font this tool
//          cannot read, or too many different fonts in one session). Convert to Paths gives it an outline."
//       for a new text before its first character (point 2), %1 = the family:
//         "%1 cannot be embedded with TrueType outlines (for example a font with other outlines, a variable font, a
//          font whose license forbids it, a font this tool cannot read, or too many different fonts in one session), so
//          a text in it is written in a Type 3 font or in another font of this computer. The glyphs of a Type 3 font are
//          drawn as small pictures: such a text cannot be stroked or added to the clipping path, so Rendering and Add to
//          the clipping path are not available."
//     The reasons in the parentheses are examples ("for example"); their last two clauses are true for every other
//     reason of the code - a face the subsetter refuses (a damaged glyph, a hinting table above its limit) is "a font
//     this tool cannot read", the limit of the faces in use of a session is "too many different fonts in one
//     session". Neither note says that the rendering mode has "no effect" (an old text did: ISO 32000-2, 9.3.6 - the
//     modes 3 and 7 do hide a Type 3 text; NOTES.txt says so). The note of the font ("System font · embedded as a
//     subset when the changes are applied.") stays: it is true for both kinds of fonts.
//   5 NO OTHER TEXT OF THE GUI NAMES TYPE 3 FOR A NEW TEXT (checked: the notices "Fallback font used", "Fallback font",
//     the status text of the tool Text and the accessible texts speak of "a fallback font made from the system font").
//     One of them is not exact for an embedded new text (R72-10, NOT changed in this stage - the owner decided the
//     wording in a later pass with the other texts of the tool): every first typing of a character in a new text is
//     marked "Fallback font" and its notice says that the character "is not in the embedded subset" and is written
//     "with a fallback font", while the character goes into a new version of the same embedded subset. The comments,
//     which said "Type 3 until stage E7", are rewritten to what is true (pdfappeditcontentcards_text.cpp,
//     pdfappeditcontenttextedit.cpp, the comments of two rows of tst_contentappendertest.cpp and
//     tst_apptoolcontentclipboardtest.cpp).
//   6 THE CANVAS needs no change: the display of the core gives the glyphs of an embedded font of the session with
//     their outlines and its run is no Type 3 run, so the items draw its rendering mode (stroked, invisible in
//     Preview) as for every font of a document.
//   7 AN ASSISTANT. The rendering mode 3 or 7 set on a new text in an embedded font really hides it now (before the
//     stage the operation was refused for a Type 3 text). The confirmation of every `apply` still flags it: the data
//     of the result count the text objects with a show in the mode 3 or 7 whatever their font (the row
//     invisibleNewTextIsFlagged of UnitTestsContentFontEmbedding, contract 4), and the question of the bridge lists
//     what those data say (the row applyManyTextsAndInvisible of UnitTestsAppMcpEditCatalog, unchanged).
//   8 THE DOCUMENTS say what is true after the stage (the sentences are in the brief): the help topic
//     (resources/help/tool-edit-content.md: the font of a new text; one sentence, that a text of a document saved
//     earlier gets a second subset of the same font instead of an extended one), resources/mcp/docs/tools/edit.md (the
//     fonts of a new text, the rendering modes of a new text, convert_text_to_paths), NOTES.txt (the entry 9.2.3 /
//     9.6.4), arch/content-editing.md (the line 3 and the bullet "Fonts of new text"; the file stays under 10 KB),
//     GUI_overhaul/tools.md and GUI_overhaul/phase2_stav.md (their lines about stage E7). What's New does not name
//     the font of a new text and is not changed. The rows, which read these files: helpKeyboardSectionMatchesKeyTable
//     and the other rows of UnitTestsAppToolContentHelp (the topic), UnitTestsAppMcpEditDocs (edit.md: every example
//     and every error text of it runs against the tool) - both programs pass unchanged after the edits.
//
// ROWS (this program; the families are registered from the font of the repository - contenttestfonts.h: "PDF4QT Test
// Sans" is embeddable, "PDF4QT Test Variable" is the same face as a variable font and stays Type 3, "PDF4QT Test
// Damaged" is embeddable but its glyph of "Á" is refused by the subsetter; no row reads a font of the machine.
// initTestCase asserts that the three families resolve, and a row, which needs the embedding, asserts that its family
// is embeddable: a regression fails the rows, no row is skipped):
//
//   pendingTextOfVariableFamily      a new text pending in the variable family: Rendering and the clipping row are
//                                    disabled, the note of a new text with the name of the family is shown.
//   pendingTextOfEmbeddableFamily    the same in "PDF4QT Test Sans": both rows enabled, the note hidden.
//   pendingModeWrittenWithFirstCharacter   Stroke chosen in the card before the first character, "A" typed: the text
//                                    has one run of the mode 1 in a Type 0 font; one undo removes the text (one step).
//   pendingModeForgottenForType3Family     Stroke and the character spacing 2 chosen, then the variable family: the card
//                                    shows Fill, the rows disabled; "A" typed: the run is a Type 3 run of the mode 0
//                                    with the character spacing 2 (rule 3 a; 3 b does not act here - the mode is
//                                    forgotten before the first character).
//   typedTextOfEmbeddedFont          after "A" in "PDF4QT Test Sans" (typing): the rows enabled, the note hidden;
//                                    Stroke by the card is accepted (the undo stack grows by one, the run has the
//                                    mode 1).
//   mixedSelectionDisablesRows       "AB" in "PDF4QT Test Sans", the family of "B" changed to the variable one: the
//                                    text selected as a whole has the rows disabled and the note of an existing text;
//                                    typing with "A" selected has them enabled.
//   documentType3Text                a text of a Type 3 font of the document (a font of the test with glyph
//                                    procedures) selected: disabled, the note of an existing text.
//   typedType3CharacterKeepsProperties   rule 3 b for typing: "A" in the damaged family (embedded), no selection,
//                                    Stroke and the character spacing 2 by the card (pending), "Á" typed (its glyph is
//                                    refused: Type 3) - the typed character is a Type 3 run of the mode 0 with Tc 2,
//                                    "A" keeps Tc 0, the typing and the properties are one undo step; afterwards no
//                                    property is pending and a card shows "Á": the rows disabled with the note of a
//                                    text, which exists, Rendering the row 0 (Fill), no clipping.
//   pendingTextOfDamagedFamily       rule 3 b for a new text: pending in the damaged family (the rows enabled, the
//                                    mode kept by rule 3 a), Stroke and the spacing 2 by the card, "Á" typed as the
//                                    first character: a Type 3 run of the mode 0 with Tc 2, one undo step.
//   typedType3CharacterWithOnlyMode  rule 3 b for typing with ONLY Stroke pending: "Á" typed after "A" of the damaged
//                                    family - no command refused (commandRefused not emitted, getLastRefusalText
//                                    empty), a Type 3 run of the mode 0, one undo step.
//   pendingTextWithOnlyMode          the same for a new text: only Stroke pending, "Á" typed as the first character.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_text.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_text.h"
#include "pdfappeditcontentview.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfonts.h"
#include "pdfcontenttext.h"
#include "pdfcontentundostack.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdffluentwidgets.h"
#include "pdffont.h"

#include <QApplication>
#include <QCheckBox>
#include <QPointer>
#include <QSignalSpy>
#include <QVBoxLayout>
#include <QtTest>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using Editor = pdf::PDFAppEditContentTextEditor;
using Families = pdftest::ContentTestFonts;

/// Documents and helpers of the rows
class ContentFontsTestHelper
{
public:
    ContentFontsTestHelper() = delete;

    using D = pdftest::ContentTestDocuments;

    /// One page [0 0 200 200] with the red square 100 20 50 50 and no font: every font of a row is a font the row makes
    static pdf::PDFDocumentPointer createDocument()
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("1 0 0 rg 100 20 50 50 re f\n"));
        builder.mergeTo(page, D::createDictionaryObject({ { "Contents", contents } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// One page [0 0 200 200] with the text "AB" (a square and a bar) of the Type 3 font /T3 of the test
    /// (ContentTestDocuments::addType3FontObject, Plain: glyph procedures, /ToUnicode) and no other font
    static pdf::PDFDocumentPointer createType3TextDocument()
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("BT /T3 20 Tf 20 150 Td (AB) Tj ET\n"));
        const pdf::PDFObject resources = D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "T3", D::addType3FontObject(&builder) } }) } });
        builder.mergeTo(page, D::createDictionaryObject({ { "Contents", contents }, { "Resources", resources } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// The note of the disabled rows for a text, which exists (contract 6, point 4)
    static QString getExistingTextNote()
    {
        return QStringLiteral("This text, or a part of it, uses a Type 3 font, whose glyphs are drawn as small pictures: it cannot be stroked or added to the "
                              "clipping path, so Rendering and Add to the clipping path are not available. A new text gets such a font, when its system font "
                              "cannot be embedded with TrueType outlines (for example a font with other outlines, a variable font, a bold or italic style the "
                              "family does not have, a font this tool cannot read, or too many different fonts in one session). Convert to Paths gives it an "
                              "outline.");
    }

    /// The note of the disabled rows for a new text before its first character in \p family (contract 6, point 4)
    static QString getNewTextNote(const QString& family)
    {
        return family + QStringLiteral(" cannot be embedded with TrueType outlines (for example a font with other outlines, a variable font, a font whose "
                                       "license forbids it, a font this tool cannot read, or too many different fonts in one session), so a text in it is "
                                       "written in a Type 3 font or in another font of this computer. The glyphs of a Type 3 font are drawn as small pictures: "
                                       "such a text cannot be stroked or added to the clipping path, so Rendering and Add to the clipping path are not "
                                       "available.");
    }

    /// The run of the glyph \p glyph (0 = the first glyph) of the model, nullptr if there is no such glyph
    static const pdf::PDFContentTextRun* getGlyphRun(const pdf::PDFContentTextModel& model, size_t glyph)
    {
        size_t index = 0;
        for (const pdf::PDFContentTextModelItem& item : model.getItems())
        {
            if (item.isGlyph() && index++ == glyph)
            {
                return item.run < model.getRuns().size() ? &model.getRuns()[item.run] : nullptr;
            }
        }
        return nullptr;
    }

    static std::vector<pdf::PDFContentNodeReference> findTexts(const Context* context)
    {
        return D::findNodeReferences(context->getContainer(), pdf::PDFContentNodeKind::TextObject);
    }

    static size_t getUndoPosition(const Context* context)
    {
        return context->getSession()->getUndoStack()->getPosition();
    }

    static void fillRegistry(Registry* registry)
    {
        pdf::PDFAppEditContentTools::registerParts(registry);
        pdf::PDFAppEditContentItems::registerParts(registry);
        pdf::PDFAppEditContentTextTools::registerParts(registry);
        pdf::PDFAppEditContentTextEdit::registerParts(registry);
        pdf::PDFAppEditContentTextCards::registerParts(registry);
    }

    static int timeout(int milliseconds)
    {
        return milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor();
    }

    /// A regular request of \p family is embeddable by the provider of the session of the context
    static bool isEmbeddable(Context* context, const QString& family)
    {
        pdf::PDFContentFontRequest request;
        request.family = family;
        return context->getSession()->getFontProvider()->isEmbeddable(request);
    }

    /// The run of the last glyph of the model, nullptr if it has none
    static const pdf::PDFContentTextRun* getLastGlyphRun(const pdf::PDFContentTextModel& model)
    {
        return model.getGlyphCount() > 0 ? getGlyphRun(model, model.getGlyphCount() - 1) : nullptr;
    }
};

/// A canvas over a context of the text parts of the registry in a window
class ContentFontsTestFixture
{
public:
    explicit ContentFontsTestFixture(pdf::PDFDocumentPointer document)
    {
        ContentFontsTestHelper::fillRegistry(&registry);
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);

        window = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(window);
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        window->resize(800, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
    }

    ~ContentFontsTestFixture()
    {
        pdf::PDFDeferredDeletion::retire(window.data());
        pdf::PDFDeferredDeletion::retire(context.data());
        pdf::PDFDeferredDeletion::flush();
    }

    bool showPage(pdf::PDFInteger pageIndex)
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(pageIndex);
        if (!context->getContainer() && !loaded.wait(ContentFontsTestHelper::timeout(15000)))
        {
            return false;
        }
        QCoreApplication::processEvents();
        pdf::PDFAppEditContentView* view = canvas->getView();
        view->setZoom(72.0 / view->logicalDpiX());
        view->centerOn(QPointF(100.0, 100.0));
        window->activateWindow();
        const bool isActive = QTest::qWaitForWindowActive(window);
        Q_UNUSED(isActive);
        view->setFocus();
        QCoreApplication::processEvents();
        return context->getContainer() && context->isEditingAllowed();
    }

    /// A new text pending at 50 40 of the page in a family of the system (the tool Text, a click, the field Font of
    /// the card)
    bool startNewText(const QString& family)
    {
        if (!controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)) || !editor()->startNewText(QPointF(50.0, 40.0), std::nullopt))
        {
            return false;
        }
        pdf::PDFContentTextProperties properties;
        properties.font = pdf::PDFContentFontRequest();
        properties.font->family = family;
        return editor()->setProperties(properties) && editor()->isNewTextPending() && editor()->getNewTextFamily() == family;
    }

    /// The card Text over the context (the caller retires it)
    pdf::PDFAppEditContentCard* createTextCard(QWidget* host)
    {
        const pdf::PDFAppEditContentCardEntry* entry = registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT));
        if (!entry || !entry->isShown(context))
        {
            return nullptr;
        }
        pdf::PDFAppEditContentCard* card = entry->createCard(context, host);
        card->updateCard();
        return card;
    }

    /// Keys typed into the canvas (a pending new text is made by its first character: AddText)
    void typeText(const QString& text)
    {
        QTest::keyClicks(canvas->getView(), text);
        QCoreApplication::processEvents();
    }

    Editor* editor() const { return Editor::get(context); }
    pdf::PDFAppEditContentToolController* controller() const { return context->getToolController(); }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    pdf::PDFAppEditContentCanvas* canvas = nullptr;
};

/// The rows Rendering and Add to the clipping path of a card Text and their note
class ContentFontsTestCardRows
{
public:
    explicit ContentFontsTestCardRows(pdf::PDFAppEditContentCard* card) :
        rendering(card ? card->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentTextRendering")) : nullptr),
        clip(card ? card->findChild<QCheckBox*>(QStringLiteral("editContentTextClip")) : nullptr),
        note(card ? card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentTextType3Note")) : nullptr)
    {
    }

    bool isValid() const { return rendering && clip && note; }

    /// Both rows can be used (isEnabled: also every parent - the content of the card) and the note is hidden
    bool isEnabled() const { return rendering->isEnabled() && clip->isEnabled() && note->isHidden(); }

    /// Both rows disabled and the note shown with \p text
    bool isDisabledWith(const QString& text) const
    {
        if (rendering->isEnabled() || clip->isEnabled() || note->isHidden() || note->text() != text)
        {
            qWarning() << "rendering" << rendering->isEnabled() << "clip" << clip->isEnabled() << "note hidden" << note->isHidden() << "note" << note->text();
            return false;
        }
        return true;
    }

    pdf::PDFComboBox* rendering = nullptr;
    QCheckBox* clip = nullptr;
    pdf::PDFLabel* note = nullptr;
};

class AppToolContentFontsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void pendingTextOfVariableFamily();
    void pendingTextOfEmbeddableFamily();
    void pendingModeWrittenWithFirstCharacter();
    void pendingModeForgottenForType3Family();
    void typedTextOfEmbeddedFont();
    void mixedSelectionDisablesRows();
    void documentType3Text();
    void typedType3CharacterKeepsProperties();
    void pendingTextOfDamagedFamily();
    void typedType3CharacterWithOnlyMode();
    void pendingTextWithOnlyMode();
};

void AppToolContentFontsTest::initTestCase()
{
    qRegisterMetaType<pdf::PDFAppEditContentNoticeRequest>();
    qRegisterMetaType<pdf::PDFContentNodeReference>();

    // The families of the rows resolve to their faces (contenttestfonts.h): a failure here is a failure of every row,
    // never a skip
    QVERIFY(Families::registerEmbeddableFamily());
    QVERIFY(Families::registerVariableFamily());
    QVERIFY(Families::registerDamagedFamily());
}

void AppToolContentFontsTest::pendingTextOfVariableFamily()
{
    // Contract 6, point 2: a new text before its first character in a family, whose face cannot be embedded with
    // TrueType outlines (a variable font) - Rendering and Add to the clipping path are disabled and the note says why
    QVERIFY(Families::registerVariableFamily());
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.startNewText(Families::getVariableFamily()));

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    QVERIFY(rows.isDisabledWith(ContentFontsTestHelper::getNewTextNote(QStringLiteral("PDF4QT Test Variable"))));

    fixture.editor()->cancelNewText();
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentFontsTest::pendingTextOfEmbeddableFamily()
{
    // Contract 6, point 2: a new text before its first character in a family, whose face can be embedded with TrueType
    // outlines - its glyphs will be outlines, Rendering and Add to the clipping path can be used, no note
    QVERIFY(Families::registerEmbeddableFamily());
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getEmbeddableFamily()), "the embeddable family is not embeddable");
    QVERIFY(fixture.startNewText(Families::getEmbeddableFamily()));

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    QVERIFY(rows.isEnabled());
    QCOMPARE(rows.rendering->currentIndex(), 0);
    QCOMPARE(rows.clip->checkState(), Qt::Unchecked);

    fixture.editor()->cancelNewText();
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentFontsTest::pendingModeWrittenWithFirstCharacter()
{
    // Contract 6, point 3 b: Stroke chosen before the first character of a new text in an embeddable family is written
    // with it - AddText and one SetTextProperties in one undo step; the glyph is in a Type 0 font (no Type 3 run), the
    // rendering mode 1 (ISO 32000-2, 9.3.6, Table 104: 1 = Stroke)
    QVERIFY(Families::registerEmbeddableFamily());
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getEmbeddableFamily()), "the embeddable family is not embeddable");
    const size_t position = ContentFontsTestHelper::getUndoPosition(fixture.context);
    QVERIFY(fixture.startNewText(Families::getEmbeddableFamily()));

    pdf::PDFContentTextProperties stroke;
    stroke.renderingMode = pdf::TextRenderingMode::Stroke;
    QVERIFY(fixture.editor()->setProperties(stroke));
    QVERIFY(fixture.editor()->getPendingProperties().renderingMode == pdf::TextRenderingMode::Stroke);

    fixture.typeText(QStringLiteral("A"));
    QVERIFY(fixture.editor()->isTyping());
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.editor()->getTextNode());
    QCOMPARE(model.getGlyphCount(), size_t(1));
    const pdf::PDFContentTextRun* run = ContentFontsTestHelper::getGlyphRun(model, 0);
    QVERIFY(run && run->textState.font);
    QVERIFY(!run->isType3);
    QVERIFY(run->textState.font->getFontType() == pdf::FontType::Type0);
    QVERIFY(run->textState.renderingMode == pdf::TextRenderingMode::Stroke);

    // One step: one undo removes the text
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position + 1);
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position);
    QVERIFY(ContentFontsTestHelper::findTexts(fixture.context).empty());
}

void AppToolContentFontsTest::pendingModeForgottenForType3Family()
{
    // Contract 6, point 3 a: Stroke and the character spacing 2 chosen in an embeddable family, then the variable family -
    // the pending rendering mode is forgotten (the disabled rows show Fill without clipping, which the text gets), the
    // spacing stays; "A" typed is a Type 3 glyph of the mode 0 (Fill) and Tc 2 (rule 3 b: the spacing is not lost with
    // a refused rendering mode)
    QVERIFY(Families::registerEmbeddableFamily());
    QVERIFY(Families::registerVariableFamily());
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getEmbeddableFamily()), "the embeddable family is not embeddable");
    QVERIFY(fixture.startNewText(Families::getEmbeddableFamily()));

    pdf::PDFContentTextProperties properties;
    properties.renderingMode = pdf::TextRenderingMode::Stroke;
    properties.characterSpacing = 2.0;
    QVERIFY(fixture.editor()->setProperties(properties));
    QVERIFY(fixture.editor()->getPendingProperties().renderingMode == pdf::TextRenderingMode::Stroke);

    pdf::PDFContentTextProperties family;
    family.font = pdf::PDFContentFontRequest();
    family.font->family = Families::getVariableFamily();
    QVERIFY(fixture.editor()->setProperties(family));
    QVERIFY(!fixture.editor()->getPendingProperties().renderingMode.has_value());
    QVERIFY(fixture.editor()->getPendingProperties().characterSpacing == 2.0);

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    QVERIFY(rows.isDisabledWith(ContentFontsTestHelper::getNewTextNote(Families::getVariableFamily())));
    QCOMPARE(rows.rendering->currentIndex(), 0);
    QCOMPARE(rows.clip->checkState(), Qt::Unchecked);
    pdf::PDFDeferredDeletion::retire(card);

    fixture.typeText(QStringLiteral("A"));
    QVERIFY(fixture.editor()->isTyping());
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.editor()->getTextNode());
    QCOMPARE(model.getGlyphCount(), size_t(1));
    const pdf::PDFContentTextRun* run = ContentFontsTestHelper::getGlyphRun(model, 0);
    QVERIFY(run);
    QVERIFY(run->isType3);
    QVERIFY(run->textState.renderingMode == pdf::TextRenderingMode::Fill);
    QCOMPARE(run->textState.characterSpacing, 2.0);
}

void AppToolContentFontsTest::typedTextOfEmbeddedFont()
{
    // Contract 6, point 1: typing in a text of an embedded font of the session - its run is no Type 3 run, so the rows
    // are enabled without a note, and Stroke chosen by the card for the selected "A" is one undo step of the mode 1
    QVERIFY(Families::registerEmbeddableFamily());
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getEmbeddableFamily()), "the embeddable family is not embeddable");
    QVERIFY(fixture.startNewText(Families::getEmbeddableFamily()));
    fixture.typeText(QStringLiteral("A"));
    QVERIFY(fixture.editor()->isTyping());

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    QVERIFY(rows.isEnabled());

    fixture.editor()->setCaret(0, false);
    fixture.editor()->setCaret(1, true);
    card->updateCard();
    QVERIFY(rows.isEnabled());
    const size_t position = ContentFontsTestHelper::getUndoPosition(fixture.context);
    rows.rendering->setCurrentIndex(1);
    Q_EMIT rows.rendering->activated(1);
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position + 1);
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.editor()->getTextNode());
    const pdf::PDFContentTextRun* run = ContentFontsTestHelper::getGlyphRun(model, 0);
    QVERIFY(run && !run->isType3);
    QVERIFY(run->textState.renderingMode == pdf::TextRenderingMode::Stroke);

    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentFontsTest::mixedSelectionDisablesRows()
{
    // Contract 6, point 1: "AB" in the embeddable family, "B" changed to the variable family (a Type 3 glyph) - the text
    // selected as a whole has one Type 3 glyph among embedded ones: the rows disabled with the note of a text, which
    // exists; typing with only "A" selected acts on the embedded glyph: the rows enabled
    QVERIFY(Families::registerEmbeddableFamily());
    QVERIFY(Families::registerVariableFamily());
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getEmbeddableFamily()), "the embeddable family is not embeddable");
    QVERIFY(fixture.startNewText(Families::getEmbeddableFamily()));
    fixture.typeText(QStringLiteral("AB"));
    QVERIFY(fixture.editor()->isTyping());
    const pdf::PDFContentNodeReference text = fixture.editor()->getTextNode();

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    pdf::PDFComboBox* font = card->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentTextFont"));
    QVERIFY(font);

    // "B" in the variable family by the field Font of the card
    fixture.editor()->setCaret(1, false);
    fixture.editor()->setCaret(2, true);
    card->updateCard();
    const int variableIndex = font->findData(Families::getVariableFamily());
    QVERIFY(variableIndex > 0);
    Q_EMIT font->activated(variableIndex);
    {
        const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), text);
        QCOMPARE(model.getText(), QStringLiteral("AB"));
        const pdf::PDFContentTextRun* first = ContentFontsTestHelper::getGlyphRun(model, 0);
        const pdf::PDFContentTextRun* second = ContentFontsTestHelper::getGlyphRun(model, 1);
        QVERIFY(first && second);
        QVERIFY(!first->isType3);
        QVERIFY(second->isType3);
    }

    // The text selected as a whole
    fixture.editor()->endTyping();
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    fixture.context->getSelection()->setNode(text);
    card->updateCard();
    QVERIFY(rows.isDisabledWith(ContentFontsTestHelper::getExistingTextNote()));

    // Typing again, "A" selected
    QVERIFY(fixture.editor()->beginTyping(text));
    fixture.editor()->setCaret(0, false);
    fixture.editor()->setCaret(1, true);
    card->updateCard();
    QVERIFY(rows.isEnabled());

    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentFontsTest::documentType3Text()
{
    // Contract 6, points 1 and 4: a text of a Type 3 font of the document selected - the rows disabled with the note of a
    // text, which exists (not the note of a new text)
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createType3TextDocument());
    QVERIFY(fixture.showPage(0));
    const std::vector<pdf::PDFContentNodeReference> texts = ContentFontsTestHelper::findTexts(fixture.context);
    QCOMPARE(texts.size(), size_t(1));
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), texts.front());
    QCOMPARE(model.getGlyphCount(), size_t(2));
    QVERIFY(model.getRangeState(0, model.getItemCount()).hasType3);
    fixture.context->getSelection()->setNode(texts.front());

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    QVERIFY(rows.isDisabledWith(ContentFontsTestHelper::getExistingTextNote()));

    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentFontsTest::typedType3CharacterKeepsProperties()
{
    // Contract 6, rule 3 b for typing (R72-2): a new text "A" in the damaged family (embedded: the face is accepted),
    // no selection, Stroke and the character spacing 2 by the card (the rows are enabled by the "A" in front of the
    // caret; both are pending for the next character), then "Á" typed - its glyph is refused by the subsetter, so it
    // is written in a Type 3 font. The typed character gets the spacing without the mode (ISO 32000-2, 9.3.6: a Type 3
    // glyph takes no rendering mode; SetTextProperties refuses one for it): Tc 2, the mode 0; the typing and the
    // properties are one undo step.
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getDamagedFamily()), "the damaged family is not embeddable");
    QVERIFY(fixture.startNewText(Families::getDamagedFamily()));
    fixture.typeText(QStringLiteral("A"));
    QVERIFY(fixture.editor()->isTyping());
    const pdf::PDFContentNodeReference text = fixture.editor()->getTextNode();
    {
        const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), text);
        QCOMPARE(model.getText(), QStringLiteral("A"));
        const pdf::PDFContentTextRun* run = ContentFontsTestHelper::getGlyphRun(model, 0);
        QVERIFY(run && !run->isType3);
    }

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    QVERIFY(rows.isEnabled());
    pdf::PDFDoubleSpinBox* spacing = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextCharacterSpacing"));
    QVERIFY(spacing);

    const size_t position = ContentFontsTestHelper::getUndoPosition(fixture.context);
    rows.rendering->setCurrentIndex(1);
    Q_EMIT rows.rendering->activated(1);
    Q_EMIT spacing->valueEntered(2.0);
    QVERIFY(fixture.editor()->getPendingProperties().renderingMode == pdf::TextRenderingMode::Stroke);
    QVERIFY(fixture.editor()->getPendingProperties().characterSpacing == 2.0);
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position);
    pdf::PDFDeferredDeletion::retire(card);

    fixture.typeText(QString(Families::getDamagedCharacter()));
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), text);
    QCOMPARE(model.getText(), QStringLiteral("A") + Families::getDamagedCharacter());
    const pdf::PDFContentTextRun* typed = ContentFontsTestHelper::getLastGlyphRun(model);
    QVERIFY(typed);
    QVERIFY(typed->isType3);
    QVERIFY(typed->textState.renderingMode == pdf::TextRenderingMode::Fill);
    QCOMPARE(typed->textState.characterSpacing, 2.0);
    const pdf::PDFContentTextRun* first = ContentFontsTestHelper::getGlyphRun(model, 0);
    QVERIFY(first && !first->isType3);
    QCOMPARE(first->textState.characterSpacing, 0.0);

    // R73-5: the pending properties were those of the typed character - the typing ends them, also the mode it could
    // not take. The card now acts on "Á" in front of the caret: the rows disabled with the note of an existing text,
    // Rendering shows its own mode (Fill, the row 0) and no clipping - not the Stroke chosen before
    pdf::PDFAppEditContentCard* after = fixture.createTextCard(&host);
    QVERIFY(after);
    const ContentFontsTestCardRows afterRows(after);
    QVERIFY(afterRows.isValid());
    QVERIFY(afterRows.isDisabledWith(ContentFontsTestHelper::getExistingTextNote()));
    QCOMPARE(afterRows.rendering->currentIndex(), 0);
    QCOMPARE(afterRows.clip->checkState(), Qt::Unchecked);
    pdf::PDFDeferredDeletion::retire(after);
    QVERIFY(fixture.editor()->getPendingProperties().isEmpty());

    // One step: one undo takes the character and its properties back
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position + 1);
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position);
    QCOMPARE(pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), text).getText(), QStringLiteral("A"));
}

void AppToolContentFontsTest::pendingTextOfDamagedFamily()
{
    // Contract 6, rule 3 b for a new text (R72-6 row B): a new text pending in the damaged family - the face is
    // embeddable, so the rows are enabled and a pending rendering mode is kept (rule 3 a does not act) -, Stroke and the
    // character spacing 2 by the card, then "Á" typed as the first character: its glyph is refused by the subsetter and
    // written in a Type 3 font, so the mode is left out of the command of the other properties: a Type 3 run of the
    // mode 0 with Tc 2, in one undo step with the new text
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getDamagedFamily()), "the damaged family is not embeddable");
    const size_t position = ContentFontsTestHelper::getUndoPosition(fixture.context);
    QVERIFY(fixture.startNewText(Families::getDamagedFamily()));

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.createTextCard(&host);
    QVERIFY(card);
    const ContentFontsTestCardRows rows(card);
    QVERIFY(rows.isValid());
    QVERIFY(rows.isEnabled());
    pdf::PDFDoubleSpinBox* spacing = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextCharacterSpacing"));
    QVERIFY(spacing);
    rows.rendering->setCurrentIndex(1);
    Q_EMIT rows.rendering->activated(1);
    Q_EMIT spacing->valueEntered(2.0);
    QVERIFY(fixture.editor()->getPendingProperties().renderingMode == pdf::TextRenderingMode::Stroke);
    QVERIFY(fixture.editor()->getPendingProperties().characterSpacing == 2.0);
    pdf::PDFDeferredDeletion::retire(card);

    fixture.typeText(QString(Families::getDamagedCharacter()));
    QVERIFY(fixture.editor()->isTyping());
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.editor()->getTextNode());
    QCOMPARE(model.getText(), QString(Families::getDamagedCharacter()));
    const pdf::PDFContentTextRun* run = ContentFontsTestHelper::getGlyphRun(model, 0);
    QVERIFY(run);
    QVERIFY(run->isType3);
    QVERIFY(run->textState.renderingMode == pdf::TextRenderingMode::Fill);
    QCOMPARE(run->textState.characterSpacing, 2.0);

    // One step: one undo removes the text
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position + 1);
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position);
    QVERIFY(ContentFontsTestHelper::findTexts(fixture.context).empty());
}

void AppToolContentFontsTest::typedType3CharacterWithOnlyMode()
{
    // Contract 6, rule 3 b for typing (R73-6): ONLY Stroke pending, "Á" typed after "A" in the damaged family - its glyph
    // is Type 3, so the mode is left out and nothing else is left: no SetTextProperties is run. Run, it would be refused
    // ("There is nothing to change.") and the tool would show the notice of a refused change at every such key press.
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getDamagedFamily()), "the damaged family is not embeddable");
    QVERIFY(fixture.startNewText(Families::getDamagedFamily()));
    fixture.typeText(QStringLiteral("A"));
    QVERIFY(fixture.editor()->isTyping());
    const pdf::PDFContentNodeReference text = fixture.editor()->getTextNode();

    pdf::PDFContentTextProperties stroke;
    stroke.renderingMode = pdf::TextRenderingMode::Stroke;
    QVERIFY(fixture.editor()->setProperties(stroke));
    QVERIFY(fixture.editor()->getPendingProperties().renderingMode == pdf::TextRenderingMode::Stroke);
    QVERIFY(!fixture.editor()->getPendingProperties().characterSpacing.has_value());

    const size_t position = ContentFontsTestHelper::getUndoPosition(fixture.context);
    QSignalSpy refused(fixture.context.data(), &Context::commandRefused);
    fixture.typeText(QString(Families::getDamagedCharacter()));
    QCOMPARE(refused.count(), 0);
    QVERIFY(fixture.context->getLastRefusalText().isEmpty());

    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), text);
    QCOMPARE(model.getText(), QStringLiteral("A") + Families::getDamagedCharacter());
    const pdf::PDFContentTextRun* typed = ContentFontsTestHelper::getLastGlyphRun(model);
    QVERIFY(typed && typed->isType3);
    QVERIFY(typed->textState.renderingMode == pdf::TextRenderingMode::Fill);
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position + 1);
}

void AppToolContentFontsTest::pendingTextWithOnlyMode()
{
    // Contract 6, rule 3 b for a new text (R73-6): ONLY Stroke pending for a new text in the damaged family, "Á" typed as
    // the first character - a Type 3 glyph: the mode is left out and no SetTextProperties is run (no refusal, no notice)
    ContentFontsTestFixture fixture(ContentFontsTestHelper::createDocument());
    QVERIFY(fixture.showPage(0));
    QVERIFY2(ContentFontsTestHelper::isEmbeddable(fixture.context, Families::getDamagedFamily()), "the damaged family is not embeddable");
    const size_t position = ContentFontsTestHelper::getUndoPosition(fixture.context);
    QVERIFY(fixture.startNewText(Families::getDamagedFamily()));

    pdf::PDFContentTextProperties stroke;
    stroke.renderingMode = pdf::TextRenderingMode::Stroke;
    QVERIFY(fixture.editor()->setProperties(stroke));
    QVERIFY(fixture.editor()->getPendingProperties().renderingMode == pdf::TextRenderingMode::Stroke);

    QSignalSpy refused(fixture.context.data(), &Context::commandRefused);
    fixture.typeText(QString(Families::getDamagedCharacter()));
    QVERIFY(fixture.editor()->isTyping());
    QCOMPARE(refused.count(), 0);
    QVERIFY(fixture.context->getLastRefusalText().isEmpty());

    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.editor()->getTextNode());
    QCOMPARE(model.getText(), QString(Families::getDamagedCharacter()));
    const pdf::PDFContentTextRun* run = ContentFontsTestHelper::getGlyphRun(model, 0);
    QVERIFY(run && run->isType3);
    QVERIFY(run->textState.renderingMode == pdf::TextRenderingMode::Fill);
    QCOMPARE(ContentFontsTestHelper::getUndoPosition(fixture.context), position + 1);
}

QTEST_MAIN(AppToolContentFontsTest)

#include "tst_apptoolcontentfontstest.moc"
