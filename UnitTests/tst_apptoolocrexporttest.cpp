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

// Recognize Text, stage O4, package EXPORT: the export in the page of the tool (frames convert-ocr-menus-export 95,
// -export-dialog 96, -encrypted 97, -no-result 98, -write-error 99, -structured 100, -menus 101, -export-done 102,
// -export-not-permitted 103) - the items of the menu point Export, the toolbar button, the dialog with its facts,
// options, fields and the question of an existing file, the export with its progress and Cancel, the done dialog with
// Show in Folder and Open File, and the deletion order. The rows build their documents and results by hand: no
// engine; every file in the temporary folder of the row.

#include "appdocumentfixture.h"

#include "pdfappocrcontributions.h"
#include "pdfappocrexport.h"
#include "pdfappocrexportdialog.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrworkspace.h"
#include "pdfapplocale.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpathrules.h"
#include "pdfappworkspace.h"

#include "pdfcomponentdelegates.h"
#include "pdfcomponentpanels.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfwidgetstyleproperties.h"

#include <QtTest>
#include <QAction>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QToolButton>

#include <memory>
#include <set>
#include <vector>

using namespace pdf;
using pdftest::AppDocumentFixture;

/// A workspace of a document in the temporary folder of the row (the file is the name of the facts, it is never
/// written), the host widget of the dialogs
class OCRExportAppFixture
{
public:
    explicit OCRExportAppFixture(int pageCount)
    {
        tool = new QObject();
        workspace = new PDFAppOcrWorkspace(nullptr, tool);
        document = createDocument(pageCount);
        documentPath = directory.filePath(QStringLiteral("Project_Report_2026.pdf"));
        workspace->setDocument(document, 1, documentPath, PDFDocumentToolRenderContext());
        host = std::make_unique<QWidget>();
        host->resize(900, 700);
    }

    ~OCRExportAppFixture()
    {
        host.reset();
        if (tool)
        {
            PDFDeferredDeletion::SynchronousDeletionScope scope;
            delete tool.data();
        }
        QThreadPool::globalInstance()->waitForDone(timeout());
    }

    PDFOCRDocumentState* getState() const { return workspace->getState(); }

    static PDFDocumentPointer createDocument(int pageCount)
    {
        PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            builder.appendPage(QRectF(0, 0, 200, 100));
        }
        return PDFDocumentPointer(new PDFDocument(builder.build()));
    }

    /// A new revision of the same document with the facts (the permission CopyContent, an encrypted document)
    void setFacts(bool canCopyContent, bool isEncrypted)
    {
        PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), documentPath);
        facts.canCopyContent = canCopyContent;
        facts.isEncrypted = isEncrypted;
        PDFOCRRevisionSettings settings;
        settings.document = document;
        getState()->setRevision(PDFOCRRevisionEnvironment::create(settings), facts);
    }

    /// A result of the page: one line of the words (none = a result without text), recognized on its content
    bool setResult(PDFInteger pageIndex, const QString& line)
    {
        PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.pageFingerprint = PDFOCRPagePreparer::computePageFingerprint(document.data(), pageIndex);
        result.provenance.engineId = QStringLiteral("test");
        result.generation = 1;
        const QStringList words = line.split(QChar(' '), Qt::SkipEmptyParts);
        result.state = words.isEmpty() ? PDFOCRPageState::NoText : PDFOCRPageState::Done;
        if (!words.isEmpty())
        {
            PDFOCRBlock block;
            block.id = result.allocateId();
            PDFOCRLine ocrLine;
            ocrLine.id = result.allocateId();
            for (int i = 0; i < words.size(); ++i)
            {
                PDFOCRWord word;
                word.id = result.allocateId();
                word.text = words[i];
                word.originalText = words[i];
                word.quad = PDFOCRQuad::fromRect(QRectF(20 + 45 * i, 60, 40, 10));
                word.confidence = PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
                ocrLine.words.push_back(std::move(word));
            }
            ocrLine.updateGeometryFromWords();
            block.lines.push_back(std::move(ocrLine));
            block.updateGeometryFromLines();
            result.blocks.push_back(std::move(block));
        }
        return getState()->setPageResult(getState()->getRevision(), std::move(result));
    }

    /// The dialog of the format, opened as the item of the menu opens it
    PDFAppOcrExportDialog* openDialog(PDFOCRExportOptions::Format format)
    {
        host->show();
        PDFAppOcrExportCommands* commands = PDFAppOcrExportCommands::get(workspace);
        return commands ? commands->openDialog(format, host.get()) : nullptr;
    }

    PDFAppOcrExportCommands* getCommands() const { return PDFAppOcrExportCommands::get(workspace); }

    QString path(const QString& name) const { return directory.filePath(name); }
    QStringList files() const { return QDir(directory.path()).entryList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name); }

    static QByteArray read(const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    static int timeout(int milliseconds = 30000) { return milliseconds * AppDocumentFixture::getTimeoutFactor(); }

    /// Types into a field as the user does
    static void type(PDFLineEdit* field, const QString& text)
    {
        field->selectAll();
        QTest::keyClick(field, Qt::Key_Backspace);
        QTest::keyClicks(field, text);
    }

    /// A label of the widget shows the text
    static bool hasText(const QWidget* widget, const QString& text)
    {
        for (const QLabel* label : widget->findChildren<QLabel*>())
        {
            if (label->text() == text)
            {
                return true;
            }
        }
        return false;
    }

    QTemporaryDir directory;
    QPointer<QObject> tool;
    QPointer<PDFAppOcrWorkspace> workspace;
    PDFDocumentPointer document;
    QString documentPath;
    std::unique_ptr<QWidget> host;
};

class AppToolOcrExportTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    // The menu and the toolbar button
    void menuOfTheFrame();
    void toolbarButtonFollowsTheGate();

    // The dialog
    void dialogOfTheFrame();
    void noTextInTheScope();
    void encryptedCallout();
    void structuredOptions();
    void nameAndFolderChecked();
    void gateClosedWhileOpen();

    // The export
    void exportWritesTheFileAndShowsTheReport();
    void existingFileAsksFirst();
    void writeErrorKeepsTheDialog();
    void cancelWhileRunning();
    void showInFolderAndOpenFile();
    void openFileOnlyOfItsFormat();

    // The control review R12c (FX12c)
    void openFileTellsTheReason();

    // The deletion order
    void deletionOrder();
};

void AppToolOcrExportTest::initTestCase()
{
    // The numbers of the texts are those of the user interface (English, United States), not of the system
    PDFAppLocale::setUiLocale(PDFAppLocale::getDefaultUiLocale());
}

void AppToolOcrExportTest::cleanup()
{
    PDFAppOcrExportCommands::setExternalOpener(nullptr);
    PDFAppOcrContributions::clear();
    AppDocumentFixture::settle();
}

// -------------------------------------------------------------------------
// The menu and the toolbar button
// -------------------------------------------------------------------------

void AppToolOcrExportTest::menuOfTheFrame()
{
    // Frame 95: four items with the two lines of the frame (the title the text, the second line the tooltip and the
    // status tip) and the icons of the formats; disabled with the reason before the first result
    PDFAppOcrExportPart::registerPart();
    OCRExportAppFixture fixture(3);

    QMenu menu;
    PDFAppOcrMenuTarget target;
    QCOMPARE(PDFAppOcrContributions::populate(&menu, PDFAppOcrMenuPoint::Export, fixture.workspace, target), 4);
    const QList<QAction*> actions = menu.actions();
    QCOMPARE(actions.size(), 4);
    for (const QAction* action : actions)
    {
        QVERIFY(!action->isEnabled());
        QCOMPARE(action->toolTip(), QStringLiteral("Export – available after the recognition"));
    }

    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    QMenu menuWithResult;
    QCOMPARE(PDFAppOcrContributions::populate(&menuWithResult, PDFAppOcrMenuPoint::Export, fixture.workspace, target), 4);
    const QStringList titles = { QStringLiteral("Plain text (TXT)…"), QStringLiteral("hOCR (HTML)…"), QStringLiteral("ALTO XML 4…"), QStringLiteral("TSV (Tesseract compatible)…") };
    const QStringList descriptions = { QStringLiteral("Text in reading order, UTF-8"), QStringLiteral("Words with their boxes and confidence"),
                                       QStringLiteral("Layout and text for digital libraries"), QStringLiteral("Table of words with coordinates and confidence") };
    const QList<QAction*> enabledActions = menuWithResult.actions();
    for (int i = 0; i < enabledActions.size(); ++i)
    {
        QCOMPARE(enabledActions[i]->text(), titles[i]);
        QCOMPARE(enabledActions[i]->toolTip(), descriptions[i]);
        QCOMPARE(enabledActions[i]->statusTip(), descriptions[i]);
        QVERIFY(enabledActions[i]->isEnabled());
        QVERIFY(!enabledActions[i]->icon().isNull());
    }
    QVERIFY(menuWithResult.toolTipsVisible());

    // The item opens the dialog of its format from the event loop (Qt reads the menu after triggered)
    enabledActions[1]->trigger();
    PDFAppOcrExportCommands* commands = fixture.getCommands();
    QVERIFY(!commands->getDialog());
    QTRY_VERIFY_WITH_TIMEOUT(commands->getDialog(), fixture.timeout());
    QCOMPARE(commands->getDialog()->getFormat(), PDFOCRExportOptions::Format::Hocr);
}

void AppToolOcrExportTest::toolbarButtonFollowsTheGate()
{
    // Frames 9 and 103: disabled before the first result, and without the permission to copy the content with the
    // tooltip of the frame; the reason is also the accessible description
    OCRExportAppFixture fixture(2);
    QToolButton button;
    button.setText(QStringLiteral("Export"));
    PDFAppOcrExportToolbar().attach(&button, nullptr, fixture.workspace);
    QVERIFY(!button.isEnabled());
    QCOMPARE(button.toolTip(), QStringLiteral("Export – available after the recognition"));

    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    QVERIFY(button.isEnabled());
    QCOMPARE(button.toolTip(), QStringLiteral("Export"));
    QVERIFY(button.accessibleDescription().isEmpty());

    fixture.setFacts(false, false);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    QVERIFY(!button.isEnabled());
    QCOMPARE(button.toolTip(), QStringLiteral("Export – not available: the permissions of the document do not allow copying its content"));
    QCOMPARE(button.accessibleDescription(), button.toolTip());

    // The status text of frame 103 is the reason of the one gate
    QCOMPARE(PDFAppOcrExportTexts::getNotPermittedStatusText(), QStringLiteral("The permissions of the document do not allow copying its content"));
    QCOMPARE(PDFAppOcrExportTexts::getNotPermittedStatusText(), PDFOCRReviewEdits::getCopyNotPermittedText());

    // The dialog is not opened without the permission
    QVERIFY(!fixture.openDialog(PDFOCRExportOptions::Format::Text));
}

// -------------------------------------------------------------------------
// The dialog
// -------------------------------------------------------------------------

void AppToolOcrExportTest::dialogOfTheFrame()
{
    // Frame 96: "Export recognized text" / "Plain text (TXT), UTF-8"; Pages Checked pages · Current page · All results
    // (Checked pages); the facts and what is left out; Preserve lines (on), Join words hyphenated (off), Page separator
    // "Page label", Normalize Unicode (off); File name = the name of the document with .txt; Folder = its folder
    OCRExportAppFixture fixture(8);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha beta")));
    QVERIFY(fixture.setResult(1, QStringLiteral("gamma")));
    QVERIFY(fixture.setResult(4, QString()));
    QVERIFY(fixture.setResult(6, QString()));
    fixture.getState()->setCheckedPages({ 0, 1, 2, 4, 6 });

    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QVERIFY(OCRExportAppFixture::hasText(dialog, QStringLiteral("Export recognized text")));
    QVERIFY(OCRExportAppFixture::hasText(dialog, QStringLiteral("Plain text (TXT), UTF-8")));

    QCOMPARE(dialog->getScopeControl()->getCount(), 3);
    QCOMPARE(dialog->getScope(), PDFOCRExportRequest::Scope::CheckedPages);
    QCOMPARE(dialog->getFactsLabel()->text(), QStringLiteral("2 pages with text · 3 words"));
    QCOMPARE(dialog->getLeftOutLabel()->text(), QStringLiteral("Pages 3 (skipped) and 5, 7 (no text) are left out."));

    QVERIFY(dialog->getPreserveLinesBox()->isChecked());
    QVERIFY(!dialog->getJoinHyphenatedBox()->isChecked());
    QVERIFY(dialog->getJoinHyphenatedBox()->isEnabled());
    QCOMPARE(dialog->getSeparatorBox()->getValue(-1), int(PDFOCRExportOptions::PageSeparator::Label));
    QVERIFY(!dialog->getNormalizeBox()->isChecked());
    QVERIFY(!dialog->getCoordinatesBox());
    QVERIFY(!dialog->getFilePerPageBox());
    QCOMPARE(dialog->getFileNameField()->text(), QStringLiteral("Project_Report_2026.txt"));
    QCOMPARE(QDir::fromNativeSeparators(dialog->getFolderField()->text()), QDir(fixture.directory.path()).absolutePath());
    QCOMPARE(dialog->getExportButton()->text(), QStringLiteral("Export Text"));
    QVERIFY(dialog->getExportButton()->isEnabled());
    QVERIFY(dialog->getEncryptedCallout()->isHidden());

    // Frame 101: the items of Page separator
    const std::vector<PDFAppOcrChoice> separators = PDFAppOcrExportTexts::getPageSeparatorChoices();
    QCOMPARE(dialog->getSeparatorBox()->count(), 3);
    QCOMPARE(dialog->getSeparatorBox()->itemText(0), QStringLiteral("Page label"));
    QCOMPARE(dialog->getSeparatorBox()->itemData(0, PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("“Page 3” between the pages"));
    QCOMPARE(dialog->getSeparatorBox()->itemText(1), QStringLiteral("Form feed"));
    QCOMPARE(dialog->getSeparatorBox()->itemData(1, PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("Control character for printing and splitting"));
    QCOMPARE(dialog->getSeparatorBox()->itemText(2), QStringLiteral("None"));
    QCOMPARE(dialog->getSeparatorBox()->itemData(2, PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("The pages follow each other"));

    // Join words hyphenated only with Preserve lines; its reason is its tooltip
    dialog->getPreserveLinesBox()->setChecked(false);
    QVERIFY(!dialog->getJoinHyphenatedBox()->isEnabled());
    QVERIFY(!dialog->getJoinHyphenatedBox()->toolTip().isEmpty());

    // All results: the pages of the results; the facts follow a change of the review (from the event loop)
    dialog->setScope(PDFOCRExportRequest::Scope::AllResults);
    QCOMPARE(dialog->getFactsLabel()->text(), QStringLiteral("2 pages with text · 3 words"));
    QCOMPARE(dialog->getLeftOutLabel()->text(), QStringLiteral("Pages 5, 7 (no text) are left out."));
    QVERIFY(fixture.setResult(2, QStringLiteral("delta epsilon")));
    QTRY_COMPARE_WITH_TIMEOUT(dialog->getFactsLabel()->text(), QStringLiteral("3 pages with text · 5 words"), fixture.timeout());
}

void AppToolOcrExportTest::noTextInTheScope()
{
    // Frame 98: the current page 2 without a result: "Page 2 has no recognized text to export." / "Choose Checked
    // pages or All results, or go to a page with a result.", Export disabled with the reason
    OCRExportAppFixture fixture(3);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    fixture.workspace->setCurrentPage(1);
    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    dialog->setScope(PDFOCRExportRequest::Scope::CurrentPage);

    QCOMPARE(dialog->getFactsLabel()->text(), QStringLiteral("Page 2 has no recognized text to export."));
    QCOMPARE(dialog->getLeftOutLabel()->text(), QStringLiteral("Choose Checked pages or All results, or go to a page with a result."));
    QVERIFY(!dialog->getExportButton()->isEnabled());
    QCOMPARE(dialog->getExportButton()->toolTip(), QStringLiteral("Page 2 has no recognized text to export."));
    QCOMPARE(dialog->getExportButton()->accessibleDescription(), dialog->getExportButton()->toolTip());

    // Nothing is exported by a press either
    dialog->requestExport();
    QVERIFY(!dialog->getJob()->isRunning());
    QVERIFY(!dialog->getQuestion());

    // The current page with a result (read again from the event loop)
    fixture.workspace->setCurrentPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(dialog->getExportButton()->isEnabled(), fixture.timeout());
    QCOMPARE(dialog->getFacts().textPages, std::vector<PDFInteger>({ 0 }));
    QVERIFY(dialog->getLeftOutLabel()->isHidden());
}

void AppToolOcrExportTest::encryptedCallout()
{
    // Frame 97: an encrypted document - the amber callout "The document is encrypted" / "The exported file contains the
    // recognized text in a readable, unencrypted form." above the buttons
    OCRExportAppFixture fixture(1);
    fixture.setFacts(true, true);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    QVERIFY(!dialog->getEncryptedCallout()->isHidden());
    QVERIFY(OCRExportAppFixture::hasText(dialog->getEncryptedCallout(), QStringLiteral("The document is encrypted")));
    QVERIFY(OCRExportAppFixture::hasText(dialog->getEncryptedCallout(), QStringLiteral("The exported file contains the recognized text in a readable, unencrypted form.")));
    QVERIFY(dialog->getExportButton()->isEnabled());
}

void AppToolOcrExportTest::structuredOptions()
{
    // Frames 100 and 101: "hOCR (HTML), UTF-8 · words with their boxes and confidence"; Coordinates "Recognition DPI"
    // with the resolution disabled, or "Custom DPI" 72 - 1200; Include the confidence (on), One file per page (off),
    // Normalize Unicode (off); "Export hOCR"
    OCRExportAppFixture fixture(1);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Hocr);
    QVERIFY(dialog);
    QVERIFY(OCRExportAppFixture::hasText(dialog, QStringLiteral("hOCR (HTML), UTF-8 · words with their boxes and confidence")));
    QCOMPARE(dialog->getExportButton()->text(), QStringLiteral("Export hOCR"));
    QCOMPARE(dialog->getFileNameField()->text(), QStringLiteral("Project_Report_2026.hocr"));
    QVERIFY(!dialog->getPreserveLinesBox());
    QVERIFY(!dialog->getSeparatorBox());

    PDFAppOcrChoiceBox* coordinates = dialog->getCoordinatesBox();
    QCOMPARE(coordinates->count(), 2);
    QCOMPARE(coordinates->itemText(0), QStringLiteral("Recognition DPI"));
    QCOMPARE(coordinates->itemData(0, PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("Pixels of the working image"));
    QCOMPARE(coordinates->itemText(1), QStringLiteral("Custom DPI"));
    QCOMPARE(coordinates->itemData(1, PDFComponentRoles::SubtitleRole).toString(), QStringLiteral("72 – 1200 DPI, e.g. 72 for PDF points"));
    QCOMPARE(coordinates->getValue(-1), PDFAppOcrExportTexts::COORDINATES_RECOGNITION);
    QVERIFY(!dialog->getDpiBox()->isEnabled());
    QCOMPARE(dialog->getDpiBox()->toolTip(), QStringLiteral("Available with Custom DPI"));
    QCOMPARE(dialog->getDpiBox()->minimum(), 72);
    QCOMPARE(dialog->getDpiBox()->maximum(), 1200);
    QCOMPARE(dialog->getOptions().dpi, 0);
    QVERIFY(dialog->getConfidenceBox()->isChecked());
    QVERIFY(!dialog->getFilePerPageBox()->isChecked());
    QVERIFY(!dialog->getNormalizeBox()->isChecked());

    // Custom DPI as the user chooses it (the signal of the list)
    const int index = coordinates->findValue(PDFAppOcrExportTexts::COORDINATES_CUSTOM);
    coordinates->setCurrentIndex(index);
    Q_EMIT coordinates->activated(index);
    QVERIFY(dialog->getDpiBox()->isEnabled());
    dialog->getDpiBox()->setValue(150);
    dialog->getFilePerPageBox()->setChecked(true);
    dialog->getConfidenceBox()->setChecked(false);
    const PDFOCRExportOptions options = dialog->getOptions();
    QCOMPARE(options.format, PDFOCRExportOptions::Format::Hocr);
    QCOMPARE(options.dpi, 150);
    QVERIFY(options.isFilePerPage);
    QVERIFY(!options.writeConfidence);

    // "One file per page": the files of the pages with text
    QCOMPARE(dialog->getTargetFiles(), QStringList({ fixture.path(QStringLiteral("Project_Report_2026_p001.hocr")) }));
}

void AppToolOcrExportTest::nameAndFolderChecked()
{
    // The name is a plain name (PDFAppToolPathRules), the folder one of this computer that exists: else Export is
    // disabled with the reason, the field says it under it
    OCRExportAppFixture fixture(1);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);

    OCRExportAppFixture::type(dialog->getFileNameField(), QStringLiteral("CON.txt"));
    const QString deviceText = PDFAppToolPathRules::getNameProblemText(PDFAppToolPathRules::NameProblem::ReservedDevice);
    QVERIFY(!dialog->getExportButton()->isEnabled());
    QCOMPARE(dialog->getExportButton()->toolTip(), deviceText);
    QVERIFY(!dialog->getErrorRow()->isHidden());
    QCOMPARE(dialog->getErrorText()->text(), deviceText);
    QVERIFY(PDFWidgetStyleProperties::isSet(dialog->getFileNameField(), PDFWidgetStyleProperties::INVALID));

    OCRExportAppFixture::type(dialog->getFileNameField(), QStringLiteral("good.txt"));
    QVERIFY(dialog->getExportButton()->isEnabled());
    QVERIFY(dialog->getErrorRow()->isHidden());
    QVERIFY(!PDFWidgetStyleProperties::isSet(dialog->getFileNameField(), PDFWidgetStyleProperties::INVALID));

    const QString missing = QDir::toNativeSeparators(fixture.path(QStringLiteral("missing")));
    OCRExportAppFixture::type(dialog->getFolderField(), missing);
    QVERIFY(!dialog->getExportButton()->isEnabled());
    QCOMPARE(dialog->getExportButton()->toolTip(), QStringLiteral("The folder %1 does not exist. Choose another folder.").arg(missing));
    QVERIFY(!dialog->getFolderErrorRow()->isHidden());

    OCRExportAppFixture::type(dialog->getFolderField(), QStringLiteral("relative"));
    QVERIFY(!dialog->getExportButton()->isEnabled());

    // Browse… chooses the folder (the file dialog answered as the user answers it)
    dialog->getBrowseButton()->click();
    PDFAppFileDialogRequest* request = dialog->getFolderRequest();
    QVERIFY(request);
    request->answer({ fixture.directory.path() });
    QCOMPARE(QDir::fromNativeSeparators(dialog->getFolderField()->text()), fixture.directory.path());
    QVERIFY(dialog->getExportButton()->isEnabled());
}

void AppToolOcrExportTest::gateClosedWhileOpen()
{
    // A new revision without CopyContent while the dialog is open: the facts say the reason of the gate, Export is
    // disabled with it
    OCRExportAppFixture fixture(1);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    fixture.setFacts(false, false);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    QTRY_COMPARE_WITH_TIMEOUT(dialog->getFactsLabel()->text(), PDFOCRReviewEdits::getCopyNotPermittedText(), fixture.timeout());
    QVERIFY(!dialog->getExportButton()->isEnabled());
    QCOMPARE(dialog->getExportButton()->toolTip(), PDFOCRReviewEdits::getCopyNotPermittedText());
}

// -------------------------------------------------------------------------
// The export
// -------------------------------------------------------------------------

void AppToolOcrExportTest::exportWritesTheFileAndShowsTheReport()
{
    // Export Text writes the file, the dialog closes, frame 102 opens: "Text of 2 pages (3 words) was exported", the
    // path, the facts Exported pages / Skipped pages / Pages without text
    OCRExportAppFixture fixture(5);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha beta")));
    QVERIFY(fixture.setResult(2, QStringLiteral("gamma")));
    QVERIFY(fixture.setResult(4, QString()));
    fixture.getState()->setCheckedPages({ 0, 1, 2, 4 });

    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    QPointer<PDFAppOcrExportDialog> dialogGuard(dialog);
    dialog->getSeparatorBox()->setValue(int(PDFOCRExportOptions::PageSeparator::None));
    dialog->getExportButton()->click();
    QVERIFY(dialog->getJob()->isRunning());
    QVERIFY(!dialog->getExportButton()->isEnabled());
    QVERIFY(!dialog->getProgressLabel()->isHidden());

    PDFAppOcrExportCommands* commands = fixture.getCommands();
    QTRY_VERIFY_WITH_TIMEOUT(commands->getDoneDialog(), fixture.timeout());
    QTRY_VERIFY_WITH_TIMEOUT(!dialogGuard, fixture.timeout());

    const QString fileName = fixture.path(QStringLiteral("Project_Report_2026.txt"));
    QCOMPARE(OCRExportAppFixture::read(fileName), QByteArray("alpha beta\n\ngamma"));

    PDFAppOcrExportDoneDialog* done = commands->getDoneDialog();
    QVERIFY(OCRExportAppFixture::hasText(done, QStringLiteral("Text of 2 pages (3 words) was exported")));
    QVERIFY(OCRExportAppFixture::hasText(done, QDir::toNativeSeparators(fileName)));
    PDFKeyValueList* facts = done->getFacts();
    QVERIFY(facts);
    QCOMPARE(facts->getRowCount(), 3);
    QCOMPARE(facts->getKey(0), QStringLiteral("Exported pages"));
    QCOMPARE(facts->getValue(0), QStringLiteral("1, 3"));
    QCOMPARE(facts->getKey(1), QStringLiteral("Skipped pages"));
    QCOMPARE(facts->getValue(1), QStringLiteral("2"));
    QCOMPARE(facts->getKey(2), QStringLiteral("Pages without text"));
    QCOMPARE(facts->getValue(2), QStringLiteral("5"));
    QVERIFY(done->getOpenFileButton()->isEnabled());

    // The options are remembered for the next dialog of the session (the storage of a context; none here): the
    // export does not change the state
    QVERIFY(fixture.getState()->hasUnsavedWork());

    done->getCloseButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(!commands->getDoneDialog(), fixture.timeout());
}

void AppToolOcrExportTest::existingFileAsksFirst()
{
    // An existing file is replaced only after the question: Cancel keeps it, Replace overwrites it
    OCRExportAppFixture fixture(1);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    const QString fileName = fixture.path(QStringLiteral("Project_Report_2026.txt"));
    {
        QFile file(fileName);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("older content");
    }

    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    dialog->requestExport();
    PDFAppDocumentChoiceDialog* question = dialog->getQuestion();
    QVERIFY(question);
    QVERIFY(!dialog->getJob()->isRunning());
    QVERIFY(OCRExportAppFixture::hasText(question, QStringLiteral("Replace “Project_Report_2026.txt”?")));
    question->getChoiceButton(PDFAppDocumentChoice::Cancel)->click();
    QVERIFY(!dialog->getQuestion());
    QVERIFY(!dialog->getJob()->isRunning());
    QCOMPARE(OCRExportAppFixture::read(fileName), QByteArray("older content"));

    dialog->requestExport();
    question = dialog->getQuestion();
    QVERIFY(question);
    question->getChoiceButton(PDFAppDocumentChoice::Discard)->click();
    QVERIFY(dialog->getJob()->isRunning());
    QTRY_VERIFY_WITH_TIMEOUT(fixture.getCommands()->getDoneDialog(), fixture.timeout());
    QVERIFY(OCRExportAppFixture::read(fileName).endsWith("alpha"));
}

void AppToolOcrExportTest::writeErrorKeepsTheDialog()
{
    // Frame 99: the file cannot be written (here a folder has its name) - the field File name red with the reason
    // under it, the dialog stays open; a change of the field ends the error
    OCRExportAppFixture fixture(1);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("Project_Report_2026.txt")));

    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    dialog->requestExport();
    QVERIFY(dialog->getQuestion());
    dialog->getQuestion()->getChoiceButton(PDFAppDocumentChoice::Discard)->click();
    QVERIFY(dialog->getJob()->isRunning());

    QTRY_VERIFY_WITH_TIMEOUT(!dialog->getJob()->isRunning(), fixture.timeout());
    QVERIFY(dialog->isVisible());
    QVERIFY(!fixture.getCommands()->getDoneDialog());
    QVERIFY(!dialog->getErrorRow()->isHidden());
    QVERIFY(dialog->getErrorText()->text().startsWith(QStringLiteral("The file cannot be written: ")));
    QVERIFY(dialog->getErrorText()->text().contains(QDir::toNativeSeparators(fixture.path(QStringLiteral("Project_Report_2026.txt")))));
    QVERIFY(PDFWidgetStyleProperties::isSet(dialog->getFileNameField(), PDFWidgetStyleProperties::INVALID));
    QVERIFY(dialog->getExportButton()->isEnabled());

    OCRExportAppFixture::type(dialog->getFileNameField(), QStringLiteral("other.txt"));
    QVERIFY(dialog->getErrorRow()->isHidden());
    QVERIFY(!PDFWidgetStyleProperties::isSet(dialog->getFileNameField(), PDFWidgetStyleProperties::INVALID));
}

void AppToolOcrExportTest::cancelWhileRunning()
{
    // While the job writes the dialog shows its progress; Cancel (and Escape) cancel the job, the dialog stays, no
    // file stays
    OCRExportAppFixture fixture(60);
    for (PDFInteger pageIndex = 0; pageIndex < 60; ++pageIndex)
    {
        QVERIFY(fixture.setResult(pageIndex, QStringLiteral("alpha beta gamma")));
    }
    std::set<PDFInteger> allPages;
    for (PDFInteger pageIndex = 0; pageIndex < 60; ++pageIndex)
    {
        allPages.insert(pageIndex);
    }
    fixture.getState()->setCheckedPages(allPages);

    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Alto);
    QVERIFY(dialog);
    dialog->getFilePerPageBox()->setChecked(true);
    dialog->requestExport();
    QVERIFY(dialog->getJob()->isRunning());
    QVERIFY(!dialog->getProgressLabel()->isHidden());
    QVERIFY(!dialog->getScopeControl()->isEnabled());

    dialog->getCancelButton()->click();
    QVERIFY(!dialog->getJob()->isRunning());
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->getProgressLabel()->isHidden());
    QVERIFY(dialog->getErrorRow()->isHidden());
    QVERIFY(dialog->getScopeControl()->isEnabled());

    QVERIFY(QThreadPool::globalInstance()->waitForDone(fixture.timeout()));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.files(), QStringList());
    QVERIFY(!fixture.getCommands()->getDoneDialog());

    // Cancel without a running export closes the dialog
    QPointer<PDFAppOcrExportDialog> guard(dialog);
    dialog->getCancelButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(!guard, fixture.timeout());
}

void AppToolOcrExportTest::showInFolderAndOpenFile()
{
    // Frame 102: Show in Folder asks for the folder of the written file, Open File for the file just written (a local
    // file that exists); Open File is disabled with its reason for more files
    OCRExportAppFixture fixture(2);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    QVERIFY(fixture.setResult(1, QStringLiteral("beta")));
    QList<QUrl> opened;
    PDFAppOcrExportCommands::setExternalOpener([&opened](const QUrl& url) { opened << url; return true; });

    PDFAppOcrExportCommands* commands = fixture.getCommands();
    const QString fileName = fixture.path(QStringLiteral("out.txt"));
    QFile::remove(fileName);

    PDFOCRExportReport report;
    report.files = QStringList({ fileName });
    QVERIFY(!commands->openFile(report));      // not written: nothing is opened
    QVERIFY(opened.isEmpty());
    {
        QFile file(fileName);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    QVERIFY(commands->openFile(report));
    QVERIFY(commands->showInFolder(report));
    QCOMPARE(opened, QList<QUrl>({ QUrl::fromLocalFile(QFileInfo(fileName).absoluteFilePath()), QUrl::fromLocalFile(QFileInfo(fileName).absolutePath()) }));

    // More files: Open File opens none of them
    report.files << fixture.path(QStringLiteral("other.txt"));
    QVERIFY(!commands->openFile(report));

    // The buttons of the done dialog of an export of one file per page
    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Tsv);
    QVERIFY(dialog);
    dialog->setScope(PDFOCRExportRequest::Scope::AllResults);
    dialog->getFilePerPageBox()->setChecked(true);
    dialog->requestExport();
    QTRY_VERIFY_WITH_TIMEOUT(commands->getDoneDialog(), fixture.timeout());
    PDFAppOcrExportDoneDialog* done = commands->getDoneDialog();
    QCOMPARE(done->getReport().files.size(), 2);
    QVERIFY(!done->getOpenFileButton()->isEnabled());
    QVERIFY(!done->getOpenFileButton()->toolTip().isEmpty());
    opened.clear();
    done->getShowInFolderButton()->click();
    QTRY_COMPARE_WITH_TIMEOUT(opened.size(), 1, fixture.timeout());
    QCOMPARE(opened.front(), QUrl::fromLocalFile(QDir(fixture.directory.path()).absolutePath()));
}

// -------------------------------------------------------------------------
// The deletion order
// -------------------------------------------------------------------------

void AppToolOcrExportTest::deletionOrder()
{
    // The tool retired with the dialog open while the job writes: the dialog goes, the job is canceled, no file stays
    {
        OCRExportAppFixture fixture(60);
        for (PDFInteger pageIndex = 0; pageIndex < 60; ++pageIndex)
        {
            QVERIFY(fixture.setResult(pageIndex, QStringLiteral("alpha beta")));
        }
        PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Hocr);
        QVERIFY(dialog);
        QPointer<PDFAppOcrExportDialog> guard(dialog);
        dialog->setScope(PDFOCRExportRequest::Scope::AllResults);
        dialog->getFilePerPageBox()->setChecked(true);
        dialog->requestExport();
        QVERIFY(dialog->getJob()->isRunning());

        PDFDeferredDeletion::retire(fixture.tool);
        QTRY_VERIFY_WITH_TIMEOUT(!guard && !fixture.tool, fixture.timeout());
        QVERIFY(QThreadPool::globalInstance()->waitForDone(fixture.timeout()));
        QCoreApplication::processEvents();
        QCOMPARE(fixture.files(), QStringList());
    }

    // The tool retired with a list of the dialog open
    {
        OCRExportAppFixture fixture(1);
        QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
        PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
        QVERIFY(dialog);
        QPointer<PDFAppOcrExportDialog> guard(dialog);
        dialog->getSeparatorBox()->showPopup();
        PDFDeferredDeletion::retire(fixture.tool);
        QTRY_VERIFY_WITH_TIMEOUT(!guard && !fixture.tool, fixture.timeout());
    }

    // The tool retired with the question of an existing file open
    {
        OCRExportAppFixture fixture(1);
        QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
        {
            QFile file(fixture.path(QStringLiteral("Project_Report_2026.txt")));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
        QVERIFY(dialog);
        dialog->requestExport();
        QPointer<PDFAppDocumentChoiceDialog> question(dialog->getQuestion());
        QVERIFY(question);
        PDFDeferredDeletion::retire(fixture.tool);
        QTRY_VERIFY_WITH_TIMEOUT(!question && !fixture.tool, fixture.timeout());
        QCOMPARE(OCRExportAppFixture::read(fixture.path(QStringLiteral("Project_Report_2026.txt"))), QByteArray());
    }

    // The tool retired with the done dialog open: the file stays (the export is done)
    {
        OCRExportAppFixture fixture(1);
        QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
        PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
        QVERIFY(dialog);
        dialog->requestExport();
        PDFAppOcrExportCommands* commands = fixture.getCommands();
        QTRY_VERIFY_WITH_TIMEOUT(commands->getDoneDialog(), fixture.timeout());
        QPointer<PDFAppOcrExportDoneDialog> done(commands->getDoneDialog());
        PDFDeferredDeletion::retire(fixture.tool);
        QTRY_VERIFY_WITH_TIMEOUT(!done && !fixture.tool, fixture.timeout());
        QCOMPARE(fixture.files(), QStringList({ QStringLiteral("Project_Report_2026.txt") }));
    }

    // The dialog retired (its owner closed it) with Browse… waiting: the request goes with it
    {
        OCRExportAppFixture fixture(1);
        QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
        PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
        QVERIFY(dialog);
        dialog->getBrowseButton()->click();
        QPointer<PDFAppFileDialogRequest> request(dialog->getFolderRequest());
        QVERIFY(request);
        QPointer<PDFAppOcrExportDialog> guard(dialog);
        PDFDeferredDeletion::retire(dialog);
        QTRY_VERIFY_WITH_TIMEOUT(!guard && !request, fixture.timeout());
        QVERIFY(!fixture.getCommands()->getDialog());
    }
}

void AppToolOcrExportTest::openFileOnlyOfItsFormat()
{
    // R12b-14: the file keeps the suffix of its format - a typed "notes.bat" is written as "notes.bat.txt" - and
    // "Open File" opens only a file with the suffix of the format of the export, never a script under a typed name
    OCRExportAppFixture fixture(1);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    QList<QUrl> opened;
    PDFAppOcrExportCommands::setExternalOpener([&opened](const QUrl& url) { opened << url; return true; });
    PDFAppOcrExportCommands* commands = fixture.getCommands();

    PDFAppOcrExportDialog* dialog = fixture.openDialog(PDFOCRExportOptions::Format::Text);
    QVERIFY(dialog);
    dialog->getFileNameField()->setText(QStringLiteral("notes.bat"));
    QVERIFY(dialog->getFilePath().endsWith(QStringLiteral("/notes.bat.txt")));
    QCOMPARE(dialog->getTargetFiles(), QStringList({ dialog->getFilePath() }));
    dialog->getFileNameField()->setText(QStringLiteral("notes.TXT"));
    QVERIFY(dialog->getFilePath().endsWith(QStringLiteral("/notes.TXT")));

    for (const QString& name : { QStringLiteral("notes.bat"), QStringLiteral("notes.txt"), QStringLiteral("page.hocr") })
    {
        QFile file(fixture.path(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    PDFOCRExportReport report;
    report.format = PDFOCRExportOptions::Format::Text;
    report.files = QStringList({ fixture.path(QStringLiteral("notes.bat")) });
    QVERIFY(!commands->openFile(report));
    report.files = QStringList({ fixture.path(QStringLiteral("page.hocr")) });
    QVERIFY(!commands->openFile(report));
    QVERIFY(opened.isEmpty());

    report.files = QStringList({ fixture.path(QStringLiteral("notes.txt")) });
    QVERIFY(commands->openFile(report));
    report.format = PDFOCRExportOptions::Format::Hocr;
    report.files = QStringList({ fixture.path(QStringLiteral("page.hocr")) });
    QVERIFY(commands->openFile(report));
    QCOMPARE(opened.size(), 2);
    QVERIFY(PDFAppOcrExportCommands::getNoProgramText(QStringLiteral("hocr"), fixture.path(QString())).contains(QStringLiteral(".hocr")));
}

void AppToolOcrExportTest::openFileTellsTheReason()
{
    // R12c-12: "Open File" that does not open tells the true reason - the file is no longer there, it is not a file of
    // the format of this export, no program opens it (the folder of the file named, no button of the closed dialog)
    OCRExportAppFixture fixture(1);
    QVERIFY(fixture.setResult(0, QStringLiteral("alpha")));
    bool isOpened = false;
    PDFAppOcrExportCommands::setExternalOpener([&isOpened](const QUrl&) { return isOpened; });
    PDFAppOcrExportCommands* commands = fixture.getCommands();

    PDFOCRExportReport report;
    report.format = PDFOCRExportOptions::Format::Text;
    const QString gone = fixture.path(QStringLiteral("gone.txt"));
    report.files = QStringList({ gone });
    QString reason;
    QVERIFY(!commands->openFile(report, &reason));
    QCOMPARE(reason, QStringLiteral("The exported file %1 is no longer there.").arg(QDir::toNativeSeparators(gone)));

    const QString script = fixture.path(QStringLiteral("notes.bat"));
    const QString text = fixture.path(QStringLiteral("notes.txt"));
    for (const QString& name : { script, text })
    {
        QFile file(name);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    report.files = QStringList({ script });
    QVERIFY(!commands->openFile(report, &reason));
    QCOMPARE(reason, QStringLiteral("The file %1 is not a .txt file of this export, so it is not opened.").arg(QDir::toNativeSeparators(script)));

    report.files = QStringList({ text });
    QVERIFY(!commands->openFile(report, &reason));
    QCOMPARE(reason, QStringLiteral("No program opens .txt files. The file is in the folder %1.").arg(QDir::toNativeSeparators(QFileInfo(text).absolutePath())));

    isOpened = true;
    QVERIFY(commands->openFile(report, &reason));
    QVERIFY(reason.isEmpty());
}

QTEST_MAIN(AppToolOcrExportTest)

#include "tst_apptoolocrexporttest.moc"
