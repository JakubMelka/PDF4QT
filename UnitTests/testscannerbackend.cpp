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

#include "testscannerbackend.h"
#include "pdfthreadannotations.h"

#include <QBuffer>
#include <QColor>
#include <QDeadlineTimer>
#include <QMutexLocker>
#include <QPainter>
#include <QThread>

#include <algorithm>

using Kind = pdf::PDFScannerError::Kind;

TestScannerBackend::TestScannerBackend() = default;

TestScannerBackend::~TestScannerBackend() = default;

std::shared_ptr<TestScannerBackend> TestScannerBackend::createEmpty()
{
    return std::make_shared<TestScannerBackend>();
}

std::shared_ptr<TestScannerBackend> TestScannerBackend::createStandard()
{
    std::shared_ptr<TestScannerBackend> backend = std::make_shared<TestScannerBackend>();
    pdf::PDFScannerDevice office;
    office.id = QString::fromLatin1(OFFICE_ID);
    office.name = QStringLiteral("Office scanner A4");
    office.manufacturer = QStringLiteral("Fake");
    office.model = QStringLiteral("Office");
    pdf::PDFScannerDevice glass;
    glass.id = QString::fromLatin1(GLASS_ID);
    glass.name = QStringLiteral("Glass scanner");
    glass.manufacturer = QStringLiteral("Fake");
    glass.model = QStringLiteral("Glass");
    backend->setDevices({ office, glass });
    backend->setCapabilities(office.id, createOfficeCapabilities());
    backend->setCapabilities(glass.id, createGlassCapabilities());
    return backend;
}

pdf::PDFScannerCapabilities TestScannerBackend::createOfficeCapabilities()
{
    pdf::PDFScanSourceCapabilities glass;
    glass.source = pdf::PDFScanSource::Flatbed;
    glass.modes = { pdf::PDFScanMode::Color, pdf::PDFScanMode::Grayscale, pdf::PDFScanMode::BlackAndWhite };
    glass.resolutions = { 75, 100, 150, 200, 300, 400, 600, 1200 };
    glass.maximumSize = QSizeF(215.9, 297.0);
    glass.minimumSize = QSizeF(10.0, 10.0);
    glass.hasPreview = true;

    pdf::PDFScanSourceCapabilities feeder = glass;
    feeder.source = pdf::PDFScanSource::Feeder;
    feeder.resolutions = { 75, 100, 150, 200, 300 };
    feeder.maximumSize = QSizeF(215.9, 355.6);
    feeder.hasPreview = false;

    pdf::PDFScanSourceCapabilities both = feeder;
    both.source = pdf::PDFScanSource::FeederBothSides;

    pdf::PDFScannerCapabilities capabilities;
    capabilities.sources = { glass, feeder, both };
    return capabilities;
}

pdf::PDFScannerCapabilities TestScannerBackend::createGlassCapabilities()
{
    pdf::PDFScannerCapabilities capabilities;
    capabilities.sources = { createOfficeCapabilities().sources.front() };
    capabilities.sources.front().modes = { pdf::PDFScanMode::Color, pdf::PDFScanMode::Grayscale };
    return capabilities;
}

// ------------------------------------------------------------------ the settings

void TestScannerBackend::setAvailability(const pdf::PDFScannerError& error)
{
    QMutexLocker lock(&m_mutex);
    m_availability = error;
}

void TestScannerBackend::setSearchConcurrent(bool isConcurrent)
{
    QMutexLocker lock(&m_mutex);
    m_isSearchConcurrent = isConcurrent;
}

void TestScannerBackend::setDevices(const std::vector<pdf::PDFScannerDevice>& devices)
{
    QMutexLocker lock(&m_mutex);
    m_devices = devices;
}

void TestScannerBackend::setListError(const pdf::PDFScannerError& error)
{
    QMutexLocker lock(&m_mutex);
    m_listError = error;
}

void TestScannerBackend::setCapabilities(const QString& deviceId, const pdf::PDFScannerCapabilities& capabilities)
{
    QMutexLocker lock(&m_mutex);
    m_capabilities[deviceId] = capabilities;
}

void TestScannerBackend::setVanished(const QString& deviceId, bool isVanished)
{
    QMutexLocker lock(&m_mutex);
    if (isVanished)
    {
        m_vanished.insert(deviceId);
    }
    else
    {
        m_vanished.erase(deviceId);
    }
}

void TestScannerBackend::setFeederSheetCount(int count)
{
    QMutexLocker lock(&m_mutex);
    m_feederSheetCount = count;
}

int TestScannerBackend::getFeederSheetCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_feederSheetCount;
}

void TestScannerBackend::setError(int sheet, Kind kind)
{
    QMutexLocker lock(&m_mutex);
    m_errorSheet = sheet;
    m_errorKind = kind;
}

void TestScannerBackend::setBusyCount(int count)
{
    QMutexLocker lock(&m_mutex);
    m_busyCount = count;
}

void TestScannerBackend::setWarmUpCount(int count, bool isAtOpening)
{
    QMutexLocker lock(&m_mutex);
    m_warmUpCount = count;
    m_isWarmUpAtOpening = isAtOpening;
}

int TestScannerBackend::getWarmUpCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_warmUpCount;
}

void TestScannerBackend::setBlankPages(const std::set<int>& pages)
{
    QMutexLocker lock(&m_mutex);
    m_blankPages = pages;
}

void TestScannerBackend::setSizeDifference(const QSize& difference)
{
    QMutexLocker lock(&m_mutex);
    m_sizeDifference = difference;
}

void TestScannerBackend::setFormat(pdf::PDFScannedRawPage::Format format)
{
    QMutexLocker lock(&m_mutex);
    m_format = format;
}

void TestScannerBackend::setDamagedPage(int page, Damage damage)
{
    QMutexLocker lock(&m_mutex);
    m_damagedPage = page;
    m_damage = damage;
}

// ------------------------------------------------------------------ the gates

void TestScannerBackend::holdSearch()
{
    QMutexLocker lock(&m_mutex);
    m_isSearchHeld = true;
}

void TestScannerBackend::releaseSearch()
{
    QMutexLocker lock(&m_mutex);
    m_isSearchHeld = false;
    m_condition.wakeAll();
}

void TestScannerBackend::holdPages()
{
    QMutexLocker lock(&m_mutex);
    m_isHoldingPages = true;
    m_letPageCount = 0;
}

void TestScannerBackend::letPages(int count)
{
    QMutexLocker lock(&m_mutex);
    m_letPageCount += count;
    m_isAtGate = false;
    m_condition.wakeAll();
}

void TestScannerBackend::releasePages()
{
    QMutexLocker lock(&m_mutex);
    m_isHoldingPages = false;
    m_isAtGate = false;
    m_condition.wakeAll();
}

void TestScannerBackend::setHanging(bool isAfterFirstPage)
{
    QMutexLocker lock(&m_mutex);
    m_isHanging = true;
    m_isHangingAfterFirstPage = isAfterFirstPage;
}

void TestScannerBackend::releaseHanging()
{
    QMutexLocker lock(&m_mutex);
    m_isHanging = false;
    m_isAtGate = false;
    m_condition.wakeAll();
}

void TestScannerBackend::setCancelIgnored(bool isIgnored)
{
    QMutexLocker lock(&m_mutex);
    m_isCancelIgnored = isIgnored;
}

void TestScannerBackend::holdCancel()
{
    QMutexLocker lock(&m_mutex);
    m_isCancelHeld = true;
}

void TestScannerBackend::releaseCancel()
{
    QMutexLocker lock(&m_mutex);
    m_isCancelHeld = false;
    m_condition.wakeAll();
}

bool TestScannerBackend::wait(QWaitCondition& condition, QMutex* mutex)
{
    // A gate forgotten by a test ends by itself: the program of the test never stands
    static constexpr int LIMIT = 60000;
    return pdf::PDFThreadAnnotations::wait(condition, mutex, QDeadlineTimer(LIMIT));
}

bool TestScannerBackend::waitForGate()
{
    QMutexLocker lock(&m_mutex);
    while (!m_isAtGate)
    {
        if (!wait(m_condition, &m_mutex))
        {
            return false;
        }
    }
    return true;
}

bool TestScannerBackend::waitForCancelCall()
{
    QMutexLocker lock(&m_mutex);
    while (m_cancelCount == 0)
    {
        if (!wait(m_condition, &m_mutex))
        {
            return false;
        }
    }
    return true;
}

// ------------------------------------------------------------------ what has happened

int TestScannerBackend::getSearchCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_searchCount;
}

int TestScannerBackend::getScanCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_scanCount;
}

int TestScannerBackend::getCancelCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_cancelCount;
}

std::vector<pdf::PDFScanRequest> TestScannerBackend::getRequests() const
{
    QMutexLocker lock(&m_mutex);
    return m_requests;
}

QStringList TestScannerBackend::getViolations() const
{
    QMutexLocker lock(&m_mutex);
    return m_violations;
}

void TestScannerBackend::checkThread(ThreadRole role, const char* function)
{
    if (role == ThreadRole::Search && !m_isSearchConcurrent)
    {
        role = ThreadRole::Scan;
    }
    auto it = m_threads.find(role);
    if (it == m_threads.end() || it->second != QThread::currentThread())
    {
        m_violations << QStringLiteral("%1 runs in another thread than the one initialized for it").arg(QLatin1String(function));
    }
}

// ------------------------------------------------------------------ the pictures

QImage TestScannerBackend::createPicture(const QSize& size, int pageNumber)
{
    QImage picture(size, QImage::Format_RGB888);
    picture.fill(Qt::white);
    if (pageNumber <= 0)
    {
        return picture;
    }

    const int width = size.width();
    const int height = size.height();
    const QSize square(width / 5, height / 5);
    QPainter painter(&picture);
    painter.fillRect(QRect(QPoint(0, 0), square), Qt::red);
    painter.fillRect(QRect(QPoint(width - square.width(), 0), square), Qt::green);
    painter.fillRect(QRect(QPoint(0, height - square.height()), square), Qt::blue);
    painter.fillRect(QRect(QPoint(width - square.width(), height - square.height()), square), Qt::black);
    for (int i = 0; i < std::min(pageNumber, 9); ++i)
    {
        // Nine places across the middle, a bar takes a half of its place
        painter.fillRect(QRect(width * i / 9 + width / 36, height * 2 / 5, std::max(width / 18, 1), height / 5), Qt::black);
    }
    return picture;
}

int TestScannerBackend::getPageNumber(const QImage& picture)
{
    if (picture.width() < 36 || picture.height() < 10)
    {
        return -1;
    }

    int count = 0;
    bool isGap = false;
    for (int i = 0; i < 9; ++i)
    {
        const QColor color = picture.pixelColor(picture.width() * (2 * i + 1) / 18, picture.height() / 2);
        const bool isBar = color.lightness() < 128;
        if (isBar && isGap)
        {
            return -1;
        }
        count += isBar ? 1 : 0;
        isGap = isGap || !isBar;
    }
    return count;
}

// ------------------------------------------------------------------ PDFScannerBackend

pdf::PDFScannerError TestScannerBackend::getAvailability() const
{
    QMutexLocker lock(&m_mutex);
    return m_availability;
}

bool TestScannerBackend::isSearchConcurrent() const
{
    QMutexLocker lock(&m_mutex);
    return m_isSearchConcurrent;
}

void TestScannerBackend::initializeThread(ThreadRole role)
{
    QMutexLocker lock(&m_mutex);
    m_threads[role] = QThread::currentThread();
}

void TestScannerBackend::finalizeThread(ThreadRole role)
{
    QMutexLocker lock(&m_mutex);
    checkThread(role, "finalizeThread");
    m_threads.erase(role);
}

pdf::PDFScannerBackend::DeviceList TestScannerBackend::listDevices()
{
    QMutexLocker lock(&m_mutex);
    checkThread(ThreadRole::Search, "listDevices");
    ++m_searchCount;
    m_condition.wakeAll();
    while (m_isSearchHeld && wait(m_condition, &m_mutex))
    {
    }
    return DeviceList{ m_listError.isError() ? std::vector<pdf::PDFScannerDevice>() : m_devices, m_listError };
}

pdf::PDFScannerBackend::CapabilitiesResult TestScannerBackend::getCapabilities(const QString& deviceId)
{
    QMutexLocker lock(&m_mutex);
    checkThread(ThreadRole::Search, "getCapabilities");
    auto it = m_capabilities.find(deviceId);
    if (it == m_capabilities.end() || m_vanished.contains(deviceId))
    {
        return CapabilitiesResult{ {}, pdf::PDFScannerError(Kind::DeviceNotFound) };
    }
    return CapabilitiesResult{ it->second, {} };
}

std::unique_ptr<pdf::PDFScannedRawPage> TestScannerBackend::createPage(const pdf::PDFScanRequest& request, pdf::PDFScannedPageReceiver* receiver, int pageNumber, Damage damage) const
{
    static constexpr double MILLIMETERS_PER_INCH = 25.4;
    const auto capabilities = m_capabilities.find(request.deviceId);
    const pdf::PDFScanSourceCapabilities* source = capabilities != m_capabilities.cend() ? capabilities->second.findSource(request.settings.source) : nullptr;
    QSizeF area = request.settings.area.size();
    if (area.isEmpty())
    {
        area = source ? source->maximumSize : QSizeF(210.0, 297.0);
    }
    const double scale = request.settings.resolution / MILLIMETERS_PER_INCH;
    const QSize size = (QSize(qRound(area.width() * scale), qRound(area.height() * scale)) + m_sizeDifference).expandedTo(QSize(1, 1));

    QImage picture = createPicture(size, m_blankPages.contains(pageNumber) ? 0 : pageNumber);
    const pdf::PDFScanMode mode = request.settings.mode;
    const bool hasMode = source && std::find(source->modes.cbegin(), source->modes.cend(), mode) != source->modes.cend();
    if (mode == pdf::PDFScanMode::BlackAndWhite && hasMode)
    {
        picture = picture.convertToFormat(QImage::Format_Mono, Qt::MonoOnly | Qt::ThresholdDither);
    }
    else if (mode != pdf::PDFScanMode::Color)
    {
        picture = picture.convertToFormat(QImage::Format_Grayscale8);
    }

    std::unique_ptr<pdf::PDFScannedRawPage> page = receiver->createPage();
    page->format = m_format;
    QByteArray bytes;
    if (m_format == pdf::PDFScannedRawPage::Format::Bmp)
    {
        const int dotsPerMeter = qRound(request.settings.resolution / MILLIMETERS_PER_INCH * 1000.0);
        picture.setDotsPerMeterX(dotsPerMeter);
        picture.setDotsPerMeterY(dotsPerMeter);
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        picture.save(&buffer, "BMP");
    }
    else
    {
        page->size = picture.size();
        page->bytesPerLine = picture.bytesPerLine();
        page->channels = picture.format() == QImage::Format_RGB888 ? 3 : 1;
        page->bitsPerSample = picture.format() == QImage::Format_Mono ? 1 : 8;
        page->isOneBlack = picture.format() != QImage::Format_Mono || qGray(picture.color(1)) < 128;
        bytes = QByteArray(reinterpret_cast<const char*>(picture.constBits()), picture.sizeInBytes());
    }

    switch (damage)
    {
        case Damage::None:
            break;
        case Damage::Empty:
            bytes.clear();
            break;
        case Damage::Half:
            bytes.truncate(bytes.size() / 2);
            break;
        case Damage::TooLarge:
            // One row of white points
            page->format = pdf::PDFScannedRawPage::Format::Rows;
            page->size = QSize(pdf::PDFScannedPageCoder::MAXIMUM_SIDE + 1, 1);
            page->bytesPerLine = (page->size.width() + 7) / 8;
            page->channels = 1;
            page->bitsPerSample = 1;
            page->isOneBlack = true;
            bytes = QByteArray(page->bytesPerLine, '\0');
            break;
    }
    page->data.write(bytes.constData(), bytes.size());
    return page;
}

pdf::PDFScannerError TestScannerBackend::scan(const pdf::PDFScanRequest& request, pdf::PDFScannedPageReceiver* receiver)
{
    QMutexLocker lock(&m_mutex);
    checkThread(ThreadRole::Scan, "scan");
    if (m_isScanning)
    {
        m_violations << QStringLiteral("two scans at once");
    }
    ++m_scanCount;
    m_requests.push_back(request);
    if (m_busyCount > 0)
    {
        --m_busyCount;
        return pdf::PDFScannerError(Kind::Busy);
    }
    if (m_warmUpCount > 0 && m_isWarmUpAtOpening)
    {
        --m_warmUpCount;
        return pdf::PDFScannerError(Kind::WarmingUp);
    }
    if (!m_capabilities.contains(request.deviceId) || m_vanished.contains(request.deviceId))
    {
        return pdf::PDFScannerError(Kind::DeviceNotFound);
    }

    m_isScanning = true;
    const bool isFeeder = request.settings.source != pdf::PDFScanSource::Flatbed;
    const int sidesPerSheet = request.settings.source == pdf::PDFScanSource::FeederBothSides ? 2 : 1;
    pdf::PDFScannerError error;
    bool isEnd = false;
    int scanPageCount = 0;
    for (int sheet = 1; !isEnd; ++sheet)
    {
        if (isFeeder && m_feederSheetCount == 0)
        {
            error = pdf::PDFScannerError(Kind::FeederEmpty);
            break;
        }
        for (int side = 0; side < sidesPerSheet && !isEnd; ++side)
        {
            while (m_warmUpCount > 0)
            {
                --m_warmUpCount;
                lock.unlock();
                const bool isAskedAgain = receiver->waitForWarmUp();
                lock.relock();
                if (!isAskedAgain)
                {
                    m_isScanning = false;
                    return pdf::PDFScannerError(Kind::WarmingUp);
                }
            }

            // The driver says something, then it takes its time
            lock.unlock();
            receiver->setProgress(10);
            lock.relock();
            const bool isHangingNow = m_isHanging && (!m_isHangingAfterFirstPage || scanPageCount > 0);
            while (m_isHanging && isHangingNow)
            {
                m_isAtGate = true;
                m_condition.wakeAll();
                wait(m_condition, &m_mutex);
            }
            while (m_isHoldingPages && m_letPageCount == 0 && (m_isCancelIgnored || !receiver->isCanceled()))
            {
                m_isAtGate = true;
                m_condition.wakeAll();
                wait(m_condition, &m_mutex);
            }
            m_letPageCount -= m_isHoldingPages && m_letPageCount > 0 ? 1 : 0;
            if (receiver->isCanceled() && !m_isCancelIgnored)
            {
                isEnd = true;
                break;
            }
            if (m_errorKind != Kind::None && sheet == m_errorSheet)
            {
                error = pdf::PDFScannerError(m_errorKind);
                isEnd = true;
                break;
            }

            ++scanPageCount;
            ++m_pageCount;
            std::unique_ptr<pdf::PDFScannedRawPage> page = createPage(request, receiver, m_pageCount, scanPageCount == m_damagedPage ? m_damage : Damage::None);
            lock.unlock();
            receiver->setProgress(100);
            const bool isTaken = receiver->addPage(std::move(page));
            lock.relock();
            isEnd = !isTaken && !m_isCancelIgnored;
        }
        if (isFeeder && !isEnd)
        {
            --m_feederSheetCount;
        }
        isEnd = isEnd || !isFeeder || sheet == request.settings.sheetCount || request.isPreview;
    }
    m_isScanning = false;
    m_isAtGate = false;
    m_condition.wakeAll();
    return error;
}

void TestScannerBackend::cancel()
{
    QMutexLocker lock(&m_mutex);
    checkThread(ThreadRole::Cancel, "cancel");
    ++m_cancelCount;
    if (!m_isScanning && !m_isCancelHeld && m_scanCount == 0)
    {
        m_violations << QStringLiteral("cancel without a scan");
    }
    m_condition.wakeAll();
    while (m_isCancelHeld && wait(m_condition, &m_mutex))
    {
    }
}
