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

// The canvas of Scan to PDF (package S5): what is shown in which state (values, without a scanner), the canvas over a
// workspace with the fake scanner (the states, the message of an error, the page, its commands, the picture from the
// worker), the preview with the frame of the area, the changes of the language and of the theme, the end of the canvas
// in the middle of its work, and the pictures of every state in the window of the application.

#include "apptoolowntabfixture.h"
#include "ocraccessibilityclient.h"
#include "testscannerbackend.h"

#include "pdfappcontext.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappscancanvas.h"
#include "pdfappscanedits.h"
#include "pdfappscanstage.h"
#include "pdfappscanstates.h"
#include "pdfappscanworkspace.h"
#include "pdfapptoolgui_scan.h"
#include "pdfapptooltab.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolshell.h"
#include "pdfscannerservice.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QAccessible>
#include <QApplication>
#include <QDir>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QToolButton>
#include <QTranslator>
#include <QtTest>

#include <algorithm>
#include <array>
#include <memory>

using Phase = pdf::PDFAppScanWorkspace::Phase;
using Kind = pdf::PDFScannerError::Kind;
using View = pdf::PDFAppScanView;
using Action = pdf::PDFAppScanAction;
using Facts = pdf::PDFAppScanCanvasFacts;
using Frame = pdf::PDFAppScanAreaFrame;
using Command = pdf::PDFAppScanEdits::Command;
using pdftest::AppDocumentFixture;
using pdftest::AppToolShellFixture;

Q_DECLARE_METATYPE(Facts)

class AppToolScanCanvasTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    void viewOfFacts_data();
    void viewOfFacts();
    void readyContent();
    void unavailableContent();
    void scanningContent();
    void messageOfError();
    void messageOfOtherTab();

    void searchAndScan();
    void errorKeepsPagesAndTriesAgain();
    void tryAgainRepeatsPreview();
    void tryAgainRepeatsReplacement_data();
    void tryAgainRepeatsReplacement();
    void unpluggedScannerKeepsPage();
    void otherScannerIsChosen();
    void usedInAnotherTab();
    void libraryInstalledMeanwhile();
    void errorsOfScannedPage();
    void keyboardBelowMessage();
    void narrowBar_data();
    void narrowBar();

    void pageIsTurned();
    void commandsOfPage();
    void newestPictureWins();
    void placeholderKeepsPlace();
    void unreadablePage();
    void fitAndActualSize();

    void frameHandles_data();
    void frameHandles();
    void frameKeys();
    void frameDragEndsWithoutChange_data();
    void frameDragEndsWithoutChange();
    void frameDrawnAnew();
    void previewChoosesArea();
    void previewOnlyOfGlass();

    void languageChange();
    void accessibility();
    void newStateIsAnnounced();
    void deletedByItsSignals();
    void closedDuringDragAndDecoding();
    void screenshots();
};

/// A canvas alone over a workspace with the fake scanner, in the size of the frames of the design
class CanvasFixture : public pdftest::AppToolOwnTabFixture
{
public:
    explicit CanvasFixture(std::shared_ptr<TestScannerBackend> backend = TestScannerBackend::createStandard()) :
        scanner(std::move(backend))
    {
        context->setScannerBackend(scanner);
        workspace = new pdf::PDFAppScanWorkspace(context.get(), nullptr);
        edits = new pdf::PDFAppScanEdits(workspace, workspace);
        host = std::make_unique<QWidget>();
        host->resize(814, 843);
        canvas = new pdf::PDFAppScanCanvas(workspace, edits, host.get());
        canvas->resize(host->size());
        host->show();
    }

    ~CanvasFixture()
    {
        pdf::PDFDeferredDeletion::SynchronousDeletionScope scope;
        host.reset();
        delete workspace.data();
    }

    /// The first scanner is ready: the source, 75 dpi, A5 (437 x 620 pixels a page)
    bool start(pdf::PDFScanSource source = pdf::PDFScanSource::Feeder)
    {
        workspace->start(pdf::PDFAppScanSettings());
        if (!waitFor([this]() { return workspace->getPhase() == Phase::Ready; }))
        {
            return false;
        }
        pdf::PDFAppScanSettings settings = workspace->getSettings();
        settings.source = source;
        settings.resolution = 75;
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace->setSettings(settings);
        return workspace->getSettings() == settings;
    }

    bool waitForScan() const { return waitFor([this]() { return !workspace->isScanning(); }); }
    bool scan() { return workspace->startScan() && waitForScan(); }
    bool preview() { return workspace->startPreview() && waitForScan() && canvas->getView() == View::Preview; }
    bool waitForPicture() const
    {
        return waitFor([this]() { return !canvas->getStage()->getLoader()->isLoading() && !canvas->getStage()->getLoader()->getPicture().isNull(); });
    }

    QString title() const { return canvas->getStateView()->getContent().title; }
    QString text() const { return canvas->getStateView()->getContent().text; }
    const pdf::PDFAppScanMessageContent& message() const { return canvas->getMessageView()->getContent(); }
    QPushButton* stateButton() const { return canvas->getStateView()->getActionButton(); }

    /// A drag of the frame from the point of the glass to another one [mm]; the button stays pressed
    void drag(const QPointF& from, const QPointF& to) const
    {
        QTest::mousePress(canvas->getAreaFrame(), Qt::LeftButton, Qt::NoModifier, position(from));
        move(to);
    }

    void move(const QPointF& to, Qt::MouseButtons buttons = Qt::LeftButton) const
    {
        const QPoint point = position(to);
        QMouseEvent event(QEvent::MouseMove, QPointF(point), QPointF(canvas->getAreaFrame()->mapToGlobal(point)), Qt::NoButton, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas->getAreaFrame(), &event);
    }

    void release(const QPointF& at) const { QTest::mouseRelease(canvas->getAreaFrame(), Qt::LeftButton, Qt::NoModifier, position(at)); }

    QPoint position(const QPointF& glass) const
    {
        return (canvas->getStage()->getPageRect().topLeft() + glass * canvas->getStage()->getScale()).toPoint();
    }

    std::shared_ptr<TestScannerBackend> scanner;
    QPointer<pdf::PDFAppScanWorkspace> workspace;
    QPointer<pdf::PDFAppScanEdits> edits;
    std::unique_ptr<QWidget> host;
    QPointer<pdf::PDFAppScanCanvas> canvas;
};

/// Marks the texts of the application
class CanvasTranslator : public QTranslator
{
public:
    bool isEmpty() const override { return false; }
    QString translate(const char*, const char* sourceText, const char*, int) const override { return QStringLiteral("[T] ") + QString::fromUtf8(sourceText); }
};

class CanvasTestHelper
{
public:
    CanvasTestHelper() = delete;

    static Facts facts(Phase phase, int pageCount = 0)
    {
        Facts facts;
        facts.phase = phase;
        facts.pageCount = pageCount;
        facts.unavailability = Kind::None;
        facts.scannerError = phase == Phase::ScannerFailed ? Kind::Failed : Kind::None;
        facts.canScan = phase == Phase::Ready;
        facts.canRefreshDevices = phase != Phase::Searching && phase != Phase::Scanning && phase != Phase::Previewing && phase != Phase::Stopping;
        facts.scannedPageNumber = phase == Phase::Scanning || phase == Phase::Stopping ? pageCount + 1 : 0;
        facts.resolution = 300;
        return facts;
    }

    /// The areas are equal up to the rounding of the pointer to whole pixels
    static bool isNear(const QRectF& area, const QRectF& expected, double tolerance)
    {
        return qAbs(area.left() - expected.left()) <= tolerance && qAbs(area.top() - expected.top()) <= tolerance &&
               qAbs(area.right() - expected.right()) <= tolerance && qAbs(area.bottom() - expected.bottom()) <= tolerance;
    }
};

using H = CanvasTestHelper;

void AppToolScanCanvasTest::initTestCase()
{
    QVERIFY2(pdf::PDFScannerBackendFactory::isRealBackendRefused(), "testscannerguard.cpp is not a part of this test");
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

void AppToolScanCanvasTest::cleanup()
{
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    QTRY_VERIFY(!QApplication::activeModalWidget());
}

// ------------------------------------------------------------------ the decisions

void AppToolScanCanvasTest::viewOfFacts_data()
{
    QTest::addColumn<Facts>("facts");
    QTest::addColumn<int>("view");

    const auto add = [](const char* name, const Facts& facts, View view) { QTest::newRow(name) << facts << int(view); };
    add("unavailable", H::facts(Phase::Unavailable), View::Unavailable);
    add("searching", H::facts(Phase::Searching), View::Searching);
    add("no-scanner", H::facts(Phase::NoScanner), View::NoScanner);
    add("connecting", H::facts(Phase::Connecting), View::Connecting);
    add("failed", H::facts(Phase::ScannerFailed), View::ScannerFailed);
    add("ready", H::facts(Phase::Ready), View::Ready);
    add("page", H::facts(Phase::Ready, 3), View::Page);

    // The pages can be edited without a scanner
    add("page-while-searching", H::facts(Phase::Searching, 1), View::Page);
    add("page-without-scanner", H::facts(Phase::NoScanner, 1), View::Page);
    add("page-with-failed-scanner", H::facts(Phase::ScannerFailed, 1), View::Page);

    // The work of the scanner is before the pages and the preview
    Facts facts = H::facts(Phase::Scanning, 3);
    facts.isPreviewShown = true;
    add("scanning", facts, View::Scanning);
    facts.phase = Phase::Previewing;
    add("previewing", facts, View::Previewing);
    facts.phase = Phase::Stopping;
    add("stopping", facts, View::Stopping);
    facts.phase = Phase::Ready;
    add("preview-over-page", facts, View::Preview);
}

void AppToolScanCanvasTest::viewOfFacts()
{
    QFETCH(Facts, facts);
    QFETCH(int, view);
    QCOMPARE(int(facts.getView()), view);

    // A view without a page always says what it is
    const bool isPicture = View(view) == View::Page || View(view) == View::Preview;
    QCOMPARE(facts.getStateContent().title.isEmpty(), isPicture);
}

void AppToolScanCanvasTest::readyContent()
{
    // convert-scan: what will be scanned, by the source
    Facts facts = H::facts(Phase::Ready);
    facts.source = pdf::PDFScanSource::Feeder;
    pdf::PDFAppScanStateContent content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("Put the paper in the scanner"));
    QCOMPARE(content.text, QStringLiteral("Every sheet in the feeder will be scanned in color at 300 dpi."));
    QCOMPARE(content.hint, QStringLiteral("The feeder stops by itself when it runs out of paper."));
    QCOMPARE(content.action, Action::Scan);
    QVERIFY(content.isActionEnabled);

    facts.sheetCount = 2;
    facts.mode = pdf::PDFScanMode::BlackAndWhite;
    QCOMPARE(facts.getStateContent().text, QStringLiteral("Up to 2 sheets from the feeder will be scanned in black and white at 300 dpi."));
    facts.sheetCount = 1;
    QCOMPARE(facts.getStateContent().text, QStringLiteral("One sheet from the feeder will be scanned in black and white at 300 dpi."));
    facts.sheetCount = 0;
    facts.source = pdf::PDFScanSource::FeederBothSides;
    facts.mode = pdf::PDFScanMode::Grayscale;
    QCOMPARE(facts.getStateContent().text, QStringLiteral("Both sides of every sheet in the feeder will be scanned in grayscale at 300 dpi."));
    QCOMPARE(facts.getStateContent().hint, QStringLiteral("The feeder stops by itself when it runs out of paper. Empty back sides are marked, not removed."));

    // The feeder may have fewer sheets, than the number asks for
    facts.sheetCount = 10;
    QCOMPARE(facts.getStateContent().text, QStringLiteral("Up to 10 sheets will be scanned from both sides, 20 pages in grayscale at 300 dpi."));

    // A page, which would be too large, is refused before the scan: the reason stands below the disabled button
    facts.canScan = false;
    facts.scanRefusal = QStringLiteral("Too large for 1200 dpi. Choose 600 dpi or a smaller paper.");
    QVERIFY(!facts.getStateContent().isActionEnabled);
    QCOMPARE(facts.getStateContent().hint, facts.scanRefusal);
    facts.scanRefusal.clear();
    facts.canScan = true;

    // The glass has no feeder; the preview is mentioned only where there is one
    facts.source = pdf::PDFScanSource::Flatbed;
    content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("Put the page on the glass"));
    QVERIFY(content.hint.isEmpty());
    facts.hasPreview = true;
    QVERIFY(facts.getStateContent().hint.contains(QStringLiteral("Preview")));

    // Another tab scans
    facts.isUsedElsewhere = true;
    facts.canScan = false;
    content = facts.getStateContent();
    QVERIFY(!content.isActionEnabled);
    QCOMPARE(content.hint, QStringLiteral("The scanner is used in another tab."));
}

void AppToolScanCanvasTest::unavailableContent()
{
    // convert-scan-no-library: the packages by the distribution; the library may be installed while the application runs
    Facts facts = H::facts(Phase::Unavailable);
    facts.unavailability = Kind::LibraryMissing;
    pdf::PDFAppScanStateContent content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("Scanning needs the SANE library"));
    QCOMPARE(content.advices.size(), size_t(3));
    QCOMPARE(content.advices[0].text, QStringLiteral("Package libsane1"));
    QCOMPARE(content.advices[1].text, QStringLiteral("Package sane-backends"));
    QCOMPARE(content.advices[2].text, QStringLiteral("Package sane"));
    QCOMPARE(content.action, Action::ReloadDevices);
    QCOMPARE(content.actionText, QStringLiteral("Try Again"));
    QVERIFY(content.isActionEnabled);
    facts.isLibraryAskedAgain = true;
    QVERIFY(facts.getStateContent().text.startsWith(QStringLiteral("The library is still missing. ")));

    // convert-scan-unavailable
    facts.unavailability = Kind::NotAvailable;
    content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("Scanning is not available on this system"));
    QCOMPARE(content.advices.size(), size_t(2));
    QCOMPARE(content.action, Action::None);

    // convert-scan-no-device; a search, which has failed, says why instead of the general advice
    facts = H::facts(Phase::NoScanner);
    content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("No scanner found"));
    QCOMPARE(content.advices.size(), size_t(3));
    QCOMPARE(content.action, Action::ReloadDevices);
    QVERIFY(content.isActionEnabled);
    facts.canRefreshDevices = false;
    QVERIFY(!facts.getStateContent().isActionEnabled);
    facts.searchError = Kind::ServiceDisabled;
    content = facts.getStateContent();
    QVERIFY(content.title != QStringLiteral("No scanner found"));
    QVERIFY(!content.text.isEmpty());
    QVERIFY(content.advices.empty());
    QCOMPARE(content.action, Action::ReloadDevices);
}

void AppToolScanCanvasTest::scanningContent()
{
    // convert-scan-scanning, -not-responding: a value instead of waiting
    Facts facts = H::facts(Phase::Scanning, 1);
    facts.scan.state = pdf::PDFScanSnapshot::State::Scanning;
    facts.scan.pageCount = 1;
    pdf::PDFAppScanStateContent content = facts.getStateContent();
    QVERIFY(content.isCard);
    QCOMPARE(content.title, QStringLiteral("Scanning page 2…"));
    QCOMPARE(content.text, QStringLiteral("Page 1 is ready and listed on the left"));
    facts.pageCount = 4;
    QCOMPARE(facts.getStateContent().text, QStringLiteral("4 pages are ready and listed on the left"));

    // The number is the place in the list, not the count of this scan; a replaced page keeps its place
    facts.scannedPageNumber = 5;
    QCOMPARE(facts.getStateContent().title, QStringLiteral("Scanning page 5…"));
    facts.scannedPageNumber = 3;
    facts.isReplacement = true;
    QCOMPARE(facts.getStateContent().title, QStringLiteral("Scanning page 3 again…"));
    facts.scan.isResponding = false;
    QCOMPARE(facts.getStateContent().title, QStringLiteral("Waiting for the scanner…"));

    // The scanner still ends its last job: no page is scanned yet
    facts.scan.isResponding = true;
    facts.scan.state = pdf::PDFScanSnapshot::State::Waiting;
    facts.scan.pageCount = 0;
    content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("Starting the scan…"));
    QVERIFY(content.text.contains(QStringLiteral("ready")));

    // The lamp warms up between two pages: the scan has begun long ago
    facts.scan.pageCount = 1;
    content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("Waiting for the scanner…"));
    QCOMPARE(content.text, QStringLiteral("4 pages are ready and listed on the left"));

    facts.phase = Phase::Stopping;
    content = facts.getStateContent();
    QCOMPARE(content.title, QStringLiteral("Stopping…"));
    QVERIFY(content.text.contains(QStringLiteral("The 4 scanned pages are kept.")));
    facts.phase = Phase::Previewing;
    facts.scan.state = pdf::PDFScanSnapshot::State::Scanning;
    QCOMPARE(facts.getStateContent().title, QStringLiteral("Scanning the preview…"));
}

void AppToolScanCanvasTest::messageOfError()
{
    // convert-scan-error: what stays, what to do, Try Again
    Facts facts = H::facts(Phase::Ready, 7);
    QVERIFY(!facts.getMessageContent().isVisible());
    facts.scanError = Kind::PaperJam;
    pdf::PDFAppScanMessageContent message = facts.getMessageContent();
    QVERIFY(message.isVisible());
    QVERIFY(!message.isWarning);
    QVERIFY(message.text.startsWith(QStringLiteral("The 7 scanned pages are kept. ")));
    QCOMPARE(message.secondaryText, QStringLiteral("Keep Pages"));
    QCOMPARE(message.secondaryAction, Action::CloseMessage);
    QCOMPARE(message.primaryText, QStringLiteral("Try Again"));
    QCOMPARE(message.primaryAction, Action::TryAgain);
    facts.pageCount = 1;
    QVERIFY(facts.getMessageContent().text.startsWith(QStringLiteral("The scanned page is kept. ")));
    facts.pageCount = 0;
    message = facts.getMessageContent();
    QVERIFY(!message.text.contains(QStringLiteral("kept")));
    QCOMPARE(message.secondaryText, QStringLiteral("Close"));

    // convert-scan-busy
    facts.scanError = Kind::Busy;
    message = facts.getMessageContent();
    QVERIFY(message.isWarning);
    QCOMPARE(message.title, QStringLiteral("The scanner is busy"));
    QCOMPARE(message.subtitle, QStringLiteral("The scanner is used by another program."));
    QCOMPARE(message.text, QStringLiteral("Close the other program or wait until it has finished, then try again."));

    // convert-scan-needs-program: nothing to try again; another scanner only when there is one
    facts.scanError = Kind::NeedsOwnProgram;
    message = facts.getMessageContent();
    QCOMPARE(message.title, QStringLiteral("This scanner cannot be used"));
    QCOMPARE(message.primaryAction, Action::CloseMessage);
    QCOMPARE(message.secondaryAction, Action::None);
    facts.hasOtherScanner = true;
    QCOMPARE(facts.getMessageContent().secondaryAction, Action::ChooseScanner);

    // The scanner is gone: with a page the message, without one the state says it
    facts = H::facts(Phase::NoScanner, 2);
    facts.scanError = Kind::DeviceNotFound;
    message = facts.getMessageContent();
    QCOMPARE(message.primaryAction, Action::ReloadDevices);
    QCOMPARE(message.primaryText, QStringLiteral("Reload Devices"));
    QVERIFY(message.isPrimaryEnabled);
    facts.canRefreshDevices = false;
    QVERIFY(!facts.getMessageContent().isPrimaryEnabled);
    facts.pageCount = 0;
    QVERIFY(!facts.getMessageContent().isVisible());

    // The lamp is not ready yet: nothing has failed, a moment later it scans
    facts = H::facts(Phase::Ready, 1);
    facts.scanError = Kind::WarmingUp;
    message = facts.getMessageContent();
    QVERIFY(message.isWarning);
    QCOMPARE(message.title, QStringLiteral("The scanner is warming up"));
    QCOMPARE(message.primaryAction, Action::TryAgain);

    // The page was larger than the settings said: the same scan would end the same way, so there is no Try Again
    facts.scanError = Kind::PageTooLarge;
    message = facts.getMessageContent();
    QCOMPARE(message.title, QStringLiteral("The scanned page is too large"));
    QVERIFY(message.text.contains(QStringLiteral("lower resolution")));
    QCOMPARE(message.primaryAction, Action::CloseMessage);
    QCOMPARE(message.secondaryAction, Action::None);

    // Every error has a title and an advice without the name of a technology
    for (int kind = int(Kind::NotAvailable); kind <= int(Kind::PageTooLarge); ++kind)
    {
        facts.scanError = Kind(kind);
        message = facts.getMessageContent();
        QVERIFY2(message.isVisible() && message.text.size() > 30, qPrintable(QString::number(kind)));
        QVERIFY2(!message.text.contains(QStringLiteral("WIA")) && !message.text.contains(QStringLiteral("driver")), qPrintable(message.text));
    }
}

void AppToolScanCanvasTest::messageOfOtherTab()
{
    // The scanner is used in another tab: the frame -busy; not over the pages of this tab, not after it was read
    Facts facts = H::facts(Phase::Ready);
    facts.isUsedElsewhere = true;
    const pdf::PDFAppScanMessageContent message = facts.getMessageContent();
    QVERIFY(message.isWarning);
    QCOMPARE(message.title, QStringLiteral("The scanner is busy"));
    QCOMPARE(message.subtitle, QStringLiteral("The scanner is used in another tab."));
    QCOMPARE(message.primaryAction, Action::CloseMessage);
    facts.isUsedElsewhereRead = true;
    QVERIFY(!facts.getMessageContent().isVisible());
    facts.isUsedElsewhereRead = false;
    facts.pageCount = 1;
    QVERIFY(!facts.getMessageContent().isVisible());
}

// ------------------------------------------------------------------ the states over the scanner

void AppToolScanCanvasTest::searchAndScan()
{
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerDevice device;
    device.id = QString::fromLatin1(TestScannerBackend::OFFICE_ID);
    device.name = QStringLiteral("Office scanner A4");
    scanner->setDevices({ });
    scanner->holdSearch();
    CanvasFixture fixture(scanner);
    fixture.workspace->start(pdf::PDFAppScanSettings());
    QCOMPARE(fixture.canvas->getView(), View::Searching);
    QCOMPARE(fixture.title(), QStringLiteral("Looking for scanners…"));
    QVERIFY(fixture.stateButton()->isHidden());
    scanner->releaseSearch();
    QTRY_COMPARE(fixture.canvas->getView(), View::NoScanner);

    // Reload Devices of the canvas finds the scanner connected meanwhile
    scanner->setDevices({ device });
    QVERIFY(fixture.stateButton()->isVisible());
    fixture.stateButton()->click();
    QCOMPARE(fixture.canvas->getView(), View::Searching);
    QTRY_COMPARE(fixture.canvas->getView(), View::Ready);
    QVERIFY(fixture.start());
    QCOMPARE(fixture.text(), QStringLiteral("Every sheet in the feeder will be scanned in color at 75 dpi."));

    // Scan of the canvas
    scanner->holdPages();
    scanner->letPages(1);
    fixture.stateButton()->click();
    QCOMPARE(fixture.canvas->getView(), View::Scanning);
    QTRY_COMPARE(fixture.title(), QStringLiteral("Scanning page 2…"));
    QTRY_COMPARE(fixture.text(), QStringLiteral("Page 1 is ready and listed on the left"));
    QCOMPARE(fixture.canvas->getStage()->getLoader()->getJobCount(), 0);
    fixture.workspace->stopScan();
    QCOMPARE(fixture.title(), QStringLiteral("Stopping…"));
    scanner->releasePages();
    QVERIFY(fixture.waitForScan());
    QCOMPARE(fixture.canvas->getView(), View::Page);
    QCOMPARE(fixture.canvas->getTitleLabel()->text(), QStringLiteral("Page 1 of 1 · 148 × 210 mm · 75 dpi · color"));
    QCOMPARE(fixture.canvas->getPageText(), QStringLiteral("Page 1 / 1"));
    QVERIFY(fixture.canvas->getEscapeHint().isEmpty());
    QVERIFY(!fixture.canvas->handleEscape());
    QCOMPARE(scanner->getViolations(), QStringList());
}

void AppToolScanCanvasTest::errorKeepsPagesAndTriesAgain()
{
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    fixture.scanner->setError(3, Kind::PaperJam);
    QVERIFY(fixture.scan());
    QCOMPARE(fixture.canvas->getView(), View::Page);
    pdf::PDFAppScanMessageView* message = fixture.canvas->getMessageView();
    QVERIFY(message->isVisible());
    QCOMPARE(message->geometry(), fixture.canvas->rect());
    QVERIFY(fixture.message().text.startsWith(QStringLiteral("The 2 scanned pages are kept.")));
    QCOMPARE(fixture.canvas->getEscapeHint(), QStringLiteral("Esc closes the message"));

    // The page below cannot be changed by a covered button
    for (const Command command : { Command::TurnLeft, Command::TurnRight, Command::Replace, Command::Remove })
    {
        QVERIFY(!fixture.canvas->getCommandButton(command)->isEnabled());
    }

    // Try Again goes on with the next page, the message goes
    fixture.scanner->setError(0, Kind::None);
    message->getPrimaryButton()->click();
    QCOMPARE(fixture.canvas->getView(), View::Scanning);
    QVERIFY(message->isHidden());
    QVERIFY(fixture.waitForScan());
    QCOMPARE(fixture.workspace->getPages().size(), size_t(3));
    QVERIFY(message->isHidden());

    // Keep Pages, and Esc as the same answer
    for (const bool isEscape : { false, true })
    {
        fixture.scanner->setFeederSheetCount(0);
        QVERIFY(fixture.scan());
        QVERIFY(message->isVisible());
        if (isEscape)
        {
            QVERIFY(fixture.canvas->handleEscape());
        }
        else
        {
            message->getSecondaryButton()->click();
        }
        QVERIFY(message->isHidden());
        QVERIFY(!fixture.workspace->getScanError().isError());
        QCOMPARE(fixture.workspace->getPages().size(), size_t(3));
        QCOMPARE(fixture.canvas->getView(), View::Page);
    }
}

void AppToolScanCanvasTest::tryAgainRepeatsPreview()
{
    // A preview, which has failed, is tried again as a preview - no page comes
    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    fixture.scanner->setError(1, Kind::CoverOpen);
    QVERIFY(fixture.workspace->startPreview());
    QCOMPARE(fixture.title(), QStringLiteral("Scanning the preview…"));
    QVERIFY(fixture.waitForScan());
    QVERIFY(fixture.message().isVisible());
    fixture.scanner->setError(0, Kind::None);
    fixture.canvas->getMessageView()->getPrimaryButton()->click();
    QCOMPARE(fixture.workspace->getPhase(), Phase::Previewing);
    QVERIFY(fixture.waitForScan());
    QCOMPARE(fixture.canvas->getView(), View::Preview);
    QVERIFY(fixture.workspace->getPages().empty());
}

void AppToolScanCanvasTest::tryAgainRepeatsReplacement_data()
{
    QTest::addColumn<bool>("isBar");
    QTest::newRow("button of the bar") << true;
    QTest::newRow("command of the list") << false;
}

void AppToolScanCanvasTest::tryAgainRepeatsReplacement()
{
    // Replace by a new scan: after an error the same page is scanned again, none is added
    QFETCH(bool, isBar);
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    const quint64 pageId = fixture.workspace->getPages()[1].id;
    fixture.workspace->setSelection(pageId, { pageId });
    fixture.scanner->setFeederSheetCount(5);
    fixture.scanner->setError(1, Kind::PaperJam);
    if (isBar)
    {
        fixture.canvas->getCommandButton(Command::Replace)->click();
    }
    else
    {
        QVERIFY(fixture.edits->execute(Command::Replace));
    }
    QVERIFY(fixture.workspace->isScanning());
    QVERIFY(fixture.waitForScan());
    QVERIFY(fixture.message().isVisible());
    fixture.scanner->setError(0, Kind::None);
    fixture.scanner->holdPages();
    fixture.canvas->getMessageView()->getPrimaryButton()->click();
    QCOMPARE(fixture.edits->getReplacedPageId(), pageId);
    fixture.scanner->releasePages();
    QVERIFY(fixture.waitForScan());
    QCOMPARE(fixture.workspace->getPages().size(), size_t(3));
    QCOMPARE(TestScannerBackend::getPageNumber(fixture.workspace->getPages()[1].page.getThumbnail()), 4);
}

void AppToolScanCanvasTest::unpluggedScannerKeepsPage()
{
    // The scanner is switched off: the page stays on the canvas, Reload Devices, then Try Again
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    const std::vector<pdf::PDFScannerDevice> devices = fixture.workspace->getDevices();
    fixture.scanner->setVanished(devices.front().id, true);
    fixture.scanner->setDevices({ });
    QVERIFY(fixture.scan());
    QTRY_COMPARE(fixture.workspace->getPhase(), Phase::NoScanner);
    QCOMPARE(fixture.canvas->getView(), View::Page);
    QVERIFY(fixture.message().isVisible());
    QCOMPARE(fixture.message().primaryText, QStringLiteral("Reload Devices"));
    fixture.scanner->setVanished(devices.front().id, false);
    fixture.scanner->setDevices(devices);
    fixture.canvas->getMessageView()->getPrimaryButton()->click();
    QTRY_COMPARE(fixture.workspace->getPhase(), Phase::Ready);
    QCOMPARE(fixture.canvas->getView(), View::Page);
    QCOMPARE(fixture.workspace->getPages().size(), size_t(3));
}

void AppToolScanCanvasTest::otherScannerIsChosen()
{
    // convert-scan-needs-program: Choose Another Scanner opens the menu of the others, the choice is the scanner
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    fixture.scanner->setError(1, Kind::NeedsOwnProgram);
    QVERIFY(fixture.scan());
    QCOMPARE(fixture.message().title, QStringLiteral("This scanner cannot be used"));
    fixture.canvas->getMessageView()->getSecondaryButton()->click();
    QMenu* menu = AppToolShellFixture::waitForWidget<QMenu>();
    QVERIFY(menu);
    QCOMPARE(menu->actions().size(), qsizetype(1));
    QCOMPARE(menu->actions().front()->text(), QStringLiteral("Glass scanner"));
    menu->close();

    // A narrow canvas has the short name of the button, the whole one is its tooltip
    fixture.canvas->resize(188, 362);
    QPushButton* button = fixture.canvas->getMessageView()->getSecondaryButton();
    QCOMPARE(button->text(), QStringLiteral("Scanners"));
    QCOMPARE(button->toolTip(), QStringLiteral("Choose Another Scanner"));
    fixture.canvas->resize(814, 843);
    QCOMPARE(button->text(), QStringLiteral("Choose Another Scanner"));
    QVERIFY(button->toolTip().isEmpty());
    button->click();
    menu = AppToolShellFixture::waitForWidget<QMenu>();
    QVERIFY(menu);
    menu->actions().front()->trigger();
    menu->close();
    QTRY_COMPARE(fixture.workspace->getDevice().name, QStringLiteral("Glass scanner"));
    QTRY_COMPARE(fixture.canvas->getView(), View::Ready);
    QVERIFY(!fixture.message().isVisible());
}

void AppToolScanCanvasTest::usedInAnotherTab()
{
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    const std::unique_ptr<pdf::PDFAppScanWorkspace> other = std::make_unique<pdf::PDFAppScanWorkspace>(fixture.context.get(), nullptr);
    other->start(fixture.workspace->getSettings());
    QCOMPARE(other->getPhase(), Phase::Ready);
    fixture.scanner->holdPages();
    QVERIFY(other->startScan());
    QVERIFY(fixture.canvas->getMessageView()->isVisible());
    QCOMPARE(fixture.message().subtitle, QStringLiteral("The scanner is used in another tab."));
    fixture.canvas->getMessageView()->getPrimaryButton()->click();
    QVERIFY(fixture.canvas->getMessageView()->isHidden());
    QCOMPARE(fixture.canvas->getView(), View::Ready);
    QVERIFY(!fixture.stateButton()->isEnabled());

    // The end frees the scanner; the next scan of the other tab is a new message
    fixture.scanner->releasePages();
    QTRY_VERIFY(!other->isScanning());
    QVERIFY(fixture.stateButton()->isEnabled());
    fixture.scanner->setFeederSheetCount(1);
    fixture.scanner->holdPages();
    QVERIFY(other->startScan());
    QVERIFY(fixture.canvas->getMessageView()->isVisible());
    fixture.scanner->releasePages();
    QTRY_VERIFY(!other->isScanning());
    QVERIFY(fixture.canvas->getMessageView()->isHidden());
}

void AppToolScanCanvasTest::libraryInstalledMeanwhile()
{
    // Try Again of the state without the library: it is still missing - the text says it, the click did something; then
    // it is there
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setAvailability(pdf::PDFScannerError(Kind::LibraryMissing));
    CanvasFixture fixture(scanner);
    fixture.workspace->start(pdf::PDFAppScanSettings());
    QCOMPARE(fixture.canvas->getView(), View::Unavailable);
    const QString text = fixture.text();
    QVERIFY(fixture.stateButton()->isVisible() && fixture.stateButton()->isEnabled());
    fixture.stateButton()->click();
    QVERIFY(fixture.text() != text);
    QVERIFY2(fixture.text().contains(QStringLiteral("still missing")), qPrintable(fixture.text()));
    scanner->setAvailability(pdf::PDFScannerError());
    fixture.stateButton()->click();
    QTRY_COMPARE(fixture.canvas->getView(), View::Ready);
}

void AppToolScanCanvasTest::errorsOfScannedPage()
{
    // The kinds, which only a scan can find out: a page larger than its settings, a lamp, which does not get ready
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    fixture.scanner->setDamagedPage(2, TestScannerBackend::Damage::TooLarge);
    QVERIFY(fixture.scan());
    QCOMPARE(fixture.workspace->getScanError().kind, Kind::PageTooLarge);
    QCOMPARE(fixture.message().title, QStringLiteral("The scanned page is too large"));
    QVERIFY(fixture.message().text.startsWith(QStringLiteral("The scanned page is kept. ")));
    QCOMPARE(fixture.workspace->getPages().size(), size_t(1));
    fixture.canvas->getMessageView()->getPrimaryButton()->click();
    QVERIFY(fixture.canvas->getMessageView()->isHidden());
}

void AppToolScanCanvasTest::keyboardBelowMessage()
{
    // The Tab key goes only through the message, not through the page and Fit / 100 % below its scrim
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    fixture.scanner->setError(3, Kind::PaperJam);
    QVERIFY(fixture.scan());
    AppDocumentFixture::settle();
    pdf::PDFAppScanMessageView* message = fixture.canvas->getMessageView();
    QVERIFY(message->isVisible());
    fixture.canvas->activateWindow();
    message->getPrimaryButton()->setFocus(Qt::TabFocusReason);
    for (int i = 0; i < 8; ++i)
    {
        QWidget* focused = fixture.host->focusWidget();
        QVERIFY(focused);
        QVERIFY2(message->isAncestorOf(focused), qPrintable(focused->objectName() + QLatin1Char(' ') + QString::fromLatin1(focused->metaObject()->className())));
        QTest::keyClick(focused, Qt::Key_Tab);
    }
    QVERIFY(!fixture.canvas->getZoomControl()->isEnabled());
    message->getSecondaryButton()->click();
    QVERIFY(fixture.canvas->getZoomControl()->isEnabled());
    QCOMPARE(fixture.canvas->findChild<QScrollArea*>(QStringLiteral("scanStageArea"))->focusPolicy(), Qt::StrongFocus);
}

void AppToolScanCanvasTest::narrowBar_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<bool>("isZoom");
    QTest::addColumn<bool>("isTitle");
    QTest::newRow("720 x 480 window") << 188 << false << false;
    QTest::newRow("960 x 540 window") << 328 << true << false;
    QTest::newRow("design") << 814 << true << true;
}

void AppToolScanCanvasTest::narrowBar()
{
    // The commands of the page have no other button: they stay whole. Then Fit / 100 %, then the title - what is not
    // shown of it is the tooltip.
    QFETCH(int, width);
    QFETCH(bool, isZoom);
    QFETCH(bool, isTitle);
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    fixture.canvas->resize(width, 420);
    AppDocumentFixture::settle();
    const QString title = QStringLiteral("Page 1 of 3 · 148 × 210 mm · 75 dpi · color");
    int lastRight = -1;
    for (const Command command : { Command::TurnLeft, Command::TurnRight, Command::Replace, Command::Remove })
    {
        const QToolButton* button = fixture.canvas->getCommandButton(command);
        QVERIFY(button->isVisible());
        const QRect rect(button->mapTo(fixture.canvas.data(), QPoint(0, 0)), button->size());
        QVERIFY2(rect.left() > lastRight && rect.right() < width, qPrintable(QStringLiteral("%1 to %2").arg(rect.left()).arg(rect.right())));
        QCOMPARE(rect.size(), QSize(pdf::PDFAppScanCanvas::BAR_HEIGHT, pdf::PDFAppScanCanvas::BAR_HEIGHT));
        lastRight = rect.right();
    }
    QCOMPARE(fixture.canvas->getZoomControl()->isVisible(), isZoom);
    const QString shownTitle = fixture.canvas->getTitleLabel()->text();
    QCOMPARE(!shownTitle.isEmpty(), isTitle);
    if (shownTitle != title)
    {
        QCOMPARE(fixture.canvas->getStage()->toolTip(), title);
    }

    // Back in a wide window everything is there again
    fixture.canvas->resize(814, 843);
    AppDocumentFixture::settle();
    QCOMPARE(fixture.canvas->getTitleLabel()->text(), title);
    QVERIFY(fixture.canvas->getStage()->toolTip().isEmpty());
    QVERIFY(fixture.canvas->getZoomControl()->isVisible());
}

// ------------------------------------------------------------------ the page

void AppToolScanCanvasTest::pageIsTurned()
{
    // The corners of a page of the fake scanner: red, green / blue, black. A turn to the right brings the left bottom
    // corner (blue) up to the left.
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    QVERIFY(fixture.waitForPicture());
    const auto corner = [&fixture](bool isRight, bool isBottom)
    {
        const QRectF rect = fixture.canvas->getStage()->getPageRect();
        const QImage picture = fixture.canvas->getStage()->grab(rect.toAlignedRect()).toImage();
        const QColor color = picture.pixelColor(isRight ? picture.width() - 8 : 8, isBottom ? picture.height() - 8 : 8);
        const bool isRed = color.red() > 128;
        const bool isGreen = color.green() > 128;
        const bool isBlue = color.blue() > 128;
        return QStringLiteral("%1%2%3").arg(isRed ? QStringLiteral("R") : QString(), isGreen ? QStringLiteral("G") : QString(), isBlue ? QStringLiteral("B") : QString());
    };
    const auto corners = [&corner]() { return QStringList{ corner(false, false), corner(true, false), corner(false, true), corner(true, true) }; };
    QCOMPARE(corners(), (QStringList{ QStringLiteral("R"), QStringLiteral("G"), QStringLiteral("B"), QString() }));

    std::vector<pdf::PDFAppScanPageItem> pages = fixture.workspace->getPages();
    pages[0].turn = pdf::PageRotation::Rotate90;
    QVERIFY(fixture.workspace->commitPages(pages, QStringLiteral("Turn")));
    QCOMPARE(corners(), (QStringList{ QStringLiteral("B"), QStringLiteral("R"), QString(), QStringLiteral("G") }));
    QCOMPARE(fixture.canvas->getTitleLabel()->text(), QStringLiteral("Page 1 of 3 · 210 × 148 mm · 75 dpi · color"));
    const QRectF rect = fixture.canvas->getStage()->getPageRect();
    QVERIFY(rect.width() > rect.height());

    pages[0].turn = pdf::PageRotation::Rotate180;
    QVERIFY(fixture.workspace->commitPages(pages, QStringLiteral("Turn")));
    QCOMPARE(corners(), (QStringList{ QString(), QStringLiteral("B"), QStringLiteral("G"), QStringLiteral("R") }));
}

void AppToolScanCanvasTest::commandsOfPage()
{
    // The bar asks and calls PDFAppScanEdits; the bar of the preview has no commands of a page
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    for (const Command command : { Command::TurnLeft, Command::TurnRight, Command::Replace, Command::Remove })
    {
        QToolButton* button = fixture.canvas->getCommandButton(command);
        QVERIFY(button->isVisible());
        QCOMPARE(button->isEnabled(), fixture.edits->isEnabled(command));
        QVERIFY(!button->toolTip().isEmpty());
        QCOMPARE(button->accessibleName(), button->toolTip());
    }
    QCOMPARE(fixture.canvas->getCommandButton(Command::Replace)->toolTip(), QStringLiteral("Replace by a new scan"));
    if (!fixture.edits->isEnabled(Command::TurnRight))
    {
        QSKIP("The commands of the pages are not there yet (package S4)");
    }
    fixture.canvas->getCommandButton(Command::TurnRight)->click();
    QCOMPARE(fixture.workspace->getPages()[0].turn, pdf::PageRotation::Rotate90);
    fixture.canvas->getCommandButton(Command::TurnLeft)->click();
    fixture.canvas->getCommandButton(Command::TurnLeft)->click();
    QCOMPARE(fixture.workspace->getPages()[0].turn, pdf::PageRotation::Rotate270);
    QCOMPARE(fixture.canvas->getStage()->getTurn(), pdf::PageRotation::Rotate270);
    fixture.canvas->getCommandButton(Command::Remove)->click();
    QCOMPARE(fixture.workspace->getPages().size(), size_t(2));
    QVERIFY(fixture.canvas->getTitleLabel()->text().startsWith(QStringLiteral("Page 1 of 2")));

    // While the PDF is made nothing can be changed
    fixture.workspace->setEditing(false);
    QVERIFY(!fixture.canvas->getCommandButton(Command::Remove)->isEnabled());
}

void AppToolScanCanvasTest::newestPictureWins()
{
    // Three pages asked for faster than they are decoded: one job at a time, the answer of the first one is dropped,
    // the second one is never read, the picture of the last one is shown
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    QVERIFY(fixture.waitForPicture());
    const std::vector<pdf::PDFAppScanPageItem>& pages = fixture.workspace->getPages();
    pdf::PDFAppScanPictureLoader loader(nullptr);
    std::vector<int> shown;
    connect(&loader, &pdf::PDFAppScanPictureLoader::pictureChanged, this, [&loader, &shown]() { shown.push_back(TestScannerBackend::getPageNumber(loader.getPicture())); });
    const QSize size(300, 426);
    loader.request(pages[0].page, size);
    loader.request(pages[1].page, size);
    loader.request(pages[2].page, size);
    QCOMPARE(loader.getJobCount(), 1);
    QTRY_VERIFY(!loader.isLoading());
    QCOMPARE(shown, std::vector<int>{ 3 });
    QCOMPARE(loader.getJobCount(), 2);

    // The same again asks for nothing; another size of the same page keeps the picture until the new one comes
    loader.request(pages[2].page, size);
    QVERIFY(!loader.isLoading());
    loader.request(pages[2].page, QSize(150, 213));
    QVERIFY(loader.isLoading());
    QVERIFY(!loader.getPicture().isNull());
    QTRY_VERIFY(!loader.isLoading());
    QVERIFY(loader.getPicture().width() <= 150);

    // Nothing is wanted any more: the running job is forgotten and nothing is kept
    loader.request(pages[0].page, size);
    loader.clear();
    QTRY_VERIFY(!loader.isLoading());
    QVERIFY(loader.getPicture().isNull());
    QCOMPARE(shown.size(), size_t(2));
}

void AppToolScanCanvasTest::placeholderKeepsPlace()
{
    // Another page before its picture is decoded: its thumbnail in the same place, no empty paper and no jump
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    QVERIFY(fixture.waitForPicture());
    const quint64 pageId = fixture.workspace->getPages()[1].id;
    fixture.workspace->setSelection(pageId, { pageId });
    pdf::PDFAppScanStage* stage = fixture.canvas->getStage();
    QVERIFY(stage->getLoader()->getPicture().isNull());
    const QRectF rect = stage->getPageRect();
    QCOMPARE(TestScannerBackend::getPageNumber(stage->grab(rect.toRect()).toImage()), 2);
    QVERIFY(fixture.waitForPicture());
    QCOMPARE(stage->getPageRect(), rect);
    QCOMPARE(TestScannerBackend::getPageNumber(stage->grab(rect.toRect()).toImage()), 2);

    // Not needed while the scanner works
    fixture.scanner->setFeederSheetCount(1);
    fixture.scanner->holdPages();
    QVERIFY(fixture.workspace->startScan());
    QVERIFY(stage->getLoader()->getPicture().isNull());
    fixture.scanner->releasePages();
    QVERIFY(fixture.waitForScan());
}

void AppToolScanCanvasTest::unreadablePage()
{
    // The file of the page is gone (a cleaner of temporary files): the reason below the page, the thumbnail stays
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    QVERIFY(fixture.waitForPicture());
    QDir folder(fixture.context->getToolTemporaryFolder());
    const QStringList files = folder.entryList(QDir::Files);
    QCOMPARE(files.size(), qsizetype(3));
    for (const QString& file : files)
    {
        QVERIFY(folder.remove(file));
    }
    const quint64 pageId = fixture.workspace->getPages()[1].id;
    fixture.workspace->setSelection(pageId, { pageId });
    pdf::PDFAppScanStage* stage = fixture.canvas->getStage();
    QTRY_VERIFY(!stage->getLoader()->getErrorText().isEmpty());
    QVERIFY(stage->getCaptionLabel()->isVisible());
    QCOMPARE(stage->getCaptionLabel()->text(), stage->getLoader()->getErrorText());
    QCOMPARE(stage->getCaptionLabel()->getTextColor(), pdf::PDFThemeColors::TextDanger);
    QVERIFY(QRectF(stage->rect()).contains(QRectF(stage->getCaptionLabel()->geometry())));
    QCOMPARE(TestScannerBackend::getPageNumber(stage->grab(stage->getPageRect().toRect()).toImage()), 2);
}

void AppToolScanCanvasTest::fitAndActualSize()
{
    // Fit: the whole page in its ratio; 100 %: a millimeter is 96 / 25.4 pixels, the stage scrolls
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    QVERIFY(fixture.scan());
    AppDocumentFixture::settle();
    pdf::PDFAppScanStage* stage = fixture.canvas->getStage();
    const QRectF fitted = stage->getPageRect();
    QVERIFY(QRectF(stage->rect()).contains(fitted));
    QVERIFY(qAbs(fitted.width() / fitted.height() - 437.0 / 620.0) < 0.001);
    QVERIFY(fitted.height() > 0.9 * stage->height());

    // A5 is 794 pixels high at 96 dpi
    QCOMPARE(fixture.canvas->getZoomText(), QStringLiteral("%1 %").arg(qRound(fitted.height() / (620.0 * 96.0 / 75.0) * 100.0)));
    QSignalSpy spy(fixture.canvas, &pdf::PDFAppScanCanvas::statusChanged);
    const QList<QToolButton*> segments = fixture.canvas->getZoomControl()->findChildren<QToolButton*>();
    QCOMPARE(segments.size(), qsizetype(2));
    segments[1]->click();
    QCOMPARE(fixture.canvas->getZoomText(), QStringLiteral("100 %"));
    QVERIFY(spy.size() >= 1);
    QVERIFY(qAbs(stage->getPageRect().height() - 620.0 * 96.0 / 75.0) < 0.01);
    fixture.host->resize(500, 400);
    fixture.canvas->resize(500, 400);
    AppDocumentFixture::settle();
    QVERIFY(stage->height() > 794);
    QVERIFY(QRectF(stage->rect()).contains(stage->getPageRect()));

    // The picture has the pixels of the screen, never more than the scan has
    QTRY_COMPARE(stage->getLoader()->getPicture().size(), QSize(437, 620));
    segments[0]->click();
    AppDocumentFixture::settle();
    QVERIFY(QRectF(stage->rect()).contains(stage->getPageRect()));
    QCOMPARE(stage->height(), fixture.canvas->findChild<QScrollArea*>(QStringLiteral("scanStageArea"))->viewport()->height());
    QTRY_VERIFY(stage->getLoader()->getPicture().height() < 400);
}

// ------------------------------------------------------------------ the preview

void AppToolScanCanvasTest::frameHandles_data()
{
    // The frame 50, 60 (100 x 120 mm) on the glass 215.9 x 297 mm; the handle is dragged by the difference
    QTest::addColumn<QPointF>("from");
    QTest::addColumn<QPointF>("by");
    QTest::addColumn<QRectF>("area");

    const QPointF by(-20.0, 30.0);
    QTest::newRow("inside") << QPointF(100, 100) << by << QRectF(30, 90, 100, 120);
    QTest::newRow("top-left") << QPointF(50, 60) << by << QRectF(30, 90, 120, 90);
    QTest::newRow("top") << QPointF(100, 60) << by << QRectF(50, 90, 100, 90);
    QTest::newRow("top-right") << QPointF(150, 60) << by << QRectF(50, 90, 80, 90);
    QTest::newRow("right") << QPointF(150, 120) << by << QRectF(50, 60, 80, 120);
    QTest::newRow("bottom-right") << QPointF(150, 180) << by << QRectF(50, 60, 80, 150);
    QTest::newRow("bottom") << QPointF(100, 180) << by << QRectF(50, 60, 100, 150);
    QTest::newRow("bottom-left") << QPointF(50, 180) << by << QRectF(30, 60, 120, 150);
    QTest::newRow("left") << QPointF(50, 120) << by << QRectF(30, 60, 120, 120);

    // The edges of the glass: a move keeps the size, a side stops
    QTest::newRow("inside-over-edge") << QPointF(100, 100) << QPointF(-300, 500) << QRectF(0, 177, 100, 120);
    QTest::newRow("bottom-right-over-edge") << QPointF(150, 180) << QPointF(400, 400) << QRectF(50, 60, 165.9, 237);
    QTest::newRow("top-left-over-edge") << QPointF(50, 60) << QPointF(-400, -400) << QRectF(0, 0, 150, 180);

    // The smallest area of the scanner is 10 x 10 mm, no side goes over the other one
    QTest::newRow("top-left-minimum") << QPointF(50, 60) << QPointF(150, 200) << QRectF(140, 170, 10, 10);
    QTest::newRow("bottom-right-minimum") << QPointF(150, 180) << QPointF(-140, -170) << QRectF(50, 60, 10, 10);
}

void AppToolScanCanvasTest::frameHandles()
{
    QFETCH(QPointF, from);
    QFETCH(QPointF, by);
    QFETCH(QRectF, area);

    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    QVERIFY(fixture.preview());
    AppDocumentFixture::settle();
    const QRectF start(50.0, 60.0, 100.0, 120.0);
    fixture.workspace->setCustomArea(start);
    Frame* frame = fixture.canvas->getAreaFrame();
    QCOMPARE(frame->getArea(), start);

    // Nothing is written during the drag, one custom area at its end
    QSignalSpy settingsSpy(fixture.workspace, &pdf::PDFAppScanWorkspace::settingsChanged);
    fixture.drag(from, from + by * 0.5);
    QVERIFY(frame->isDragging());
    QVERIFY(frame->getArea() != start);
    fixture.move(from + by);
    QCOMPARE(settingsSpy.size(), 0);
    QCOMPARE(fixture.workspace->getScanArea(), start);
    QVERIFY(fixture.canvas->getStage()->getCaptionLabel()->text().contains(pdf::PDFAppScanCanvas::getSizeText(frame->getArea().size())));
    fixture.release(from + by);
    QVERIFY(!frame->isDragging());
    QCOMPARE(settingsSpy.size(), 1);
    QCOMPARE(fixture.workspace->getSettings().paper, pdf::PDFAppScanPaper::Custom);

    // A pixel of the screen is less than half a millimeter here
    QVERIFY(fixture.canvas->getStage()->getScale() > 2.0);
    QVERIFY2(H::isNear(fixture.workspace->getScanArea(), area, 0.75), qPrintable(QStringLiteral("%1 %2 %3 %4").arg(fixture.workspace->getScanArea().left()).arg(fixture.workspace->getScanArea().top()).arg(fixture.workspace->getScanArea().width()).arg(fixture.workspace->getScanArea().height())));
    QCOMPARE(frame->getArea(), fixture.workspace->getScanArea());
}

void AppToolScanCanvasTest::frameKeys()
{
    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    QVERIFY(fixture.preview());
    fixture.workspace->setCustomArea(QRectF(50.0, 60.0, 100.0, 120.0));
    Frame* frame = fixture.canvas->getAreaFrame();
    QTest::keyClick(frame, Qt::Key_Right);
    QCOMPARE(fixture.workspace->getScanArea(), QRectF(51.0, 60.0, 100.0, 120.0));
    QTest::keyClick(frame, Qt::Key_Left);
    QTest::keyClick(frame, Qt::Key_Up, Qt::ControlModifier);
    QCOMPARE(fixture.workspace->getScanArea(), QRectF(50.0, 50.0, 100.0, 120.0));
    QTest::keyClick(frame, Qt::Key_Down, Qt::ShiftModifier);
    QTest::keyClick(frame, Qt::Key_Left, Qt::ShiftModifier | Qt::ControlModifier);
    QCOMPARE(fixture.workspace->getScanArea(), QRectF(50.0, 50.0, 90.0, 121.0));

    // The edge of the glass holds the frame
    for (int i = 0; i < 8; ++i)
    {
        QTest::keyClick(frame, Qt::Key_Up, Qt::ControlModifier);
    }
    QCOMPARE(fixture.workspace->getScanArea(), QRectF(50.0, 0.0, 90.0, 121.0));

    // The list of the dialog Keyboard shortcuts is the table of the handler
    const std::vector<pdf::PDFAppToolKeyGroup> groups = fixture.canvas->getKeyGroups();
    QCOMPARE(groups.size(), size_t(1));
    QVERIFY(groups[0].findKey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Down)));
    QVERIFY(groups[0].keys.front().isAvailable);
    fixture.workspace->setPreviewShown(false);
    QVERIFY(!fixture.canvas->getKeyGroups()[0].keys.front().isAvailable);
}

void AppToolScanCanvasTest::frameDragEndsWithoutChange_data()
{
    QTest::addColumn<int>("way");
    QTest::newRow("escape") << 0;
    QTest::newRow("escape-of-shell") << 1;
    QTest::newRow("grab-lost") << 2;
    QTest::newRow("other-window") << 3;
    QTest::newRow("release-lost") << 4;
    QTest::newRow("hidden") << 5;
    QTest::newRow("not-editable") << 6;
}

void AppToolScanCanvasTest::frameDragEndsWithoutChange()
{
    QFETCH(int, way);
    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    QVERIFY(fixture.preview());
    AppDocumentFixture::settle();
    const QRectF start(50.0, 60.0, 100.0, 120.0);
    fixture.workspace->setCustomArea(start);
    Frame* frame = fixture.canvas->getAreaFrame();
    QSignalSpy settingsSpy(fixture.workspace, &pdf::PDFAppScanWorkspace::settingsChanged);
    fixture.drag(QPointF(100, 100), QPointF(120, 130));
    QVERIFY(frame->getArea() != start);
    QCOMPARE(pdf::IPDFAppToolDragSource::findActive(fixture.host.get()), static_cast<pdf::IPDFAppToolDragSource*>(frame));
    switch (way)
    {
        case 0:
            QVERIFY(fixture.canvas->handleEscape());
            QCOMPARE(fixture.canvas->getView(), View::Preview);
            break;
        case 1:
            pdf::IPDFAppToolDragSource::findActive(fixture.host.get())->cancelToolDrag();
            break;
        case 2:
        case 3:
        {
            QEvent event(way == 2 ? QEvent::UngrabMouse : QEvent::WindowDeactivate);
            QCoreApplication::sendEvent(frame, &event);
            break;
        }
        case 4:
            fixture.move(QPointF(130, 140), Qt::NoButton);
            break;
        case 5:
            fixture.canvas->hide();
            break;
        case 6:
            fixture.workspace->setEditing(false);
            break;
    }
    QVERIFY(!frame->isDragging());
    QCOMPARE(frame->getArea(), start);
    QVERIFY(!fixture.canvas->getStage()->getCaptionLabel()->text().contains(QStringLiteral("Esc")));

    // The release, which comes after it, chooses nothing
    fixture.release(QPointF(120, 130));
    QCOMPARE(settingsSpy.size(), 0);
    QCOMPARE(fixture.workspace->getScanArea(), start);
}

void AppToolScanCanvasTest::frameDrawnAnew()
{
    // The scanner finds the size of the paper: no frame; a drag over the picture draws one
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerCapabilities capabilities = TestScannerBackend::createOfficeCapabilities();
    capabilities.sources.front().hasAutomaticSize = true;
    scanner->setCapabilities(QString::fromLatin1(TestScannerBackend::OFFICE_ID), capabilities);
    CanvasFixture fixture(scanner);
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    pdf::PDFAppScanSettings settings = fixture.workspace->getSettings();
    settings.paper = pdf::PDFAppScanPaper::Automatic;
    fixture.workspace->setSettings(settings);
    QVERIFY(fixture.preview());
    AppDocumentFixture::settle();
    Frame* frame = fixture.canvas->getAreaFrame();
    QVERIFY(frame->getArea().isEmpty());
    QVERIFY(frame->getFrameRect().isEmpty());

    // Too small a drag draws nothing
    fixture.drag(QPointF(100, 100), QPointF(104, 104));
    fixture.release(QPointF(104, 104));
    QCOMPARE(fixture.workspace->getSettings().paper, pdf::PDFAppScanPaper::Automatic);
    fixture.drag(QPointF(150, 200), QPointF(40, 70));
    fixture.release(QPointF(40, 70));
    QCOMPARE(fixture.workspace->getSettings().paper, pdf::PDFAppScanPaper::Custom);
    QVERIFY(H::isNear(fixture.workspace->getScanArea(), QRectF(40, 70, 110, 130), 0.75));
}

void AppToolScanCanvasTest::previewChoosesArea()
{
    // convert-scan-preview: the whole glass, the frame is the chosen paper, a paper sets it again; the scan takes the area
    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    QVERIFY(fixture.preview());
    AppDocumentFixture::settle();
    QCOMPARE(fixture.canvas->getTitleLabel()->text(), QStringLiteral("Preview of the glass · 216 × 297 mm"));
    QVERIFY(!fixture.canvas->getCommandButton(Command::Remove)->isVisible());
    QVERIFY(fixture.canvas->getPageText().isEmpty());
    Frame* frame = fixture.canvas->getAreaFrame();
    QCOMPARE(frame->getArea(), QRectF(0.0, 0.0, 148.0, 210.0));
    const QRectF glass = fixture.canvas->getStage()->getPageRect();
    QVERIFY(qAbs(glass.width() / glass.height() - 215.9 / 297.0) < 0.001);
    QVERIFY(qAbs(frame->getFrameRect().width() / glass.width() - 148.0 / 215.9) < 0.001);

    // What is not scanned is darkened, what is scanned is not
    const QImage picture = fixture.canvas->getStage()->grab().toImage();
    QCOMPARE(picture.pixelColor(fixture.position(QPointF(100, 180))), QColor(Qt::white));
    QVERIFY(picture.pixelColor(fixture.position(QPointF(180, 180))).lightness() < 128);

    fixture.workspace->setCustomArea(QRectF(20.0, 30.0, 80.0, 90.0));
    QCOMPARE(frame->getArea(), QRectF(20.0, 30.0, 80.0, 90.0));
    pdf::PDFAppScanSettings settings = fixture.workspace->getSettings();
    settings.paper = pdf::PDFAppScanPaper::A4;
    fixture.workspace->setSettings(settings);
    QCOMPARE(frame->getArea(), QRectF(0.0, 0.0, 210.0, 297.0));
    fixture.workspace->setCustomArea(QRectF(20.0, 30.0, 80.0, 90.0));

    // Esc hides the preview, the area stays for the scan
    QCOMPARE(fixture.canvas->getEscapeHint(), QStringLiteral("Esc hides the preview"));
    QVERIFY(fixture.canvas->handleEscape());
    QCOMPARE(fixture.canvas->getView(), View::Ready);
    QVERIFY(fixture.scan());
    QCOMPARE(fixture.scanner->getRequests().back().settings.area, QRectF(20.0, 30.0, 80.0, 90.0));
    QCOMPARE(fixture.canvas->getTitleLabel()->text(), QStringLiteral("Page 1 of 1 · 80 × 90 mm · 75 dpi · color"));
}

void AppToolScanCanvasTest::previewOnlyOfGlass()
{
    // The feeder chosen after the preview: its area means nothing there, the preview comes back with the glass
    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    QVERIFY(fixture.preview());
    pdf::PDFAppScanSettings settings = fixture.workspace->getSettings();
    settings.source = pdf::PDFScanSource::Feeder;
    fixture.workspace->setSettings(settings);
    QCOMPARE(fixture.canvas->getView(), View::Ready);
    QVERIFY(fixture.canvas->getAreaFrame()->isHidden());
    settings.source = pdf::PDFScanSource::Flatbed;
    fixture.workspace->setSettings(settings);
    QCOMPARE(fixture.canvas->getView(), View::Preview);
}

// ------------------------------------------------------------------ the changes around

void AppToolScanCanvasTest::languageChange()
{
    // The canvas is made once: every text is said again
    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    const QString mark = QStringLiteral("[T] ");
    CanvasTranslator translator;
    const auto translate = [&fixture, &translator](bool isTranslated)
    {
        isTranslated ? QCoreApplication::installTranslator(&translator) : QCoreApplication::removeTranslator(&translator);
        AppDocumentFixture::settle();
        QEvent event(QEvent::LanguageChange);
        QCoreApplication::sendEvent(fixture.host.get(), &event);
    };
    translate(true);
    QVERIFY(fixture.title().startsWith(mark));
    QVERIFY(fixture.stateButton()->text().startsWith(mark));
    QVERIFY(fixture.canvas->getCommandButton(Command::Replace)->toolTip().startsWith(mark));
    QVERIFY(fixture.canvas->getAreaFrame()->accessibleName().startsWith(mark));
    for (const QToolButton* button : fixture.canvas->getZoomControl()->findChildren<QToolButton*>())
    {
        QVERIFY(button->text().startsWith(mark));
    }
    translate(false);
    QCOMPARE(fixture.title(), QStringLiteral("Put the page on the glass"));

    // The preview with a drag in progress: the texts change, the drag goes on
    QVERIFY(fixture.preview());
    AppDocumentFixture::settle();
    fixture.drag(QPointF(100, 100), QPointF(110, 120));
    translate(true);
    QVERIFY(fixture.canvas->getTitleLabel()->text().startsWith(mark));
    QVERIFY(fixture.canvas->getStage()->getCaptionLabel()->text().startsWith(mark));
    QVERIFY(fixture.canvas->getAreaFrame()->isDragging());
    translate(false);
    fixture.release(QPointF(110, 120));
    QCOMPARE(fixture.workspace->getSettings().paper, pdf::PDFAppScanPaper::Custom);
}

void AppToolScanCanvasTest::accessibility()
{
    // The state and the current page are said by the name of the canvas
    CanvasFixture fixture;
    const auto name = [&fixture]()
    {
        QAccessibleInterface* interface = QAccessible::queryAccessibleInterface(fixture.canvas.data());
        return interface ? interface->text(QAccessible::Name) : QString();
    };
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    QCOMPARE(name(), QStringLiteral("Put the page on the glass"));
    QCOMPARE(fixture.canvas->accessibleDescription(), QStringLiteral("The page will be scanned in color at 75 dpi."));
    QVERIFY(fixture.preview());
    QCOMPARE(name(), QStringLiteral("Preview of the glass · 216 × 297 mm"));
    fixture.workspace->setCustomArea(QRectF(20.0, 30.0, 80.0, 90.0));
    QCOMPARE(fixture.canvas->getAreaFrame()->accessibleDescription(), QStringLiteral("80 × 90 mm, 20 mm from the left, 30 mm from the top"));
    QVERIFY(fixture.scan());
    QCOMPARE(name(), fixture.canvas->getTitleLabel()->text());
    QCOMPARE(fixture.canvas->getStage()->accessibleName(), fixture.canvas->getTitleLabel()->text());
    fixture.scanner->setError(1, Kind::CoverOpen);
    QVERIFY(fixture.scan());
    QCOMPARE(name(), fixture.message().title);
    QVERIFY(fixture.canvas->accessibleDescription().contains(QStringLiteral("The scanned page is kept.")));

    // The keyboard goes on where the user is: from the message to the page
    fixture.host->activateWindow();
    fixture.canvas->getMessageView()->getSecondaryButton()->setFocus();
    QTRY_VERIFY(fixture.canvas->getMessageView()->getSecondaryButton()->hasFocus());
    QTest::keyClick(fixture.canvas->getMessageView()->getSecondaryButton(), Qt::Key_Space);
    QVERIFY(fixture.canvas->getMessageView()->isHidden());
    QVERIFY(fixture.host->focusWidget());
    QCOMPARE(fixture.host->focusWidget()->objectName(), QStringLiteral("scanStageArea"));
}

void AppToolScanCanvasTest::newStateIsAnnounced()
{
    // A screen reader hears the new state and the error without a move of the focus, not every page of the scan
    CanvasFixture fixture;
    QVERIFY(fixture.start());
    AppDocumentFixture::settle();
    pdftest::OcrAccessibilityClient client;
    fixture.scanner->setError(3, Kind::PaperJam);
    fixture.scanner->holdPages();
    QVERIFY(fixture.workspace->startScan());
    QTRY_VERIFY(client.isAnnounced(QStringLiteral("Scanning page 1…")) || client.isAnnounced(QStringLiteral("Starting the scan…")));
    fixture.scanner->letPages(1);
    QTRY_COMPARE(fixture.title(), QStringLiteral("Scanning page 2…"));
    AppDocumentFixture::settle();
    QVERIFY(!client.isAnnounced(QStringLiteral("Scanning page 2…")));
    fixture.scanner->releasePages();
    QVERIFY(fixture.waitForScan());
    QTRY_VERIFY(client.isAnnounced(QStringLiteral("The 2 scanned pages are kept.")));
    QCOMPARE(client.getAssertiveCount(), 0);
}

void AppToolScanCanvasTest::deletedByItsSignals()
{
    // A slot closes the tool: from the button of a state, from the end of a drag, from the picture of the page
    {
        CanvasFixture fixture;
        QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
        QObject context;
        connect(fixture.workspace, &pdf::PDFAppScanWorkspace::stateChanged, &context, [&fixture]() { pdf::PDFDeferredDeletion::retire(fixture.canvas.data()); });
        fixture.stateButton()->click();
        QVERIFY(pdf::PDFDeferredDeletion::isRetired(fixture.canvas.data()));
        AppDocumentFixture::settle();
        QVERIFY(!fixture.canvas);
        QVERIFY(fixture.waitForScan());
    }
    {
        CanvasFixture fixture;
        QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
        QVERIFY(fixture.preview());
        AppDocumentFixture::settle();
        QObject context;
        connect(fixture.workspace, &pdf::PDFAppScanWorkspace::settingsChanged, &context, [&fixture]() { AppDocumentFixture::deleteNow(fixture.canvas.data()); });
        fixture.drag(QPointF(100, 100), QPointF(110, 120));
        const QPoint position = fixture.position(QPointF(110, 120));
        QTest::mouseRelease(fixture.canvas->getAreaFrame(), Qt::LeftButton, Qt::NoModifier, position);
        QVERIFY(!fixture.canvas);
        QCOMPARE(fixture.workspace->getSettings().paper, pdf::PDFAppScanPaper::Custom);
    }
    {
        CanvasFixture fixture;
        QVERIFY(fixture.start());
        QObject context;
        QVERIFY(fixture.scan());
        connect(fixture.canvas->getStage()->getLoader(), &pdf::PDFAppScanPictureLoader::pictureChanged, &context, [&fixture]() { AppDocumentFixture::deleteNow(fixture.canvas.data()); });
        QTRY_VERIFY(!fixture.canvas);
        QCOMPARE(fixture.workspace->getPages().size(), size_t(3));
    }
    {
        CanvasFixture fixture;
        QVERIFY(fixture.start());
        QObject context;
        connect(fixture.canvas.data(), &pdf::PDFAppScanCanvas::statusChanged, &context, [&fixture]() { AppDocumentFixture::deleteNow(fixture.canvas.data()); });
        QVERIFY(fixture.scan());
        QVERIFY(!fixture.canvas);
    }
}

void AppToolScanCanvasTest::closedDuringDragAndDecoding()
{
    // The close does not wait for the worker; the drag writes nothing any more
    CanvasFixture fixture;
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed));
    QVERIFY(fixture.preview());
    AppDocumentFixture::settle();
    const QRectF area = fixture.workspace->getScanArea();
    fixture.drag(QPointF(100, 100), QPointF(110, 120));
    QVERIFY(fixture.canvas->getAreaFrame()->isDragging());
    pdf::PDFDeferredDeletion::retire(fixture.canvas.data());
    AppDocumentFixture::settle();
    QVERIFY(!fixture.canvas);
    QCOMPARE(fixture.workspace->getScanArea(), area);

    // Deleted while its first job runs: the picture has nobody, its page is not lost
    QVERIFY(fixture.scan());
    fixture.canvas = new pdf::PDFAppScanCanvas(fixture.workspace, fixture.edits, fixture.host.get());
    fixture.canvas->resize(fixture.host->size());
    fixture.canvas->show();
    AppDocumentFixture::settle();
    std::vector<pdf::PDFAppScanPageItem> pages = fixture.workspace->getPages();
    fixture.canvas->getStage()->getLoader()->request(pages.front().page, QSize(401, 569));
    QVERIFY(fixture.canvas->getStage()->getLoader()->isLoading());
    AppDocumentFixture::deleteNow(fixture.canvas.data());
    QVERIFY(QThreadPool::globalInstance()->waitForDone(15000 * AppDocumentFixture::getTimeoutFactor()));
    AppDocumentFixture::settle();
    QVERIFY(!pages.front().page.createImage(QSize(100, 142), nullptr).isNull());
}

void AppToolScanCanvasTest::screenshots()
{
    // Every state in the window, light and dark; no violet pixel (PDF4QT_APP_SCREENSHOTS=<folder> keeps the pictures)
    CanvasFixture fixture(TestScannerBackend::createStandard());
    std::shared_ptr<TestScannerBackend> scanner = fixture.scanner;
    const std::vector<pdf::PDFScannerDevice> devices = scanner->listDevices().devices;
    scanner->holdSearch();
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(QString::fromLatin1(pdf::PDFDocumentToolScan::TOOL_ID));
    pdf::PDFDocumentToolShell* shell = CanvasFixture::getShell(tab);
    pdf::PDFAppScanToolGUI* gui = shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppScanCanvas* canvas = gui->getCanvas();
    // The red, green and blue squares of the fake page are its data and no background of a text: the color fringe of
    // a letter smoothed by subpixels (Linux) lies between the green one and the leak color. The rest of the page stays.
    const auto removeSquares = [](QImage image)
    {
        image = image.convertToFormat(QImage::Format_RGB32);
        const auto isFull = [](int value) { return value >= 248; };
        const auto isEmpty = [](int value) { return value <= 7; };
        for (int y = 0; y < image.height(); ++y)
        {
            QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
            {
                const std::array<int, 3> channels = { qRed(line[x]), qGreen(line[x]), qBlue(line[x]) };
                if (std::count_if(channels.cbegin(), channels.cend(), isFull) == 1 && std::count_if(channels.cbegin(), channels.cend(), isEmpty) == 2)
                {
                    line[x] = qRgb(255, 255, 255);
                }
            }
        }
        return image;
    };
    const auto picture = [&fixture, &removeSquares, canvas](const char* name)
    {
        for (const bool isDark : { false, true })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(isDark ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
            AppDocumentFixture::settle();
            fixture.screenshot(QStringLiteral("canvas-%1%2").arg(QLatin1String(name), isDark ? QStringLiteral("-dark") : QString()));
            const QImage image = removeSquares(AppToolShellFixture::render(canvas, 1.0));
            QVERIFY2(AppToolShellFixture::countLeakPixels(image) == 0, name);
        }
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    };
    const auto wait = [workspace](Phase phase) { return CanvasFixture::waitFor([workspace, phase]() { return workspace->getPhase() == phase; }); };
    const auto waitForPicture = [canvas]() { return CanvasFixture::waitFor([canvas]() { return !canvas->getStage()->getLoader()->isLoading(); }); };

    QVERIFY(wait(Phase::Searching));
    picture("searching");
    scanner->setDevices({ });
    scanner->releaseSearch();
    QVERIFY(wait(Phase::NoScanner));
    picture("no-device");
    scanner->setDevices(devices);
    workspace->refreshDevices();
    QVERIFY(wait(Phase::Ready));
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.resolution = 75;
    settings.paper = pdf::PDFAppScanPaper::A4;
    settings.source = pdf::PDFScanSource::Flatbed;
    workspace->setSettings(settings);
    picture("ready-glass");
    QVERIFY(workspace->startPreview());
    QVERIFY(wait(Phase::Ready));
    workspace->setCustomArea(QRectF(15.0, 14.0, 156.0, 182.0));
    QVERIFY(waitForPicture());
    picture("preview");
    settings.source = pdf::PDFScanSource::Feeder;
    workspace->setSettings(settings);
    picture("ready");
    scanner->setError(1, Kind::Busy);
    scanner->setBusyCount(0);
    QVERIFY(workspace->startScan());
    QVERIFY(wait(Phase::Ready));
    picture("busy");
    scanner->setError(1, Kind::NeedsOwnProgram);
    QVERIFY(workspace->startScan());
    QVERIFY(wait(Phase::Ready));
    picture("needs-program");
    scanner->setError(0, Kind::None);
    scanner->holdPages();
    scanner->letPages(1);
    QVERIFY(workspace->startScan());
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    picture("scanning");
    scanner->setError(3, Kind::PaperJam);
    scanner->releasePages();
    QVERIFY(wait(Phase::Ready));
    QVERIFY(waitForPicture());
    picture("error");
    workspace->clearScanError();
    picture("page");
    std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
    pages[0].turn = pdf::PageRotation::Rotate270;
    QVERIFY(workspace->commitPages(pages, QStringLiteral("Turn")));
    QVERIFY(waitForPicture());
    picture("page-turned");
    const QList<QToolButton*> segments = canvas->getZoomControl()->findChildren<QToolButton*>();
    segments[1]->click();
    QVERIFY(waitForPicture());
    picture("page-actual");

    // The states without a scanner: as values
    Facts facts = H::facts(Phase::Unavailable);
    for (const Kind kind : { Kind::NotAvailable, Kind::LibraryMissing })
    {
        facts.unavailability = kind;
        pdf::PDFAppScanStateView view(nullptr);
        view.setAttribute(Qt::WA_StyledBackground);
        view.setContent(facts.getStateContent());
        view.resize(814, 843);
        AppToolShellFixture::screenshotDialog(&view, kind == Kind::NotAvailable ? QStringLiteral("canvas-unavailable") : QStringLiteral("canvas-no-library"));
        QCOMPARE(AppToolShellFixture::countLeakPixels(AppToolShellFixture::render(&view, 1.0)), 0);
    }
}

QTEST_MAIN(AppToolScanCanvasTest)

#include "tst_apptoolscancanvastest.moc"
