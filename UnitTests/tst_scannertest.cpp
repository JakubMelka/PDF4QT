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

// PDFScannerService with the fake scanner (GUI_overhaul/newapp_tools_scan.md 6.2, 7, 9.2): the search, the pages one by
// one, every error, the stop, two users, a driver which does not answer, the end with its limit. The codes of the
// errors of the backends of Windows and Linux are added by their packages.

#include "pdfscannerservice.h"
#include "testscannerbackend.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <memory>

using Kind = pdf::PDFScannerError::Kind;
using State = pdf::PDFScanSnapshot::State;
using Refusal = pdf::PDFScannerService::Refusal;

class ScannerTest : public QObject
{
    Q_OBJECT

private slots:
    void searchListsScanners();
    void searchError();
    void vanishedScannerInList();
    void capabilitiesAreAskedOnce();
    void unavailable();
    void libraryInstalledLater();
    void refreshPossible();
    void feederBatch_data();
    void feederBatch();
    void sheetCount();
    void glassHasOnePage();
    void errorKeepsPages_data();
    void errorKeepsPages();
    void emptyFeeder();
    void pageOtherThanItsSetting();
    void damagedPage_data();
    void damagedPage();
    void tooLargePage();
    void stopInTheMiddle();
    void pageAfterStopIsDropped();
    void stopDoesNotWaitForDriver();
    void notResponding_data();
    void notResponding();
    void busyIsTriedAgain();
    void busyForever();
    void busyScannerStaysWaiting();
    void warmUpIsWaitedFor_data();
    void warmUpIsWaitedFor();
    void warmUpBetweenPages();
    void warmUpHasItsLimit_data();
    void warmUpHasItsLimit();
    void warmUpIsStoppedAtOnce_data();
    void warmUpIsStoppedAtOnce();
    void twoUsers();
    void releaseNeverWaits();
    void nextScanGivesUp();
    void busyTimeBeginsWithTheScan();
    void totalWaitHasItsLimit();
    void scanBehindSearch();
    void searchWithoutEnd();
    void stopBehindSearch();
    void lateCancelDoesNotStopNextScan();
    void filesOfReleasedScan();
    void searchNotBesideScan();
    void endStopsScan();
    void endWithHangingDriver();
    void endDuringSearch();
    void serviceDeletedBySlot();
};

/// The service over the fake scanner with short limits
class ScannerFixture
{
public:
    explicit ScannerFixture(const pdf::PDFScannerServiceLimits& serviceLimits = createLimits(), std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard()) :
        backend(std::move(scanner)),
        service(std::make_unique<pdf::PDFScannerService>(backend, serviceLimits, nullptr))
    {

    }

    static pdf::PDFScannerServiceLimits createLimits()
    {
        pdf::PDFScannerServiceLimits limits;
        limits.pollInterval = 2;
        limits.busyRetryInterval = 2;
        return limits;
    }

    /// A small area at the lowest resolution: 118 x 177 pixels
    pdf::PDFScanRequest createRequest(pdf::PDFScanSource source) const
    {
        pdf::PDFScanRequest request;
        request.deviceId = QString::fromLatin1(TestScannerBackend::OFFICE_ID);
        request.settings.source = source;
        request.settings.resolution = 75;
        request.settings.area = QRectF(0.0, 0.0, 40.0, 60.0);
        request.temporaryFolder = folder.path();
        return request;
    }

    quint64 start(pdf::PDFScanSource source) const { return service->startScan(createRequest(source)).scanId; }

    bool waitForEnd(quint64 scanId) const
    {
        return QTest::qWaitFor([&]() { return service->getScan(scanId).state == State::Finished; }, 30000);
    }

    /// The numbers of the pictures of the pages
    static std::vector<int> getNumbers(const std::vector<pdf::PDFScannedPage>& pages)
    {
        std::vector<int> numbers;
        for (const pdf::PDFScannedPage& page : pages)
        {
            numbers.push_back(TestScannerBackend::getPageNumber(page.getThumbnail()));
        }
        return numbers;
    }

    int getFileCount() const { return int(QDir(folder.path()).entryList(QDir::Files).size()); }

    QTemporaryDir folder;
    std::shared_ptr<TestScannerBackend> backend;
    std::unique_ptr<pdf::PDFScannerService> service;
};

void ScannerTest::searchListsScanners()
{
    // A text of a driver is shown on one line and cannot turn its direction; a scanner without an identifier or with
    // the one of another cannot be chosen
    ScannerFixture fixture;
    pdf::PDFScannerDevice device;
    device.id = QStringLiteral("a");
    device.name = QStringLiteral("Office\n") + QChar(0x202E) + QStringLiteral("  scanner ") + QString(1000, QLatin1Char('x'));
    pdf::PDFScannerDevice sameId = device;
    sameId.name = QStringLiteral("Other");
    pdf::PDFScannerDevice withoutId;
    withoutId.name = QStringLiteral("Nothing");
    fixture.backend->setDevices({ device, sameId, withoutId });
    fixture.backend->holdSearch();

    QSignalSpy changedSpy(fixture.service.get(), &pdf::PDFScannerService::devicesChanged);
    QVERIFY(!fixture.service->isSearched());
    QVERIFY(fixture.service->refreshDevices());
    QVERIFY(fixture.service->isSearching());
    QCOMPARE(changedSpy.size(), 1);
    QVERIFY(fixture.service->refreshDevices());
    fixture.backend->releaseSearch();
    QTRY_VERIFY(fixture.service->isSearched());
    QCOMPARE(changedSpy.size(), 2);
    QVERIFY(!fixture.service->isSearching());
    QCOMPARE(fixture.backend->getSearchCount(), 1);
    QCOMPARE(fixture.service->getDevices().size(), size_t(1));
    const QString name = fixture.service->getDevices().front().name;
    QVERIFY(name.startsWith(QStringLiteral("Office scanner xxx")));
    QCOMPARE(name.size(), qsizetype(pdf::PDFScannerDevice::MAXIMUM_TEXT_LENGTH) - 3);
    QVERIFY(!fixture.service->getSearchError().isError());

    fixture.service->shutDown();
    QCOMPARE(fixture.backend->getViolations(), QStringList());
}

void ScannerTest::searchError()
{
    ScannerFixture fixture;
    fixture.backend->setListError(pdf::PDFScannerError(Kind::ServiceDisabled));
    QVERIFY(fixture.service->refreshDevices());
    QTRY_VERIFY(fixture.service->isSearched());
    QCOMPARE(fixture.service->getSearchError().kind, Kind::ServiceDisabled);
    QVERIFY(fixture.service->getDevices().empty());

    // The service of Windows was started meanwhile
    fixture.backend->setListError(pdf::PDFScannerError());
    QVERIFY(fixture.service->refreshDevices());
    QTRY_COMPARE(fixture.service->getDevices().size(), size_t(2));
    QVERIFY(!fixture.service->getSearchError().isError());
}

void ScannerTest::vanishedScannerInList()
{
    // The list can have a scanner, which does not exist any more: its question fails, the other scanner works
    ScannerFixture fixture;
    const QString office = QString::fromLatin1(TestScannerBackend::OFFICE_ID);
    const QString glass = QString::fromLatin1(TestScannerBackend::GLASS_ID);
    fixture.backend->setVanished(office, true);
    QVERIFY(fixture.service->refreshDevices());
    QTRY_COMPARE(fixture.service->getDevices().size(), size_t(2));
    fixture.service->requestCapabilities(office);
    fixture.service->requestCapabilities(glass);
    QTRY_VERIFY(fixture.service->getCapabilities(office) && fixture.service->getCapabilities(glass));
    QCOMPARE(fixture.service->getCapabilities(office)->error.kind, Kind::DeviceNotFound);
    QVERIFY(!fixture.service->getCapabilities(glass)->error.isError());
    QCOMPARE(fixture.service->getCapabilities(glass)->capabilities, TestScannerBackend::createGlassCapabilities());

    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(scanId != 0);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::DeviceNotFound);
}

void ScannerTest::capabilitiesAreAskedOnce()
{
    ScannerFixture fixture;
    const QString office = QString::fromLatin1(TestScannerBackend::OFFICE_ID);
    QSignalSpy spy(fixture.service.get(), &pdf::PDFScannerService::capabilitiesChanged);
    fixture.service->requestCapabilities(office);
    fixture.service->requestCapabilities(office);
    QTRY_COMPARE(spy.size(), 1);
    QCOMPARE(spy.front().front().toString(), office);
    fixture.service->requestCapabilities(office);
    QTest::qWait(20);
    QCOMPARE(spy.size(), 1);

    // A search forgets them: the scanner may have another feeder now
    QVERIFY(fixture.service->refreshDevices());
    QTRY_VERIFY(fixture.service->isSearched());
    QVERIFY(!fixture.service->getCapabilities(office));

    // A scanner, which offers nothing usable, is an error, not an empty menu
    fixture.backend->setCapabilities(office, pdf::PDFScannerCapabilities());
    fixture.service->requestCapabilities(office);
    QTRY_VERIFY(fixture.service->getCapabilities(office));
    QCOMPARE(fixture.service->getCapabilities(office)->error.kind, Kind::NeedsOwnProgram);
}

void ScannerTest::unavailable()
{
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setAvailability(pdf::PDFScannerError(Kind::LibraryMissing));
    ScannerFixture fixture(ScannerFixture::createLimits(), scanner);
    QVERIFY(!fixture.service->isAvailable());
    QCOMPARE(fixture.service->getUnavailability().kind, Kind::LibraryMissing);
    QVERIFY(!fixture.service->refreshDevices());
    const pdf::PDFScannerService::StartResult result = fixture.service->startScan(fixture.createRequest(pdf::PDFScanSource::Flatbed));
    QCOMPARE(result.scanId, quint64(0));
    QCOMPARE(result.refusal, Refusal::Unavailable);
    QCOMPARE(scanner->getSearchCount(), 0);
}

void ScannerTest::libraryInstalledLater()
{
    // Try Again after the library of the scanners was installed: no restart of the application
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setAvailability(pdf::PDFScannerError(Kind::LibraryMissing));
    ScannerFixture fixture(ScannerFixture::createLimits(), scanner);
    QSignalSpy changedSpy(fixture.service.get(), &pdf::PDFScannerService::devicesChanged);
    QVERIFY(!fixture.service->refreshDevices());
    QCOMPARE(changedSpy.size(), 0);
    QCOMPARE(fixture.service->getUnavailability().kind, Kind::LibraryMissing);

    scanner->setAvailability(pdf::PDFScannerError());
    QVERIFY(fixture.service->refreshDevices());
    QVERIFY(fixture.service->isAvailable());
    QCOMPARE(changedSpy.size(), 1);
    QTRY_COMPARE(fixture.service->getDevices().size(), size_t(2));
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
}

void ScannerTest::refreshPossible()
{
    // canRefreshDevices is what refreshDevices does: a free scanner, a running search, a scan beside it, the library which
    // is missing, a build without scanners, the end
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setSearchConcurrent(false);
    ScannerFixture fixture(ScannerFixture::createLimits(), scanner);
    QVERIFY(fixture.service->canRefreshDevices());
    scanner->holdSearch();
    QVERIFY(fixture.service->refreshDevices());
    QVERIFY(fixture.service->canRefreshDevices());
    QVERIFY(fixture.service->refreshDevices());
    scanner->releaseSearch();
    QTRY_VERIFY(!fixture.service->isSearching());

    // SANE does not search beside a scan; busyChanged says, when it can again
    std::vector<bool> answers;
    connect(fixture.service.get(), &pdf::PDFScannerService::busyChanged, this, [&]() { answers.push_back(fixture.service->canRefreshDevices()); });
    scanner->holdPages();
    QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed) != 0);
    QVERIFY(!fixture.service->canRefreshDevices());
    QVERIFY(!fixture.service->refreshDevices());
    scanner->releasePages();
    QTRY_COMPARE(answers.size(), size_t(2));
    QCOMPARE(answers, (std::vector<bool>{ false, true }));
    QVERIFY(fixture.service->refreshDevices());
    QTRY_VERIFY(!fixture.service->isSearching());
    fixture.service->shutDown();
    QVERIFY(!fixture.service->canRefreshDevices());
    QVERIFY(!fixture.service->refreshDevices());

    // Windows does
    ScannerFixture concurrentFixture;
    concurrentFixture.backend->holdPages();
    QVERIFY(concurrentFixture.start(pdf::PDFScanSource::Flatbed) != 0);
    QVERIFY(concurrentFixture.service->canRefreshDevices());
    QVERIFY(concurrentFixture.service->refreshDevices());
    concurrentFixture.backend->releasePages();

    for (const Kind kind : { Kind::LibraryMissing, Kind::NotAvailable })
    {
        std::shared_ptr<TestScannerBackend> missingScanner = TestScannerBackend::createStandard();
        missingScanner->setAvailability(pdf::PDFScannerError(kind));
        ScannerFixture missingFixture(ScannerFixture::createLimits(), missingScanner);
        QCOMPARE(missingFixture.service->canRefreshDevices(), kind == Kind::LibraryMissing);
        missingScanner->setAvailability(pdf::PDFScannerError());
        QCOMPARE(missingFixture.service->refreshDevices(), kind == Kind::LibraryMissing);
    }
}

void ScannerTest::feederBatch_data()
{
    QTest::addColumn<pdf::PDFScanSource>("source");
    QTest::addColumn<pdf::PDFScanMode>("mode");
    QTest::addColumn<pdf::PDFScannedRawPage::Format>("format");
    QTest::addColumn<std::vector<int>>("numbers");

    using Source = pdf::PDFScanSource;
    using Mode = pdf::PDFScanMode;
    using Format = pdf::PDFScannedRawPage::Format;
    QTest::newRow("one side, BMP") << Source::Feeder << Mode::Color << Format::Bmp << std::vector<int>{ 1, 2, 3 };
    QTest::newRow("both sides, BMP") << Source::FeederBothSides << Mode::Color << Format::Bmp << std::vector<int>{ 1, 2, 3, 4, 5, 6 };
    QTest::newRow("gray, rows") << Source::Feeder << Mode::Grayscale << Format::Rows << std::vector<int>{ 1, 2, 3 };
    QTest::newRow("black and white, rows") << Source::Feeder << Mode::BlackAndWhite << Format::Rows << std::vector<int>{ 1, 2, 3 };
    QTest::newRow("black and white, BMP") << Source::Feeder << Mode::BlackAndWhite << Format::Bmp << std::vector<int>{ 1, 2, 3 };
    QTest::newRow("color, rows") << Source::Feeder << Mode::Color << Format::Rows << std::vector<int>{ 1, 2, 3 };
}

void ScannerTest::feederBatch()
{
    // Three sheets until the feeder is empty: that is the normal end, every page comes once and in its order
    QFETCH(pdf::PDFScanSource, source);
    QFETCH(pdf::PDFScanMode, mode);
    QFETCH(pdf::PDFScannedRawPage::Format, format);
    QFETCH(std::vector<int>, numbers);
    ScannerFixture fixture;
    fixture.backend->setFormat(format);
    pdf::PDFScanRequest request = fixture.createRequest(source);
    request.settings.mode = mode;

    std::vector<pdf::PDFScannedPage> pages;
    int finishedCount = 0;
    connect(fixture.service.get(), &pdf::PDFScannerService::scanChanged, this, [&](quint64 scanId)
    {
        QCOMPARE(finishedCount, 0);
        for (const pdf::PDFScannedPage& page : fixture.service->takePages(scanId))
        {
            pages.push_back(page);
        }
    });
    connect(fixture.service.get(), &pdf::PDFScannerService::scanFinished, this, [&](quint64) { ++finishedCount; });
    const quint64 scanId = fixture.service->startScan(request).scanId;
    QVERIFY(scanId != 0);
    QTRY_COMPARE(finishedCount, 1);

    const pdf::PDFScanSnapshot snapshot = fixture.service->getScan(scanId);
    QCOMPARE(snapshot.state, State::Finished);
    QCOMPARE(snapshot.error.kind, Kind::None);
    QVERIFY(!snapshot.isStopped);
    QCOMPARE(snapshot.pageCount, int(numbers.size()));
    QCOMPARE(ScannerFixture::getNumbers(pages), numbers);
    for (const pdf::PDFScannedPage& page : pages)
    {
        // 40 x 60 mm at 75 dpi
        QCOMPARE(page.getPixelSize(), QSize(118, 177));
        QCOMPARE(page.getResolutionX(), 75.0);
        QCOMPARE(int(page.getColor()), int(mode));
        QVERIFY(page.getCodedSize() > 0);
    }
    QCOMPARE(fixture.backend->getViolations(), QStringList());
}

void ScannerTest::sheetCount()
{
    // Two sheets from both sides are four pages, the third sheet stays in the feeder
    ScannerFixture fixture;
    pdf::PDFScanRequest request = fixture.createRequest(pdf::PDFScanSource::FeederBothSides);
    request.settings.sheetCount = 2;
    const quint64 scanId = fixture.service->startScan(request).scanId;
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 4);
    QCOMPARE(fixture.backend->getFeederSheetCount(), 1);
}

void ScannerTest::glassHasOnePage()
{
    ScannerFixture fixture;
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(scanId)), std::vector<int>{ 1 });
    QVERIFY(fixture.service->takePages(scanId).empty());
    fixture.service->releaseScan(scanId);
    QCOMPARE(fixture.service->getScan(scanId).state, State::None);
}

void ScannerTest::errorKeepsPages_data()
{
    QTest::addColumn<pdf::PDFScannerError::Kind>("kind");
    QTest::newRow("jam") << Kind::PaperJam;
    QTest::newRow("cover open") << Kind::CoverOpen;
    QTest::newRow("two sheets at once") << Kind::MultipleFeed;
    QTest::newRow("unplugged") << Kind::DeviceNotFound;
    QTest::newRow("another program") << Kind::Busy;
    QTest::newRow("needs its own program") << Kind::NeedsOwnProgram;
}

void ScannerTest::errorKeepsPages()
{
    // Plan 7: the pages before the error stay, the scan ends once with the error, and it is not repeated by itself (a
    // busy scanner neither, when it has worked already)
    QFETCH(pdf::PDFScannerError::Kind, kind);
    ScannerFixture fixture;
    fixture.backend->setError(3, kind);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QVERIFY(fixture.waitForEnd(scanId));
    const pdf::PDFScanSnapshot snapshot = fixture.service->getScan(scanId);
    QCOMPARE(snapshot.error.kind, kind);
    QCOMPARE(snapshot.pageCount, 2);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(scanId)), (std::vector<int>{ 1, 2 }));
    QCOMPARE(fixture.backend->getScanCount(), 1);
}

void ScannerTest::emptyFeeder()
{
    ScannerFixture fixture;
    fixture.backend->setFeederSheetCount(0);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::FeederEmpty);
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 0);
}

void ScannerTest::pageOtherThanItsSetting()
{
    // The try-out on a scanner: 2480 pixels asked, 2479 delivered - the page is what its header says
    ScannerFixture fixture;
    fixture.backend->setSizeDifference(QSize(-1, -2));
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    const std::vector<pdf::PDFScannedPage> pages = fixture.service->takePages(scanId);
    QCOMPARE(pages.size(), size_t(1));
    QCOMPARE(pages.front().getPixelSize(), QSize(117, 175));
}

void ScannerTest::damagedPage_data()
{
    QTest::addColumn<pdf::PDFScannedRawPage::Format>("format");
    QTest::addColumn<int>("damage");
    using Format = pdf::PDFScannedRawPage::Format;
    using Damage = TestScannerBackend::Damage;
    QTest::newRow("empty BMP") << Format::Bmp << int(Damage::Empty);
    QTest::newRow("empty rows") << Format::Rows << int(Damage::Empty);
    QTest::newRow("half of the rows") << Format::Rows << int(Damage::Half);
}

void ScannerTest::damagedPage()
{
    // A page, which is no page, ends the scan with its error; the page before it stays
    QFETCH(pdf::PDFScannedRawPage::Format, format);
    QFETCH(int, damage);
    ScannerFixture fixture;
    fixture.backend->setFormat(format);
    fixture.backend->setDamagedPage(2, TestScannerBackend::Damage(damage));
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::InvalidPage);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(scanId)), std::vector<int>{ 1 });
}

void ScannerTest::tooLargePage()
{
    // The page is over the limits of a page, all its data came: trying again would only repeat it, so it has its own error
    ScannerFixture fixture;
    fixture.backend->setDamagedPage(2, TestScannerBackend::Damage::TooLarge);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::PageTooLarge);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(scanId)), std::vector<int>{ 1 });
}

void ScannerTest::stopInTheMiddle()
{
    // Stop during the second page: the first one stays, a stop is no error, the driver is asked to stop
    ScannerFixture fixture;
    fixture.backend->holdPages();
    fixture.backend->letPages(1);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QTRY_COMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QVERIFY(fixture.backend->waitForGate());
    QCOMPARE(fixture.service->getScan(scanId).state, State::Scanning);
    QCOMPARE(fixture.service->getScan(scanId).percentage, 10);
    QSignalSpy finishedSpy(fixture.service.get(), &pdf::PDFScannerService::scanFinished);
    fixture.service->stopScan(scanId);
    QVERIFY(fixture.service->getScan(scanId).state == State::Stopping || fixture.service->getScan(scanId).state == State::Finished);
    QTRY_COMPARE(finishedSpy.size(), 1);
    const pdf::PDFScanSnapshot snapshot = fixture.service->getScan(scanId);
    QVERIFY(snapshot.isStopped);
    QCOMPARE(snapshot.error.kind, Kind::None);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(scanId)), std::vector<int>{ 1 });
    QVERIFY(fixture.backend->waitForCancelCall());
    QCOMPARE(fixture.backend->getCancelCount(), 1);

    // A second stop is nothing
    fixture.service->stopScan(scanId);
    fixture.service->shutDown();
    QCOMPARE(fixture.backend->getCancelCount(), 1);
    QCOMPARE(fixture.backend->getViolations(), QStringList());
}

void ScannerTest::pageAfterStopIsDropped()
{
    // Plan 7: a driver, which does not hear the stop, finishes its sheet - the page is not taken any more
    ScannerFixture fixture;
    fixture.backend->setCancelIgnored(true);
    fixture.backend->holdPages();
    fixture.backend->letPages(1);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QTRY_COMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QVERIFY(fixture.backend->waitForGate());
    fixture.service->stopScan(scanId);
    QVERIFY(fixture.backend->waitForCancelCall());
    QCOMPARE(fixture.service->getScan(scanId).state, State::Stopping);
    fixture.backend->releasePages();
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(scanId)), std::vector<int>{ 1 });
}

void ScannerTest::stopDoesNotWaitForDriver()
{
    // A network scanner, which has lost its scan: the driver hears the stop only after its own limit. The scan ends for the
    // user after a moment with the pages, which it has; the next one waits for the driver and then it scans.
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.stopTime = 40;
    ScannerFixture fixture(limits);
    fixture.backend->setHanging(true);
    fixture.backend->setCancelIgnored(true);
    const quint64 firstId = fixture.start(pdf::PDFScanSource::Feeder);
    QTRY_COMPARE(fixture.service->getScan(firstId).pageCount, 1);
    QVERIFY(fixture.backend->waitForGate());
    QSignalSpy finishedSpy(fixture.service.get(), &pdf::PDFScannerService::scanFinished);
    fixture.service->stopScan(firstId);
    QVERIFY(fixture.waitForEnd(firstId));
    QTRY_COMPARE(finishedSpy.size(), 1);
    QVERIFY(fixture.service->getScan(firstId).isStopped);
    QCOMPARE(fixture.service->getScan(firstId).error.kind, Kind::None);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(firstId)), std::vector<int>{ 1 });
    QTRY_VERIFY(!fixture.service->isInUse());

    const quint64 secondId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(secondId != 0);
    QTest::qWait(30);
    QCOMPARE(fixture.service->getScan(secondId).state, State::Waiting);
    QCOMPARE(fixture.backend->getScanCount(), 1);

    // The driver goes on with its sheets and tells its progress: the ended scan stays as it is
    fixture.backend->releaseHanging();
    QVERIFY(fixture.waitForEnd(secondId));
    QCOMPARE(fixture.service->getScan(secondId).pageCount, 1);
    QCOMPARE(fixture.service->getScan(secondId).error.kind, Kind::None);
    QCOMPARE(fixture.service->getScan(firstId).state, State::Finished);
    QCOMPARE(fixture.service->getScan(firstId).pageCount, 1);
    QVERIFY(fixture.service->takePages(firstId).empty());
    QTRY_COMPARE(finishedSpy.size(), 2);
    fixture.service->shutDown();
    QCOMPARE(fixture.backend->getViolations(), QStringList());
}

void ScannerTest::notResponding_data()
{
    QTest::addColumn<bool>("isPreview");
    QTest::newRow("scan") << false;
    QTest::newRow("preview") << true;
}

void ScannerTest::notResponding()
{
    QFETCH(bool, isPreview);

    // No message for the limit: it is said, the scan still goes on and may end well (slow scanners exist)
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    (isPreview ? limits.previewNotRespondingTime : limits.notRespondingTime) = 50;
    (isPreview ? limits.notRespondingTime : limits.previewNotRespondingTime) = 600000;
    ScannerFixture fixture(limits);
    fixture.backend->setHanging(false);
    pdf::PDFScanRequest request = fixture.createRequest(pdf::PDFScanSource::Flatbed);
    request.isPreview = isPreview;
    const quint64 scanId = fixture.service->startScan(request).scanId;
    QVERIFY(fixture.backend->waitForGate());
    QTRY_VERIFY(!fixture.service->getScan(scanId).isResponding);
    QCOMPARE(fixture.service->getScan(scanId).state, State::Scanning);
    fixture.backend->releaseHanging();
    QVERIFY(fixture.waitForEnd(scanId));
    QVERIFY(fixture.service->getScan(scanId).isResponding);
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
}

void ScannerTest::busyIsTriedAgain()
{
    // The scanner moves for some seconds after a stop: the next scan asks again and nobody hears about it
    ScannerFixture fixture;
    fixture.backend->setBusyCount(2);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::None);
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QCOMPARE(fixture.backend->getScanCount(), 3);
}

void ScannerTest::busyForever()
{
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryTime = 60;
    ScannerFixture fixture(limits);
    fixture.backend->setBusyCount(1000000);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::Busy);
    QVERIFY(fixture.backend->getScanCount() > 1);
}

/// A scanner, which says each time, that it is alive, and then that it is busy
class BusyScannerBackend : public TestScannerBackend
{
public:
    virtual pdf::PDFScannerError scan(const pdf::PDFScanRequest&, pdf::PDFScannedPageReceiver* receiver) override
    {
        receiver->setProgress(-1);
        ++count;
        QThread::msleep(5);
        return pdf::PDFScannerError(Kind::Busy);
    }

    std::atomic<int> count = 0;
};

void ScannerTest::busyScannerStaysWaiting()
{
    // Each question to a busy scanner gives a sign of life; the state must not go from Waiting to Scanning and back
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryTime = 300;
    limits.busyRetryInterval = 5;
    std::shared_ptr<BusyScannerBackend> scanner = std::make_shared<BusyScannerBackend>();
    ScannerFixture fixture(limits, scanner);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    std::vector<State> states;
    QVERIFY(QTest::qWaitFor([&]()
    {
        const State state = fixture.service->getScan(scanId).state;
        if (states.empty() || states.back() != state)
        {
            states.push_back(state);
        }
        QThread::msleep(1);
        return state == State::Finished;
    }, 30000));
    QVERIFY(scanner->count > 3);

    // It is Scanning only during the first question, whose answer nobody knows
    QVERIFY(std::count(states.cbegin(), states.cend(), State::Scanning) <= 1);
    QCOMPARE(states[states.size() - 2], State::Waiting);
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::Busy);
}

void ScannerTest::warmUpIsWaitedFor_data()
{
    QTest::addColumn<bool>("isAtOpening");
    QTest::newRow("at the opening") << true;
    QTest::newRow("before the page") << false;
}

void ScannerTest::warmUpIsWaitedFor()
{
    // The lamp needs longer than a busy scanner is waited for: it is no error
    QFETCH(bool, isAtOpening);
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryTime = 0;
    limits.busyRetryInterval = 10;
    ScannerFixture fixture(limits);
    fixture.backend->setWarmUpCount(20, isAtOpening);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QTRY_COMPARE(fixture.service->getScan(scanId).state, State::Waiting);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::None);
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QCOMPARE(fixture.backend->getScanCount(), isAtOpening ? 21 : 1);
}

void ScannerTest::warmUpBetweenPages()
{
    // The lamp was turned off to save energy, while the feeder took the next sheet: the scan goes on, no page twice. The
    // time of the page before does not count.
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.warmUpTime = 1000;
    ScannerFixture fixture(limits);
    fixture.backend->setWarmUpCount(1, false);
    fixture.backend->holdPages();
    fixture.backend->letPages(1);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QTRY_COMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QVERIFY(fixture.backend->waitForGate());
    QTest::qWait(1100);
    fixture.backend->setWarmUpCount(3, false);
    fixture.backend->releasePages();
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::None);
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(scanId)), (std::vector<int>{ 1, 2, 3 }));
    QCOMPARE(fixture.backend->getScanCount(), 1);
    QCOMPARE(fixture.backend->getWarmUpCount(), 0);
}

void ScannerTest::warmUpHasItsLimit_data()
{
    warmUpIsWaitedFor_data();
}

void ScannerTest::warmUpHasItsLimit()
{
    // Nobody else holds the scanner, so it is not told as busy
    QFETCH(bool, isAtOpening);
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryTime = 600000;
    limits.warmUpTime = 60;
    ScannerFixture fixture(limits);
    fixture.backend->setWarmUpCount(1000000, isAtOpening);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::WarmingUp);
    QVERIFY(fixture.backend->getWarmUpCount() < 999999);
}

void ScannerTest::warmUpIsStoppedAtOnce_data()
{
    warmUpIsWaitedFor_data();
}

void ScannerTest::warmUpIsStoppedAtOnce()
{
    // The next question to the scanner would come in ten minutes: the stop does not wait for it
    QFETCH(bool, isAtOpening);
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryInterval = 600000;
    ScannerFixture fixture(limits);
    fixture.backend->setWarmUpCount(1, isAtOpening);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QTRY_COMPARE(fixture.backend->getWarmUpCount(), 0);
    QTRY_COMPARE(fixture.service->getScan(scanId).state, State::Waiting);
    fixture.service->stopScan(scanId);
    QVERIFY(fixture.waitForEnd(scanId));
    QVERIFY(fixture.service->getScan(scanId).isStopped);
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::None);
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 0);
}

void ScannerTest::twoUsers()
{
    // One scan at a time: the second user gets the answer at once and hears, when the scanner is free
    ScannerFixture fixture;
    QSignalSpy busySpy(fixture.service.get(), &pdf::PDFScannerService::busyChanged);
    fixture.backend->holdPages();
    const quint64 firstId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(firstId != 0);
    QVERIFY(fixture.service->isInUse());
    QCOMPARE(busySpy.size(), 1);
    const pdf::PDFScannerService::StartResult refused = fixture.service->startScan(fixture.createRequest(pdf::PDFScanSource::Flatbed));
    QCOMPARE(refused.scanId, quint64(0));
    QCOMPARE(refused.refusal, Refusal::InUse);

    fixture.backend->releasePages();
    QTRY_COMPARE(busySpy.size(), 2);
    QVERIFY(!fixture.service->isInUse());

    // The first user has not read its pages yet; the second one scans meanwhile and does not get them
    const quint64 secondId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(secondId != 0 && secondId != firstId);
    QVERIFY(fixture.waitForEnd(secondId));
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(secondId)), std::vector<int>{ 2 });
    QCOMPARE(ScannerFixture::getNumbers(fixture.service->takePages(firstId)), std::vector<int>{ 1 });
}

void ScannerTest::releaseNeverWaits()
{
    // The tool closes while the driver hangs: the release returns at once and nothing of the scan is heard any more.
    // The next scan waits for the driver and then runs.
    ScannerFixture fixture;
    fixture.backend->setHanging(false);
    const quint64 firstId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.backend->waitForGate());
    QElapsedTimer timer;
    timer.start();
    fixture.service->releaseScan(firstId);
    QVERIFY(timer.elapsed() < 1000);
    QVERIFY(!fixture.service->isInUse());
    QCOMPARE(fixture.service->getScan(firstId).state, State::None);
    QVERIFY(fixture.backend->waitForCancelCall());      // The driver is told: the scanner does not go on for nobody

    std::vector<quint64> heard;
    connect(fixture.service.get(), &pdf::PDFScannerService::scanChanged, this, [&heard](quint64 scanId) { heard.push_back(scanId); });
    connect(fixture.service.get(), &pdf::PDFScannerService::scanFinished, this, [&heard](quint64 scanId) { heard.push_back(scanId); });
    const quint64 secondId = fixture.start(pdf::PDFScanSource::Flatbed);
    QCOMPARE(fixture.service->getScan(secondId).state, State::Waiting);
    QCOMPARE(fixture.backend->getScanCount(), 1);
    fixture.backend->releaseHanging();
    QVERIFY(fixture.waitForEnd(secondId));
    QTRY_VERIFY(!heard.empty() && !fixture.service->isInUse());
    QVERIFY(std::find(heard.cbegin(), heard.cend(), firstId) == heard.cend());
    QCOMPARE(fixture.service->getScan(secondId).pageCount, 1);
    QCOMPARE(fixture.backend->getViolations(), QStringList());
}

void ScannerTest::nextScanGivesUp()
{
    // The driver of the released scan never returns: the next scan says after the limit, that the scanner is busy
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.totalWaitTime = 60;
    ScannerFixture fixture(limits);
    fixture.backend->setHanging(false);
    const quint64 firstId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.backend->waitForGate());
    fixture.service->releaseScan(firstId);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::Busy);

    // The driver returns later: the scan, which has ended, does not begin after all
    fixture.backend->releaseHanging();
    fixture.service->shutDown();
    QCOMPARE(fixture.backend->getScanCount(), 1);
}

void ScannerTest::busyTimeBeginsWithTheScan()
{
    // The tool was closed during a scan and opened again: the driver returns only after the time for a busy scanner, and
    // the scanner still goes back then. The time begins, when the thread has the scan.
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryTime = 200;
    ScannerFixture fixture(limits);
    fixture.backend->setHanging(false);
    const quint64 firstId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.backend->waitForGate());
    fixture.service->releaseScan(firstId);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QTest::qWait(300);
    QCOMPARE(fixture.service->getScan(scanId).state, State::Waiting);
    fixture.backend->setBusyCount(3);
    fixture.backend->releaseHanging();
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::None);
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
}

void ScannerTest::totalWaitHasItsLimit()
{
    // The retries of a busy scanner do not go over the limit of the whole wait
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryTime = 600000;
    limits.totalWaitTime = 60;
    ScannerFixture fixture(limits);
    fixture.backend->setBusyCount(100000000);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::Busy);
}

void ScannerTest::scanBehindSearch()
{
    // Reload devices, then Scan: SANE has one thread, and the search of the network takes longer than a busy scanner is
    // waited for
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setSearchConcurrent(false);
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.busyRetryTime = 50;
    ScannerFixture fixture(limits, scanner);
    scanner->holdSearch();
    QVERIFY(fixture.service->refreshDevices());
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(scanId != 0);
    QTest::qWait(150);
    QCOMPARE(fixture.service->getScan(scanId).state, State::Waiting);
    scanner->releaseSearch();
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::None);
    QCOMPARE(fixture.service->getScan(scanId).pageCount, 1);
}

void ScannerTest::searchWithoutEnd()
{
    // The search never ends: no other program holds the scanner, the drivers do not answer
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setSearchConcurrent(false);
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.totalWaitTime = 60;
    ScannerFixture fixture(limits, scanner);
    scanner->holdSearch();
    QVERIFY(fixture.service->refreshDevices());
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.service->getScan(scanId).error.kind, Kind::NotResponding);
    scanner->releaseSearch();
    fixture.service->shutDown();
    QCOMPARE(scanner->getScanCount(), 0);
}

void ScannerTest::stopBehindSearch()
{
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setSearchConcurrent(false);
    ScannerFixture fixture(ScannerFixture::createLimits(), scanner);
    scanner->holdSearch();
    QVERIFY(fixture.service->refreshDevices());
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    fixture.service->stopScan(scanId);
    QCOMPARE(fixture.service->getScan(scanId).state, State::Finished);
    QVERIFY(fixture.service->getScan(scanId).isStopped);
    scanner->releaseSearch();
    fixture.service->shutDown();
    QCOMPARE(scanner->getScanCount(), 0);
}

void ScannerTest::lateCancelDoesNotStopNextScan()
{
    // The call, which stops the driver, takes longer than the scan: the next scan begins only after it
    ScannerFixture fixture;
    fixture.backend->holdCancel();
    fixture.backend->holdPages();
    const quint64 firstId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(fixture.backend->waitForGate());

    // The driver itself does not hear the stop yet, so the call reaches it while the scan runs
    fixture.backend->setCancelIgnored(true);
    fixture.service->stopScan(firstId);
    QVERIFY(fixture.backend->waitForCancelCall());
    fixture.backend->setCancelIgnored(false);
    fixture.backend->releasePages();
    QVERIFY(fixture.waitForEnd(firstId));
    QTRY_VERIFY(!fixture.service->isInUse());
    const quint64 secondId = fixture.start(pdf::PDFScanSource::Flatbed);
    QTest::qWait(30);
    QCOMPARE(fixture.backend->getScanCount(), 1);
    QCOMPARE(fixture.service->getScan(secondId).state, State::Waiting);
    fixture.backend->releaseCancel();
    QVERIFY(fixture.waitForEnd(secondId));
    QCOMPARE(fixture.service->getScan(secondId).pageCount, 1);
    QCOMPARE(fixture.backend->getScanCount(), 2);
}

void ScannerTest::filesOfReleasedScan()
{
    // The files of the pages live as long as their pages; those of a released scan go with it
    ScannerFixture fixture;
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QVERIFY(fixture.waitForEnd(scanId));
    QCOMPARE(fixture.getFileCount(), 3);
    std::vector<pdf::PDFScannedPage> pages = fixture.service->takePages(scanId);
    fixture.service->releaseScan(scanId);
    QTRY_COMPARE(fixture.getFileCount(), 3);
    pages.pop_back();
    QCOMPARE(fixture.getFileCount(), 2);
    pages.clear();
    QCOMPARE(fixture.getFileCount(), 0);

    fixture.backend->setFeederSheetCount(2);
    const quint64 droppedId = fixture.start(pdf::PDFScanSource::Feeder);
    QVERIFY(fixture.waitForEnd(droppedId));
    QCOMPARE(fixture.getFileCount(), 2);
    fixture.service->releaseScan(droppedId);
    fixture.service->shutDown();
    QCOMPARE(fixture.getFileCount(), 0);
}

void ScannerTest::searchNotBesideScan()
{
    // SANE has one thread for everything: the search and the questions run in the scan thread and never beside a scan
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setSearchConcurrent(false);
    ScannerFixture fixture(ScannerFixture::createLimits(), scanner);
    QVERIFY(fixture.service->refreshDevices());
    QTRY_VERIFY(fixture.service->isSearched());
    scanner->holdPages();
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Flatbed);
    QVERIFY(scanner->waitForGate());
    QVERIFY(!fixture.service->refreshDevices());
    QVERIFY(!fixture.service->isSearching());
    scanner->releasePages();
    QVERIFY(fixture.waitForEnd(scanId));
    QTRY_VERIFY(!fixture.service->isInUse());
    QVERIFY(fixture.service->refreshDevices());
    QTRY_VERIFY(!fixture.service->isSearching());
    fixture.service->shutDown();
    QCOMPARE(scanner->getSearchCount(), 2);
    QCOMPARE(scanner->getViolations(), QStringList());
}

void ScannerTest::endStopsScan()
{
    // The application ends during a scan: the driver hears the stop, its thread ends, nothing is left behind and no
    // signal comes
    ScannerFixture fixture;
    const int abandonedCount = pdf::PDFScannerService::getAbandonedThreadCount();
    fixture.backend->holdPages();
    QVERIFY(fixture.start(pdf::PDFScanSource::Feeder) != 0);
    QVERIFY(fixture.backend->waitForGate());
    QSignalSpy finishedSpy(fixture.service.get(), &pdf::PDFScannerService::scanFinished);
    QSignalSpy busySpy(fixture.service.get(), &pdf::PDFScannerService::busyChanged);
    fixture.service->shutDown();
    QVERIFY(fixture.service->isShutDown());
    QCOMPARE(pdf::PDFScannerService::getAbandonedThreadCount(), abandonedCount);
    QCOMPARE(fixture.backend->getCancelCount(), 1);

    // Only the fixture and the service have the backend, no thread
    QCOMPARE(fixture.backend.use_count(), 2L);
    QCOMPARE(fixture.service->startScan(fixture.createRequest(pdf::PDFScanSource::Flatbed)).refusal, Refusal::Unavailable);
    QVERIFY(!fixture.service->refreshDevices());
    QTest::qWait(20);
    QCOMPARE(finishedSpy.size(), 0);
    QCOMPARE(busySpy.size(), 0);
    QCOMPARE(fixture.backend->getViolations(), QStringList());
}

void ScannerTest::endWithHangingDriver()
{
    // A driver, which never returns: the end waits for its limit, not longer, and leaves one thread behind. When the
    // driver returns after all, the thread ends and gives the backend back - it needs nothing of the service.
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.endTimeout = 150;
    ScannerFixture fixture(limits);
    const int abandonedCount = pdf::PDFScannerService::getAbandonedThreadCount();
    fixture.backend->setHanging(true);
    const quint64 scanId = fixture.start(pdf::PDFScanSource::Feeder);
    QTRY_COMPARE(fixture.service->getScan(scanId).pageCount, 1);
    QVERIFY(fixture.backend->waitForGate());
    QElapsedTimer timer;
    timer.start();
    fixture.service.reset();
    const qint64 elapsed = timer.elapsed();
    QVERIFY2(elapsed >= 140, qPrintable(QString::number(elapsed)));
    QVERIFY2(elapsed < 5000, qPrintable(QString::number(elapsed)));
    QCOMPARE(pdf::PDFScannerService::getAbandonedThreadCount(), abandonedCount + 1);
    QVERIFY(fixture.backend.use_count() > 1);

    fixture.backend->releaseHanging();
    QTRY_COMPARE(fixture.backend.use_count(), 1L);
    QCOMPARE(fixture.getFileCount(), 0);
}

void ScannerTest::endDuringSearch()
{
    // The search of a sleeping scanner of the network takes a minute: the end does not wait for it either
    pdf::PDFScannerServiceLimits limits = ScannerFixture::createLimits();
    limits.endTimeout = 50;
    ScannerFixture fixture(limits);
    fixture.backend->holdSearch();
    QVERIFY(fixture.service->refreshDevices());
    QTRY_COMPARE(fixture.backend->getSearchCount(), 1);
    QElapsedTimer timer;
    timer.start();
    fixture.service->shutDown();
    QVERIFY(timer.elapsed() < 5000);
    fixture.backend->releaseSearch();
    QTRY_COMPARE(fixture.backend.use_count(), 2L);
    fixture.service.reset();
    QCOMPARE(fixture.backend.use_count(), 1L);
}

void ScannerTest::serviceDeletedBySlot()
{
    // A slot may delete the service (the application ends): nothing of it is used after the signal
    for (int i = 0; i < 3; ++i)
    {
        ScannerFixture fixture;
        int signalCount = 0;
        QObject receiver;
        const auto deleteService = [&]()
        {
            ++signalCount;
            fixture.service.reset();
        };
        switch (i)
        {
            case 0:
                connect(fixture.service.get(), &pdf::PDFScannerService::scanChanged, &receiver, deleteService);
                break;
            case 1:
                connect(fixture.service.get(), &pdf::PDFScannerService::scanFinished, &receiver, deleteService);
                break;
            default:
                connect(fixture.service.get(), &pdf::PDFScannerService::capabilitiesChanged, &receiver, deleteService);
                break;
        }
        fixture.service->requestCapabilities(QString::fromLatin1(TestScannerBackend::OFFICE_ID));
        QVERIFY(fixture.start(pdf::PDFScanSource::Flatbed) != 0);
        QTRY_VERIFY(!fixture.service);
        QCOMPARE(signalCount, 1);
        QCOMPARE(fixture.backend.use_count(), 1L);
    }
}

QTEST_MAIN(ScannerTest)

#include "tst_scannertest.moc"
