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

// Add Page Numbers (edit.page-numbers), package P83: the help topic of the tool (resources/help/tool-edit-page-numbers.md
// with its line in resources/help.qrc), F1 in the tool, the row of What's New. The model is tst_apptoolcontenthelptest.cpp
// (Edit Content, contract 10 items 1, 3 and 5).
//
// The topic has the head of the tool topics (title, category tools, order 77 beside Edit Content, the keywords of
// GUI_overhaul/tools.md 5.3, related /tools/edit.page-numbers) and the sections of a tool topic. Every sentence, which
// names a value of the contract of the core (ppn_k8_state.md), is checked against the core: the bounds by their
// constants, the examples of the format by PDFDocumentToolPageNumbers::formatNumber with the expected texts written by
// hand (ISO 32000-2, 12.4.2, Table 161: roman numerals, A to Z then AA to ZZ). A name in bold is a name the open tool
// shows.

#include "appdocumentfixture.h"
#include "apptoolshellfixture.h"

#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfapphelpcatalog.h"
#include "pdfappmainwindow.h"
#include "pdfapproute.h"
#include "pdfapptooldocumentpage.h"
#include "pdfapptoolgui_pagenumbers.h"
#include "pdfappwhatsnewpage.h"
#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfcomponentsections.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolshell.h"
#include "pdfwhatsnew.h"

#include "pdfdocumenttool_pagenumbers.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolregistry.h"

#include <QAbstractButton>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <set>

class AppToolPageNumbersHelpTestHelper
{
public:
    AppToolPageNumbersHelpTestHelper() = delete;

    static constexpr const char* TOPIC_ID = "tool-edit-page-numbers";
    static constexpr const char* TOOL_ID = "edit.page-numbers";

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
    static QString readTopic() { return readResource(QStringLiteral(":/help/tool-edit-page-numbers.md")); }

    /// The text of What's New of the version 2.0.0.0
    static QString readWhatsNew() { return readResource(QStringLiteral(":/whatsnew/2.0.0.0.md")); }

    static bool parseTopic(pdf::PDFAppHelpTopic* topic, QStringList* errors)
    {
        return pdf::PDFAppHelpCatalog::parseTopic(QString::fromLatin1(TOPIC_ID), readTopic(), topic, errors);
    }

    /// The lines of the section "### <title>" of the Markdown up to the next heading of the level 3
    static QString getSection(const QString& markdown, const QString& title)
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
        return result.join(QLatin1Char('\n'));
    }

    /// A text of a widget: without the mnemonic, a tooltip by its lines
    static void addText(const QString& text, std::set<QString>* texts)
    {
        for (QString line : text.split(QLatin1Char('\n')))
        {
            line.remove(QLatin1Char('&'));
            line = line.trimmed();
            if (!line.isEmpty())
            {
                texts->insert(line);
            }
        }
    }

    /// The texts the widgets of a tree show: the texts of the buttons and of the labels, the titles of the cards and the
    /// accessible names and the tooltips of every widget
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
            else if (const pdf::PDFPageSelection* selection = qobject_cast<const pdf::PDFPageSelection*>(widget))
            {
                addText(selection->getLabel(), texts);
            }
            addText(widget->toolTip(), texts);
            addText(widget->accessibleName(), texts);
        }
    }

    /// The tool opened over a document of three pages; nullptr on a failure
    static pdf::PDFAppPageNumbersToolGUI* openTool(pdftest::AppToolShellFixture& fixture, pdf::PDFAppDocumentTab** tab, QPointer<pdf::PDFDocumentToolShell>* shell)
    {
        if (!fixture.window || !pdf::PDFDocumentToolRegistry::isImplemented(QString::fromLatin1(TOOL_ID)))
        {
            return nullptr;
        }
        *tab = fixture.openDocument(3);
        pdf::PDFAppDocumentTab* openedTab = *tab;
        if (!openedTab || !pdftest::AppToolShellFixture::waitFor([openedTab]() { return openedTab->getDocument() && openedTab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        *shell = fixture.openTool(openedTab, QString::fromLatin1(TOOL_ID));
        pdftest::AppToolShellFixture::settle();
        return *shell ? qobject_cast<pdf::PDFAppPageNumbersToolGUI*>((*shell)->getGUI()) : nullptr;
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
};

class AppToolPageNumbersHelpTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void toolTopicFileName();
    void helpTopicLoads();
    void helpSectionsInOrder();
    void helpFactsMatchCore();
    void helpOpensToolTopic();
    void helpNamesExistInTool();
    void whatsNewHasPageNumbers();
};

void AppToolPageNumbersHelpTest::toolTopicFileName()
{
    // F1 of the tool edit.page-numbers opens the topic of the file tool-edit-page-numbers.md
    // (PDFDocumentToolCatalogEntry::getHelpTopic: "tool-" and the id with "-" for "."); without the file the page Tools.
    // Catalogs of the test, so the row does not depend on the topic being written.
    const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(u"edit.page-numbers");
    QVERIFY(tool);

    QTemporaryDir emptyDirectory;
    QVERIFY(emptyDirectory.isValid());
    QFile otherFile(emptyDirectory.filePath(QStringLiteral("tool-edit-page-number.md")));
    QVERIFY(otherFile.open(QFile::WriteOnly));
    otherFile.write("---\ntitle: Other\ncategory: tools\norder: 1\nsummary: Summary.\n---\n### Heading\n\nText.\n");
    otherFile.close();
    const pdf::PDFAppHelpCatalog otherCatalog = pdf::PDFAppHelpCatalog::load(emptyDirectory.path());
    QVERIFY2(otherCatalog.getErrors().isEmpty(), qPrintable(otherCatalog.getErrors().join(QStringLiteral("\n"))));
    QCOMPARE(otherCatalog.getToolTopic(*tool), QStringLiteral("tools"));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("tool-edit-page-numbers.md")));
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("---\ntitle: Add Page Numbers\ncategory: tools\norder: 77\nsummary: Summary.\n---\n### Heading\n\nText.\n");
    file.close();
    const pdf::PDFAppHelpCatalog catalog = pdf::PDFAppHelpCatalog::load(directory.path());
    QVERIFY2(catalog.getErrors().isEmpty(), qPrintable(catalog.getErrors().join(QStringLiteral("\n"))));
    QCOMPARE(catalog.getToolTopic(*tool), QStringLiteral("tool-edit-page-numbers"));

    // ... and the manual of the application has it
    const std::shared_ptr<const pdf::PDFAppHelpCatalog> builtin = pdf::PDFAppHelpCatalog::getBuiltin();
    QVERIFY(builtin);
    QCOMPARE(builtin->getToolTopic(*tool), QStringLiteral("tool-edit-page-numbers"));
}

void AppToolPageNumbersHelpTest::helpTopicLoads()
{
    // The catalog of the resources loads without errors; the head of the topic: the title of the tool, the category
    // tools, the order 77 right after Edit Content (76), the keywords of GUI_overhaul/tools.md 5.3, the related pages
    using H = AppToolPageNumbersHelpTestHelper;
    const std::shared_ptr<const pdf::PDFAppHelpCatalog> builtin = pdf::PDFAppHelpCatalog::getBuiltin();
    QVERIFY(builtin);
    QVERIFY2(builtin->getErrors().isEmpty(), qPrintable(builtin->getErrors().join(QStringLiteral("\n"))));
    QVERIFY(builtin->findTopic(QString::fromLatin1(H::TOPIC_ID)));

    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));
    QCOMPARE(topic.title, QStringLiteral("Add Page Numbers"));
    QCOMPARE(topic.categoryId, QStringLiteral("tools"));
    QCOMPARE(topic.order, 77);
    QVERIFY(!topic.summary.isEmpty());
    for (const char* keyword : { "page numbers", "insert page numbers", "numbering", "number pages", "pagination", "page x of y", "roman numerals", "footer number", "folio" })
    {
        QVERIFY2(topic.keywords.contains(QString::fromLatin1(keyword)), keyword);
    }
    QCOMPARE(topic.related, QStringList({ QStringLiteral("/tools/edit.page-numbers"), QStringLiteral("/tools/edit.content"), QStringLiteral("/help/tools") }));

    // The title is the title of the tool in the catalog
    const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(u"edit.page-numbers");
    QVERIFY(tool);
    QCOMPARE(topic.title, tool->getTitle());
    const pdf::PDFAppHelpTopic* content = builtin->findTopic(QStringLiteral("tool-edit-content"));
    QVERIFY(content);
    QCOMPARE(topic.order, content->order + 1);
}

void AppToolPageNumbersHelpTest::helpSectionsInOrder()
{
    // The sections of the topic, each a heading of the level 3 as in the other topics of the tools, after a lead
    // paragraph
    using H = AppToolPageNumbersHelpTestHelper;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));

    QStringList headings;
    for (const pdf::PDFAppMarkdownHeading& heading : topic.headings)
    {
        QCOMPARE(heading.level, 3);
        headings << heading.text;
    }
    const QStringList expected = { QStringLiteral("Step by step"), QStringLiteral("Frequent tasks"), QStringLiteral("Style and format"), QStringLiteral("Position"), QStringLiteral("Rotated and cropped pages"),
                                   QStringLiteral("Font and color"), QStringLiteral("Screen readers and search"), QStringLiteral("Signed and protected documents"),
                                   QStringLiteral("When something does not work"), QStringLiteral("What the tool does not do"), QStringLiteral("Assistants") };
    QCOMPARE(headings, expected);
    QVERIFY(!topic.markdown.startsWith(QStringLiteral("###")));
}

void AppToolPageNumbersHelpTest::helpFactsMatchCore()
{
    // Every value of the contract, which the topic names, is the value of the core; its examples of the format are what
    // the core writes (the expected texts by hand: ISO 32000-2, 12.4.2, Table 161)
    using H = AppToolPageNumbersHelpTestHelper;
    using Tool = pdf::PDFDocumentToolPageNumbers;
    using Style = pdf::PDFPageLabel::NumberingStyle;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));
    const QString style = H::getSection(topic.markdown, QStringLiteral("Style and format"));
    const QString position = H::getSection(topic.markdown, QStringLiteral("Position"));
    const QString font = H::getSection(topic.markdown, QStringLiteral("Font and color"));

    // The tokens of the format and the examples
    QVERIFY(style.contains(QStringLiteral("`Page @ of #` gives “Page 3 of 120”")));
    QCOMPARE(Tool::formatNumber(QStringLiteral("Page @ of #"), Style::DecimalArabic, 3, 120), QStringLiteral("Page 3 of 120"));
    QVERIFY(style.contains(QStringLiteral("`- @ -` gives “- 3 -”")));
    QCOMPARE(Tool::formatNumber(QStringLiteral("- @ -"), Style::DecimalArabic, 3, 120), QStringLiteral("- 3 -"));
    QVERIFY(style.contains(QStringLiteral("`@@` writes the character @ and `##` the character #")));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@@ ## @ #"), Style::DecimalArabic, 3, 120), QStringLiteral("@ # 3 120"));
    QVERIFY(style.contains(QStringLiteral("A format without `@` writes the same text on every page.")));
    QCOMPARE(Tool::formatNumber(QStringLiteral("Draft"), Style::DecimalArabic, 1, 9), QStringLiteral("Draft"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("Draft"), Style::DecimalArabic, 2, 9), QStringLiteral("Draft"));
    QVERIFY(style.contains(QStringLiteral("the last page of a document of 1592 pages is “Page 1592 of 1592”")));
    QCOMPARE(Tool::formatNumber(QStringLiteral("Page @ of #"), Style::DecimalArabic, 1592, 1592), QStringLiteral("Page 1592 of 1592"));

    // The styles: roman numerals, A to Z then AA to ZZ then AAA
    QVERIFY(style.contains(QStringLiteral("(A to Z, then AA to ZZ, then AAA and so on")));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 26, 1), QStringLiteral("Z"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 27, 1), QStringLiteral("AA"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 52, 1), QStringLiteral("ZZ"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 53, 1), QStringLiteral("AAA"));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::LowercaseRoman, 3, 1), QStringLiteral("iii"));

    // The bounds of the numbers and of the format
    QVERIFY(style.contains(QStringLiteral("The first number can be 1 to %1.").arg(Tool::MAXIMUM_STYLED_NUMBER)));
    QVERIFY(style.contains(QStringLiteral("Roman numerals go up to %1 (MMMCMXCIX)").arg(Tool::MAXIMUM_STYLED_NUMBER)));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseRoman, 3999, 1), QStringLiteral("MMMCMXCIX"));
    QVERIFY(style.contains(QStringLiteral("letters up to the number %1 (100 times Z)").arg(Tool::MAXIMUM_LETTER_NUMBER)));
    QCOMPARE(Tool::formatNumber(QStringLiteral("@"), Style::UppercaseLetters, 2600, 1), QString(100, QLatin1Char('Z')));
    QVERIFY(!Tool::checkNumbers(Style::UppercaseLetters, 2600, 2).isEmpty());
    QVERIFY(Tool::checkNumbers(Style::UppercaseLetters, 2599, 2).isEmpty());
    QVERIFY(style.contains(QStringLiteral("more than %1 characters").arg(Tool::MAXIMUM_FORMAT_LENGTH)));
    QVERIFY(Tool::checkFormat(QString(Tool::MAXIMUM_FORMAT_LENGTH, QLatin1Char('@'))).isEmpty());
    QVERIFY(!Tool::checkFormat(QString(Tool::MAXIMUM_FORMAT_LENGTH + 1, QLatin1Char('@'))).isEmpty());
    QVERIFY(!Tool::checkFormat(QStringLiteral("Page\n@")).isEmpty());
    QVERIFY(!Tool::checkFormat(QStringLiteral(" ")).isEmpty());

    // The position: the distance and the box of a preset, the corner of a custom box
    QVERIFY(position.contains(QStringLiteral("(%1 mm by default)").arg(Tool::DEFAULT_DISTANCE_MM)));
    QVERIFY(position.contains(QStringLiteral("The box of a preset is 200 × 24 pt.")));
    QCOMPARE(qRound(Tool::DEFAULT_BOX_WIDTH_MM * 72.0 / 25.4), 200);
    QCOMPARE(qRound(Tool::DEFAULT_BOX_HEIGHT_MM * 72.0 / 25.4), 24);
    const QSizeF a4(210.0, 297.0);
    const QSizeF a5(148.0, 210.0);
    QCOMPARE(Tool::getCustomBox(a5, a4, QRectF(150, 10, 50, 10)), QRectF(88, 10, 50, 10));    // upper right quarter: 10 mm from the right edge and the top
    QCOMPARE(Tool::getMirroredBox(a4, QRectF(150, 10, 50, 10)), QRectF(10, 10, 50, 10));
    QVERIFY(position.contains(QStringLiteral("the corner of the quarter of the page, in which the middle of the box is")));

    // The font size
    QVERIFY(font.contains(QStringLiteral("The size is %1 to %2 pt").arg(Tool::MINIMUM_FONT_SIZE).arg(Tool::MAXIMUM_FONT_SIZE)));
}

void AppToolPageNumbersHelpTest::helpOpensToolTopic()
{
    // F1 in the open tool shows the topic of the tool - not the page Tools, which a tool without a topic gets
    using H = AppToolPageNumbersHelpTestHelper;
    pdftest::AppToolShellFixture fixture;
    QVERIFY(fixture.window);
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFDocumentToolShell> shell;
    QVERIFY(H::openTool(fixture, &tab, &shell));
    pdf::PDFAppToolDocumentPage* page = qobject_cast<pdf::PDFAppToolDocumentPage*>(tab->getPage());
    QVERIFY(page);
    QCOMPARE(page->getHelpTopic(), QString::fromLatin1(H::TOPIC_ID));
    fixture.window->getCommandAction(pdf::PDFAppCommands::help())->trigger();
    pdftest::AppToolShellFixture::settle();
    QCOMPARE(fixture.getShownHelpTopic(), QString::fromLatin1(H::TOPIC_ID));
}

void AppToolPageNumbersHelpTest::helpNamesExistInTool()
{
    // A name in bold is a name the open tool shows: a title of a card or of a section, a label, a button, a row of the
    // menus of the style and of the format, a text of the panel of the position, the confirmation
    using H = AppToolPageNumbersHelpTestHelper;
    pdf::PDFAppHelpTopic topic;
    QStringList errors;
    QVERIFY2(H::parseTopic(&topic, &errors), qPrintable(errors.join(QStringLiteral("\n"))));

    pdftest::AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFDocumentToolShell> shell;
    pdf::PDFAppPageNumbersToolGUI* gui = H::openTool(fixture, &tab, &shell);
    QVERIFY(gui);

    // The panels of a tool live in the panels of the window, beside the page of the tab
    std::set<QString> texts;
    H::collectTexts(tab->getPage(), &texts);
    if (gui->getPageSelection())
    {
        H::collectTexts(gui->getPageSelection()->window(), &texts);
    }
    for (int i = 0; gui->getFormatRow(i); ++i)
    {
        H::addText(gui->getFormatRow(i)->getTitle(), &texts);
    }
    H::collectTexts(gui->getPositionPanel(), &texts);
    H::addText(gui->getConfirmText(), &texts);

    static const QRegularExpression bold(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
    int count = 0;
    QStringList missing;
    for (QRegularExpressionMatchIterator it = bold.globalMatch(topic.markdown); it.hasNext();)
    {
        const QString name = it.next().captured(1);
        ++count;
        if (!texts.count(name))
        {
            missing << name;
        }
    }
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("The tool does not show the names: ") + missing.join(QStringLiteral(", "))));
    QVERIFY(count >= 15);
    QVERIFY(H::closeTool(shell));
}

void AppToolPageNumbersHelpTest::whatsNewHasPageNumbers()
{
    // What's New of 2.0.0.0 names the tool under New tools and has its highlight; the page shows the row of the tool
    using H = AppToolPageNumbersHelpTestHelper;
    const std::shared_ptr<const pdf::PDFWhatsNewCatalog> builtin = pdf::PDFWhatsNewCatalog::getBuiltin();
    QVERIFY(builtin && builtin->getErrors().isEmpty());

    // The text of the resource in a catalog of the test: the parser accepts any tool, so that a wrong id reaches the
    // page, which must skip it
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

    // A page without a context (deleted at the end on purpose)
    std::unique_ptr<pdf::PDFAppWhatsNewPage, pdftest::AppDocumentFixture::DeleteNow> page(new pdf::PDFAppWhatsNewPage(nullptr));
    page->setCatalog(catalog);
    QVERIFY(page->setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/whats-new/2.0.0.0"))));
    int rows = 0;
    for (const pdf::PDFToolRow* row : page->getToolRows())
    {
        if (row->property("pdf4qtToolId").toString() == QLatin1String(H::TOOL_ID))
        {
            ++rows;
            QCOMPARE(row->getName(), QStringLiteral("Add Page Numbers"));
        }
    }
    QCOMPARE(rows, 1);

    // The row follows edit.content, the order of the catalog
    const qsizetype content = release->newTools.indexOf(QStringLiteral("edit.content"));
    QVERIFY(content >= 0);
    QCOMPARE(release->newTools.value(content + 1), QString::fromLatin1(H::TOOL_ID));
    bool hasHighlight = false;
    for (const pdf::PDFWhatsNewHighlight& highlight : release->highlights)
    {
        hasHighlight = hasHighlight || highlight.description.startsWith(QStringLiteral("Add Page Numbers "));
    }
    QVERIFY(hasHighlight);
}

QTEST_MAIN(AppToolPageNumbersHelpTest)

#include "tst_apptoolpagenumbershelptest.moc"
