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

// Scan to PDF: its help page (resources/help/tool-convert-scan.md), F1 and What's New against the program. The model is
// tst_apptoolocrhelptest.cpp: a name in bold is a text of the sources of the tool, a message in italics is a title of the
// tool, a key is one the tool answers, a number is one of the code.

#include "apptoolowntabfixture.h"
#include "testscannerbackend.h"

#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocumenttab.h"
#include "pdfapphelpcatalog.h"
#include "pdfappmainwindow.h"
#ifndef PDF4QT_NO_MCP
#include "pdfappmcpcatalogtools.h"
#endif
#include "pdfapproute.h"
#include "pdfappscanedits.h"
#include "pdfappscanstage.h"
#include "pdfappscanstates.h"
#include "pdfappscantexts.h"
#include "pdfapptoolgui_scan.h"
#include "pdfapptooltab.h"
#include "pdfappwhatsnewpage.h"
#include "pdfcomponentrows.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfscannedpage.h"
#include "pdfwhatsnew.h"

#include <QAbstractButton>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QRegularExpression>
#include <QtTest>

#include <memory>
#include <set>

using Kind = pdf::PDFScannerError::Kind;
using Phase = pdf::PDFAppScanWorkspace::Phase;

class ScanHelpTestHelper
{
public:
    ScanHelpTestHelper() = delete;

    static QString toolId() { return QStringLiteral("convert.scan"); }
    static QString topicId() { return QStringLiteral("tool-convert-scan"); }

    static QString readFile(const QString& path)
    {
        QFile file(path);
        return file.open(QFile::ReadOnly) ? QString::fromUtf8(file.readAll()).replace(QStringLiteral("\r\n"), QStringLiteral("\n")) : QString();
    }

    /// The topic of the resources; without an id on an error
    static pdf::PDFAppHelpTopic getTopic()
    {
        pdf::PDFAppHelpTopic topic;
        QStringList errors;
        if (!pdf::PDFAppHelpCatalog::parseTopic(topicId(), readFile(QStringLiteral(":/help/%1.md").arg(topicId())), &topic, &errors))
        {
            qWarning("%s", qPrintable(errors.join(QLatin1Char('\n'))));
            return pdf::PDFAppHelpTopic();
        }
        return topic;
    }

    /// The text of a section, without its title; empty = no such section
    static QString getSection(const QString& title)
    {
        const QString markdown = getTopic().markdown;
        const QString heading = QStringLiteral("### %1\n").arg(title);
        const qsizetype begin = markdown.indexOf(heading);
        return begin < 0 ? QString() : markdown.mid(begin + heading.size()).section(QStringLiteral("\n### "), 0, 0);
    }

    static QStringList getMatches(const QString& text, const char* pattern)
    {
        const QRegularExpression expression(QString::fromLatin1(pattern));
        QStringList matches;
        for (QRegularExpressionMatchIterator it = expression.globalMatch(text); it.hasNext();)
        {
            const QString match = it.next().captured(1);
            if (!matches.contains(match))
            {
                matches << match;
            }
        }
        return matches;
    }

    static QStringList getBoldNames(const QString& markdown) { return getMatches(markdown, "\\*\\*([^*]+)\\*\\*"); }
    static QStringList getItalicNames(const QString& markdown) { return getMatches(markdown, "(?<!\\*)\\*([^*\\n]+)\\*(?!\\*)"); }

    /// A text as the user reads it: without the mnemonic, each number is N
    static QString normalize(QString text)
    {
        static const QRegularExpression number(QStringLiteral("%L?n|%[1-9]|\\d+"));
        text.remove(QLatin1Char('&'));
        text.replace(number, QStringLiteral("N"));
        return text.trimmed();
    }

    /// The texts of the tr() of the sources of the tool, of the shell around it and of the dialog of the result
    static std::set<QString> getSourceTexts()
    {
        static const QRegularExpression expression(QStringLiteral("\\btr\\(\\s*\"((?:[^\"\\\\]|\\\\.)*)\""));
        std::set<QString> texts;
        const QDir directory(QStringLiteral(PDF4QT_SOURCE_DIRECTORY "/Pdf4QtLibApp/sources/tools"));
        const QStringList filters = { QStringLiteral("pdfappscan*.cpp"), QStringLiteral("pdfapptoolgui_scan.cpp"), QStringLiteral("pdfapptoolresultdialog.cpp"),
                                      QStringLiteral("pdfapptoolspage.cpp"), QStringLiteral("pdfapptooltoolbar.cpp") };
        for (const QString& fileName : directory.entryList(filters, QDir::Files))
        {
            for (QRegularExpressionMatchIterator it = expression.globalMatch(readFile(directory.filePath(fileName))); it.hasNext();)
            {
                texts.insert(normalize(it.next().captured(1)));
            }
        }
        return texts;
    }

    /// The titles, which the user sees for the kind of an error: over the page and instead of it
    static QStringList getTitles(Kind kind)
    {
        pdf::PDFAppScanCanvasFacts facts;
        facts.phase = Phase::Ready;
        facts.pageCount = 1;
        facts.unavailability = kind;
        if (kind == Kind::LibraryMissing || kind == Kind::NotAvailable)
        {
            facts.phase = Phase::Unavailable;
            facts.pageCount = 0;
            return { facts.getStateContent().title };
        }
        facts.scanError = kind;
        return { facts.getMessageContent().title };
    }
};

using H = ScanHelpTestHelper;

class AppToolScanHelpTest : public QObject
{
    Q_OBJECT

private slots:
    void topicHead();
    void topicSections();
    void namesAreTextsOfTheTool();
    void namesShownByTheTool();
    void messagesOfTheTool();
    void keysOfTheTool();
    void numbers();
    void closeOfTheTool();
    void helpOpensTheTopic_data();
    void helpOpensTheTopic();
    void whatsNew();
};

void AppToolScanHelpTest::topicHead()
{
    const std::shared_ptr<const pdf::PDFAppHelpCatalog> catalog = pdf::PDFAppHelpCatalog::getBuiltin();
    QVERIFY(catalog && catalog->findTopic(H::topicId()));
    const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(H::toolId());
    QVERIFY(tool);
    const pdf::PDFAppHelpTopic topic = H::getTopic();
    QCOMPARE(topic.id, H::topicId());
    QCOMPARE(topic.title, tool->getTitle());
    QCOMPARE(topic.categoryId, QStringLiteral("tools"));
    QCOMPARE(catalog->getToolTopic(*tool), H::topicId());

    // Who looks for the tool by its words finds its page by the same ones
    for (const QString& keyword : tool->getKeywords())
    {
        QVERIFY2(topic.keywords.contains(keyword), qPrintable(keyword));
    }

    // The pages, to which it leads, exist
    QVERIFY(!topic.related.isEmpty());
    for (const QString& link : H::getMatches(topic.markdown, "\\]\\((/help/[^)#]+)") + topic.related.filter(QStringLiteral("/help/")))
    {
        QVERIFY2(catalog->findTopic(link.section(QLatin1Char('/'), 2, 2)), qPrintable(link));
    }

    // "The tool is not available to AI assistants"
#ifndef PDF4QT_NO_MCP
    QVERIFY(pdf::PDFAppMcpCatalogTools::isExcluded(H::toolId()));
#endif
    QVERIFY(H::getSection(QStringLiteral("Assistants")).contains(QStringLiteral("not available")));
}

void AppToolScanHelpTest::topicSections()
{
    QStringList headings;
    for (const pdf::PDFAppMarkdownHeading& heading : H::getTopic().headings)
    {
        QCOMPARE(heading.level, 3);
        headings << heading.text;
    }
    QCOMPARE(headings, QStringList({ "Step by step", "The settings", "Choose the resolution", "Scan only a part of the glass", "Scan More and Stop", "Arrange the pages", "Remove blank pages",
                                     "The result", "When you close the tool", "Keyboard and mouse", "When something does not work", "Assistants" }));
}

void AppToolScanHelpTest::namesAreTextsOfTheTool()
{
    std::set<QString> texts = H::getSourceTexts();
    QVERIFY(texts.size() > 200);

    // The titles of the other tools, the keys of the keyboard and the names, whose rest is a name of the user
    for (const char* toolId : { "convert.scan", "convert.ocr", "pages.prepare-scans", "optimize.compress" })
    {
        const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(QString::fromLatin1(toolId));
        QVERIFY2(tool, toolId);
        texts.insert(tool->getTitle());
        texts.insert(tool->getTitle().section(QStringLiteral(" (OCR)"), 0, 0));
    }
    QVERIFY(texts.count(QStringLiteral("Add to N")));
    texts.insert(QStringLiteral("Add to"));
    texts.insert(QStringLiteral("Open Scan to PDF"));       // "Open %1" of the page Tools
    static const QRegularExpression key(QStringLiteral("^(Ctrl|Shift|Esc|FN|Ctrl\\+([A-Z]|Enter))$"));

    QStringList missing;
    const QStringList names = H::getBoldNames(H::getTopic().markdown);
    QVERIFY(names.size() > 50);
    for (const QString& name : names)
    {
        const QString text = H::normalize(name);
        if (!texts.count(text) && !key.match(text).hasMatch())
        {
            missing << name;
        }
    }
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("Not a text of the tool: ") + missing.join(QStringLiteral(" | "))));
}

void AppToolScanHelpTest::namesShownByTheTool()
{
    // The names, which every user meets, in the open tool with three pages, one of them blank
    pdftest::AppToolOwnTabFixture fixture;
    const std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setBlankPages({ 2 });
    fixture.context->setScannerBackend(scanner);
    pdf::PDFAppDocumentTab* tab = fixture.openDocument(2);
    QVERIFY(tab);
    const pdf::PDFDocumentToolShell* shell = fixture.openTool(tab, H::toolId());
    pdf::PDFAppScanToolGUI* gui = shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QTRY_COMPARE(workspace->getPhase(), Phase::Ready);
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.source = pdf::PDFScanSource::Feeder;
    settings.resolution = 75;
    settings.paper = pdf::PDFAppScanPaper::A5;
    workspace->setSettings(settings);
    QVERIFY(workspace->startScan());
    QTRY_VERIFY(!workspace->isScanning());
    pdftest::AppToolShellFixture::settle();

    std::set<QString> shown;
    for (const QWidget* widget : fixture.window->findChildren<QWidget*>())
    {
        const QAbstractButton* button = qobject_cast<const QAbstractButton*>(widget);
        const QLabel* label = qobject_cast<const QLabel*>(widget);
        shown.insert(button ? button->text() : (label ? label->text() : QString()));
        shown.insert(widget->accessibleName());
        shown.insert(widget->toolTip());
    }
    const QStringList bold = H::getBoldNames(H::getTopic().markdown);
    for (const char* text : { "Scan More", "Preview", "Destination", "Sheets", "Quality", "Selected page", "Create PDF" })
    {
        const QString name = QString::fromLatin1(text);
        QVERIFY2(shown.count(name), text);
        QVERIFY2(bold.contains(name), text);
    }
    QVERIFY(std::any_of(shown.cbegin(), shown.cend(), [](const QString& text) { return text.startsWith(QStringLiteral("Remove Blank Pages")); }));
}

void AppToolScanHelpTest::messagesOfTheTool()
{
    // Each message in italics is one of the tool, and each error of a scanner has its row
    const QString section = H::getSection(QStringLiteral("When something does not work"));
    const QStringList messages = H::getItalicNames(section);
    const std::set<QString> texts = H::getSourceTexts();
    for (const QString& message : messages)
    {
        QVERIFY2(texts.count(H::normalize(message)), qPrintable(message));
    }
    for (int kind = int(Kind::NotAvailable); kind <= int(Kind::PageTooLarge); ++kind)
    {
        for (const QString& title : H::getTitles(Kind(kind)))
        {
            QVERIFY(!title.isEmpty());
            QVERIFY2(messages.contains(title), qPrintable(title));
        }
    }

    // The packages, and the button of the state without the library
    pdf::PDFAppScanCanvasFacts facts;
    facts.phase = Phase::Unavailable;
    facts.unavailability = Kind::LibraryMissing;
    const pdf::PDFAppScanStateContent content = facts.getStateContent();
    QCOMPARE(content.advices.size(), size_t(3));
    const QString row = section.section(content.title, 1, 1).section(QLatin1Char('\n'), 0, 0);
    for (const pdf::PDFAppScanStateContent::Advice& advice : content.advices)
    {
        QVERIFY2(row.contains(QStringLiteral("`%1`").arg(advice.text.section(QLatin1Char(' '), 1))), qPrintable(advice.text));
        QVERIFY2(row.contains(advice.title), qPrintable(advice.title));
    }
    QVERIFY2(row.contains(QStringLiteral("**%1**").arg(content.actionText)), qPrintable(row));
}

void AppToolScanHelpTest::keysOfTheTool()
{
    // The words of the table for each sequence of the tool (the arrows are four sequences)
    const QString section = H::getSection(QStringLiteral("Keyboard and mouse"));
    QStringList cells;
    for (const QString& line : section.split(QLatin1Char('\n')))
    {
        cells << line.section(QLatin1Char('|'), 1, 1).trimmed();
    }
    const auto isNamed = [&cells](const QString& text) { return std::any_of(cells.cbegin(), cells.cend(), [&text](const QString& cell) { return cell.contains(text); }); };
    const std::map<QString, QString> words = { { "F5", "F5" }, { "Left", "Arrows" }, { "Home", "Home" }, { "End", "End" }, { "PgUp", "Page Up" }, { "PgDown", "Page Down" },
                                               { "Ctrl+Left", "Ctrl with an arrow" }, { "Ctrl+Space", "Ctrl+Space" }, { "Ctrl+A", "Ctrl+A" }, { "F4", "F4" }, { "Shift+F4", "Shift+F4" },
                                               { "Alt+Left", "Alt with an arrow" }, { "Del", "Delete" }, { "Backspace", "Backspace" } };
    std::set<QString> sequences;
    pdf::PDFAppScanWorkspace workspace(nullptr, nullptr);
    pdf::PDFAppScanEdits edits(&workspace, nullptr);
    std::vector<pdf::PDFAppToolKeyGroup> groups = edits.getKeyGroups();
    groups.push_back(pdf::PDFAppScanToolGUI::getKeyGroup());
    for (const pdf::PDFAppToolKeyGroup& group : groups)
    {
        for (const pdf::PDFAppToolKey& key : group.keys)
        {
            for (const QKeySequence& sequence : key.sequences)
            {
                sequences.insert(sequence.toString(QKeySequence::PortableText));
            }
        }
    }
    for (const auto& [sequence, word] : words)
    {
        QVERIFY2(sequences.count(sequence), qPrintable(sequence));
        QVERIFY2(isNamed(word), qPrintable(word));
    }

    // Every other sequence is one of the arrows or of the ends with Shift, which the table says in words
    static const QRegularExpression arrow(QStringLiteral("^((Ctrl|Shift|Alt)\\+)?(Left|Right|Up|Down)$|^Shift\\+(Home|End)$"));
    for (const QString& sequence : sequences)
    {
        QVERIFY2(words.count(sequence) || arrow.match(sequence).hasMatch(), qPrintable(sequence));
    }
    QVERIFY(section.contains(QStringLiteral("the arrows, Home and End with Shift select more pages")));

    // The frame of the preview: the arrows alone, with Ctrl, with Shift
    for (const pdf::PDFAppToolKey& key : pdf::PDFAppScanAreaFrame::getKeyGroup().keys)
    {
        QCOMPARE(key.sequences.size(), qsizetype(4));
    }
    QVERIFY(section.contains(QStringLiteral("Arrows on the frame of the preview, with Ctrl by larger steps")));
    QVERIFY(isNamed(QStringLiteral("Esc")));
}

void AppToolScanHelpTest::numbers()
{
    const QString resolutions = H::getSection(QStringLiteral("Choose the resolution"));
    QCOMPARE(pdf::PDFDocumentToolScan::DEFAULT_RESOLUTION, 300);
    QVERIFY(H::getSection(QStringLiteral("Step by step")).contains(QStringLiteral("Color, 300 dpi")));
    const pdf::PDFAppScanSettings settings;
    QCOMPARE(settings.resolution, 300);
    QCOMPARE(settings.mode, pdf::PDFScanMode::Color);
    QVERIFY(resolutions.contains(QStringLiteral("16 times more than at 300 dpi")));
    QVERIFY(pdf::PDFAppScanTexts::getHugeResolutionText(1200).contains(QStringLiteral("16 times more data than 300 dpi")));

    // An A4 page in color: 3 bytes for each of its pixels
    const double pixels = 210.0 / 25.4 * 1200.0 * 297.0 / 25.4 * 1200.0;
    QCOMPARE(qRound(pixels * 3.0 / 1024.0 / 1024.0 / 100.0), 4);
    QVERIFY(resolutions.contains(QStringLiteral("about 400 MB for one A4 page in color")));

    // Each recommended resolution has its description in the menu; the finest one is the warned one
    QVERIFY(pdf::PDFAppScanTexts::isResolutionHuge(1200));
    QVERIFY(!pdf::PDFAppScanTexts::isResolutionHuge(600));
    QVERIFY(H::getItalicNames(resolutions).contains(QStringLiteral("Very large pages")));

    // The example of a page, which is refused before the scan, is one; the recommended A4 is not
    QVERIFY(resolutions.contains(QStringLiteral("**Legal** at 1200 dpi")));
    QVERIFY(!pdf::PDFScannedPageCoder::isStorable(QSizeF(215.9, 355.6), 1200));
    QVERIFY(pdf::PDFScannedPageCoder::isStorable(QSizeF(210.0, 297.0), 1200));
}

void AppToolScanHelpTest::closeOfTheTool()
{
    // The three answers of the question are described by their names
    pdftest::AppToolOwnTabFixture fixture;
    fixture.context->setScannerBackend(TestScannerBackend::createStandard());
    pdf::PDFAppToolTab* tab = fixture.createToolTab(H::toolId());
    const pdf::PDFDocumentToolShell* shell = tab ? pdftest::AppToolOwnTabFixture::getShell(tab) : nullptr;
    pdf::PDFAppScanToolGUI* gui = shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
    QVERIFY(gui);
    QTRY_COMPARE(gui->getWorkspace()->getPhase(), Phase::Ready);
    pdf::PDFAppScanSettings settings = gui->getWorkspace()->getSettings();
    settings.source = pdf::PDFScanSource::Feeder;
    settings.resolution = 75;
    gui->getWorkspace()->setSettings(settings);
    QVERIFY(gui->getWorkspace()->startScan());
    QTRY_VERIFY(!gui->getWorkspace()->isScanning());
    const pdf::PDFAppToolCloseQuestion question = gui->getCloseQuestion();
    QStringList items;
    for (const QString& line : H::getSection(QStringLiteral("When you close the tool")).split(QLatin1Char('\n')))
    {
        if (line.startsWith(QStringLiteral("- ")))
        {
            items << H::getBoldNames(line).value(0);
        }
    }
    QCOMPARE(items, QStringList({ question.keepText, question.actionText, question.discardText }));
}

void AppToolScanHelpTest::helpOpensTheTopic_data()
{
    QTest::addColumn<bool>("isInDocument");
    QTest::newRow("own tab") << false;
    QTest::newRow("tab of a document") << true;
}

void AppToolScanHelpTest::helpOpensTheTopic()
{
    // F1 in the open tool shows its own topic, not the page Tools
    QFETCH(bool, isInDocument);
    pdftest::AppToolOwnTabFixture fixture;
    fixture.context->setScannerBackend(TestScannerBackend::createStandard());
    if (isInDocument)
    {
        pdf::PDFAppDocumentTab* tab = fixture.openDocument(2);
        QVERIFY(tab && fixture.openTool(tab, H::toolId()));
    }
    else
    {
        QVERIFY(fixture.createToolTab(H::toolId()));
    }
    fixture.window->getCommandAction(pdf::PDFAppCommands::help())->trigger();
    pdftest::AppToolShellFixture::settle();
    QCOMPARE(fixture.getShownHelpTopic(), H::topicId());
}

void AppToolScanHelpTest::whatsNew()
{
    // The highlight with the icon of the tool and the row, which opens it
    const std::shared_ptr<const pdf::PDFWhatsNewCatalog> catalog = pdf::PDFWhatsNewCatalog::getBuiltin();
    QVERIFY(catalog);
    const pdf::PDFWhatsNewRelease* release = catalog->findRelease(QVersionNumber({ 2, 0, 0, 0 }));
    QVERIFY(release);
    const auto highlight = std::find_if(release->highlights.cbegin(), release->highlights.cend(), [](const pdf::PDFWhatsNewHighlight& item) { return item.title == QStringLiteral("Scan to PDF"); });
    QVERIFY(highlight != release->highlights.cend());
    QCOMPARE(highlight->iconName, pdf::PDFDocumentToolCatalog::findTool(H::toolId())->getIconName());

    std::unique_ptr<pdf::PDFAppWhatsNewPage, pdftest::AppDocumentFixture::DeleteNow> page(new pdf::PDFAppWhatsNewPage(nullptr));
    page->setCatalog(*catalog);
    QVERIFY(page->setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/whats-new/2.0.0.0"))));
    QStringList names;
    for (const pdf::PDFToolRow* row : page->getToolRows())
    {
        if (row->property("pdf4qtToolId").toString() == H::toolId())
        {
            names << row->getName();
        }
    }
    QCOMPARE(names, QStringList({ "Scan to PDF" }));
}

QTEST_MAIN(AppToolScanHelpTest)

#include "tst_apptoolscanhelptest.moc"
