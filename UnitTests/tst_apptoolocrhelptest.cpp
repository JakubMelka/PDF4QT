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

// Recognize Text (OCR), stage O7, package HELP: the help pages of Recognize Text, Batch Recognize Text, Prepare Scanned
// Pages and of the language manager (resources/help), F1, the pages that lead to them and What's New. The model is
// tst_apptoolpagenumbershelptest.cpp.
//
// A number of a page is compared with the constant or the default of the code, a sentence is written here by hand. A name
// in bold is a text of the sources of its tool: most of them are in menus, cards and questions that exist only in some
// state of the tool, so the names are looked up in the tr() of the sources; the names every user meets first are looked
// up in the open tool too.

#include "appdocumentfixture.h"
#include "apptoolowntabfixture.h"
#include "apptoolshellfixture.h"

#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfapphelpcatalog.h"
#include "pdfappmainwindow.h"
#ifndef PDF4QT_NO_MCP
#include "pdfappmcpcatalogtools.h"
#include "pdfappmcpocraction.h"
#endif
#include "pdfappocrlanguagemanager.h"
#include "pdfappocrregionmodes.h"
#include "pdfapppreparecanvas.h"
#include "pdfapproute.h"
#include "pdfappsettingrow.h"
#include "pdfappsettingssection_general.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolspage.h"
#include "pdfapptooltab.h"
#include "pdfappwhatsnewpage.h"
#include "pdfcomponentrows.h"
#include "pdfcomponentsections.h"
#include "pdfdocumenttoolshell.h"
#include "pdfwhatsnew.h"

#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfocrbatchjob.h"
#include "pdfocrconfiguration.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrproject.h"
#include "pdfocrrunplanner.h"
#include "pdfocrsettings.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfscanpreparation.h"
#include "pdfscanpreparationsession.h"

#include <QAbstractButton>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <cmath>
#include <memory>
#include <set>

class AppToolOcrHelpTestHelper
{
public:
    AppToolOcrHelpTestHelper() = delete;

    static QString readFile(const QString& path)
    {
        QFile file(path);
        if (!file.open(QFile::ReadOnly))
        {
            return QString();
        }
        return QString::fromUtf8(file.readAll()).replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    }

    static QString getSourcePath(const QString& path) { return QDir(QStringLiteral(PDF4QT_SOURCE_DIRECTORY)).filePath(path); }

    /// The topic of the resources; without an id on an error
    static pdf::PDFAppHelpTopic getTopic(const QString& topicId)
    {
        pdf::PDFAppHelpTopic topic;
        QStringList errors;
        if (!pdf::PDFAppHelpCatalog::parseTopic(topicId, readFile(QStringLiteral(":/help/%1.md").arg(topicId)), &topic, &errors))
        {
            qWarning("%s", qPrintable(errors.join(QStringLiteral("\n"))));
            return pdf::PDFAppHelpTopic();
        }
        return topic;
    }

    /// The names in bold, each once
    static QStringList getBoldNames(const QString& markdown)
    {
        static const QRegularExpression bold(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
        QStringList names;
        for (QRegularExpressionMatchIterator it = bold.globalMatch(markdown); it.hasNext();)
        {
            const QString name = it.next().captured(1);
            if (!names.contains(name))
            {
                names << name;
            }
        }
        return names;
    }

    /// The first cells of the rows of the table that follows \p header (without the header and the line under it)
    static QStringList getFirstCells(const QString& markdown, const QString& header)
    {
        QStringList cells;
        const QStringList lines = markdown.split(QLatin1Char('\n'));
        for (qsizetype i = lines.indexOf(header) + 2; i >= 2 && i < lines.size() && lines[i].startsWith(QLatin1Char('|')); ++i)
        {
            cells << lines[i].section(QLatin1Char('|'), 1, 1).trimmed();
        }
        return cells;
    }

    /// A text as the user reads it: without the mnemonic, a number is N as in the help ("Recognize %Ln Pages")
    static QString normalize(QString text)
    {
        static const QRegularExpression number(QStringLiteral("%L?n|%L?[1-9]"));
        text.replace(QStringLiteral("\\\""), QStringLiteral("\""));
        text.remove(QLatin1Char('&'));
        text.replace(number, QStringLiteral("N"));
        return text.trimmed();
    }

    /// The texts of the tr() of the sources of the tools whose names match \p filters and not \p excluded
    static std::set<QString> getSourceTexts(const QStringList& filters, const QString& excluded)
    {
        static const QRegularExpression text(QStringLiteral("\\b(?:tr|QT_TR_NOOP)\\(\\s*\"((?:[^\"\\\\]|\\\\.)*)\""));
        std::set<QString> texts;
        const QDir directory(getSourcePath(QStringLiteral("Pdf4QtLibApp/sources/tools")));
        for (const QString& fileName : directory.entryList(filters, QDir::Files))
        {
            if (!excluded.isEmpty() && fileName.contains(excluded))
            {
                continue;
            }
            for (QRegularExpressionMatchIterator it = text.globalMatch(readFile(directory.filePath(fileName))); it.hasNext();)
            {
                const QString name = normalize(it.next().captured(1));
                texts.insert(name);
                if (name.endsWith(QStringLiteral(" (N/N)")))
                {
                    // "Stop (3/8)": the help names the button without its counts
                    texts.insert(name.chopped(6));
                }
            }
        }
        return texts;
    }

    /// The texts of the widgets under \p root: buttons, labels, titles of the cards, tooltips, accessible names
    static std::set<QString> getShownTexts(const QWidget* root)
    {
        std::set<QString> texts;
        for (const QWidget* widget : root->findChildren<QWidget*>())
        {
            QStringList parts = { widget->toolTip(), widget->accessibleName() };
            if (const QAbstractButton* button = qobject_cast<const QAbstractButton*>(widget))
            {
                parts << button->text();
            }
            else if (const QLabel* label = qobject_cast<const QLabel*>(widget))
            {
                parts << label->text();
            }
            else if (const pdf::PDFExpanderCard* card = qobject_cast<const pdf::PDFExpanderCard*>(widget))
            {
                parts << card->getTitle();
            }
            for (const QString& part : parts)
            {
                for (const QString& line : part.split(QLatin1Char('\n')))
                {
                    texts.insert(normalize(line));
                }
            }
        }
        return texts;
    }

    static QStringList getMissing(const QStringList& names, const std::set<QString>& texts)
    {
        QStringList missing;
        for (const QString& name : names)
        {
            if (!texts.count(name))
            {
                missing << name;
            }
        }
        return missing;
    }

    /// The tool of a document tab, opened over three pages
    static pdf::PDFDocumentToolShell* openTool(pdftest::AppToolShellFixture& fixture, const QString& toolId)
    {
        pdf::PDFAppDocumentTab* tab = fixture.openDocument(3);
        if (!tab || !pdftest::AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        pdf::PDFDocumentToolShell* shell = fixture.openTool(tab, toolId);
        pdftest::AppToolShellFixture::settle();
        return shell;
    }
};

using H = AppToolOcrHelpTestHelper;

class AppToolOcrHelpTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();

    void topicHeads_data();
    void topicHeads();
    void topicSections_data();
    void topicSections();
    void namesAreTextsOfTheSources_data();
    void namesAreTextsOfTheSources();
    void namesShownByTheOpenTool_data();
    void namesShownByTheOpenTool();
    void numbersOfRecognizeText();
    void numbersOfTheBatch();
    void numbersOfPrepareScans();
    void numbersOfTheLanguages();
    void requestOfADownload();
    void repositoriesOfTheModels();
    void standardsOfACopy();
    void openResultOfTheBatch();
    void keysOfTheReview();
    void keysOfPrepareScans();
    void helpOpensTheTopic_data();
    void helpOpensTheTopic();
    void settingsRow();
    void numberOfTools();
#ifndef PDF4QT_NO_MCP
    void toolsOfTheAssistant();
#endif
    void linksToRecognizeText();
    void whatsNew();

private:
    QTemporaryDir m_temporaryDirectory;
};

void AppToolOcrHelpTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
}

void AppToolOcrHelpTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrHelpTest::topicHeads_data()
{
    QTest::addColumn<QString>("topicId");
    QTest::addColumn<QString>("toolId");
    QTest::addColumn<QString>("title");
    QTest::addColumn<QStringList>("related");

    QTest::newRow("ocr") << "tool-convert-ocr" << "convert.ocr" << "Recognize Text (OCR)"
                         << QStringList{ "/tools/convert.ocr", "/help/tool-convert-ocr-batch", "/help/tool-pages-prepare-scans", "/help/ocr-languages", "/help/tools" };
    QTest::newRow("batch") << "tool-convert-ocr-batch" << "convert.ocr-batch" << "Batch Recognize Text"
                           << QStringList{ "/tools/convert.ocr-batch", "/help/tool-convert-ocr", "/help/ocr-languages", "/help/tools" };
    QTest::newRow("prepare") << "tool-pages-prepare-scans" << "pages.prepare-scans" << "Prepare Scanned Pages"
                             << QStringList{ "/tools/pages.prepare-scans", "/help/tool-convert-ocr", "/help/tools" };
    QTest::newRow("languages") << "ocr-languages" << QString() << "Languages of text recognition"
                               << QStringList{ "/settings/general#text-recognition-models", "/tools/convert.ocr", "/tools/convert.ocr-batch", "/help/settings-general" };
}

void AppToolOcrHelpTest::topicHeads()
{
    // The head of a topic: the title of the tool, the words the catalog finds the tool by, the pages it leads to
    QFETCH(QString, topicId);
    QFETCH(QString, toolId);
    QFETCH(QString, title);
    QFETCH(QStringList, related);

    const std::shared_ptr<const pdf::PDFAppHelpCatalog> catalog = pdf::PDFAppHelpCatalog::getBuiltin();
    QVERIFY(catalog && catalog->findTopic(topicId));
    const pdf::PDFAppHelpTopic topic = H::getTopic(topicId);
    QCOMPARE(topic.id, topicId);
    QCOMPARE(topic.title, title);
    QCOMPARE(topic.categoryId, QStringLiteral("tools"));
    QCOMPARE(topic.related, related);
    QVERIFY(topic.keywords.contains(QStringLiteral("ocr")) || topicId != QStringLiteral("tool-convert-ocr"));

    if (!toolId.isEmpty())
    {
        const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(toolId);
        QVERIFY(tool);
        QCOMPARE(tool->getTitle(), title);
        QCOMPARE(catalog->getToolTopic(*tool), topicId);
        const QStringList missing = H::getMissing(tool->getKeywords(), std::set<QString>(topic.keywords.cbegin(), topic.keywords.cend()));
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
    }
}

void AppToolOcrHelpTest::topicSections_data()
{
    QTest::addColumn<QString>("topicId");
    QTest::addColumn<QStringList>("sections");

    QTest::newRow("ocr") << "tool-convert-ocr"
                         << QStringList{ "Step by step", "Frequent tasks", "Choose the pages and languages", "Pages that already have text", "Settings of the recognition", "Regions and settings of one page",
                                         "Review the words", "Find and replace", "Write the text layer", "Export", "OCR projects", "Keyboard", "Signed and protected documents",
                                         "When something does not work", "What the tool does not do", "Assistants" };
    QTest::newRow("batch") << "tool-convert-ocr-batch"
                           << QStringList{ "Step by step", "Files and folders", "Settings of the recognition", "Names of the outputs and existing files", "Files that are skipped and why", "Stop",
                                           "When something does not work", "What the tool does not do" };
    QTest::newRow("prepare") << "tool-pages-prepare-scans"
                             << QStringList{ "Step by step", "Frequent tasks", "Detection", "Deskew, split and crop", "The table", "Pages with a text layer", "Signed and protected documents",
                                             "When something does not work", "What the tool does not do" };
    QTest::newRow("languages") << "ocr-languages"
                               << QStringList{ "Fast, Standard and Quality", "Download", "What is sent", "Import", "Remove, Hide / Show", "When something does not work", "Where the files are" };
}

void AppToolOcrHelpTest::topicSections()
{
    QFETCH(QString, topicId);
    QFETCH(QStringList, sections);

    const pdf::PDFAppHelpTopic topic = H::getTopic(topicId);
    QStringList headings;
    for (const pdf::PDFAppMarkdownHeading& heading : topic.headings)
    {
        QCOMPARE(heading.level, 3);
        headings << heading.text;
    }
    QCOMPARE(headings, sections);
    QVERIFY(!topic.markdown.trimmed().startsWith(QLatin1Char('#')));    // A lead paragraph first
}

void AppToolOcrHelpTest::namesAreTextsOfTheSources_data()
{
    QTest::addColumn<QString>("topicId");
    QTest::addColumn<QStringList>("filters");
    QTest::addColumn<QString>("excluded");
    QTest::addColumn<int>("minimum");

    QTest::newRow("ocr") << "tool-convert-ocr" << QStringList{ "pdfappocr*.cpp", "pdfapptoolgui_ocr.cpp" } << "pdfappocrbatch" << 50;
    QTest::newRow("batch") << "tool-convert-ocr-batch" << QStringList{ "pdfappocrbatch*.cpp", "pdfapptoolgui_ocrbatch.cpp" } << QString() << 20;
    QTest::newRow("prepare") << "tool-pages-prepare-scans" << QStringList{ "pdfappprepare*.cpp", "pdfapptoolgui_preparescans.cpp" } << QString() << 18;
    QTest::newRow("languages") << "ocr-languages" << QStringList{ "pdfappocrlanguagemanager*.cpp" } << QString() << 8;
}

void AppToolOcrHelpTest::namesAreTextsOfTheSources()
{
    QFETCH(QString, topicId);
    QFETCH(QStringList, filters);
    QFETCH(QString, excluded);
    QFETCH(int, minimum);

    const pdf::PDFAppHelpTopic topic = H::getTopic(topicId);
    const std::set<QString> texts = H::getSourceTexts(filters, excluded);
    QVERIFY(texts.size() > 50);

    QStringList names = H::getBoldNames(topic.markdown);
    QVERIFY2(names.size() >= minimum, qPrintable(QString::number(names.size())));
    if (topicId == QStringLiteral("tool-convert-ocr"))
    {
        // The choices of a list named in a table
        const QStringList choices = H::getFirstCells(topic.markdown, QStringLiteral("| Choice | What it does |"));
        QCOMPARE(choices.size(), 4);
        names << choices;
    }
    if (topicId == QStringLiteral("ocr-languages"))
    {
        const QStringList sets = H::getFirstCells(topic.markdown, QStringLiteral("| Models | What they are |"));
        QCOMPARE(sets, QStringList({ "Fast", "Standard", "Quality" }));
        names << sets;
    }
    const QStringList missing = H::getMissing(names, texts);
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("Not a text of the tool: ") + missing.join(QStringLiteral(" | "))));
}

void AppToolOcrHelpTest::namesShownByTheOpenTool_data()
{
    QTest::addColumn<QString>("topicId");
    QTest::addColumn<QString>("toolId");
    QTest::addColumn<QStringList>("names");

    QTest::newRow("ocr") << "tool-convert-ocr" << "convert.ocr"
                         << QStringList{ "Settings", "Review", "Find", "Recognition", "Image", "Output", "Models", "Page layout", "Pages that already have text",
                                         "Pages with text and scanned images", "Check Pages", "Regions", "Project", "Export", "Recognize N Pages" };
    QTest::newRow("batch") << "tool-convert-ocr-batch" << "convert.ocr-batch"
                           << QStringList{ "Start Batch", "Suffix", "Exports", "Next to the original file", "Into the folder", "Write the PDF with the text layer",
                                           "Skip files whose outputs already exist", "Write results even if pages fail", "Reduce resolution of large pages", "Pages that already have text",
                                           "Pages with text and scanned images", "Remove the selected file", "Clear the list", "Open result", "Manage…" };
    QTest::newRow("prepare") << "tool-pages-prepare-scans" << "pages.prepare-scans"
                             << QStringList{ "Detect on checked", "Copy to checked", "Reset page", "Prepare Pages", "Straighten the page", "Use detected", "Ignore angles below",
                                             "Split", "Position", "Gutter", "Order", "Crop", "Margin" };
}

void AppToolOcrHelpTest::namesShownByTheOpenTool()
{
    // The names a user meets first: the open tool shows them, and the page writes them in bold
    QFETCH(QString, topicId);
    QFETCH(QString, toolId);
    QFETCH(QStringList, names);

    pdftest::AppToolOwnTabFixture fixture;
    QVERIFY(fixture.window);
    QPointer<pdf::PDFDocumentToolShell> shell;
    if (toolId == QStringLiteral("convert.ocr-batch"))
    {
        pdf::PDFAppToolTab* tab = fixture.createToolTab(toolId);
        QVERIFY(tab);
        shell = pdftest::AppToolOwnTabFixture::getShell(tab);
    }
    else
    {
        shell = H::openTool(fixture, toolId);
    }
    QVERIFY(shell && shell->getGUI());

    std::set<QString> texts = H::getShownTexts(fixture.window);
    static const QRegularExpression digits(QStringLiteral("\\d+"));
    texts.insert(shell->getGUI()->getConfirmText().replace(digits, QStringLiteral("N")));

    const QStringList missing = H::getMissing(names, texts);
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("Not shown by the tool: ") + missing.join(QStringLiteral(" | "))));
    const QStringList bold = H::getBoldNames(H::getTopic(topicId).markdown);
    const QStringList unnamed = H::getMissing(names, std::set<QString>(bold.cbegin(), bold.cend()));
    QVERIFY2(unnamed.isEmpty(), qPrintable(QStringLiteral("Not in the help: ") + unnamed.join(QStringLiteral(" | "))));
}

void AppToolOcrHelpTest::numbersOfRecognizeText()
{
    const QString text = H::getTopic(QStringLiteral("tool-convert-ocr")).markdown;
    using Configuration = pdf::PDFOCRConfiguration;
    using DrawMode = pdf::PDFAppOcrRegionDrawMode;
    const Configuration defaults;

    QVERIFY(text.contains(QStringLiteral("At most %1 languages can be checked.").arg(Configuration::MaximumLanguageCount)));
    QVERIFY(text.contains(QStringLiteral("the review threshold (%1 of 100 by default)").arg(defaults.reviewThreshold)));
    QVERIFY(text.contains(QStringLiteral("**Resolution** is %1 DPI by default; 400 or 600 DPI helps with small print, and a custom value can be %2 to %3 DPI")
                          .arg(defaults.dpi).arg(Configuration::MinimumDpi).arg(Configuration::MaximumDpi)));
    for (int dpi : { 400, 600 })
    {
        const std::vector<int>& offered = Configuration::getStandardResolutions();
        QVERIFY(std::find(offered.cbegin(), offered.cend(), dpi) != offered.cend());
    }

    // The defaults of the two lists and of the compression
    QVERIFY(text.contains(QStringLiteral("| Skip them | The pages are left out (the default) |")));
    QVERIFY(defaults.existingTextPolicy == pdf::PDFOCRExistingTextPolicy::OnlyPagesWithoutText);
    QVERIFY(text.contains(QStringLiteral("**Skip them** (the default), **Recognize the images with the text masked**")));
    QVERIFY(pdf::PDFOCRRunPolicy().mixedPages == pdf::PDFOCRRunPolicy::MixedPages::Skip);
    QVERIFY(text.contains(QStringLiteral("**Compress scanned images** is off at first.")));
    QVERIFY(defaults.compression.mode == pdf::PDFOCRCompressionMode::Off);

    // The bound of the undo is private: its line in the header
    static const QRegularExpression undoSteps(QStringLiteral("static constexpr size_t MaximumUndoSteps = (\\d+);"));
    const QRegularExpressionMatch undoMatch = undoSteps.match(H::readFile(H::getSourcePath(QStringLiteral("Pdf4QtLibCore/sources/pdfocrsession.h"))));
    QVERIFY(undoMatch.hasMatch());
    QVERIFY(text.contains(QStringLiteral("at most %1 steps back").arg(undoMatch.captured(1))));
    QVERIFY(text.contains(QStringLiteral("in a file `.%1`").arg(QLatin1String(pdf::PDFOCRProject::TOOL_FILE_EXTENSION))));

    // Drawing a region by the keyboard
    QVERIFY(text.contains(QStringLiteral("The arrows move it by %1 pixel of the view, with Shift by %2 and with Ctrl by %3.")
                          .arg(DrawMode::KEYBOARD_STEP).arg(DrawMode::KEYBOARD_LARGE_STEP).arg(DrawMode::KEYBOARD_JUMP)));

    // The assistant
#ifndef PDF4QT_NO_MCP
    QVERIFY(text.contains(QStringLiteral("the action `%1`").arg(QLatin1String(pdf::PDFAppMcpOcrAction::ACTION_NAME))));
    QVERIFY(text.contains(QStringLiteral("at most %1 pages in one request").arg(pdf::PDFAppMcpOcrAction::MAXIMUM_TEXT_PAGES)));
#endif
}

void AppToolOcrHelpTest::numbersOfTheBatch()
{
    const QString text = H::getTopic(QStringLiteral("tool-convert-ocr-batch")).markdown;
    using Settings = pdf::PDFOCRBatchSettings;
    const Settings defaults;

    // 10,000 files: the number of the code with the separator of the thousands of American English
    QCOMPARE(pdf::PDFOCRBatchJob::MAXIMUM_FILES, 10000);
    QVERIFY(text.contains(QStringLiteral("at most 10,000 files")));
    QCOMPARE(pdf::PDFOCRBatchJob::DEFAULT_FOLDER_DEPTH, 0);
    QVERIFY(text.contains(QStringLiteral("of the folder itself, not of its subfolders")));

    QVERIFY(text.contains(QStringLiteral("the **Suffix**, `%1` at first").arg(QLatin1String(Settings::DEFAULT_SUFFIX))));
    QVERIFY(text.contains(QStringLiteral("The suffix has at most %1 characters").arg(Settings::MAXIMUM_SUFFIX_LENGTH)));
    QVERIFY(Settings::isValidSuffix(QString(Settings::MAXIMUM_SUFFIX_LENGTH, QLatin1Char('x'))));
    QVERIFY(!Settings::isValidSuffix(QString(Settings::MAXIMUM_SUFFIX_LENGTH + 1, QLatin1Char('x'))));
    const QString characters = QStringLiteral("\\ / : * ? \" < > |");
    QVERIFY(text.contains(QStringLiteral("none of `%1`").arg(characters)));
    for (const QString& character : characters.split(QLatin1Char(' ')))
    {
        QVERIFY2(!Settings::isValidSuffix(QStringLiteral("a%1b").arg(character)), qPrintable(character));
    }
    QVERIFY(!Settings::isValidSuffix(QStringLiteral("a.")) && !Settings::isValidSuffix(QStringLiteral("a ")));

    // The defaults the page names
    QVERIFY(text.contains(QStringLiteral("**Write the PDF with the text layer** is on.")) && defaults.writeDocument);
    QVERIFY(text.contains(QStringLiteral("**Skip files whose outputs already exist** is on")) && defaults.skipExisting);
    QVERIFY(text.contains(QStringLiteral("**Write results even if pages fail** is off")) && !defaults.allowPageErrors);
    QVERIFY(defaults.compressionMode == pdf::PDFOCRCompressionMode::Lossless);
}

void AppToolOcrHelpTest::numbersOfPrepareScans()
{
    const QString text = H::getTopic(QStringLiteral("tool-pages-prepare-scans")).markdown;
    using Session = pdf::PDFScanPreparationSession;
    const pdf::PDFScanPreparationDefaults defaults;
    constexpr double POINTS_PER_MILLIMETER = 72.0 / 25.4;

    QVERIFY(text.contains(QStringLiteral("**Ignore angles below**, %1° at first").arg(defaults.deskewMinimum, 0, 'f', 2)));
    QVERIFY(text.contains(QStringLiteral("turns the page by at most %1° in either direction").arg(pdf::PDFScanPreparation::MaximumDeskewAngle)));
    QVERIFY(text.contains(QStringLiteral("turn the page by %1°, with Shift by %2°").arg(Session::ANGLE_STEP).arg(Session::ANGLE_STEP * 10.0)));
    QVERIFY(text.contains(QStringLiteral("0 to %1 mm").arg(qRound(Session::MAXIMUM_GUTTER / POINTS_PER_MILLIMETER))));
    QVERIFY(text.contains(QStringLiteral("the free space around the content, %1 mm at first").arg(qRound(defaults.cropMargin / POINTS_PER_MILLIMETER))));
    QVERIFY(text.contains(QStringLiteral("**Crop** is off at first.")));
    QVERIFY(defaults.cropMode == pdf::PDFScanPreparationPageSettings::CropMode::None);
    QVERIFY(text.contains(QStringLiteral("at most %1 steps").arg(Session::MAXIMUM_UNDO_STEPS)));
}

void AppToolOcrHelpTest::numbersOfTheLanguages()
{
    const QString text = H::getTopic(QStringLiteral("ocr-languages")).markdown;
    QVERIFY(text.contains(QStringLiteral("a Tesseract model file `.traineddata` of at most %1 MB").arg(pdf::PDFOCRModelManager::MAXIMUM_MODEL_BYTES >> 20)));

    // The built-in languages: the models the application ships (without the detection of the script)
    const QJsonDocument manifest = QJsonDocument::fromJson(H::readFile(H::getSourcePath(QStringLiteral("ocr/tesseract/fast/manifest.json"))).toUtf8());
    QStringList codes;
    for (const QJsonValue& model : manifest.object().value(QStringLiteral("models")).toArray())
    {
        codes << model.toObject().value(QStringLiteral("language")).toString();
    }
    codes.sort();
    QCOMPARE(codes, QStringList({ "ces", "chi_sim", "chi_tra", "deu", "eng", "osd", "rus", "slk", "spa" }));
    QVERIFY(text.contains(QStringLiteral("Czech, English, Slovak, German, Spanish, Russian and Chinese (simplified and traditional) are built in")));
}

void AppToolOcrHelpTest::requestOfADownload()
{
    // "What is sent" (R14a-13): what the server learns, sentence by sentence, against the constants of the request
    // (UnitTestsOCRLanguages requestsTellNothingOfTheUser pins that a request sends just them)
    const QString text = H::getTopic(QStringLiteral("ocr-languages")).markdown;
    QVERIFY(text.contains(QStringLiteral("the server (GitHub) sees your IP address, the time and the model you asked for.")));

    // The request names the program and its purpose; no version, no system
    QCOMPARE(QByteArray(pdf::PDFOCRModelManager::DOWNLOAD_USER_AGENT), QByteArray("PDF4QT OCR model downloader"));
    QVERIFY(text.contains(QStringLiteral("The request identifies itself as the model downloader of PDF4QT.")));

    // A constant language, whatever the system is
    QCOMPARE(QByteArray(pdf::PDFOCRModelManager::DOWNLOAD_ACCEPT_LANGUAGE), QByteArray("en"));
    QVERIFY(text.contains(QStringLiteral("The language and the region of your system are not sent.")));
    QVERIFY(text.contains(QStringLiteral("Your documents and the recognized text are never sent.")));
}

void AppToolOcrHelpTest::repositoriesOfTheModels()
{
    // The window of the languages and the page name the repositories the shipped catalog downloads from (R14b-7): all of
    // them and no other, and the entries of the catalog are files of these repositories
    const QJsonDocument document = QJsonDocument::fromJson(H::readFile(H::getSourcePath(QStringLiteral("ocr/catalog/tesseract-catalog.json"))).toUtf8());
    const pdf::PDFOCRCatalog catalog = pdf::PDFOCRCatalog::fromJson(document.object());
    QStringList repositories;
    for (const auto& [profile, repository] : catalog.sourceRepositories)
    {
        QVERIFY2(repository.startsWith(QStringLiteral("https://github.com/tesseract-ocr/")), qPrintable(repository));
        repositories << repository.section(QLatin1Char('/'), -1);
    }
    repositories.sort();
    QCOMPARE(repositories.size(), 3);
    QVERIFY(!catalog.entries.empty());
    for (const pdf::PDFOCRCatalogEntry& entry : catalog.entries)
    {
        const QStringList path = QUrl(entry.url).path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QVERIFY2(path.size() > 2 && path[0] == QStringLiteral("tesseract-ocr") && repositories.contains(path[1]), qPrintable(entry.url));
    }

    static const QRegularExpression name(QStringLiteral("\\btessdata\\w*"));
    const QString page = H::getTopic(QStringLiteral("ocr-languages")).markdown.section(QStringLiteral("### What is sent"), 1).section(QStringLiteral("###"), 0, 0);
    for (const QString& text : { pdf::PDFAppOcrLanguageTexts::getSubtitle(), page })
    {
        QStringList named;
        for (QRegularExpressionMatchIterator it = name.globalMatch(text); it.hasNext();)
        {
            named << it.next().captured();
        }
        named.sort();
        QCOMPARE(named, repositories);
    }
}

void AppToolOcrHelpTest::standardsOfACopy()
{
    // "a document that declares PDF/A or PDF/UA, can only be saved as a copy" (R14b-4): the standards of the writer, each
    // and no other
    const QString text = H::getTopic(QStringLiteral("tool-convert-ocr")).markdown;
    static const QRegularExpression sentence(QStringLiteral("a document that declares ([^,]+), can only be saved as a copy"));
    const QRegularExpressionMatch match = sentence.match(text);
    QVERIFY(match.hasMatch());
    QCOMPARE(match.captured(1).split(QStringLiteral(" or ")), pdf::PDFOCRTextLayerWriter::getConformanceStandards());
}

void AppToolOcrHelpTest::openResultOfTheBatch()
{
    // The row is opened by a double click, the button shows the summary of the batch
    // (UnitTestsAppToolOcrBatch finishedShowsTheResult pins the behavior)
    const QString text = H::getTopic(QStringLiteral("tool-convert-ocr-batch")).markdown;
    QVERIFY(text.contains(QStringLiteral("Double-click a finished row to open its result. When the batch has finished, **Open result** shows its summary.")));
}

void AppToolOcrHelpTest::keysOfTheReview()
{
    // "Enter Confirm and Next · Shift+Enter Previous · …" of the status bar: each key and its command is a row of the table
    const QString text = H::getTopic(QStringLiteral("tool-convert-ocr")).markdown;
    const QStringList items = pdf::PDFAppToolGUIOcr::getReviewKeyboardStatusText().split(QStringLiteral(" · "));
    QCOMPARE(items.size(), 7);
    for (const QString& item : items)
    {
        const QString key = item.section(QLatin1Char(' '), 0, 0);
        const QString command = item.section(QLatin1Char(' '), 1);
        if (key == QStringLiteral("Esc"))
        {
            continue;   // "back to the tree": not a command, the page does not name it
        }
        const QString row = key == QStringLiteral("F2") ? QStringLiteral("| F2 in the review | The field %1 |").arg(command) : QStringLiteral("| %1 | %2 |").arg(key, command);
        QVERIFY2(text.contains(row), qPrintable(row));
    }
}

void AppToolOcrHelpTest::keysOfPrepareScans()
{
    // `[` and `]` turn the page by 0.05°, with Shift by 0.5° - in the open tool
    pdftest::AppToolShellFixture fixture;
    QPointer<pdf::PDFDocumentToolShell> shell = H::openTool(fixture, QStringLiteral("pages.prepare-scans"));
    QVERIFY(shell);
    pdf::PDFAppToolGUIPrepareScans* gui = qobject_cast<pdf::PDFAppToolGUIPrepareScans*>(shell->getGUI());
    QVERIFY(gui && gui->getSession() && gui->getPageCanvas());

    const auto angle = [gui]() { return gui->getSession()->getPageSettings(0).deskewAngle; };
    QCOMPARE(angle(), 0.0);
    QTest::keyClick(gui->getPageCanvas(), Qt::Key_BracketRight);
    QVERIFY(std::abs(angle() - 0.05) < 1.0e-9);
    QTest::keyClick(gui->getPageCanvas(), Qt::Key_BracketRight, Qt::ShiftModifier);
    QVERIFY(std::abs(angle() - 0.55) < 1.0e-9);
    QTest::keyClick(gui->getPageCanvas(), Qt::Key_BracketLeft);
    QVERIFY(std::abs(angle() - 0.50) < 1.0e-9);
}

void AppToolOcrHelpTest::helpOpensTheTopic_data()
{
    QTest::addColumn<QString>("toolId");
    QTest::addColumn<QString>("topicId");
    QTest::newRow("ocr") << "convert.ocr" << "tool-convert-ocr";
    QTest::newRow("batch") << "convert.ocr-batch" << "tool-convert-ocr-batch";
    QTest::newRow("prepare") << "pages.prepare-scans" << "tool-pages-prepare-scans";
}

void AppToolOcrHelpTest::helpOpensTheTopic()
{
    // F1 in the open tool shows its own topic, not the page Tools
    QFETCH(QString, toolId);
    QFETCH(QString, topicId);

    pdftest::AppToolOwnTabFixture fixture;
    QVERIFY(fixture.window);
    if (toolId == QStringLiteral("convert.ocr-batch"))
    {
        QVERIFY(fixture.createToolTab(toolId));
    }
    else
    {
        QVERIFY(H::openTool(fixture, toolId));
    }
    fixture.window->getCommandAction(pdf::PDFAppCommands::help())->trigger();
    pdftest::AppToolShellFixture::settle();
    QCOMPARE(fixture.getShownHelpTopic(), topicId);
}

void AppToolOcrHelpTest::settingsRow()
{
    // The link /settings/general#text-recognition-models of the pages leads to a row of the page Settings; the page names
    // the row and its button as they are
    const QString text = H::getTopic(QStringLiteral("settings-general")).markdown;
    pdftest::AppToolShellFixture fixture;
    fixture.navigate(QStringLiteral("/settings/general#text-recognition-models"));
    pdftest::AppToolShellFixture::settle();

    pdf::PDFAppGeneralSettingsSection* section = fixture.window->findChild<pdf::PDFAppGeneralSettingsSection*>();
    QVERIFY(section && section->getTextRecognitionRow() && section->getManageLanguagesButton());
    QCOMPARE(section->getTextRecognitionRow(), section->findRow(QStringLiteral("text-recognition-models")));
    QVERIFY(text.contains(QStringLiteral("[%1](/settings/general#text-recognition-models)").arg(section->getTextRecognitionRow()->getTitle())));
    QVERIFY(text.contains(QStringLiteral("**%1**").arg(H::normalize(section->getManageLanguagesButton()->text()))));
}

void AppToolOcrHelpTest::numberOfTools()
{
    // The number of tools depends on the build, the six categories are always available.
    pdftest::AppToolShellFixture fixture;
    fixture.navigate(QStringLiteral("/tools"));
    pdftest::AppToolShellFixture::settle();
    pdf::PDFAppToolsPage* page = fixture.window->findChild<pdf::PDFAppToolsPage*>();
    QVERIFY(page);
    QCOMPARE(page->getAllToolsHint()->text(), QStringLiteral("%1 tools in 6 categories").arg(pdf::PDFDocumentToolCatalog::getToolCount()));
    QVERIFY(H::getTopic(QStringLiteral("tools")).markdown.contains(QStringLiteral("tools in six categories")));
}

#ifndef PDF4QT_NO_MCP
void AppToolOcrHelpTest::toolsOfTheAssistant()
{
    // "Available now" lists the implemented tools an assistant gets - Recognize Text, not the batch and Prepare Scanned Pages
    const QString text = H::getTopic(QStringLiteral("ai-tools")).markdown;
    static const QRegularExpression list(QStringLiteral("Available now: ([^|]+) \\|"));
    const QRegularExpressionMatch match = list.match(text);
    QVERIFY(match.hasMatch());
    QStringList shown = match.captured(1).split(QStringLiteral(", "));
    // The manual covers both builds. Compare the tools available in this build.
    const QString audioBook = QStringLiteral("Create Audio Book (with speech support)");
#ifdef PDF4QT_NO_SPEECH
    shown.removeOne(audioBook);
#else
    shown.replaceInStrings(audioBook, QStringLiteral("Create Audio Book"));
#endif

    pdftest::AppToolShellFixture fixture;
    QStringList expected;
    for (const QString& toolId : pdf::PDFDocumentToolRegistry::getImplementedTools())
    {
        if (!pdf::PDFAppMcpCatalogTools::getExcludedToolIds().contains(toolId))
        {
            const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(toolId);
            QVERIFY2(tool, qPrintable(toolId));
            expected << tool->getTitle();
        }
    }
    shown.sort();
    expected.sort();
    QCOMPARE(shown, expected);
    QVERIFY(shown.contains(QStringLiteral("Recognize Text (OCR)")));
    QVERIFY(text.contains(QStringLiteral("- Run Batch Recognize Text or Prepare Scanned Pages.")));
    QVERIFY(text.contains(QStringLiteral("at most %1 pages in one request").arg(pdf::PDFAppMcpOcrAction::MAXIMUM_TEXT_PAGES)));
}
#endif

void AppToolOcrHelpTest::linksToRecognizeText()
{
    // Where a user finds that a scan has no text, the manual leads to the tool
    for (const QString& topicId : { QStringLiteral("tool-convert-extract-text"), QStringLiteral("search") })
    {
        const pdf::PDFAppHelpTopic topic = H::getTopic(topicId);
        QVERIFY2(topic.related.contains(QStringLiteral("/help/tool-convert-ocr")), qPrintable(topicId));
        QVERIFY2(topic.markdown.contains(QStringLiteral("[Recognize Text](/help/tool-convert-ocr)")), qPrintable(topicId));
    }
    QVERIFY(H::getTopic(QStringLiteral("settings-general")).related.contains(QStringLiteral("/help/ocr-languages")));
}

void AppToolOcrHelpTest::whatsNew()
{
    // Two highlights and the three tools, each a row of the page
    const std::shared_ptr<const pdf::PDFWhatsNewCatalog> builtin = pdf::PDFWhatsNewCatalog::getBuiltin();
    QVERIFY(builtin);
    QVERIFY2(builtin->getErrors().isEmpty(), qPrintable(builtin->getErrors().join(QStringLiteral("\n"))));

    // The text of the resource in a catalog of the test: the parser accepts any tool, so a wrong id reaches the page, which
    // must skip it
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("2.0.0.0.md")));
    QVERIFY(file.open(QFile::WriteOnly));
    file.write(H::readFile(QStringLiteral(":/whatsnew/2.0.0.0.md")).toUtf8());
    file.close();
    pdf::PDFWhatsNewParser::Options options = pdf::PDFWhatsNewCatalog::createDefaultOptions();
    options.isToolKnown = nullptr;
    const pdf::PDFWhatsNewCatalog catalog = pdf::PDFWhatsNewCatalog::load(directory.path(), options);
    const pdf::PDFWhatsNewRelease* release = catalog.findRelease(QVersionNumber({ 2, 0, 0, 0 }));
    QVERIFY(release);

    QStringList icons;
    for (const pdf::PDFWhatsNewHighlight& highlight : release->highlights)
    {
        if (highlight.title == QStringLiteral("Recognize Text"))
        {
            icons << highlight.iconName;
            QVERIFY(highlight.description.contains(QStringLiteral("Batch Recognize Text")));
        }
        else if (highlight.title == QStringLiteral("Prepare Scanned Pages"))
        {
            icons << highlight.iconName;
        }
    }
    QCOMPARE(icons, QStringList({ "ocr", "deskew" }));

    // A page without a context (deleted at the end on purpose)
    std::unique_ptr<pdf::PDFAppWhatsNewPage, pdftest::AppDocumentFixture::DeleteNow> page(new pdf::PDFAppWhatsNewPage(nullptr));
    page->setCatalog(catalog);
    QVERIFY(page->setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/whats-new/2.0.0.0"))));
    QStringList names;
    for (const pdf::PDFToolRow* row : page->getToolRows())
    {
        const QString toolId = row->property("pdf4qtToolId").toString();
        if (toolId == QStringLiteral("convert.ocr") || toolId == QStringLiteral("convert.ocr-batch") || toolId == QStringLiteral("pages.prepare-scans"))
        {
            names << row->getName();
        }
    }
    names.sort();
    QCOMPARE(names, QStringList({ "Batch Recognize Text", "Prepare Scanned Pages", "Recognize Text (OCR)" }));
}

QTEST_MAIN(AppToolOcrHelpTest)

#include "tst_apptoolocrhelptest.moc"
