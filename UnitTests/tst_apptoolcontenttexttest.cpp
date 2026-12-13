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

// Edit Content, stage E2, package P22: text on the canvas - typing, ShortcutOverride (the letter of a tool does not
// switch the tool while typing), the caret by glyphs, the input method, a click outside ends typing, the cards Text
// and Glyph act on the selected characters (GUI_overhaul/edit_tool/zadani_gui.md 4.17, 4.19, zadani_overeni.md
// chapter 8, the row of UnitTestsAppToolContentText).
//
// Expected values by hand from ISO 32000-2, 9.4.4 and the hand-written test font of contenttestdocuments.h (the simple
// font without /Differences: /Widths A 700, B 650, space 300, D 550 in thousandths of the text space unit, /MissingWidth
// 400 for the codes above 68 - a lower case letter typed by a key): the text "AB DA" of 20 pt at
// 20 100 has its glyphs at x = 20 (A), 34 (B), 47 (space), 53 (D), 64 (A) and ends at 78 - tx = w0 x Tfs (Tc = Tw = 0,
// Th = 1), the matrix of the text the identity. Never values copied from a run.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfappcommand.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_text.h"
#include "pdfappeditcontentclipboard.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentfind.h"
#include "pdfappeditcontentisolation.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentpanels_objects.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_text.h"
#include "pdfappeditcontentundo.h"
#include "pdfappeditcontentview.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolgui.h"
#include "pdfcomponentsections.h"
#include "pdffluentwidgets.h"

#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfsecurityhandler.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QPainter>
#include <QStyleHints>
#include <QStyleOptionGraphicsItem>
#include <QTreeView>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using Editor = pdf::PDFAppEditContentTextEditor;
using NodeReference = pdf::PDFContentNodeReference;

/// What the test entries saw
class ContentTextTestRecorder
{
public:
    static int previewKeyCount;     ///< The canvas key P of the test action was triggered
};

int ContentTextTestRecorder::previewKeyCount = 0;

/// A canvas action of the key P (the place of Preview of P14): typing must not trigger it
class ContentTextPreviewKeyEntry : public pdf::PDFAppEditContentActionEntry
{
public:
    virtual QString getId() const override { return QStringLiteral("test.preview"); }
    virtual QString getTitle(const Context*) const override { return QStringLiteral("Preview"); }
    virtual std::vector<Key> getKeys() const override { return { Key{ QKeySequence(Qt::Key_P), pdf::PDFAppEditContentKeyScope::Canvas } }; }
    virtual void trigger(Context*) const override { ++ContentTextTestRecorder::previewKeyCount; }
};

/// Counts the queued calls (QEvent::MetaCall) delivered to the watched object
class ContentTextMetaCallCounter : public QObject
{
public:
    int count = 0;

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::MetaCall)
        {
            ++count;
        }
        return QObject::eventFilter(watched, event);
    }
};

/// Documents and helpers of the test
class ContentTextTestHelper
{
public:
    ContentTextTestHelper() = delete;

    using D = pdftest::ContentTestDocuments;

    /// The basic text: "AB DA" of 20 pt at 20 100 (see the head of the file) and the red square 100 20 50 50, two pages
    static QByteArray basicContent()
    {
        return QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB DA) Tj ET 1 0 0 rg 100 20 50 50 re f\n");
    }

    /// A document of \p pageCount pages [0 0 200 200] with the content in the font \p font (the simple font by default)
    static pdf::PDFDocumentPointer createDocument(const QByteArray& content, int pageCount = 2, pdf::PDFObject (*addFont)(pdf::PDFDocumentBuilder*) = nullptr)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = addFont ? addFont(&builder) : addPlainFont(&builder);
        for (int i = 0; i < pageCount; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), content);
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "F1", font } }) } }) },
                                                              { "Contents", contents } }));
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// R24-10: one page [0 0 200 200] drawing the form /Fm (/Matrix [1 0 0 1 30 40], /BBox [0 0 150 100]), whose own
    /// resources hold the simple font /F1 and whose content is the basic text "AB DA" of 20 pt at 20 50 of the form
    static pdf::PDFDocumentPointer createFormTextDocument()
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = addPlainFont(&builder);
        const pdf::PDFObject form = D::addStreamObject(&builder, { { "Type", pdf::PDFObject::createName("XObject") },
                                                                   { "Subtype", pdf::PDFObject::createName("Form") },
                                                                   { "BBox", D::createIntegerArrayObject({ 0, 0, 150, 100 }) },
                                                                   { "Matrix", D::createIntegerArrayObject({ 1, 0, 0, 1, 30, 40 }) },
                                                                   { "Resources", D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "F1", font } }) } }) } },
                                                       QByteArrayLiteral("BT /F1 20 Tf 20 50 Td (AB DA) Tj ET"));
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("/Fm Do"));
        builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "XObject", D::createDictionaryObject({ { "Fm", form } }) } }) },
                                                          { "Contents", contents } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// The simple font of the test documents without /Differences: /WinAnsiEncoding (A 65, B 66, D 68, the space 32), the
    /// widths of the head of the file; a code above 68 (a lower case letter) has the /MissingWidth 400
    static pdf::PDFObject addPlainFont(pdf::PDFDocumentBuilder* builder)
    {
        return D::addSimpleFontObjectWithDifferences(builder, D::createArrayObject({ }));
    }

    /// The simple font, whose code 68 is the glyph /gx (no Unicode value: no standard name, no /ToUnicode)
    static pdf::PDFObject addFontWithoutUnicode(pdf::PDFDocumentBuilder* builder)
    {
        return D::addSimpleFontObjectWithDifferences(builder, D::createArrayObject({ pdf::PDFObject::createInteger(68), pdf::PDFObject::createName("gx") }));
    }

    static pdf::PDFObject addVerticalFont(pdf::PDFDocumentBuilder* builder)
    {
        return D::addType0VerticalFontObject(builder);
    }

    static void fillRegistry(Registry* registry)
    {
        pdf::PDFAppEditContentTools::registerParts(registry);
        pdf::PDFAppEditContentItems::registerParts(registry);
        pdf::PDFAppEditContentTextTools::registerParts(registry);
        pdf::PDFAppEditContentTextEdit::registerParts(registry);
        pdf::PDFAppEditContentTextCards::registerParts(registry);
        registry->addAction(std::make_unique<ContentTextPreviewKeyEntry>());
    }

    static int timeout(int milliseconds)
    {
        return milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor();
    }

    /// The platform offscreen of the test runs on Windows has no font of the system: a row, which needs the fallback fonts
    /// of the session, runs this program again as a child with the fonts of Windows. \returns true, when the row ran as a
    /// child (\p error says what failed, empty = passed); false: the row runs here.
    static bool runInChildWithFonts(const QString& function, QString* error)
    {
#ifdef Q_OS_WIN
        if (pdftest::ContentTestFonts::hasFontWithFile() || qEnvironmentVariableIsSet("PDF4QT_TEST_CHILD_WITH_FONTS"))
        {
            return false;
        }
        QTemporaryDir resultFolder;
        const QString resultFile = resultFolder.filePath(QStringLiteral("result.txt"));
        const QString windowsFolder = qEnvironmentVariableIsEmpty("WINDIR") ? QStringLiteral("C:/Windows") : qEnvironmentVariable("WINDIR");
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PDF4QT_TEST_CHILD_WITH_FONTS"), QStringLiteral("1"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        environment.insert(QStringLiteral("QT_QPA_FONTDIR"), windowsFolder + QStringLiteral("/Fonts"));
        QProcess child;
        child.setProcessEnvironment(environment);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), { function, QStringLiteral("-o"), resultFile + QStringLiteral(",txt") });
        if (!child.waitForStarted(timeout(30000)) || !child.waitForFinished(timeout(240000)))
        {
            *error = QStringLiteral("The child did not run");
            return true;
        }
        QFile result(resultFile);
        const QByteArray output = child.readAll() + (result.open(QIODevice::ReadOnly) ? result.readAll() : QByteArray());
        const bool isPassed = child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0 && output.contains(QByteArray("PASS   : AppToolContentTextTest::") + function.toLatin1() + "()");
        *error = isPassed ? QString() : QString::fromUtf8(output);
        return true;
#else
        Q_UNUSED(function);
        Q_UNUSED(error);
        return false;
#endif
    }

    /// The time of one paint of the typing item into a picture (the best of three), in microseconds
    static qint64 paintTime(pdf::PDFAppEditContentTextEditItem* item)
    {
        qint64 best = std::numeric_limits<qint64>::max();
        for (int i = 0; i < 3; ++i)
        {
            QImage image(400, 400, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter painter(&image);
            QStyleOptionGraphicsItem option;
            QElapsedTimer timer;
            timer.start();
            item->paint(&painter, &option, nullptr);
            best = std::min(best, timer.nsecsElapsed() / 1000);
        }
        return best;
    }

    /// The row of the tree of the tab Objects, which shows the node (top level rows)
    static QModelIndex findRow(const QAbstractItemModel* model, const NodeReference& node)
    {
        const pdf::PDFAppEditContentObjectsModel* objects = qobject_cast<const pdf::PDFAppEditContentObjectsModel*>(model);
        for (int row = 0; objects && row < model->rowCount(); ++row)
        {
            const QModelIndex index = model->index(row, 0);
            if (objects->getNode(index) == node)
            {
                return index;
            }
        }
        return QModelIndex();
    }

    /// A document of one page, whose content is encrypted (AES-256, no user password) with the permissions \p permissions
    /// (ISO 32000-2, Table 22), as a reader with the user password opens it
    static pdf::PDFDocumentPointer createEncryptedDocument(const QByteArray& content, uint32_t permissions, const QString& folder)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = addPlainFont(&builder);
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), content);
        builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "F1", font } }) } }) }, { "Contents", contents } }));
        pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
        settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
        settings.ownerPassword = QStringLiteral("owner");
        settings.permissions = permissions;
        builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        pdf::PDFDocument document = builder.build();
        const QString path = QDir(folder).absoluteFilePath(QStringLiteral("encrypted.pdf"));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return pdf::PDFDocumentPointer();
        }
        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
        pdf::PDFDocument read = reader.readFromFile(path);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? pdf::PDFDocumentPointer(new pdf::PDFDocument(std::move(read))) : pdf::PDFDocumentPointer();
    }

    /// The nodes of a kind of the page container in the order of the content (a walk of the test over the tree)
    static std::vector<NodeReference> findNodes(const Context* context, pdf::PDFContentNodeKind kind)
    {
        return pdftest::ContentTestDocuments::findNodeReferences(context->getContainer(), kind);
    }

    static bool isNear(qreal actual, qreal expected, qreal epsilon = 1e-3)
    {
        if (std::abs(actual - expected) > epsilon)
        {
            qWarning() << "value" << actual << "expected" << expected;
            return false;
        }
        return true;
    }
};

/// A canvas over a context of the test registry in a window with a button
class ContentTextTestFixture
{
public:
    /// \p isFullRegistry: the registry of the application (PDFAppEditContentBuiltins::registerAll - the pages, Delete,
    /// the clipboard, Find, every card) and the tab Objects next to the canvas (R10-9)
    /// \p addParts: more entries of the registry (the isolation of R24-10)
    explicit ContentTextTestFixture(pdf::PDFDocumentPointer document, bool isFullRegistry = false, void (*addParts)(Registry*) = nullptr)
    {
        ContentTextTestRecorder::previewKeyCount = 0;
        if (isFullRegistry)
        {
            pdf::PDFAppEditContentBuiltins::registerAll(&registry);
        }
        else
        {
            ContentTextTestHelper::fillRegistry(&registry);
        }
        if (addParts)
        {
            addParts(&registry);
        }
        context = new Context(std::move(document), pdf::PDFCMSPointer(), &registry, nullptr);

        window = new QWidget();
        QVBoxLayout* layout = new QVBoxLayout(window);
        button = new QPushButton(QStringLiteral("Other"), window);
        layout->addWidget(button);
        if (isFullRegistry)
        {
            pdf::PDFAppEditContentObjectsModel* model = qobject_cast<pdf::PDFAppEditContentObjectsModel*>(context->getTabState(QString::fromLatin1(pdf::PDFAppEditContentTabEntry::TAB_OBJECTS)));
            if (model)
            {
                objects = new pdf::PDFAppEditContentObjectsPanel(context, model, window);
                layout->addWidget(objects);
            }
        }
        canvas = new pdf::PDFAppEditContentCanvas(context, window);
        layout->addWidget(canvas, 1);
        window->resize(800, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
    }

    ~ContentTextTestFixture()
    {
        pdf::PDFDeferredDeletion::retire(window.data());
        pdf::PDFDeferredDeletion::retire(context.data());
        pdf::PDFDeferredDeletion::flush();
    }

    bool showPage(pdf::PDFInteger pageIndex)
    {
        QSignalSpy loaded(context.data(), &Context::containerChanged);
        context->setPage(pageIndex);
        if (!context->getContainer() && !loaded.wait(ContentTextTestHelper::timeout(15000)))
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

    pdf::PDFAppEditContentView* view() const { return canvas->getView(); }
    pdf::PDFAppEditContentScene* scene() const { return canvas->getScene(); }
    Editor* editor() const { return Editor::get(context); }
    pdf::PDFAppEditContentToolController* controller() const { return context->getToolController(); }
    NodeReference text() const { return ContentTextTestHelper::findNodes(context, pdf::PDFContentNodeKind::TextObject).front(); }
    NodeReference square() const { return ContentTextTestHelper::findNodes(context, pdf::PDFContentNodeKind::Path).front(); }

    /// Typing starts as by a double click of Select (the editor tool of the text from the registry)
    bool beginTyping()
    {
        context->getSelection()->setNode(text());
        return controller()->activateEditorTool(text()) && editor()->isTyping();
    }

    QPoint pixel(const QPointF& scenePoint) const { return view()->mapFromScene(scenePoint); }

    void sendMouse(QEvent::Type type, const QPoint& position, Qt::MouseButton mouseButton, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QWidget* viewport = view()->viewport();
        QMouseEvent event(type, QPointF(position), viewport->mapToGlobal(QPointF(position)), mouseButton, buttons, modifiers);
        QApplication::sendEvent(viewport, &event);
    }

    void click(const QPointF& scenePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPoint position = pixel(scenePoint);
        sendMouse(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton, modifiers);
        sendMouse(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton, modifiers);
        QCoreApplication::processEvents();
    }

    QString modelText() const { return pdf::PDFContentTextCommands::getModel(context->getSession(), text()).getText(); }

    Registry registry;
    QPointer<Context> context;
    QPointer<QWidget> window;
    QPushButton* button = nullptr;
    pdf::PDFAppEditContentCanvas* canvas = nullptr;
    pdf::PDFAppEditContentObjectsPanel* objects = nullptr;
};

class AppToolContentTextTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    // typing
    void typingBeginsAndEsc();
    void typedCharacterIsOneCommand();
    void toolLettersTypeWhileTyping();
    void caretMovesByGlyphs();
    void caretGeometryByTheStandard();
    void enterSplitsTheLine();
    void backspaceAndDeleteByGlyphsAndWords();
    void inputMethodPreeditAndCommit();
    void clickOutsideEndsTyping();
    void mouseInsidePlacesCaretAndSelects();
    void typingItemChildrenOfCaretLine();
    void widthHandleChangesTheWrap();
    void typingDisabledOnlySelects();
    void emptiedTextIsDeletedAtTheEnd();
    void changeOfAnotherNodeEndsTyping();
    void lockedTextEndsTyping();
    void typedCharacterNotices();

    // the clipboard and the routed commands inside of the text
    void routedCommandsAnsweredWhileTyping();
    void copyCutPastePlainText();
    void pastedTextIsHostileInput();
    void menuInsideTheText();

    // the tool Text
    void newTextByClickAndFirstCharacter();

    // the cards
    void textCardActsOnSelectedCharacters();
    void textCardActsOnNextCharacter();
    void textCardActsOnWholeTexts();
    void textCardRowsOfTheFrames();
    void glyphCardSetsUnicode();
    void renderingModeRows();
    void lineSpacingAndWidth();

    // FX4 items 5, 7: the row Line spacing sets the leading, Backspace / Delete join lines
    void lineSpacingRowSetsTheLeading();
    void backspaceAndDeleteJoinLines();

    // FX6 (review R10, R11): the registry of the application, the selection, undo, the marks, the cards
    void canvasCommandsMoveTheCaret();
    void typingStartedFromTheTree();
    void selectionChangeEndsTyping();
    void markedCharactersCostLinear();
    void caretMoveRefreshesOnlyTheCaret();
    void wrapFollowsUndoAndRedo();
    void wrapOfMoreTextsTakesEachWidth();
    void caretAfterUndoAndRedo();
    void typingIsAnnounced();
    void typingEndsByTheSession();
    void inputMethodCancel();
    void menuClosesWhenTypingEnds();
    void cancelCommitsTheCards();
    void pageSwitchDoesNotCarryCardValue();
    void controlEnterIsNotTyped();
    void statusFollowsTheCaret();
    void emptiedTextDeletedBeforePreview();
    void selectionCardOfTyping();
    void newTextCardAndDefaults();
    void newBlockByDragAndEnter();
    void splitTextWhileTyping();
    void leadingHandleKeepsTheTrailingEdge();
    void rotatedTextWidthHandle();
    void caretBlinks();
    void copyNeedsThePermission();
    void glyphStatusNamesTheResource();
    void findMatchInSelectionCard();

    // FX12 (review R13, the leftovers of FX6, FX9, FX10)
    void emptiedTextUndoGoesOnTyping();
    void removedTextBroughtBackIsKept();
    void pasteOfObjectsLeavesTyping();
    void refusedClipboardFormatSaysWhy();
    void caretBlinkPaintsOnlyTheCaret();
    void typingAtTheStartOfALine();
    void glyphCardNoteOfTheFont();
    void encodingNoticesOfTheFrames();
    void charactersCountedAsTheFrames();
    void newBlockCardWhileTyping();
    void splitTextInTheTypingMenu();
    void beginTypingSurvivesTheEndOfThePendingText();

    // The last fixes of stage E4 (control review R24)
    void typingInsideFormLevel();
};

void AppToolContentTextTest::initTestCase()
{
    qRegisterMetaType<pdf::PDFAppEditContentNoticeRequest>();
    qRegisterMetaType<pdf::PDFContentNodeReference>();
}

void AppToolContentTextTest::typingBeginsAndEsc()
{
    // zadani_gui.md 4.17: a double click (the editor tool of the registry) begins typing in the text - the text stays
    // selected, the scene shows the typing item with the focus, the mode label says it; Esc ends typing (the changes stay)
    // and Select is the tool again
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT_EDIT));
    QCOMPARE(fixture.controller()->getModeLabel(), QStringLiteral("Typing in the text"));
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ fixture.text() });
    QVERIFY(fixture.scene()->isTyping());
    QCOMPARE(fixture.scene()->getTypingNode(), fixture.text());
    QVERIFY(dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getFocusedTypingItem()));
    QCOMPARE(fixture.editor()->getModel().getItemCount(), size_t(5));

    QTest::keyClicks(fixture.view(), QStringLiteral("D"));
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAD"));
    QTest::keyClick(fixture.view(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(!fixture.scene()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAD"));
    QCOMPARE(fixture.controller()->getModeLabel(), QString());
}

void AppToolContentTextTest::typedCharacterIsOneCommand()
{
    // zadani_gui.md 4.17: a typed character is one command of the core at the caret (the rest of the line moves); the
    // characters of a word merge into one undo step (the merge rule of the core), Undo restores the text
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.editor()->setCaret(2, false);
    pdf::PDFContentUndoStack* undoStack = fixture.context->getSession()->getUndoStack();
    QVERIFY(undoStack->isClean());

    QTest::keyClicks(fixture.view(), QStringLiteral("A"));
    QCOMPARE(fixture.modelText(), QStringLiteral("ABA DA"));
    QCOMPARE(fixture.editor()->getCaret(), size_t(3));
    QVERIFY(!undoStack->isClean());

    // The glyph behind the insertion moved by the advance of A (0.7 x 20 = 14): the space from 47 to 61
    const pdf::PDFContentTextModel model = fixture.editor()->getModel();
    QVERIFY(ContentTextTestHelper::isNear(model.getMatrix().map(model.getItems()[3].textMatrix.map(QPointF(0.0, 0.0))).x(), 61.0));

    QTest::keyClicks(fixture.view(), QStringLiteral("B"));
    QCOMPARE(fixture.modelText(), QStringLiteral("ABAB DA"));
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    QVERIFY(undoStack->isClean());
    QVERIFY(fixture.editor()->isTyping());
}

void AppToolContentTextTest::toolLettersTypeWhileTyping()
{
    // zadani_gui.md 4.17, 4.20: while typing the letters of the tools (V, T) and P of Preview are characters - the tool
    // stays, the canvas action of P is not triggered; Tab types nothing
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());

    const auto isOverridden = [&fixture](int key, const QString& text)
    {
        QKeyEvent event(QEvent::ShortcutOverride, key, Qt::NoModifier, text);
        event.ignore();
        QApplication::sendEvent(fixture.view(), &event);
        return event.isAccepted();
    };
    QVERIFY(isOverridden(Qt::Key_V, QStringLiteral("v")));
    QVERIFY(isOverridden(Qt::Key_T, QStringLiteral("t")));
    QVERIFY(isOverridden(Qt::Key_Delete, QString()));

    QTest::keyClick(fixture.view(), Qt::Key_V);
    QTest::keyClick(fixture.view(), Qt::Key_T);
    QTest::keyClick(fixture.view(), Qt::Key_P);
    QTest::keyClick(fixture.view(), Qt::Key_Tab);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAvtp"));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT_EDIT));
    QCOMPARE(ContentTextTestRecorder::previewKeyCount, 0);
    QVERIFY(fixture.editor()->isTyping());

    // After typing the letters are the tools' again
    QTest::keyClick(fixture.view(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QTest::keyClick(fixture.view(), Qt::Key_T);
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT));
}

void AppToolContentTextTest::caretMovesByGlyphs()
{
    // zadani_gui.md 4.17: the arrows by glyphs, Ctrl by words ("AB" 0 - 2, "DA" 3 - 5), Home / End, Shift extends
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    QWidget* view = fixture.view();
    QCOMPARE(editor->getCaret(), size_t(5));

    QTest::keyClick(view, Qt::Key_Left);
    QCOMPARE(editor->getCaret(), size_t(4));
    QTest::keyClick(view, Qt::Key_Left, Qt::ControlModifier);
    QCOMPARE(editor->getCaret(), size_t(3));
    QTest::keyClick(view, Qt::Key_Left, Qt::ControlModifier);
    QCOMPARE(editor->getCaret(), size_t(0));
    QTest::keyClick(view, Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(editor->getCaret(), size_t(2));
    QTest::keyClick(view, Qt::Key_Right);
    QCOMPARE(editor->getCaret(), size_t(3));
    QTest::keyClick(view, Qt::Key_End);
    QCOMPARE(editor->getCaret(), size_t(5));
    QTest::keyClick(view, Qt::Key_Home);
    QCOMPARE(editor->getCaret(), size_t(0));
    QVERIFY(!editor->hasSelection());

    QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
    QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
    QCOMPARE(editor->getSelection(), std::make_pair(size_t(0), size_t(2)));
    QCOMPARE(editor->getSelectedText(), QStringLiteral("AB"));
    QTest::keyClick(view, Qt::Key_End, Qt::ShiftModifier | Qt::ControlModifier);
    QCOMPARE(editor->getSelection(), std::make_pair(size_t(0), size_t(5)));

    // An arrow without Shift collapses the selection to its side
    QTest::keyClick(view, Qt::Key_Left);
    QCOMPARE(editor->getCaret(), size_t(0));
    QVERIFY(!editor->hasSelection());
}

void AppToolContentTextTest::caretGeometryByTheStandard()
{
    // ISO 32000-2, 9.4.4: the caret in front of B stands at 20 + 0.7 x 20 = 34; the caret of the end at 78; the cursor
    // rectangle of the input method is the caret on the screen
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    editor->setCaret(1, false);
    QVERIFY(ContentTextTestHelper::isNear(editor->getCaretLine().p1().x(), 34.0));
    QVERIFY(ContentTextTestHelper::isNear(editor->getCaretLine().p2().x(), 34.0));
    editor->setCaret(5, false);
    QVERIFY(ContentTextTestHelper::isNear(editor->getCaretLine().p1().x(), 78.0));

    const QRectF cursor = fixture.view()->inputMethodQuery(Qt::ImCursorRectangle).toRectF();
    const QPoint expected = fixture.view()->mapFromScene(QPointF(78.0, 100.0));
    QVERIFY2(std::abs(cursor.center().x() - expected.x()) <= 2.0 && cursor.height() > 0.0, qPrintable(QStringLiteral("%1 / %2").arg(cursor.center().x()).arg(expected.x())));
}

void AppToolContentTextTest::enterSplitsTheLine()
{
    // zadani_jadro.md 4.7: Enter splits the line; the new line starts at the origin of the line moved by the leading
    // (TL = 0: 1.2 x 20 = 24) - 20 76; the caret at the start of the new line
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    editor->setCaret(3, false);
    QTest::keyClick(fixture.view(), Qt::Key_Return);
    const pdf::PDFContentTextModel& model = editor->getModel();
    QCOMPARE(model.getLines().size(), size_t(2));
    QCOMPARE(model.getText(), QStringLiteral("AB \nDA"));
    const QPointF origin = model.getMatrix().map(model.getItems()[3].textMatrix.map(QPointF(0.0, 0.0)));
    QVERIFY(ContentTextTestHelper::isNear(origin.x(), 20.0));
    QVERIFY(ContentTextTestHelper::isNear(origin.y(), 76.0));
    QCOMPARE(editor->getCaret(), size_t(3));
    QVERIFY(editor->isCaretAtLineStart());
    QVERIFY(ContentTextTestHelper::isNear(editor->getCaretLine().p1().x(), 20.0));
}

void AppToolContentTextTest::backspaceAndDeleteByGlyphsAndWords()
{
    // zadani_gui.md 4.17: Backspace / Delete remove the glyph in front of / behind the caret, Ctrl the word; a selection
    // as a whole
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    QWidget* view = fixture.view();

    editor->setCaret(1, false);
    QTest::keyClick(view, Qt::Key_Backspace);
    QCOMPARE(fixture.modelText(), QStringLiteral("B DA"));
    QCOMPARE(editor->getCaret(), size_t(0));
    QTest::keyClick(view, Qt::Key_Delete, Qt::ControlModifier);
    QCOMPARE(fixture.modelText(), QStringLiteral(" DA"));
    editor->setCaret(3, false);
    QTest::keyClick(view, Qt::Key_Backspace, Qt::ControlModifier);
    QCOMPARE(fixture.modelText(), QStringLiteral(" "));
    editor->selectAll();
    QTest::keyClicks(view, QStringLiteral("D"));
    QCOMPARE(fixture.modelText(), QStringLiteral("D"));
}

void AppToolContentTextTest::inputMethodPreeditAndCommit()
{
    // zadani_gui.md 4.17: the text of the input method, which is not committed, is drawn (underlined) and stays out of the
    // model; the committed text is typed at the caret
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QVERIFY(fixture.view()->testAttribute(Qt::WA_InputMethodEnabled));

    QInputMethodEvent preedit(QStringLiteral("DA"), { QInputMethodEvent::Attribute(QInputMethodEvent::Cursor, 1, 1, QVariant()) });
    QApplication::sendEvent(fixture.view(), &preedit);
    QCOMPARE(fixture.editor()->getPreedit(), QStringLiteral("DA"));
    QCOMPARE(fixture.editor()->getPreeditCursor(), 1);
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));

    QInputMethodEvent commit(QString(), { });
    commit.setCommitString(QStringLiteral("B"));
    QApplication::sendEvent(fixture.view(), &commit);
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAB"));
    QVERIFY(fixture.editor()->getPreedit().isEmpty());
    QCOMPARE(fixture.editor()->getCaret(), size_t(6));
}

void AppToolContentTextTest::clickOutsideEndsTyping()
{
    // zadani_gui.md 4.17: a click outside of the text ends typing and does what it does otherwise - the square under the
    // pointer is selected by Select
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QTest::keyClicks(fixture.view(), QStringLiteral("D"));
    fixture.click(QPointF(125.0, 45.0));
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(!fixture.scene()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ fixture.square() });
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAD"));
}

void AppToolContentTextTest::mouseInsidePlacesCaretAndSelects()
{
    // zadani_gui.md 4.17: a click inside of the text places the caret at the nearest glyph boundary (x = 35: between A and
    // B at 34), a drag selects, a double click selects the word, a triple click the line
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();

    fixture.click(QPointF(35.0, 105.0));
    QVERIFY(editor->isTyping());
    QCOMPARE(editor->getCaret(), size_t(1));
    QVERIFY(!editor->hasSelection());

    // A drag from 21 to 52 (between the space and D at 53): the items 0 - 3
    const QPoint from = fixture.pixel(QPointF(21.0, 105.0));
    const QPoint to = fixture.pixel(QPointF(52.0, 105.0));
    fixture.sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, (from + to) / 2, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(editor->getSelection(), std::make_pair(size_t(0), size_t(3)));

    // A double click in D: the word "DA"; a press right after it: the line
    const QPoint inside = fixture.pixel(QPointF(56.0, 105.0));
    fixture.sendMouse(QEvent::MouseButtonPress, inside, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, inside, Qt::LeftButton, Qt::NoButton);
    fixture.sendMouse(QEvent::MouseButtonDblClick, inside, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, inside, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(editor->getSelection(), std::make_pair(size_t(3), size_t(2)));
    fixture.sendMouse(QEvent::MouseButtonPress, inside, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, inside, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(editor->getSelection(), std::make_pair(size_t(0), size_t(5)));
    QVERIFY(fixture.context->getSession()->getUndoStack()->isClean());
}

void AppToolContentTextTest::typingItemChildrenOfCaretLine()
{
    // KE.1, zadani_gui.md 4.17: the typing item has one child per glyph and spacer of the line of the caret only (the
    // other lines are boxes it draws); the children follow the line and the commands, they accept no events
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB DA) Tj 0 -24 Td (B) Tj ET\n");
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(content));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    pdf::PDFAppEditContentTextEditItem* item = dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getTypingItem());
    QVERIFY(item);

    // The caret at the end: the second line (one glyph)
    QCOMPARE(item->getGlyphItemCount(), 1);
    fixture.editor()->setCaret(2, false);
    QCOMPARE(item->getGlyphItemCount(), 5);
    QTest::keyClick(fixture.view(), Qt::Key_D);
    QCOMPARE(item->getGlyphItemCount(), 6);
    for (QGraphicsItem* child : item->childItems())
    {
        QCOMPARE(child->acceptedMouseButtons(), Qt::MouseButtons(Qt::NoButton));
    }

    // The scene deletes the children, which went, from the event loop only
    QVERIFY(fixture.scene()->getRetiredItemCount() > 0);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.scene()->getRetiredItemCount(), 0);
}

void AppToolContentTextTest::widthHandleChangesTheWrap()
{
    // zadani_gui.md 4.17 ("Zalamování"), frames -text-new-box, -text-wrap: a wrapped text has a side handle of its width; a
    // drag of the trailing one by dx changes the width of the block by dx (one command), a text without a wrap has none
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    pdf::PDFAppEditContentTextEditItem* item = dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getTypingItem());
    QVERIFY(item);
    QVERIFY(!item->getWidthHandle());

    pdf::PDFContentTextWrapOptions wrap;
    wrap.isEnabled = true;
    wrap.width = 58.0;
    QVERIFY(fixture.editor()->setWrap(wrap));
    const std::optional<QPointF> handle = item->getWidthHandle();
    QVERIFY(handle);
    QVERIFY(item->isTypingHit(*handle));

    const QPoint press = fixture.pixel(*handle);
    const QPoint release = press + QPoint(20, 0);
    const qreal dx = fixture.view()->mapToScene(release).x() - fixture.view()->mapToScene(press).x();
    const size_t position = fixture.context->getSession()->getUndoStack()->getPosition();
    fixture.sendMouse(QEvent::MouseButtonPress, press, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, press + QPoint(10, 0), Qt::NoButton, Qt::LeftButton);
    QVERIFY(item->getDraggedWidth());
    fixture.sendMouse(QEvent::MouseMove, release, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, release, Qt::LeftButton, Qt::NoButton);
    QVERIFY(!item->getDraggedWidth());
    QVERIFY(ContentTextTestHelper::isNear(fixture.editor()->getWrap(fixture.text()).width, 58.0 + dx));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), position + 1);
    QVERIFY(fixture.editor()->isTyping());
}

void AppToolContentTextTest::emptiedTextIsDeletedAtTheEnd()
{
    // P21 (2026-11-28): an emptied text object stays while typing lasts (typing goes on in it); at the end of typing the
    // controller deletes it by a command (from the event loop, its own undo step); Undo brings the empty text back. A text
    // with a glyph left stays.
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.editor()->selectAll();
    QTest::keyClick(fixture.view(), Qt::Key_Backspace);
    QCOMPARE(fixture.editor()->getModel().getGlyphCount(), size_t(0));
    QVERIFY(fixture.editor()->isTyping());
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).size(), size_t(1));
    const size_t position = fixture.context->getSession()->getUndoStack()->getPosition();

    QTest::keyClick(fixture.view(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).empty());
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), position + 1);
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).size(), size_t(1));

    // A text with a glyph stays at the end of typing
    QVERIFY(fixture.beginTyping());
    QTest::keyClicks(fixture.view(), QStringLiteral("A"));
    QTest::keyClick(fixture.view(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).size(), size_t(1));
}

void AppToolContentTextTest::typingDisabledOnlySelects()
{
    // zadani_gui.md 4.17, zadani_jadro.md 4.7: a vertical text cannot be typed in - the double click only selects, a notice
    // says why, the tool goes back to Select
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 20 150 Td <00410042> Tj ET\n"), 1, &ContentTextTestHelper::addVerticalFont));
    QVERIFY(fixture.showPage(0));
    const NodeReference text = fixture.text();
    QCOMPARE(pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), text).getEditability(), pdf::PDFContentTextEditability::Vertical);

    QSignalSpy notices(fixture.context.data(), &Context::noticeRequested);
    fixture.context->getSelection()->clear();
    fixture.controller()->activateEditorTool(text);
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(!fixture.scene()->isTyping());
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ text });
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest request = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(request.id, QString::fromLatin1(Editor::NOTICE_NOT_EDITABLE));
    QCOMPARE(request.text, pdf::PDFContentTextModel::getEditabilityText(pdf::PDFContentTextEditability::Vertical));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
}

void AppToolContentTextTest::changeOfAnotherNodeEndsTyping()
{
    // zadani_gui.md 4.17: a command (an undo) of another node ends typing - from the event loop, never inside of the
    // emission of the session; a command of the typed text keeps it
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ fixture.text() }, QTransform::fromTranslate(5, 0))));
    QCoreApplication::processEvents();
    QVERIFY(fixture.editor()->isTyping());

    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createTransform({ fixture.square() }, QTransform::fromTranslate(5, 0))));
    QVERIFY(fixture.editor()->isTyping());
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(!fixture.scene()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
}

void AppToolContentTextTest::lockedTextEndsTyping()
{
    // The lock (R7-4): the typed text locked - also by a batch, which names no node (C2, 2026-11-28) - ends typing
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    // A batch of two nodes tells one invalid node id of the container (C2)
    QSignalSpy states(fixture.context->getSession(), &pdf::PDFContentEditSession::editorStateChanged);
    fixture.context->getSession()->setNodesLocked({ fixture.text(), fixture.square() }, true);
    QCOMPARE(states.count(), 1);
    QVERIFY(!states.at(0).at(0).value<NodeReference>().node.isValid());
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());

    // Unlocked again: typing begins; locked by one node: it ends
    fixture.context->getSession()->setNodesLocked({ fixture.text(), fixture.square() }, false);
    QVERIFY(fixture.beginTyping());
    fixture.context->getSession()->setNodeLocked(fixture.text(), true);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(!fixture.beginTyping());
}

void AppToolContentTextTest::typedCharacterNotices()
{
    // zadani_jadro.md 4.7 (the three steps), frames -text-fallback, -text-missing-glyph: a character, which the font of the
    // text cannot write, goes to a fallback font (the amber notice, its glyph underlined) or has no font (the red notice,
    // its glyph boxed); a character of the font shows no notice.
    //
    // R10-9 (FX6): the expected step by hand for the fonts of the test - the test font (WinAnsiEncoding, no /Differences)
    // writes D itself; Ł (U+0141) is no code of WinAnsiEncoding (ISO 32000-2, Annex D) but every Latin font of Windows
    // has it (Arial, Segoe UI): a fallback font; U+10FFFD (private use, plane 16) has no font of Windows: no font. The row
    // runs with the fonts of Windows (a child process).
    QString childError;
    if (ContentTextTestHelper::runInChildWithFonts(QStringLiteral("typedCharacterNotices"), &childError))
    {
        QVERIFY2(childError.isEmpty(), qPrintable(childError));
        return;
    }
    if (!pdftest::ContentTestFonts::hasFontWithFile())
    {
        QSKIP("The platform has no font of the system: no fallback font can be made.");
    }

    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QSignalSpy notices(fixture.context.data(), &Context::noticeRequested);
    QTest::keyClick(fixture.view(), Qt::Key_D);
    QCOMPARE(notices.count(), 0);
    QVERIFY(fixture.editor()->getFallbackItems().empty());

    // A fallback font: the amber notice names the character, the glyph is marked
    const QString polishL = QString(QChar(0x0141));
    QVERIFY(fixture.editor()->insertText(polishL));
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest fallback = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(fallback.id, QString::fromLatin1(Editor::NOTICE_FALLBACK_FONT));
    QCOMPARE(fallback.severity, pdf::PDFAppEditContentNoticeRequest::Severity::Warning);
    QVERIFY(fallback.text.contains(polishL));
    QVERIFY(fixture.editor()->isFallbackItem(6));
    QCOMPARE(fixture.editor()->getFallbackItems(), std::vector<size_t>{ 6 });
    QVERIFY(!fixture.editor()->isFallbackItem(5));

    // No font: the red notice, the glyph boxed
    const QString nobody = QString::fromUcs4(U"\U0010FFFD");
    QVERIFY(fixture.editor()->insertText(nobody));
    QCOMPARE(notices.count(), 2);
    const pdf::PDFAppEditContentNoticeRequest withoutFont = notices.at(1).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(withoutFont.id, QString::fromLatin1(Editor::NOTICE_NO_FONT));
    QCOMPARE(withoutFont.severity, pdf::PDFAppEditContentNoticeRequest::Severity::Error);
    QVERIFY(withoutFont.title.contains(nobody));
    QVERIFY(fixture.editor()->isWithoutFontItem(7));
    QCOMPARE(fixture.editor()->getWithoutFontItems(), std::vector<size_t>{ 7 });
}

void AppToolContentTextTest::routedCommandsAnsweredWhileTyping()
{
    // zadani_gui.md 4.20 way 2, notes 11 R3-1: while typing the tool answers Select All, Paste, Delete, and Copy / Cut with a
    // selection only; without typing it does not answer (the entries of P12 / P23 would)
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    using State = pdf::PDFAppToolCommandState;
    QCOMPARE(fixture.context->getApplicationCommandState(pdf::PDFAppCommands::copy()), State::NotHandled);
    QVERIFY(fixture.beginTyping());
    QCOMPARE(fixture.context->getApplicationCommandState(pdf::PDFAppCommands::selectAll()), State::Enabled);
    QCOMPARE(fixture.context->getApplicationCommandState(pdf::PDFAppCommands::paste()), State::Enabled);
    QCOMPARE(fixture.context->getApplicationCommandState(pdf::PDFAppCommands::deleteSelection()), State::Enabled);
    QCOMPARE(fixture.context->getApplicationCommandState(pdf::PDFAppCommands::copy()), State::Disabled);
    QCOMPARE(fixture.context->getApplicationCommandState(pdf::PDFAppCommands::cut()), State::Disabled);

    // Select All by the routed command (from the event loop): the whole text
    QVERIFY(fixture.context->handleApplicationCommand(pdf::PDFAppCommands::selectAll()));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.editor()->getSelection(), std::make_pair(size_t(0), size_t(5)));
    QCOMPARE(fixture.context->getApplicationCommandState(pdf::PDFAppCommands::copy()), State::Enabled);

    // Delete by the routed command: the selected characters
    QVERIFY(fixture.context->handleApplicationCommand(pdf::PDFAppCommands::deleteSelection()));
    QCoreApplication::processEvents();
    QVERIFY2(fixture.editor()->getModel().getText().isEmpty(), qPrintable(fixture.editor()->getModel().getText() + QStringLiteral(" / ") + fixture.context->getLastRefusalText()));
}

void AppToolContentTextTest::copyCutPastePlainText()
{
    // zadani_gui.md 4.17, 4.22: Ctrl+C gives the plain text of the selected characters, Ctrl+X removes them, Ctrl+V types
    // the plain text of the clipboard at the caret
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    editor->setCaret(0, false);
    editor->setCaret(2, true);
    QVERIFY(editor->copy());
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("AB"));

    // The own format of P23 with the characters as its text (no nodes)
    QVERIFY(QGuiApplication::clipboard()->mimeData()->hasFormat(QString::fromLatin1(pdf::PDFAppEditContentClipboard::MIME_TYPE)));
    QString errorText;
    const std::optional<pdf::PDFAppEditContentClipboardData> data = pdf::PDFAppEditContentClipboard::readMimeData(QGuiApplication::clipboard()->mimeData(), &errorText);
    QVERIFY2(data, qPrintable(errorText));
    QCOMPARE(data->plainText, QStringLiteral("AB"));
    QVERIFY(data->nodes.empty());
    QVERIFY(editor->cut());
    QCOMPARE(fixture.modelText(), QStringLiteral(" DA"));
    editor->setCaret(3, false);
    QVERIFY(editor->paste());
    QCOMPARE(fixture.modelText(), QStringLiteral(" DAAB"));
    QCOMPARE(editor->getCaret(), size_t(5));
}

void AppToolContentTextTest::pastedTextIsHostileInput()
{
    // zadani_overeni.md 6.2: the text of the clipboard - CR LF and CR are line breaks, a tab a space; a control or a
    // bidirectional formatting character, or more than 65 536 characters, paste nothing (and say so)
    QCOMPARE(Editor::getPastedText(QStringLiteral("A\r\nB\rC\tD")), QStringLiteral("A\nB\nC D"));
    QCOMPARE(Editor::getPastedText(QString(QStringLiteral("A")) + QChar(0x0001)), QString());
    QCOMPARE(Editor::getPastedText(QString(QStringLiteral("A")) + QChar(0x202E)), QString());
    QCOMPARE(Editor::getPastedText(QString(pdf::PDFContentTextModel::MAXIMUM_TEXT_LENGTH, QChar(u'A'))).size(), pdf::PDFContentTextModel::MAXIMUM_TEXT_LENGTH);
    QCOMPARE(Editor::getPastedText(QString(pdf::PDFContentTextModel::MAXIMUM_TEXT_LENGTH + 1, QChar(u'A'))), QString());

    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QSignalSpy notices(fixture.context.data(), &Context::noticeRequested);
    QGuiApplication::clipboard()->setText(QString(QStringLiteral("A")) + QChar(0x0007));
    QVERIFY(!fixture.editor()->paste());
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>().id, QString::fromLatin1(Editor::NOTICE_CLIPBOARD));
}

void AppToolContentTextTest::menuInsideTheText()
{
    // Owner 2026-11-28 (frames, item 7): a right click inside of the typed text opens the small menu Cut, Copy, Paste, Select
    // All (by popup; the rows call the routed commands, Cut and Copy disabled without a selection); a right click outside
    // ends typing
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QWidget* viewport = fixture.view()->viewport();
    const QPoint inside = fixture.pixel(QPointF(30.0, 105.0));
    QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, inside, viewport->mapToGlobal(inside));
    QApplication::sendEvent(viewport, &menuEvent);
    QMenu* menu = fixture.editor()->getMenu();
    QVERIFY(menu);
    QVERIFY(menu->isVisible());
    // The four rows, a separator and Split Text (FX12 A.11)
    QCOMPARE(menu->actions().size(), 6);
    QVERIFY(menu->actions().at(4)->isSeparator());
    QCOMPARE(menu->actions().at(0)->text(), QStringLiteral("Cut"));
    QCOMPARE(menu->actions().at(3)->text(), QStringLiteral("Select All"));
    QVERIFY(!menu->actions().at(0)->isEnabled());
    QVERIFY(menu->actions().at(3)->isEnabled());
    QCOMPARE(menu->actions().at(1)->shortcut(), QKeySequence(QKeySequence::Copy));

    // A row runs the routed command from the event loop
    menu->actions().at(3)->trigger();
    QCOMPARE(fixture.editor()->getSelection(), std::make_pair(fixture.editor()->getCaret(), size_t(0)));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.editor()->getSelection(), std::make_pair(size_t(0), size_t(5)));
    menu->close();
    QCoreApplication::processEvents();

    // Outside: the press ends typing
    const QPoint outside = fixture.pixel(QPointF(180.0, 180.0));
    fixture.sendMouse(QEvent::MouseButtonPress, outside, Qt::RightButton, Qt::RightButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, outside, Qt::RightButton, Qt::NoButton);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
}

void AppToolContentTextTest::newTextByClickAndFirstCharacter()
{
    // zadani_gui.md 4.16 (the tool Text), frame -text-new-box: a click begins a line at the point; the first typed
    // character (also a letter of a tool) makes the new text object there (AddText) and typing goes on in it, the tool Text
    // stays (no mode label); Esc ends the text and the gesture
    //
    // A new text is a fallback font made from a font of the system (QE.1); without any font the core refuses AddText
    // (FX4 item 4). The platform offscreen of the test runs on Windows has no font: the row runs this program again as a
    // child with the fonts of Windows (the other rows keep their environment).
#ifdef Q_OS_WIN
    if (!pdftest::ContentTestFonts::hasFontWithFile() && !qEnvironmentVariableIsSet("PDF4QT_TEST_CHILD_WITH_FONTS"))
    {
        QTemporaryDir resultFolder;
        QVERIFY(resultFolder.isValid());
        const QString resultFile = resultFolder.filePath(QStringLiteral("result.txt"));
        const QString windowsFolder = qEnvironmentVariableIsEmpty("WINDIR") ? QStringLiteral("C:/Windows") : qEnvironmentVariable("WINDIR");

        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PDF4QT_TEST_CHILD_WITH_FONTS"), QStringLiteral("1"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        environment.insert(QStringLiteral("QT_QPA_FONTDIR"), windowsFolder + QStringLiteral("/Fonts"));

        QProcess child;
        child.setProcessEnvironment(environment);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), { QStringLiteral("newTextByClickAndFirstCharacter"), QStringLiteral("-o"), resultFile + QStringLiteral(",txt") });
        QVERIFY(child.waitForStarted(ContentTextTestHelper::timeout(30000)));
        QVERIFY(child.waitForFinished(ContentTextTestHelper::timeout(120000)));
        QFile result(resultFile);
        const QByteArray output = child.readAll() + (result.open(QIODevice::ReadOnly) ? result.readAll() : QByteArray());
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
        QVERIFY2(output.contains("PASS   : AppToolContentTextTest::newTextByClickAndFirstCharacter()"), output.constData());
        return;
    }
#endif
    if (!pdftest::ContentTestFonts::hasFontWithFile())
    {
        QSKIP("The platform has no font of the system: no new text can be made.");
    }

    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    fixture.click(QPointF(50.0, 40.0));
    Editor* editor = fixture.editor();
    QVERIFY(editor->isNewTextPending());
    QVERIFY(!editor->isTyping());
    QVERIFY(fixture.context->getSession()->getUndoStack()->isClean());

    QTest::keyClick(fixture.view(), Qt::Key_V);
    QVERIFY(editor->isTyping());
    QVERIFY(!editor->isNewTextPending());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT));
    QCOMPARE(fixture.controller()->getModeLabel(), QString());
    const NodeReference newText = editor->getLastNewText();
    QVERIFY(newText.isValid());
    QCOMPARE(editor->getTextNode(), newText);
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).size(), size_t(2));
    QCOMPARE(editor->getModel().getText(), QStringLiteral("v"));

    // Its first base line starts at the point of the click
    const pdf::PDFContentTextModel& model = editor->getModel();
    const QPointF origin = model.getMatrix().map(model.getItems().front().textMatrix.map(QPointF(0.0, 0.0)));
    QVERIFY(ContentTextTestHelper::isNear(origin.x(), 50.0));
    QVERIFY(ContentTextTestHelper::isNear(origin.y(), 40.0));

    QTest::keyClick(fixture.view(), Qt::Key_W);
    QCOMPARE(editor->getModel().getText(), QStringLiteral("vw"));
    QTest::keyClick(fixture.view(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QVERIFY(!editor->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
}

void AppToolContentTextTest::textCardActsOnSelectedCharacters()
{
    // zadani_gui.md 4.17, 4.19: while typing the card Text acts on the selected characters - the size of A only
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    editor->setCaret(0, false);
    editor->setCaret(1, true);

    const pdf::PDFAppEditContentCardEntry* entry = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT));
    QVERIFY(entry && entry->isShown(fixture.context));
    std::unique_ptr<pdf::PDFAppEditContentCard> card(entry->createCard(fixture.context, nullptr));
    card->updateCard();
    pdf::PDFDoubleSpinBox* size = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize"));
    QVERIFY(size);
    QCOMPARE(size->value(), 20.0);
    Q_EMIT size->valueEntered(30.0);

    const pdf::PDFContentTextModel& model = editor->getModel();
    QCOMPARE(model.getRangeState(0, 1).fontSize.value_or(0.0), 30.0);
    QCOMPARE(model.getRangeState(1, 4).fontSize.value_or(0.0), 20.0);
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));
    QCOMPARE(editor->getSelection(), std::make_pair(size_t(0), size_t(1)));
    QVERIFY(editor->isTyping());
    pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
    card.reset();
}

void AppToolContentTextTest::textCardActsOnNextCharacter()
{
    // zadani_gui.md 4.17: without a selection the card acts on the next typed character - nothing changes until then, the
    // character typed gets the size (one undo step with it), the glyph in front of it keeps its own
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    pdf::PDFContentTextProperties properties;
    properties.fontSize = 30.0;
    QVERIFY(editor->setProperties(properties));
    QVERIFY(fixture.context->getSession()->getUndoStack()->isClean());
    QCOMPARE(editor->getPendingProperties().fontSize.value_or(0.0), 30.0);

    QTest::keyClick(fixture.view(), Qt::Key_D);
    const pdf::PDFContentTextModel& model = editor->getModel();
    QCOMPARE(model.getItemCount(), size_t(6));
    QCOMPARE(model.getRangeState(5, 1).fontSize.value_or(0.0), 30.0);
    QCOMPARE(model.getRangeState(4, 1).fontSize.value_or(0.0), 20.0);
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));
    QVERIFY(editor->getPendingProperties().isEmpty());

    // A move of the caret forgets the pending properties
    QVERIFY(editor->setProperties(properties));
    editor->moveCaret(Editor::Move::Left, false);
    QVERIFY(editor->getPendingProperties().isEmpty());
}

void AppToolContentTextTest::textCardActsOnWholeTexts()
{
    // zadani_gui.md 4.19: without typing the card acts on every selected text as a whole, one undo step; a locked text is
    // left alone (R7-4)
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB) Tj ET BT /F1 20 Tf 20 150 Td (DA) Tj ET\n");
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(content));
    QVERIFY(fixture.showPage(0));
    const std::vector<NodeReference> texts = ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(2));
    fixture.context->getSelection()->setNodes(texts);
    pdf::PDFContentTextProperties properties;
    properties.characterSpacing = 2.0;
    QVERIFY(fixture.editor()->setProperties(properties));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));

    // The selection of both texts stays (a command of the core asks to select the text it changed)
    QCOMPARE(fixture.context->getSelection()->getNodes(), texts);
    for (const NodeReference& text : texts)
    {
        const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), text);
        QCOMPARE(model.getRangeState(0, model.getItemCount()).characterSpacing.value_or(0.0), 2.0);
    }

    fixture.context->getSession()->setNodeLocked(texts.back(), true);
    properties.characterSpacing = 4.0;
    QVERIFY(fixture.editor()->setProperties(properties));
    const pdf::PDFContentTextModel first = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), texts.front());
    const pdf::PDFContentTextModel second = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), texts.back());
    QCOMPARE(first.getRangeState(0, first.getItemCount()).characterSpacing.value_or(0.0), 4.0);
    QCOMPARE(second.getRangeState(0, second.getItemCount()).characterSpacing.value_or(0.0), 2.0);
}

void AppToolContentTextTest::textCardRowsOfTheFrames()
{
    // Frames -text-caret, -text-properties, -text-wrap (coordinator 2026-11-28 items 8, 9): the expanded rows only while the
    // section is expanded, Alignment only while wrapping is on, the notes of the wrap word by word; Wrap text lays the text
    // out by the width of its widest line
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    fixture.context->getSelection()->setNode(fixture.text());
    const pdf::PDFAppEditContentCardEntry* entry = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT));
    QVERIFY(entry->isShown(fixture.context));
    QWidget host;
    pdf::PDFAppEditContentCard* card = entry->createCard(fixture.context, &host);
    card->updateCard();
    host.show();
    QCoreApplication::processEvents();

    QWidget* rise = card->findChild<QWidget*>(QStringLiteral("editContentTextRise"));
    QWidget* alignment = card->findChild<QWidget*>(QStringLiteral("editContentTextAlignment"));
    pdf::PDFLabel* wrapNote = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentTextWrapNote"));
    QCheckBox* wrap = card->findChild<QCheckBox*>(QStringLiteral("editContentTextWrap"));
    QVERIFY(rise && alignment && wrapNote && wrap);
    QVERIFY(!rise->isVisibleTo(&host));
    QVERIFY(!alignment->isVisibleTo(&host));
    QCOMPARE(wrapNote->text(), QStringLiteral("Lines keep their breaks; typing moves only the rest of the line."));

    card->getSections().front()->setExpanded(true);
    QVERIFY(rise->isVisibleTo(&host));
    QVERIFY(fixture.context->isSectionExpanded(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT)));

    wrap->click();
    QCOMPARE(fixture.editor()->getWrap(fixture.text()).isEnabled, true);
    QVERIFY(ContentTextTestHelper::isNear(fixture.editor()->getWrap(fixture.text()).width, 58.0));
    card->updateCard();
    QVERIFY(alignment->isVisibleTo(&host));
    QCOMPARE(wrapNote->text(), QStringLiteral("Lines are re-wrapped to the width of the block."));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::glyphCardSetsUnicode()
{
    // zadani_gui.md 4.17, 4.19, frame -text-no-unicode: one selected glyph without a Unicode value adds the card Glyph (the
    // card Text stays); its value is written by SetGlyphUnicode, the glyph gets the text
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AD) Tj ET\n"), 1, &ContentTextTestHelper::addFontWithoutUnicode));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    QVERIFY(editor->getModel().getItems()[1].text.isEmpty());
    const QString glyphCard = QString::fromLatin1(pdf::PDFAppEditContentCardIds::GLYPH);
    QVERIFY(!fixture.context->isCardRequested(glyphCard));

    QSignalSpy notices(fixture.context.data(), &Context::noticeRequested);
    editor->setCaret(1, false);
    editor->setCaret(2, true);
    QCOMPARE(editor->getSelectedGlyphWithoutUnicode(), std::optional<size_t>(1));
    QVERIFY(fixture.context->isCardRequested(glyphCard));
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>().id, QString::fromLatin1(Editor::NOTICE_NO_UNICODE));
    const pdf::PDFAppEditContentCardEntry* entry = fixture.registry.findCard(glyphCard);
    QVERIFY(entry->isShown(fixture.context));
    QVERIFY(fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT))->isShown(fixture.context));

    QWidget host;
    pdf::PDFAppEditContentCard* card = entry->createCard(fixture.context, &host);
    card->updateCard();
    pdf::PDFLineEdit* value = card->findChild<pdf::PDFLineEdit*>(QStringLiteral("editContentGlyphUnicode"));
    QVERIFY(value);
    QVERIFY(value->text().isEmpty());
    value->setText(QStringLiteral("x"));
    QTest::keyClick(value, Qt::Key_Return);
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));
    QCOMPARE(editor->getModel().getItems()[1].text, QStringLiteral("x"));
    QVERIFY(!editor->getSelectedGlyphWithoutUnicode());
    QVERIFY(!fixture.context->isCardRequested(glyphCard));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::renderingModeRows()
{
    // ISO 32000-2, 9.3.6, Table 104: Fill 0, Stroke 1, Fill and stroke 2, Invisible 3; with the clipping path 4 - 7
    using C = pdf::PDFAppEditContentTextCards;
    using M = pdf::TextRenderingMode;
    const std::vector<std::pair<std::pair<int, bool>, M>> rows = { { { 0, false }, M::Fill }, { { 1, false }, M::Stroke }, { { 2, false }, M::FillStroke }, { { 3, false }, M::Invisible },
                                                                   { { 0, true }, M::FillClip }, { { 1, true }, M::StrokeClip }, { { 2, true }, M::FillStrokeClip }, { { 3, true }, M::Clip } };
    for (const auto& [row, mode] : rows)
    {
        QCOMPARE(C::getRenderingMode(row.first, row.second), mode);
        QCOMPARE(C::getRenderingRow(mode), row);
    }
}

void AppToolContentTextTest::lineSpacingAndWidth()
{
    // The row Line spacing: the distance of the base lines (100 and 76: 24); the width of a wrap: the widest line "AB DA"
    // 20 ... 78 = 58 (ISO 32000-2, 9.4.4 by the widths of the test font)
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB DA) Tj 0 -24 Td (B) Tj ET\n");
    pdf::PDFDocumentPointer document = ContentTextTestHelper::createDocument(content, 1);
    ContentTextTestFixture fixture(document);
    QVERIFY(fixture.showPage(0));
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.text());
    QCOMPARE(model.getLines().size(), size_t(2));
    QVERIFY(ContentTextTestHelper::isNear(pdf::PDFAppEditContentTextCards::getLineSpacing(model).value_or(0.0), 24.0));
    QVERIFY(ContentTextTestHelper::isNear(pdf::PDFAppEditContentTextCards::getLineWidth(model), 58.0));
    QCOMPARE(pdf::PDFAppEditContentTextCards::getFontNote(model), QStringLiteral("Font of this computer, not embedded. A character the font lacks is written with a fallback font."));
}

void AppToolContentTextTest::lineSpacingRowSetsTheLeading()
{
    // FX4 item 5 (zadani_gui.md 4.19, the row Line spacing of the card Text): "AB DA" at (20, 100), "B" at (20, 76) in 20 pt.
    // The row shows the distance 24 and is enabled; 30 entered while typing (no selection) is the line spacing of the whole
    // text, one undo step: TL 30, the second line at 100 - 30 = 70; typing goes on
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB DA) Tj 0 -24 Td (B) Tj ET\n");
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(content));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    editor->setCaret(2, false);

    const pdf::PDFAppEditContentCardEntry* entry = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT));
    QVERIFY(entry && entry->isShown(fixture.context));
    std::unique_ptr<pdf::PDFAppEditContentCard> card(entry->createCard(fixture.context, nullptr));
    card->updateCard();
    pdf::PDFDoubleSpinBox* lineSpacing = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextLineSpacing"));
    QVERIFY(lineSpacing);
    QVERIFY(lineSpacing->isEnabled());
    QVERIFY(ContentTextTestHelper::isNear(lineSpacing->value(), 24.0));
    Q_EMIT lineSpacing->valueEntered(30.0);

    const pdf::PDFContentTextModel& model = editor->getModel();
    QCOMPARE(model.getLines().size(), size_t(2));
    QCOMPARE(model.getRangeState(0, model.getItemCount()).leading.value_or(0.0), 30.0);
    const QPointF origin = model.getMatrix().map(model.getItems()[5].textMatrix.map(QPointF(0.0, 0.0)));
    QVERIFY(ContentTextTestHelper::isNear(origin.x(), 20.0));
    QVERIFY(ContentTextTestHelper::isNear(origin.y(), 70.0));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));
    QVERIFY(editor->isTyping());
    QVERIFY(editor->getPendingProperties().isEmpty());

    card->updateCard();
    QVERIFY(ContentTextTestHelper::isNear(lineSpacing->value(), 30.0));
    pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
    card.reset();
}

void AppToolContentTextTest::backspaceAndDeleteJoinLines()
{
    // FX4 item 7 (zadani_gui.md 4.17, basic typing): "AB DA" at (20, 100), "B" at (20, 76) in 20 pt. Backspace at the start
    // of the second line joins it to the first one: B behind "AB DA" at 20 + (0.7 + 0.65 + 0.3 + 0.55 + 0.7) x 20 = 78 on
    // the base line 100, the caret in front of it (not at a line start), one undo step. Enter splits it again; Delete at the
    // end of the first line joins them again.
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB DA) Tj 0 -24 Td (B) Tj ET\n");
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(content));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    QWidget* view = fixture.view();

    auto originOf = [editor](size_t item)
    {
        const pdf::PDFContentTextModel& model = editor->getModel();
        return model.getMatrix().map(model.getItems()[item].textMatrix.map(QPointF(0.0, 0.0)));
    };

    editor->setCaret(5, false, true);
    QVERIFY(editor->isCaretAtLineStart());
    QTest::keyClick(view, Qt::Key_Backspace);
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAB"));
    QCOMPARE(editor->getModel().getLines().size(), size_t(1));
    QVERIFY(ContentTextTestHelper::isNear(originOf(5).x(), 78.0));
    QVERIFY(ContentTextTestHelper::isNear(originOf(5).y(), 100.0));
    QCOMPARE(editor->getCaret(), size_t(5));
    QVERIFY(!editor->isCaretAtLineStart());
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));

    // Enter: B on a new line 24 below (1.2 x 20); B is the last item (the rewrite may keep a spacer in front of it)
    QTest::keyClick(view, Qt::Key_Return);
    QCOMPARE(editor->getModel().getLines().size(), size_t(2));
    const size_t lastItem = editor->getModel().getItemCount() - 1;
    QVERIFY(ContentTextTestHelper::isNear(originOf(lastItem).y(), 76.0));

    // Delete at the end of the first line (the start of the second line, not at the line start)
    const size_t lineStart = editor->getModel().getLines()[1].firstItem;
    editor->setCaret(lineStart, false, false);
    QVERIFY(!editor->isCaretAtLineStart());
    QTest::keyClick(view, Qt::Key_Delete);
    QCoreApplication::processEvents();      // Del is the key of the routed command edit.delete (answered from the event loop)
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAB"));
    QCOMPARE(editor->getModel().getLines().size(), size_t(1));
    QVERIFY(ContentTextTestHelper::isNear(originOf(editor->getModel().getItemCount() - 1).x(), 78.0));
    QVERIFY(ContentTextTestHelper::isNear(originOf(editor->getModel().getItemCount() - 1).y(), 100.0));
    QCOMPARE(editor->getCaret(), lineStart);
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(3));

    // Undo gives the two lines back
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.text()).getLines().size(), size_t(2));
}

void AppToolContentTextTest::canvasCommandsMoveTheCaret()
{
    // R10-1 (zadani_gui.md 4.17, 4.20): with the registry of the application Home / End / Page Up / Page Down are the page
    // commands of the scope Canvas - while typing they move the caret (the typing tool does not answer them), on a middle
    // page of three. "AB DA" at (20, 100), "B" at (20, 76): Home / End the line (5 / 6 on the second line), Ctrl+Home / End
    // and Page Up / Down the text (0 / 6); Down from 1 (x 34) goes to 6 (x 33 of the second line, nearer than 20), Up from 6
    // to 1 (x 34)
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB DA) Tj 0 -24 Td (B) Tj ET\n");
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(content, 3), true);
    QVERIFY(fixture.showPage(1));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    QWidget* view = fixture.view();
    QCOMPARE(editor->getCaret(), size_t(6));

    const auto press = [&fixture, view](Qt::Key key, Qt::KeyboardModifiers modifiers)
    {
        QTest::keyClick(view, key, modifiers);
        QCoreApplication::processEvents();
        return fixture.context->getPageIndex() == 1 && fixture.editor()->isTyping();
    };
    QVERIFY(press(Qt::Key_Home, Qt::NoModifier));
    QCOMPARE(editor->getCaret(), size_t(5));
    QVERIFY(editor->isCaretAtLineStart());
    QVERIFY(press(Qt::Key_End, Qt::NoModifier));
    QCOMPARE(editor->getCaret(), size_t(6));
    QVERIFY(press(Qt::Key_Home, Qt::ControlModifier));
    QCOMPARE(editor->getCaret(), size_t(0));
    QVERIFY(press(Qt::Key_End, Qt::ControlModifier));
    QCOMPARE(editor->getCaret(), size_t(6));
    QVERIFY(press(Qt::Key_PageUp, Qt::NoModifier));
    QCOMPARE(editor->getCaret(), size_t(0));
    QVERIFY(press(Qt::Key_PageDown, Qt::NoModifier));
    QCOMPARE(editor->getCaret(), size_t(6));

    editor->setCaret(1, false);
    QVERIFY(press(Qt::Key_Down, Qt::NoModifier));
    QCOMPARE(editor->getCaret(), size_t(6));
    QVERIFY(press(Qt::Key_Up, Qt::NoModifier));
    QCOMPARE(editor->getCaret(), size_t(1));
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT_EDIT));
}

void AppToolContentTextTest::typingStartedFromTheTree()
{
    // R10-2 (zadani_gui.md 4.17, 4.18): Enter on the row of a text in the tab Objects starts typing and gives the canvas
    // the keyboard focus - a typed letter lands in the text (not in the search of the tree), the selection stays the text;
    // Delete removes a character, not the object
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()), true);
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.objects);
    QTreeView* tree = fixture.objects->getTree();
    fixture.context->getSelection()->setNode(fixture.text());
    QCoreApplication::processEvents();
    const QModelIndex row = ContentTextTestHelper::findRow(tree->model(), fixture.text());
    QVERIFY(row.isValid());
    tree->setCurrentIndex(row);
    tree->setFocus();
    QVERIFY(tree->hasFocus());

    QTest::keyClick(tree, Qt::Key_Return);
    QCoreApplication::processEvents();
    QVERIFY(fixture.editor()->isTyping());
    QVERIFY(fixture.view()->hasFocus());

    QTest::keyClicks(QApplication::focusWidget(), QStringLiteral("D"));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAD"));
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ fixture.text() });

    fixture.editor()->setCaret(0, false);
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Delete);
    QCoreApplication::processEvents();
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).size(), size_t(1));
    QCOMPARE(fixture.modelText(), QStringLiteral("B DAD"));
}

void AppToolContentTextTest::selectionChangeEndsTyping()
{
    // R10-3 (zadani_gui.md 4.14, 4.15, 4.17): another selection (the tree, a menu) ends typing - from the event loop, never
    // inside of the emission of the selection; the card Text then follows the selection (the square: no card Text). A new
    // text before its first character is not ended by its own start; a selected object ends it.
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.context->getSelection()->setNode(fixture.square());
    QVERIFY(fixture.editor()->isTyping());
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(!fixture.scene()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ fixture.square() });
    QVERIFY(!fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT))->isShown(fixture.context));

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    QVERIFY(fixture.editor()->startNewText(QPointF(50.0, 40.0), std::nullopt));
    QCoreApplication::processEvents();
    QVERIFY(fixture.editor()->isNewTextPending());
    QVERIFY(fixture.context->getSelection()->isEmpty());
    fixture.context->getSelection()->setNode(fixture.square());
    QVERIFY(fixture.editor()->isNewTextPending());
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isNewTextPending());
}

void AppToolContentTextTest::markedCharactersCostLinear()
{
    // R10-4 (zadani_overeni.md 6.2): the marks of the typed characters cost one lookup per mark - a paint of 65 536
    // characters in a fallback font (Ł, see typedCharacterNotices) takes about 16 times the paint of 4 096 (linear), not
    // 256 times (one search over the marks for every item: items x marks). Bound 64 (scaled by nothing: a ratio). With the
    // fonts of Windows (a child process).
    QString childError;
    if (ContentTextTestHelper::runInChildWithFonts(QStringLiteral("markedCharactersCostLinear"), &childError))
    {
        QVERIFY2(childError.isEmpty(), qPrintable(childError));
        return;
    }
    if (!pdftest::ContentTestFonts::hasFontWithFile())
    {
        QSKIP("The platform has no font of the system: no fallback font can be made.");
    }

    const auto measure = [](qsizetype count, qint64* time)
    {
        ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent(), 1));
        if (!fixture.showPage(0) || !fixture.beginTyping() || !fixture.editor()->insertText(QString(count, QChar(0x0141))))
        {
            return false;
        }
        if (fixture.editor()->getFallbackItems().size() != size_t(count))
        {
            qWarning() << "marks" << fixture.editor()->getFallbackItems().size();
            return false;
        }
        pdf::PDFAppEditContentTextEditItem* item = dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getTypingItem());
        *time = item ? ContentTextTestHelper::paintTime(item) : 0;
        const QString status = pdf::PDFAppEditContentTextEditTool::getTypingStatusText(fixture.editor());
        return item && status.contains(QChar(0x0141));
    };
    qint64 small = 0;
    qint64 large = 0;
    QVERIFY(measure(4096, &small));
    QVERIFY(measure(65536, &large));
    QVERIFY2(large <= 64 * std::max<qint64>(small, 1000), qPrintable(QStringLiteral("%1 us / %2 us").arg(large).arg(small)));
}

void AppToolContentTextTest::caretMoveRefreshesOnlyTheCaret()
{
    // R10-12: a move of the caret reads the display text of the typed text no more (a new version of the container does);
    // the card Text is updated once per turn of the event loop and fills its font list once. "AB" in 20 pt and "DA" in
    // 30 pt: the character in front of the caret alternates 20 / 30 four times in one turn - one update of the card shows
    // the last one (30, the value it shows already: no change of the field), four updates would change it four times.
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB) Tj /F1 30 Tf (DA) Tj ET\n");
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(content));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    pdf::PDFAppEditContentTextEditItem* item = dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getTypingItem());
    QVERIFY(item);
    const int reads = item->getTextReadCount();
    editor->moveCaret(Editor::Move::Left, false);
    editor->moveCaret(Editor::Move::Left, true);
    editor->moveCaret(Editor::Move::TextStart, false);
    QCOMPARE(item->getTextReadCount(), reads);
    editor->setCaret(4, false);
    QTest::keyClick(fixture.view(), Qt::Key_D);
    QCOMPARE(item->getTextReadCount(), reads + 1);

    QWidget host;
    const pdf::PDFAppEditContentCardEntry* entry = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT));
    pdf::PDFAppEditContentCard* card = entry->createCard(fixture.context, &host);
    card->updateCard();
    pdf::PDFDoubleSpinBox* size = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize"));
    pdf::PDFComboBox* font = card->findChild<pdf::PDFComboBox*>(QStringLiteral("editContentTextFont"));
    QVERIFY(size && font);
    QCOMPARE(size->value(), 30.0);
    QSignalSpy sizes(size, &QDoubleSpinBox::valueChanged);
    QSignalSpy rows(font->model(), &QAbstractItemModel::rowsInserted);
    ContentTextMetaCallCounter calls;
    card->installEventFilter(&calls);
    for (size_t caret : { size_t(1), size_t(3), size_t(1), size_t(3) })
    {
        editor->setCaret(caret, false);
    }
    QCoreApplication::processEvents();
    QCOMPARE(calls.count, 1);
    card->removeEventFilter(&calls);
    QCOMPARE(sizes.count(), 0);
    QCOMPARE(rows.count(), 0);
    editor->setCaret(1, false);
    QCoreApplication::processEvents();
    QCOMPARE(size->value(), 20.0);
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::wrapFollowsUndoAndRedo()
{
    // R10-5 (zadani_gui.md 4.14): the wrap of a text follows undo and redo - Undo of Wrap text (58 = the widest line, see
    // lineSpacingAndWidth), then a typed D stays on one line (wrapped at 58 "AB DAD" of 69 would break); Redo wraps again;
    // Undo of the width drag gives the width back; a refused wrap (a vertical text) writes no wrap
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    pdf::PDFContentTextWrapOptions wrap;
    wrap.isEnabled = true;
    QVERIFY(editor->setWrap(wrap));
    QVERIFY(ContentTextTestHelper::isNear(editor->getWrap(fixture.text()).width, 58.0));
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QVERIFY(!editor->getWrap(fixture.text()).isEnabled);
    QVERIFY(fixture.context->getSession()->redo().has_value());
    QCoreApplication::processEvents();
    QVERIFY(editor->getWrap(fixture.text()).isEnabled);
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QVERIFY(editor->isTyping());
    editor->setCaret(5, false);
    QTest::keyClicks(fixture.view(), QStringLiteral("D"));
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAD"));
    QCOMPARE(editor->getModel().getLines().size(), size_t(1));

    // The width drag and its undo: "AB DAD" is 58 + 0.55 x 20 = 69 wide
    QVERIFY(editor->setWrap(wrap));
    QVERIFY(ContentTextTestHelper::isNear(editor->getWrap(fixture.text()).width, 69.0));
    QVERIFY(editor->setBlockWidth(80.0, 0.0));
    QVERIFY(ContentTextTestHelper::isNear(editor->getWrap(fixture.text()).width, 80.0));
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QVERIFY(ContentTextTestHelper::isNear(editor->getWrap(fixture.text()).width, 69.0));

    // Refused: a vertical text cannot be laid out by a wrap
    ContentTextTestFixture vertical(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 20 150 Td <00410042> Tj ET\n"), 1, &ContentTextTestHelper::addVerticalFont));
    QVERIFY(vertical.showPage(0));
    vertical.context->getSelection()->setNode(vertical.text());
    wrap.width = 50.0;
    QVERIFY(!vertical.editor()->setWrap(wrap));
    QVERIFY(!vertical.editor()->getWrap(vertical.text()).isEnabled);
}

void AppToolContentTextTest::wrapOfMoreTextsTakesEachWidth()
{
    // R10-6, item 17 (zadani_gui.md 4.19): Wrap text of the card over two selected texts lays each out to its own widest
    // line - "AB" (0.7 + 0.65) x 20 = 27, "AB DA" 58 - in one undo step, and both stay selected
    const QByteArray content = QByteArrayLiteral("BT /F1 20 Tf 20 150 Td (AB) Tj ET BT /F1 20 Tf 20 100 Td (AB DA) Tj ET\n");
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(content));
    QVERIFY(fixture.showPage(0));
    const std::vector<NodeReference> texts = ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(2));
    fixture.context->getSelection()->setNodes(texts);
    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT))->createCard(fixture.context, &host);
    card->updateCard();
    QCheckBox* wrap = card->findChild<QCheckBox*>(QStringLiteral("editContentTextWrap"));
    QVERIFY(wrap);
    wrap->click();
    QVERIFY(ContentTextTestHelper::isNear(fixture.editor()->getWrap(texts[0]).width, 27.0));
    QVERIFY(ContentTextTestHelper::isNear(fixture.editor()->getWrap(texts[1]).width, 58.0));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));
    QCOMPARE(fixture.context->getSelection()->getNodes(), texts);
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::caretAfterUndoAndRedo()
{
    // R10-7 (zadani_gui.md 4.17): "DD" typed at 1 ("ADDB DA", caret 3); Undo gives "AB DA" with the caret at the end of the
    // changed range - 1 (the common prefix A, the suffix "B DA") - and no selected characters; Redo puts it behind "ADD" (3)
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    Editor* editor = fixture.editor();
    editor->setCaret(1, false);
    QTest::keyClicks(fixture.view(), QStringLiteral("DD"));
    QCOMPARE(fixture.modelText(), QStringLiteral("ADDB DA"));
    QCOMPARE(editor->getCaret(), size_t(3));
    editor->setCaret(5, false);
    editor->setCaret(7, true);
    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    QVERIFY(editor->isTyping());
    QCOMPARE(editor->getCaret(), size_t(1));
    QVERIFY(!editor->hasSelection());
    QVERIFY(fixture.context->getSession()->redo().has_value());
    QCoreApplication::processEvents();
    QCOMPARE(fixture.modelText(), QStringLiteral("ADDB DA"));
    QCOMPARE(editor->getCaret(), size_t(3));
}

void AppToolContentTextTest::typingIsAnnounced()
{
    // R10-8 (zadani_gui.md 4.23): the start of typing announces the mode and the character at the caret, a move the
    // character ("AB DA": A at 4), two moves with Shift in one turn one announcement of two selected characters, the end
    // of typing the selection of objects again (the kind of the text)
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentView* view = fixture.view();
    QVERIFY(fixture.beginTyping());
    QCoreApplication::processEvents();
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Typing in the text · End of the text"));
    fixture.editor()->moveCaret(Editor::Move::Left, false);
    QCoreApplication::processEvents();
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("A"));
    const int count = view->getAnnouncementCount();
    fixture.editor()->moveCaret(Editor::Move::Left, true);
    fixture.editor()->moveCaret(Editor::Move::Left, true);
    QCoreApplication::processEvents();
    QCOMPARE(view->getAnnouncementCount(), count + 1);
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("2 character(s) selected"));
    QTest::keyClick(view, Qt::Key_Escape);
    QCoreApplication::processEvents();
    QCOMPARE(view->getAnnouncementText(), QStringLiteral("Text selected. Select tool."));
}

void AppToolContentTextTest::typingEndsByTheSession()
{
    // R10-9: Preview, another page, a new session and Hide of the typed text end typing, the tool is Select again
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent(), 3));
    QVERIFY(fixture.showPage(0));
    const QString select = QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT);
    QVERIFY(fixture.beginTyping());
    fixture.context->setPreviewActive(true);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), select);
    fixture.context->setPreviewActive(false);
    QCoreApplication::processEvents();

    QVERIFY(fixture.beginTyping());
    QVERIFY(fixture.showPage(2));
    QVERIFY(!fixture.editor()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), select);

    QVERIFY(fixture.beginTyping());
    fixture.context->reloadDocument(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent(), 3));
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(fixture.showPage(0));

    QVERIFY(fixture.beginTyping());
    fixture.context->getSession()->setNodeHidden(fixture.text(), true);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), select);
}

void AppToolContentTextTest::inputMethodCancel()
{
    // R10-9 (zadani_gui.md 4.17): the input method cancels its text (an empty event): nothing goes into the model
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QInputMethodEvent preedit(QStringLiteral("DA"), { });
    QApplication::sendEvent(fixture.view(), &preedit);
    QCOMPARE(fixture.editor()->getPreedit(), QStringLiteral("DA"));
    QInputMethodEvent cancel;
    QApplication::sendEvent(fixture.view(), &cancel);
    QVERIFY(fixture.editor()->getPreedit().isEmpty());
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    QVERIFY(fixture.context->getSession()->getUndoStack()->isClean());
}

void AppToolContentTextTest::menuClosesWhenTypingEnds()
{
    // R10-14: the menu inside of the text goes when typing ends (its rows would act on the objects of the selection)
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.editor()->openMenu(fixture.view()->mapToGlobal(QPoint(10, 10)));
    QPointer<QMenu> menu = fixture.editor()->getMenu();
    QVERIFY(menu && menu->isVisible());
    fixture.context->getSelection()->setNode(fixture.square());
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(!fixture.editor()->getMenu());
    QVERIFY(!menu || !menu->isVisible());
}

void AppToolContentTextTest::cancelCommitsTheCards()
{
    // R10-11 (zadani_gui.md 4.19): Esc of the shell (the cancel of the controller) while 30 is typed into Size and not
    // confirmed: the value is the command of the selected A before typing ends - never applied later to the whole text
    // when the focus leaves the field
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.editor()->setCaret(0, false);
    fixture.editor()->setCaret(1, true);
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT))->createCard(fixture.context, fixture.window);
    fixture.window->layout()->addWidget(card);
    card->updateCard();
    card->show();
    pdf::PDFDoubleSpinBox* size = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize"));
    QVERIFY(size);
    size->setFocus();
    size->selectAll();
    QTest::keyClicks(size, QStringLiteral("30"));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(0));

    QVERIFY(fixture.controller()->cancel());
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    fixture.button->setFocus();
    QCoreApplication::processEvents();
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.text());
    QCOMPARE(model.getRangeState(0, 1).fontSize.value_or(0.0), 30.0);
    QCOMPARE(model.getRangeState(1, 4).fontSize.value_or(0.0), 20.0);
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));

    // Preview stops the editing while 40 is typed and not confirmed: the controller returns to Select and the value is
    // discarded - after Preview the focus leaves the field and nothing changes
    QVERIFY(fixture.beginTyping());
    fixture.editor()->setCaret(1, false);
    fixture.editor()->setCaret(2, true);
    card->updateCard();
    size->setFocus();
    size->selectAll();
    QTest::keyClicks(size, QStringLiteral("40"));
    fixture.context->setPreviewActive(true);
    QCoreApplication::processEvents();
    QVERIFY(!fixture.editor()->isTyping());
    fixture.context->setPreviewActive(false);
    QCoreApplication::processEvents();
    fixture.button->setFocus();
    QCoreApplication::processEvents();
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(1));
    const pdf::PDFContentTextModel after = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.text());
    QCOMPARE(after.getRangeState(1, 4).fontSize.value_or(0.0), 20.0);
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::pageSwitchDoesNotCarryCardValue()
{
    // R10-11 (zadani_gui.md 4.19): 30 typed into Size for the text of page 1 and not confirmed, then another page - the
    // controller returns to Select and commits the value (for the text of page 1, which is not shown any more: nothing);
    // the value is never applied later to the text of page 2 selected there, when the focus leaves the field
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent(), 2));
    QVERIFY(fixture.showPage(0));
    fixture.context->getSelection()->setNode(fixture.text());
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT))->createCard(fixture.context, fixture.window);
    fixture.window->layout()->addWidget(card);
    card->updateCard();
    card->show();
    pdf::PDFDoubleSpinBox* size = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize"));
    QVERIFY(size);
    size->setFocus();
    size->selectAll();
    QTest::keyClicks(size, QStringLiteral("30"));
    fixture.context->setPage(1);
    QVERIFY(QTest::qWaitFor([&fixture]() { return fixture.context->getContainer() != nullptr; }, ContentTextTestHelper::timeout(15000)));
    QCoreApplication::processEvents();
    fixture.context->getSelection()->setNode(fixture.text());
    QCoreApplication::processEvents();
    fixture.button->setFocus();
    QCoreApplication::processEvents();
    const pdf::PDFContentTextModel model = pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), fixture.text());
    QCOMPARE(model.getRangeState(0, model.getItemCount()).fontSize.value_or(0.0), 20.0);
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), size_t(0));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::controlEnterIsNotTyped()
{
    // R10-13 (zadani_gui.md 4.20): Ctrl+Enter (Apply Changes) and Ctrl+Tab are no keys of typing - not taken from the
    // shortcuts, no line break; Enter and Tab are
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    const auto isOverridden = [&fixture](int key, Qt::KeyboardModifiers modifiers)
    {
        QKeyEvent event(QEvent::ShortcutOverride, key, modifiers);
        event.ignore();
        QApplication::sendEvent(fixture.view(), &event);
        return event.isAccepted();
    };
    QVERIFY(!isOverridden(Qt::Key_Return, Qt::ControlModifier));
    QVERIFY(!isOverridden(Qt::Key_Enter, Qt::ControlModifier | Qt::KeypadModifier));
    QVERIFY(!isOverridden(Qt::Key_Tab, Qt::ControlModifier));
    QVERIFY(isOverridden(Qt::Key_Return, Qt::NoModifier));
    QVERIFY(isOverridden(Qt::Key_Tab, Qt::NoModifier));
    QTest::keyClick(fixture.view(), Qt::Key_Return, Qt::ControlModifier);
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
}

void AppToolContentTextTest::statusFollowsTheCaret()
{
    // R10-15 (zadani_gui.md 4.21): a character selected by Shift+Left changes the state of the tool (the status bar and the
    // commands of the window read it again; coalesced) - the status text says the selected characters
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QCoreApplication::processEvents();
    QSignalSpy states(fixture.controller(), &pdf::PDFAppEditContentToolController::stateChanged);
    QTest::keyClick(fixture.view(), Qt::Key_Left, Qt::ShiftModifier);
    QCoreApplication::processEvents();
    QCOMPARE(states.count(), 1);
    QVERIFY(fixture.controller()->getStatusText().startsWith(QStringLiteral("1 character(s) selected")));
}

void AppToolContentTextTest::emptiedTextDeletedBeforePreview()
{
    // R10-16: a text emptied by typing is deleted before Preview stops the editing (the action Preview of the registry of
    // the application commits the pending edits first) - its own undo step
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()), true);
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.editor()->selectAll();
    QTest::keyClick(fixture.view(), Qt::Key_Backspace);
    QCOMPARE(fixture.editor()->getModel().getGlyphCount(), size_t(0));
    const size_t position = fixture.context->getSession()->getUndoStack()->getPosition();
    QVERIFY(fixture.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PREVIEW)));
    QCoreApplication::processEvents();
    QVERIFY(fixture.context->isPreviewActive());
    QVERIFY(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).empty());
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), position + 1);
}

void AppToolContentTextTest::selectionCardOfTyping()
{
    // Item 13 (frames -text-caret, -text-selection): the card Selection tells typing - "Text · typing" and "Line 1 of 1 ·
    // character 5 of 5" at the end of "AB DA"; two selected characters "2 character(s) selected" and "“AB” · line 1 of 1"
    // (the card follows the caret by itself, from the event loop)
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()), true);
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION))->createCard(fixture.context, &host);
    card->updateCard();
    pdf::PDFLabel* title = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionTitle"));
    pdf::PDFLabel* subtitle = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionSubtitle"));
    QVERIFY(title && subtitle);
    QCOMPARE(title->text(), QStringLiteral("Text · typing"));
    QVERIFY2(subtitle->text().startsWith(QStringLiteral("Line 1 of 1 · character 5 of 5")), qPrintable(subtitle->text()));
    fixture.editor()->setCaret(0, false);
    fixture.editor()->setCaret(2, true);
    QCoreApplication::processEvents();
    QCOMPARE(title->text(), QStringLiteral("2 character(s) selected"));
    QCOMPARE(subtitle->text(), QStringLiteral("“AB” · line 1 of 1"));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::newTextCardAndDefaults()
{
    // Item 14 (frame -text-new-box, zadani_gui.md 4.19): the card Text is shown from the start of a new text and shows what
    // its first character gets - the size the user set last by the card (18 here, else 12); in a family, whose face cannot
    // be embedded with TrueType outlines (the variable family of the test, not a font of the machine), a Type 3 font
    // (QE.1): Rendering and Add to the clipping path disabled with the note; a size set there is kept for the character
    QVERIFY(pdftest::ContentTestFonts::registerVariableFamily());
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QCOMPARE(fixture.editor()->getNewTextFontSize(), 12.0);
    fixture.context->getSelection()->setNode(fixture.text());
    pdf::PDFContentTextProperties properties;
    properties.fontSize = 18.0;
    QVERIFY(fixture.editor()->setProperties(properties));
    QCOMPARE(fixture.editor()->getNewTextFontSize(), 18.0);

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    QVERIFY(fixture.editor()->startNewText(QPointF(50.0, 40.0), std::nullopt));
    QVERIFY(fixture.context->isCardRequested(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT)));
    pdf::PDFContentTextProperties family;
    family.font = pdf::PDFContentFontRequest();
    family.font->family = pdftest::ContentTestFonts::getVariableFamily();
    QVERIFY(fixture.editor()->setProperties(family));
    QCOMPARE(fixture.editor()->getNewTextFamily(), pdftest::ContentTestFonts::getVariableFamily());
    const pdf::PDFAppEditContentCardEntry* entry = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT));
    QVERIFY(entry->isShown(fixture.context));
    QWidget host;
    pdf::PDFAppEditContentCard* card = entry->createCard(fixture.context, &host);
    card->updateCard();
    pdf::PDFDoubleSpinBox* size = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize"));
    QWidget* rendering = card->findChild<QWidget*>(QStringLiteral("editContentTextRendering"));
    QWidget* clip = card->findChild<QWidget*>(QStringLiteral("editContentTextClip"));
    pdf::PDFLabel* note = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentTextType3Note"));
    QVERIFY(size && rendering && clip && note);
    QCOMPARE(size->value(), 18.0);
    QVERIFY(!rendering->isEnabled() && !clip->isEnabled() && !note->isHidden());
    Q_EMIT size->valueEntered(24.0);
    QCOMPARE(fixture.editor()->getNewTextFontSize(), 24.0);
    QVERIFY(fixture.context->getSession()->getUndoStack()->getPosition() == 1);
    fixture.editor()->cancelNewText();
    QVERIFY(!fixture.context->isCardRequested(QString::fromLatin1(pdf::PDFAppEditContentCardIds::TEXT)));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::newBlockByDragAndEnter()
{
    // R10-9 (zadani_gui.md 4.16, 4.23, frame -text-new-box): a drag of the tool Text makes a block of the dragged width,
    // its first base line one size (12) below its top edge (the y axis of the page goes up); Enter without a text begins
    // a line in the middle of the visible part
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    const QPoint from = fixture.pixel(QPointF(40.0, 150.0));
    const QPoint to = fixture.pixel(QPointF(140.0, 120.0));
    fixture.sendMouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, (from + to) / 2, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    const QPointF first = fixture.view()->mapToScene(from);
    const QPointF last = fixture.view()->mapToScene(to);
    Editor* editor = fixture.editor();
    QVERIFY(editor->isNewTextPending());
    QVERIFY(ContentTextTestHelper::isNear(editor->getNewTextWidth().value_or(0.0), last.x() - first.x()));
    QVERIFY(ContentTextTestHelper::isNear(editor->getNewTextOrigin().x(), first.x()));
    QVERIFY(ContentTextTestHelper::isNear(editor->getNewTextOrigin().y(), std::max(first.y(), last.y()) - 12.0));
    QVERIFY(editor->getNewTextWrap().isEnabled);
    QTest::keyClick(fixture.view(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QVERIFY(!editor->isNewTextPending());

    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    QTest::keyClick(fixture.view(), Qt::Key_Return);
    QVERIFY(editor->isNewTextPending());
    const QPointF center = fixture.view()->mapToScene(fixture.view()->viewport()->rect().center());
    QVERIFY(ContentTextTestHelper::isNear(editor->getNewTextOrigin().x(), center.x()));
    QVERIFY(ContentTextTestHelper::isNear(editor->getNewTextOrigin().y(), center.y()));
    QVERIFY(!editor->getNewTextWidth());
}

void AppToolContentTextTest::splitTextWhileTyping()
{
    // Item 15: Split Text of the object menu (CONTEXT, where the registry puts it) is shown and enabled while typing with
    // the caret inside of the text; it splits "AB DA" at 2 into "AB" and " DA"
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()), true);
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.editor()->setCaret(2, false);
    const pdf::PDFAppEditContentActionEntry* split = fixture.registry.findAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::SPLIT_TEXT));
    QVERIFY(split && split->isVisible(fixture.context) && split->isEnabled(fixture.context));
    QVERIFY(fixture.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::SPLIT_TEXT)));
    QCoreApplication::processEvents();
    const std::vector<NodeReference> texts = ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(2));
    QCOMPARE(pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), texts[0]).getText(), QStringLiteral("AB"));
    QCOMPARE(pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), texts[1]).getText(), QStringLiteral(" DA"));
}

void AppToolContentTextTest::leadingHandleKeepsTheTrailingEdge()
{
    // Item 16 (frames -text-new-box, -text-wrap): the leading width handle drags too - by dx it moves the start of the lines
    // to 20 + dx and makes the block 58 - dx wide, so the trailing edge stays at 78; one undo step
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    pdf::PDFAppEditContentTextEditItem* item = dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getTypingItem());
    QVERIFY(item);
    pdf::PDFContentTextWrapOptions wrap;
    wrap.isEnabled = true;
    QVERIFY(fixture.editor()->setWrap(wrap));
    const std::optional<QPointF> handle = item->getLeadingWidthHandle();
    QVERIFY(handle);
    QVERIFY(handle->x() < 20.0);
    const QPoint press = fixture.pixel(*handle);
    const QPoint release = press + QPoint(10, 0);
    const qreal dx = fixture.view()->mapToScene(release).x() - fixture.view()->mapToScene(press).x();
    const size_t position = fixture.context->getSession()->getUndoStack()->getPosition();
    fixture.sendMouse(QEvent::MouseButtonPress, press, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, release, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, release, Qt::LeftButton, Qt::NoButton);
    QVERIFY(ContentTextTestHelper::isNear(fixture.editor()->getWrap(fixture.text()).width, 58.0 - dx));
    const pdf::PDFContentTextModel& model = fixture.editor()->getModel();
    QVERIFY(ContentTextTestHelper::isNear(model.getMatrix().map(model.getItems()[0].textMatrix.map(QPointF(0.0, 0.0))).x(), 20.0 + dx));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), position + 1);
}

void AppToolContentTextTest::rotatedTextWidthHandle()
{
    // Item 16: a text rotated by 90 degrees (Tm 0 1 -1 0 100 20: its base line goes up from 100 20) has its trailing width
    // handle above the end of its block (y 20 + 58 + 4 px) and a drag along its base line (up) by dy makes it 58 + dy wide
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 0 1 -1 0 100 20 Tm (AB DA) Tj ET\n")));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    pdf::PDFAppEditContentTextEditItem* item = dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getTypingItem());
    QVERIFY(item);
    pdf::PDFContentTextWrapOptions wrap;
    wrap.isEnabled = true;
    QVERIFY(fixture.editor()->setWrap(wrap));
    QVERIFY(ContentTextTestHelper::isNear(fixture.editor()->getWrap(fixture.text()).width, 58.0));
    const std::optional<QPointF> handle = item->getWidthHandle();
    QVERIFY(handle);
    const qreal pixel = fixture.scene()->getPixelSize();
    QVERIFY(ContentTextTestHelper::isNear(handle->y(), 78.0 + 4.0 * pixel, 0.01));
    const QPoint press = fixture.pixel(*handle);
    const QPoint release = press + QPoint(0, -10);
    const qreal dy = fixture.view()->mapToScene(release).y() - fixture.view()->mapToScene(press).y();
    QVERIFY(dy > 0.0);
    fixture.sendMouse(QEvent::MouseButtonPress, press, Qt::LeftButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseMove, release, Qt::NoButton, Qt::LeftButton);
    fixture.sendMouse(QEvent::MouseButtonRelease, release, Qt::LeftButton, Qt::NoButton);
    QVERIFY(ContentTextTestHelper::isNear(fixture.editor()->getWrap(fixture.text()).width, 58.0 + dy, 0.01));
}

void AppToolContentTextTest::caretBlinks()
{
    // Item 18: the caret blinks by QStyleHints::cursorFlashTime only while typing (the timer of the editor); 0 = solid
    QStyleHints* hints = QGuiApplication::styleHints();
    const int flashTime = hints->cursorFlashTime();
    hints->setCursorFlashTime(1000);
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(!fixture.editor()->isCaretBlinking());
    QVERIFY(fixture.beginTyping());
    QVERIFY(fixture.editor()->isCaretBlinking());
    QVERIFY(fixture.editor()->isCaretVisible());
    QTimer* timer = fixture.editor()->findChild<QTimer*>(QStringLiteral("editContentCaretTimer"));
    QVERIFY(timer && timer->isActive());
    QCOMPARE(timer->interval(), 1000);
    fixture.editor()->endTyping();
    QVERIFY(!fixture.editor()->isCaretBlinking());
    hints->setCursorFlashTime(0);
    QVERIFY(fixture.beginTyping());
    QVERIFY(!fixture.editor()->isCaretBlinking());
    QVERIFY(fixture.editor()->isCaretVisible());
    hints->setCursorFlashTime(flashTime);
}

void AppToolContentTextTest::copyNeedsThePermission()
{
    // R11-2 (ISO 32000-2, Table 22): a document, which allows Modify (bit 4) and not the copy of its content (bit 5): Copy
    // and Cut of characters write nothing to the clipboard and Cut deletes nothing; with bit 5 the copy is there
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    for (const bool isCopyAllowed : { false, true })
    {
        const uint32_t permissions = 0xFFFFF0C0u | 0x08u | (isCopyAllowed ? 0x10u : 0x00u);
        pdf::PDFDocumentPointer document = ContentTextTestHelper::createEncryptedDocument(ContentTextTestHelper::basicContent(), permissions, folder.path());
        QVERIFY(document);
        ContentTextTestFixture fixture(document);
        QVERIFY(fixture.showPage(0));
        QVERIFY(fixture.beginTyping());
        fixture.editor()->setCaret(0, false);
        fixture.editor()->setCaret(2, true);
        QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
        QCOMPARE(fixture.editor()->copy(), isCopyAllowed);
        QCOMPARE(QGuiApplication::clipboard()->text(), isCopyAllowed ? QStringLiteral("AB") : QStringLiteral("sentinel"));
        if (!isCopyAllowed)
        {
            QVERIFY(!fixture.editor()->cut());
            QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
        }
    }
}

void AppToolContentTextTest::glyphStatusNamesTheResource()
{
    // R11-16 (frame -text-no-unicode: "Glyph 8 of Calibri (F2) has no Unicode value · ..."): the status names the font and
    // its resource - F1 of the test page, code 68
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AD) Tj ET\n"), 1, &ContentTextTestHelper::addFontWithoutUnicode));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    fixture.editor()->setCaret(1, false);
    fixture.editor()->setCaret(2, true);
    const QString status = pdf::PDFAppEditContentTextEditTool::getTypingStatusText(fixture.editor());
    QVERIFY2(status.startsWith(QStringLiteral("Glyph 68 of ")) && status.contains(QStringLiteral(" (F1) has no Unicode value · ")), qPrintable(status));
}

void AppToolContentTextTest::findMatchInSelectionCard()
{
    // R11-16 (frame -text-find-replace): while a match of Find is current in the selected text, the second line of the card
    // Selection is "Match “DA” · line 1"
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()), true);
    QVERIFY(fixture.showPage(0));
    pdf::PDFAppEditContentFindController* find = qobject_cast<pdf::PDFAppEditContentFindController*>(fixture.context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::FIND)));
    QVERIFY(find);
    find->setPanelVisible(true);
    find->setQuery(QStringLiteral("DA"));
    find->searchNow();
    find->findNext();
    QCoreApplication::processEvents();
    QCOMPARE(find->getCurrentIndex(), 0);
    fixture.context->getSelection()->setNode(fixture.text());
    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION))->createCard(fixture.context, &host);
    card->updateCard();
    pdf::PDFLabel* subtitle = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionSubtitle"));
    QVERIFY(subtitle);
    QCOMPARE(subtitle->text(), QStringLiteral("Match “DA” · line 1"));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::emptiedTextUndoGoesOnTyping()
{
    // R13-1 (zadani_gui.md 4.17: Undo inside of typing takes the typing step back and typing goes on): "AB DA" emptied by
    // typing. The commit of the pending values, which a change of the language or a switch of the tool sends, deletes
    // nothing; one Undo of the shell (PDFAppEditContentUndoTarget) gives the five characters back and typing goes on in the
    // same text; Redo holds the typing step (the text empty again, still typed in); typing goes on after the undo
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    const NodeReference text = fixture.text();
    fixture.editor()->selectAll();
    QTest::keyClick(fixture.view(), Qt::Key_Backspace);
    QCOMPARE(fixture.editor()->getModel().getGlyphCount(), size_t(0));
    pdf::PDFContentUndoStack* stack = fixture.context->getSession()->getUndoStack();
    const size_t position = stack->getPosition();

    fixture.context->commitPendingEdits();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QVERIFY(fixture.editor()->isTyping());
    QCOMPARE(fixture.editor()->getTextNode(), text);
    QCOMPARE(stack->getPosition(), position);
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject).size(), size_t(1));

    pdf::PDFAppEditContentUndoTarget target(fixture.context, nullptr);
    QVERIFY(target.canUndo());
    target.undo();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    QVERIFY(fixture.editor()->isTyping());
    QCOMPARE(fixture.editor()->getTextNode(), text);
    QCOMPARE(stack->getPosition(), position - 1);
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT_EDIT));

    QVERIFY(target.canRedo());
    target.redo();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QCOMPARE(fixture.editor()->getModel().getGlyphCount(), size_t(0));
    QVERIFY(fixture.editor()->isTyping());
    QCOMPARE(stack->getPosition(), position);

    target.undo();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QTest::keyClicks(fixture.view(), QStringLiteral("D"));
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DAD"));
}

void AppToolContentTextTest::removedTextBroughtBackIsKept()
{
    // R13-1: the typed (empty) text removed by a command and brought back by an undo in the same turn of the event loop -
    // typing stops at the removal at once, the queued end of typing leaves the tool (Select) and deletes nothing: the text
    // is there and the delete stays the step of Redo
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    const NodeReference text = fixture.text();
    fixture.editor()->selectAll();
    QTest::keyClick(fixture.view(), Qt::Key_Backspace);
    QCOMPARE(fixture.editor()->getModel().getGlyphCount(), size_t(0));

    pdf::PDFContentEditSession* session = fixture.context->getSession();
    QVERIFY(fixture.context->execute(pdf::PDFContentCommandFactory::createDelete({ text })));
    QVERIFY(!fixture.editor()->isTyping());
    QVERIFY(session->undo().has_value());
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject), std::vector<NodeReference>{ text });
    QVERIFY(session->getUndoStack()->canRedo());
    QVERIFY(!fixture.editor()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
}

void AppToolContentTextTest::pasteOfObjectsLeavesTyping()
{
    // R13-2, R10-10 (zadani_gui.md 4.17: Ctrl+V pastes a text or the own format; 4.16: typing ends into Select): the
    // clipboard holds a copied path (the own format, no text) - Ctrl+V while typing ends typing, the tool is Select, the
    // path is pasted as one step "Paste 1 Object(s)" (the text unchanged), and a click on the canvas selects the text
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()), true);
    QVERIFY(fixture.showPage(0));
    const NodeReference text = fixture.text();
    fixture.context->getSelection()->setNode(fixture.square());
    QVERIFY(fixture.context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::COPY)));
    QCoreApplication::processEvents();
    const pdf::PDFAppEditContentClipboardState* state = qobject_cast<pdf::PDFAppEditContentClipboardState*>(fixture.context->getService(QString::fromLatin1(pdf::PDFAppEditContentServiceIds::CLIPBOARD)));
    QVERIFY(state);
    QTRY_VERIFY(state->hasOwnFormat());

    QVERIFY(fixture.beginTyping());
    pdf::PDFContentUndoStack* stack = fixture.context->getSession()->getUndoStack();
    const size_t position = stack->getPosition();
    QTest::keyClick(fixture.view(), Qt::Key_V, Qt::ControlModifier);
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
    QVERIFY(!fixture.editor()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
    QCOMPARE(stack->getPosition(), position + 1);
    QCOMPARE(stack->getUndoText(), QStringLiteral("Paste 1 Object(s)"));
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    QCOMPARE(ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::Path).size(), size_t(2));

    fixture.click(QPointF(30.0, 105.0));
    QCOMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ text });
}

void AppToolContentTextTest::refusedClipboardFormatSaysWhy()
{
    // R10-10: the own format, which its reader refuses (a record longer than the data), pastes nothing - not even the plain
    // text beside it - and the notice gives the reason of the reader and what to do
    QByteArray bytes = QByteArrayLiteral("PDF4QTCB");
    bytes += QByteArray("\x00\x00\x00\x01", 4);         // version 1
    bytes += QByteArray("\x00\x00\x00\x01", 4);         // one record
    bytes += QByteArrayLiteral("TEXT");
    bytes += QByteArray("\x00\x00\x00\x00\x00\x00\x03\xE8", 8);   // its length 1000, two bytes follow
    bytes += QByteArrayLiteral("ab");
    QString reason;
    QVERIFY(!pdf::PDFAppEditContentClipboard::readData(bytes, &reason));
    QVERIFY(!reason.isEmpty());

    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QMimeData* mimeData = new QMimeData();
    mimeData->setData(QString::fromLatin1(pdf::PDFAppEditContentClipboard::MIME_TYPE), bytes);
    mimeData->setText(QStringLiteral("ZZ"));
    QGuiApplication::clipboard()->setMimeData(mimeData);
    QCoreApplication::processEvents();

    QVERIFY(fixture.beginTyping());
    QSignalSpy notices(fixture.context.data(), &Context::noticeRequested);
    QVERIFY(!fixture.editor()->paste());
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.at(0).at(0).value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.title, QStringLiteral("The clipboard cannot be pasted"));
    QCOMPARE(notice.text, reason + QStringLiteral(" Copy the content again."));
    QGuiApplication::clipboard()->clear();
}

void AppToolContentTextTest::caretBlinkPaintsOnlyTheCaret()
{
    // R13-3 (zadani_overeni.md 6.2: nothing proportional to the input per event): a text of 20 000 glyphs (one line, 14 pt
    // per A at 20 pt, about one pixel per point) - a blink of the caret repaints the rectangle of the caret: the paint draws
    // at most the two glyphs next to the caret, not the 20 000 of the text nor the 50 or more of the visible part
    QStyleHints* hints = QGuiApplication::styleHints();
    const int flashTime = hints->cursorFlashTime();
    hints->setCursorFlashTime(200);
    const QByteArray glyphs(20000, 'A');
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (") + glyphs + QByteArrayLiteral(") Tj ET\n"), 1));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    // The caret after the fifth A (x = 20 + 5 x 14 = 90, inside of the shown part of the page)
    fixture.editor()->setCaret(5, false);
    pdf::PDFAppEditContentTextEditItem* item = dynamic_cast<pdf::PDFAppEditContentTextEditItem*>(fixture.scene()->getTypingItem());
    QVERIFY(item);
    QTRY_VERIFY(item->getPaintCount() > 0);
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }

    // A full repaint of the visible part draws many glyphs (the counter counts them)
    const int fullFills = item->getGlyphFillCount();
    item->update();
    QTRY_VERIFY(item->getGlyphFillCount() > fullFills + 20);

    QTimer* timer = fixture.editor()->findChild<QTimer*>(QStringLiteral("editContentCaretTimer"));
    QVERIFY(timer && timer->isActive());
    QSignalSpy blinks(timer, &QTimer::timeout);
    QVERIFY(blinks.wait(ContentTextTestHelper::timeout(5000)));
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
    const int paints = item->getPaintCount();
    const int fills = item->getGlyphFillCount();
    QVERIFY(blinks.wait(ContentTextTestHelper::timeout(5000)));
    QTRY_VERIFY(item->getPaintCount() > paints);
    const int paintDelta = item->getPaintCount() - paints;
    const int fillDelta = item->getGlyphFillCount() - fills;
    QVERIFY2(fillDelta <= 2 * paintDelta, qPrintable(QStringLiteral("%1 glyphs in %2 paints").arg(fillDelta).arg(paintDelta)));
    hints->setCursorFlashTime(flashTime);
}

void AppToolContentTextTest::typingAtTheStartOfALine()
{
    // FX10 item D (zadani_gui.md 4.17): a caret drawn at the start of a line types into that line. "X", Enter, Enter, "Y"
    // at the end of "AB DA" gives the lines AB DAX / (empty) / Y and the caret stands after Y; Enter at the start of the
    // second line of AB / DA (T*) makes the empty line in front of it, so a typed X goes in front of D: AB / (empty) / XDA
    auto lines = [](const pdf::PDFContentTextModel& model)
    {
        std::vector<QString> result;
        for (const pdf::PDFContentTextLine& line : model.getLines())
        {
            result.push_back(model.getText(line.firstItem, line.itemCount).trimmed());
        }
        return result;
    };

    {
        ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
        QVERIFY(fixture.showPage(0));
        QVERIFY(fixture.beginTyping());
        QTest::keyClicks(fixture.view(), QStringLiteral("X"));
        QTest::keyClick(fixture.view(), Qt::Key_Return);
        QTest::keyClick(fixture.view(), Qt::Key_Return);
        QTest::keyClicks(fixture.view(), QStringLiteral("Y"));
        const pdf::PDFContentTextModel& model = fixture.editor()->getModel();
        QCOMPARE(lines(model), std::vector<QString>({ QStringLiteral("AB DAX"), QString(), QStringLiteral("Y") }));
        const size_t caret = fixture.editor()->getCaret();
        QVERIFY(caret > 0);
        QCOMPARE(model.getItems()[caret - 1].text, QStringLiteral("Y"));
    }

    {
        ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 24 TL 20 100 Td (AB) Tj T* (DA) Tj ET\n")));
        QVERIFY(fixture.showPage(0));
        QVERIFY(fixture.beginTyping());
        QCOMPARE(lines(fixture.editor()->getModel()), std::vector<QString>({ QStringLiteral("AB"), QStringLiteral("DA") }));
        fixture.editor()->setCaret(2, false, true);
        QVERIFY(fixture.editor()->isCaretAtLineStart());
        QTest::keyClick(fixture.view(), Qt::Key_Return);
        QTest::keyClicks(fixture.view(), QStringLiteral("X"));
        QCOMPARE(lines(fixture.editor()->getModel()), std::vector<QString>({ QStringLiteral("AB"), QString(), QStringLiteral("XDA") }));
    }
}

void AppToolContentTextTest::glyphCardNoteOfTheFont()
{
    // FX10, owner 2026-11-29: the note of the card Glyph says that the value is written into the map of the font for every
    // text in that font in the document
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::GLYPH))->createCard(fixture.context, &host);
    pdf::PDFLabel* note = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentGlyphNote"));
    QVERIFY(note);
    QCOMPARE(note->text(), QStringLiteral("Optional. A value typed here is written into the font map (ToUnicode) for every text in this font in the document, so that search and copy find the glyph."));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::encodingNoticesOfTheFrames()
{
    // R13-9: the one function of the two notices, which typing and Find's Replace show - the texts of the frames
    // -text-fallback (“€”, Calibri) and -text-missing-glyph (“→”, Calibri) word by word; another encoding has none
    const pdf::PDFAppEditContentNoticeRequest fallback = Editor::createEncodingNotice(pdf::PDFContentTextEncoding::Fallback, char32_t(0x20AC), QStringLiteral("Calibri"));
    QCOMPARE(fallback.id, QString::fromLatin1(Editor::NOTICE_FALLBACK_FONT));
    QCOMPARE(fallback.kind, pdf::PDFAppEditContentNoticeRequest::Kind::Event);
    QCOMPARE(fallback.severity, pdf::PDFAppEditContentNoticeRequest::Severity::Warning);
    QCOMPARE(fallback.title, QStringLiteral("Fallback font used"));
    QCOMPARE(fallback.text, QStringLiteral("The character “€” is not in the embedded subset of Calibri. It is written with a fallback font made from the system font Calibri, so the line stays readable and searchable."));

    const pdf::PDFAppEditContentNoticeRequest missing = Editor::createEncodingNotice(pdf::PDFContentTextEncoding::WithoutFont, char32_t(0x2192), QStringLiteral("Calibri"));
    QCOMPARE(missing.id, QString::fromLatin1(Editor::NOTICE_NO_FONT));
    QCOMPARE(missing.severity, pdf::PDFAppEditContentNoticeRequest::Severity::Error);
    QCOMPARE(missing.title, QStringLiteral("No font has the character “→”"));
    QCOMPARE(missing.text, QStringLiteral("Neither the embedded font Calibri nor a font of this computer contains it, so a fallback font cannot be made. The character is shown as an empty box and cannot be written: select it and choose another font in the Text card, or delete it; otherwise Apply Changes reports it as an error."));

    QVERIFY(Editor::createEncodingNotice(pdf::PDFContentTextEncoding::Font, char32_t(0x41), QStringLiteral("Calibri")).id.isEmpty());
}

void AppToolContentTextTest::charactersCountedAsTheFrames()
{
    // R13-6 (frames -text-caret, -text-selection: spaces included): the gap of "AB" -300 "DA" (TJ, ISO 32000-2 9.4.3:
    // 300 / 1000 x 20 = 6 units, more than a quarter of the size 20) reads as a space and is a spacer, not a glyph - the
    // whole text is 5 characters for the card Selection, the status bar and the announcement, the caret at the end is
    // character 5 of 5
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(QByteArrayLiteral("BT /F1 20 Tf 20 100 Td [(AB) -300 (DA)] TJ ET\n")), true);
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    const pdf::PDFContentTextModel& model = fixture.editor()->getModel();
    QCOMPARE(model.getItemCount(), size_t(5));
    QVERIFY(!model.getItems()[2].isGlyph());
    QCOMPARE(model.getText(), QStringLiteral("AB DA"));

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION))->createCard(fixture.context, &host);
    card->updateCard();
    pdf::PDFLabel* title = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionTitle"));
    pdf::PDFLabel* subtitle = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionSubtitle"));
    QVERIFY(title && subtitle);
    QVERIFY2(subtitle->text().startsWith(QStringLiteral("Line 1 of 1 · character 5 of 5")), qPrintable(subtitle->text()));

    fixture.editor()->selectAll();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QCOMPARE(title->text(), QStringLiteral("5 character(s) selected"));
    QVERIFY2(fixture.controller()->getStatusText().startsWith(QStringLiteral("5 character(s) selected · ")), qPrintable(fixture.controller()->getStatusText()));
    QCOMPARE(fixture.view()->getAnnouncementText(), QStringLiteral("5 character(s) selected"));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::newBlockCardWhileTyping()
{
    // R13-7 (frame -text-new-box, typing in the new block): the card Selection shows "New text block", the lines and the
    // characters ("1 line(s) · 2 character(s)" after "ab"), the path Page 1 › Text (no line) and the note of a new block.
    // A new text needs a font of the system (QE.1): the row runs as a child with the fonts of Windows.
    QString childError;
    if (ContentTextTestHelper::runInChildWithFonts(QStringLiteral("newBlockCardWhileTyping"), &childError))
    {
        QVERIFY2(childError.isEmpty(), qPrintable(childError));
        return;
    }
    if (!pdftest::ContentTestFonts::hasFontWithFile())
    {
        QSKIP("The platform has no font of the system: no new text can be made.");
    }

    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()), true);
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    QVERIFY(fixture.editor()->startNewText(QPointF(50.0, 40.0), 120.0));
    QTest::keyClicks(fixture.view(), QStringLiteral("ab"));
    QVERIFY(fixture.editor()->isTyping());
    QCOMPARE(fixture.editor()->getTextNode(), fixture.editor()->getLastNewText());
    // The selection is the typed text again from the event loop (a command selects the shows it changed)
    QTRY_COMPARE(fixture.context->getSelection()->getNodes(), std::vector<NodeReference>{ fixture.editor()->getTextNode() });

    QWidget host;
    pdf::PDFAppEditContentCard* card = fixture.registry.findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::SELECTION))->createCard(fixture.context, &host);
    card->updateCard();
    pdf::PDFLabel* title = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionTitle"));
    pdf::PDFLabel* subtitle = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionSubtitle"));
    pdf::PDFPathBar* path = card->findChild<pdf::PDFPathBar*>(QStringLiteral("editContentSelectionPath"));
    pdf::PDFLabel* note = card->findChild<pdf::PDFLabel*>(QStringLiteral("editContentSelectionNote"));
    QVERIFY(title && subtitle && path && note);
    QCOMPARE(title->text(), QStringLiteral("New text block"));
    QCOMPARE(subtitle->text(), QStringLiteral("1 line(s) · 2 character(s)"));
    QCOMPARE(path->getSegments(), QStringList({ QStringLiteral("Page 1"), QStringLiteral("Text") }));
    QVERIFY(!note->isHidden());
    QCOMPARE(note->text(), QStringLiteral("A block drawn by dragging wraps its lines; a text started by a click grows on one line."));
    pdf::PDFDeferredDeletion::retire(card);
}

void AppToolContentTextTest::splitTextInTheTypingMenu()
{
    // FX12 A.11 (owner 2026-11-29): the menu of typing has Split Text of the object menu as its fifth row - enabled by the
    // rule of the object menu (the caret inside of the text), the row ends typing and splits "AB DA" at the caret 2 into
    // "AB" and " DA" in one undo step; at the start of the text the row is disabled
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    QVERIFY(fixture.beginTyping());
    QWidget* viewport = fixture.view()->viewport();
    const QPoint inside = fixture.pixel(QPointF(30.0, 105.0));

    fixture.editor()->setCaret(0, false);
    {
        QContextMenuEvent menuEvent(QContextMenuEvent::Keyboard, inside, viewport->mapToGlobal(inside));
        QApplication::sendEvent(viewport, &menuEvent);
    }
    QMenu* menu = fixture.editor()->getMenu();
    QVERIFY(menu);
    QCOMPARE(menu->actions().last()->text(), QStringLiteral("Split Text at the Caret"));
    QVERIFY(!menu->actions().last()->isEnabled());
    menu->close();
    QCoreApplication::processEvents();

    fixture.editor()->setCaret(2, false);
    {
        QContextMenuEvent menuEvent(QContextMenuEvent::Keyboard, inside, viewport->mapToGlobal(inside));
        QApplication::sendEvent(viewport, &menuEvent);
    }
    menu = fixture.editor()->getMenu();
    QVERIFY(menu);
    QAction* split = menu->actions().last();
    QVERIFY(split->isEnabled());
    const size_t position = fixture.context->getSession()->getUndoStack()->getPosition();
    split->trigger();
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
    QVERIFY(!fixture.editor()->isTyping());
    QCOMPARE(fixture.controller()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SELECT));
    const std::vector<NodeReference> texts = ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::TextObject);
    QCOMPARE(texts.size(), size_t(2));
    QCOMPARE(pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), texts[0]).getText(), QStringLiteral("AB"));
    QCOMPARE(pdf::PDFContentTextCommands::getModel(fixture.context->getSession(), texts[1]).getText(), QStringLiteral(" DA"));
    QCOMPARE(fixture.context->getSession()->getUndoStack()->getPosition(), position + 1);
    QVERIFY(!fixture.context->getSelection()->isEmpty());
}

void AppToolContentTextTest::beginTypingSurvivesTheEndOfThePendingText()
{
    // R13-11 (CLAUDE.md: after foreign code survive the end of this): the end of a pending new text emits stateChanged and
    // changes the cards; a slot of it, which retires the editor, stops the beginning of typing there - nothing is typed
    ContentTextTestFixture fixture(ContentTextTestHelper::createDocument(ContentTextTestHelper::basicContent()));
    QVERIFY(fixture.showPage(0));
    Editor* editor = fixture.editor();
    QVERIFY(fixture.controller()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT)));
    QVERIFY(editor->startNewText(QPointF(50.0, 40.0), std::nullopt));
    QVERIFY(editor->isNewTextPending());
    // The text is the selection already (its check of the pending text runs from the event loop, which does not turn here)
    fixture.context->getSelection()->setNode(fixture.text());
    QVERIFY(editor->isNewTextPending());
    QObject receiver;
    QObject::connect(editor, &Editor::stateChanged, &receiver, [editor]() { pdf::PDFDeferredDeletion::retire(editor); });
    QVERIFY(!editor->beginTyping(fixture.text()));
    QVERIFY(!fixture.scene()->isTyping());
}

void AppToolContentTextTest::typingInsideFormLevel()
{
    // R24-10 (P43 opened the typing inside a level; no font of the system is needed for an EXISTING text): the use of
    // /Fm entered (contract 12: the edited container is the form), typing into its "AB DA" at the caret 2 inserts A -
    // ONE change of the form, written in the space of the form: the glyph behind the insertion moves by the advance of
    // A (0.7 x 20 = 14) from 47 to 61 of the FORM (on the page, under the /Matrix, it is at 91), the page content stays
    // "/Fm Do"; Undo restores "AB DA" with the space at 47 and typing goes on
    ContentTextTestFixture fixture(ContentTextTestHelper::createFormTextDocument(), false, &pdf::PDFAppEditContentIsolation::registerParts);
    QVERIFY(fixture.showPage(0));
    const std::vector<NodeReference> uses = ContentTextTestHelper::findNodes(fixture.context, pdf::PDFContentNodeKind::FormUse);
    QCOMPARE(uses.size(), size_t(1));
    const pdf::PDFContentContainerKey pageKey = fixture.context->getPageKey();
    const QByteArray pageContent = pdftest::ContentTestDocuments::tokens(pdf::PDFContentStreamWriter::write(*fixture.context->getContainer()).content);
    fixture.context->requestIsolation(uses.front());
    QVERIFY(QTest::qWaitFor([&fixture]() { return fixture.context->getIsolationPath().size() == 1; }, ContentTextTestHelper::timeout(15000)));
    QCOMPARE(fixture.context->getContainerKey().kind, pdf::PDFContentContainerKey::Kind::Form);
    QCoreApplication::processEvents();

    QVERIFY(fixture.beginTyping());
    QCOMPARE(fixture.text().container, fixture.context->getContainerKey());
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    pdf::PDFContentTextModel model = fixture.editor()->getModel();
    QVERIFY(ContentTextTestHelper::isNear(model.getMatrix().map(model.getItems()[2].textMatrix.map(QPointF(0.0, 0.0))).x(), 47.0));
    fixture.editor()->setCaret(2, false);
    pdf::PDFContentUndoStack* undoStack = fixture.context->getSession()->getUndoStack();
    QVERIFY(undoStack->isClean());

    QTest::keyClicks(fixture.view(), QStringLiteral("A"));
    QCOMPARE(fixture.modelText(), QStringLiteral("ABA DA"));
    QCOMPARE(undoStack->getCount(), size_t(1));
    model = fixture.editor()->getModel();
    QVERIFY(ContentTextTestHelper::isNear(model.getMatrix().map(model.getItems()[3].textMatrix.map(QPointF(0.0, 0.0))).x(), 61.0));
    QCOMPARE(pdftest::ContentTestDocuments::tokens(pdf::PDFContentStreamWriter::write(*fixture.context->getSession()->getContainer(pageKey)).content), pageContent);

    QVERIFY(fixture.context->getSession()->undo().has_value());
    QCOMPARE(fixture.modelText(), QStringLiteral("AB DA"));
    model = fixture.editor()->getModel();
    QVERIFY(ContentTextTestHelper::isNear(model.getMatrix().map(model.getItems()[2].textMatrix.map(QPointF(0.0, 0.0))).x(), 47.0));
    QVERIFY(fixture.editor()->isTyping());
}

QTEST_MAIN(AppToolContentTextTest)

#include "tst_apptoolcontenttexttest.moc"
