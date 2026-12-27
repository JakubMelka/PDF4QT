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

// The toolbar, the right panel, the texts, the question before leaving with "Save as PDF…" and the result of Scan to PDF
// (the frames convert-scan*) over the fake scanner. Expected values come from the plan and the frames; the pages have
// 437 x 620 pixels (A5 at 75 dpi).

#include "appasyncdialogs.h"
#include "apptoolowntabfixture.h"
#include "testscannerbackend.h"
#include "toolkeystester.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentregistry.h"
#include "pdfappdocumentstatusbar.h"
#include "pdfappdocumenttab.h"
#include "pdfappfiledrop.h"
#include "pdfappleaveflow.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappscancanvas.h"
#include "pdfappscanlist.h"
#include "pdfappscanpanel.h"
#include "pdfappscansave.h"
#include "pdfappscantexts.h"
#include "pdfappscantoolbar.h"
#include "pdfapptoolgui_scan.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptoolresultwriter.h"
#include "pdfapptooltab.h"
#include "pdfapptooltoolbar.h"
#include "pdfappundostack.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttoolrunner.h"
#include "pdfdocumentwriter.h"
#include "pdfscannerservice.h"
#include "pdfsecurityhandler.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QAction>
#include <QApplication>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTranslator>
#include <QtTest>

#include <memory>
#include <optional>

using Dialogs = pdftest::AppAsyncDialogs;
using Kind = pdf::PDFScannerError::Kind;
using Mode = pdf::PDFScanMode;
using Paper = pdf::PDFAppScanPaper;
using Phase = pdf::PDFAppScanWorkspace::Phase;
using Settings = pdf::PDFAppScanSettings;
using ShellState = pdf::PDFDocumentToolShell::State;
using Source = pdf::PDFScanSource;
using Texts = pdf::PDFAppScanTexts;
using Tool = pdf::PDFDocumentToolScan;

class AppToolScanPanelTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    // The toolbar
    void toolbarOffers();
    void toolbarChoices();
    void toolbarStates();
    void toolbarOfOtherScanner();
    void scannerNameIsData();
    void menuResolutions();
    void menuRowsChangedByClick();
    void menuDeletedByChoice();
    void previewButton();
    void previewOfOtherSource();
    void reloadRow();

    // The panel
    void resolutionSteps_data();
    void resolutionSteps();
    void resolutionField();
    void typedNumberIsScanned();
    void sheets();
    void quality();
    void recapAndState();
    void destinationInDocument();
    void destinationRefused();
    void destinationOfOwnTab();
    void progress();
    void resultCard();
    void selectedPage();
    void panelScrollsWhole();
    void blankPagesInTexts();
    void tooLargePage();
    void smallWindow_data();
    void smallWindow();

    // The texts
    void errorTexts_data();
    void errorTexts();
    void statusTexts();
    void scannedPageNumbers();
    void statusItems();
    void silentScannerTexts();
    void resolutionTexts();
    void closeQuestionTexts();

    // Save as PDF…
    void saveClosesOwnTab();
    void saveClosesTabOfDocument();
    void saveFromCancelKeepsDocument();
    void saveCanceled_data();
    void saveCanceled();
    void saveFailsAndGoesOn();
    void saveRefusesOpenFile();
    void saveAddsExtension();
    void saveDuringScan();
    void saveTakesLatePage();
    void saveCanceledDuringWrite();
    void saveTabDeleted_data();
    void saveTabDeleted();
    void quitWithTwoTabs_data();
    void quitWithTwoTabs();
    void savedPagesChangedAgain();
    void proposedFileName();

    // The result and the whole walk
    void resultInDocumentTab();
    void discardedResultKeepsPages();
    void failedResultKeepsPages();
    void wholeWalk();
    void keys();
    void languageChange();
    void themes();
    void screenshots();
    void screenshotsOfStates();
};

/// The application with the fake scanner and the open tool
class PanelFixture : public pdftest::AppToolOwnTabFixture
{
public:
    explicit PanelFixture(std::shared_ptr<TestScannerBackend> backend = TestScannerBackend::createStandard()) :
        scanner(std::move(backend))
    {
        context->setScannerBackend(scanner);
    }

    ~PanelFixture()
    {
        pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    }

    /// The two scanners of TestScannerBackend::createStandard
    static std::vector<pdf::PDFScannerDevice> getStandardDevices()
    {
        pdf::PDFScannerDevice office;
        office.id = QString::fromLatin1(TestScannerBackend::OFFICE_ID);
        office.name = QStringLiteral("Office scanner A4");
        office.manufacturer = QStringLiteral("Fake");
        office.model = QStringLiteral("Office");
        pdf::PDFScannerDevice glass;
        glass.id = QString::fromLatin1(TestScannerBackend::GLASS_ID);
        glass.name = QStringLiteral("Glass scanner");
        glass.manufacturer = QStringLiteral("Fake");
        glass.model = QStringLiteral("Glass");
        return { office, glass };
    }

    /// Two pages, the owner password only; the pages must not be inserted (bit 11) and the document not changed (bit 4)
    static QString createRestrictedDocument(const QString& path)
    {
        pdf::PDFDocumentBuilder builder;
        builder.appendPage(QRectF(0, 0, 300, 400));
        builder.appendPage(QRectF(0, 0, 300, 400));
        pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
        settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
        settings.ownerPassword = pdftest::AppDocumentSamples::getOwnerPassword();
        settings.permissions = 0xFFFFFFFCu & ~uint32_t(0x0008u | 0x0400u);
        builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        pdf::PDFDocument document = builder.build();
        return pdf::PDFDocumentWriter(nullptr).write(path, &document, true) ? path : QString();
    }

    static QString toolId() { return QString::fromLatin1(Tool::TOOL_ID); }

    static pdf::PDFAppScanToolGUI* getGUI(const pdf::PDFDocumentToolShell* shell)
    {
        return shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
    }

    pdf::PDFAppScanToolGUI* openOwnTab(QPointer<pdf::PDFAppToolTab>* tab)
    {
        *tab = createToolTab(toolId());
        return prepare(getGUI(getShell(tab->data())));
    }

    pdf::PDFAppScanToolGUI* openInDocument(const QString& filePath, QPointer<pdf::PDFAppDocumentTab>* tab)
    {
        *tab = pdftest::AppDocumentFixture::open(filePath);
        return prepare(tab->data() ? getGUI(openTool(tab->data(), toolId())) : nullptr);
    }

    pdf::PDFAppScanToolGUI* openInDocument(QPointer<pdf::PDFAppDocumentTab>* tab)
    {
        return openInDocument(pdftest::AppDocumentSamples::simple(folderPath(), QStringLiteral("report.pdf"), 2), tab);
    }

    QString folderPath() const { return folder(); }

    /// The feeder with three small sheets
    static pdf::PDFAppScanToolGUI* prepare(pdf::PDFAppScanToolGUI* gui)
    {
        pdf::PDFAppScanWorkspace* workspace = gui ? gui->getWorkspace() : nullptr;
        if (!workspace || !waitFor([workspace]() { return workspace->getPhase() == Phase::Ready; }))
        {
            return nullptr;
        }
        Settings settings = workspace->getSettings();
        settings.source = Source::Feeder;
        settings.resolution = 75;
        settings.paper = Paper::A5;
        workspace->setSettings(settings);
        return workspace->getSettings() == settings ? gui : nullptr;
    }

    static bool scan(pdf::PDFAppScanWorkspace* workspace)
    {
        return workspace->startScan() && waitFor([workspace]() { return !workspace->isScanning(); });
    }

    /// The file dialog of the save answers by this file (empty = canceled)
    void answerSaveBy(const QString& file)
    {
        pdf::PDFAppFileDialogs::setSaveFileHandler([this, file](QWidget*, const QString& proposedFile)
        {
            proposedFiles << proposedFile;
            return file;
        });
    }

    /// The number of the pages of the written PDF, -1 = no such document
    static int getPageCount(const QString& file)
    {
        pdf::PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
        const pdf::PDFDocument document = reader.readFromFile(file);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? int(document.getCatalog()->getPageCount()) : -1;
    }

    static QStringList getRowTitles(const pdf::PDFAppScanMenu* menu)
    {
        QStringList titles;
        for (const pdf::PDFAppScanMenuRow& row : menu->getRowData())
        {
            titles << row.title;
        }
        return titles;
    }

    static QStringList getRowDescriptions(const pdf::PDFAppScanMenu* menu)
    {
        QStringList descriptions;
        for (const pdf::PDFAppScanMenuRow& row : menu->getRowData())
        {
            descriptions << row.description;
        }
        return descriptions;
    }

    /// The row with the check mark, as it is drawn
    static QStringList getCheckedRows(const pdf::PDFAppScanMenu* menu)
    {
        QStringList titles;
        for (const pdf::PDFAppScanMenuRow& row : menu->getRowData())
        {
            const pdf::PDFTileRow* tileRow = menu->findRow(row.value);
            if (tileRow && tileRow->isChecked())
            {
                titles << tileRow->getTitle();
            }
        }
        return titles;
    }

    static QString getValue(const pdf::PDFKeyValueList* list, const QString& key)
    {
        for (int i = 0; i < list->getRowCount(); ++i)
        {
            if (list->getKey(i) == key)
            {
                return list->getValue(i);
            }
        }
        return QStringLiteral("no row ") + key;
    }

    static pdf::PDFKeyValueList* getList(const pdf::PDFAppScanToolGUI* gui, const char* name) { return gui->getPanel()->findChild<pdf::PDFKeyValueList*>(QString::fromLatin1(name)); }
    static QString getState(const pdf::PDFAppScanToolGUI* gui) { return gui->getPanel()->findChild<QLabel*>(QStringLiteral("scanState"))->text(); }
    static bool isPartVisible(const pdf::PDFAppScanToolGUI* gui, const char* name) { return !gui->getPanel()->findChild<QWidget*>(QString::fromLatin1(name))->isHidden(); }

    /// Types the number as the user: the field gets the focus, its text is replaced, nothing is confirmed
    static bool typeNumber(QAbstractSpinBox* box, const QString& text)
    {
        if (!pdftest::ToolKeysTester::focus(box))
        {
            return false;
        }
        box->selectAll();
        QTest::keyClicks(box, text);
        return true;
    }

    std::shared_ptr<TestScannerBackend> scanner;
    QStringList proposedFiles;
};

/// Calls a function at the first show of a widget (inside of the event, nothing of the event loop runs before it)
class ShowHook : public QObject
{
    Q_OBJECT

public:
    ShowHook(QWidget* widget, std::function<void()> function) : m_function(std::move(function)) { widget->installEventFilter(this); }

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if ((event->type() == QEvent::Show || event->type() == QEvent::ShowToParent) && m_function)
        {
            const std::function<void()> function = std::exchange(m_function, nullptr);
            function();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_function;
};

void AppToolScanPanelTest::initTestCase()
{
    QVERIFY2(pdf::PDFScannerBackendFactory::isRealBackendRefused(), "testscannerguard.cpp is not a part of this test");
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

void AppToolScanPanelTest::cleanup()
{
    QTRY_VERIFY(!QApplication::activeModalWidget());
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    QApplication::setLayoutDirection(Qt::LeftToRight);
}

// ------------------------------------------------------------------ the toolbar

void AppToolScanPanelTest::toolbarOffers()
{
    // The frames convert-scan-menus and -menus-paper; only what the source can do (QS.3): the glass of 297 mm has no
    // Legal, the feeder of 356 mm has it and no preview
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    const pdf::PDFAppScanToolbar* toolbar = gui->getScanToolbar();
    QVERIFY(toolbar);
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getScannerMenu()), (QStringList{ "Office scanner A4", "Glass scanner", "Reload devices" }));
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getSourceMenu()), (QStringList{ "Flatbed", "Feeder", "Feeder, both sides" }));
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getModeMenu()), (QStringList{ "Color", "Grayscale", "Black and white" }));
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getResolutionMenu()), (QStringList{ "75 dpi", "100 dpi", "150 dpi", "200 dpi", "300 dpi" }));
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getPaperMenu()), (QStringList{ "A4", "A5", "Letter", "Legal", "Largest size" }));
    QCOMPARE(PanelFixture::getRowDescriptions(toolbar->getPaperMenu()).mid(0, 4), (QStringList{ "210 × 297 mm", "148 × 210 mm", "216 × 279 mm", "216 × 356 mm" }));
    QCOMPARE(PanelFixture::getCheckedRows(toolbar->getScannerMenu()), QStringList("Office scanner A4"));
    QCOMPARE(PanelFixture::getCheckedRows(toolbar->getSourceMenu()), QStringList("Feeder"));
    QCOMPARE(PanelFixture::getCheckedRows(toolbar->getPaperMenu()), QStringList("A5"));
    QCOMPARE(toolbar->getSourceMenu()->getButton()->text(), QStringLiteral("Feeder"));
    QCOMPARE(toolbar->getSourceMenu()->getButton()->accessibleName(), QStringLiteral("Source: Feeder"));
    QCOMPARE(toolbar->getResolutionMenu()->getButton()->text(), QStringLiteral("75 dpi"));
    QVERIFY(!toolbar->getPreviewButton()->isEnabled());
    QVERIFY(toolbar->getPreviewButton()->toolTip().contains(QStringLiteral("feeder")));

    Settings settings = gui->getWorkspace()->getSettings();
    settings.source = Source::Flatbed;
    settings.resolution = 1200;
    settings.paper = Paper::A4;
    gui->getWorkspace()->setSettings(settings);
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getPaperMenu()), (QStringList{ "A4", "A5", "Letter", "Whole glass" }));
    QCOMPARE(toolbar->getPaperMenu()->getRowData().back().description, QStringLiteral("216 × 297 mm, to the edges"));
    QCOMPARE(toolbar->getResolutionMenu()->getButton()->text(), QStringLiteral("1200 dpi"));
    QVERIFY(toolbar->getPreviewButton()->isEnabled());

    // 1200 dpi: A4 has 9921 x 14031 pixels of 3 bytes = 417 604 653 bytes, 398.3 MB of 1024 x 1024 bytes (QS.10)
    const QString archival = toolbar->getResolutionMenu()->getRowData().back().description;
    QCOMPARE(archival, QStringLiteral("Archival, 398.3 MB of data a page, 16 times more than 300 dpi"));

    // Both sides have a short text in the button and the whole one in the menu (the frame -feeder-both-sides)
    settings.source = Source::FeederBothSides;
    gui->getWorkspace()->setSettings(settings);
    QCOMPARE(toolbar->getSourceMenu()->getButton()->text(), QStringLiteral("Both sides"));
    QCOMPARE(toolbar->getSourceMenu()->getButton()->accessibleName(), QStringLiteral("Source: Feeder, both sides"));

    // The frame of the preview is offered only while it is chosen
    settings.source = Source::Flatbed;
    gui->getWorkspace()->setSettings(settings);
    gui->getWorkspace()->setCustomArea(QRectF(10.0, 20.0, 156.0, 182.0));
    QCOMPARE(toolbar->getPaperMenu()->getButton()->text(), QStringLiteral("Custom area"));
    QCOMPARE(PanelFixture::getCheckedRows(toolbar->getPaperMenu()), QStringList("Custom area"));
    QCOMPARE(toolbar->getPaperMenu()->getRowData().back().description, QStringLiteral("156 × 182 mm, the frame of the preview"));
}

void AppToolScanPanelTest::toolbarChoices()
{
    // A click on a row is the setting, the menu closes; the same row again changes nothing and keeps its check mark
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    const pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    const pdf::PDFAppScanToolbar* toolbar = gui->getScanToolbar();

    QVERIFY(gui->getToolbar()->openPanel(toolbar->getSourceMenu()->getButton()));
    QVERIFY(toolbar->getSourceMenu()->isVisible());
    toolbar->getSourceMenu()->findRow(int(Source::Flatbed))->click();
    QVERIFY(!toolbar->getSourceMenu()->isVisible());
    QCOMPARE(workspace->getSettings().source, Source::Flatbed);
    QCOMPARE(PanelFixture::getCheckedRows(toolbar->getSourceMenu()), QStringList("Flatbed"));

    toolbar->getModeMenu()->findRow(int(Mode::Grayscale))->click();
    toolbar->getResolutionMenu()->findRow(600)->click();
    toolbar->getPaperMenu()->findRow(int(Paper::Letter))->click();
    QCOMPARE(workspace->getSettings().mode, Mode::Grayscale);
    QCOMPARE(workspace->getSettings().resolution, 600);
    QCOMPARE(workspace->getSettings().paper, Paper::Letter);
    toolbar->getPaperMenu()->findRow(int(Paper::Letter))->click();
    QCOMPARE(PanelFixture::getCheckedRows(toolbar->getPaperMenu()), QStringList("Letter"));
    QCOMPARE(workspace->getSettings().paper, Paper::Letter);

    // Reload devices of the menu
    const int searchCount = fixture.scanner->getSearchCount();
    toolbar->getScannerMenu()->findRow(pdf::PDFAppScanToolbar::ROW_RELOAD)->click();
    QTRY_COMPARE(fixture.scanner->getSearchCount(), searchCount + 1);
    QTRY_VERIFY(!workspace->isSearching());
    QCOMPARE(workspace->getSettings().paper, Paper::Letter);

    // Another scanner: its glass, its resolutions, the check mark follows
    toolbar->getScannerMenu()->findRow(1)->click();
    QCOMPARE(workspace->getSettings().deviceId, QString::fromLatin1(TestScannerBackend::GLASS_ID));
    QTRY_COMPARE(workspace->getPhase(), Phase::Ready);
    QCOMPARE(PanelFixture::getCheckedRows(toolbar->getScannerMenu()), QStringList("Glass scanner"));
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getSourceMenu()), QStringList("Flatbed"));
    QCOMPARE(PanelFixture::getRowDescriptions(toolbar->getScannerMenu()).at(1), QStringLiteral("Flatbed"));
}

void AppToolScanPanelTest::toolbarStates()
{
    // The same buttons in every state (the frames -searching, -no-device, -scanning, -scanned): what is enabled changes
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    std::vector<pdf::PDFScannerDevice> devices = PanelFixture::getStandardDevices();
    scanner->holdSearch();
    PanelFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(PanelFixture::toolId());
    pdf::PDFAppScanToolGUI* gui = PanelFixture::getGUI(PanelFixture::getShell(tab));
    QVERIFY(gui);
    const pdf::PDFAppScanToolbar* toolbar = gui->getScanToolbar();
    const pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    const auto getEnabled = [toolbar]()
    {
        QStringList names;
        for (const pdf::PDFAppScanMenu* menu : { toolbar->getScannerMenu(), toolbar->getSourceMenu(), toolbar->getModeMenu(), toolbar->getResolutionMenu(), toolbar->getPaperMenu() })
        {
            if (menu->getButton()->isEnabled())
            {
                names << menu->objectName();
            }
        }
        for (const QToolButton* button : { toolbar->getPreviewButton(), toolbar->getScanButton() })
        {
            if (button->isEnabled())
            {
                names << button->objectName();
            }
        }
        return names;
    };
    const QStringList settingNames = { "scanScannerMenu", "scanSourceMenu", "scanModeMenu", "scanResolutionMenu", "scanPaperMenu" };

    QCOMPARE(workspace->getPhase(), Phase::Searching);
    QCOMPARE(getEnabled(), QStringList());
    QCOMPARE(toolbar->getScannerMenu()->getButton()->text(), QStringLiteral("Searching…"));
    scanner->setDevices({ });
    scanner->releaseSearch();
    QTRY_COMPARE(workspace->getPhase(), Phase::NoScanner);
    QCOMPARE(getEnabled(), QStringList("scanScannerMenu"));
    QCOMPARE(toolbar->getScannerMenu()->getButton()->text(), QStringLiteral("No scanner"));
    QCOMPARE(PanelFixture::getRowTitles(toolbar->getScannerMenu()), QStringList("Reload devices"));

    scanner->setDevices(devices);
    toolbar->getScannerMenu()->findRow(pdf::PDFAppScanToolbar::ROW_RELOAD)->click();
    QTRY_COMPARE(workspace->getPhase(), Phase::Ready);
    QVERIFY(PanelFixture::prepare(gui));
    QCOMPARE(getEnabled(), settingNames + QStringList("scanButton"));
    QCOMPARE(toolbar->getScanButton()->text(), QStringLiteral("Scan"));

    // While it scans nothing can be changed; Stop stands in the place of the main button
    scanner->holdPages();
    scanner->letPages(1);
    toolbar->getScanButton()->click();
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    QCOMPARE(getEnabled(), QStringList());
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop (1)"));
    scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(getEnabled(), settingNames + QStringList("scanButton"));
    QCOMPARE(toolbar->getScanButton()->text(), QStringLiteral("Scan More"));

    // A scanner, which does not answer the question what it offers: another one can be chosen
    scanner->setVanished(QString::fromLatin1(TestScannerBackend::GLASS_ID), true);
    toolbar->getScannerMenu()->findRow(1)->click();
    QTRY_COMPARE(workspace->getPhase(), Phase::ScannerFailed);
    QCOMPARE(getEnabled(), QStringList("scanScannerMenu"));
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("The scanner is not connected"));
}

void AppToolScanPanelTest::toolbarOfOtherScanner()
{
    // Another tab scans: Scan says why it does nothing
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> firstTab;
    QPointer<pdf::PDFAppToolTab> secondTab;
    pdf::PDFAppScanToolGUI* first = fixture.openOwnTab(&firstTab);
    pdf::PDFAppScanToolGUI* second = fixture.openOwnTab(&secondTab);
    QVERIFY(first && second);
    fixture.scanner->holdPages();
    QVERIFY(first->getWorkspace()->startScan());
    QVERIFY(!second->getScanButton()->isEnabled());
    QCOMPARE(second->getScanButton()->toolTip(), QStringLiteral("The scanner is used in another tab"));
    QCOMPARE(PanelFixture::getState(second), QStringLiteral("The scanner is used in another tab"));
    QCOMPARE(second->getStatusText(), QStringLiteral("Scan to PDF · the scanner is used in another tab"));
    fixture.scanner->releasePages();
    QTRY_VERIFY(second->getScanButton()->isEnabled());
    QCOMPARE(PanelFixture::getState(second), QStringLiteral("Scanner ready"));
}

void AppToolScanPanelTest::scannerNameIsData()
{
    // The name comes from the driver: no mnemonic, no rich text in the tooltip, a long one is elided in the button only
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    std::vector<pdf::PDFScannerDevice> devices = PanelFixture::getStandardDevices();
    devices[0].name = QStringLiteral("<b>Print & Scan</b> ") + QString(200, QLatin1Char('W'));
    scanner->setDevices(devices);
    PanelFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    const QToolButton* button = gui->getScanToolbar()->getScannerMenu()->getButton();
    QVERIFY(button->text().contains(QStringLiteral("Print && Scan")));
    QVERIFY(button->text().endsWith(QChar(0x2026)));
    QVERIFY(button->text().size() < 60);
    QVERIFY(button->toolTip().contains(QStringLiteral("&lt;b&gt;Print &amp; Scan")));
    QCOMPARE(button->accessibleName(), QStringLiteral("Scanner: ") + devices[0].name);
    QCOMPARE(gui->getScanToolbar()->getScannerMenu()->findRow(0)->getTitle(), devices[0].name);
    QVERIFY(fixture.window->minimumSizeHint().width() <= 1440);
    QCOMPARE(fixture.window->width(), 1440);
}

void AppToolScanPanelTest::menuResolutions()
{
    using Toolbar = pdf::PDFAppScanToolbar;
    const std::vector<int> few = { 75, 100, 150, 200, 240, 300, 400, 600, 1200, 2400 };
    QCOMPARE(Toolbar::getMenuResolutions(few, 300), few);

    // A scanner with every step: the usual ones and the chosen one; the rest is typed in the panel (Custom)
    std::vector<int> many;
    for (int resolution = 50; resolution <= 600; resolution += 25)
    {
        many.push_back(resolution);
    }
    QCOMPARE(Toolbar::getMenuResolutions(many, 225), (std::vector<int>{ 75, 150, 200, 225, 300, 600 }));

    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerCapabilities capabilities = TestScannerBackend::createGlassCapabilities();
    capabilities.sources.front().resolutions = many;
    scanner->setCapabilities(QString::fromLatin1(TestScannerBackend::OFFICE_ID), capabilities);
    PanelFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(PanelFixture::toolId());
    pdf::PDFAppScanToolGUI* gui = PanelFixture::getGUI(PanelFixture::getShell(tab));
    QTRY_COMPARE(gui->getWorkspace()->getPhase(), Phase::Ready);
    pdf::PDFAppScanMenu* menu = gui->getScanToolbar()->getResolutionMenu();
    QCOMPARE(PanelFixture::getRowTitles(menu), (QStringList{ "75 dpi", "150 dpi", "200 dpi", "300 dpi", "600 dpi", "Custom" }));
    QCOMPARE(menu->getRowData().back().description, QStringLiteral("Type 50 dpi to 600 dpi in the Scanner panel"));
    fixture.window->activateWindow();
    menu->findRow(pdf::PDFAppScanToolbar::ROW_CUSTOM_RESOLUTION)->click();
    QTRY_COMPARE(QApplication::focusWidget(), gui->getPanel()->getResolutionBox());
    QCOMPARE(gui->getWorkspace()->getSettings().resolution, 300);
}

void AppToolScanPanelTest::menuRowsChangedByClick()
{
    // The click of a row changes the rows of its own menu (Custom area goes with the choice of a paper): the clicked row
    // ends its click, the new rows stand in their order, the old ones are gone afterwards
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    Settings settings = gui->getWorkspace()->getSettings();
    settings.source = Source::Flatbed;
    gui->getWorkspace()->setSettings(settings);
    gui->getWorkspace()->setCustomArea(QRectF(0.0, 0.0, 50.0, 50.0));
    pdf::PDFAppScanMenu* menu = gui->getScanToolbar()->getPaperMenu();
    QPointer<pdf::PDFTileRow> clickedRow = menu->findRow(int(Paper::A4));
    QPointer<pdf::PDFTileRow> customRow = menu->findRow(int(Paper::Custom));
    QVERIFY(clickedRow && customRow);
    QVERIFY(gui->getToolbar()->openPanel(menu->getButton()));
    clickedRow->click();
    QVERIFY2(clickedRow, "the row was deleted inside of its own click");
    QCOMPARE(gui->getWorkspace()->getSettings().paper, Paper::A4);
    QCOMPARE(PanelFixture::getRowTitles(menu), (QStringList{ "A4", "A5", "Letter", "Whole glass" }));
    PanelFixture::settle();
    QVERIFY(!clickedRow);
    QVERIFY(!customRow);
    QCOMPARE(PanelFixture::getCheckedRows(menu), QStringList("A4"));

    // The rows of the same kind stay where they are, so a menu open during a change keeps the focus of its row
    QPointer<pdf::PDFTileRow> row = menu->findRow(int(Paper::A5));
    settings = gui->getWorkspace()->getSettings();
    settings.resolution = 300;
    gui->getWorkspace()->setSettings(settings);
    PanelFixture::settle();
    QCOMPARE(menu->findRow(int(Paper::A5)), row.data());
    QCOMPARE(menu->findChildren<pdf::PDFTileRow*>().size(), qsizetype(4));
}

void AppToolScanPanelTest::menuDeletedByChoice()
{
    // The choice closes the tool (a slot of the settings): nothing of the menu runs after it
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QObject context;
    connect(gui->getWorkspace(), &pdf::PDFAppScanWorkspace::settingsChanged, &context, [&tab]() { pdf::PDFDeferredDeletion::retire(tab.data()); });
    gui->getScanToolbar()->getModeMenu()->findRow(int(Mode::Grayscale))->click();
    PanelFixture::settle();
    QVERIFY(!tab);

    // The same from the field of the panel
    gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    connect(gui->getWorkspace(), &pdf::PDFAppScanWorkspace::settingsChanged, &context, [&tab]() { pdf::PDFDeferredDeletion::retire(tab.data()); });
    QVERIFY(PanelFixture::typeNumber(gui->getPanel()->getResolutionBox(), QStringLiteral("150")));
    gui->getScanButton()->click();
    PanelFixture::settle();
    QVERIFY(!tab);
    QCOMPARE(fixture.scanner->getScanCount(), 0);
}

void AppToolScanPanelTest::previewButton()
{
    // The frame -preview: the button is on while the preview is shown; a click hides it, the next one makes a new one
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    Settings settings = workspace->getSettings();
    settings.source = Source::Flatbed;
    workspace->setSettings(settings);
    QToolButton* button = gui->getScanToolbar()->getPreviewButton();
    fixture.scanner->holdPages();
    button->click();
    QCOMPARE(workspace->getPhase(), Phase::Previewing);
    QVERIFY(!button->isChecked());

    // The status waits for the scanner until its thread reports the first progress
    QTRY_COMPARE(gui->getStatusText(), QStringLiteral("Scanning the preview"));
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop"));
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QVERIFY(button->isChecked());
    QCOMPARE(gui->getStatusText(), QStringLiteral("Scan to PDF · preview · the frame of 148 × 210 mm will be scanned"));

    // The feeder has no preview, but the shown one can be hidden
    settings.source = Source::Feeder;
    workspace->setSettings(settings);
    QVERIFY(button->isEnabled() || !workspace->isPreviewShown());
    settings.source = Source::Flatbed;
    workspace->setSettings(settings);
    workspace->setPreviewShown(true);
    button->click();
    QVERIFY(!workspace->isPreviewShown());
    QVERIFY(!button->isChecked());
    QCOMPARE(fixture.scanner->getScanCount(), 1);
    button->click();
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(fixture.scanner->getScanCount(), 2);
    QVERIFY(button->isChecked());
}

void AppToolScanPanelTest::previewOfOtherSource()
{
    // The preview is shown, then the feeder is chosen: nothing of the tool speaks of a preview any more; it comes back
    // with the glass
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    const pdf::PDFAppScanToolbar* toolbar = gui->getScanToolbar();
    toolbar->getSourceMenu()->findRow(int(Source::Flatbed))->click();
    toolbar->getPreviewButton()->click();
    QTRY_VERIFY(gui->getWorkspace()->isPreviewShown() && !gui->getWorkspace()->isScanning());
    PanelFixture::settle();
    QVERIFY(toolbar->getPreviewButton()->isChecked());
    QVERIFY(gui->getStatusText().contains(QStringLiteral("preview")));
    toolbar->getSourceMenu()->findRow(int(Source::Feeder))->click();
    PanelFixture::settle();
    QCOMPARE(gui->getCanvas()->getView(), pdf::PDFAppScanView::Ready);
    QVERIFY(!toolbar->getPreviewButton()->isChecked());
    QVERIFY2(!toolbar->getPreviewButton()->toolTip().contains(QStringLiteral("Hide")), qPrintable(toolbar->getPreviewButton()->toolTip()));
    QVERIFY2(!gui->getStatusText().contains(QStringLiteral("preview")), qPrintable(gui->getStatusText()));
    QVERIFY(gui->getEscapeModeHint().isEmpty());
    toolbar->getSourceMenu()->findRow(int(Source::Flatbed))->click();
    PanelFixture::settle();
    QCOMPARE(gui->getCanvas()->getView(), pdf::PDFAppScanView::Preview);
    QVERIFY(toolbar->getPreviewButton()->isChecked());

    // Another scanner has another glass: its preview is not this one
    std::vector<pdf::PDFScannerDevice> devices = PanelFixture::getStandardDevices();
    Settings settings = gui->getWorkspace()->getSettings();
    settings.deviceId = devices.back().id;
    gui->getWorkspace()->setSettings(settings);
    QTRY_COMPARE(gui->getWorkspace()->getPhase(), Phase::Ready);
    QCOMPARE(gui->getWorkspace()->getSettings().source, Source::Flatbed);
    QVERIFY(!gui->getWorkspace()->isPreviewShown());
    QVERIFY(!gui->getWorkspace()->getPreview().isValid());
}

void AppToolScanPanelTest::reloadRow()
{
    // Reload devices does something or is disabled: not during the scan of another tab, when the system cannot search
    // beside it
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setSearchConcurrent(false);
    PanelFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    const auto isReloadEnabled = [gui]()
    {
        const std::vector<pdf::PDFAppScanMenuRow>& rows = gui->getScanToolbar()->getScannerMenu()->getRowData();
        const auto row = std::find_if(rows.cbegin(), rows.cend(), [](const pdf::PDFAppScanMenuRow& item) { return item.title == QStringLiteral("Reload devices"); });
        return row != rows.cend() && row->isEnabled;
    };
    QVERIFY(isReloadEnabled());
    pdf::PDFAppScanWorkspace other(fixture.context.get(), nullptr);
    other.start(gui->getWorkspace()->getSettings());
    QTRY_COMPARE(other.getPhase(), Phase::Ready);
    scanner->holdPages();
    QVERIFY(other.startScan());
    PanelFixture::settle();
    QVERIFY(!isReloadEnabled());

    // Scan of this tab says why it is off
    QVERIFY(!gui->getScanButton()->isEnabled());
    QCOMPARE(gui->getScanButton()->toolTip(), QStringLiteral("The scanner is used in another tab"));
    scanner->releasePages();
    QTRY_VERIFY(!other.isScanning());
    PanelFixture::settle();
    QVERIFY(isReloadEnabled());
    QVERIFY(gui->getScanButton()->isEnabled());
}

// ------------------------------------------------------------------ the panel

void AppToolScanPanelTest::resolutionSteps_data()
{
    QTest::addColumn<int>("resolution");
    QTest::addColumn<int>("steps");
    QTest::addColumn<int>("expected");
    QTest::newRow("up") << 300 << 1 << 600;
    QTest::newRow("down") << 300 << -1 << 150;
    QTest::newRow("up at the end") << 1200 << 1 << 1200;
    QTest::newRow("down at the begin") << 75 << -1 << 75;
    QTest::newRow("two up") << 150 << 2 << 600;
    QTest::newRow("up from between") << 310 << 1 << 600;
    QTest::newRow("down from between") << 310 << -1 << 300;
    QTest::newRow("far below") << 1 << -10 << 75;
    QTest::newRow("far above") << 9600 << 10 << 1200;
}

void AppToolScanPanelTest::resolutionSteps()
{
    // No scanner has 301 dpi: the arrows go through what it offers
    QFETCH(int, resolution);
    QFETCH(int, steps);
    const std::vector<int> offered = { 75, 150, 300, 600, 1200 };
    QTEST(pdf::PDFAppScanResolutionBox::getNeighbor(offered, resolution, steps), "expected");
    QCOMPARE(pdf::PDFAppScanResolutionBox::getNeighbor({ }, resolution, steps), resolution);
}

void AppToolScanPanelTest::resolutionField()
{
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    const pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppScanResolutionBox* box = gui->getPanel()->getResolutionBox();
    QCOMPARE(box->value(), 75);
    QVERIFY(pdftest::ToolKeysTester::focus(box));
    QTest::keyClick(box, Qt::Key_Up);
    QCOMPARE(workspace->getSettings().resolution, 100);
    QCOMPARE(box->value(), 100);

    // A typed number, which the scanner does not have, becomes the nearest one at Enter, not while it is typed
    QVERIFY(PanelFixture::typeNumber(box, QStringLiteral("290")));
    QCOMPARE(workspace->getSettings().resolution, 100);
    QTest::keyClick(box, Qt::Key_Return);
    QCOMPARE(workspace->getSettings().resolution, 300);
    QCOMPARE(box->value(), 300);

    // Also when nothing has changed by it: the field shows the setting, not the number
    QVERIFY(PanelFixture::typeNumber(box, QStringLiteral("999")));
    QTest::keyClick(box, Qt::Key_Return);
    QCOMPARE(workspace->getSettings().resolution, 300);
    QCOMPARE(box->value(), 300);
    QVERIFY(box->text().startsWith(QStringLiteral("300")));

    // The callout of very large pages (the frame -1200-dpi)
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanHugePages"));
    Settings settings = workspace->getSettings();
    settings.source = Source::Flatbed;
    settings.resolution = 1200;
    gui->getWorkspace()->setSettings(settings);
    QVERIFY(PanelFixture::isPartVisible(gui, "scanHugePages"));
    const pdf::PDFAppToolCallout* callout = gui->getPanel()->findChild<pdf::PDFAppToolCallout*>(QStringLiteral("scanHugePages"));
    QVERIFY(callout->getTextLabel()->text().startsWith(QStringLiteral("1200 dpi has 16 times more data than 300 dpi.")));
}

void AppToolScanPanelTest::typedNumberIsScanned()
{
    // The number is still being typed when Scan is pressed (the button takes no focus, F5 neither): it is the one, which
    // is scanned
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QVERIFY(PanelFixture::typeNumber(gui->getPanel()->getResolutionBox(), QStringLiteral("150")));
    gui->getScanButton()->click();
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(fixture.scanner->getRequests().back().settings.resolution, 150);

    fixture.scanner->setFeederSheetCount(5);
    QVERIFY(PanelFixture::typeNumber(gui->getPanel()->getSheetsBox(), QStringLiteral("2")));
    QTest::keyClick(gui->getPanel()->getSheetsBox(), Qt::Key_F5);
    QTRY_COMPARE(fixture.scanner->getScanCount(), 2);
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(fixture.scanner->getRequests().back().settings.sheetCount, 2);
    QCOMPARE(workspace->getPages().size(), size_t(3 + 2));
}

void AppToolScanPanelTest::sheets()
{
    // QS.5: sheets of the feeder, All first; from both sides a sheet has two pages; the glass has no such field
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    pdf::PDFSpinBox* box = gui->getPanel()->getSheetsBox();
    QCOMPARE(box->text(), QStringLiteral("All"));
    QVERIFY(!box->isHidden());
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanSheetsHint"));

    Settings settings = workspace->getSettings();
    settings.source = Source::FeederBothSides;
    workspace->setSettings(settings);
    const QLabel* hint = gui->getPanel()->findChild<QLabel*>(QStringLiteral("scanSheetsHint"));
    QCOMPARE(hint->text(), QStringLiteral("One sheet makes two pages. All scans until the feeder is empty."));
    QVERIFY(PanelFixture::typeNumber(box, QStringLiteral("10")));
    QTest::keyClick(box, Qt::Key_Return);
    QCOMPARE(workspace->getSettings().sheetCount, 10);
    QCOMPARE(hint->text(), QStringLiteral("One sheet makes two pages: 10 sheets, 20 pages. All scans until the feeder is empty."));

    settings = workspace->getSettings();
    settings.source = Source::Flatbed;
    workspace->setSettings(settings);
    QVERIFY(box->parentWidget()->isHidden());
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanSheetsHint"));

    // An automatic source may take the feeder: the count must not act unseen
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerCapabilities capabilities = TestScannerBackend::createOfficeCapabilities();
    capabilities.sources.front().source = Source::Automatic;
    scanner->setCapabilities(QString::fromLatin1(TestScannerBackend::OFFICE_ID), capabilities);
    PanelFixture automaticFixture(scanner);
    pdf::PDFAppScanToolGUI* automaticGui = automaticFixture.openOwnTab(&tab);
    QVERIFY(automaticGui);
    settings = automaticGui->getWorkspace()->getSettings();
    settings.source = Source::Automatic;
    automaticGui->getWorkspace()->setSettings(settings);
    QCOMPARE(automaticGui->getWorkspace()->getSettings().source, Source::Automatic);
    QVERIFY(!automaticGui->getPanel()->getSheetsBox()->parentWidget()->isHidden());
}

void AppToolScanPanelTest::quality()
{
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppOcrChoiceBox* box = gui->getPanel()->getQualityBox();
    QCOMPARE(box->currentText(), QStringLiteral("Standard"));
    QCOMPARE(box->itemText(1), QStringLiteral("High quality"));
    QCOMPARE(box->itemText(2), QStringLiteral("Lossless"));
    QVERIFY(pdftest::ToolKeysTester::focus(box));
    QTest::keyClick(box, Qt::Key_Down);
    QTRY_COMPARE(gui->getWorkspace()->getSettings().quality, pdf::PDFScannedPageCoder::Quality::High);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QCOMPARE(fixture.scanner->getRequests().back().quality, pdf::PDFScannedPageCoder::Quality::High);
}

void AppToolScanPanelTest::recapAndState()
{
    // The card Scanner through the states of the scanner (the frames -searching, -no-device, convert-scan)
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    std::vector<pdf::PDFScannerDevice> devices = PanelFixture::getStandardDevices();
    scanner->setDevices({ });
    scanner->holdSearch();
    PanelFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(PanelFixture::toolId());
    pdf::PDFAppScanToolGUI* gui = PanelFixture::getGUI(PanelFixture::getShell(tab));
    QVERIFY(gui);
    const pdf::PDFAppScanPanel* panel = gui->getPanel();
    const pdf::PDFKeyValueList* recap = PanelFixture::getList(gui, "scanRecap");
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("Looking for scanners…"));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Scanner")), QStringLiteral("Searching…"));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Source")), QStringLiteral("–"));
    QVERIFY(panel->getReloadLink()->isHidden());
    QVERIFY(!panel->getResolutionBox()->isEnabled());
    QVERIFY(panel->getQualityBox()->isEnabled());

    scanner->releaseSearch();
    QTRY_COMPARE(PanelFixture::getState(gui), QStringLiteral("No scanner found"));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Scanner")), QStringLiteral("None"));
    QVERIFY(!panel->getQualityBox()->isEnabled());

    scanner->setDevices(devices);
    gui->getWorkspace()->refreshDevices();
    QTRY_COMPARE(PanelFixture::getState(gui), QStringLiteral("Scanner ready"));
    QVERIFY(PanelFixture::prepare(gui));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Scanner")), QStringLiteral("Office scanner A4"));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Source")), QStringLiteral("Feeder"));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Mode")), QStringLiteral("Color"));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Paper")), QStringLiteral("A5"));
    QCOMPARE(recap->getRowCount(), 4);
    QVERIFY(panel->getResolutionBox()->isEnabled());

    // The frame of the preview adds its size
    Settings settings = gui->getWorkspace()->getSettings();
    settings.source = Source::Flatbed;
    gui->getWorkspace()->setSettings(settings);
    gui->getWorkspace()->setCustomArea(QRectF(5.0, 5.0, 156.0, 182.0));
    QCOMPARE(PanelFixture::getValue(recap, QStringLiteral("Area")), QStringLiteral("156 × 182 mm"));

    // Reload devices of the panel, disabled while it searches
    scanner->holdSearch();
    QVERIFY(!panel->getReloadLink()->isHidden());
    panel->getReloadLink()->click();
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("Looking for scanners…"));
    QVERIFY(!panel->getReloadLink()->isEnabled());
    scanner->releaseSearch();
    QTRY_VERIFY(panel->getReloadLink()->isEnabled());

    // The scanner is gone, the pages stay: the canvas shows them, so the panel has the only link to search again
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    scanner->setDevices({ });
    gui->getWorkspace()->refreshDevices();
    QTRY_COMPARE(gui->getWorkspace()->getPhase(), Phase::NoScanner);
    QVERIFY(!panel->getReloadLink()->isHidden());
    QVERIFY(gui->isConfirmEnabled());
}

void AppToolScanPanelTest::destinationInDocument()
{
    // The frames convert-scan, -scanned-add: both destinations, the name and the last page of the document
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    const pdf::PDFAppScanPanel* panel = gui->getPanel();
    QVERIFY(PanelFixture::isPartVisible(gui, "scanNewDocument"));
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanOnlyNewDocument"));
    QVERIFY(panel->getNewDocumentRadio()->isChecked());
    QVERIFY(panel->getAddRadio()->accessibleName().contains(QStringLiteral("report.pdf")));
    QCOMPARE(panel->findChild<QLabel*>(QStringLiteral("scanAddToDocumentNote"))->text(), QStringLiteral("The pages are added after the last page, 2."));
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Create PDF"));

    panel->getAddRadio()->click();
    QVERIFY(gui->getDestination().isAddedToDocument);
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Add Pages"));
    fixture.scanner->setFeederSheetCount(1);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Add 1 Page"));
    fixture.scanner->setFeederSheetCount(2);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Add 3 Pages"));
    QString status = gui->getStatusText();
    status.remove(QChar(0x2068)).remove(QChar(0x2069));
    QCOMPARE(status, QStringLiteral("Scan to PDF · 3 pages scanned · they will be added after page 2 of report.pdf"));

    // While the scanner works the destination waits
    fixture.scanner->setFeederSheetCount(1);
    fixture.scanner->holdPages();
    QVERIFY(gui->getWorkspace()->startScan());
    QVERIFY(!panel->getNewDocumentRadio()->isEnabled());
    QVERIFY(!panel->getAddRadio()->isEnabled());
    fixture.scanner->releasePages();
    QTRY_VERIFY(panel->getAddRadio()->isEnabled());
    panel->getNewDocumentRadio()->click();
    QVERIFY(!gui->getDestination().isAddedToDocument);
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Create PDF"));

    // A long name does not make the panel wider
    pdf::PDFAppScanDestination destination = gui->getDestination();
    destination.documentName = QString(300, QLatin1Char('W')) + QStringLiteral(".pdf");
    gui->getPanel()->setDestination(destination);
    PanelFixture::settle();
    QVERIFY(panel->getAddRadio()->text().contains(QChar(0x2026)));
    QVERIFY(panel->getAddRadio()->text().size() < 60);
    QVERIFY(panel->minimumSizeHint().width() <= 287);
}

void AppToolScanPanelTest::destinationRefused()
{
    // The frame -locked: a locked document takes no pages and says what to do; the tool works on for a new document
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    tab->getDocument()->setLocked(true);
    PanelFixture::settle();
    const QLabel* note = gui->getPanel()->findChild<QLabel*>(QStringLiteral("scanAddToDocumentNote"));
    QVERIFY(!gui->getPanel()->getAddRadio()->isEnabled());
    QCOMPARE(note->text(), QStringLiteral("Locked. Unlock the document to add pages."));
    QVERIFY(gui->getPanel()->getNewDocumentRadio()->isEnabled());
    tab->getDocument()->setLocked(false);
    PanelFixture::settle();
    QVERIFY(gui->getPanel()->getAddRadio()->isEnabled());

    // No permission to assemble the document (bit 11 of the permissions, ISO 32000-2 table 22) nor to change it (bit 4)
    QPointer<pdf::PDFAppDocumentTab> restrictedTab;
    pdf::PDFAppScanToolGUI* restrictedGui = fixture.openInDocument(PanelFixture::createRestrictedDocument(fixture.path(QStringLiteral("restricted.pdf"))), &restrictedTab);
    QVERIFY(restrictedGui);
    QVERIFY(!restrictedGui->getPanel()->getAddRadio()->isEnabled());
    QCOMPARE(restrictedGui->getPanel()->findChild<QLabel*>(QStringLiteral("scanAddToDocumentNote"))->text(), QStringLiteral("The author of the document does not allow pages to be added."));
    QVERIFY(PanelFixture::scan(restrictedGui->getWorkspace()));
    QVERIFY(restrictedGui->isConfirmEnabled());
}

void AppToolScanPanelTest::destinationOfOwnTab()
{
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::isPartVisible(gui, "scanOnlyNewDocument"));
    QVERIFY(!gui->getPanel()->getAddRadio()->isVisibleTo(gui->getPanel()));
    QVERIFY(!gui->getPanel()->getNewDocumentRadio()->isVisibleTo(gui->getPanel()));
}

void AppToolScanPanelTest::progress()
{
    // The frame -scanning: the card stands only while the scanner works
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanProgress"));
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    fixture.scanner->setCancelIgnored(true);
    QVERIFY(workspace->startScan());
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    QVERIFY(PanelFixture::isPartVisible(gui, "scanProgress"));
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanNoAnswer"));
    const pdf::PDFAppToolProgressCard* card = gui->getPanel()->findChild<pdf::PDFAppToolProgressCard*>(QStringLiteral("scanProgress"));
    QTRY_COMPARE(card->getTitleLabel()->text(), QStringLiteral("Scanning page 2"));
    QVERIFY(card->getStepLabel()->text().endsWith(QStringLiteral("Stop ends the scan and keeps the scanned pages")));
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("Scanning"));
    QCOMPARE(gui->getStatusText(), QStringLiteral("Scanning page 2 · Stop ends the scan and keeps the scanned pages"));
    QVERIFY(!gui->getPanel()->getQualityBox()->isEnabled());

    PanelFixture::getShell(tab)->stop();
    QCOMPARE(card->getTitleLabel()->text(), QStringLiteral("Stopping…"));
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("Stopping…"));
    QCOMPARE(gui->getStatusText(), QStringLiteral("Stopping · the scanner may finish its sheet"));
    fixture.scanner->setCancelIgnored(false);
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanProgress"));
}

void AppToolScanPanelTest::resultCard()
{
    // 437 x 620 pixels at 75 dpi = 148.0 x 210.0 mm; the size of the PDF is the sum of the coded pages
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    const pdf::PDFKeyValueList* result = PanelFixture::getList(gui, "scanResult");
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Scanned pages")), QStringLiteral("0"));
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Page size")), QStringLiteral("–"));
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Estimated size")), QStringLiteral("–"));
    QVERIFY(PanelFixture::scan(workspace));
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Scanned pages")), QStringLiteral("3"));
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Page size")), QStringLiteral("148 × 210 mm"));
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Estimated size")), pdf::PDFDocumentToolFormat::formatSize(workspace->getEstimatedSize()));

    // One turned page is another size, all of them the size of a landscape page
    std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
    pages[0].turn = pdf::PageRotation::Rotate90;
    QVERIFY(workspace->commitPages(pages, QStringLiteral("Turn")));
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Page size")), QStringLiteral("Different sizes"));
    pages[1].turn = pdf::PageRotation::Rotate270;
    pages[2].turn = pdf::PageRotation::Rotate90;
    QVERIFY(workspace->commitPages(pages, QStringLiteral("Turn")));
    QCOMPARE(PanelFixture::getValue(result, QStringLiteral("Page size")), QStringLiteral("210 × 148 mm"));
}

void AppToolScanPanelTest::selectedPage()
{
    // The frame -page: "2 of 3", Size, Scanned at, and Turned only of a turned page
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanSelectedPageSection"));
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QVERIFY(PanelFixture::scan(workspace));
    const quint64 pageId = workspace->getPages().at(1).id;
    workspace->setSelection(pageId, { pageId });
    QVERIFY(PanelFixture::isPartVisible(gui, "scanSelectedPageSection"));
    const pdf::PDFKeyValueList* list = PanelFixture::getList(gui, "scanSelectedPage");
    QCOMPARE(gui->getPanel()->findChild<pdf::PDFTag*>(QStringLiteral("scanSelectedPageTag"))->text(), QStringLiteral("2 of 3"));
    QCOMPARE(list->getRowCount(), 2);
    QCOMPARE(PanelFixture::getValue(list, QStringLiteral("Size")), QStringLiteral("148 × 210 mm"));
    QCOMPARE(PanelFixture::getValue(list, QStringLiteral("Scanned at")), QStringLiteral("75 dpi, color"));
    const std::pair<pdf::PageRotation, QString> turns[] = { { pdf::PageRotation::Rotate270, QStringLiteral("90° left") }, { pdf::PageRotation::Rotate90, QStringLiteral("90° right") },
                                                            { pdf::PageRotation::Rotate180, QStringLiteral("180°") } };
    for (const auto& [turn, text] : turns)
    {
        std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
        pages[1].turn = turn;
        QVERIFY(workspace->commitPages(pages, QStringLiteral("Turn")));
        QCOMPARE(PanelFixture::getValue(list, QStringLiteral("Turned")), text);
    }

    // The size of a page, which lies, is said as the user sees it on the canvas
    workspace->undo();
    QCOMPARE(PanelFixture::getValue(list, QStringLiteral("Turned")), QStringLiteral("90° right"));
    QCOMPARE(PanelFixture::getValue(list, QStringLiteral("Size")), QStringLiteral("210 × 148 mm"));
    QVERIFY(workspace->commitPages({ }, QStringLiteral("Remove")));
    QVERIFY(!PanelFixture::isPartVisible(gui, "scanSelectedPageSection"));
}

void AppToolScanPanelTest::panelScrollsWhole()
{
    // The card of the progress and the section of the page do not fit into the window any more: the panel scrolls, no row
    // of its lists is squeezed out. The held scan says nothing, so nothing else puts the panel right.
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    Settings settings = gui->getWorkspace()->getSettings();
    settings.source = Source::FeederBothSides;
    settings.sheetCount = 10;
    gui->getWorkspace()->setSettings(settings);
    PanelFixture::settle();
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    QVERIFY(gui->getWorkspace()->startScan());
    QTRY_COMPARE(gui->getWorkspace()->getPages().size(), size_t(1));
    const QList<pdf::PDFKeyValueList*> lists = gui->getPanel()->findChildren<pdf::PDFKeyValueList*>();
    QVERIFY(lists.size() >= 3);
    const auto isWhole = [&lists]() { return std::all_of(lists.cbegin(), lists.cend(), [](const pdf::PDFKeyValueList* list) { return list->height() >= list->minimumSizeHint().height(); }); };
    QTRY_VERIFY(isWhole());
    PanelFixture::settle();
    QVERIFY(isWhole());
    fixture.scanner->releasePages();
    QTRY_VERIFY(!gui->getWorkspace()->isScanning());
}

void AppToolScanPanelTest::blankPagesInTexts()
{
    // The frame -blank-pages: "10 · 3 blank" in Result, "3 are blank" in the status bar
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    fixture.scanner->setBlankPages({ 2, 4, 5 });
    fixture.scanner->setFeederSheetCount(3);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    const pdf::PDFKeyValueList* list = PanelFixture::getList(gui, "scanResult");
    QCOMPARE(PanelFixture::getValue(list, QStringLiteral("Scanned pages")), QStringLiteral("3 · 1 blank"));
    QVERIFY2(gui->getStatusText().startsWith(QStringLiteral("Scan to PDF · 3 pages scanned, 1 is blank · about ")), qPrintable(gui->getStatusText()));
    fixture.scanner->setFeederSheetCount(3);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QCOMPARE(PanelFixture::getValue(list, QStringLiteral("Scanned pages")), QStringLiteral("6 · 3 blank"));
    QVERIFY2(gui->getStatusText().contains(QStringLiteral("6 pages scanned, 3 are blank")), qPrintable(gui->getStatusText()));
}

void AppToolScanPanelTest::tooLargePage()
{
    // The menu, the panel, the button and F5 say why a page is not scanned, before the scanner works on it
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerCapabilities capabilities = TestScannerBackend::createOfficeCapabilities();
    for (pdf::PDFScanSourceCapabilities& source : capabilities.sources)
    {
        source.resolutions = { 75, 300, 600, 1200 };
        source.maximumSize = QSizeF(215.9, 355.6);
    }
    scanner->setCapabilities(QString::fromLatin1(TestScannerBackend::OFFICE_ID), capabilities);
    PanelFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    Settings settings = gui->getWorkspace()->getSettings();
    settings.paper = Paper::Legal;
    gui->getWorkspace()->setSettings(settings);
    PanelFixture::settle();
    const QStringList titles = PanelFixture::getRowTitles(gui->getScanToolbar()->getResolutionMenu());
    const QStringList descriptions = PanelFixture::getRowDescriptions(gui->getScanToolbar()->getResolutionMenu());
    QCOMPARE(descriptions.value(titles.indexOf(QStringLiteral("1200 dpi"))), QStringLiteral("Too large for this paper"));
    QCOMPARE(descriptions.value(titles.indexOf(QStringLiteral("600 dpi"))), QStringLiteral("Fine print and drawings"));
    QVERIFY(gui->getScanButton()->isEnabled());

    // The row can be chosen: a smaller paper may come next
    gui->getScanToolbar()->getResolutionMenu()->findRow(1200)->click();
    PanelFixture::settle();
    const QString refusal = QStringLiteral("Too large for 1200 dpi. Choose 600 dpi or a smaller paper.");
    QVERIFY(!gui->getScanButton()->isEnabled());
    QCOMPARE(gui->getScanButton()->toolTip(), refusal);
    QCOMPARE(gui->getCanvas()->getStateView()->getContent().hint, refusal);
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("The page is too large for 1200 dpi"));
    QStringList panelTexts;
    for (const QLabel* label : gui->getPanel()->findChildren<QLabel*>())
    {
        panelTexts << (label->isVisibleTo(gui->getPanel()) ? label->text() : QString());
    }
    QVERIFY(panelTexts.contains(QStringLiteral("The page is too large")));
    QVERIFY(panelTexts.contains(refusal));
    const QStringList keys = pdftest::ToolKeysTester::getRows(PanelFixture::getShell(tab)->getKeyGroups(), pdf::PDFAppToolKeyGroup::createToolGroup().title);
    QVERIFY2(std::any_of(keys.cbegin(), keys.cend(), [&refusal](const QString& key) { return key.startsWith(QStringLiteral("Scan | F5")) && key.contains(refusal); }), qPrintable(keys.join(QLatin1Char('\n'))));
    gui->getScanToolbar()->getPaperMenu()->findRow(int(Paper::A5))->click();
    PanelFixture::settle();
    QVERIFY(gui->getScanButton()->isEnabled());
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("Scanner ready"));
}

/// Every text of the application is much longer (as in German or Finnish)
class LongTranslator : public QTranslator
{
public:
    bool isEmpty() const override { return false; }
    QString translate(const char*, const char* sourceText, const char*, int) const override
    {
        const QString text = QString::fromUtf8(sourceText);
        return text.size() < 4 || text.startsWith(QLatin1Char('%')) ? text : text + QLatin1Char(' ') + QStringLiteral("en langer ").repeated(40).left(text.size() * 2 / 5).trimmed();
    }
};

void AppToolScanPanelTest::smallWindow_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("isLongLanguage");
    for (const bool isLong : { false, true })
    {
        QTest::addRow("720 x 480%s", isLong ? ", long texts" : "") << QSize(720, 480) << isLong;
        QTest::addRow("960 x 540%s", isLong ? ", long texts" : "") << QSize(960, 540) << isLong;
    }
}

void AppToolScanPanelTest::smallWindow()
{
    // The canvas between both panels in a small window: every shown button of it is whole, nothing goes over its edge - in
    // the states, with the message of an error, with a page. (QT_SCALE_FACTOR=2 gives the same sizes at 200 %.)
    QFETCH(QSize, size);
    QFETCH(bool, isLongLanguage);
    LongTranslator translator;
    const auto removeTranslator = qScopeGuard([&translator]() { QCoreApplication::removeTranslator(&translator); });
    if (isLongLanguage)
    {
        QCoreApplication::installTranslator(&translator);
    }
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    fixture.window->resize(size);
    PanelFixture::settle();
    QCOMPARE(fixture.window->size(), size);
    const pdf::PDFAppScanCanvas* canvas = gui->getCanvas();
    const auto findProblemsIn = [](const QWidget* canvas)
    {
        // The part of the window, in which the panel is seen (a panel wider than its place is cut at its edge)
        QStringList problems;
        if (canvas->visibleRegion().boundingRect().width() < canvas->width())
        {
            problems << QStringLiteral("cut: the whole %1 (%2 of %3)").arg(canvas->objectName()).arg(canvas->visibleRegion().boundingRect().width()).arg(canvas->width());
        }
        for (const QWidget* widget : canvas->findChildren<QWidget*>())
        {
            const QAbstractButton* button = qobject_cast<const QAbstractButton*>(widget);
            const QLabel* label = qobject_cast<const QLabel*>(widget);
            if ((!button && !label) || !widget->isVisible() || (label && label->text().isEmpty()))
            {
                continue;
            }
            const QRect rect(widget->mapTo(canvas, QPoint(0, 0)), widget->size());
            const QString text = button ? button->text() : label->text();
            if (rect.left() < 0 || rect.right() > canvas->width())
            {
                problems << QStringLiteral("outside: %1 (%2 to %3 of %4)").arg(text).arg(rect.left()).arg(rect.right()).arg(canvas->width());
            }
            const int neededWidth = button && !text.isEmpty() ? button->sizeHint().width() : (label && !label->wordWrap() ? label->minimumSizeHint().width() : 0);
            if (widget->width() < neededWidth)
            {
                problems << QStringLiteral("cut: %1 (%2 of %3)").arg(text).arg(widget->width()).arg(neededWidth);
            }
        }
        return problems;
    };
    const pdf::PDFAppScanPageList* list = gui->getPageList();
    const auto check = [&findProblemsIn, canvas, list]()
    {
        PanelFixture::settle();
        const QStringList problems = findProblemsIn(canvas) + findProblemsIn(list);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('|'))));
    };
    fixture.scanner->setBlankPages({ 1 });
    const std::pair<Kind, bool> errors[] = { { Kind::PaperJam, true }, { Kind::Busy, true }, { Kind::NeedsOwnProgram, true }, { Kind::PageTooLarge, true } };
    check();

    // The states of a scanner, which cannot be used, by their facts
    for (const Phase phase : { Phase::Unavailable, Phase::NoScanner, Phase::ScannerFailed })
    {
        for (const Kind kind : { Kind::LibraryMissing, Kind::NotAvailable, Kind::DeviceNotFound, Kind::NeedsOwnProgram })
        {
            pdf::PDFAppScanCanvasFacts facts;
            facts.phase = phase;
            facts.unavailability = kind;
            facts.scannerError = kind;
            facts.hasOtherScanner = true;
            facts.canRefreshDevices = true;
            canvas->getStateView()->setContent(facts.getStateContent());
            check();
        }
    }
    canvas->getStateView()->setContent(pdf::PDFAppScanStateContent());
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    QVERIFY(gui->getWorkspace()->startScan());
    QTRY_COMPARE(gui->getWorkspace()->getPages().size(), size_t(1));
    check();
    gui->getWorkspace()->stopScan();
    check();
    fixture.scanner->releasePages();
    QTRY_VERIFY(!gui->getWorkspace()->isScanning());
    check();
    QCOMPARE(canvas->getView(), pdf::PDFAppScanView::Page);
    for (const pdf::PDFAppScanEdits::Command command : { pdf::PDFAppScanEdits::Command::TurnLeft, pdf::PDFAppScanEdits::Command::TurnRight, pdf::PDFAppScanEdits::Command::Replace, pdf::PDFAppScanEdits::Command::Remove })
    {
        QVERIFY(canvas->getCommandButton(command)->isVisible());
    }

    QVERIFY(list->getRemoveBlankPagesButton()->isVisible());

    // What the page is, is said somewhere: in the bar or by the tooltip
    const QString barTitle = canvas->getTitleLabel()->text();
    QVERIFY(!canvas->getStage()->toolTip().isEmpty() || !barTitle.isEmpty());
    for (const auto& [kind, isMessage] : errors)
    {
        fixture.scanner->setError(1, kind);
        fixture.scanner->setFeederSheetCount(2);
        QVERIFY(PanelFixture::scan(gui->getWorkspace()));
        QCOMPARE(gui->getWorkspace()->getScanError().kind, kind);
        QCOMPARE(canvas->getMessageView()->isVisible(), isMessage);
        check();
        gui->getWorkspace()->clearScanError();
    }
}

// ------------------------------------------------------------------ the texts

void AppToolScanPanelTest::errorTexts_data()
{
    QTest::addColumn<int>("kind");
    for (int kind = int(Kind::NotAvailable); kind <= int(Kind::PageTooLarge); ++kind)
    {
        QTest::newRow(qPrintable(QString::number(kind))) << kind;
    }
}

void AppToolScanPanelTest::errorTexts()
{
    // Every error has a title and says what to do; no word of the technology of the system (the advice for Linux names
    // its library)
    QFETCH(int, kind);
    const Kind error = Kind(kind);
    const QString title = Texts::getErrorTitle(error);
    const QString text = Texts::getErrorText(error);
    QVERIFY(!title.isEmpty());
    QVERIFY(!title.endsWith(QLatin1Char('.')));
    QVERIFY(text.endsWith(QLatin1Char('.')));
    for (const char* word : { "WIA", "TWAIN", "backend", "COM ", "HRESULT", "0x", "null", "timeout", "pdf4qt" })
    {
        QVERIFY2(!title.contains(QString::fromLatin1(word), Qt::CaseInsensitive) && !text.contains(QString::fromLatin1(word), Qt::CaseInsensitive), word);
    }
    QCOMPARE((title + text).contains(QStringLiteral("SANE")), error == Kind::LibraryMissing);
}

void AppToolScanPanelTest::statusTexts()
{
    // The status bar through the states of the frames
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    std::vector<pdf::PDFScannerDevice> devices = PanelFixture::getStandardDevices();
    scanner->setDevices({ });
    scanner->holdSearch();
    PanelFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(PanelFixture::toolId());
    pdf::PDFAppScanToolGUI* gui = PanelFixture::getGUI(PanelFixture::getShell(tab));
    const auto getText = [gui]() { return gui->getStatusText().remove(QChar(0x2068)).remove(QChar(0x2069)); };
    QCOMPARE(getText(), QStringLiteral("Scan to PDF · looking for scanners"));
    scanner->releaseSearch();
    QTRY_COMPARE(getText(), QStringLiteral("Scan to PDF · no scanner found"));
    scanner->setDevices(devices);
    gui->getWorkspace()->refreshDevices();
    QTRY_COMPARE(getText(), QStringLiteral("Scan to PDF · Office scanner A4 ready · nothing scanned yet"));
    QVERIFY(PanelFixture::prepare(gui));

    scanner->setError(1, Kind::PaperJam);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QCOMPARE(getText(), QStringLiteral("Scan to PDF · the scanner stopped, nothing was scanned"));
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("The paper is jammed"));
    scanner->setError(2, Kind::PaperJam);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QCOMPARE(getText(), QStringLiteral("Scan to PDF · the scanner stopped, 1 page is kept"));
    scanner->setError(1, Kind::NeedsOwnProgram);
    scanner->setFeederSheetCount(2);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QCOMPARE(getText(), QStringLiteral("Scan to PDF · the scanner needs the program of its manufacturer"));
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("This scanner cannot be used"));
    scanner->setError(0, Kind::None);
    scanner->setFeederSheetCount(2);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    QVERIFY(getText().startsWith(QStringLiteral("Scan to PDF · 3 pages scanned · about ")));

    // No scanning on this computer
    std::shared_ptr<TestScannerBackend> missing = TestScannerBackend::createStandard();
    missing->setAvailability(pdf::PDFScannerError(Kind::LibraryMissing));
    PanelFixture missingFixture(missing);
    QPointer<pdf::PDFAppToolTab> missingTab = missingFixture.createToolTab(PanelFixture::toolId());
    const pdf::PDFAppScanToolGUI* missingGui = PanelFixture::getGUI(PanelFixture::getShell(missingTab));
    QCOMPARE(missingGui->getStatusText(), QStringLiteral("Scan to PDF · the SANE library was not found"));
    QCOMPARE(PanelFixture::getState(missingGui), QStringLiteral("The SANE library was not found"));
    QVERIFY(!missingGui->getPanel()->getQualityBox()->isEnabled());
}

void AppToolScanPanelTest::scannedPageNumbers()
{
    // Three pages, then Scan More: the page in work is the fourth one everywhere, as in the list. Stop counts the pages of
    // this scan.
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui && PanelFixture::scan(gui->getWorkspace()));
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    const auto checkTexts = [gui](const QString& text)
    {
        QTRY_COMPARE(gui->getCanvas()->getStateView()->getContent().title, text + QStringLiteral("…"));
        QTRY_VERIFY2(gui->getStatusText().contains(text), qPrintable(gui->getStatusText()));
        QTRY_COMPARE(gui->getPanel()->findChild<pdf::PDFAppToolProgressCard*>(QStringLiteral("scanProgress"))->getTitleLabel()->text(), text);
    };
    fixture.scanner->setFeederSheetCount(3);
    fixture.scanner->holdPages();
    QVERIFY(workspace->startScan());
    checkTexts(QStringLiteral("Scanning page 4"));
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop (0)"));
    fixture.scanner->letPages(1);
    checkTexts(QStringLiteral("Scanning page 5"));
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop (1)"));
    workspace->stopScan();
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());

    // A replaced page keeps its number
    fixture.scanner->setFeederSheetCount(1);
    fixture.scanner->holdPages();
    QVERIFY(workspace->startReplacement(workspace->getPages().at(2).id));
    checkTexts(QStringLiteral("Scanning page 3 again"));
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(workspace->getPages().size(), size_t(4));
}

void AppToolScanPanelTest::statusItems()
{
    // The page and the zoom of the own tab in the status bar follow the canvas
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui && PanelFixture::scan(gui->getWorkspace()));
    PanelFixture::settle();
    const pdf::PDFAppDocumentStatusBar* statusBar = tab->getToolPage()->getTabView()->getStatusBar();
    QVERIFY(statusBar->getZoomItem()->isVisible());
    QCOMPARE(statusBar->getPageText(), QStringLiteral("Page 1 / 3"));

    // A small window fits the page by less than 100 %
    fixture.window->resize(1100, 700);
    PanelFixture::settle();
    const QString fitText = statusBar->getZoomText();
    QVERIFY2(fitText != QStringLiteral("100 %"), qPrintable(fitText));
    gui->getCanvas()->findChild<QAbstractButton*>(QStringLiteral("scanZoomActual"))->click();
    QCOMPARE(statusBar->getZoomText(), QStringLiteral("100 %"));
    gui->getCanvas()->findChild<QAbstractButton*>(QStringLiteral("scanZoomFit"))->click();
    QCOMPARE(statusBar->getZoomText(), fitText);

    const quint64 pageId = gui->getWorkspace()->getPages().at(1).id;
    gui->getWorkspace()->setSelection(pageId, { pageId });
    QCOMPARE(statusBar->getPageText(), QStringLiteral("Page 2 / 3"));
}

void AppToolScanPanelTest::silentScannerTexts()
{
    // Plan 3.4: after a while without a message the scan goes on, the panel says it (the frame -not-responding); by
    // values, a test does not wait for it
    pdf::PDFScanSnapshot scan;
    scan.state = pdf::PDFScanSnapshot::State::Scanning;
    scan.pageCount = 1;
    scan.percentage = 25;
    QVERIFY(Texts::getNoAnswerText(Phase::Scanning, scan).isEmpty());
    QCOMPARE(Texts::getProgressText(Phase::Scanning, scan), QStringLiteral("25 % of this page · Stop ends the scan and keeps the scanned pages"));
    scan.isResponding = false;
    QVERIFY(Texts::getNoAnswerText(Phase::Scanning, scan).startsWith(QStringLiteral("No answer for a while. Some scanners are slow, so the scan goes on.")));
    QVERIFY(Texts::getNoAnswerText(Phase::Previewing, scan).contains(QStringLiteral("the preview goes on")));

    // After Stop there is nothing to press any more
    QVERIFY(!Texts::getNoAnswerText(Phase::Stopping, scan).contains(QStringLiteral("press Stop")));
    scan.state = pdf::PDFScanSnapshot::State::Waiting;
    scan.isResponding = true;
    QCOMPARE(Texts::getProgressText(Phase::Scanning, scan), QStringLiteral("It may still finish its last work, or its lamp warms up."));
}

void AppToolScanPanelTest::resolutionTexts()
{
    // The numbers have the language of the application, not of the computer
    PanelFixture fixture;
    const QSizeF a4(210.0, 297.0);
    QCOMPARE(Texts::getResolutionTitle(1200), QStringLiteral("1200 dpi"));
    QCOMPARE(Texts::getResolutionDescription(75, a4, Mode::Color), QStringLiteral("Draft"));
    QCOMPARE(Texts::getResolutionDescription(150, a4, Mode::Color), QStringLiteral("Reading on screen"));
    QCOMPARE(Texts::getResolutionDescription(300, a4, Mode::Color), QStringLiteral("Standard for documents"));
    QCOMPARE(Texts::getResolutionDescription(600, a4, Mode::Color), QStringLiteral("Fine print and drawings"));

    // Gray has a byte for a pixel (139 201 551 bytes), black and white a bit (14031 rows of 1241 bytes)
    const QString gray = Texts::getResolutionDescription(1200, a4, Mode::Grayscale);
    QVERIFY2(gray.contains(QStringLiteral("132.8 MB")), qPrintable(gray));
    QVERIFY(Texts::getResolutionDescription(1200, a4, Mode::BlackAndWhite).contains(QStringLiteral("16.6 MB")));
    QCOMPARE(Texts::getResolutionDescription(2400, QSizeF(), Mode::Color), QStringLiteral("Archival, 64 times more data than 300 dpi"));
}

void AppToolScanPanelTest::closeQuestionTexts()
{
    // The frame -leave, decided by the owner 2026-12-25; one page is not "the 1 scanned pages"
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(!gui->getCloseQuestion().isValid());
    fixture.scanner->setFeederSheetCount(1);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    pdf::PDFAppToolCloseQuestion question = gui->getCloseQuestion();
    QCOMPARE(question.title, QStringLiteral("Discard the scanned page?"));
    QCOMPARE(question.discardText, QStringLiteral("Discard Page"));
    fixture.scanner->setFeederSheetCount(11);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    question = gui->getCloseQuestion();
    QCOMPARE(question.title, QStringLiteral("Discard the 12 scanned pages?"));
    QCOMPARE(question.text, QStringLiteral("The pages are not in a PDF yet. Closing the tool removes them; save them as a PDF to keep them."));
    QCOMPARE(question.keepText, QStringLiteral("Keep Scanning"));
    QCOMPARE(question.actionText, QStringLiteral("Save as PDF…"));
    QCOMPARE(question.actionIconName, QStringLiteral("save-as"));
    QCOMPARE(question.discardText, QStringLiteral("Discard Pages"));
}

// ------------------------------------------------------------------ Save as PDF…

void AppToolScanPanelTest::saveClosesOwnTab()
{
    // QS.9: the question of the own tab -> the file -> the tab is gone, the file has the pages, Recent and the last
    // values know it
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    Settings settings = gui->getWorkspace()->getSettings();
    settings.mode = Mode::Grayscale;
    gui->getWorkspace()->setSettings(settings);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("toolTabActionButton")));
    QTRY_VERIFY(!tab);
    QTRY_COMPARE(PanelFixture::getPageCount(file), 3);
    QCOMPARE(fixture.proposedFiles.size(), qsizetype(1));
    QCOMPARE(QFileInfo(fixture.proposedFiles.front()).suffix(), QStringLiteral("pdf"));
    QVERIFY(!Dialogs::findOpenDialog(QStringLiteral("scanSaveDialog")));
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));

    pdf::PDFAppScanToolGUI* nextGui = PanelFixture::getGUI(PanelFixture::getShell(fixture.createToolTab(PanelFixture::toolId())));
    QTRY_COMPARE(nextGui->getWorkspace()->getPhase(), Phase::Ready);
    QCOMPARE(nextGui->getWorkspace()->getSettings().mode, Mode::Grayscale);
    QVERIFY(nextGui->getWorkspace()->getPages().empty());

    // The temporary files of the pages went with the tool
    QTRY_COMPARE(QDir(fixture.context->getToolTemporaryFolder()).entryList(QDir::Files).size(), qsizetype(0));
}

void AppToolScanPanelTest::saveClosesTabOfDocument()
{
    // The tab of a document: the same choice before its close; the destination "Add to" changes nothing, the pages go
    // into a new file beside the document
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    gui->setAddedToDocument(true);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QDialog* question = Dialogs::findOpenDialog(QStringLiteral("toolCloseQuestion"));
    QVERIFY(question);
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("toolCloseAction"))->text(), QStringLiteral("Save as PDF…"));
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseAction")));
    QTRY_VERIFY(!tab);
    QCOMPARE(PanelFixture::getPageCount(file), 3);
    QCOMPARE(QFileInfo(fixture.proposedFiles.front()).absolutePath(), fixture.folderPath());
    QCOMPARE(PanelFixture::getPageCount(fixture.path(QStringLiteral("report.pdf"))), 2);
}

void AppToolScanPanelTest::saveFromCancelKeepsDocument()
{
    // Cancel of the toolbar (no leave waits): the tool closes after the save, the tab shows its document
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    pdftest::NestedEventLoopGuard loopGuard;
    PanelFixture::getShell(tab.data())->cancel();
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseAction")));
    QTRY_VERIFY(!PanelFixture::getShell(tab.data()));
    QVERIFY(tab);
    QCOMPARE(PanelFixture::getPageCount(file), 3);
    QVERIFY(!tab->getDocument()->getUndoStack()->canUndo());
}

void AppToolScanPanelTest::saveCanceled_data()
{
    QTest::addColumn<bool>("isInDocument");
    QTest::newRow("own tab") << false;
    QTest::newRow("tab of a document") << true;
}

void AppToolScanPanelTest::saveCanceled()
{
    // A canceled file dialog: nothing is lost, the tool stays and asks the next time again
    QFETCH(bool, isInDocument);
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> toolTab;
    QPointer<pdf::PDFAppDocumentTab> documentTab;
    QPointer<pdf::PDFAppScanToolGUI> gui = isInDocument ? fixture.openInDocument(&documentTab) : fixture.openOwnTab(&toolTab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    pdf::PDFAppTab* tab = isInDocument ? static_cast<pdf::PDFAppTab*>(documentTab.data()) : toolTab.data();
    const QString questionName = isInDocument ? QStringLiteral("toolCloseQuestion") : QStringLiteral("toolTabCloseDialog");
    const QString actionName = isInDocument ? QStringLiteral("toolCloseAction") : QStringLiteral("toolTabActionButton");
    fixture.answerSaveBy(QString());
    pdftest::NestedEventLoopGuard loopGuard;
    for (int i = 0; i < 2; ++i)
    {
        QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
        QVERIFY(Dialogs::answer(questionName, actionName));
        QTRY_COMPARE(fixture.proposedFiles.size(), qsizetype(i + 1));
        PanelFixture::settle();
        QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
        QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
        QVERIFY(gui);
        QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
        QVERIFY(gui->hasUnsavedWork());
        QVERIFY(gui->isConfirmEnabled());
    }

    // Cancel of the dialog of the save, before a file was chosen: the file dialog goes with it
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::answer(questionName, actionName));
    QTRY_VERIFY(Dialogs::findFileRequest());
    QVERIFY(Dialogs::cancelFile());
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(gui);
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
}

void AppToolScanPanelTest::saveFailsAndGoesOn()
{
    // A file, which cannot be written (its folder does not exist, a full disk ends the same way): the dialog says it, the
    // leave still waits, another file can be chosen; Keep Scanning ends it
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    QPointer<pdf::PDFAppScanToolGUI> gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    fixture.answerSaveBy(fixture.path(QStringLiteral("missing folder/saved.pdf")));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("toolTabActionButton")));
    const auto isFailureShown = []()
    {
        const QDialog* dialog = Dialogs::findOpenDialog(QStringLiteral("scanSaveDialog"));
        const QPushButton* button = dialog ? dialog->findChild<QPushButton*>(QStringLiteral("scanSaveAnotherFile")) : nullptr;
        return button && button->isVisible();
    };
    QTRY_VERIFY(isFailureShown());
    QVERIFY(pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
    QCOMPARE(Dialogs::findOpenDialog(QStringLiteral("scanSaveDialog"))->findChild<QPushButton*>(QStringLiteral("scanSaveCancel"))->text(), QStringLiteral("Keep Scanning"));
    QVERIFY(Dialogs::answer(QStringLiteral("scanSaveDialog"), QStringLiteral("scanSaveCancel")));
    QVERIFY(gui);
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
    QVERIFY(gui->hasUnsavedWork());

    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("toolTabActionButton")));
    QTRY_VERIFY(isFailureShown());
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QVERIFY(Dialogs::answer(QStringLiteral("scanSaveDialog"), QStringLiteral("scanSaveAnotherFile")));
    QTRY_VERIFY(!tab);
    QCOMPARE(PanelFixture::getPageCount(file), 3);
}

void AppToolScanPanelTest::saveRefusesOpenFile()
{
    // The file of an open document is never replaced under it (the rule of the result dialog)
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    const QString openFile = fixture.path(QStringLiteral("report.pdf"));
    fixture.answerSaveBy(openFile);
    PanelFixture::getShell(tab.data())->cancel();
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseAction")));
    QTRY_VERIFY(Dialogs::findOpenDialog(QStringLiteral("scanSaveDialog")) && Dialogs::findOpenDialog(QStringLiteral("scanSaveDialog"))->findChild<QPushButton*>(QStringLiteral("scanSaveAnotherFile"))->isVisible());
    QVERIFY(Dialogs::reject(QStringLiteral("scanSaveDialog")));
    QCOMPARE(PanelFixture::getPageCount(openFile), 2);
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
}

void AppToolScanPanelTest::saveAddsExtension()
{
    // "scan" becomes "scan.pdf"; when that file exists, the file dialog is asked again (only it lets a file be replaced)
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    const QString existing = pdftest::AppDocumentSamples::simple(fixture.folderPath(), QStringLiteral("taken.pdf"), 1);
    const QString other = fixture.path(QStringLiteral("other.PDF"));
    QStringList proposed;
    pdf::PDFAppFileDialogs::setSaveFileHandler([&](QWidget*, const QString& proposedFile)
    {
        proposed << proposedFile;
        return proposed.size() == 1 ? fixture.path(QStringLiteral("taken")) : other;
    });
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("toolTabActionButton")));
    QTRY_VERIFY(!tab);
    QCOMPARE(proposed.size(), qsizetype(2));
    QCOMPARE(QFileInfo(proposed.at(1)), QFileInfo(existing));
    QCOMPARE(PanelFixture::getPageCount(existing), 1);
    QCOMPARE(PanelFixture::getPageCount(other), 3);

    gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    fixture.scanner->setFeederSheetCount(2);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    fixture.answerSaveBy(fixture.path(QStringLiteral("plain")));
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("toolTabActionButton")));
    QTRY_VERIFY(!tab);
    QCOMPARE(PanelFixture::getPageCount(fixture.path(QStringLiteral("plain.pdf"))), 2);
}

void AppToolScanPanelTest::saveDuringScan()
{
    // The question comes also during the scan: a canceled file dialog leaves the scan alone, a chosen file stops it; the
    // driver, which hangs, is not waited for
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    QPointer<pdf::PDFAppScanToolGUI> gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    fixture.scanner->setHanging(true);
    QVERIFY(gui->getWorkspace()->startScan());
    QTRY_COMPARE(gui->getWorkspace()->getPages().size(), size_t(1));
    fixture.answerSaveBy(QString());
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("toolTabActionButton")));
    QTRY_COMPARE(fixture.proposedFiles.size(), qsizetype(1));
    PanelFixture::settle();
    QVERIFY(gui);
    QCOMPARE(gui->getWorkspace()->getPhase(), Phase::Scanning);

    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::clickButton(Dialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")), QStringLiteral("toolTabActionButton")));
    std::optional<Phase> phaseOfSave;
    const QDialog* saveDialog = gui->askIncompleteClose();
    QVERIFY(saveDialog);
    ShowHook hook(saveDialog->findChild<QProgressBar*>(QStringLiteral("scanSaveProgress")), [&]() { phaseOfSave = gui->getWorkspace()->getPhase(); });
    QTRY_VERIFY(!tab);
    QVERIFY(phaseOfSave == Phase::Stopping);
    QCOMPARE(PanelFixture::getPageCount(file), 1);
    QVERIFY(!fixture.context->getScannerService()->isInUse());
    fixture.scanner->releaseHanging();
}

void AppToolScanPanelTest::saveTakesLatePage()
{
    // The pages change while the PDF is made (the scanner finishes its sheet after Stop): the file is written once more,
    // so the tool never closes with a page, which is in no file
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QVERIFY(PanelFixture::scan(workspace));
    std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
    const std::vector<pdf::PDFAppScanPageItem> allPages = pages;
    pages.pop_back();
    QVERIFY(workspace->commitPages(pages, QStringLiteral("Remove")));

    pdf::PDFAppScanSave save(workspace, nullptr);
    QSignalSpy finishedSpy(&save, &pdf::PDFAppScanSave::finished);
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QVERIFY(save.start(fixture.window, fixture.folderPath()));
    QVERIFY(!save.start(fixture.window, fixture.folderPath()));
    QProgressBar* bar = save.getDialog()->findChild<QProgressBar*>(QStringLiteral("scanSaveProgress"));
    QVERIFY(bar && bar->isHidden());
    ShowHook hook(bar, [&]() { workspace->commitPages(allPages, QStringLiteral("Late page")); });
    QTRY_COMPARE(finishedSpy.size(), qsizetype(1));
    QCOMPARE(finishedSpy.front().front().value<pdf::PDFAppScanSave::Result>(), pdf::PDFAppScanSave::Result::Saved);
    QCOMPARE(PanelFixture::getPageCount(file), 3);
    QCOMPARE(save.getSavedPages(), workspace->getPages());
    QVERIFY(!save.isRunning());
    QVERIFY(!save.getDialog());

    // The runner of the save is retired from the event loop: before the save of this test goes with the scope
    PanelFixture::settle();
}

void AppToolScanPanelTest::saveCanceledDuringWrite()
{
    // Cancel while the bytes go into the file: the file is whole, the tool stays and knows that the pages are saved
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    QPointer<pdf::PDFAppScanToolGUI> gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::clickButton(Dialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")), QStringLiteral("toolTabActionButton")));
    pdf::PDFAppScanSave* save = gui->findChild<pdf::PDFAppScanSave*>();
    QVERIFY(save && save->isRunning());
    QPointer<QDialog> dialog = save->getDialog();
    QVERIFY(dialog);

    // The run ends -> the write begins in the slot of the save -> the later slot is the click of the user
    bool isRejected = false;
    QObject context;
    ShowHook hook(dialog->findChild<QProgressBar*>(QStringLiteral("scanSaveProgress")), [&]()
    {
        // The runner is made after the show of the bar; its end comes from another thread, so later than this slot
        QMetaObject::invokeMethod(&context, [&]()
        {
            if (const pdf::PDFDocumentToolRunner* runner = save->findChild<pdf::PDFDocumentToolRunner*>())
            {
                connect(runner, &pdf::PDFDocumentToolRunner::runFinished, &context, [&]()
                {
                    isRejected = dialog != nullptr;
                    dialog->reject();
                });
            }
        }, Qt::QueuedConnection);
    });
    QTRY_VERIFY(isRejected);
    QTRY_VERIFY(gui && !gui->hasUnsavedWork());
    PanelFixture::settle();
    QVERIFY(tab && gui);
    QCOMPARE(PanelFixture::getPageCount(file), 3);
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
    QVERIFY(!tab->isTabUnsaved());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));

    // Nothing is left to lose: the next close asks nothing
    fixture.window->requestCloseTab(tab);
    QTRY_VERIFY(!tab);
}

void AppToolScanPanelTest::saveTabDeleted_data()
{
    QTest::addColumn<int>("moment");
    QTest::newRow("the file dialog is open") << 0;
    QTest::newRow("the PDF is made") << 1;
    QTest::newRow("the failure is shown") << 2;
}

void AppToolScanPanelTest::saveTabDeleted()
{
    // The tab goes while its save runs: the dialogs go with it, the leave ends, nothing hangs
    QFETCH(int, moment);
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    QPointer<pdf::PDFAppScanToolGUI> gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(PanelFixture::scan(gui->getWorkspace()));
    pdftest::NestedEventLoopGuard loopGuard;
    if (moment == 2)
    {
        fixture.answerSaveBy(fixture.path(QStringLiteral("missing/saved.pdf")));
    }
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::clickButton(Dialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")), QStringLiteral("toolTabActionButton")));
    QPointer<QDialog> dialog = gui->findChild<pdf::PDFAppScanSave*>()->getDialog();
    QVERIFY(dialog);
    switch (moment)
    {
        case 0:
            QTRY_VERIFY(Dialogs::findFileRequest());
            pdf::PDFDeferredDeletion::retire(tab.data());
            break;

        case 1:
        {
            ShowHook hook(dialog->findChild<QProgressBar*>(QStringLiteral("scanSaveProgress")), [&]() { pdf::PDFDeferredDeletion::retire(tab.data()); });
            QTRY_VERIFY(Dialogs::findFileRequest());
            Dialogs::answerFile(fixture.path(QStringLiteral("saved.pdf")));
            QTRY_VERIFY(!tab);
            break;
        }

        default:
            QTRY_VERIFY(dialog->findChild<QPushButton*>(QStringLiteral("scanSaveAnotherFile"))->isVisible());
            pdf::PDFDeferredDeletion::retire(tab.data());
            break;
    }
    PanelFixture::settle();
    QVERIFY(!tab);
    QVERIFY(!gui);
    QVERIFY(!dialog);
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
}

void AppToolScanPanelTest::quitWithTwoTabs_data()
{
    QTest::addColumn<bool>("isSecondSaved");
    QTest::newRow("both saved") << true;
    QTest::newRow("the second keeps scanning") << false;
}

void AppToolScanPanelTest::quitWithTwoTabs()
{
    // The quit asks both tools one by one, the tool in the tab of a document first, and waits for both saves. Keep
    // Scanning of the second one cancels the quit; the first one saves and closes all the same, its answer is honored
    // (owner 2026-11-24)
    QFETCH(bool, isSecondSaved);
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    QPointer<pdf::PDFAppScanToolGUI> gui = fixture.openOwnTab(&tab);
    QVERIFY(gui && PanelFixture::scan(gui->getWorkspace()));
    QPointer<pdf::PDFAppDocumentTab> documentTab;
    fixture.scanner->setFeederSheetCount(2);
    QPointer<pdf::PDFAppScanToolGUI> documentGui = fixture.openInDocument(&documentTab);
    QVERIFY(documentGui && PanelFixture::scan(documentGui->getWorkspace()));

    // The pages of a document are proposed beside it, the others in the folder of the documents
    const QString documentFile = fixture.path(QStringLiteral("of the document.pdf"));
    const QString ownFile = fixture.path(QStringLiteral("of the own tab.pdf"));
    const QString folder = QFileInfo(documentTab->getDocument()->getFilePath()).absolutePath();
    pdf::PDFAppFileDialogs::setSaveFileHandler([&](QWidget*, const QString& proposedFile) { return QFileInfo(proposedFile).absolutePath() == folder ? documentFile : ownFile; });
    pdftest::NestedEventLoopGuard loopGuard;
    QPointer<pdf::PDFAppMainWindow> window = fixture.window;
    QVERIFY(!window->close());
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseAction")));
    QTRY_VERIFY(Dialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")));
    QVERIFY(window && window->isVisible());
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), isSecondSaved ? QStringLiteral("toolTabActionButton") : QStringLiteral("cancelButton")));
    if (isSecondSaved)
    {
        QTRY_VERIFY(!window || !window->isVisible());
        QCOMPARE(PanelFixture::getPageCount(documentFile), 2);
        QCOMPARE(PanelFixture::getPageCount(ownFile), 3);
        return;
    }
    QTRY_VERIFY(!documentGui);
    QCOMPARE(PanelFixture::getPageCount(documentFile), 2);
    QVERIFY(window && window->isVisible());
    QVERIFY(tab && documentTab && gui);
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
    QVERIFY(!QFile::exists(ownFile));
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(window));
}

void AppToolScanPanelTest::savedPagesChangedAgain()
{
    // The pages in the file are saved only as long as nothing changes them
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui && PanelFixture::scan(gui->getWorkspace()));
    fixture.answerSaveBy(fixture.path(QStringLiteral("saved.pdf")));
    QVERIFY(tab->isTabUnsaved());

    // The save without a leave: its end closes the tool - here the close is prevented by a page turned at its end
    QVERIFY(!gui->applyCloseQuestionAction());
    pdf::PDFAppScanSave* save = gui->findChild<pdf::PDFAppScanSave*>();
    QVERIFY(save && gui->askIncompleteClose() == save->getDialog());
    bool wasSaved = false;
    connect(gui, &pdf::PDFDocumentToolGUI::ownTabStateChanged, save, [&]()
    {
        if (!wasSaved && !gui->hasUnsavedWork())
        {
            wasSaved = true;
            std::vector<pdf::PDFAppScanPageItem> pages = gui->getWorkspace()->getPages();
            pages.front().turn = pdf::PageRotation::Rotate90;
            gui->getWorkspace()->commitPages(pages, QStringLiteral("Turn"));
        }
    });
    QTRY_VERIFY(wasSaved);
    QTRY_VERIFY(Dialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")));
    QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("cancelButton")));
    QVERIFY(tab);
    QVERIFY(gui->hasUnsavedWork());
    gui->getWorkspace()->undo();
    QVERIFY(!gui->hasUnsavedWork());
    QVERIFY(!gui->getCloseQuestion().isValid());
}

void AppToolScanPanelTest::proposedFileName()
{
    PanelFixture fixture;
    const QDir folder(fixture.folderPath());
    QCOMPARE(pdf::PDFAppScanSave::getProposedFilePath(folder.path()), folder.filePath(QStringLiteral("Scan.pdf")));
    pdftest::AppDocumentSamples::simple(folder.path(), QStringLiteral("Scan.pdf"), 1);
    QCOMPARE(pdf::PDFAppScanSave::getProposedFilePath(folder.path()), folder.filePath(QStringLiteral("Scan 2.pdf")));
    pdftest::AppDocumentSamples::simple(folder.path(), QStringLiteral("Scan 2.pdf"), 1);
    QCOMPARE(pdf::PDFAppScanSave::getProposedFilePath(folder.path()), folder.filePath(QStringLiteral("Scan 3.pdf")));
}

// ------------------------------------------------------------------ the result

void AppToolScanPanelTest::resultInDocumentTab()
{
    // QS.11, QS.12, the frame -done: in the tab of a document the new PDF opens in a new tab, after it Recognize Text,
    // Prepare Scanned Pages and Compress
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui && PanelFixture::scan(gui->getWorkspace()));
    pdf::PDFDocumentToolShell* shell = PanelFixture::getShell(tab.data());
    shell->confirm();
    QVERIFY(PanelFixture::waitForState(shell, ShellState::Deciding));
    pdf::PDFAppToolResultDialog* dialog = shell->getResultDialog();
    QCOMPARE(dialog->getSelectedChoice(), pdf::PDFAppToolResultDialog::Choice::NewTab);
    QVERIFY(!gui->getScanButton()->isEnabled());
    QVERIFY(!gui->getPanel()->getResolutionBox()->isEnabled());
    QStringList texts;
    for (const QAbstractButton* button : dialog->findChildren<QAbstractButton*>())
    {
        texts << button->text();
    }
    QVERIFY2(texts.contains(QStringLiteral("Open in a new tab")), qPrintable(texts.join(QLatin1Char('|'))));
    dialog->confirm();
    QTRY_VERIFY(!PanelFixture::getShell(tab.data()));
    pdf::PDFAppDocumentTab* newTab = qobject_cast<pdf::PDFAppDocumentTab*>(fixture.window->getCurrentTab());
    QVERIFY(newTab && newTab != tab);
    QTRY_VERIFY(newTab->getDocument()->isReady());
    QCOMPARE(newTab->getDocument()->getPageCount(), pdf::PDFInteger(3));
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(2));
}

void AppToolScanPanelTest::discardedResultKeepsPages()
{
    // Plan 7: Discard result keeps the pages in the tool; in the tab of a document the tool asks its question then
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui && PanelFixture::scan(gui->getWorkspace()));
    pdf::PDFDocumentToolShell* shell = PanelFixture::getShell(tab);
    shell->confirm();
    QVERIFY(PanelFixture::waitForState(shell, ShellState::Deciding));
    shell->getResultDialog()->reject();
    PanelFixture::settle();
    if (Dialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")))
    {
        QVERIFY(Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("cancelButton")));
    }
    QVERIFY(tab);
    QTRY_COMPARE(shell->getState(), ShellState::Editing);
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
    QVERIFY(gui->getWorkspace()->isEditable());
    QVERIFY(gui->isConfirmEnabled());
    QVERIFY(gui->getScanButton()->isEnabled());

    QPointer<pdf::PDFAppDocumentTab> documentTab;
    fixture.scanner->setFeederSheetCount(2);
    pdf::PDFAppScanToolGUI* documentGui = fixture.openInDocument(&documentTab);
    QVERIFY(documentGui && PanelFixture::scan(documentGui->getWorkspace()));
    documentGui->setAddedToDocument(true);
    shell = PanelFixture::getShell(documentTab.data());
    shell->confirm();
    QVERIFY(PanelFixture::waitForState(shell, ShellState::Deciding));
    shell->getResultDialog()->reject();
    PanelFixture::settle();
    QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
    QCOMPARE(PanelFixture::getShell(documentTab.data()), shell);
    QCOMPARE(documentGui->getWorkspace()->getPages().size(), size_t(2));
    QVERIFY(documentGui->isConfirmEnabled());
    QCOMPARE(documentTab->getDocument()->getPageCount(), pdf::PDFInteger(2));
}

void AppToolScanPanelTest::failedResultKeepsPages()
{
    // The files of the pages are emptied by another program: Create PDF says it, the tool stays
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui && PanelFixture::scan(gui->getWorkspace()));
    QDir folder(fixture.context->getToolTemporaryFolder());
    const QStringList names = folder.entryList(QDir::Files);
    QVERIFY(names.size() >= 3);
    for (const QString& name : names)
    {
        QFile file(folder.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    }
    pdf::PDFDocumentToolShell* shell = PanelFixture::getShell(tab);
    shell->confirm();
    QVERIFY(PanelFixture::waitForState(shell, ShellState::Editing));
    QVERIFY(!shell->getResultDialog());
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));

    // Save as PDF… of the same pages ends with the reason too
    fixture.answerSaveBy(fixture.path(QStringLiteral("saved.pdf")));
    QVERIFY(!gui->applyCloseQuestionAction());
    QTRY_VERIFY(gui->askIncompleteClose() && gui->askIncompleteClose()->findChild<QPushButton*>(QStringLiteral("scanSaveAnotherFile"))->isVisible());
    QVERIFY(Dialogs::reject(QStringLiteral("scanSaveDialog")));
    QVERIFY(!QFile::exists(fixture.path(QStringLiteral("saved.pdf"))));
    QVERIFY(gui->hasUnsavedWork());
}

void AppToolScanPanelTest::wholeWalk()
{
    // The whole tool as the user walks through it: open - search - preview with a frame - scan - a jam - Try Again -
    // another order - Add 4 Pages - the result in the document
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->holdSearch();
    PanelFixture fixture(scanner);
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folderPath(), QStringLiteral("report.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppScanToolGUI* gui = PanelFixture::getGUI(fixture.openTool(tab, PanelFixture::toolId()));
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    const pdf::PDFAppScanToolbar* toolbar = gui->getScanToolbar();
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("Looking for scanners…"));
    gui->getPanel()->getAddRadio()->click();
    scanner->releaseSearch();
    QTRY_VERIFY(gui->getScanButton()->isEnabled());

    // The glass: the preview, a frame of 60 x 80 mm, one page of it
    toolbar->getSourceMenu()->findRow(int(Source::Flatbed))->click();
    toolbar->getResolutionMenu()->findRow(75)->click();
    toolbar->getPreviewButton()->click();
    QTRY_VERIFY(workspace->isPreviewShown() && !workspace->isScanning());
    workspace->setCustomArea(QRectF(10.0, 10.0, 60.0, 80.0));
    gui->getScanButton()->click();
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(scanner->getRequests().back().settings.area, QRectF(10.0, 10.0, 60.0, 80.0));
    QVERIFY(!workspace->isPreviewShown());

    // The feeder: a jam on the second sheet, the first one is kept; Try Again goes on
    toolbar->getSourceMenu()->findRow(int(Source::Feeder))->click();
    QCOMPARE(workspace->getSettings().source, Source::Feeder);
    toolbar->getPaperMenu()->findRow(int(Paper::A5))->click();
    scanner->setError(2, Kind::PaperJam);
    gui->getScanButton()->click();
    QTRY_COMPARE(workspace->getScanError().kind, Kind::PaperJam);
    QCOMPARE(workspace->getPages().size(), size_t(2));
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("The paper is jammed"));
    scanner->setError(0, Kind::None);
    scanner->setFeederSheetCount(2);
    QVERIFY(workspace->startScan());
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(workspace->getPages().size(), size_t(4));
    QCOMPARE(PanelFixture::getState(gui), QStringLiteral("Scanner ready"));

    // The page of the glass goes to the end
    std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
    std::rotate(pages.begin(), pages.begin() + 1, pages.end());
    QVERIFY(workspace->commitPages(pages, QStringLiteral("Move Page")));
    QCOMPARE(gui->getToolbar()->getConfirmText(), QStringLiteral("Add 4 Pages"));
    gui->getToolbar()->getConfirmButton()->click();
    pdf::PDFDocumentToolShell* shell = PanelFixture::getShell(tab);
    QVERIFY(PanelFixture::waitForState(shell, ShellState::Deciding));
    shell->getResultDialog()->confirm();
    QTRY_VERIFY(!PanelFixture::getShell(tab));
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(6));
    const auto getWidth = [tab](size_t index) { return tab->getDocument()->getDocument()->getCatalog()->getPage(index)->getMediaBox().width() / 72.0 * 25.4; };
    QVERIFY(qAbs(getWidth(2) - 148.0) < 0.5);
    QVERIFY(qAbs(getWidth(5) - 60.0) < 0.5);
    QCOMPARE(scanner->getViolations(), QStringList());
}

void AppToolScanPanelTest::keys()
{
    // F5 scans from every place of the tool; the dialog Keyboard shortcuts says why it cannot
    using K = pdftest::ToolKeysTester;
    PanelFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    const pdf::PDFDocumentToolShell* shell = PanelFixture::getShell(tab);
    const QString group = pdf::PDFAppToolKeyGroup::createToolGroup().title;
    QVERIFY2(K::getRows(shell->getKeyGroups(), group).contains(QStringLiteral("Scan | F5")), qPrintable(K::getRows(shell->getKeyGroups(), group).join(QLatin1Char('\n'))));
    QVERIFY(K::focus(gui->getPanel()->getQualityBox()));
    fixture.scanner->holdPages();
    K::press(gui->getPanel()->getQualityBox(), QKeySequence(Qt::Key_F5));
    QVERIFY(gui->getWorkspace()->isScanning());
    bool isListed = false;
    for (const QString& row : K::getRows(shell->getKeyGroups(), group))
    {
        isListed = isListed || (row.startsWith(QStringLiteral("Scan | F5 | ")) && row.size() > 13);
    }
    QVERIFY(isListed);
    fixture.scanner->releasePages();
    QTRY_VERIFY(!gui->getWorkspace()->isScanning());
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
}

void AppToolScanPanelTest::languageChange()
{
    // The toolbar and the panel are made again: the settings stay, the key and the signals are there once
    PanelFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
    QVERIFY(gui);
    gui->getPanel()->getAddRadio()->click();
    QPointer<pdf::PDFAppScanToolbar> toolbar = gui->getScanToolbar();
    QPointer<pdf::PDFAppScanPanel> panel = gui->getPanel();
    QEvent event(QEvent::LanguageChange);
    QCoreApplication::sendEvent(fixture.window, &event);
    PanelFixture::settle();
    QVERIFY(!toolbar && !panel);
    QVERIFY(gui->getScanToolbar() && gui->getPanel());
    QVERIFY(gui->getPanel()->getAddRadio()->isChecked());
    QCOMPARE(PanelFixture::getCheckedRows(gui->getScanToolbar()->getPaperMenu()), QStringList("A5"));
    QCOMPARE(tab->findChildren<QAction*>(QStringLiteral("scanStartAction")).size(), qsizetype(1));
    gui->getScanButton()->click();
    QTRY_VERIFY(!gui->getWorkspace()->isScanning());
    QCOMPARE(fixture.scanner->getScanCount(), 1);
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(3));
}

void AppToolScanPanelTest::themes()
{
    // Both themes, both directions, a small window: no leak color, nothing wider than the window
    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
        {
            // The start of the application applies the theme of its settings
            PanelFixture fixture;
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            QApplication::setLayoutDirection(direction);
            QCOMPARE(pdf::PDFThemeManager::getInstance()->getTheme().getScheme(), scheme);
            QPointer<pdf::PDFAppDocumentTab> tab;
            pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(&tab);
            QVERIFY(gui);
            Settings settings = gui->getWorkspace()->getSettings();
            settings.source = Source::Flatbed;
            settings.resolution = 1200;
            gui->getWorkspace()->setSettings(settings);
            fixture.scanner->holdPages();
            QVERIFY(gui->getWorkspace()->startScan());
            PanelFixture::settle();
            QCOMPARE(PanelFixture::countLeakPixels(PanelFixture::render(gui->getPanel(), 1.0)), 0);
            QCOMPARE(PanelFixture::countLeakPixels(PanelFixture::render(gui->getToolbar(), 1.0)), 0);
            for (const pdf::PDFAppScanMenu* menu : { gui->getScanToolbar()->getScannerMenu(), gui->getScanToolbar()->getModeMenu(), gui->getScanToolbar()->getResolutionMenu(), gui->getScanToolbar()->getPaperMenu() })
            {
                QCOMPARE(PanelFixture::countLeakPixels(PanelFixture::render(const_cast<pdf::PDFAppScanMenu*>(menu), 1.0)), 0);
            }
            fixture.window->resize(900, 600);
            PanelFixture::settle();
            QCOMPARE(fixture.window->width(), 900);
            fixture.scanner->releasePages();
            QTRY_VERIFY(!gui->getWorkspace()->isScanning());
        }
    }
}

void AppToolScanPanelTest::screenshots()
{
    // Pictures for the eyes (PDF4QT_APP_SCREENSHOTS=<folder>), each state in both themes
    if (qEnvironmentVariableIsEmpty("PDF4QT_APP_SCREENSHOTS"))
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }
    for (const QString& theme : { QStringLiteral("light"), QStringLiteral("dark") })
    {
        const QString prefix = QStringLiteral("s6-%1-").arg(theme);
        std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
        scanner->holdSearch();
        PanelFixture fixture(scanner);
        pdf::PDFThemeManager::getInstance()->setScheme(theme == QStringLiteral("dark") ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
        QPointer<pdf::PDFAppDocumentTab> tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folderPath(), QStringLiteral("Project_Report.pdf"), 2));
        pdf::PDFAppScanToolGUI* gui = PanelFixture::getGUI(fixture.openTool(tab, PanelFixture::toolId()));
        QVERIFY(gui);
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("searching"));
        scanner->releaseSearch();
        QVERIFY(PanelFixture::prepare(gui));
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("ready"));

        const pdf::PDFAppScanToolbar* toolbar = gui->getScanToolbar();
        const std::pair<const char*, pdf::PDFAppScanMenu*> menus[] = { { "menu-scanner", toolbar->getScannerMenu() }, { "menu-source", toolbar->getSourceMenu() }, { "menu-mode", toolbar->getModeMenu() } };
        for (const auto& [name, menu] : menus)
        {
            QVERIFY(gui->getToolbar()->openPanel(menu->getButton()));
            PanelFixture::settle();
            pdftest::AppToolShellFixture::render(menu, 2.0).save(qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS") + QLatin1Char('/') + prefix + QString::fromLatin1(name) + QStringLiteral(".png"));
            menu->close();
        }
        Settings settings = gui->getWorkspace()->getSettings();
        settings.source = Source::Flatbed;
        settings.resolution = 1200;
        settings.paper = Paper::A4;
        gui->getWorkspace()->setSettings(settings);
        for (const auto& [name, menu] : { std::pair{ "menu-resolution", toolbar->getResolutionMenu() }, std::pair{ "menu-paper", toolbar->getPaperMenu() } })
        {
            QVERIFY(gui->getToolbar()->openPanel(menu->getButton()));
            PanelFixture::settle();
            pdftest::AppToolShellFixture::render(menu, 2.0).save(qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS") + QLatin1Char('/') + prefix + QString::fromLatin1(name) + QStringLiteral(".png"));
            menu->close();
        }
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("1200-dpi"));
        settings.source = Source::FeederBothSides;
        settings.resolution = 75;
        settings.sheetCount = 10;
        settings.paper = Paper::A5;
        gui->getWorkspace()->setSettings(settings);
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("feeder-both-sides"));
        scanner->holdPages();
        scanner->letPages(1);
        QVERIFY(gui->getWorkspace()->startScan());
        QTRY_COMPARE(gui->getWorkspace()->getPages().size(), size_t(1));
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("scanning"));

        // The scanner is silent only after a while: its callout is shown by hand
        pdf::PDFScanSnapshot silent = gui->getWorkspace()->getScanSnapshot();
        silent.isResponding = false;
        pdf::PDFAppToolCallout* callout = gui->getPanel()->findChild<pdf::PDFAppToolCallout*>(QStringLiteral("scanNoAnswer"));
        callout->setTexts(Texts::getNoAnswerTitle(), Texts::getNoAnswerText(Phase::Scanning, silent));
        callout->show();
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        fixture.screenshot(prefix + QStringLiteral("not-responding"));
        scanner->setError(3, Kind::PaperJam);
        scanner->releasePages();
        QTRY_VERIFY(!gui->getWorkspace()->isScanning());
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("error"));
        scanner->setError(0, Kind::None);
        gui->getWorkspace()->clearScanError();
        gui->setAddedToDocument(true);
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("scanned-add"));

        PanelFixture::getShell(tab.data())->cancel();
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("leave"));
        const auto saveDialog = [&](const char* name)
        {
            if (QDialog* dialog = Dialogs::findOpenDialog())
            {
                pdftest::AppToolShellFixture::render(dialog, 2.0).save(qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS") + QLatin1Char('/') + prefix + QString::fromLatin1(name) + QStringLiteral(".png"));
            }
        };
        saveDialog("leave-dialog");
        fixture.answerSaveBy(fixture.path(QStringLiteral("missing/saved.pdf")));
        QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseAction")));
        QTRY_VERIFY(gui->askIncompleteClose() && gui->askIncompleteClose()->findChild<QPushButton*>(QStringLiteral("scanSaveAnotherFile"))->isVisible());
        PanelFixture::settle();
        saveDialog("save-failed-dialog");
        QVERIFY(Dialogs::reject(QStringLiteral("scanSaveDialog")));

        pdf::PDFDocumentToolShell* shell = PanelFixture::getShell(tab.data());
        shell->confirm();
        QVERIFY(PanelFixture::waitForState(shell, ShellState::Deciding));
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("done-add"));
        saveDialog("done-add-dialog");
        shell->getResultDialog()->reject();
        PanelFixture::settle();
        QVERIFY(Dialogs::answer(QStringLiteral("toolCloseQuestion"), QStringLiteral("toolCloseKeep")));
        tab->getDocument()->setLocked(true);
        gui->setAddedToDocument(false);
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("locked"));

        QPointer<pdf::PDFAppToolTab> ownTab;
        scanner->setFeederSheetCount(3);
        pdf::PDFAppScanToolGUI* ownGui = fixture.openOwnTab(&ownTab);
        QVERIFY(ownGui && PanelFixture::scan(ownGui->getWorkspace()));
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("own-tab"));
        shell = PanelFixture::getShell(ownTab);
        shell->confirm();
        QVERIFY(PanelFixture::waitForState(shell, ShellState::Deciding));
        PanelFixture::settle();
        fixture.screenshot(prefix + QStringLiteral("own-tab-done"));
        saveDialog("own-tab-done-dialog");
        shell->getResultDialog()->reject();
        PanelFixture::settle();
        if (Dialogs::findOpenDialog(QStringLiteral("toolTabCloseDialog")))
        {
            Dialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("cancelButton"));
        }

        // The preview of the glass with its frame
        Settings previewSettings = ownGui->getWorkspace()->getSettings();
        previewSettings.source = Source::Flatbed;
        ownGui->getWorkspace()->setSettings(previewSettings);
        QVERIFY(ownGui->getWorkspace()->startPreview());
        QTRY_VERIFY(ownGui->getWorkspace()->isPreviewShown() && !ownGui->getWorkspace()->isScanning());
        ownGui->getWorkspace()->setCustomArea(QRectF(20.0, 20.0, 100.0, 150.0));
        QTest::qWait(100);
        fixture.screenshot(prefix + QStringLiteral("preview"));
    }

    // Without a scanner and without the library of the system
    for (const QString& theme : { QStringLiteral("light"), QStringLiteral("dark") })
    {
        for (const bool isLibraryMissing : { false, true })
        {
            std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createEmpty();
            if (isLibraryMissing)
            {
                scanner->setAvailability(pdf::PDFScannerError(Kind::LibraryMissing));
            }
            PanelFixture fixture(scanner);
            pdf::PDFThemeManager::getInstance()->setScheme(theme == QStringLiteral("dark") ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
            pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folderPath(), QStringLiteral("Project_Report.pdf"), 2));
            pdf::PDFAppScanToolGUI* gui = PanelFixture::getGUI(fixture.openTool(tab, PanelFixture::toolId()));
            QVERIFY(gui);
            QTRY_VERIFY(!gui->getWorkspace()->isSearching());
            PanelFixture::settle();
            fixture.screenshot(QStringLiteral("s6-%1-%2").arg(theme, isLibraryMissing ? QStringLiteral("no-library") : QStringLiteral("no-device")));
        }
    }
}

void AppToolScanPanelTest::screenshotsOfStates()
{
    // Pictures for the eyes, the second part: Scan More, the selected page, blank pages, a page too large, small windows
    if (qEnvironmentVariableIsEmpty("PDF4QT_APP_SCREENSHOTS"))
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }
    for (const QString& theme : { QStringLiteral("light"), QStringLiteral("dark") })
    {
        const QString prefix = QStringLiteral("states-%1-").arg(theme);
        std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
        pdf::PDFScannerCapabilities capabilities = TestScannerBackend::createOfficeCapabilities();
        for (pdf::PDFScanSourceCapabilities& source : capabilities.sources)
        {
            source.resolutions = { 75, 300, 600, 1200 };
            source.maximumSize = QSizeF(215.9, 355.6);
        }
        scanner->setCapabilities(QString::fromLatin1(TestScannerBackend::OFFICE_ID), capabilities);
        PanelFixture fixture(scanner);
        pdf::PDFThemeManager::getInstance()->setScheme(theme == QStringLiteral("dark") ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
        QPointer<pdf::PDFAppDocumentTab> tab;
        pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(pdftest::AppDocumentSamples::simple(fixture.folderPath(), QStringLiteral("Project_Report.pdf"), 2), &tab);
        QVERIFY(gui);
        pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
        const auto picture = [&](const char* name)
        {
            PanelFixture::settle();
            QTRY_VERIFY(!gui->getCanvas()->getStage()->getLoader()->isLoading());
            fixture.screenshot(prefix + QString::fromLatin1(name));
        };
        Settings settings = workspace->getSettings();
        settings.paper = Paper::Legal;
        settings.resolution = 1200;
        workspace->setSettings(settings);
        picture("too-large");
        settings.resolution = 75;
        settings.paper = Paper::A5;
        workspace->setSettings(settings);
        scanner->setBlankPages({ 2, 5 });
        QVERIFY(PanelFixture::scan(workspace));
        std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
        pages[2].turn = pdf::PageRotation::Rotate270;
        QVERIFY(workspace->commitPages(pages, QStringLiteral("Turn")));
        workspace->setSelection(pages[2].id, { pages[2].id });
        picture("selected-page");
        scanner->setFeederSheetCount(5);
        scanner->holdPages();
        QVERIFY(workspace->startScan());
        QVERIFY(scanner->waitForGate());
        QTRY_COMPARE(workspace->getScanSnapshot().state, pdf::PDFScanSnapshot::State::Scanning);
        picture("scan-more");
        scanner->releasePages();
        QTRY_VERIFY(!workspace->isScanning());
        for (const QSize& size : { QSize(960, 540), QSize(720, 480) })
        {
            const QByteArray name = QStringLiteral("%1").arg(size.width()).toLatin1();
            fixture.window->resize(size);
            picture((name + "-page").constData());
            for (const Kind kind : { Kind::PaperJam, Kind::NeedsOwnProgram })
            {
                scanner->setError(1, kind);
                scanner->setFeederSheetCount(2);
                QVERIFY(PanelFixture::scan(workspace));
                picture((name + (kind == Kind::PaperJam ? "-jam" : "-own-program")).constData());
                scanner->setError(0, Kind::None);
                workspace->clearScanError();
            }
        }
    }
}

QTEST_MAIN(AppToolScanPanelTest)

#include "tst_apptoolscanpaneltest.moc"
