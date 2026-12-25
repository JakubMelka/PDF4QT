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

#ifndef TESTSCANNERBACKEND_H
#define TESTSCANNERBACKEND_H

#include "pdfscannerbackend.h"

#include <QImage>
#include <QMutex>
#include <QStringList>
#include <QWaitCondition>

#include <map>
#include <memory>
#include <set>
#include <vector>

class QThread;

/// THE FAKE SCANNER of every test of Scan to PDF (GUI_overhaul/newapp_tools_scan.md 9.1): the backend of
/// PDFScannerService without a system, a driver and a wait. No test looks for a real scanner.
///
/// It is set before a scan and may be changed while it runs, from the thread of the test; the functions of the backend
/// come from the threads of the service, everything is under one lock. NO SLEEP IN A TEST: where a driver takes its
/// time, the fake one waits at a gate, which the test opens (holdSearch / releaseSearch, holdPages / letPages,
/// setHanging / releaseHanging). A held scan still hears the stop, a hanging one does not.
///
/// It also checks the rules of PDFScannerBackend on the side of the service (getViolations: the thread of each call,
/// initializeThread before anything, one scan at a time, cancel only during a scan). A test, which ends, looks there.
class TestScannerBackend : public pdf::PDFScannerBackend
{
public:
    static constexpr const char* GLASS_ID = "fake:glass";       ///< The scanner of createStandard with a glass only
    static constexpr const char* OFFICE_ID = "fake:office";     ///< ... with a glass and a feeder for both sides

    /// The empty scanner: no device (a computer without a scanner)
    TestScannerBackend();
    virtual ~TestScannerBackend() override;

    static std::shared_ptr<TestScannerBackend> createEmpty();

    /// "Office scanner A4" (glass 216 x 297 mm with a preview; feeder, both sides 216 x 356 mm, 75 to 300 dpi) and
    /// "Glass scanner" (75 to 1200 dpi, no black and white mode)
    static std::shared_ptr<TestScannerBackend> createStandard();

    // ------------------------------------------------------------------ the settings of the test

    void setAvailability(const pdf::PDFScannerError& error);
    void setSearchConcurrent(bool isConcurrent);
    void setDevices(const std::vector<pdf::PDFScannerDevice>& devices);
    void setListError(const pdf::PDFScannerError& error);
    void setCapabilities(const QString& deviceId, const pdf::PDFScannerCapabilities& capabilities);

    /// The device stays in the list, but it does not exist any more: its capabilities and its scan give DeviceNotFound
    void setVanished(const QString& deviceId, bool isVanished);

    /// Sheets in the feeder; a scan takes them out (0 = an empty feeder)
    void setFeederSheetCount(int count);
    int getFeederSheetCount() const;

    /// The sheet \p sheet (from 1, of each scan) ends with the error instead of its page: a jam, an open cover, an
    /// unplugged scanner, a second program ...; the sheets before it are delivered. Kind::None = no error.
    void setError(int sheet, pdf::PDFScannerError::Kind kind);

    /// The next \p count scans are Busy at once
    void setBusyCount(int count);

    /// The scanner warms up its lamp and refuses the next \p count questions: with \p isAtOpening it cannot be opened (the
    /// scan ends with WarmingUp), else the backend waits for it before a page (PDFScannedPageReceiver::waitForWarmUp)
    void setWarmUpCount(int count, bool isAtOpening);
    int getWarmUpCount() const;

    /// Pages, which are pure white (from 1 since the creation, getPageNumber)
    void setBlankPages(const std::set<int>& pages);

    /// The picture has so many pixels more (less) than the settings ask for
    void setSizeDifference(const QSize& difference);

    /// The pages come as BMP files (Windows, the default) or as rows (Linux)
    void setFormat(pdf::PDFScannedRawPage::Format format);

    /// The page \p page (from 1 of each scan) has no byte (a stopped page of WIA), only a half of its data, or all of them
    /// but more pixels on a side than a page can have
    enum class Damage { None, Empty, Half, TooLarge };
    void setDamagedPage(int page, Damage damage);

    // ------------------------------------------------------------------ the gates

    /// listDevices waits until releaseSearch
    void holdSearch();
    void releaseSearch();

    /// A scan waits before each page, which was not let (letPages(1) lets one more); the stop ends the wait
    void holdPages();
    void letPages(int count);
    void releasePages();

    /// The driver does not return from the scan, whatever happens (a stop too), until releaseHanging; with
    /// \p isAfterFirstPage only after the first page
    void setHanging(bool isAfterFirstPage);
    void releaseHanging();

    /// The driver ignores the stop and delivers the sheets, which it has (the page in work comes after the stop)
    void setCancelIgnored(bool isIgnored);

    /// cancel does not return until releaseCancel
    void holdCancel();
    void releaseCancel();

    /// Waits (without a sleep) until the scan stands at a gate or hangs; false after the limit
    bool waitForGate();
    bool waitForCancelCall();

    // ------------------------------------------------------------------ what has happened

    int getSearchCount() const;
    int getScanCount() const;
    int getCancelCount() const;
    std::vector<pdf::PDFScanRequest> getRequests() const;

    /// Broken rules of the threads and the order of the calls; empty = all kept
    QStringList getViolations() const;

    // ------------------------------------------------------------------ the pictures

    /// The picture of a page: white with a red, a green, a blue and a black square in its corners (top left, top right,
    /// bottom left, bottom right) and \p pageNumber (1 to 9) black bars between them
    static QImage createPicture(const QSize& size, int pageNumber);

    /// The number of the bars (0 = a white page), -1 = not such a picture; it also reads a scaled and a coded picture
    static int getPageNumber(const QImage& picture);

    static pdf::PDFScannerCapabilities createOfficeCapabilities();
    static pdf::PDFScannerCapabilities createGlassCapabilities();

    // ------------------------------------------------------------------ PDFScannerBackend

    virtual pdf::PDFScannerError getAvailability() const override;
    virtual bool isSearchConcurrent() const override;
    virtual void initializeThread(ThreadRole role) override;
    virtual void finalizeThread(ThreadRole role) override;
    virtual DeviceList listDevices() override;
    virtual CapabilitiesResult getCapabilities(const QString& deviceId) override;
    virtual pdf::PDFScannerError scan(const pdf::PDFScanRequest& request, pdf::PDFScannedPageReceiver* receiver) override;
    virtual void cancel() override;

private:
    void checkThread(ThreadRole role, const char* function);
    std::unique_ptr<pdf::PDFScannedRawPage> createPage(const pdf::PDFScanRequest& request, pdf::PDFScannedPageReceiver* receiver, int pageNumber, Damage damage) const;
    static bool wait(QWaitCondition& condition, QMutex* mutex);

    mutable QMutex m_mutex;
    QWaitCondition m_condition;
    pdf::PDFScannerError m_availability;
    bool m_isSearchConcurrent = true;
    std::vector<pdf::PDFScannerDevice> m_devices;
    pdf::PDFScannerError m_listError;
    std::map<QString, pdf::PDFScannerCapabilities> m_capabilities;
    std::set<QString> m_vanished;
    int m_feederSheetCount = 3;
    int m_errorSheet = 0;
    pdf::PDFScannerError::Kind m_errorKind = pdf::PDFScannerError::Kind::None;
    int m_busyCount = 0;
    int m_warmUpCount = 0;
    bool m_isWarmUpAtOpening = false;
    std::set<int> m_blankPages;
    QSize m_sizeDifference = QSize(0, 0);
    pdf::PDFScannedRawPage::Format m_format = pdf::PDFScannedRawPage::Format::Bmp;
    int m_damagedPage = 0;
    Damage m_damage = Damage::None;

    bool m_isSearchHeld = false;
    bool m_isHoldingPages = false;
    int m_letPageCount = 0;
    bool m_isHanging = false;
    bool m_isHangingAfterFirstPage = false;
    bool m_isCancelIgnored = false;
    bool m_isCancelHeld = false;
    bool m_isAtGate = false;

    int m_searchCount = 0;
    int m_scanCount = 0;
    int m_cancelCount = 0;
    int m_pageCount = 0;                    ///< Pages delivered since the creation
    bool m_isScanning = false;
    std::vector<pdf::PDFScanRequest> m_requests;
    std::map<ThreadRole, const QThread*> m_threads;
    QStringList m_violations;
};

#endif // TESTSCANNERBACKEND_H
