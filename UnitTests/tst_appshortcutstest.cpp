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

// The dialog Keyboard shortcuts (Ctrl+/, the button with the keyboard) and the list it shows: the shortcuts of a
// document and of a tool with the keys of the user, the gray rows with their reasons, the keys taken by a tool, the
// search by whole keys, and that the keys really do what the list says - every key of a tool is sent to the real tool.
// The expected lists are those of the design (the frames shortcuts-dialog-*) and of the manual, never of a run.

#include "apptoolowntabfixture.h"
#include "apptoolshellfixture.h"
#include "contenttestdocuments.h"
#include "toolkeystester.h"

#include "pdfannotation.h"
#include "pdfappannotationcontroller.h"
#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfappdocumentview.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_nodes.h"
#include "pdfappeditcontentview.h"
#include "pdfappfiledrop.h"
#include "pdfapphomewidgets.h"
#include "pdfappmainwindow.h"
#include "pdfapppagenotfound.h"
#include "pdfappsearchengine.h"
#include "pdfappshortcutlist.h"
#include "pdfappshortcutsdialog.h"
#include "pdfappundostack.h"
#include "pdfappworkspace.h"
#include "pdfapptoolbeforeafteroverlay.h"
#include "pdfapptoolgui_compress.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptoolkeys.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltab.h"
#include "pdfapptooltoolbar.h"
#include "pdfcomponentbuttons.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentnode.h"
#include "pdfcontentundostack.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolshell.h"
#include "pdfshortcutrepository.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QImage>
#include <QLocale>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QToolButton>
#include <QTranslator>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

using C = pdf::PDFAppCommands;
using pdftest::AppDocumentFixture;
using pdftest::AppDocumentSamples;
using pdftest::AppToolShellFixture;

/// Helpers of the tests of the shortcuts
class ShortcutsTestHelper
{
public:
    ShortcutsTestHelper() = delete;

    using Dialog = pdf::PDFAppShortcutsDialog;
    using List = pdf::PDFAppShortcutList;
    using Item = pdf::PDFAppShortcutItem;
    using Group = pdf::PDFAppShortcutGroup;
    using Context = pdf::PDFAppEditContentContext;
    using Kind = pdf::PDFContentNodeKind;

    static constexpr const char* COMPRESS = "optimize.compress";
    static constexpr const char* EDIT_CONTENT = "edit.content";

    static int timeout(int milliseconds) { return milliseconds * AppDocumentFixture::getTimeoutFactor(); }

    static pdf::PDFAppDocumentTab* openReady(AppDocumentFixture& fixture, const QString& path)
    {
        QPointer<pdf::PDFAppDocumentTab> tab = fixture.open(path);
        if (!tab || !AppToolShellFixture::waitFor([&tab]() { return !tab || (tab->getDocument() && tab->getDocument()->isReady()); }))
        {
            return nullptr;
        }
        AppDocumentFixture::settle();
        return tab.data();
    }

    /// "Save | Ctrl+S" of every row of the group
    static QStringList getRows(const Group& group)
    {
        QStringList rows;
        for (const Item& item : group.items)
        {
            rows << item.title + QStringLiteral(" | ") + pdf::PDFAppShortcutKeys::getText(item.keys);
        }
        return rows;
    }

    static const Group* findGroup(const std::vector<Group>& groups, const QString& title)
    {
        for (const Group& group : groups)
        {
            if (group.title == title)
            {
                return &group;
            }
        }
        return nullptr;
    }

    static QStringList getTitles(const std::vector<Group>& groups)
    {
        QStringList titles;
        for (const Group& group : groups)
        {
            titles << group.title;
        }
        return titles;
    }

    /// The rows of the group with the title, a message in place of a missing group
    static QStringList getRows(const std::vector<Group>& groups, const QString& title)
    {
        const Group* group = findGroup(groups, title);
        return group ? getRows(*group) : QStringList(QStringLiteral("no group ") + title);
    }

    /// The row of the command among the general shortcuts, nullptr = it is not listed
    static const Item* findCommand(const List& list, const QString& commandId)
    {
        for (const Group& group : list.groups)
        {
            for (const Item& item : group.items)
            {
                if (item.commandId == commandId)
                {
                    return &item;
                }
            }
        }
        return nullptr;
    }

    /// The reason of the gray row, "available" of a working one, "not listed" without a row
    static QString getReason(const List& list, const QString& commandId)
    {
        const Item* item = findCommand(list, commandId);
        return !item ? QStringLiteral("not listed") : (item->isAvailable ? QStringLiteral("available") : item->reason);
    }

    static QString getKeys(const List& list, const QString& commandId)
    {
        const Item* item = findCommand(list, commandId);
        return item ? pdf::PDFAppShortcutKeys::getText(item->keys) : QStringLiteral("not listed");
    }

    /// The gray rows of the tool: title -> reason
    static std::map<QString, QString> getGrayToolRows(const List& list)
    {
        std::map<QString, QString> rows;
        for (const Group& group : list.toolGroups)
        {
            for (const Item& item : group.items)
            {
                if (!item.isAvailable)
                {
                    rows[item.title] = item.reason;
                }
            }
        }
        return rows;
    }

    /// Stores the shortcut as Settings does and waits until every reader knows it
    static bool setShortcut(AppDocumentFixture& fixture, const QString& commandId, const QString& keys)
    {
        const bool isStored = !fixture.context->getShortcuts().setShortcut(commandId, keys).isError();
        AppDocumentFixture::settle();
        return isStored;
    }

    /// The reference of the annotation of the page with the subject (AppDocumentSamples::annotations)
    static pdf::PDFObjectReference findAnnotation(const pdf::PDFAppDocumentTab* tab, int pageIndex, const QString& subject)
    {
        const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
        pdf::PDFDocumentDataLoaderDecorator loader(document.data());
        for (const pdf::PDFObjectReference& reference : document->getCatalog()->getPage(pageIndex)->getAnnotations())
        {
            const pdf::PDFObject& object = document->getObjectByReference(reference);
            if (object.isDictionary() && loader.readTextStringFromDictionary(object.getDictionary(), "Subj", QString()) == subject)
            {
                return reference;
            }
        }
        return pdf::PDFObjectReference();
    }

    /// The widget gets the keyboard in the active window (the offscreen platform does not activate the window below a
    /// closed dialog, a window system does)
    static bool focus(AppDocumentFixture& fixture, QWidget* widget)
    {
        return AppToolShellFixture::waitFor([&fixture, widget]()
        {
            fixture.window->activateWindow();
            widget->setFocus(Qt::OtherFocusReason);
            return QApplication::focusWidget() == widget;
        });
    }

    static void press(QWidget* widget, const QKeySequence& sequence)
    {
        QTest::keyClick(widget, sequence[0].key(), sequence[0].keyboardModifiers());
        AppDocumentFixture::settle();
    }

    static Dialog* findDialog(const pdf::PDFAppMainWindow* window)
    {
        return window ? window->findChild<Dialog*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
    }

    /// Opens the dialog of the tab and lets it lay out
    static Dialog* openDialog(pdf::PDFAppTab* tab)
    {
        QPointer<Dialog> dialog = Dialog::open(tab);
        AppDocumentFixture::settle();
        return dialog.data();
    }

    /// The titles of the shown rows
    static QStringList getShownTitles(const Dialog* dialog)
    {
        QStringList titles;
        for (const pdf::PDFAppShortcutRow* row : dialog->getListView()->getRows())
        {
            titles << row->getItem().title;
        }
        return titles;
    }

    /// One page of 200 x 200 with an image the tool Compress makes smaller
    static QString writePhoto(const QString& filePath)
    {
        QPdfWriter writer(filePath);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setResolution(72);
        QPainter painter(&writer);
        QRandomGenerator generator(11);
        QImage image(900, 900, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
        {
            QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
            {
                line[x] = qRgb(120 + generator.bounded(40), 80 + generator.bounded(40), 40 + generator.bounded(40));
            }
        }
        painter.drawImage(QRectF(50, 50, 200, 200), image);
        return filePath;
    }

    /// Opens Compress and waits for its measured result
    static pdf::PDFDocumentToolShell* openCompress(AppToolShellFixture& fixture, pdf::PDFAppDocumentTab* tab)
    {
        QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, QString::fromLatin1(COMPRESS));
        QPointer<pdf::PDFAppToolGUICompress> gui = shell ? qobject_cast<pdf::PDFAppToolGUICompress*>(shell->getGUI()) : nullptr;
        const bool isMeasured = gui && AppToolShellFixture::waitFor([&gui]() { return !gui || gui->getMeasureState() != pdf::PDFAppToolGUICompress::MeasureState::Measuring; }, 60000);
        AppDocumentFixture::settle();
        return isMeasured ? shell.data() : nullptr;
    }

    /// Opens Edit Content over a page with three rectangles 40 x 40 at x = 20, 80 and 140 (y = 80)
    static Context* openEditContent(AppToolShellFixture& fixture, pdf::PDFAppDocumentTab** openedTab = nullptr, pdf::PDFDocumentToolShell** openedShell = nullptr)
    {
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("rectangles.pdf"));
        pdf::PDFDocument document = pdftest::ContentTestDocuments::createDocument(QByteArrayLiteral("1 0 0 rg 20 80 40 40 re f\n0 1 0 rg 80 80 40 40 re f\n0 0 1 rg 140 80 40 40 re f\n"),
                                                                                  pdftest::ContentTestDocuments::createNoResources);
        if (!AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        pdf::PDFAppDocumentTab* tab = openReady(fixture, path);
        pdf::PDFDocumentToolShell* shell = tab ? fixture.openTool(tab, QString::fromLatin1(EDIT_CONTENT)) : nullptr;
        pdf::PDFAppToolGUIContent* gui = shell ? qobject_cast<pdf::PDFAppToolGUIContent*>(shell->getGUI()) : nullptr;
        QPointer<Context> context = gui ? gui->getEditContext() : nullptr;
        if (!context || !AppToolShellFixture::waitFor([&context]() { return !context || context->getContainer(); }))
        {
            return nullptr;
        }
        AppDocumentFixture::settle();
        if (openedTab)
        {
            *openedTab = tab;
        }
        if (openedShell)
        {
            *openedShell = shell;
        }
        return context.data();
    }

    /// The nodes of the kind in the order of the painting
    static std::vector<pdf::PDFContentNodeReference> findNodes(const Context* context, Kind kind)
    {
        return pdftest::ContentTestDocuments::findNodeReferences(context->getContainer(), kind);
    }

    /// The left edge of the box of the node on the page, rounded
    static QPointF getPosition(const Context* context, const pdf::PDFContentNodeReference& node)
    {
        const QRectF box = pdf::PDFAppEditContentGeometryHelper::getPageBoundingBox(context, node);
        return QPointF(qRound(box.left()), qRound(box.top()));
    }

    /// The left edges of the rectangles in the order of the painting
    static QList<int> getPaintOrder(const Context* context)
    {
        QList<int> order;
        for (const pdf::PDFContentNodeReference& node : findNodes(context, Kind::Path))
        {
            order << qRound(getPosition(context, node).x());
        }
        return order;
    }

    /// Two rows with one key in the same place: "Ctrl+S: Save, Highlight"; empty = every key has one action. The parts
    /// of a tool, which have their keys only with their own focus, and the Outline panel are places of their own.
    static QStringList findDuplicates(const List& list, const std::vector<pdf::PDFAppToolKeyGroup>& keyGroups)
    {
        std::set<QString> partGroups;
        for (const pdf::PDFAppToolKeyGroup& keyGroup : keyGroups)
        {
            if (keyGroup.place == pdf::PDFAppToolKeyGroup::Place::Part)
            {
                partGroups.insert(keyGroup.title);
            }
        }

        std::map<QString, std::map<QString, QString>> places;
        QStringList duplicates;
        const auto addGroups = [&](const std::vector<Group>& groups, bool isTool)
        {
            for (const Group& group : groups)
            {
                const bool isPlace = isTool ? partGroups.count(group.title) > 0 : group.title == QStringLiteral("Outline");
                std::map<QString, QString>& keys = places[isPlace ? group.title : QString()];
                for (const Item& item : group.items)
                {
                    for (const QKeySequence& sequence : item.sequences)
                    {
                        const auto [it, isNew] = keys.try_emplace(sequence.toString(QKeySequence::PortableText), item.title);
                        if (!isNew)
                        {
                            duplicates << it->first + QStringLiteral(": ") + it->second + QStringLiteral(", ") + item.title;
                        }
                    }
                }
            }
        };
        addGroups(list.toolGroups, true);
        addGroups(list.groups, false);
        return duplicates;
    }
};

/// Cuts the actions of the commands off from what they do and writes down, which ones a key has triggered
class ShortcutActionRecorder : public QObject
{
    Q_OBJECT

public:
    explicit ShortcutActionRecorder(pdf::PDFAppMainWindow* window, pdf::PDFAppDocumentView* view, const pdf::PDFAppCommandRegistry* registry)
    {
        for (const pdf::PDFAppCommand* command : registry->getCommands())
        {
            const QString id = command->id;
            for (QAction* action : { window->getCommandAction(id), view->getCanvasAction(id) })
            {
                if (action)
                {
                    QObject::disconnect(action, &QAction::triggered, nullptr, nullptr);
                    connect(action, &QAction::triggered, this, [this, id]() { m_triggered << id; });
                }
            }
        }
    }

    /// The commands triggered since the last call
    QStringList take() { return std::exchange(m_triggered, QStringList()); }

private:
    QStringList m_triggered;
};

/// A translator with a text for every source text of the application
class ShortcutsTestTranslator : public QTranslator
{
    Q_OBJECT

public:
    using QTranslator::QTranslator;

    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        return sourceText && context && QByteArray(context).startsWith("pdf::") ? QStringLiteral("\u00A7") + QString::fromUtf8(sourceText) : QString();
    }
};

class AppShortcutsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();

    void documentList();
    void userShortcuts();
    void unavailableRows();
    void documentKeysRunListedActions();
    void selectedAnnotationKeys();
    void userKeysWithSelectedAnnotation();
    void activeToolKeys();
    void coveredViewCommandsStop();
    void takenKeysAreNotOffered();
    void searchByWholeKeys_data();
    void searchByWholeKeys();
    void capsAndTexts();

    void dialogOfDocument();
    void dialogFollowsChanges();
    void dialogSearch();
    void dialogKeyboard();
    void dialogChangeShortcuts();
    void dialogSizes();
    void dialogRightToLeft();
    void dialogClosesWithItsTab_data();
    void dialogClosesWithItsTab();

    void buttonOfDocumentToolbar();
    void buttonOfToolToolbar();

    void compressList();
    void compressKeys();
    void editContentList();
    void editContentReasons();
    void editContentKeys();
    void editContentKeysOfTools();
    void editContentCollisions();
    void hiddenCanvasCommandsStop();
    void everyToolOfCatalog_data();
    void everyToolOfCatalog();
    void pictures();
};

void AppShortcutsTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    qRegisterMetaType<pdf::PDFContentNodeReference>();
}

void AppShortcutsTest::init()
{
    // Paste depends on the clipboard
    QApplication::clipboard()->clear();
}

void AppShortcutsTest::documentList()
{
    // The frame shortcuts-dialog-document with the default keys: 66 shortcuts (the frame has Quit removed), and the
    // tables of the manual (keyboard-shortcuts.md)
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);

    const H::List list = H::List::create(tab);
    QCOMPARE(list.title, QStringLiteral("Document"));
    QVERIFY(!list.isTool);
    QVERIFY(list.toolGroups.empty());
    QCOMPARE(H::getTitles(list.groups), QStringList({ "Document", "View", "Page", "Annotations", "Window and navigation", "Outline" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("Document")),
             QStringList({ "Save | Ctrl+S", QStringLiteral("Save as\u2026 | Ctrl+Shift+S"), QStringLiteral("Print\u2026 | Ctrl+P"), "Document properties | Ctrl+D", "Undo | Ctrl+Z", "Redo | Ctrl+Y",
                           "Find in document | Ctrl+F", "Find next | F3", "Find previous | Shift+F3", QStringLiteral("Go to page\u2026 | Ctrl+G"), "Hand | Ctrl+H", "Add bookmark | Ctrl+M",
                           "Next bookmark | Ctrl+.", "Previous bookmark | Ctrl+,", "New outline item | Ctrl+B", "Rendering issues | Ctrl+E" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("View")),
             QStringList({ "Zoom in | Ctrl++", "Zoom out | Ctrl+-", "Actual size | Ctrl+0", "Rotate view left | Ctrl+Shift+-", "Rotate view right | Ctrl+Shift++", "Single page | Ctrl+1",
                           "Continuous | Ctrl+2", "Two pages | Ctrl+3", "Two columns | Ctrl+4", "First page on the right side | Ctrl+5", "Show sidebar | F4", "Full screen | F11" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("Page")),
             QStringList({ "Copy | Ctrl+C", "Cut | Ctrl+X", "Paste | Ctrl+V", "Paste at original position | Ctrl+Shift+V", "Delete | Del", QStringLiteral("Annotation properties\u2026 | F2 or Alt+Enter"),
                           "Select all | Ctrl+A", "First page | Home", "Last page | End", "Next page | PgDown", "Previous page | PgUp", "Next line | Down", "Previous line | Up", "Fit page | P",
                           "Fit width | W", "Fit height | H" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("Annotations")),
             QStringList({ "Highlight | Ctrl+Shift+H", "Underline | Ctrl+Shift+L", "Strikeout | Ctrl+Shift+K", "Squiggly | Ctrl+Shift+Q", "Highlight and comment | Ctrl+Shift+M" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("Window and navigation")),
             QStringList({ "New tab | Ctrl+T", "Close tab | Ctrl+W", "Next tab | Ctrl+Tab", "Previous tab | Ctrl+Shift+Tab", "Reopen closed tab | Ctrl+Shift+T", "Quit | Ctrl+Q", QStringLiteral("Open\u2026 | Ctrl+O"), "Back | Alt+Left",
                           "Forward | Alt+Right", "Search | Ctrl+K", "Help | F1", "Keyboard shortcuts | Ctrl+/" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("Outline")),
             QStringList({ "Rename outline item | F2", "Move outline item up | Alt+Shift+Up", "Move outline item down | Alt+Shift+Down", "Indent outline item | Alt+Shift+Right", "Outdent outline item | Alt+Shift+Left" }));
    QCOMPARE(list.getCount(), 66);
    QVERIFY(!list.hasChangedShortcut());
    QCOMPARE(H::findGroup(list.groups, QStringLiteral("Page"))->note, QStringLiteral("Click the page first"));

    // Nothing of a tab is a list without anything
    QCOMPARE(H::List::create(nullptr).getCount(), 0);
}

void AppShortcutsTest::userShortcuts()
{
    // The keys of the user, not the default ones (point 3 of the brief): changed, added, removed; a key given to another
    // command is listed only there
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);

    QVERIFY(H::setShortcut(fixture, C::fullScreen(), QStringLiteral("Ctrl+Shift+F")));
    QVERIFY(H::setShortcut(fixture, C::quit(), QString()));
    QVERIFY(H::setShortcut(fixture, C::magnifier(), QStringLiteral("Ctrl+Shift+J")));
    H::List list = H::List::create(tab);
    QVERIFY(list.hasChangedShortcut());
    QCOMPARE(list.getCount(), 66);      // Without Quit, with Magnifier

    const H::Item* fullScreen = H::findCommand(list, C::fullScreen());
    QVERIFY(fullScreen);
    QCOMPARE(H::getKeys(list, C::fullScreen()), QStringLiteral("Ctrl+Shift+F"));
    QVERIFY(fullScreen->isChanged);
    QCOMPARE(fullScreen->defaultText, QStringLiteral("F11"));
    QCOMPARE(fullScreen->getChangedText(), QStringLiteral("Changed by you. Default: F11"));
    QCOMPARE(fullScreen->getAccessibleName(), QStringLiteral("Full screen, Ctrl+Shift+F. Changed by you. Default: F11"));
    QCOMPARE(H::getKeys(list, C::quit()), QStringLiteral("not listed"));
    const H::Item* magnifier = H::findCommand(list, C::magnifier());
    QVERIFY(magnifier);
    QVERIFY(magnifier->isChanged);
    QVERIFY(magnifier->defaultText.isEmpty());
    QVERIFY(!H::findCommand(list, C::save())->isChanged);
    QCOMPARE(H::findCommand(list, C::save())->getAccessibleName(), QStringLiteral("Save, Ctrl+S, unavailable: No changes to save"));

    // The key of Document properties given to Magnifier (another program wrote only this row): it runs Magnifier, so
    // Document properties has no working key
    QVERIFY(H::setShortcut(fixture, C::magnifier(), QStringLiteral("Ctrl+D")));
    list = H::List::create(tab);
    QCOMPARE(H::getKeys(list, C::magnifier()), QStringLiteral("Ctrl+D"));
    QCOMPARE(H::getKeys(list, C::properties()), QStringLiteral("not listed"));
    ShortcutActionRecorder recorder(fixture.window, tab->getView(), fixture.context->getCommandRegistry());
    QWidget* canvas = AppDocumentFixture::canvasWidget(tab->getView());
    fixture.window->activateWindow();
    canvas->setFocus();
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_D));
    QCOMPARE(recorder.take(), QStringList({ C::magnifier() }));

    // The default again
    QVERIFY(!fixture.context->getShortcuts().resetShortcut(C::fullScreen()).isError());
    AppDocumentFixture::settle();
    list = H::List::create(tab);
    QCOMPARE(H::getKeys(list, C::fullScreen()), QStringLiteral("F11"));
    QVERIFY(!H::findCommand(list, C::fullScreen())->isChanged);
}

void AppShortcutsTest::unavailableRows()
{
    // The table of the reasons: what cannot run now is gray, never hidden
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);

    H::List list = H::List::create(tab);
    const std::map<QString, QString> fresh = { { C::save(), "No changes to save" },
                                               { C::undo(), "Nothing to undo" },
                                               { C::redo(), "Nothing to redo" },
                                               { C::findNext(), "Search for a text first" },
                                               { C::findPrevious(), "Search for a text first" },
                                               { C::renderingIssues(), "No rendering issues" },
                                               { C::copy(), "Select text or an annotation first" },
                                               { C::cut(), "Select an annotation first" },
                                               { C::paste(), "No annotation copied" },
                                               { C::pasteInPlace(), "No annotation copied" },
                                               { C::deleteSelection(), "Select an annotation first" },
                                               { C::annotationProperties(), "Select one first" },
                                               { C::forward(), "No next page in this tab" },
                                               { C::reopenTab(), "No tab has been closed" },
                                               { C::outlineRename(), "Open the Outline panel first" },
                                               { C::outlineMoveUp(), "Open the Outline panel first" },
                                               { C::outlineMoveDown(), "Open the Outline panel first" },
                                               { C::outlineIndent(), "Open the Outline panel first" },
                                               { C::outlineOutdent(), "Open the Outline panel first" } };
    int grayRows = 0;
    for (const H::Group& group : list.groups)
    {
        for (const H::Item& item : group.items)
        {
            const auto it = fresh.find(item.commandId);
            if (item.commandId == C::back())
            {
                // The history of the tab decides
                QCOMPARE(item.isAvailable, tab->getHistory().canGoBack());
                continue;
            }
            const QString expected = it != fresh.end() ? it->second : QStringLiteral("available");
            QVERIFY2(H::getReason(list, item.commandId) == expected, qPrintable(item.title + QStringLiteral(": ") + H::getReason(list, item.commandId)));
            grayRows += item.isAvailable ? 0 : 1;
        }
    }
    QCOMPARE(grayRows, int(fresh.size()));

    // One reason for a whole group stands once, in its note; the accessible name of the row keeps it
    const H::Group* outline = H::findGroup(list.groups, QStringLiteral("Outline"));
    QVERIFY(outline);
    QCOMPARE(outline->note, QStringLiteral("Open the Outline panel first"));
    QVERIFY(outline->items.front().isReasonInNote);
    QCOMPARE(outline->items.front().getAccessibleName(), QStringLiteral("Rename outline item, F2, unavailable: Open the Outline panel first"));
    QCOMPARE(H::findCommand(list, C::copy())->getAccessibleName(), QStringLiteral("Copy, Ctrl+C, unavailable: Select text or an annotation first"));

    // A selected annotation: its commands work, the keys stay the same but the two of its movement (Up and Down are no
    // longer Previous and Next line), and its own five rows come (selectedAnnotationKeys)
    pdf::PDFAppAnnotationController* controller = tab->getView()->getAnnotationController();
    controller->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("square")) });
    AppDocumentFixture::settle();
    list = H::List::create(tab);
    for (const QString& id : { C::copy(), C::cut(), C::deleteSelection(), C::annotationProperties() })
    {
        QCOMPARE(H::getReason(list, id), QStringLiteral("available"));
    }
    QCOMPARE(H::getReason(list, C::paste()), QStringLiteral("No annotation copied"));
    QCOMPARE(list.getCount(), 66 - 2 + 5);

    // Two of them have no common properties
    controller->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("square")), H::findAnnotation(tab, 0, QStringLiteral("circle")) });
    AppDocumentFixture::settle();
    list = H::List::create(tab);
    QCOMPARE(H::getReason(list, C::annotationProperties()), QStringLiteral("Select one first"));
    QCOMPARE(H::getReason(list, C::deleteSelection()), QStringLiteral("available"));

    // A locked one can be copied, not cut
    controller->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("locked")) });
    AppDocumentFixture::settle();
    list = H::List::create(tab);
    QCOMPARE(H::getReason(list, C::copy()), QStringLiteral("available"));
    QCOMPARE(H::getReason(list, C::cut()), QStringLiteral("The annotation is locked"));
    QCOMPARE(H::getReason(list, C::deleteSelection()), QStringLiteral("The annotation is locked"));

    // Select all, Copy, Cut and Undo by their real keys: what the list says follows
    controller->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("square")) });
    QWidget* canvas = AppDocumentFixture::canvasWidget(tab->getView());
    fixture.window->activateWindow();
    canvas->setFocus();
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_A));
    QCOMPARE(H::getReason(H::List::create(tab), C::annotationProperties()), QStringLiteral("Select one first"));
    controller->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("square")) });
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_C));
    QCOMPARE(H::getReason(H::List::create(tab), C::paste()), QStringLiteral("available"));
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_X));
    QTRY_VERIFY_WITH_TIMEOUT(H::getReason(H::List::create(tab), C::undo()) == QStringLiteral("available"), H::timeout(5000));
    list = H::List::create(tab);
    QCOMPARE(H::getReason(list, C::save()), QStringLiteral("available"));
    QCOMPARE(H::getReason(list, C::paste()), QStringLiteral("available"));
    QCOMPARE(H::getReason(list, C::cut()), QStringLiteral("Select an annotation first"));
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_Z));
    QTRY_VERIFY_WITH_TIMEOUT(H::getReason(H::List::create(tab), C::redo()) == QStringLiteral("available"), H::timeout(5000));
    QCOMPARE(H::getReason(H::List::create(tab), C::undo()), QStringLiteral("Nothing to undo"));
}

void AppShortcutsTest::documentKeysRunListedActions()
{
    // The list and the keyboard are one thing: each listed key of a working row triggers the action of the row and no
    // other one, the key of a gray row triggers nothing
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);
#ifndef PDF4QT_NO_SPEECH
    QVERIFY(H::setShortcut(fixture, C::readAloud(), QStringLiteral("Ctrl+Alt+J")));
#endif
    tab->getView()->getAnnotationController()->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("square")) });
    AppDocumentFixture::settle();

    const H::List list = H::List::create(tab);
    ShortcutActionRecorder recorder(fixture.window, tab->getView(), fixture.context->getCommandRegistry());
    QWidget* canvas = AppDocumentFixture::canvasWidget(tab->getView());
    fixture.window->activateWindow();
    canvas->setFocus();
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), canvas, H::timeout(5000));

    int workingKeys = 0;
    for (const H::Group& group : list.groups)
    {
        for (const H::Item& item : group.items)
        {
            if (item.commandId == C::back() || item.commandId == C::forward() || item.commandId == C::outlineRename())
            {
                // The actions of the history are never disabled; the key of the Outline panel works in the panel
                continue;
            }
            if (item.commandId == C::copy() || item.commandId == C::cut() || item.commandId == C::selectAll())
            {
                // With an annotation the canvas runs these three itself, before the action (unavailableRows)
                continue;
            }
            if (item.commandId.isEmpty())
            {
                // The keys of the selected annotation are no actions (selectedAnnotationKeys)
                QCOMPARE(group.title, QStringLiteral("On the selected annotation"));
                continue;
            }
            for (const QKeySequence& sequence : item.sequences)
            {
                H::press(canvas, sequence);
                const QStringList triggered = recorder.take();
                const QString text = item.title + QStringLiteral(" | ") + sequence.toString() + QStringLiteral(" -> ") + triggered.join(QStringLiteral(", "));
                if (!item.isAvailable)
                {
                    // An action of the canvas is never disabled, its command refuses
                    QVERIFY2(!tab->isCommandEnabled(item.commandId), qPrintable(text));
                    QVERIFY2(triggered.isEmpty() || triggered == QStringList(item.commandId), qPrintable(text));
                    continue;
                }
                QVERIFY2(triggered == QStringList(item.commandId), qPrintable(text));
                workingKeys += item.isAvailable ? 1 : 0;
            }
        }
    }
    // 66 keys of the 65 default rows (Annotation properties has two) and Read aloud without the six above; gray are Save,
    // Undo, Redo, Find next, Find previous, Rendering issues, Paste, Paste at original position and the four moves of the outline; Up and Down move the
    // annotation, so Next line and Previous line are not listed
#ifndef PDF4QT_NO_SPEECH
    QCOMPARE(workingKeys, 66 + 1 - 6 - 8 - 2 - 4);
#else
    QCOMPARE(workingKeys, 66 - 6 - 8 - 2 - 4);
#endif
    QCOMPARE(H::getReason(list, C::nextLine()), QStringLiteral("not listed"));
    QCOMPARE(H::getReason(list, C::previousLine()), QStringLiteral("not listed"));
    for (const Qt::Key key : { Qt::Key_Down, Qt::Key_Up })
    {
        H::press(canvas, QKeySequence(key));
        QCOMPARE(recorder.take(), QStringList());
    }

    // Without the selection, and with a locked annotation, the two keys scroll
    for (const QString& subject : { QString(), QStringLiteral("locked") })
    {
        tab->getView()->getAnnotationController()->selectAnnotations(subject.isEmpty() ? std::vector<pdf::PDFObjectReference>()
                                                                                       : std::vector<pdf::PDFObjectReference>({ H::findAnnotation(tab, 0, subject) }));
        AppDocumentFixture::settle();
        const H::List lines = H::List::create(tab);
        QCOMPARE(H::getReason(lines, C::nextLine()), QStringLiteral("available"));
        QCOMPARE(H::getReason(lines, C::previousLine()), QStringLiteral("available"));
        H::press(canvas, QKeySequence(Qt::Key_Down));
        QCOMPARE(recorder.take(), QStringList({ C::nextLine() }));
        H::press(canvas, QKeySequence(Qt::Key_Up));
        QCOMPARE(recorder.take(), QStringList({ C::previousLine() }));
    }
}

void AppShortcutsTest::selectedAnnotationKeys()
{
    // edit-annotations.md, Keyboard and mouse: the arrows move the selection by one point, with Shift by ten; Enter opens
    // Properties, Shift+F10 the menu, Esc ends the selection; Alt+Left / Right select a point, which the arrows then
    // move, Insert adds a point behind it and Delete removes it. The group is listed only with a selection.
    using H = ShortcutsTestHelper;
    using Rows = std::vector<pdf::PDFAppToolKeyGroup>;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppAnnotationController* controller = tab->getView()->getAnnotationController();
    QWidget* canvas = AppDocumentFixture::canvasWidget(tab->getView());
    const QString title = QStringLiteral("On the selected annotation");
    const auto getRows = [tab](const QString& groupTitle) { return H::getRows(H::List::create(tab).groups, groupTitle); };
    const auto select = [tab, controller](const QStringList& subjects)
    {
        std::vector<pdf::PDFObjectReference> annotations;
        for (const QString& subject : subjects)
        {
            annotations.push_back(H::findAnnotation(tab, 0, subject));
        }
        controller->selectAnnotations(annotations);
        AppDocumentFixture::settle();
    };
    const auto getRect = [tab](const QString& subject)
    {
        const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
        return pdf::PDFAnnotation::parse(&document->getStorage(), H::findAnnotation(tab, 0, subject))->getRectangle();
    };
    const auto getPointCount = [tab]()
    {
        const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
        const pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&document->getStorage(), H::findAnnotation(tab, 0, QStringLiteral("polyline")));
        return int(pdf::PDFAnnotationManipulator::getEditablePoints(annotation.data()).points.size());
    };
    QCOMPARE(getRows(title), QStringList(QStringLiteral("no group ") + title));

    // One annotation: the group stands behind the group Page
    select({ QStringLiteral("square") });
    QCOMPARE(getRows(title), QStringList({ "Move by 1 pt | Arrows", "Move by 10 pt | Shift+Arrows", "Open the properties | Enter", "Open the menu of the selection | Shift+F10 or Menu", "Clear the selection | Esc" }));
    QCOMPARE(H::getTitles(H::List::create(tab).groups), QStringList({ "Document", "View", "Page", title, "Annotations", "Window and navigation", "Outline" }));
    QVERIFY(H::findDuplicates(H::List::create(tab), Rows()).isEmpty());

    // The screen has the y axis down, the page up; every press is a new version of the document
    QVERIFY(H::focus(fixture, canvas));
    const struct { QKeySequence key; QPointF offset; } moves[] = { { QKeySequence(Qt::Key_Right), QPointF(1, 0) }, { QKeySequence(Qt::Key_Left), QPointF(-1, 0) },
                                                                   { QKeySequence(Qt::Key_Up), QPointF(0, 1) }, { QKeySequence(Qt::Key_Down), QPointF(0, -1) },
                                                                   { QKeySequence(Qt::SHIFT | Qt::Key_Right), QPointF(10, 0) }, { QKeySequence(Qt::SHIFT | Qt::Key_Down), QPointF(0, -10) } };
    for (const auto& move : moves)
    {
        const QPointF expected = getRect(QStringLiteral("square")).center() + move.offset;
        H::press(canvas, move.key);
        const QPointF moved = getRect(QStringLiteral("square")).center();
        QVERIFY2(QLineF(moved, expected).length() < 0.01, qPrintable(move.key.toString()));
    }
    // The keys are only counted, no panel and no menu opens
    QObject::disconnect(controller, &pdf::PDFAppAnnotationController::propertiesRequested, nullptr, nullptr);
    QObject::disconnect(controller, &pdf::PDFAppAnnotationController::menuRequested, nullptr, nullptr);
    QSignalSpy properties(controller, &pdf::PDFAppAnnotationController::propertiesRequested);
    QSignalSpy menu(controller, &pdf::PDFAppAnnotationController::menuRequested);
    H::press(canvas, QKeySequence(Qt::Key_Return));
    QTRY_COMPARE_WITH_TIMEOUT(properties.count(), 1, H::timeout(5000));
    H::press(canvas, QKeySequence(Qt::SHIFT | Qt::Key_F10));
    QTRY_COMPARE_WITH_TIMEOUT(menu.count(), 1, H::timeout(5000));
    H::press(canvas, QKeySequence(Qt::Key_Menu));
    QTRY_COMPARE_WITH_TIMEOUT(menu.count(), 2, H::timeout(5000));
    H::press(canvas, QKeySequence(Qt::Key_Escape));
    QVERIFY(!controller->hasAnnotationSelection());
    QCOMPARE(getRows(title), QStringList(QStringLiteral("no group ") + title));

    // A locked one stays at its place: the arrows are not its keys
    select({ QStringLiteral("locked") });
    QCOMPARE(getRows(title), QStringList({ "Open the properties | Enter", "Open the menu of the selection | Shift+F10 or Menu", "Clear the selection | Esc" }));

    // Two have no common properties
    select({ QStringLiteral("square"), QStringLiteral("circle") });
    QCOMPARE(getRows(QStringLiteral("On the selected annotations")),
             QStringList({ "Move by 1 pt | Arrows", "Move by 10 pt | Shift+Arrows", "Open the menu of the selection | Shift+F10 or Menu", "Clear the selection | Esc" }));

    // The points of a polyline: Back and Forward of the window have no key on the page then
    select({ QStringLiteral("polyline") });
    QVERIFY(getRows(title).contains(QStringLiteral("Next point | Alt+Right")));
    QVERIFY(getRows(title).contains(QStringLiteral("Previous point | Alt+Left")));
    QCOMPARE(H::getReason(H::List::create(tab), C::back()), QStringLiteral("not listed"));
    QCOMPARE(getPointCount(), 3);
    H::press(canvas, QKeySequence(Qt::ALT | Qt::Key_Right));
    QCOMPARE(getRows(title).mid(0, 6), QStringList({ "Move the point by 1 pt | Arrows", "Move the point by 10 pt | Shift+Arrows", "Add a point behind it | Ins", "Remove the point | Del", "Next point | Alt+Right",
                                                     "Previous point | Alt+Left" }));
    QCOMPARE(H::getReason(H::List::create(tab), C::deleteSelection()), QStringLiteral("not listed"));
    H::press(canvas, QKeySequence(Qt::Key_Insert));
    QCOMPARE(getPointCount(), 4);
    H::press(canvas, QKeySequence(Qt::Key_Delete));
    QCOMPARE(getPointCount(), 3);
    QVERIFY(H::findAnnotation(tab, 0, QStringLiteral("polyline")).isValid());

    // Two points are the least of a line: Delete does nothing and says why; Esc leaves the point, then the selection
    H::press(canvas, QKeySequence(Qt::Key_Escape));
    QVERIFY(controller->hasAnnotationSelection());
    select({ QStringLiteral("line") });
    H::press(canvas, QKeySequence(Qt::ALT | Qt::Key_Left));
    const H::List lineList = H::List::create(tab);
    const H::Group* lineGroup = H::findGroup(lineList.groups, title);
    QVERIFY(lineGroup);
    const auto removeItem = std::find_if(lineGroup->items.begin(), lineGroup->items.end(), [](const H::Item& item) { return item.title == QStringLiteral("Remove the point"); });
    QVERIFY(removeItem != lineGroup->items.end());
    QVERIFY(!removeItem->isAvailable);
    QCOMPARE(removeItem->reason, QStringLiteral("Too few points"));
    H::press(canvas, QKeySequence(Qt::Key_Delete));
    QVERIFY(H::findAnnotation(tab, 0, QStringLiteral("line")).isValid());

    // A locked document: the selection can be looked at
    tab->getDocument()->setLocked(true);
    AppDocumentFixture::settle();
    select({ QStringLiteral("square") });
    QCOMPARE(getRows(title).first(), QStringLiteral("Open the properties | Enter"));
    QCOMPARE(H::getReason(H::List::create(tab), C::nextLine()), QStringLiteral("available"));
}

void AppShortcutsTest::userKeysWithSelectedAnnotation()
{
    // The assignment of the user wins on the page too: a key given to another command runs that one, a moved or a removed
    // shortcut leaves its old key without a work, the new key works
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);
    QVERIFY(H::setShortcut(fixture, C::copy(), QStringLiteral("Ctrl+Alt+Y")));
    QVERIFY(H::setShortcut(fixture, C::magnifier(), QStringLiteral("Ctrl+C")));
    QVERIFY(H::setShortcut(fixture, C::cut(), QString()));
    QVERIFY(H::setShortcut(fixture, C::deleteSelection(), QString()));
    QVERIFY(H::setShortcut(fixture, C::annotationProperties(), QString()));
    pdf::PDFAppAnnotationController* controller = tab->getView()->getAnnotationController();
    controller->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("square")) });
    AppDocumentFixture::settle();

    const H::List list = H::List::create(tab);
    QCOMPARE(H::getKeys(list, C::copy()), QStringLiteral("Ctrl+Alt+Y"));
    QCOMPARE(H::getKeys(list, C::magnifier()), QStringLiteral("Ctrl+C"));
    for (const QString& id : { C::cut(), C::deleteSelection(), C::annotationProperties() })
    {
        QCOMPARE(H::getKeys(list, id), QStringLiteral("not listed"));
    }

    QObject::disconnect(controller, &pdf::PDFAppAnnotationController::propertiesRequested, nullptr, nullptr);
    QSignalSpy properties(controller, &pdf::PDFAppAnnotationController::propertiesRequested);
    ShortcutActionRecorder recorder(fixture.window, tab->getView(), fixture.context->getCommandRegistry());
    QWidget* canvas = AppDocumentFixture::canvasWidget(tab->getView());
    QVERIFY(H::focus(fixture, canvas));
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_C));
    QCOMPARE(recorder.take(), QStringList({ C::magnifier() }));
    QCOMPARE(H::getReason(H::List::create(tab), C::paste()), QStringLiteral("No annotation copied"));
    for (const QKeySequence& key : { QKeySequence(Qt::CTRL | Qt::Key_X), QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_F2), QKeySequence(Qt::ALT | Qt::Key_Return) })
    {
        H::press(canvas, key);
        QCOMPARE(recorder.take(), QStringList());
        QVERIFY2(H::findAnnotation(tab, 0, QStringLiteral("square")).isValid(), qPrintable(key.toString()));
        QVERIFY2(!tab->getDocument()->getUndoStack()->canUndo(), qPrintable(key.toString()));
    }
    QCOMPARE(properties.count(), 0);
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Y));
    QCOMPARE(H::getReason(H::List::create(tab), C::paste()), QStringLiteral("available"));

    // The default again: at once
    for (const QString& id : { C::copy(), C::magnifier(), C::cut(), C::deleteSelection() })
    {
        QVERIFY(!fixture.context->getShortcuts().resetShortcut(id).isError());
    }
    AppDocumentFixture::settle();
    QApplication::clipboard()->clear();
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_C));
    QCOMPARE(H::getReason(H::List::create(tab), C::paste()), QStringLiteral("available"));
}

void AppShortcutsTest::activeToolKeys()
{
    // The pointer modes and the drawing tools of a document (read-documents.md, annotations.md): Enter finishes a
    // polyline, C hides the large cross, Enter and Ctrl+C copy the marked table, Esc ends the tool; without a marked table
    // Ctrl+C has nothing to copy
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    pdf::PDFAppDocumentView* view = tab->getView();
    QWidget* canvas = AppDocumentFixture::canvasWidget(view);
    const QString title = QStringLiteral("In the active tool");
    const auto getRows = [tab](const QString& groupTitle) { return H::getRows(H::List::create(tab).groups, groupTitle); };
    const auto pick = [view, canvas](const QPointF& pagePoint)
    {
        // The tools pick the point of the last move of the mouse (their snapping)
        bool isOk = false;
        const QPoint position = AppDocumentFixture::pageToWidget(view, 0, pagePoint, &isOk);
        for (const QPoint& point : { position + QPoint(1, 1), position })
        {
            QMouseEvent move(QEvent::MouseMove, point, canvas->mapToGlobal(point), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);
        }
        return isOk && AppDocumentFixture::clickPage(view, 0, pagePoint);
    };
    QCOMPARE(getRows(title), QStringList(QStringLiteral("no group ") + title));

    QVERIFY(tab->executeCommand(C::insertPolyline()));
    AppDocumentFixture::settle();
    QCOMPARE(getRows(title), QStringList({ "Finish the shape | Enter", "Only horizontal and vertical lines, on or off | O", "Show or hide the large cross | C", "End the tool | Esc" }));
    H::List list = H::List::create(tab);
    const H::Group* group = H::findGroup(list.groups, title);
    QCOMPARE(group->items.front().reason, QStringLiteral("Click three points first"));
    QVERIFY(H::focus(fixture, canvas));
    for (const QPointF& point : { QPointF(60, 60), QPointF(100, 120), QPointF(140, 70) })
    {
        // Two points are too few: Enter does nothing, as the row says
        list = H::List::create(tab);
        QVERIFY(!H::findGroup(list.groups, title)->items.front().isAvailable);
        H::press(canvas, QKeySequence(Qt::Key_Return));
        QVERIFY(!tab->getDocument()->getUndoStack()->canUndo());
        QVERIFY(pick(point));
        AppDocumentFixture::settle();
    }
    list = H::List::create(tab);
    QVERIFY(H::findGroup(list.groups, title)->items.front().isAvailable);
    QVERIFY(!tab->getDocument()->getUndoStack()->canUndo());
    H::press(canvas, QKeySequence(Qt::Key_Return));
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->getUndoStack()->canUndo(), H::timeout(5000));

    // A key of the user on the same letter runs its command, so it is not listed at the tool
    QVERIFY(H::setShortcut(fixture, C::fitHeight(), QStringLiteral("C")));
    QCOMPARE(getRows(title), QStringList({ "Finish the shape | Enter", "Only horizontal and vertical lines, on or off | O", "End the tool | Esc" }));
    QVERIFY(!fixture.context->getShortcuts().resetShortcut(C::fitHeight()).isError());
    AppDocumentFixture::settle();
    H::press(canvas, QKeySequence(Qt::Key_Escape));
    AppDocumentFixture::settle();
    QCOMPARE(getRows(title), QStringList(QStringLiteral("no group ") + title));

    // Select table
    QVERIFY(tab->executeCommand(C::selectTable()));
    AppDocumentFixture::settle();
    QCOMPARE(getRows(title), QStringList({ "Show or hide the large cross | C", "End the tool | Esc" }));
    QCOMPARE(H::getReason(H::List::create(tab), C::copy()), QStringLiteral("Select text or an annotation first"));
    QApplication::clipboard()->setText(QStringLiteral("sentinel"));
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_C));
    H::press(canvas, QKeySequence(Qt::Key_Return));
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("sentinel"));
    QVERIFY(view->isCanvasToolActive(pdf::PDFToolManager::SelectTableTool));
    QVERIFY(pick(QPointF(20, 180)));
    QVERIFY(pick(QPointF(180, 20)));
    AppDocumentFixture::settle();
    QCOMPARE(getRows(QStringLiteral("In the marked table")), QStringList({ "Copy the table | Ctrl+C or Enter", "End the tool | Esc" }));
    QCOMPARE(H::getReason(H::List::create(tab), C::copy()), QStringLiteral("not listed"));
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_C));
    QVERIFY(QApplication::clipboard()->text() != QStringLiteral("sentinel"));

    // The selected text and the full screen: Esc
    tab->executeCommand(C::selectText());
    AppDocumentFixture::settle();
    view->selectAllText();
    // The text layout of the pages is made in a worker thread
    QTRY_VERIFY_WITH_TIMEOUT(view->hasTextSelection(), H::timeout(5000));
    AppDocumentFixture::settle();
    QCOMPARE(getRows(QStringLiteral("On the selected text")), QStringList({ "Clear the selection | Esc" }));
    H::press(canvas, QKeySequence(Qt::Key_Escape));
    QVERIFY(!view->hasTextSelection());
    view->setFullScreen(true);
    AppDocumentFixture::settle();
    QCOMPARE(getRows(QStringLiteral("In the full screen")), QStringList({ "Next page | Right or Enter or Space", "Previous page | Left or Shift+Enter or Shift+Space or Backspace", "Leave the full screen | Esc" }));

    // Without the shortcuts of the navigation the full screen has their keys itself
    for (const QString& commandId : { C::firstPage(), C::lastPage(), C::nextPage(), C::previousPage(), C::nextLine(), C::previousLine() })
    {
        QVERIFY(H::setShortcut(fixture, commandId, QString()));
    }
    QCOMPARE(getRows(QStringLiteral("In the full screen")).size(), 5);
    QVERIFY(getRows(QStringLiteral("In the full screen")).contains(QStringLiteral("Last page | End")));
    QVERIFY(H::focus(fixture, canvas));
    H::press(canvas, QKeySequence(Qt::Key_Escape));
    QVERIFY(!view->isFullScreen());
}

void AppShortcutsTest::coveredViewCommandsStop()
{
    // Document properties cover the page: a key, which would change the page the user does not see, does nothing and is
    // not listed; the document keeps its keys and the page gets its own back
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    const double zoom = tab->getView()->getZoom();
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::documentProperties(tab->getDocumentId(), QStringLiteral("general")));
    QTRY_VERIFY_WITH_TIMEOUT(!tab->isViewShown(), H::timeout(5000));
    AppDocumentFixture::settle();

    const H::List list = H::List::create(tab);
    for (const QString& id : { C::zoomIn(), C::layoutTwoPages(), C::copy(), C::nextPage(), C::annotateHighlight(), C::find(), C::handTool(), C::addBookmark(), C::toggleSidebar() })
    {
        QCOMPARE(H::getReason(list, id), QStringLiteral("not listed"));
        QVERIFY2(!tab->isCommandEnabled(id), qPrintable(id));
    }
    for (const QString& id : { C::saveAs(), C::print(), C::properties(), C::shortcuts(), C::newTab() })
    {
        QCOMPARE(H::getReason(list, id), QStringLiteral("available"));
    }
    QTest::keyClick(fixture.window, Qt::Key_Plus, Qt::ControlModifier);
    AppDocumentFixture::settle();
    QCOMPARE(tab->getView()->getZoom(), zoom);

    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(tab->getDocumentId()));
    QTRY_VERIFY_WITH_TIMEOUT(tab->isViewShown(), H::timeout(5000));
    AppDocumentFixture::settle();
    QCOMPARE(H::getReason(H::List::create(tab), C::zoomIn()), QStringLiteral("available"));
    fixture.window->activateWindow();
    QTest::keyClick(fixture.window, Qt::Key_Plus, Qt::ControlModifier);
    QTRY_VERIFY_WITH_TIMEOUT(tab->getView()->getZoom() > zoom, H::timeout(5000));
}

void AppShortcutsTest::takenKeysAreNotOffered()
{
    // The keys of Back and Search given to other commands (the defaults of the two stay in the registry): no page offers
    // them there any more - as the list, the tooltips and the windows
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    QVERIFY(H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 1)));
    QVERIFY(H::setShortcut(fixture, C::magnifier(), QStringLiteral("Alt+Left")));
    QVERIFY(H::setShortcut(fixture, C::fitHeight(), QStringLiteral("Ctrl+K")));

    const auto getMeta = [&fixture](const QString& title, const QString& commandId)
    {
        const pdf::PDFAppSearchResults results = pdf::PDFAppSearchEngine().search(title, pdf::PDFAppSearchData::load(fixture.context.get()));
        for (const pdf::PDFAppSearchGroupResults& group : results.groups)
        {
            for (const pdf::PDFAppSearchResult& result : group.results)
            {
                if (result.commandId == commandId)
                {
                    return result.meta;
                }
            }
        }
        return QStringLiteral("not found");
    };
    QCOMPARE(getMeta(QStringLiteral("Back"), C::back()), QString());
    QCOMPARE(getMeta(QStringLiteral("Magnifier"), C::magnifier()), QKeySequence(Qt::ALT | Qt::Key_Left).toString(QKeySequence::NativeText));

    fixture.window->getNavigator()->navigate(pdf::PDFAppRoute::parse(QStringLiteral("/no-such-page")));
    AppDocumentFixture::settle();
    const pdf::PDFPageNotFoundPage* page = fixture.window->findChild<pdf::PDFPageNotFoundPage*>();
    QVERIFY(page);
    QCOMPARE(page->getRequest().backShortcut, QKeySequence());
    QCOMPARE(page->getRequest().searchShortcut, QKeySequence());
}

void AppShortcutsTest::searchByWholeKeys_data()
{
    // Point 6 of the brief: the name of the action, or whole keys in any order of writing
    QTest::addColumn<QString>("text");
    QTest::addColumn<QStringList>("titles");

    QTest::newRow("keys-with-plus") << QStringLiteral("Ctrl+S") << QStringList({ "Save", QStringLiteral("Save as\u2026") });
    QTest::newRow("keys-with-spaces") << QStringLiteral("ctrl s") << QStringList({ "Save", QStringLiteral("Save as\u2026") });
    QTest::newRow("three-keys") << QStringLiteral("ctrl+shift+s") << QStringList({ QStringLiteral("Save as\u2026") });
    QTest::newRow("whole-key") << QStringLiteral("F1") << QStringList({ "Help" });
    QTest::newRow("other-whole-key") << QStringLiteral("f11") << QStringList({ "Full screen" });
    QTest::newRow("plus") << QStringLiteral("Ctrl++") << QStringList({ "Zoom in", "Rotate view right" });
    QTest::newRow("second-way") << QStringLiteral("Alt+Enter") << QStringList({ QStringLiteral("Annotation properties\u2026") });
    QTest::newRow("name-of-a-key") << QStringLiteral("page down") << QStringList({ "Next page" });
    QTest::newRow("name") << QStringLiteral("bookmark") << QStringList({ "Add bookmark", "Next bookmark", "Previous bookmark" });
    QTest::newRow("name-in-the-middle") << QStringLiteral("OUTLINE") << QStringList({ "New outline item", "Rename outline item", "Move outline item up", "Move outline item down", "Indent outline item", "Outdent outline item" });
    QTest::newRow("nothing") << QStringLiteral("watermark") << QStringList();
    QTest::newRow("no-such-key") << QStringLiteral("F9") << QStringList();
}

void AppShortcutsTest::searchByWholeKeys()
{
    using H = ShortcutsTestHelper;
    QFETCH(QString, text);
    QFETCH(QStringList, titles);

    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 2));
    QVERIFY(tab);
    const H::List found = H::List::create(tab).filtered(pdf::PDFAppShortcutMatcher(text));
    QStringList foundTitles;
    for (const H::Group& group : found.groups)
    {
        QVERIFY(!group.items.empty());
        for (const H::Item& item : group.items)
        {
            foundTitles << item.title;
        }
    }
    QCOMPARE(foundTitles, titles);
}

void AppShortcutsTest::capsAndTexts()
{
    // The caps of the design: a cap for each key, arrows together, Return is Enter
    using Keys = pdf::PDFAppShortcutKeys;
    const auto getCaps = [](const QList<QKeySequence>& sequences)
    {
        QStringList texts;
        for (const Keys& way : Keys::create(sequences))
        {
            QStringList strokes;
            for (const std::vector<pdf::PDFAppShortcutCap>& stroke : way.strokes)
            {
                QStringList caps;
                for (const pdf::PDFAppShortcutCap& cap : stroke)
                {
                    caps << cap.text;
                }
                strokes << caps.join(QLatin1Char(' '));
            }
            texts << strokes.join(QStringLiteral(" , "));
        }
        return texts;
    };
    QCOMPARE(getCaps({ QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S) }), QStringList({ "Ctrl Shift S" }));
    QCOMPARE(getCaps({ QKeySequence(Qt::CTRL | Qt::Key_Plus) }), QStringList({ "Ctrl +" }));
    QCOMPARE(getCaps({ QKeySequence(Qt::Key_F2), QKeySequence(Qt::ALT | Qt::Key_Return) }), QStringList({ "F2", "Alt Enter" }));
    QCOMPARE(getCaps({ QKeySequence(Qt::CTRL | Qt::Key_Return), QKeySequence(Qt::CTRL | Qt::Key_Enter) }), QStringList({ "Ctrl Enter" }));
    QCOMPARE(getCaps(pdf::PDFAppToolKey::getArrows()), QStringList({ "Arrows" }));
    QCOMPARE(getCaps(pdf::PDFAppToolKey::getHorizontalArrows(Qt::ShiftModifier)), QStringList({ QStringLiteral("Shift \u2190 \u2192") }));
    QCOMPARE(getCaps({ QKeySequence(Qt::CTRL | Qt::Key_K, Qt::CTRL | Qt::Key_C) }), QStringList({ "Ctrl K , Ctrl C" }));

    // The texts for a screen reader are words, not pictures
    QCOMPARE(Keys::getText(Keys::create(pdf::PDFAppToolKey::getHorizontalArrows(Qt::ShiftModifier))), QStringLiteral("Shift+Left or Shift+Right"));
    QCOMPARE(Keys::getText(Keys::create({ QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace) })), QStringLiteral("Del or Backspace"));
}

void AppShortcutsTest::dialogOfDocument()
{
    // Ctrl+/ opens the dialog of the content (point 1), once; Esc closes it and the focus returns to the page
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    QWidget* canvas = AppDocumentFixture::canvasWidget(tab->getView());
    fixture.window->activateWindow();
    canvas->setFocus();
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), canvas, H::timeout(5000));

    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_Slash));
    QPointer<H::Dialog> dialog = H::findDialog(fixture.window);
    QVERIFY(dialog && dialog->isVisible());
    QCOMPARE(dialog->windowTitle(), QStringLiteral("Keyboard shortcuts"));
    QCOMPARE(dialog->getCountText(), QStringLiteral("66 shortcuts"));
    QCOMPARE(dialog->getListView()->getRows().size(), 66);
    QCOMPARE(dialog->getListView()->getColumnCount(), 2);
    QVERIFY(dialog->getListView()->getToolCardRect().isEmpty());
    QVERIFY(!dialog->getLegend()->isVisibleTo(dialog));
    QVERIFY(!dialog->getEmptyState()->isVisibleTo(dialog));
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dialog->getSearchField()));

    // The columns of the frame: Document and Annotations left, View and Page right
    const auto getX = [&dialog](const char* title) { return dialog->getListView()->findRow(QString::fromUtf8(title))->x(); };
    QCOMPARE(getX("Highlight"), getX("Save"));
    QVERIFY(getX("Zoom in") > getX("Save"));
    QCOMPARE(getX("Copy"), getX("Zoom in"));

    // The dialog of the tab again: the open one
    QCOMPARE(H::Dialog::open(tab), dialog.data());

    // (The offscreen platform does not activate the window below a closed dialog, a window system does)
    H::press(dialog->getSearchField(), QKeySequence(Qt::Key_Escape));
    QTRY_VERIFY_WITH_TIMEOUT(!dialog, H::timeout(5000));
    fixture.window->activateWindow();
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), canvas, H::timeout(5000));

    // Close by its button, opened from the button of the toolbar: the focus returns to the page as well
    QToolButton* button = tab->getView()->getToolbar()->getCommandButton(C::shortcuts());
    QVERIFY(button);
    QTest::mouseClick(button, Qt::LeftButton);
    AppDocumentFixture::settle();
    dialog = H::findDialog(fixture.window);
    QVERIFY(dialog && dialog->isVisible());
    QTest::mouseClick(dialog->getCloseButton(), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!dialog, H::timeout(5000));
    fixture.window->activateWindow();
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), canvas, H::timeout(5000));
}

void AppShortcutsTest::dialogFollowsChanges()
{
    // Point 3: a shortcut changed while the dialog is open (another window) is shown at once; point 4: so is a selection
    using H = ShortcutsTestHelper;
    pdftest::AppToolsFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::annotations(fixture.folder()));
    QVERIFY(tab);
    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog);

    const auto write = [&fixture](const QString& id, const QString& keys)
    {
        const bool isWritten = fixture.writeFromOtherConnection([id, keys](pdf::PDFDatabase* database) { return pdf::PDFShortcutRepository(database).setShortcut(id, keys); }, pdf::PDFShortcutRepository::getTopic());
        AppDocumentFixture::settle();
        return isWritten;
    };
    QVERIFY(write(C::fullScreen(), QStringLiteral("Ctrl+Shift+F")));
    pdf::PDFAppShortcutRow* row = dialog->getListView()->findRow(QStringLiteral("Full screen"));
    QVERIFY(row);
    QCOMPARE(row->getCapRects().size(), 3);
    QVERIFY(!row->getDotRect().isEmpty());
    QVERIFY(row->toolTip().contains(QStringLiteral("Default: F11")));
    QVERIFY(row->accessibleName().contains(QStringLiteral("Default: F11")));
    QVERIFY(dialog->getLegend()->isVisibleTo(dialog));
    QVERIFY(dialog->getListView()->findRow(QStringLiteral("Save"))->getDotRect().isEmpty());

    // The legend only with a shown dot (the frame of the search has none)
    dialog->getSearchField()->setText(QStringLiteral("zoom"));
    AppDocumentFixture::settle();
    QVERIFY(!dialog->getLegend()->isVisibleTo(dialog));
    dialog->getSearchField()->clear();
    AppDocumentFixture::settle();
    QVERIFY(dialog->getLegend()->isVisibleTo(dialog));

    QVERIFY(write(C::quit(), QString()));
    QVERIFY(!dialog->getListView()->findRow(QStringLiteral("Quit")));
    QCOMPARE(dialog->getCountText(), QStringLiteral("65 shortcuts"));

    QCOMPARE(dialog->getListView()->findRow(QStringLiteral("Cut"))->getShownReason(), QStringLiteral("Select an annotation first"));
    tab->getView()->getAnnotationController()->selectAnnotations({ H::findAnnotation(tab, 0, QStringLiteral("square")) });
    AppDocumentFixture::settle();
    QVERIFY(dialog->getListView()->findRow(QStringLiteral("Cut"))->getShownReason().isEmpty());
    QVERIFY(dialog->getListView()->findRow(QStringLiteral("Cut"))->getItem().isAvailable);

    // Another language: every text again, without a new dialog
    ShortcutsTestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    AppDocumentFixture::settle();
    QVERIFY(dialog);
    QCOMPARE(dialog->windowTitle(), QStringLiteral("\u00A7Keyboard shortcuts"));
    QVERIFY(dialog->getListView()->findRow(QStringLiteral("\u00A7Save")));
    QCoreApplication::removeTranslator(&translator);
    AppDocumentFixture::settle();
    QVERIFY(dialog && dialog->getListView()->findRow(QStringLiteral("Save")));
}

void AppShortcutsTest::dialogSearch()
{
    // The frames shortcuts-dialog-search, -search-unavailable and -search-empty
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog);

    QTest::keyClicks(dialog->getSearchField(), QStringLiteral("ctrl+s"));
    AppDocumentFixture::settle();
    QCOMPARE(H::getShownTitles(dialog), QStringList({ "Save", QStringLiteral("Save as\u2026") }));
    QCOMPARE(dialog->getCountText(), QStringLiteral("2 of 66 shortcuts"));
    const pdf::PDFAppShortcutRow* saveAs = dialog->getListView()->findRow(QStringLiteral("Save as\u2026"));
    QVERIFY(saveAs->isCapHighlighted(0));       // Ctrl
    QVERIFY(!saveAs->isCapHighlighted(1));      // Shift was not searched
    QVERIFY(saveAs->isCapHighlighted(2));       // S

    // A gray row is found as any other
    dialog->getSearchField()->setText(QStringLiteral("paste"));
    AppDocumentFixture::settle();
    QCOMPARE(H::getShownTitles(dialog), QStringList({ "Paste", "Paste at original position" }));
    QCOMPARE(dialog->getListView()->findRow(QStringLiteral("Paste"))->getShownReason(), QStringLiteral("No annotation copied"));
    QVERIFY(!dialog->getListView()->findRow(QStringLiteral("Paste"))->isCapHighlighted(0));

    const QSize size = dialog->size();
    dialog->getSearchField()->setText(QStringLiteral("watermark"));
    AppDocumentFixture::settle();
    QCOMPARE(dialog->getListView()->getRows().size(), 0);
    QCOMPARE(dialog->getCountText(), QStringLiteral("0 of 66 shortcuts"));
    QVERIFY(dialog->getEmptyState()->isVisible());
    QVERIFY(!dialog->getScrollArea()->isVisible());
    QStringList texts;
    for (const QWidget* child : dialog->getEmptyState()->findChildren<QWidget*>())
    {
        texts << child->property("text").toString() << child->accessibleName();
    }
    QVERIFY2(texts.contains(QStringLiteral("No action matches \u201Cwatermark\u201D.")), qPrintable(texts.join(QLatin1Char('|'))));
    QCOMPARE(dialog->size(), size);             // The card keeps its size while the user types

    dialog->getSearchField()->clear();
    AppDocumentFixture::settle();
    QCOMPARE(dialog->getListView()->getRows().size(), 66);
    QVERIFY(!dialog->getEmptyState()->isVisible());
}

void AppShortcutsTest::dialogKeyboard()
{
    // Every row is reached by the keyboard and says its action, keys and state to a screen reader; the list is one
    // stop of Tab
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog);
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), static_cast<QWidget*>(dialog->getSearchField()), H::timeout(5000));

    const QList<pdf::PDFAppShortcutRow*> rows = dialog->getListView()->getRows();
    QCOMPARE(rows.size(), 66);
    QTest::keyClick(dialog->getSearchField(), Qt::Key_Down);
    const QRect viewport = QRect(QPoint(0, 0), dialog->getScrollArea()->viewport()->size());
    for (int i = 0; i < rows.size(); ++i)
    {
        AppDocumentFixture::settle();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(rows[i]));
        QCOMPARE(rows[i]->accessibleName(), rows[i]->getItem().getAccessibleName());
        const QRect shown(rows[i]->mapTo(dialog->getScrollArea()->viewport(), QPoint(0, 0)), rows[i]->size());
        QVERIFY2(viewport.contains(shown), qPrintable(rows[i]->getItem().title));
        QTest::keyClick(rows[i], Qt::Key_Down);
    }

    // At the end it stays; Home and End
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(rows.last()));
    QTest::keyClick(rows.last(), Qt::Key_Home);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(rows.first()));
    QTest::keyClick(rows.first(), Qt::Key_End);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(rows.last()));
    QTest::keyClick(rows.last(), Qt::Key_Home);

    // Tab: the search, the list, the link, Close, the search
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dialog->getChangeLink()));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dialog->getCloseButton()));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dialog->getSearchField()));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(rows.first()));
}

void AppShortcutsTest::dialogChangeShortcuts()
{
    // Point 7: the link closes the dialog and shows Settings > Shortcuts
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog);
    QTest::mouseClick(dialog->getChangeLink(), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!dialog, H::timeout(5000));
    AppDocumentFixture::settle();
    pdf::PDFAppTab* current = fixture.window->getCurrentTab();
    QVERIFY(current);
    QVERIFY(current->getHistory().getCurrentEntry());
    QCOMPARE(current->getHistory().getCurrentEntry()->route.toString(), QStringLiteral("/settings/shortcuts"));
}

void AppShortcutsTest::dialogSizes()
{
    // 880 x 820 of the design; in the smallest window 720 x 480 the card is 672 x 384, the list is one column and every
    // part stays in the card
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog);
    QCOMPARE(H::Dialog::getCardSize(fixture.window), QSize(880, 820));
    dialog->reject();
    AppDocumentFixture::settle();
    QVERIFY(!dialog);

    fixture.window->resize(720, 480);
    AppDocumentFixture::settle();
    dialog = H::openDialog(tab);
    QVERIFY(dialog);
    QCOMPARE(H::Dialog::getCardSize(fixture.window), QSize(672, 384));
    QCOMPARE(dialog->getListView()->getColumnCount(), 1);
    const QRect window(QPoint(0, 0), fixture.window->size());
    for (const QWidget* part : { static_cast<QWidget*>(dialog->getSearchField()), static_cast<QWidget*>(dialog->getScrollArea()), static_cast<QWidget*>(dialog->getChangeLink()),
                                 static_cast<QWidget*>(dialog->getCloseButton()) })
    {
        const QRect rect(part->mapTo(static_cast<QWidget*>(dialog), QPoint(0, 0)), part->size());
        QVERIFY(dialog->rect().contains(rect));
        QVERIFY(!part->visibleRegion().isEmpty());
        QCOMPARE(part->visibleRegion().boundingRect().size(), part->size());
    }
    QVERIFY(dialog->getScrollArea()->height() >= 3 * pdf::PDFAppShortcutRow::HEIGHT);

    // No key cap over the text of its action, no row out of the list
    for (const pdf::PDFAppShortcutRow* row : dialog->getListView()->getRows())
    {
        QVERIFY(dialog->getListView()->rect().contains(row->geometry()));
        QVERIFY(!row->getCapRects().isEmpty());
        QVERIFY(row->rect().contains(row->getCapRects().first()));
        QVERIFY(row->rect().contains(row->getCapRects().last()));
        QCOMPARE(row->getShownTitle(), row->getItem().title);
    }
}

void AppShortcutsTest::dialogRightToLeft()
{
    // Mirrored: the keys are at the left of the action, their order in a combination stays (Ctrl first at the left)
    using H = ShortcutsTestHelper;
    const auto restore = qScopeGuard([]() { QApplication::setLayoutDirection(Qt::LeftToRight); });
    QApplication::setLayoutDirection(Qt::RightToLeft);
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog);
    const pdf::PDFAppShortcutListView* view = dialog->getListView();
    const pdf::PDFAppShortcutRow* saveAs = view->findRow(QStringLiteral("Save as\u2026"));
    QVERIFY(saveAs);
    QCOMPARE(saveAs->getCapRects().size(), 3);
    for (const QRect& cap : saveAs->getCapRects())
    {
        QVERIFY(cap.center().x() < saveAs->width() / 2);
    }
    QVERIFY(saveAs->getCapRects()[0].right() < saveAs->getCapRects()[1].left());
    QVERIFY(saveAs->getCapRects()[1].right() < saveAs->getCapRects()[2].left());
    QVERIFY(view->findRow(QStringLiteral("Save"))->x() > view->findRow(QStringLiteral("Zoom in"))->x());

    // The brackets are keys, not a text: "]" must not be painted as "[" (the bidirectional algorithm mirrors them)
    const auto paintCap = [](Qt::LayoutDirection direction, int key)
    {
        pdf::PDFAppShortcutListView list;
        list.setLayoutDirection(direction);
        H::List model;
        H::Group group;
        group.title = QStringLiteral("Keys");
        H::Item item;
        item.title = QStringLiteral("Key");
        item.sequences = { QKeySequence(key) };
        item.keys = pdf::PDFAppShortcutKeys::create(item.sequences);
        group.items = { item };
        model.groups = { group };
        list.setList(model, pdf::PDFAppShortcutMatcher(QString()), 400);
        list.resize(408, 100);
        pdf::PDFAppShortcutRow* row = list.findRow(QStringLiteral("Key"));
        if (row)
        {
            // A widget, which was never shown, gets its size with the first picture
            row->grab();
        }
        return row && !row->getCapRects().isEmpty() ? row->grab(row->getCapRects().first()).toImage() : QImage();
    };
    const QImage leftToRight = paintCap(Qt::LeftToRight, Qt::Key_BracketRight);
    QVERIFY(!leftToRight.isNull());
    QVERIFY(leftToRight != paintCap(Qt::LeftToRight, Qt::Key_BracketLeft));
    QCOMPARE(paintCap(Qt::RightToLeft, Qt::Key_BracketRight), leftToRight);
}

void AppShortcutsTest::dialogClosesWithItsTab_data()
{
    QTest::addColumn<QString>("end");

    QTest::newRow("tab") << QStringLiteral("tab");
    QTest::newRow("tab-in-refresh") << QStringLiteral("tab-in-refresh");
    QTest::newRow("tool") << QStringLiteral("tool");
    QTest::newRow("window") << QStringLiteral("window");
    QTest::newRow("other-tab") << QStringLiteral("other-tab");
}

void AppShortcutsTest::dialogClosesWithItsTab()
{
    using H = ShortcutsTestHelper;
    QFETCH(QString, end);
    std::unique_ptr<AppToolShellFixture> owner = std::make_unique<AppToolShellFixture>();
    AppToolShellFixture& fixture = *owner;
    pdf::PDFAppDocumentTab* otherTab = fixture.openDocument(1);
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writePhoto(fixture.path(QStringLiteral("photo.pdf"))));
    QVERIFY(tab && otherTab);
    QPointer<pdf::PDFDocumentToolShell> shell;
    if (end == QStringLiteral("tool"))
    {
        shell = H::openCompress(fixture, tab);
        QVERIFY(shell);
    }
    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog);

    if (end == QStringLiteral("tab"))
    {
        QVERIFY(fixture.window->closeTab(tab));
        AppDocumentFixture::settle();
        QVERIFY(!dialog);
    }
    else if (end == QStringLiteral("tab-in-refresh"))
    {
        // A refresh is queued when the tab goes
        QVERIFY(!fixture.context->getShortcuts().setShortcut(C::quit(), QString()).isError());
        QVERIFY(fixture.window->closeTab(tab));
        AppDocumentFixture::settle();
        QVERIFY(!dialog);
    }
    else if (end == QStringLiteral("tool"))
    {
        // The tool ends under the dialog: the dialog is about the document now
        QVERIFY(dialog->getList().isTool);
        QVERIFY(fixture.retire(shell.data()));
        AppDocumentFixture::settle();
        QVERIFY(!shell);
        if (dialog)
        {
            QTRY_VERIFY_WITH_TIMEOUT(!dialog || !dialog->getList().isTool, H::timeout(5000));
        }
    }
    else if (end == QStringLiteral("window"))
    {
        // The end of the application with the open dialog (a refresh is queued)
        QVERIFY(!fixture.context->getShortcuts().setShortcut(C::quit(), QString()).isError());
        owner.reset();
        QVERIFY(!dialog);
        return;
    }
    else
    {
        // Another tab closed by a program keeps the dialog of this one
        QVERIFY(fixture.window->closeTab(otherTab));
        AppDocumentFixture::settle();
        QVERIFY(dialog && dialog->isVisible());
        QCOMPARE(dialog->getTab(), static_cast<pdf::PDFAppTab*>(tab));
        dialog->reject();
        AppDocumentFixture::settle();
        QVERIFY(!dialog);
    }

    // The window works on: a new dialog of another tab
    QVERIFY(fixture.window);
    if (dialog)
    {
        dialog->reject();
        AppDocumentFixture::settle();
    }
    pdf::PDFAppDocumentTab* next = fixture.openDocument(2);
    QVERIFY(next);
    dialog = H::openDialog(next);
    QVERIFY(dialog && dialog->getListView()->findRow(QStringLiteral("Save")));
}

void AppShortcutsTest::buttonOfDocumentToolbar()
{
    // Directly left of the pointer mode button, its tooltip has the key of the user; in a narrow window it goes with
    // the zoom group, the page navigation is not hidden sooner than the zoom
    using H = ShortcutsTestHelper;
    AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, AppDocumentSamples::simple(fixture.folder(), QStringLiteral("report"), 3));
    QVERIFY(tab);
    pdf::PDFAppDocumentToolbar* toolbar = tab->getView()->getToolbar();
    QToolButton* button = toolbar->getCommandButton(C::shortcuts());
    QVERIFY(button && button->isVisible());
    const int buttonRight = button->mapTo(toolbar, QPoint(button->width(), 0)).x();
    const int selectLeft = toolbar->getSelectButton()->mapTo(toolbar, QPoint(0, 0)).x();
    QCOMPARE(selectLeft - buttonRight, 8);
    QVERIFY(button->toolTip().contains(QStringLiteral("Keyboard shortcuts")));
    QVERIFY(button->toolTip().contains(QStringLiteral("Ctrl+/")));
    QVERIFY(H::setShortcut(fixture, C::shortcuts(), QStringLiteral("Ctrl+Alt+K")));
    QVERIFY2(button->toolTip().contains(QStringLiteral("Ctrl+Alt+K")), qPrintable(button->toolTip()));
    QVERIFY(!button->toolTip().contains(QStringLiteral("Ctrl+/")));
    QCOMPARE(H::getKeys(H::List::create(tab), C::shortcuts()), QStringLiteral("Ctrl+Alt+K"));

    bool wasHidden = false;
    for (int width = 1440; width >= 720; width -= 12)
    {
        fixture.window->resize(width, 700);
        AppDocumentFixture::settle();
        const bool isZoomShown = toolbar->getZoomField()->isVisible();
        QVERIFY2(button->isVisible() == isZoomShown, qPrintable(QString::number(width)));
        QVERIFY2(toolbar->getPageField()->isVisible() || !isZoomShown, qPrintable(QString::number(width)));
        QVERIFY(toolbar->getSelectButton()->isVisible());
        wasHidden = wasHidden || !isZoomShown;
    }
    QVERIFY(wasHidden);
}

void AppShortcutsTest::buttonOfToolToolbar()
{
    // Directly left of Tutorial. Point 8 (owner): in a narrow toolbar Tutorial becomes an icon, before any button of the
    // tool loses its text - also in Edit Content, whose own buttons went first
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture(QSize(1920, 900));
    pdf::PDFDocumentToolShell* shell = nullptr;
    QVERIFY(H::openEditContent(fixture, nullptr, &shell));
    pdf::PDFAppToolToolbar* toolbar = shell->getToolbar();
    QToolButton* button = toolbar->getShortcutsButton();
    QToolButton* tutorial = toolbar->getTutorialButton();
    QVERIFY(button && button->isVisible() && tutorial->isVisible());
    QVERIFY(button->toolTip().contains(QStringLiteral("Ctrl+/")));
    QVERIFY(button->mapTo(toolbar, QPoint(button->width(), 0)).x() <= tutorial->mapTo(toolbar, QPoint(0, 0)).x());
    for (const QToolButton* other : toolbar->findChildren<QToolButton*>())
    {
        const int x = other->mapTo(toolbar, QPoint(0, 0)).x();
        QVERIFY(!other->isVisible() || other == button || other == tutorial || x <= button->mapTo(toolbar, QPoint(0, 0)).x() || x >= tutorial->mapTo(toolbar, QPoint(0, 0)).x());
    }

    // The buttons of the tool with a text at the full width
    const auto hasText = [](const QToolButton* toolButton) { return toolButton->toolButtonStyle() != Qt::ToolButtonIconOnly && !toolButton->text().isEmpty(); };
    QVERIFY(hasText(tutorial));
    std::vector<QToolButton*> textButtons;
    for (QToolButton* other : toolbar->findChildren<QToolButton*>())
    {
        if (other != tutorial && other->isVisible() && hasText(other))
        {
            textButtons.push_back(other);
        }
    }
    QVERIFY(!textButtons.empty());
    bool isTutorialIcon = false;
    bool isSomeTextLost = false;
    bool isOnlyTutorialHidden = false;
    for (int width = 1920; width >= 720; width -= 8)
    {
        fixture.window->resize(width, 900);
        AppDocumentFixture::settle();
        isTutorialIcon = !tutorial->isVisible() || !hasText(tutorial);

        // The disabled Tutorial goes before the button of the shortcuts
        QVERIFY2(button->isVisible() || !tutorial->isVisible(), qPrintable(QString::number(width)));
        isOnlyTutorialHidden = isOnlyTutorialHidden || (button->isVisible() && !tutorial->isVisible());
        for (const QToolButton* other : textButtons)
        {
            const bool isTextLost = !other->isVisible() || !hasText(other);
            QVERIFY2(!isTextLost || isTutorialIcon, qPrintable(QStringLiteral("%1: %2").arg(width).arg(other->text())));
            isSomeTextLost = isSomeTextLost || isTextLost;
        }
    }
    QVERIFY(isTutorialIcon && isSomeTextLost && isOnlyTutorialHidden);

    // The dialog of the tool from its button
    fixture.window->resize(1920, 900);
    AppDocumentFixture::settle();
    QTest::mouseClick(button, Qt::LeftButton);
    AppDocumentFixture::settle();
    QPointer<H::Dialog> dialog = H::findDialog(fixture.window);
    QVERIFY(dialog);
    QCOMPARE(dialog->getList().title, QStringLiteral("Edit Content"));
    QVERIFY(!dialog->getListView()->getToolCardRect().isEmpty());
}

void AppShortcutsTest::compressList()
{
    // The frame shortcuts-dialog-tool: the fixed keys of Compress first, then what works in it; hidden is what never works
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writePhoto(fixture.path(QStringLiteral("photo.pdf"))));
    QVERIFY(tab);
    QVERIFY(H::openCompress(fixture, tab));

    const H::List list = H::List::create(tab);
    QVERIFY(list.isTool);
    QCOMPARE(list.title, QStringLiteral("Compress"));
    QCOMPARE(H::getTitles(list.toolGroups), QStringList({ "In the tool", "On the blue line" }));
    QCOMPARE(H::getRows(list.toolGroups, QStringLiteral("In the tool")), QStringList({ "Compress | Ctrl+Enter", "Close the tool | Esc" }));
    QCOMPARE(H::getRows(list.toolGroups, QStringLiteral("On the blue line")),
             QStringList({ "Move the line | Left or Right", "Move the line by one pixel | Shift+Left or Shift+Right", "Show the whole page after | Home", "Show the whole page before | End" }));
    QCOMPARE(H::findGroup(list.toolGroups, QStringLiteral("On the blue line"))->note, QStringLiteral("Go to its handle by Tab"));
    QVERIFY(H::getGrayToolRows(list).empty());

    QCOMPARE(H::getTitles(list.groups), QStringList({ "Document", "View", "Page", "Window and navigation" }));
    QCOMPARE(H::findGroup(list.groups, QStringLiteral("Document"))->items.size(), size_t(14));
    QCOMPARE(H::findGroup(list.groups, QStringLiteral("View"))->items.size(), size_t(11));
    QCOMPARE(H::findGroup(list.groups, QStringLiteral("Page"))->items.size(), size_t(11));
    QCOMPARE(H::findGroup(list.groups, QStringLiteral("Window and navigation"))->items.size(), size_t(12));
    QCOMPARE(list.getCount(), 54);
    for (const QString& id : { C::fullScreen(), C::goToPage(), C::annotateHighlight(), C::annotateUnderline(), C::cut(), C::paste(), C::pasteInPlace(), C::deleteSelection(), C::annotationProperties(), C::outlineRename() })
    {
        QCOMPARE(H::getReason(list, id), QStringLiteral("not listed"));
    }
    QCOMPARE(H::getReason(list, C::redo()), QStringLiteral("Nothing to redo"));
    QCOMPARE(H::getReason(list, C::findNext()), QStringLiteral("Search for a text first"));
    QCOMPARE(H::getReason(list, C::copy()), QStringLiteral("Select text or an annotation first"));
}

void AppShortcutsTest::compressKeys()
{
    // Each listed key of Compress, sent to the real tool, does what its title says
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writePhoto(fixture.path(QStringLiteral("photo.pdf"))));
    QVERIFY(tab);
    QPointer<pdf::PDFDocumentToolShell> shell = H::openCompress(fixture, tab);
    QVERIFY(shell);
    pdf::PDFAppToolBeforeAfterOverlay* overlay = tab->getView()->findChild<pdf::PDFAppToolBeforeAfterOverlay*>();
    QVERIFY(overlay && overlay->hasResult() && overlay->isVisible());
    fixture.window->activateWindow();
    overlay->setFocus(Qt::TabFocusReason);
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), static_cast<QWidget*>(overlay), H::timeout(5000));

    const auto getShift = [overlay](const QKeySequence& sequence)
    {
        const int position = overlay->getLinePosition();
        H::press(overlay, sequence);
        return overlay->getLinePosition() - position;
    };
    const int width = overlay->parentWidget()->width();
    std::map<QString, std::function<void(const QKeySequence&)>> checks;
    checks[QStringLiteral("Move the line")] = [&](const QKeySequence& sequence)
    {
        const int shift = getShift(sequence);
        QVERIFY(sequence[0].key() == Qt::Key_Left ? shift < -1 : shift > 1);
    };
    checks[QStringLiteral("Move the line by one pixel")] = [&](const QKeySequence& sequence) { QCOMPARE(getShift(sequence), sequence[0].key() == Qt::Key_Left ? -1 : 1); };
    checks[QStringLiteral("Show the whole page after")] = [&](const QKeySequence& sequence)
    {
        // The part before is at the left of the line
        getShift(sequence);
        QVERIFY(overlay->getLinePosition() < width / 20);
    };
    checks[QStringLiteral("Show the whole page before")] = [&](const QKeySequence& sequence)
    {
        getShift(sequence);
        QVERIFY(overlay->getLinePosition() > width - width / 20);
    };
    const auto focusTool = [&]()
    {
        shell = AppToolShellFixture::getShell(tab);
        if (!shell)
        {
            // The dialog of the result ended the tool
            shell = H::openCompress(fixture, tab);
        }
        QVERIFY(shell);
        QVERIFY(H::focus(fixture, AppDocumentFixture::canvasWidget(tab->getView())));
    };
    checks[QStringLiteral("Compress")] = [&](const QKeySequence& sequence)
    {
        focusTool();
        H::press(QApplication::focusWidget(), sequence);
        QPointer<pdf::PDFAppToolResultDialog> dialog = AppToolShellFixture::waitForWidget<pdf::PDFAppToolResultDialog>();
        QVERIFY(dialog);
        dialog->reject();
        QTRY_VERIFY_WITH_TIMEOUT(!dialog || !dialog->isVisible(), H::timeout(5000));
        AppDocumentFixture::settle();
    };
    checks[QStringLiteral("Close the tool")] = [&](const QKeySequence& sequence)
    {
        focusTool();
        H::press(QApplication::focusWidget(), sequence);
        QTRY_VERIFY_WITH_TIMEOUT(!shell, H::timeout(5000));
    };

    const QString error = pdftest::ToolKeysTester::run(shell->getKeyGroups(), checks, { QStringLiteral("Compress"), QStringLiteral("Close the tool") });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void AppShortcutsTest::editContentList()
{
    // The frame shortcuts-dialog-tool-many: one object selected, the tab Objects (without Quit removed 72 shortcuts)
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    H::Context* context = H::openEditContent(fixture, &tab);
    QVERIFY(context);
    context->getSelection()->setNodes({ H::findNodes(context, H::Kind::Path)[1] });
    AppDocumentFixture::settle();

    const H::List list = H::List::create(tab);
    QVERIFY(list.isTool);
    QCOMPARE(list.title, QStringLiteral("Edit Content"));
    QCOMPARE(H::getTitles(list.toolGroups), QStringList({ "Tools", "On the page", "Arrange", "In the tool", "In the Structure tab" }));
    QCOMPARE(H::getRows(list.toolGroups, QStringLiteral("Tools")),
             QStringList({ "Select | V", "Text | T", "Image | I", "Rectangle | R", "Ellipse | E", "Line | L", "Pen | N", "Freehand | F", "Clipping Path | C", "Preview | P" }));
    QCOMPARE(H::getRows(list.toolGroups, QStringLiteral("On the page")),
             QStringList({ "Next object | Tab", "Previous object | Shift+Tab", "Move by 1 pt | Arrows", "Move by 10 pt | Shift+Arrows", "Edit the object | Enter", QStringLiteral("Finish \u00B7 deselect | Esc"),
                           "Open the menu of the selection | Shift+F10" }));
    QCOMPARE(H::getRows(list.toolGroups, QStringLiteral("Arrange")),
             QStringList({ "Bring to Front | Ctrl+Shift+]", "Bring Forward | Ctrl+]", "Send Backward | Ctrl+[", "Send to Back | Ctrl+Shift+[", "Group | Ctrl+Alt+G", "Ungroup | Ctrl+Alt+Shift+G", "Hide | Ctrl+Alt+H",
                           "Lock | Ctrl+Alt+L", "Duplicate | Ctrl+Shift+D" }));
    QCOMPARE(H::getRows(list.toolGroups, QStringLiteral("In the tool")),
             QStringList({ "Apply Changes | Ctrl+Enter", "Next pane | F6", "Previous pane | Shift+F6", "Rulers | Ctrl+R", "Grid | Ctrl+'" }));
    QCOMPARE(H::getRows(list.toolGroups, QStringLiteral("In the Structure tab")),
             QStringList({ "Remove the selected tags | Del", "Move the tag up | Alt+Up", "Move the tag down | Alt+Down", "Move the tag out of its parent | Alt+Shift+Left",
                           "Move the tag into the tag above it | Alt+Shift+Right" }));

    QCOMPARE(H::getTitles(list.groups), QStringList({ "Document", "View", "Page", "Window and navigation" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("Document")),
             QStringList({ "Save | Ctrl+S", QStringLiteral("Save as\u2026 | Ctrl+Shift+S"), QStringLiteral("Print\u2026 | Ctrl+P"), "Document properties | Ctrl+D", "Undo | Ctrl+Z", "Redo | Ctrl+Y",
                           "Find in document | Ctrl+F", QStringLiteral("Go to page\u2026 | Ctrl+G"), "Rendering issues | Ctrl+E" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("View")), QStringList({ "Zoom in | Ctrl++", "Zoom out | Ctrl+-", "Actual size | Ctrl+0", "Show sidebar | F4" }));
    QCOMPARE(H::getRows(list.groups, QStringLiteral("Page")),
             QStringList({ "Copy | Ctrl+C", "Cut | Ctrl+X", "Paste | Ctrl+V", "Paste at original position | Ctrl+Shift+V", "Delete | Del", "Select all | Ctrl+A", "First page | Home", "Last page | End",
                           "Next page | PgDown", "Previous page | PgUp", "Fit width | W", "Fit height | H" }));
    QCOMPARE(list.getCount(), 73);
}

void AppShortcutsTest::editContentReasons()
{
    // The table of the reasons of Edit Content and their change with the selection, a tool, Preview
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    H::Context* context = H::openEditContent(fixture, &tab);
    QVERIFY(context);
    const std::vector<pdf::PDFContentNodeReference> paths = H::findNodes(context, H::Kind::Path);
    QCOMPARE(paths.size(), size_t(3));
    const QString structure = QStringLiteral("Open the tab first");
    const std::map<QString, QString> structureRows = { { "Remove the selected tags", structure }, { "Move the tag up", structure }, { "Move the tag down", structure },
                                                       { "Move the tag out of its parent", structure }, { "Move the tag into the tag above it", structure } };
    const auto getExpected = [&structureRows](std::map<QString, QString> rows)
    {
        rows.insert(structureRows.begin(), structureRows.end());
        return rows;
    };

    // Nothing selected
    const QString object = QStringLiteral("Select an object first");
    H::List list = H::List::create(tab);
    QCOMPARE(H::getGrayToolRows(list),
             getExpected({ { "Move by 1 pt", object }, { "Move by 10 pt", object }, { "Edit the object", object }, { "Bring to Front", object }, { "Bring Forward", object }, { "Send Backward", object },
                           { "Send to Back", object }, { "Group", "Select two or more objects" }, { "Ungroup", "Select a group first" }, { "Hide", object }, { "Lock", object }, { "Duplicate", object },
                           { "Apply Changes", "No changes to apply" } }));
    QCOMPARE(H::getReason(list, C::copy()), object);
    QCOMPARE(H::getReason(list, C::cut()), object);
    QCOMPARE(H::getReason(list, C::deleteSelection()), object);
    QCOMPARE(H::getReason(list, C::paste()), QStringLiteral("Nothing to paste"));
    QCOMPARE(H::getReason(list, C::undo()), QStringLiteral("Nothing to undo"));
    QCOMPARE(H::getReason(list, C::goToPage()), QStringLiteral("The document has one page"));
    QCOMPARE(H::getReason(list, C::nextPage()), QStringLiteral("This is the last page"));
    QCOMPARE(H::getReason(list, C::previousPage()), QStringLiteral("This is the first page"));
    QCOMPARE(H::findGroup(list.toolGroups, QStringLiteral("In the Structure tab"))->note, structure);
    QVERIFY(H::getRows(list.toolGroups, QStringLiteral("In the tool")).contains(QStringLiteral("Close the tool | Esc")));

    // The last painted rectangle: it is in front already
    context->getSelection()->setNodes({ paths[2] });
    AppDocumentFixture::settle();
    list = H::List::create(tab);
    QCOMPARE(H::getGrayToolRows(list),
             getExpected({ { "Bring to Front", "Already in front" }, { "Bring Forward", "Already in front" }, { "Group", "Select two or more objects" }, { "Ungroup", "Select a group first" },
                           { "Apply Changes", "No changes to apply" } }));
    QCOMPARE(H::getReason(list, C::copy()), QStringLiteral("available"));

    // Two of them
    context->getSelection()->setNodes({ paths[0], paths[1] });
    AppDocumentFixture::settle();
    std::map<QString, QString> gray = H::getGrayToolRows(H::List::create(tab));
    QCOMPARE(gray.count(QStringLiteral("Group")), size_t(0));
    QCOMPARE(gray[QStringLiteral("Edit the object")], QStringLiteral("Select one object"));

    // Another tool: the arrows do not move there
    context->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::SHAPE_RECTANGLE));
    AppDocumentFixture::settle();
    gray = H::getGrayToolRows(H::List::create(tab));
    QCOMPARE(gray[QStringLiteral("Move by 1 pt")], QStringLiteral("Choose the tool Select first"));

    // Preview pauses the editing, P and the view stay
    context->setPreviewActive(true);
    AppDocumentFixture::settle();
    list = H::List::create(tab);
    gray = H::getGrayToolRows(list);
    for (const QString& title : { QStringLiteral("Rectangle"), QStringLiteral("Move by 1 pt"), QStringLiteral("Group"), QStringLiteral("Duplicate") })
    {
        QCOMPARE(gray[title], QStringLiteral("Turn off Preview first"));
    }
    QCOMPARE(gray.count(QStringLiteral("Preview")), size_t(0));
    QCOMPARE(gray.count(QStringLiteral("Next pane")), size_t(0));
    QCOMPARE(H::getReason(list, C::zoomIn()), QStringLiteral("available"));
}

void AppShortcutsTest::editContentKeys()
{
    // Each listed key of Edit Content, sent to the view of the tool, does what its title says
    using H = ShortcutsTestHelper;
    using Tools = pdf::PDFAppEditContentToolIds;
    using Options = pdf::PDFAppEditContentOptions;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    pdf::PDFDocumentToolShell* openedShell = nullptr;
    H::Context* context = H::openEditContent(fixture, &tab, &openedShell);
    QVERIFY(context);
    QPointer<pdf::PDFDocumentToolShell> shell = openedShell;
    pdf::PDFAppEditContentView* view = context->getView();
    fixture.window->activateWindow();
    view->setFocus();
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), static_cast<QWidget*>(view), H::timeout(5000));

    // The tool Image asks for a file
    int imageRequests = 0;
    pdf::PDFAppFileDialogs::setOpenFilesHandler([&imageRequests](QWidget*, const QString&) { ++imageRequests; return QStringList(); });
    const auto restore = qScopeGuard([]() { pdf::PDFAppFileDialogs::setOpenFilesHandler(nullptr); });

    const auto getPaths = [context]() { return H::findNodes(context, H::Kind::Path); };
    const auto select = [context, view](const std::vector<pdf::PDFContentNodeReference>& nodes)
    {
        context->getToolController()->activateSelectTool();
        context->getSelection()->setNodes(nodes);
        view->setFocus();
        AppDocumentFixture::settle();
    };
    const auto press = [view](const QKeySequence& sequence) { H::press(view, sequence); };
    const auto getTool = [context]() { return context->getToolController()->getActiveToolId(); };
    const auto getSelected = [context]() { return context->getSelection()->getNodes(); };

    using Check = std::function<void(const QKeySequence&)>;
    std::map<QString, Check> checks;
    for (const auto& [title, id] : std::map<QString, const char*>{ { "Text", Tools::TEXT }, { "Rectangle", Tools::SHAPE_RECTANGLE }, { "Ellipse", Tools::SHAPE_ELLIPSE }, { "Line", Tools::SHAPE_LINE },
                                                                   { "Pen", Tools::PEN }, { "Freehand", Tools::FREEHAND }, { "Clipping Path", Tools::CLIPPING_PATH } })
    {
        const QString toolId = QString::fromLatin1(id);
        checks[title] = [&, toolId](const QKeySequence& sequence)
        {
            select({});
            QVERIFY(getTool() != toolId);
            press(sequence);
            QCOMPARE(getTool(), toolId);
        };
    }
    checks[QStringLiteral("Select")] = [&](const QKeySequence& sequence)
    {
        context->getToolController()->activateTool(QString::fromLatin1(Tools::SHAPE_ELLIPSE));
        view->setFocus();
        press(sequence);
        QCOMPARE(getTool(), QString::fromLatin1(Tools::SELECT));
    };
    checks[QStringLiteral("Image")] = [&](const QKeySequence& sequence)
    {
        select({});
        press(sequence);
        QTRY_COMPARE_WITH_TIMEOUT(imageRequests, 1, H::timeout(5000));
    };
    checks[QStringLiteral("Preview")] = [&](const QKeySequence& sequence)
    {
        select({});
        press(sequence);
        QVERIFY(context->isPreviewActive());
        press(sequence);
        QVERIFY(!context->isPreviewActive());
    };

    // On the page
    checks[QStringLiteral("Next object")] = [&](const QKeySequence& sequence)
    {
        select({ getPaths()[0] });
        press(sequence);
        QVERIFY(getSelected() == std::vector<pdf::PDFContentNodeReference>({ getPaths()[1] }));
    };
    checks[QStringLiteral("Previous object")] = [&](const QKeySequence& sequence)
    {
        select({ getPaths()[1] });
        press(sequence);
        QVERIFY(getSelected() == std::vector<pdf::PDFContentNodeReference>({ getPaths()[0] }));
    };
    const auto checkMove = [&](const QKeySequence& sequence, int distance)
    {
        select({ getPaths()[1] });
        const QPointF before = H::getPosition(context, getPaths()[1]);
        press(sequence);
        const std::map<int, QPointF> directions = { { Qt::Key_Left, { -1, 0 } }, { Qt::Key_Right, { 1, 0 } }, { Qt::Key_Up, { 0, 1 } }, { Qt::Key_Down, { 0, -1 } } };
        QTRY_COMPARE_WITH_TIMEOUT(H::getPosition(context, getPaths()[1]) - before, directions.at(sequence[0].key()) * distance, H::timeout(5000));
    };
    checks[QStringLiteral("Move by 1 pt")] = [&](const QKeySequence& sequence) { checkMove(sequence, 1); };
    checks[QStringLiteral("Move by 10 pt")] = [&](const QKeySequence& sequence) { checkMove(sequence, 10); };
    checks[QStringLiteral("Edit the object")] = [&](const QKeySequence& sequence)
    {
        // A path is edited by its nodes
        select({ getPaths()[1] });
        press(sequence);
        QCOMPARE(getTool(), QString::fromLatin1(Tools::NODES));
    };
    checks[QStringLiteral("Finish \u00B7 deselect")] = [&](const QKeySequence& sequence)
    {
        select({ getPaths()[1] });
        press(sequence);
        QVERIFY(getSelected().empty());
        QVERIFY(shell);
    };
    checks[QStringLiteral("Open the menu of the selection")] = [&](const QKeySequence& sequence)
    {
        // The window system makes the event of the menu from the key (the offscreen platform does not)
        QCOMPARE(sequence, QKeySequence(Qt::SHIFT | Qt::Key_F10));
        select({ getPaths()[1] });
        QContextMenuEvent event(QContextMenuEvent::Keyboard, view->rect().center(), view->mapToGlobal(view->rect().center()));
        QApplication::sendEvent(view, &event);
        QTRY_VERIFY_WITH_TIMEOUT(QApplication::activePopupWidget(), H::timeout(5000));
        QApplication::activePopupWidget()->close();
        AppDocumentFixture::settle();
        fixture.window->activateWindow();
    };

    // Arrange: the order of the painting of the rectangles at x = 20, 80 and 140 (each check starts from it)
    const auto checkOrder = [&](const QKeySequence& sequence, int index, const QList<int>& expected)
    {
        QCOMPARE(H::getPaintOrder(context), QList<int>({ 20, 80, 140 }));
        select({ getPaths()[index] });
        press(sequence);
        QTRY_COMPARE_WITH_TIMEOUT(H::getPaintOrder(context), expected, H::timeout(5000));
        press(QKeySequence(Qt::CTRL | Qt::Key_Z));
        QTRY_COMPARE_WITH_TIMEOUT(H::getPaintOrder(context), QList<int>({ 20, 80, 140 }), H::timeout(5000));
    };
    checks[QStringLiteral("Bring to Front")] = [&](const QKeySequence& sequence) { checkOrder(sequence, 0, { 80, 140, 20 }); };
    checks[QStringLiteral("Bring Forward")] = [&](const QKeySequence& sequence) { checkOrder(sequence, 0, { 80, 20, 140 }); };
    checks[QStringLiteral("Send Backward")] = [&](const QKeySequence& sequence) { checkOrder(sequence, 2, { 20, 140, 80 }); };
    checks[QStringLiteral("Send to Back")] = [&](const QKeySequence& sequence) { checkOrder(sequence, 2, { 140, 20, 80 }); };
    checks[QStringLiteral("Group")] = [&](const QKeySequence& sequence)
    {
        const size_t groups = H::findNodes(context, H::Kind::Group).size();
        select({ getPaths()[0], getPaths()[1] });
        press(sequence);
        QTRY_COMPARE_WITH_TIMEOUT(H::findNodes(context, H::Kind::Group).size(), groups + 1, H::timeout(5000));
        QCOMPARE(getPaths().size(), size_t(3));
    };
    checks[QStringLiteral("Ungroup")] = [&](const QKeySequence& sequence)
    {
        // The group of the row before
        const std::vector<pdf::PDFContentNodeReference> groups = H::findNodes(context, H::Kind::Group);
        QVERIFY(!groups.empty());
        select({ groups.front() });
        press(sequence);
        QTRY_COMPARE_WITH_TIMEOUT(H::findNodes(context, H::Kind::Group).size(), groups.size() - 1, H::timeout(5000));
        QCOMPARE(getPaths().size(), size_t(3));
    };
    checks[QStringLiteral("Hide")] = [&](const QKeySequence& sequence)
    {
        const pdf::PDFContentNodeReference node = getPaths()[1];
        select({ node });
        press(sequence);
        QTRY_VERIFY_WITH_TIMEOUT(context->getSession()->isNodeHidden(node), H::timeout(5000));
        context->getSession()->setNodeHidden(node, false);
        AppDocumentFixture::settle();
    };
    checks[QStringLiteral("Lock")] = [&](const QKeySequence& sequence)
    {
        const pdf::PDFContentNodeReference node = getPaths()[1];
        select({ node });
        press(sequence);
        QTRY_VERIFY_WITH_TIMEOUT(context->getSession()->isNodeLocked(node), H::timeout(5000));
        context->getSession()->setNodeLocked(node, false);
        AppDocumentFixture::settle();
    };
    checks[QStringLiteral("Duplicate")] = [&](const QKeySequence& sequence)
    {
        const size_t count = getPaths().size();
        select({ getPaths()[1] });
        press(sequence);
        QTRY_COMPARE_WITH_TIMEOUT(getPaths().size(), count + 1, H::timeout(5000));
    };

    // In the tool
    const auto checkOption = [&](const QKeySequence& sequence, const char* option)
    {
        const bool isShown = context->getOptions()->getBool(QString::fromLatin1(option));
        press(sequence);
        QTRY_COMPARE_WITH_TIMEOUT(context->getOptions()->getBool(QString::fromLatin1(option)), !isShown, H::timeout(5000));
    };
    checks[QStringLiteral("Rulers")] = [&](const QKeySequence& sequence) { checkOption(sequence, Options::SHOW_RULERS); };
    checks[QStringLiteral("Grid")] = [&](const QKeySequence& sequence) { checkOption(sequence, Options::SHOW_GRID); };
    const auto getRegion = [&]()
    {
        const std::vector<QWidget*> regions = qobject_cast<pdf::PDFAppToolGUIContent*>(shell->getGUI())->getKeyboard()->getRegions();
        for (size_t i = 0; i < regions.size(); ++i)
        {
            if (regions[i] == QApplication::focusWidget() || regions[i]->isAncestorOf(QApplication::focusWidget()))
            {
                return int(i);
            }
        }
        return -1;
    };
    // The toolbar, the left panel, the canvas, the right panel
    checks[QStringLiteral("Next pane")] = [&](const QKeySequence& sequence)
    {
        select({});
        QCOMPARE(getRegion(), 2);
        press(sequence);
        QCOMPARE(getRegion(), 3);
    };
    checks[QStringLiteral("Previous pane")] = [&](const QKeySequence& sequence)
    {
        select({});
        press(sequence);
        QCOMPARE(getRegion(), 1);
    };
    checks[QStringLiteral("Apply Changes")] = [&](const QKeySequence& sequence)
    {
        // The changes are written and the dialog of the result asks, where they go: into the document
        select({});
        QVERIFY(H::focus(fixture, view));
        const pdf::PDFDocumentPointer before = tab->getDocument()->getDocument();
        press(sequence);
        QPointer<pdf::PDFAppToolResultDialog> dialog = AppToolShellFixture::waitForWidget<pdf::PDFAppToolResultDialog>();
        QVERIFY(dialog);
        if (sequence[0].key() == Qt::Key_Return)
        {
            // Back to the tool for the Enter of the keypad: the question of the discarded changes is not confirmed
            dialog->reject();
            QTRY_VERIFY_WITH_TIMEOUT(!dialog && shell && shell->getCloseQuestion(), H::timeout(5000));
            shell->getCloseQuestion()->reject();
            QTRY_VERIFY_WITH_TIMEOUT(!shell->getCloseQuestion(), H::timeout(5000));
            return;
        }
        QTest::mouseClick(dialog->getConfirmButton(), Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->getDocument() != before, H::timeout(20000));
        QTRY_VERIFY_WITH_TIMEOUT(!shell, H::timeout(20000));
    };

    // The list of the tool with one object selected; Apply Changes comes last (it ends the tool). The keys of the tab
    // Structure need a tagged document: UnitTestsAppToolContentStructure.
    select({ getPaths()[1] });
    const QString error = pdftest::ToolKeysTester::run(shell->getKeyGroups(), checks, { QStringLiteral("Apply Changes") }, { QStringLiteral("In the Structure tab") });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void AppShortcutsTest::editContentKeysOfTools()
{
    // The keys of the active tool (tool-edit-content.md: Pen, the nodes of a path, a new text by Enter) stand in place of
    // what Select does by the same keys, and do what they say
    using H = ShortcutsTestHelper;
    using Tools = pdf::PDFAppEditContentToolIds;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    H::Context* context = H::openEditContent(fixture, &tab);
    QVERIFY(context);
    pdf::PDFAppEditContentView* view = context->getView();
    QVERIFY(H::focus(fixture, view));

    const auto getRows = [tab]() { return H::getRows(H::List::create(tab).toolGroups, QStringLiteral("On the page")); };
    const auto getReason = [tab](const QString& title)
    {
        const std::map<QString, QString> rows = H::getGrayToolRows(H::List::create(tab));
        const auto it = rows.find(title);
        return it != rows.end() ? it->second : QString();
    };
    const auto getSteps = [context]() { return int(context->getSession()->getUndoStack()->getPosition()); };
    const auto activate = [context, view](const char* id)
    {
        context->getToolController()->activateSelectTool();
        context->getSelection()->setNodes({});
        context->getToolController()->activateTool(QString::fromLatin1(id));
        view->setFocus();
        AppDocumentFixture::settle();
    };

    // A shape: one step more, one rectangle more
    activate(Tools::SHAPE_RECTANGLE);
    QCOMPARE(getRows().first(), QStringLiteral("Place the shape in the middle of the view | Enter"));
    QVERIFY(!getRows().contains(QStringLiteral("Edit the object | Enter")));
    QVERIFY(getReason(QStringLiteral("Place the shape in the middle of the view")).isEmpty());
    const size_t paths = H::findNodes(context, H::Kind::Path).size();
    H::press(view, QKeySequence(Qt::Key_Return));
    QTRY_COMPARE_WITH_TIMEOUT(H::findNodes(context, H::Kind::Path).size(), paths + 1, H::timeout(5000));

    // The pen: gray before the first node
    activate(Tools::PEN);
    QCOMPARE(getRows().mid(0, 2), QStringList({ "Finish the path | Enter", "Remove the last node | Backspace" }));
    QCOMPARE(getReason(QStringLiteral("Finish the path")), QStringLiteral("Draw a path first"));
    QCOMPARE(getReason(QStringLiteral("Remove the last node")), QStringLiteral("Draw a path first"));
    const QPoint center = view->viewport()->rect().center();
    for (const QPoint& offset : { QPoint(-60, 0), QPoint(0, 60), QPoint(60, 0) })
    {
        QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, center + offset);
        QTest::qWait(QApplication::doubleClickInterval() + 50);
    }
    QVERIFY(getReason(QStringLiteral("Finish the path")).isEmpty());
    QVERIFY(getReason(QStringLiteral("Remove the last node")).isEmpty());
    const int penSteps = getSteps();
    H::press(view, QKeySequence(Qt::Key_Backspace));
    QCOMPARE(getSteps(), penSteps + 1);
    QVERIFY(getReason(QStringLiteral("Finish the path")).isEmpty());
    H::press(view, QKeySequence(Qt::Key_Return));
    // The path is finished: the creation tool returns to Select, whose keys are listed again
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Tools::SELECT));
    QCOMPARE(H::findNodes(context, H::Kind::Path).size(), paths + 2);
    QVERIFY(getRows().contains(QStringLiteral("Edit the object | Enter")));

    // The nodes of a path: Tab chooses one, the arrows move it, Delete removes it (and the command Delete has no key here)
    context->getToolController()->activateSelectTool();
    context->getSelection()->setNodes({ H::findNodes(context, H::Kind::Path)[1] });
    view->setFocus();
    AppDocumentFixture::settle();
    H::press(view, QKeySequence(Qt::Key_Return));
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Tools::NODES));
    QCOMPARE(getRows().mid(0, 5), QStringList({ "Next node | Tab", "Previous node | Shift+Tab", "Move the nodes by 1 pt | Arrows", "Move the nodes by 10 pt | Shift+Arrows", "Remove the nodes | Del or Backspace" }));
    QCOMPARE(H::getKeys(H::List::create(tab), C::deleteSelection()), QStringLiteral("not listed"));
    QCOMPARE(getReason(QStringLiteral("Move the nodes by 1 pt")), QStringLiteral("Select a node first"));
    const auto getSelectedNodes = [context]()
    {
        const pdf::PDFAppEditContentNodeTool* tool = dynamic_cast<const pdf::PDFAppEditContentNodeTool*>(context->getToolController()->getActiveTool());
        return tool ? tool->getSelectedNodes() : std::set<size_t>();
    };
    H::press(view, QKeySequence(Qt::Key_Tab));
    QCOMPARE(getSelectedNodes().size(), size_t(1));
    const std::set<size_t> firstNode = getSelectedNodes();
    H::press(view, QKeySequence(Qt::Key_Tab));
    QVERIFY(getSelectedNodes().size() == 1 && getSelectedNodes() != firstNode);
    H::press(view, QKeySequence(Qt::SHIFT | Qt::Key_Tab));
    QVERIFY(getSelectedNodes() == firstNode);
    QVERIFY(getReason(QStringLiteral("Move the nodes by 1 pt")).isEmpty());
    const auto getBox = [context]() { return pdf::PDFAppEditContentGeometryHelper::getPageBoundingBox(context, H::findNodes(context, H::Kind::Path)[1]); };
    const QRectF before = getBox();
    H::press(view, QKeySequence(Qt::SHIFT | Qt::Key_Down));
    H::press(view, QKeySequence(Qt::SHIFT | Qt::Key_Left));
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(getBox().width() - before.width()) > 9.0 || qAbs(getBox().height() - before.height()) > 9.0, H::timeout(5000));
    const int nodeSteps = getSteps();
    H::press(view, QKeySequence(Qt::Key_Delete));
    QTRY_COMPARE_WITH_TIMEOUT(getSteps(), nodeSteps + 1, H::timeout(5000));
    QCOMPARE(H::findNodes(context, H::Kind::Path).size(), paths + 2);

    // Text: Enter starts a text; until it ends, the letters are typed and not the keys of the tools
    activate(Tools::TEXT);
    QCOMPARE(getRows().first(), QStringLiteral("Start a new text | Enter"));
    QVERIFY(getReason(QStringLiteral("Rectangle")).isEmpty());
    H::press(view, QKeySequence(Qt::Key_Return));
    QCOMPARE(getReason(QStringLiteral("Rectangle")), QStringLiteral("Finish typing first"));
    QCOMPARE(getReason(QStringLiteral("Start a new text")), QStringLiteral("Finish typing first"));
    // Before the first character the page commands keep their keys, a letter is typed
    QCOMPARE(H::getReason(H::List::create(tab), C::fitWidth()), QStringLiteral("Finish typing first"));
    H::press(view, QKeySequence(Qt::Key_R));
    QCOMPARE(context->getToolController()->getActiveToolId() == QString::fromLatin1(Tools::SHAPE_RECTANGLE), false);

    // The keys of the typed text: what they do, and what the commands with the same keys do not
    pdf::PDFAppEditContentTextEditor* editor = pdf::PDFAppEditContentTextEditor::get(context);
    QVERIFY(editor && editor->isTyping());
    for (const Qt::Key key : { Qt::Key_A, Qt::Key_B, Qt::Key_Space, Qt::Key_C })
    {
        H::press(view, QKeySequence(key));
    }
    QCOMPARE(editor->getCaret(), size_t(5));
    QCOMPARE(getRows().mid(0, 6), QStringList({ "Move the caret | Arrows", QStringLiteral("Move the caret by a word | Ctrl+Left or Ctrl+Right"), "Start or end of the line | Home or End",
                                                "Start or end of the text | PgUp or PgDown", "Select characters | Shift+Arrows", "Start a new line | Enter" }));
    const H::List list = H::List::create(tab);
    QVERIFY(H::findDuplicates(list, tab->getToolShell()->getKeyGroups()).isEmpty());
    for (const QString& id : { C::firstPage(), C::lastPage(), C::nextPage(), C::previousPage() })
    {
        QCOMPARE(H::getReason(list, id), QStringLiteral("not listed"));
    }
    QCOMPARE(H::getReason(list, C::fitWidth()), QStringLiteral("Finish typing first"));
    QCOMPARE(H::getReason(list, C::fitHeight()), QStringLiteral("Finish typing first"));
    QCOMPARE(getReason(QStringLiteral("Preview")), QStringLiteral("Finish typing first"));
    QVERIFY(getReason(QStringLiteral("Open the menu of the selection")).isEmpty());
    QCOMPARE(H::getReason(list, C::deleteSelection()), QStringLiteral("available"));
    QCOMPARE(H::getReason(list, C::selectAll()), QStringLiteral("available"));
    QCOMPARE(H::getReason(list, C::zoomIn()), QStringLiteral("available"));
    const struct { QKeySequence key; size_t caret; } carets[] = { { QKeySequence(Qt::Key_Home), 0 }, { QKeySequence(Qt::Key_End), 5 }, { QKeySequence(Qt::Key_PageUp), 0 }, { QKeySequence(Qt::Key_PageDown), 5 },
                                                                  { QKeySequence(Qt::Key_Left), 4 }, { QKeySequence(Qt::Key_Right), 5 }, { QKeySequence(Qt::CTRL | Qt::Key_Left), 4 } };
    for (const auto& item : carets)
    {
        H::press(view, item.key);
        QVERIFY2(editor->getCaret() == item.caret, qPrintable(item.key.toString()));
    }
    H::press(view, QKeySequence(Qt::SHIFT | Qt::Key_Left));
    QCOMPARE(editor->getSelection().second, size_t(1));
    H::press(view, QKeySequence(Qt::Key_W));
    QVERIFY(editor->isTyping());
}

void AppShortcutsTest::editContentCollisions()
{
    // Point 5: a fixed key of the tool wins over a shortcut of the user - it is listed only at the tool, and it really
    // runs the tool only (two enabled actions with one key would both stop working)
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    H::Context* context = H::openEditContent(fixture, &tab);
    QVERIFY(context);
    QVERIFY(H::setShortcut(fixture, C::fitWidth(), QStringLiteral("R")));
    QVERIFY(H::setShortcut(fixture, C::newTab(), QStringLiteral("Ctrl+R")));
    QVERIFY(H::setShortcut(fixture, C::fitHeight(), QStringLiteral("J")));

    const H::List list = H::List::create(tab);
    QCOMPARE(H::getKeys(list, C::fitWidth()), QStringLiteral("not listed"));
    QCOMPARE(H::getKeys(list, C::newTab()), QStringLiteral("not listed"));
    QCOMPARE(H::getKeys(list, C::fitHeight()), QStringLiteral("J"));
    QVERIFY(H::getRows(list.toolGroups, QStringLiteral("Tools")).contains(QStringLiteral("Rectangle | R")));
    QVERIFY(H::getRows(list.toolGroups, QStringLiteral("In the tool")).contains(QStringLiteral("Rulers | Ctrl+R")));

    fixture.window->activateWindow();
    context->getView()->setFocus();
    const qsizetype tabCount = fixture.window->getTabs().size();
    const QString rulers = QString::fromLatin1(pdf::PDFAppEditContentOptions::SHOW_RULERS);
    const bool isShown = context->getOptions()->getBool(rulers);
    H::press(context->getView(), QKeySequence(Qt::CTRL | Qt::Key_R));
    QTRY_COMPARE_WITH_TIMEOUT(context->getOptions()->getBool(rulers), !isShown, H::timeout(5000));
    QCOMPARE(fixture.window->getTabs().size(), tabCount);
    H::press(context->getView(), QKeySequence(Qt::Key_R));
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(pdf::PDFAppEditContentToolIds::SHAPE_RECTANGLE));

    // Without the tool the keys belong to the commands again
    context->getToolController()->activateSelectTool();
    context->getView()->setFocus();
    QPointer<pdf::PDFDocumentToolShell> shell = AppToolShellFixture::getShell(tab);
    H::press(context->getView(), QKeySequence(Qt::Key_Escape));
    QTRY_VERIFY_WITH_TIMEOUT(!shell, H::timeout(5000));
    AppDocumentFixture::settle();
    QCOMPARE(H::getKeys(H::List::create(tab), C::newTab()), QStringLiteral("Ctrl+R"));
    QWidget* canvas = AppDocumentFixture::canvasWidget(tab->getView());
    canvas->setFocus();
    H::press(canvas, QKeySequence(Qt::CTRL | Qt::Key_R));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.window->getTabs().size(), tabCount + 1, H::timeout(5000));
}

void AppShortcutsTest::hiddenCanvasCommandsStop()
{
    // In a tool with its own canvas the commands of the hidden canvas of the document neither run nor are listed: the
    // page layout and the rotation of the view would change what the user does not see
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    H::Context* context = H::openEditContent(fixture, &tab);
    QVERIFY(context);
    const H::List list = H::List::create(tab);
    for (const QString& id : { C::layoutSinglePage(), C::layoutTwoPages(), C::rotateViewLeft(), C::rotateViewRight(), C::handTool(), C::nextBookmark(), C::previousBookmark(), C::findNext(), C::nextLine() })
    {
        QVERIFY2(!tab->isCommandEnabled(id), qPrintable(id));
        QCOMPARE(H::getReason(list, id), QStringLiteral("not listed"));
    }
    QVERIFY(tab->isCommandEnabled(C::zoomIn()));

    // The key: the page layout of the document stays the one it was opened with
    fixture.window->activateWindow();
    context->getView()->setFocus();
    H::press(context->getView(), QKeySequence(Qt::CTRL | Qt::Key_3));
    QPointer<pdf::PDFDocumentToolShell> shell = AppToolShellFixture::getShell(tab);
    H::press(context->getView(), QKeySequence(Qt::Key_Escape));
    QTRY_VERIFY_WITH_TIMEOUT(!shell, H::timeout(5000));
    AppDocumentFixture::settle();
    QVERIFY(tab->isCommandEnabled(C::layoutTwoPages()));
    QVERIFY(!tab->isCommandChecked(C::layoutTwoPages()));
    QVERIFY(tab->isCommandChecked(C::layoutContinuous()));
}

void AppShortcutsTest::everyToolOfCatalog_data()
{
    QTest::addColumn<QString>("toolId");
    QTest::addColumn<bool>("isOwnTab");
    for (const pdf::PDFDocumentToolCatalogEntry& entry : pdf::PDFDocumentToolCatalog::getTools())
    {
        QTest::newRow(qPrintable(entry.getId())) << entry.getId() << entry.hasOwnTab();
    }
}

void AppShortcutsTest::everyToolOfCatalog()
{
    // The dialog opens in every tool, its keys are first, no key is written at two actions of one place
    using H = ShortcutsTestHelper;
    QFETCH(QString, toolId);
    QFETCH(bool, isOwnTab);
    pdftest::AppToolOwnTabFixture fixture;
    if (!pdf::PDFDocumentToolGUIRegistry::getFactory(toolId))
    {
        // A tool, which has no page yet (the tools without a GUI are listed by the test of the catalog)
        QSKIP("The tool has no GUI");
    }
    QPointer<pdf::PDFAppTab> tab;
    if (isOwnTab)
    {
        tab = fixture.createToolTab(toolId);
    }
    else
    {
        pdf::PDFAppDocumentTab* documentTab = H::openReady(fixture, AppDocumentSamples::annotations(fixture.folder()));
        QVERIFY(documentTab);
        fixture.openTool(documentTab, toolId);
        tab = documentTab;
    }
    QVERIFY(tab);
    AppDocumentFixture::settle();
    const pdf::PDFDocumentToolShell* shell = tab->getToolShell();
    QVERIFY(shell);

    QPointer<H::Dialog> dialog = H::openDialog(tab);
    QVERIFY(dialog && dialog->isVisible());
    const H::List& list = dialog->getList();
    QVERIFY(list.isTool);
    QCOMPARE(list.title, pdf::PDFDocumentToolCatalog::findTool(toolId)->getTitle());
    QVERIFY(!list.toolGroups.empty());
    QCOMPARE(dialog->getListView()->getRows().size(), list.getCount());
    QVERIFY(!dialog->getListView()->getToolCardRect().isEmpty());
    QCOMPARE(H::findDuplicates(list, shell->getKeyGroups()), QStringList());

    // Esc is always said; no reason without a gray row and no gray row without a reason
    bool isEscapeListed = false;
    std::vector<H::Group> groups = list.toolGroups;
    groups.insert(groups.end(), list.groups.begin(), list.groups.end());
    for (const H::Group& group : groups)
    {
        QVERIFY(!group.title.isEmpty());
        for (const H::Item& item : group.items)
        {
            isEscapeListed = isEscapeListed || item.sequences.contains(QKeySequence(Qt::Key_Escape));
            QVERIFY2(item.isAvailable == item.reason.isEmpty(), qPrintable(item.title));
            QVERIFY2(!item.title.isEmpty() && !item.keys.empty(), qPrintable(group.title));
        }
    }
    QVERIFY(isEscapeListed);
}

void AppShortcutsTest::pictures()
{
    // Pictures for the comparison with the design (PDF4QT_APP_SCREENSHOTS = a folder)
    if (qEnvironmentVariableIsEmpty("PDF4QT_APP_SCREENSHOTS"))
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }
    using H = ShortcutsTestHelper;
    AppToolShellFixture fixture;
    const auto restore = qScopeGuard([]() { QApplication::setLayoutDirection(Qt::LeftToRight); });
    const auto shoot = [&fixture](pdf::PDFAppTab* tab, const QString& name, const QString& search)
    {
        QPointer<H::Dialog> dialog = H::openDialog(tab);
        QVERIFY(dialog);
        dialog->getSearchField()->setText(search);
        AppDocumentFixture::settle();
        // The dialog is a window of its own, the picture of the main window has only its scrim
        AppToolShellFixture::screenshotDialog(dialog, name);
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Dark);
        AppDocumentFixture::settle();
        AppToolShellFixture::screenshotDialog(dialog, name + QStringLiteral("-dark"));
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
        AppDocumentFixture::settle();
        dialog->reject();
        AppDocumentFixture::settle();
    };

    QVERIFY(H::setShortcut(fixture, C::fullScreen(), QStringLiteral("Ctrl+Shift+F")));
    QVERIFY(H::setShortcut(fixture, C::annotateHighlight(), QStringLiteral("Alt+H")));
    QVERIFY(H::setShortcut(fixture, C::quit(), QString()));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writePhoto(fixture.path(QStringLiteral("Project_Report.pdf"))));
    QVERIFY(tab);
    fixture.screenshot(QStringLiteral("shortcuts-button-document"));
    shoot(tab, QStringLiteral("shortcuts-dialog-document"), QString());
    shoot(tab, QStringLiteral("shortcuts-dialog-search"), QStringLiteral("Ctrl+S"));
    shoot(tab, QStringLiteral("shortcuts-dialog-search-unavailable"), QStringLiteral("paste"));
    shoot(tab, QStringLiteral("shortcuts-dialog-search-empty"), QStringLiteral("watermark"));

    // The keys of a selected point of a polyline (no frame of the design)
    pdf::PDFAppDocumentTab* annotationsTab = H::openReady(fixture, AppDocumentSamples::annotations(fixture.path(QString())));
    QVERIFY(annotationsTab);
    annotationsTab->getView()->getAnnotationController()->selectAnnotations({ H::findAnnotation(annotationsTab, 0, QStringLiteral("polyline")) });
    AppDocumentFixture::settle();
    QWidget* annotationsCanvas = AppDocumentFixture::canvasWidget(annotationsTab->getView());
    QVERIFY(H::focus(fixture, annotationsCanvas));
    H::press(annotationsCanvas, QKeySequence(Qt::ALT | Qt::Key_Right));
    shoot(annotationsTab, QStringLiteral("shortcuts-dialog-annotation"), QString());

    QVERIFY(H::openCompress(fixture, tab));
    fixture.screenshot(QStringLiteral("shortcuts-button-tool"));
    shoot(tab, QStringLiteral("shortcuts-dialog-tool"), QString());
    fixture.window->resize(720, 480);
    AppDocumentFixture::settle();
    fixture.screenshot(QStringLiteral("shortcuts-button-tool-720"));
    fixture.window->resize(1440, 960);
    AppDocumentFixture::settle();

    pdf::PDFAppDocumentTab* contentTab = nullptr;
    H::Context* context = H::openEditContent(fixture, &contentTab);
    QVERIFY(context);
    context->getSelection()->setNodes({ H::findNodes(context, H::Kind::Path)[1] });
    AppDocumentFixture::settle();
    shoot(contentTab, QStringLiteral("shortcuts-dialog-tool-many"), QString());

    QApplication::setLayoutDirection(Qt::RightToLeft);
    AppDocumentFixture::settle();
    shoot(contentTab, QStringLiteral("shortcuts-dialog-rtl"), QString());
    QApplication::setLayoutDirection(Qt::LeftToRight);
    fixture.window->resize(720, 480);
    AppDocumentFixture::settle();
    shoot(contentTab, QStringLiteral("shortcuts-dialog-720"), QString());
}

QTEST_MAIN(AppShortcutsTest)

#include "tst_appshortcutstest.moc"
