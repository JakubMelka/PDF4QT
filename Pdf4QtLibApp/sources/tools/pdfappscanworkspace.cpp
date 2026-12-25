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

#include "pdfappscanworkspace.h"
#include "pdfappcontext.h"
#include "pdfapplocale.h"
#include "pdfdeferreddeletion.h"

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Functions of this file
class PDFAppScanWorkspaceHelper
{
public:
    PDFAppScanWorkspaceHelper() = delete;

    static QString name(const char* parameter) { return QString::fromLatin1(parameter); }

    template<typename T>
    static bool contains(const std::vector<T>& values, const T& value) { return std::find(values.cbegin(), values.cend(), value) != values.cend(); }

    static bool hasDevice(const std::vector<PDFScannerDevice>& devices, const QString& deviceId);
};

bool PDFAppScanWorkspaceHelper::hasDevice(const std::vector<PDFScannerDevice>& devices, const QString& deviceId)
{
    for (const PDFScannerDevice& device : devices)
    {
        if (device.id == deviceId)
        {
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------ PDFAppScanSettings

QString PDFAppScanSettings::getSourceId(PDFScanSource source)
{
    switch (source)
    {
        case PDFScanSource::Automatic:
            return QStringLiteral("automatic");
        case PDFScanSource::Flatbed:
            return QStringLiteral("flatbed");
        case PDFScanSource::Feeder:
            return QStringLiteral("feeder");
        case PDFScanSource::FeederBothSides:
            return QStringLiteral("feeder-both-sides");
    }
    return QString();
}

QString PDFAppScanSettings::getModeId(PDFScanMode mode)
{
    switch (mode)
    {
        case PDFScanMode::Color:
            return QStringLiteral("color");
        case PDFScanMode::Grayscale:
            return QStringLiteral("grayscale");
        case PDFScanMode::BlackAndWhite:
            return QStringLiteral("black-and-white");
    }
    return QString();
}

QString PDFAppScanSettings::getPaperId(PDFAppScanPaper paper)
{
    switch (paper)
    {
        case PDFAppScanPaper::Automatic:
            return QStringLiteral("automatic");
        case PDFAppScanPaper::A4:
            return QStringLiteral("a4");
        case PDFAppScanPaper::A5:
            return QStringLiteral("a5");
        case PDFAppScanPaper::Letter:
            return QStringLiteral("letter");
        case PDFAppScanPaper::Legal:
            return QStringLiteral("legal");
        case PDFAppScanPaper::WholeArea:
            return QStringLiteral("whole-area");
        case PDFAppScanPaper::Custom:
            return QStringLiteral("custom");
    }
    return QString();
}

PDFAppScanPaper PDFAppScanSettings::getRegionalPaper()
{
    // Letter where paper is not of ISO 216: the countries of the American measures
    return PDFAppLocale::getRegionalLocale().measurementSystem() == QLocale::ImperialUSSystem ? PDFAppScanPaper::Letter : PDFAppScanPaper::A4;
}

QSizeF PDFAppScanSettings::getPaperSize(PDFAppScanPaper paper)
{
    switch (paper)
    {
        case PDFAppScanPaper::A4:
            return QSizeF(210.0, 297.0);
        case PDFAppScanPaper::A5:
            return QSizeF(148.0, 210.0);
        case PDFAppScanPaper::Letter:
            return QSizeF(215.9, 279.4);
        case PDFAppScanPaper::Legal:
            return QSizeF(215.9, 355.6);
        case PDFAppScanPaper::Automatic:
        case PDFAppScanPaper::WholeArea:
        case PDFAppScanPaper::Custom:
            break;
    }
    return QSizeF();
}

PDFAppScanSettings PDFAppScanSettings::createFromParameters(const QVariantMap& parameters)
{
    using Helper = PDFAppScanWorkspaceHelper;

    PDFAppScanSettings settings;
    settings.deviceId = parameters.value(Helper::name(PDFDocumentToolScan::PARAMETER_DEVICE)).toString();
    const QString source = parameters.value(Helper::name(PDFDocumentToolScan::PARAMETER_SOURCE)).toString();
    for (const PDFScanSource value : { PDFScanSource::Automatic, PDFScanSource::Flatbed, PDFScanSource::Feeder, PDFScanSource::FeederBothSides })
    {
        settings.source = source == getSourceId(value) ? value : settings.source;
    }
    const QString mode = parameters.value(Helper::name(PDFDocumentToolScan::PARAMETER_MODE)).toString();
    for (const PDFScanMode value : { PDFScanMode::Color, PDFScanMode::Grayscale, PDFScanMode::BlackAndWhite })
    {
        settings.mode = mode == getModeId(value) ? value : settings.mode;
    }
    const int resolution = parameters.value(Helper::name(PDFDocumentToolScan::PARAMETER_RESOLUTION), PDFDocumentToolScan::DEFAULT_RESOLUTION).toInt();
    settings.resolution = std::clamp(resolution, PDFDocumentToolScan::MINIMUM_RESOLUTION, PDFDocumentToolScan::MAXIMUM_RESOLUTION);
    settings.paper = getRegionalPaper();
    const QString paper = parameters.value(Helper::name(PDFDocumentToolScan::PARAMETER_PAPER)).toString();
    for (const PDFAppScanPaper value : { PDFAppScanPaper::Automatic, PDFAppScanPaper::A4, PDFAppScanPaper::A5, PDFAppScanPaper::Letter, PDFAppScanPaper::Legal, PDFAppScanPaper::WholeArea })
    {
        settings.paper = paper == getPaperId(value) ? value : settings.paper;
    }
    settings.quality = PDFScannedPageCoder::getQuality(parameters.value(Helper::name(PDFDocumentToolScan::PARAMETER_QUALITY)).toString());
    return settings;
}

QVariantMap PDFAppScanSettings::toParameters() const
{
    using Helper = PDFAppScanWorkspaceHelper;

    QVariantMap parameters;
    parameters.insert(Helper::name(PDFDocumentToolScan::PARAMETER_DEVICE), deviceId.size() <= PDFDocumentToolScan::MAXIMUM_DEVICE_LENGTH ? deviceId : QString());
    parameters.insert(Helper::name(PDFDocumentToolScan::PARAMETER_SOURCE), getSourceId(source));
    parameters.insert(Helper::name(PDFDocumentToolScan::PARAMETER_MODE), getModeId(mode));
    parameters.insert(Helper::name(PDFDocumentToolScan::PARAMETER_RESOLUTION), qint64(resolution));
    parameters.insert(Helper::name(PDFDocumentToolScan::PARAMETER_PAPER), getPaperId(paper == PDFAppScanPaper::Custom ? PDFAppScanPaper::WholeArea : paper));
    parameters.insert(Helper::name(PDFDocumentToolScan::PARAMETER_QUALITY), PDFScannedPageCoder::getQualityId(quality));
    return parameters;
}

std::vector<PDFAppScanPaper> PDFAppScanSettings::getOfferedPapers(const PDFScanSourceCapabilities& capabilities)
{
    std::vector<PDFAppScanPaper> papers;
    if (capabilities.hasAutomaticSize)
    {
        papers.push_back(PDFAppScanPaper::Automatic);
    }
    for (const PDFAppScanPaper paper : { PDFAppScanPaper::A4, PDFAppScanPaper::A5, PDFAppScanPaper::Letter, PDFAppScanPaper::Legal })
    {
        const QSizeF size = getPaperSize(paper);
        if (size.width() <= capabilities.maximumSize.width() + SIZE_TOLERANCE && size.height() <= capabilities.maximumSize.height() + SIZE_TOLERANCE)
        {
            papers.push_back(paper);
        }
    }
    papers.push_back(PDFAppScanPaper::WholeArea);
    if (capabilities.hasPreview)
    {
        papers.push_back(PDFAppScanPaper::Custom);
    }
    return papers;
}

std::vector<PDFScanMode> PDFAppScanSettings::getOfferedModes(const PDFScanSourceCapabilities& capabilities)
{
    std::vector<PDFScanMode> modes = capabilities.modes;
    if (!modes.empty() && !PDFAppScanWorkspaceHelper::contains(modes, PDFScanMode::BlackAndWhite))
    {
        modes.push_back(PDFScanMode::BlackAndWhite);
    }
    return modes;
}

QRectF PDFAppScanSettings::getArea(const PDFScanSourceCapabilities& capabilities) const
{
    const QRectF wholeArea(QPointF(0.0, 0.0), capabilities.maximumSize);
    switch (paper)
    {
        case PDFAppScanPaper::Automatic:
            return QRectF();
        case PDFAppScanPaper::WholeArea:
            return wholeArea;
        case PDFAppScanPaper::Custom:
        {
            const QRectF area = customArea.normalized().intersected(wholeArea);
            return area.isEmpty() ? wholeArea : area;
        }
        case PDFAppScanPaper::A4:
        case PDFAppScanPaper::A5:
        case PDFAppScanPaper::Letter:
        case PDFAppScanPaper::Legal:
            break;
    }
    return QRectF(QPointF(0.0, 0.0), getPaperSize(paper)).intersected(wholeArea);
}

PDFAppScanSettings PDFAppScanSettings::getAdjusted(const PDFScannerCapabilities& capabilities) const
{
    using Helper = PDFAppScanWorkspaceHelper;

    PDFAppScanSettings settings = *this;
    if (!capabilities.isValid())
    {
        return settings;
    }
    if (!capabilities.findSource(settings.source))
    {
        settings.source = capabilities.sources.front().source;
    }
    const PDFScanSourceCapabilities& sourceCapabilities = *capabilities.findSource(settings.source);

    const std::vector<PDFScanMode> modes = getOfferedModes(sourceCapabilities);
    if (!Helper::contains(modes, settings.mode))
    {
        settings.mode = modes.front();
    }

    // The nearest resolution; of two as near the higher one
    int nearest = sourceCapabilities.resolutions.front();
    for (const int offered : sourceCapabilities.resolutions)
    {
        if (std::abs(offered - settings.resolution) <= std::abs(nearest - settings.resolution))
        {
            nearest = offered;
        }
    }
    settings.resolution = nearest;

    const std::vector<PDFAppScanPaper> papers = getOfferedPapers(sourceCapabilities);
    if (!Helper::contains(papers, settings.paper))
    {
        const PDFAppScanPaper regionalPaper = getRegionalPaper();
        settings.paper = Helper::contains(papers, regionalPaper) ? regionalPaper : PDFAppScanPaper::WholeArea;
    }
    settings.sheetCount = std::max(settings.sheetCount, 0);
    return settings;
}

// ------------------------------------------------------------------ PDFAppScanUndoTarget

PDFAppScanUndoTarget::PDFAppScanUndoTarget(PDFAppScanWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{

}

bool PDFAppScanUndoTarget::canUndo() const
{
    return m_workspace->canUndo();
}

bool PDFAppScanUndoTarget::canRedo() const
{
    return m_workspace->canRedo();
}

void PDFAppScanUndoTarget::undo()
{
    m_workspace->undo();
}

void PDFAppScanUndoTarget::redo()
{
    m_workspace->redo();
}

QString PDFAppScanUndoTarget::getUndoText() const
{
    return m_workspace->getUndoText();
}

QString PDFAppScanUndoTarget::getRedoText() const
{
    return m_workspace->getRedoText();
}

// ------------------------------------------------------------------ PDFAppScanWorkspace

PDFAppScanWorkspace::PDFAppScanWorkspace(PDFAppContext* context, QObject* parent) :
    BaseClass(parent),
    m_context(context),
    m_service(context ? context->getScannerService() : nullptr),
    m_undoTarget(new PDFAppScanUndoTarget(this))
{
    // What Undo and Redo can do depends on the pages and on the state
    connect(this, &PDFAppScanWorkspace::pagesChanged, m_undoTarget, &PDFAppToolUndoTarget::undoStateChanged);
    connect(this, &PDFAppScanWorkspace::stateChanged, m_undoTarget, &PDFAppToolUndoTarget::undoStateChanged);
    if (PDFScannerService* service = getService())
    {
        PDFDeferredDeletion::connect(service, &PDFScannerService::devicesChanged, this, &PDFAppScanWorkspace::onDevicesChanged);
        PDFDeferredDeletion::connect(service, &PDFScannerService::capabilitiesChanged, this, &PDFAppScanWorkspace::onCapabilitiesChanged);
        PDFDeferredDeletion::connect(service, &PDFScannerService::busyChanged, this, &PDFAppScanWorkspace::stateChanged);
        PDFDeferredDeletion::connect(service, &PDFScannerService::scanChanged, this, &PDFAppScanWorkspace::onScanChanged);
        PDFDeferredDeletion::connect(service, &PDFScannerService::scanFinished, this, &PDFAppScanWorkspace::onScanFinished);
    }
}

PDFAppScanWorkspace::~PDFAppScanWorkspace()
{
    // A workspace deleted without its retire (a hard deletion of the tab): the scan must not go on for nobody
    shutDown();
}

PDFAppContext* PDFAppScanWorkspace::getContext() const
{
    return m_context;
}

void PDFAppScanWorkspace::shutDown()
{
    if (m_isShutDown)
    {
        return;
    }
    m_isShutDown = true;
    const quint64 scanId = m_scanId;
    m_scanId = 0;
    if (PDFScannerService* service = getService())
    {
        // Nothing of the service comes here any more, also not the busyChanged of the release (the last call: another
        // tab hears that the scanner is free)
        service->disconnect(this);
        if (scanId != 0)
        {
            service->releaseScan(scanId);
        }
    }
}

void PDFAppScanWorkspace::start(const PDFAppScanSettings& settings)
{
    PDFScannerService* service = getService();
    m_settings = settings;
    m_wantedSettings = settings;
    if (!service || m_isShutDown)
    {
        return;
    }
    // A search, which has found nothing, is no answer for the life of the application: the scanner may be on by now, the
    // library installed
    const bool isSearchUseless = service->getDevices().empty() || service->getSearchError().isError();
    if (!service->isSearching() && (!service->isSearched() || isSearchUseless) && service->refreshDevices())
    {
        // devicesChanged says the rest
        return;
    }
    updateDevice(true);
    Q_EMIT stateChanged();
}

// ------------------------------------------------------------------ the scanners

PDFAppScanWorkspace::Phase PDFAppScanWorkspace::getPhase() const
{
    const PDFScannerService* service = getService();
    if (!service || !service->isAvailable())
    {
        return Phase::Unavailable;
    }
    if (isScanning())
    {
        if (m_isScanStopped || service->getScan(m_scanId).state == PDFScanSnapshot::State::Stopping)
        {
            // Also between the end of the stopped scan and the moment, when the service tells it
            return Phase::Stopping;
        }
        return m_scanKind == ScanKind::Preview ? Phase::Previewing : Phase::Scanning;
    }
    if (service->getDevices().empty())
    {
        return service->isSearching() || !service->isSearched() ? Phase::Searching : Phase::NoScanner;
    }
    if (const PDFScannerBackend::CapabilitiesResult* result = service->getCapabilities(m_settings.deviceId))
    {
        return result->error.isError() ? Phase::ScannerFailed : Phase::Ready;
    }
    return Phase::Connecting;
}

bool PDFAppScanWorkspace::isScannerUsedElsewhere() const
{
    const PDFScannerService* service = getService();
    return service && !isScanning() && service->isInUse();
}

PDFScannerError PDFAppScanWorkspace::getUnavailability() const
{
    const PDFScannerService* service = getService();
    return service ? service->getUnavailability() : PDFScannerError(PDFScannerError::Kind::NotAvailable);
}

std::vector<PDFScannerDevice> PDFAppScanWorkspace::getDevices() const
{
    const PDFScannerService* service = getService();
    return service ? service->getDevices() : std::vector<PDFScannerDevice>();
}

PDFScannerError PDFAppScanWorkspace::getSearchError() const
{
    const PDFScannerService* service = getService();
    return service ? service->getSearchError() : PDFScannerError();
}

bool PDFAppScanWorkspace::isSearching() const
{
    const PDFScannerService* service = getService();
    return service && service->isSearching();
}

void PDFAppScanWorkspace::refreshDevices()
{
    if (canRefreshDevices())
    {
        // The last call: devicesChanged comes inside of it. Without the library it may change nothing.
        getService()->refreshDevices();
    }
}

bool PDFAppScanWorkspace::canRefreshDevices() const
{
    const PDFScannerService* service = getService();
    return service && !m_isShutDown && !isScanning() && !service->isSearching() && service->canRefreshDevices();
}

PDFScannerDevice PDFAppScanWorkspace::getDevice() const
{
    for (const PDFScannerDevice& device : getDevices())
    {
        if (device.id == m_settings.deviceId)
        {
            return device;
        }
    }
    return PDFScannerDevice();
}

const PDFScannerCapabilities* PDFAppScanWorkspace::getCapabilities() const
{
    const PDFScannerService* service = getService();
    const PDFScannerBackend::CapabilitiesResult* result = service ? service->getCapabilities(m_settings.deviceId) : nullptr;
    return result && !result->error.isError() ? &result->capabilities : nullptr;
}

const PDFScanSourceCapabilities* PDFAppScanWorkspace::getSourceCapabilities() const
{
    const PDFScannerCapabilities* capabilities = getCapabilities();
    return capabilities ? capabilities->findSource(m_settings.source) : nullptr;
}

PDFScannerError PDFAppScanWorkspace::getScannerError() const
{
    const PDFScannerService* service = getService();
    const PDFScannerBackend::CapabilitiesResult* result = service ? service->getCapabilities(m_settings.deviceId) : nullptr;
    return result ? result->error : PDFScannerError();
}

bool PDFAppScanWorkspace::updateDevice(bool isWantedNew)
{
    PDFScannerService* service = getService();
    const std::vector<PDFScannerDevice> devices = getDevices();
    if (!service || devices.empty())
    {
        return false;
    }

    // The wanted scanner may come back with the next search (it was off): it stays wanted
    PDFAppScanSettings settings = m_wantedSettings;
    if (!PDFAppScanWorkspaceHelper::hasDevice(devices, settings.deviceId))
    {
        settings.deviceId = devices.front().id;
    }
    const PDFScannerBackend::CapabilitiesResult* result = service->getCapabilities(settings.deviceId);
    if (!result)
    {
        // The answer comes by onCapabilitiesChanged; the settings of the same scanner stay as they are until then
        service->requestCapabilities(settings.deviceId);
        if (!isWantedNew && settings.deviceId == m_settings.deviceId)
        {
            return false;
        }
    }
    else if (!result->error.isError())
    {
        settings = settings.getAdjusted(result->capabilities);
    }

    const bool isChanged = settings != m_settings;
    m_settings = settings;
    return isChanged;
}

bool PDFAppScanWorkspace::dropPreviewOfOtherDevice(const QString& oldDeviceId)
{
    if (oldDeviceId == m_settings.deviceId || !m_preview.isValid())
    {
        return false;
    }
    m_preview = PDFScannedPage();
    m_isPreviewShown = false;
    return true;
}

void PDFAppScanWorkspace::onDevicesChanged()
{
    // A search beside a scan of this tool (another tab has asked for it) changes nothing until the scan ends
    const QString deviceId = m_settings.deviceId;
    const bool isSettingsChanged = !isScanning() && updateDevice(false);
    const bool isPreviewLost = dropPreviewOfOtherDevice(deviceId);
    QPointer<PDFAppScanWorkspace> guard(this);
    if (isSettingsChanged)
    {
        Q_EMIT settingsChanged();
    }
    if (guard && !m_isShutDown && isPreviewLost)
    {
        Q_EMIT previewChanged();
    }
    if (guard && !m_isShutDown)
    {
        Q_EMIT stateChanged();
    }
}

void PDFAppScanWorkspace::onCapabilitiesChanged(const QString& deviceId)
{
    if (deviceId == m_settings.deviceId)
    {
        onDevicesChanged();
    }
}

// ------------------------------------------------------------------ the settings

void PDFAppScanWorkspace::setSettings(const PDFAppScanSettings& settings)
{
    if (m_isShutDown || isScanning())
    {
        return;
    }

    m_wantedSettings = settings;
    const QString deviceId = m_settings.deviceId;
    bool isChanged = false;
    if (getDevices().empty())
    {
        isChanged = settings != m_settings;
        m_settings = settings;
    }
    else
    {
        isChanged = updateDevice(true);
    }
    if (!isChanged)
    {
        return;
    }

    const bool isPreviewLost = dropPreviewOfOtherDevice(deviceId);
    const bool isScanErrorOld = deviceId != m_settings.deviceId || m_scanError.isError();
    m_scanError = isScanErrorOld ? PDFScannerError() : m_scanError;

    QPointer<PDFAppScanWorkspace> guard(this);
    Q_EMIT settingsChanged();
    if (guard && !m_isShutDown && isPreviewLost)
    {
        Q_EMIT previewChanged();
    }
    if (guard && !m_isShutDown && isScanErrorOld)
    {
        Q_EMIT stateChanged();
    }
}

void PDFAppScanWorkspace::setCustomArea(const QRectF& area)
{
    PDFAppScanSettings settings = m_settings;
    settings.paper = PDFAppScanPaper::Custom;
    settings.customArea = area;
    setSettings(settings);
}

QRectF PDFAppScanWorkspace::getScanArea() const
{
    const PDFScanSourceCapabilities* capabilities = getSourceCapabilities();
    return capabilities ? m_settings.getArea(*capabilities) : QRectF();
}

bool PDFAppScanWorkspace::isPageTooLarge() const
{
    const QRectF area = getScanArea();
    return !area.isEmpty() && !PDFScannedPageCoder::isStorable(area.size(), m_settings.resolution);
}

int PDFAppScanWorkspace::getLargestPossibleResolution() const
{
    const PDFScanSourceCapabilities* capabilities = getSourceCapabilities();
    return capabilities ? PDFScannedPageCoder::getLargestStorableResolution(getScanArea().size(), capabilities->resolutions) : 0;
}

// ------------------------------------------------------------------ the scan

bool PDFAppScanWorkspace::isScannerFree() const
{
    return isEditable() && getPhase() == Phase::Ready && getSourceCapabilities() && !isScannerUsedElsewhere();
}

bool PDFAppScanWorkspace::canScan() const
{
    return isScannerFree() && !isPageTooLarge();
}

bool PDFAppScanWorkspace::canPreview() const
{
    return isScannerFree() && getSourceCapabilities()->hasPreview;
}

bool PDFAppScanWorkspace::startScan()
{
    return startScanOfKind(ScanKind::Append, 0, m_settings.sheetCount);
}

bool PDFAppScanWorkspace::startReplacement(quint64 pageId)
{
    return findPage(pageId) && startScanOfKind(ScanKind::Replace, pageId, 1);
}

bool PDFAppScanWorkspace::startPreview()
{
    return startScanOfKind(ScanKind::Preview, 0, 1);
}

bool PDFAppScanWorkspace::repeatScan()
{
    if (m_scanKind == ScanKind::Preview)
    {
        return startPreview();
    }
    if (m_scanKind == ScanKind::Replace)
    {
        return findPage(m_replacedPageId) ? startReplacement(m_replacedPageId) : startScan();
    }

    // The finished sheets lie in the output tray. The settings are those of the last scan: their change has closed the
    // message with Try Again.
    int sheetCount = m_scanSheetCount;
    if (sheetCount > 0)
    {
        const int pagesPerSheet = m_settings.source == PDFScanSource::FeederBothSides ? 2 : 1;
        sheetCount = std::max(sheetCount - m_scanPageCount / pagesPerSheet, 1);
    }
    return startScanOfKind(ScanKind::Append, 0, sheetCount);
}

bool PDFAppScanWorkspace::startScanOfKind(ScanKind kind, quint64 replacedPageId, int sheetCount)
{
    PDFScannerService* service = getService();
    if (!service || !(kind == ScanKind::Preview ? canPreview() : canScan()))
    {
        return false;
    }

    const PDFScanSourceCapabilities& capabilities = *getSourceCapabilities();
    PDFScanRequest request;
    request.deviceId = m_settings.deviceId;
    request.quality = m_settings.quality;
    request.temporaryFolder = m_context ? m_context->getToolTemporaryFolder() : QString();
    request.settings.source = m_settings.source;
    request.settings.mode = m_settings.mode;
    request.settings.resolution = m_settings.resolution;
    request.settings.isAutomaticSize = m_settings.paper == PDFAppScanPaper::Automatic;
    request.settings.area = m_settings.getArea(capabilities);
    request.settings.sheetCount = sheetCount;
    if (kind == ScanKind::Preview)
    {
        request.isPreview = true;
        request.settings.resolution = capabilities.resolutions.front();
        request.settings.isAutomaticSize = false;
        request.settings.area = QRectF(QPointF(0.0, 0.0), capabilities.maximumSize);
    }

    QPointer<PDFAppScanWorkspace> guard(this);
    QPointer<PDFScannerService> serviceGuard(service);
    const PDFScannerService::StartResult result = service->startScan(request);
    if (result.scanId == 0)
    {
        return false;
    }
    if (!guard || m_isShutDown)
    {
        // A slot of busyChanged, which the service emits inside of startScan, has closed this tool: nobody would stop
        // the scan any more
        if (serviceGuard)
        {
            serviceGuard->releaseScan(result.scanId);
        }
        return false;
    }

    // This tool scans from now on, and with this scanner: another one, which was wanted and is off, does not take its
    // place when a later search finds it (the pages of one document from two scanners)
    m_wantedSettings.deviceId = m_settings.deviceId;
    m_scanId = result.scanId;
    m_scanKind = kind;
    m_scanSheetCount = sheetCount;
    m_scanPageCount = 0;
    m_isScanStopped = false;
    m_replacedPageId = replacedPageId;
    m_isScanStepMade = false;
    m_scanError = PDFScannerError();
    const bool isPreviewHidden = kind != ScanKind::Preview && m_isPreviewShown;
    m_isPreviewShown = m_isPreviewShown && !isPreviewHidden;

    if (isPreviewHidden)
    {
        Q_EMIT previewChanged();
    }
    if (guard && !m_isShutDown)
    {
        Q_EMIT stateChanged();
    }
    return true;
}

void PDFAppScanWorkspace::stopScan()
{
    PDFScannerService* service = getService();
    if (service && isScanning() && !m_isScanStopped)
    {
        m_isScanStopped = true;
        service->stopScan(m_scanId);

        // A page finished since the last look at the scanner is a page of the tool now: who stops the scan to save or to
        // leave, reads the list right after this call. No page comes after the stop.
        if (takeAndTellPages())
        {
            Q_EMIT stateChanged();
        }
    }
}

int PDFAppScanWorkspace::getScannedPageNumber() const
{
    if (!isScanning() || m_scanKind == ScanKind::Preview)
    {
        return 0;
    }
    return m_scanKind == ScanKind::Replace ? getPageIndex(m_replacedPageId) + 1 : int(m_pages.size()) + 1;
}

bool PDFAppScanWorkspace::isPreviewShown() const
{
    const PDFScanSourceCapabilities* capabilities = m_isPreviewShown && m_preview.isValid() ? getSourceCapabilities() : nullptr;
    return capabilities && capabilities->hasPreview;
}

PDFScanSnapshot PDFAppScanWorkspace::getScanSnapshot() const
{
    const PDFScannerService* service = getService();
    return service && isScanning() ? service->getScan(m_scanId) : PDFScanSnapshot();
}

PDFAppScanWorkspace::TakenPages PDFAppScanWorkspace::takePages()
{
    TakenPages taken;
    PDFScannerService* service = getService();
    for (PDFScannedPage& page : service ? service->takePages(m_scanId) : std::vector<PDFScannedPage>())
    {
        ++m_scanPageCount;
        switch (m_scanKind)
        {
            case ScanKind::Preview:
                m_preview = std::move(page);
                m_isPreviewShown = true;
                taken.isPreviewChanged = true;
                break;

            case ScanKind::Replace:
            {
                // The back side of the sheet of a feeder for both sides replaces nothing
                const int index = getPageIndex(m_replacedPageId);
                if (index >= 0 && !m_isScanStepMade)
                {
                    pushStep(m_undoSteps, tr("Replace Page"));
                    m_redoSteps.clear();
                    m_isScanStepMade = true;
                    m_pages[size_t(index)].page = std::move(page);
                    m_pages[size_t(index)].turn = PageRotation::None;
                    taken.isPagesChanged = true;
                }
                break;
            }

            case ScanKind::Append:
            {
                if (!m_isScanStepMade)
                {
                    pushStep(m_undoSteps, tr("Scan"));
                    m_redoSteps.clear();
                }
                PDFAppScanPageItem item;
                item.id = ++m_lastPageId;
                item.page = std::move(page);
                m_pages.push_back(std::move(item));
                if (!m_isScanStepMade)
                {
                    // The canvas shows the first page of the scan at its end
                    m_currentPageId = m_lastPageId;
                    m_selectedPageIds = { m_lastPageId };
                    taken.isSelectionChanged = true;
                }
                m_isScanStepMade = true;
                taken.isPagesChanged = true;
                break;
            }
        }
    }
    return taken;
}

bool PDFAppScanWorkspace::takeAndTellPages()
{
    const TakenPages taken = takePages();
    QPointer<PDFAppScanWorkspace> guard(this);
    if (taken.isPagesChanged)
    {
        Q_EMIT pagesChanged();
    }
    if (guard && !m_isShutDown && taken.isSelectionChanged)
    {
        Q_EMIT selectionChanged();
    }
    if (guard && !m_isShutDown && taken.isPreviewChanged)
    {
        Q_EMIT previewChanged();
    }
    return guard && !m_isShutDown;
}

void PDFAppScanWorkspace::onScanChanged(quint64 scanId)
{
    if (scanId == m_scanId && takeAndTellPages())
    {
        Q_EMIT scanProgressChanged();
    }
}

void PDFAppScanWorkspace::onScanFinished(quint64 scanId)
{
    PDFScannerService* service = getService();
    if (scanId != m_scanId || !service)
    {
        return;
    }

    // scanChanged came with the last snapshot and its pages were taken there; the scan is given back (busyChanged runs
    // the slots of the other tools)
    m_scanError = service->getScan(scanId).error;
    m_scanId = 0;
    QPointer<PDFAppScanWorkspace> guard(this);
    service->releaseScan(scanId);
    if (!guard || m_isShutDown)
    {
        return;
    }

    // An unplugged scanner: what the list says is old
    const bool isDeviceLost = m_scanError.kind == PDFScannerError::Kind::DeviceNotFound;
    const bool isSettingsChanged = updateDevice(false);
    if (isDeviceLost)
    {
        refreshDevices();
    }
    if (guard && !m_isShutDown && isSettingsChanged)
    {
        Q_EMIT settingsChanged();
    }
    if (guard && !m_isShutDown)
    {
        Q_EMIT stateChanged();
    }
    if (guard && !m_isShutDown)
    {
        Q_EMIT scanFinished();
    }
}

void PDFAppScanWorkspace::clearScanError()
{
    if (m_scanError.isError() && !m_isShutDown)
    {
        m_scanError = PDFScannerError();
        Q_EMIT stateChanged();
    }
}

void PDFAppScanWorkspace::setPreviewShown(bool isShown)
{
    const bool isPossible = isShown && m_preview.isValid();
    if (isPossible != m_isPreviewShown && !m_isShutDown)
    {
        m_isPreviewShown = isPossible;
        Q_EMIT previewChanged();
    }
}

// ------------------------------------------------------------------ the pages

int PDFAppScanWorkspace::getPageIndex(quint64 pageId) const
{
    for (size_t i = 0; i < m_pages.size(); ++i)
    {
        if (m_pages[i].id == pageId)
        {
            return int(i);
        }
    }
    return -1;
}

const PDFAppScanPageItem* PDFAppScanWorkspace::findPage(quint64 pageId) const
{
    const int index = getPageIndex(pageId);
    return index >= 0 ? &m_pages[size_t(index)] : nullptr;
}

qint64 PDFAppScanWorkspace::getEstimatedSize() const
{
    qint64 size = 0;
    for (const PDFAppScanPageItem& item : m_pages)
    {
        size += item.page.getCodedSize();
    }
    return size;
}

std::vector<PDFDocumentToolScan::Page> PDFAppScanWorkspace::createToolPages() const
{
    std::vector<PDFDocumentToolScan::Page> pages;
    pages.reserve(m_pages.size());
    for (const PDFAppScanPageItem& item : m_pages)
    {
        pages.push_back(PDFDocumentToolScan::Page{ item.page, item.turn });
    }
    return pages;
}

void PDFAppScanWorkspace::setSelection(quint64 currentPageId, std::set<quint64> selectedPageIds)
{
    if (m_isShutDown)
    {
        return;
    }
    const quint64 oldPageId = m_currentPageId;
    const std::set<quint64> oldSelection = m_selectedPageIds;
    m_currentPageId = currentPageId;
    m_selectedPageIds = std::move(selectedPageIds);
    repairSelection();
    if (m_currentPageId != oldPageId || m_selectedPageIds != oldSelection)
    {
        Q_EMIT selectionChanged();
    }
}

bool PDFAppScanWorkspace::repairSelection()
{
    const quint64 oldPageId = m_currentPageId;
    const std::set<quint64> oldSelection = m_selectedPageIds;
    std::set<quint64> selection;
    for (const PDFAppScanPageItem& item : m_pages)
    {
        if (m_selectedPageIds.contains(item.id))
        {
            selection.insert(item.id);
        }
    }
    if (getPageIndex(m_currentPageId) < 0)
    {
        // The first of the pages, which are still selected, else the first page
        m_currentPageId = 0;
        for (const PDFAppScanPageItem& item : m_pages)
        {
            if (selection.empty() || selection.contains(item.id))
            {
                m_currentPageId = item.id;
                break;
            }
        }
    }
    if (m_currentPageId != 0)
    {
        selection.insert(m_currentPageId);
    }
    m_selectedPageIds = std::move(selection);
    return m_currentPageId != oldPageId || m_selectedPageIds != oldSelection;
}

void PDFAppScanWorkspace::setEditing(bool isEditing)
{
    if (isEditing != m_isEditing && !m_isShutDown)
    {
        m_isEditing = isEditing;
        Q_EMIT stateChanged();
    }
}

void PDFAppScanWorkspace::pushStep(std::vector<Step>& steps, const QString& text)
{
    if (steps.size() >= size_t(MAXIMUM_UNDO_STEPS))
    {
        steps.erase(steps.begin());
    }
    steps.push_back(Step{ m_pages, text });
}

bool PDFAppScanWorkspace::commitPages(std::vector<PDFAppScanPageItem> pages, const QString& stepText)
{
    if (!isEditable() || pages == m_pages)
    {
        return false;
    }

    pushStep(m_undoSteps, stepText);
    m_redoSteps.clear();
    m_pages = std::move(pages);
    const bool isSelectionChanged = repairSelection();
    QPointer<PDFAppScanWorkspace> guard(this);
    Q_EMIT pagesChanged();
    if (guard && !m_isShutDown && isSelectionChanged)
    {
        Q_EMIT selectionChanged();
    }
    return true;
}

void PDFAppScanWorkspace::restoreStep(std::vector<Step>& from, std::vector<Step>& to)
{
    Step step = std::move(from.back());
    from.pop_back();
    pushStep(to, step.text);
    m_pages = std::move(step.pages);
    const bool isSelectionChanged = repairSelection();
    QPointer<PDFAppScanWorkspace> guard(this);
    Q_EMIT pagesChanged();
    if (guard && !m_isShutDown && isSelectionChanged)
    {
        Q_EMIT selectionChanged();
    }
}

void PDFAppScanWorkspace::undo()
{
    if (canUndo())
    {
        restoreStep(m_undoSteps, m_redoSteps);
    }
}

void PDFAppScanWorkspace::redo()
{
    if (canRedo())
    {
        restoreStep(m_redoSteps, m_undoSteps);
    }
}

QString PDFAppScanWorkspace::getUndoText() const
{
    return m_undoSteps.empty() ? QString() : m_undoSteps.back().text;
}

QString PDFAppScanWorkspace::getRedoText() const
{
    return m_redoSteps.empty() ? QString() : m_redoSteps.back().text;
}

}   // namespace pdf

#include "moc_pdfappscanworkspace.cpp"
