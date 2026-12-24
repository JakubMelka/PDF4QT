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

// Edit Content, stage E6, package P62d: the help of the tool, F1, What's New, the document of the architecture and
// the deviations from the standard.
//
// =====================================================================================================================
// CONTRACT 10 - help, F1, What's New, arch/content-editing.md, NOTES.txt
// =====================================================================================================================
//
// (The files, which carry this contract, are resources and documents, not headers: it is written here, in the test,
// which proves it, and item by item in GUI_overhaul/phase2_briefs/pe6_p62d.md.)
//
//   1 The help topic resources/help/tool-edit-content.md (with its line in resources/help.qrc; the draft is
//     GUI_overhaul/edit_tool/help_draft/tool-edit-content.md): the head (title "Edit Content", category tools,
//     order 76, the summary, the keywords, related /tools/edit.content and /help/tools) and the sections of every
//     tool topic in their order - the lead paragraph, "### Step by step", then one section per part of the tool
//     (objects and selection, text, shapes and paths, images, colors and print, layers, forms / groups / patterns,
//     tags and reading order, large pages; Preview is a part of the steps), "### Keyboard", "### What the tool does
//     not do", "### Good to know". The topic describes what the tool DOES - every sentence is checked against the
//     tool, a sentence about something the tool cannot do is a defect.
//   2 "### Keyboard" has EVERY row of PDFAppEditContentKeyTable::getRows (the list of keys of the tool itself):
//     the row helpKeyboardSectionMatchesKeyTable fails for a key of the table, which the topic does not name, and
//     for a key the topic names and the table does not have.
//   3 F1 in the tool opens the topic (PDFAppHelpCatalog::getToolTopic of "edit.content" is "tool-edit-content"):
//     the row helpWithoutTopic of UnitTestsAppToolContentSkeleton asserted the opposite until now and CHANGES to
//     helpOpensToolTopic (the one row of that file, which belongs to this package).
//   4 The topic is shipped with the tool. helpImplementedToolsHaveTopics (UnitTestsAppContent) asks for a topic of
//     every implemented tool and is content with more; "Available now" of the manual and of ai-tools.md names the
//     implemented tools.
//   5 What's New (resources/whatsnew/2.0.0.0.md): one row of "## New tools" for edit.content and one highlight -
//     the page shows a row of a tool, when the catalog knows it; the row whatsNewHasEditContent proves the page
//     shows the row.
//   6 arch/content-editing.md (new; its row in arch/README.md): the architecture of the editor in at most 10 KB -
//     the tree of the content and the containers, the session and the commands, the writer and its rules R-1 to
//     R-7, the JSON of the script and of the listing, the GUI (the scene draws everything, the panels, the cards),
//     the MCP bridge and its confirmation, PDFContentAppender, the tests and their programs. Short rows with the
//     file names; the reasons, not a copy of the head comments. No test of the repository reads arch/, so its size,
//     its sections and its file names are checked by a script of the package (its report), not by a row here.
//   7 NOTES.txt: the deliberate deviations of the editor from ISO 32000-2, each one entry in the form of the file
//     (new text is written in Type 3 fonts; what the writer never keeps - listed from the head comments of
//     pdfcontentdocumentwriter.h and pdfcontentstreamwriter.h, never invented).
//   8 CLAUDE.md is NOT edited by the package: the one line for it (the module row of the editor with the link to
//     arch/content-editing.md) goes into the report for the coordinator.

#include "appdocumentfixture.h"
#include "apptoolshellfixture.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfapphelpcatalog.h"
#include "pdfapproute.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptooltoolbar.h"
#include "pdfappwhatsnewpage.h"
#include "pdfcomponentrows.h"
#include "pdfcomponentsections.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"
#include "pdfwhatsnew.h"

#include "pdfcontentcommands.h"
#include "pdfcontentmcp.h"
#include "pdfcontenttext.h"
#include "pdfdocumenttoolcatalog.h"

#include <QAbstractButton>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <set>

class AppToolContentHelpTestHelper
{
public:
    static constexpr const char* TOPIC_ID = "tool-edit-content";

    static QString readResource(const QString& path)
    {
        QFile file(path);
        if (!file.open(QFile::ReadOnly))
        {
            return QString();
        }
        return QString::fromUtf8(file.readAll()).replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    }

    /// The text of the topic as the resources have it
    static QString readTopic() { return readResource(QStringLiteral(":/help/tool-edit-content.md")); }

    /// The text of What's New of the version 2.0.0.0
    static QString readWhatsNew() { return readResource(QStringLiteral(":/whatsnew/2.0.0.0.md")); }

    static bool parseTopic(pdf::PDFAppHelpTopic* topic, QStringList* errors)
    {
        return pdf::PDFAppHelpCatalog::parseTopic(QString::fromLatin1(TOPIC_ID), readTopic(), topic, errors);
    }

    /// The lines of the section "### <title>" of the Markdown up to the next heading of the level 3
    static QStringList getSectionLines(const QString& markdown, const QString& title)
    {
        QStringList result;
        bool isInSection = false;
        for (const QString& line : markdown.split(QLatin1Char('\n')))
        {
            if (line.startsWith(QStringLiteral("### ")))
            {
                isInSection = line.mid(4).trimmed() == title;
                continue;
            }
            if (isInSection)
            {
                result << line;
            }
        }
        return result;
    }

    /// The first cells of the rows of the table of the lines (the head and the separator left out)
    static QStringList getFirstCells(const QStringList& lines)
    {
        QStringList cells;
        bool isHead = true;
        for (const QString& line : lines)
        {
            const QString trimmed = line.trimmed();
            if (!trimmed.startsWith(QLatin1Char('|')))
            {
                continue;
            }
            if (isHead)
            {
                isHead = false;
                continue;
            }
            if (trimmed.startsWith(QStringLiteral("| ---")))
            {
                continue;
            }
            const QStringList parts = trimmed.split(QLatin1Char('|'));
            cells << (parts.size() > 1 ? parts.at(1).trimmed() : QString());
        }
        return cells;
    }

    /// The tool opened over a document of three pages, the editing allowed (the tool is registered by the application
    /// since its release, no setting); nullptr on a failure
    static pdf::PDFAppToolGUIContent* openTool(pdftest::AppToolShellFixture& fixture, QPointer<pdf::PDFDocumentToolShell>* shell)
    {
        if (!fixture.window || !pdf::PDFAppToolGUIContent::isContentToolRegistered())
        {
            return nullptr;
        }
        pdf::PDFAppDocumentTab* tab = fixture.openDocument(3);
        if (!tab || !pdftest::AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        *shell = fixture.openTool(tab, QStringLiteral("edit.content"));
        pdf::PDFAppToolGUIContent* gui = *shell ? qobject_cast<pdf::PDFAppToolGUIContent*>((*shell)->getGUI()) : nullptr;
        pdf::PDFAppEditContentContext* context = gui ? gui->getEditContext() : nullptr;
        if (!context || !pdftest::AppToolShellFixture::waitFor([context]() { return context->isEditingAllowed(); }))
        {
            return nullptr;
        }
        pdftest::AppToolShellFixture::settle();
        return gui;
    }

    static bool closeTool(QPointer<pdf::PDFDocumentToolShell>& shell)
    {
        if (shell)
        {
            shell->cancel();
        }
        const bool isClosed = pdftest::AppToolShellFixture::waitFor([&shell]() { return !shell; });
        pdftest::AppToolShellFixture::settle();
        return isClosed;
    }

    /// A text of a widget: without the mnemonic, a tooltip by its lines and without the key in parentheses
    /// ("Select (V)" -> "Select")
    static void addText(const QString& text, std::set<QString>* texts)
    {
        static const QRegularExpression keySuffix(QStringLiteral("\\s*\\([^()]*\\)$"));
        for (QString line : text.split(QLatin1Char('\n')))
        {
            line.remove(QLatin1Char('&'));
            line = line.trimmed();
            if (!line.isEmpty())
            {
                texts->insert(line);
                texts->insert(QString(line).remove(keySuffix));
            }
        }
    }

    /// The texts the widgets of a tree show: the texts and the tooltips of the buttons, the labels, the titles of the
    /// cards and the tooltips of the other widgets
    static void collectTexts(const QWidget* root, std::set<QString>* texts)
    {
        if (!root)
        {
            return;
        }
        QList<const QWidget*> widgets = { root };
        for (const QWidget* widget : root->findChildren<QWidget*>())
        {
            widgets << widget;
        }
        for (const QWidget* widget : widgets)
        {
            if (const QAbstractButton* button = qobject_cast<const QAbstractButton*>(widget))
            {
                addText(button->text(), texts);
            }
            else if (const QLabel* label = qobject_cast<const QLabel*>(widget))
            {
                addText(label->text(), texts);
            }
            else if (const pdf::PDFExpanderCard* card = qobject_cast<const pdf::PDFExpanderCard*>(widget))
            {
                addText(card->getTitle(), texts);
            }
            addText(widget->toolTip(), texts);
        }
    }

    /// Everything the open tool shows by its names: the tools, the actions and their choices, the tabs, the cards
    /// (each created once), the toolbar, the panels, the canvas, the card stack, the save question
    static std::set<QString> collectToolTexts(pdf::PDFAppToolGUIContent* gui)
    {
        std::set<QString> texts;
        pdf::PDFAppEditContentContext* context = gui->getEditContext();
        const pdf::PDFAppEditContentRegistry* registry = context->getRegistry();
        for (const pdf::PDFAppEditContentToolEntry* tool : registry->getTools())
        {
            addText(tool->getTitle(), &texts);
            addText(tool->getDescription(), &texts);
        }
        for (const pdf::PDFAppEditContentActionEntry* action : registry->getActions())
        {
            addText(action->getTitle(nullptr), &texts);
            addText(action->getTitle(context), &texts);
            for (const pdf::PDFAppEditContentActionChoice& choice : action->getChoices(context))
            {
                addText(choice.title, &texts);
            }
        }
        for (const pdf::PDFAppEditContentTabEntry* tab : registry->getTabs())
        {
            addText(tab->getTitle(), &texts);
        }
        for (const pdf::PDFAppEditContentCardEntry* cardEntry : registry->getCards())
        {
            QWidget host;
            QPointer<pdf::PDFAppEditContentCard> card = cardEntry->createCard(context, &host);
            if (card)
            {
                collectTexts(card.data(), &texts);
                pdf::PDFDeferredDeletion::retire(card.data());
                pdf::PDFDeferredDeletion::flush();
            }
        }
        collectTexts(gui->getToolbar(), &texts);
        collectTexts(gui->getLeftPanelWidget(), &texts);
        collectTexts(gui->getCanvas(), &texts);
        collectTexts(gui->getCardStack(), &texts);

        const pdf::PDFAppToolSaveQuestion saveQuestion = gui->getSaveQuestion();
        addText(saveQuestion.cancelText, &texts);
        addText(saveQuestion.saveText, &texts);
        addText(saveQuestion.applyText, &texts);
        return texts;
    }
};

class AppToolContentHelpTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void toolTopicFileName();
    void helpTopicLoads();
    void helpSectionsInOrder();
    void helpKeyboardSectionMatchesKeyTable();
    void helpNamesExistInTool();
    void helpNamesLimitsOfFirstVersion();
    void helpNamesWhatAssistantQuestionShows();
    void whatsNewHasEditContent();
};

void AppToolContentHelpTest::initTestCase()
{
    qRegisterMetaType<pdf::PDFContentNodeReference>();
}

void AppToolContentHelpTest::toolTopicFileName()
{
    // Contract 10, items 1 and 3: the topic of the tool edit.content is the file tool-edit-content.md; without the
    // file F1 opens the page Tools. A catalog of the test, so the row does not depend on the topic being written.
    const pdf::PDFDocumentToolCatalogEntry* content = pdf::PDFDocumentToolCatalog::findTool(u"edit.content");
    QVERIFY(content);

    QTemporaryDir emptyDirectory;
    QVERIFY(emptyDirectory.isValid());
    QFile otherFile(emptyDirectory.filePath(QStringLiteral("tool-edit-contents.md")));
    QVERIFY(otherFile.open(QFile::WriteOnly));
    otherFile.write("---\ntitle: Other\ncategory: tools\norder: 1\nsummary: Summary.\n---\n### Heading\n\nText.\n");
    otherFile.close();
    const pdf::PDFAppHelpCatalog otherCatalog = pdf::PDFAppHelpCatalog::load(emptyDirectory.path());
    QVERIFY2(otherCatalog.getErrors().isEmpty(), qPrintable(otherCatalog.getErrors().join(QStringLiteral("\n"))));
    QCOMPARE(otherCatalog.getToolTopic(*content), QStringLiteral("tools"));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("tool-edit-content.md")));
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("---\ntitle: Edit Content\ncategory: tools\norder: 76\nsummary: Summary.\n---\n### Heading\n\nText.\n");
    file.close();
    const pdf::PDFAppHelpCatalog catalog = pdf::PDFAppHelpCatalog::load(directory.path());
    QVERIFY2(catalog.getErrors().isEmpty(), qPrintable(catalog.getErrors().join(QStringLiteral("\n"))));
    QCOMPARE(catalog.getToolTopic(*content), QStringLiteral("tool-edit-content"));
}

void AppToolContentHelpTest::helpTopicLoads()
{
    // Contract 10, item 1: the catalog of the resources of the application loads without errors and has the topic
    // with the head of the draft (GUI_overhaul/edit_tool/help_draft/tool-edit-content.md, pe6_p62d.md 5)
    using H = AppToolContentHelpTestHelper;
    const std::shared_ptr<const pdf::PDFAppHelpCatalog> builtin = pdf::PDFAppHelpCatalog::getBuiltin();
    QVERIFY(builtin);
    QVERIFY2(builtin->getErrors().isEmpty(), qPrintable(builtin->getErrors().join(QStringLiteral("\n"))));
    QVERIFY(builtin->findTopic(QString::fromLatin1(H::TOPIC_ID)));

    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));
    QCOMPARE(topic.title, QStringLiteral("Edit Content"));
    QCOMPARE(topic.categoryId, QStringLiteral("tools"));
    QCOMPARE(topic.order, 76);
    QVERIFY(!topic.summary.isEmpty());
    QVERIFY(topic.keywords.contains(QStringLiteral("edit content")));
    QCOMPARE(topic.related, QStringList({ QStringLiteral("/tools/edit.content"), QStringLiteral("/help/tools") }));
}

void AppToolContentHelpTest::helpSectionsInOrder()
{
    // Contract 10, item 1; pe6_p62d.md, step 1: the sections of the topic and their order, each a heading of the
    // level 3 as in the other topics of the tools
    using H = AppToolContentHelpTestHelper;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));

    QStringList headings;
    for (const pdf::PDFAppMarkdownHeading& heading : topic.headings)
    {
        QCOMPARE(heading.level, 3);
        headings << heading.text;
    }
    const QStringList expected = { QStringLiteral("Step by step"), QStringLiteral("Frequent tasks"), QStringLiteral("Objects and selection"), QStringLiteral("Text"),
                                   QStringLiteral("Shapes and paths"), QStringLiteral("Images"), QStringLiteral("Colors and print"),
                                   QStringLiteral("Layers"), QStringLiteral("Forms, groups and patterns"), QStringLiteral("Tags and reading order"),
                                   QStringLiteral("Large pages"), QStringLiteral("Keyboard"), QStringLiteral("When something does not work"), QStringLiteral("What the tool does not do"),
                                   QStringLiteral("Good to know") };
    QCOMPARE(headings, expected);

    // The lead paragraph comes before the first section
    QVERIFY(!topic.markdown.startsWith(QStringLiteral("###")));
}

void AppToolContentHelpTest::helpKeyboardSectionMatchesKeyTable()
{
    // Contract 10, item 2: the table of the section Keyboard has exactly the keys of the key table of the tool (the
    // registry of the open tool), as the tool shows them (QKeySequence::NativeText, the card Keyboard)
    using H = AppToolContentHelpTestHelper;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));
    const QStringList cells = H::getFirstCells(H::getSectionLines(topic.markdown, QStringLiteral("Keyboard")));
    const std::set<QString> topicKeys(cells.cbegin(), cells.cend());
    QCOMPARE(int(topicKeys.size()), int(cells.size()));

    pdftest::AppToolShellFixture fixture;
    QPointer<pdf::PDFDocumentToolShell> shell;
    pdf::PDFAppToolGUIContent* gui = H::openTool(fixture, &shell);
    QVERIFY(gui);
    const std::vector<pdf::PDFAppEditContentKeyRow> rows = pdf::PDFAppEditContentKeyTable::getRows(*gui->getEditContext()->getRegistry());
    QVERIFY(!rows.empty());

    std::set<QString> tableKeys;
    for (const pdf::PDFAppEditContentKeyRow& row : rows)
    {
        const QString key = row.sequence.toString(QKeySequence::NativeText);
        tableKeys.insert(key);
        QVERIFY2(topicKeys.count(key), qPrintable(QStringLiteral("The topic has no row of the key %1 (%2)").arg(key, row.title)));
    }
    for (const QString& key : topicKeys)
    {
        QVERIFY2(tableKeys.count(key), qPrintable(QStringLiteral("The key %1 of the topic is no key of the tool").arg(key)));
    }

    // F1 and the list of the keys are named
    const QString keyboard = H::getSectionLines(topic.markdown, QStringLiteral("Keyboard")).join(QLatin1Char('\n'));
    QVERIFY(keyboard.contains(QStringLiteral("F1 opens this topic")));
    QVERIFY(keyboard.contains(QStringLiteral("Ctrl+/ shows the list of the keys in the tool")));
    QVERIFY(H::closeTool(shell));
}

void AppToolContentHelpTest::helpNamesExistInTool()
{
    // pe6_p62d.md, step 2: a name in bold is a name the tool shows - a tool, an action or its choice, a tab, a card or
    // a text of a card, a button of the toolbar or of a panel - or a name of the short list below
    using H = AppToolContentHelpTestHelper;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));

    pdftest::AppToolShellFixture fixture;
    QPointer<pdf::PDFDocumentToolShell> shell;
    pdf::PDFAppToolGUIContent* gui = H::openTool(fixture, &shell);
    QVERIFY(gui);

    // The cards of a selection of every object of the page (the card Arrange builds its rows for a selection)
    QVERIFY(gui->getEditContext()->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::SELECT_ALL)));
    QVERIFY(pdftest::AppToolShellFixture::waitFor([gui]() { return !gui->getEditContext()->getSelection()->isEmpty(); }));
    pdftest::AppToolShellFixture::settle();
    std::set<QString> texts = H::collectToolTexts(gui);

    // Names of dialogs of the tool, which the row does not open
    for (const char* name : { "Keep Editing",       // the question at the close with changes (PDFAppToolGUIContent::getCloseQuestion)
                              "Discard Changes",    // the same question
                              "Back to Editing",    // the dialog of the errors of the write (pdfapptoolgui_content.cpp, edit-content-v2-apply-error)
                              "Keep Content",       // the dialog Delete Layer... (pdfappeditcontentpanels_layers.cpp)
                              "Delete Content",     // the same dialog
                              "Replace All",        // the panel Find and Replace (pdfappeditcontentfind.cpp)
                              "Pattern…",           // the menu of a paint row of the card Fill and stroke (pdfappeditcontentcards_color.cpp)
                              "Reading order" })    // the row of the menu View (the action view.reading-order) as the topic writes it in a sentence
    {
        texts.insert(QString::fromUtf8(name));
    }

    static const QRegularExpression bold(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
    int count = 0;
    for (QRegularExpressionMatchIterator it = bold.globalMatch(topic.markdown); it.hasNext();)
    {
        const QString name = it.next().captured(1);
        ++count;
        QVERIFY2(texts.count(name), qPrintable(QStringLiteral("The tool does not show the name %1").arg(name)));
    }
    QVERIFY(count > 20);
    QVERIFY(H::closeTool(shell));
}

void AppToolContentHelpTest::helpNamesLimitsOfFirstVersion()
{
    // zadani_overeni.md 7.2 (R34-6): the topic says, that deleting is not redaction and points to the tool Redact
    // Content (its title of the catalog), and it names the texts the first version cannot type in - each one a refusal
    // of the code (PDFContentTextModel::getEditabilityText says it to the user) - and the ligature as one position of
    // the caret (a glyph is one position, pdfcontenttext.h)
    using H = AppToolContentHelpTestHelper;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));

    const QString notDone = H::getSectionLines(topic.markdown, QStringLiteral("What the tool does not do")).join(QLatin1Char('\n'));
    const pdf::PDFDocumentToolCatalogEntry* redact = pdf::PDFDocumentToolCatalog::findTool(u"protect.redact");
    QVERIFY(redact);
    QVERIFY(notDone.contains(QStringLiteral("Deleting an object is not redaction.")));
    QVERIFY(notDone.contains(QStringLiteral("use %1.").arg(redact->getTitle())));

    const QString text = H::getSectionLines(topic.markdown, QStringLiteral("Text")).join(QLatin1Char('\n'));
    for (const pdf::PDFContentTextEditability editability : { pdf::PDFContentTextEditability::Vertical, pdf::PDFContentTextEditability::RightToLeft,
                                                              pdf::PDFContentTextEditability::NoWidths })
    {
        QVERIFY(!pdf::PDFContentTextModel::getEditabilityText(editability).isEmpty());
    }
    QVERIFY(text.contains(QStringLiteral("Some texts cannot be typed in: vertical text, right-to-left text and a text whose font has no character widths.")));
    QVERIFY(text.contains(QStringLiteral("A ligature – one glyph for more letters, such as “fi” – is one place of the caret")));
}

void AppToolContentHelpTest::helpNamesWhatAssistantQuestionShows()
{
    // R35-6, R36-2: the sentence about the question of an assistant promises only what the code keeps - every text the
    // pages do not show whole, the first PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT texts of the pages (the others
    // counted), the ways a script hides a text the question does not detect, and the refusal of A5a, which only a change
    // of Edit Content meets (PDFAppMcpContentTool::checkDocument, checkCommit)
    using H = AppToolContentHelpTestHelper;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));

    const QString goodToKnow = H::getSectionLines(topic.markdown, QStringLiteral("Good to know")).join(QLatin1Char('\n'));
    QVERIFY(goodToKnow.contains(QStringLiteral("every text the assistant writes, which the pages do not show, whole")));
    QVERIFY(goodToKnow.contains(QStringLiteral("the first %1 texts of the pages (the others are counted)").arg(pdf::PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT)));
    QVERIFY(goodToKnow.contains(QStringLiteral("fully transparent, very small or clipped away")));
    QVERIFY(goodToKnow.contains(QStringLiteral("content added inside of a form or a pattern, which a hidden layer hides on the page")));
    QVERIFY(goodToKnow.contains(QStringLiteral("while a tool is open, an assistant cannot apply a change of Edit Content.")));
    QVERIFY(!goodToKnow.contains(QStringLiteral("every text the assistant writes (")));
    QVERIFY(!goodToKnow.contains(QStringLiteral("cannot change the content of its pages")));
}

void AppToolContentHelpTest::whatsNewHasEditContent()
{
    // Contract 10, item 5: What's New of 2.0.0.0 names the tool under New tools, and the page shows its row
    using H = AppToolContentHelpTestHelper;
    const std::shared_ptr<const pdf::PDFWhatsNewCatalog> builtin = pdf::PDFWhatsNewCatalog::getBuiltin();
    QVERIFY(builtin && builtin->getErrors().isEmpty());

    // The text of the resource in a catalog of the test: the parser accepts any tool, so that a wrong id reaches the
    // page, which must skip it (the revert check 705)
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(QDir(directory.path()).filePath(QStringLiteral("2.0.0.0.md")));
    QVERIFY(file.open(QFile::WriteOnly));
    file.write(H::readWhatsNew().toUtf8());
    file.close();
    pdf::PDFWhatsNewParser::Options options = pdf::PDFWhatsNewCatalog::createDefaultOptions();
    options.isToolKnown = nullptr;
    const pdf::PDFWhatsNewCatalog catalog = pdf::PDFWhatsNewCatalog::load(directory.path(), options);
    QVERIFY(catalog.getErrors().isEmpty());
    const pdf::PDFWhatsNewRelease* release = catalog.findRelease(QVersionNumber({ 2, 0, 0, 0 }));
    QVERIFY(release);

    // The page first: a row of a tool, which the catalog of the tools does not know, is skipped (pdfappwhatsnewpage.cpp,
    // createNewTools). A page without a context (deleted at the end on purpose).
    std::unique_ptr<pdf::PDFAppWhatsNewPage, pdftest::AppDocumentFixture::DeleteNow> page(new pdf::PDFAppWhatsNewPage(nullptr));
    page->setCatalog(catalog);
    QVERIFY(page->setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/whats-new/2.0.0.0"))));
    int rows = 0;
    for (const pdf::PDFToolRow* row : page->getToolRows())
    {
        if (row->property("pdf4qtToolId").toString() == QLatin1String("edit.content"))
        {
            ++rows;
            QCOMPARE(row->getName(), QStringLiteral("Edit Content"));
        }
    }
    QCOMPARE(rows, 1);

    QVERIFY(release->newTools.contains(QStringLiteral("edit.content")));
    bool hasHighlight = false;
    for (const pdf::PDFWhatsNewHighlight& highlight : release->highlights)
    {
        hasHighlight = hasHighlight || highlight.description.startsWith(QStringLiteral("Edit Content "));
    }
    QVERIFY(hasHighlight);
}

QTEST_MAIN(AppToolContentHelpTest)

#include "tst_apptoolcontenthelptest.moc"
