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

#include "pdfapptoolgui_preparescans.h"
#include "pdfappcommand.h"
#include "pdfappcommandavailability.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfapplocale.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrkeys.h"
#include "pdfappocrworkspace.h"
#include "pdfapppreparecanvas.h"
#include "pdfapppreparelist.h"
#include "pdfapppreparepage.h"
#include "pdfapppreparepanel.h"
#include "pdfappprepareresult.h"
#include "pdfapppreparetable.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumenttoolshell.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfocrrepository.h"
#include "pdfocrsettings.h"
#include "pdfscanpreparationsession.h"

#include <QAction>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include <cmath>
#include <limits>
#include <set>
#include <vector>

namespace pdf
{

/// The registration of the tool and the factory of its session
class PDFAppToolGUIPrepareScansHelper
{
public:
    PDFAppToolGUIPrepareScansHelper() = delete;

    static bool s_isRegistered;
    static PDFAppToolGUIPrepareScans::SessionFactory s_sessionFactory;

    /// Two polls of the detection say the same
    static bool isSameProgress(const PDFScanPreparationDetectionProgress& left, const PDFScanPreparationDetectionProgress& right)
    {
        return left.isRunning == right.isRunning && left.isStopping == right.isStopping && left.totalPages == right.totalPages &&
               left.finishedPages == right.finishedPages && left.failedPages == right.failedPages;
    }

    static QString formatMillimeters(double points)
    {
        return PDFAppLocale::getUiLocale().toString(std::isfinite(points) ? points * 25.4 / 72.0 : 0.0, 'f', 0);
    }
};

bool PDFAppToolGUIPrepareScansHelper::s_isRegistered = false;
PDFAppToolGUIPrepareScans::SessionFactory PDFAppToolGUIPrepareScansHelper::s_sessionFactory;

PDFAppToolGUIPrepareScans::PDFAppToolGUIPrepareScans(QObject* parent) :
    BaseClass(parent)
{
    // The target of Undo and Redo exists before the shell enters the tool (it reads it once); the session is given to
    // it when it is made
    m_undoTarget = new PDFAppPrepareUndoTarget(this);
    connect(m_undoTarget, &PDFAppPrepareUndoTarget::refused, this, &PDFAppToolGUIPrepareScans::onUndoRefused);

    // R13c-10: Undo and Redo follow the lock of the detection (a child: plain connection)
    connect(this, &PDFAppToolGUIPrepareScans::detectionStateChanged, m_undoTarget, &PDFAppPrepareUndoTarget::updateLock);

    // The poll of the detection: runs only while the session detects
    m_detectionTimer = new QTimer(this);
    m_detectionTimer->setInterval(DETECTION_POLL_INTERVAL);
    connect(m_detectionTimer, &QTimer::timeout, this, &PDFAppToolGUIPrepareScans::onDetectionPoll);

    // The current page reaches the views of the host (they emit nothing back); connected first, so it runs before
    // the slots of the parts
    connect(this, &PDFAppToolGUIPrepareScans::currentPageChanged, this, &PDFAppToolGUIPrepareScans::onCurrentPageChanged);
}

PDFAppToolGUIPrepareScans::~PDFAppToolGUIPrepareScans()
{

}

void PDFAppToolGUIPrepareScans::registerPrepareScansTools(bool isRegistered)
{
    if (PDFAppToolGUIPrepareScansHelper::s_isRegistered == isRegistered)
    {
        return;
    }

    const QString toolId = QString::fromLatin1(PDFDocumentToolPrepareScans::TOOL_ID);
    PDFAppToolGUIPrepareScansHelper::s_isRegistered = isRegistered;
    if (isRegistered)
    {
        // The core tool first, then the GUI: the page of a tool is registered only for a tool with
        // an implementation
        if (!PDFDocumentToolRegistry::isImplemented(toolId))
        {
            PDFDocumentToolRegistry::registerTool(std::make_shared<PDFDocumentToolPrepareScans>());
        }
        if (!PDFDocumentToolGUIRegistry::getFactory(toolId))
        {
            PDFDocumentToolGUIRegistry::registerFactory(toolId, std::make_shared<PDFDocumentToolGUIFactoryOf<PDFAppToolGUIPrepareScans>>());
        }
    }
    else
    {
        // An open tool keeps its GUI and its shell until it is closed; only a new entry of its
        // route finds no page
        PDFDocumentToolGUIRegistry::unregisterFactory(toolId);
        PDFDocumentToolRegistry::unregisterTool(toolId);
    }
}

bool PDFAppToolGUIPrepareScans::isPrepareScansToolRegistered()
{
    return PDFAppToolGUIPrepareScansHelper::s_isRegistered;
}

void PDFAppToolGUIPrepareScans::setSessionFactory(SessionFactory factory)
{
    PDFAppToolGUIPrepareScansHelper::s_sessionFactory = std::move(factory);
}

QString PDFAppToolGUIPrepareScans::getNotBuiltStatusText()
{
    return tr("Prepare Scanned Pages is not available yet");
}

PDFAppPrepareCanvasHost* PDFAppToolGUIPrepareScans::getCanvasHost() const
{
    return m_canvasZone.data();
}

PDFAppPreparePageCanvas* PDFAppToolGUIPrepareScans::getPageCanvas() const
{
    return m_pageCanvas.data();
}

PDFAppPrepareTableView* PDFAppToolGUIPrepareScans::getTableView() const
{
    return m_tableView.data();
}

PDFAppPrepareResultView* PDFAppToolGUIPrepareScans::getResultView() const
{
    return m_resultView.data();
}

bool PDFAppToolGUIPrepareScans::ensureSession()
{
    if (m_session)
    {
        return true;
    }

    if (!getShell())
    {
        return false;
    }

    // A child: it lives as long as the GUI. A session of a test factory is made a child too,
    // whatever parent the factory gave it.
    PDFScanPreparationSession* session = PDFAppToolGUIPrepareScansHelper::s_sessionFactory ? PDFAppToolGUIPrepareScansHelper::s_sessionFactory(this) : new PDFScanPreparationSession(this);
    if (!session)
    {
        return false;
    }

    if (session->parent() != this)
    {
        session->setParent(this);
    }

    m_session = session;
    m_undoTarget->setSession(session);

    // A child: plain connections (the retire disconnects them)
    connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppToolGUIPrepareScans::onSessionRevisionChanged);
    connect(session, &PDFScanPreparationSession::pageChanged, this, &PDFAppToolGUIPrepareScans::onSessionPageChanged);
    connect(session, &PDFScanPreparationSession::pagesChanged, this, &PDFAppToolGUIPrepareScans::onSessionPagesChanged);
    connect(session, &PDFScanPreparationSession::detectionFinished, this, &PDFAppToolGUIPrepareScans::onSessionDetectionFinished);
    connect(session, &PDFScanPreparationSession::undoChanged, this, &PDFAppToolGUIPrepareScans::onSessionUndoChanged);

    // The stored defaults, then the revision of the tab
    QPointer<PDFAppToolGUIPrepareScans> self(this);
    loadDefaults();
    if (self && m_session)
    {
        updateRevision();
    }
    return self && m_session;
}

void PDFAppToolGUIPrepareScans::loadDefaults()
{
    PDFAppContext* context = getContext();
    if (!m_session || !context || !context->getDatabase())
    {
        return;
    }

    // ONE object of the storage of the OCR tools (a stored value is untrusted: fromJson bounds every field)
    PDFOcrRepository repository(context->getDatabase());
    const PDFOCRSettings settings(&repository);
    const QJsonObject object = settings.readObject(PDFOCRSettings::SCOPE_PREPARE_SCANS, QString::fromLatin1(PDFScanPreparationDefaults::STORAGE_NAME));
    if (!object.isEmpty())
    {
        m_session->setDefaults(PDFScanPreparationDefaults::fromJson(object));
    }
}

PDFOCRPartOutcome PDFAppToolGUIPrepareScans::setDefaults(const PDFScanPreparationDefaults& defaults)
{
    if (!m_session)
    {
        return PDFOCRPartOutcome::refused(getNotBuiltStatusText());
    }

    QPointer<PDFAppToolGUIPrepareScans> self(this);
    const PDFOCRPartOutcome outcome = m_session->setDefaults(defaults);
    if (!self || !outcome.isDone())
    {
        return outcome;
    }

    // Stored for the next start; the grid and the texts follow
    PDFAppContext* context = getContext();
    if (context && context->getDatabase())
    {
        PDFOcrRepository repository(context->getDatabase());
        PDFOCRSettings settings(&repository);
        settings.writeObject(PDFOCRSettings::SCOPE_PREPARE_SCANS, QString::fromLatin1(PDFScanPreparationDefaults::STORAGE_NAME), m_session->getDefaults().toJson());
    }
    if (m_pageCanvas)
    {
        m_pageCanvas->update();
    }
    updateShellState();
    return outcome;
}

void PDFAppToolGUIPrepareScans::updateRevision()
{
    const PDFAppDocument* document = getShell() ? getDocument() : nullptr;
    const PDFDocumentPointer pdfDocument = document ? document->getDocument() : PDFDocumentPointer();
    if (!m_session || !pdfDocument)
    {
        return;
    }
    if (pdfDocument.data() == m_document && document->getVersion() == m_documentVersion)
    {
        // The same version again
        return;
    }

    // How the tab renders its pages now (the layers, the engine, its color management): values frozen in the
    // environment of the revision
    const PDFAppToolHost* host = getHost();
    const PDFAppToolRunEnvironment environment = host ? host->createEnvironment() : PDFAppToolRunEnvironment();
    PDFOCRRevisionSettings settings;
    settings.document = pdfDocument;
    settings.cms = environment.cms;
    if (environment.rendering.layerStates)
    {
        settings.optionalContentStates = *environment.rendering.layerStates;
    }
    if (environment.rendering.engine)
    {
        settings.rendererEngine = *environment.rendering.engine;
    }

    PDFOCRRevisionEnvironmentPointer revision = PDFOCRRevisionEnvironment::create(settings);
    if (!revision)
    {
        return;
    }

    m_environment = revision;
    m_facts = PDFAppOcrWorkspace::createFacts(pdfDocument.data(), document->getFilePath());
    m_document = pdfDocument.data();
    m_documentVersion = document->getVersion();
    if (m_currentPage < 0)
    {
        // The page of the view of the tab is the first current page
        m_currentPage = host ? qMax<PDFInteger>(0, host->getCurrentPage()) : 0;
    }

    // The session tells its parts (revisionChanged); a drag, a detection and a menu of the old revision end in their
    // slots
    QPointer<PDFAppToolGUIPrepareScans> self(this);
    m_session->setRevision(m_environment, m_facts);
    if (!self || !m_session)
    {
        return;
    }

    // A session that took no revision (or told nothing) has no page to show
    const PDFInteger pageCount = m_session->getPageCount();
    const PDFInteger page = pageCount > 0 ? qBound<PDFInteger>(0, m_currentPage, pageCount - 1) : -1;
    if (page != m_currentPage)
    {
        m_currentPage = page;

        // The last statement
        Q_EMIT currentPageChanged();
    }
}

void PDFAppToolGUIPrepareScans::setCurrentPage(PDFInteger pageIndex)
{
    if (!m_session || pageIndex < 0 || pageIndex >= m_session->getPageCount() || pageIndex == m_currentPage)
    {
        return;
    }

    m_currentPage = pageIndex;
    m_message.clear();
    updateStatusText();

    // The last statement
    Q_EMIT currentPageChanged();
}

PDFOCRPartOutcome PDFAppToolGUIPrepareScans::startDetection()
{
    PDFScanPreparationSession* session = m_session.data();
    if (!session || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(getNotBuiltStatusText());
    }

    // The checked pages, the current page first (bounded by the pages)
    const std::set<PDFInteger> checked = session->getCheckedPages();
    if (checked.empty())
    {
        const PDFOCRPartOutcome outcome = PDFOCRPartOutcome::refused(tr("No page is checked."));
        showMessage(outcome.reason);
        return outcome;
    }

    std::vector<PDFInteger> pages;
    pages.reserve(checked.size());
    if (checked.count(m_currentPage))
    {
        pages.push_back(m_currentPage);
    }
    for (const PDFInteger pageIndex : checked)
    {
        if (pageIndex != m_currentPage)
        {
            pages.push_back(pageIndex);
        }
    }

    // The last call
    return startDetection(pages);
}

PDFOCRPartOutcome PDFAppToolGUIPrepareScans::startDetection(const std::vector<PDFInteger>& pages)
{
    PDFScanPreparationSession* session = m_session.data();
    if (!session || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome::refused(getNotBuiltStatusText());
    }

    // One detection at a time (also between two calls of a chain); the reason is the one of the disabled controls
    if (isOwnRunActive())
    {
        const PDFOCRPartOutcome outcome = PDFOCRPartOutcome::refused(getConfirmDisabledReason());

        // The last call
        showMessage(outcome.reason);
        return outcome;
    }

    // The pages of the chain in their order, each once (bound: the pages of the session)
    const PDFInteger pageCount = session->getPageCount();
    std::vector<PDFInteger> chain;
    chain.reserve(qMin(pages.size(), size_t(qMax(pageCount, PDFInteger(0)))));
    std::set<PDFInteger> takenPages;
    for (const PDFInteger pageIndex : pages)
    {
        if (pageIndex >= 0 && pageIndex < pageCount && takenPages.insert(pageIndex).second)
        {
            chain.push_back(pageIndex);
        }
    }
    if (chain.empty())
    {
        const PDFOCRPartOutcome outcome = PDFOCRPartOutcome::refused(tr("The document has no page to prepare."));

        // The last call
        showMessage(outcome.reason);
        return outcome;
    }

    // ONE click detects every page asked: a chain of calls of the session, each of at most MAXIMUM_DETECTION_PAGES
    // pages (bound of one work of the session), the next one after detectionFinished; its totals start at 0 of its
    // pages. A refusal (no revision) is shown with its reason.
    m_detectionPages = std::move(chain);
    m_detectionCursor = 0;
    m_detectionTotal = int(qMin<size_t>(m_detectionPages.size(), size_t(std::numeric_limits<int>::max())));
    m_detectionDone = 0;
    m_detectionChunk = 0;
    m_detectionRevision = session->getRevision();
    m_isDetectionStopRequested = false;

    QPointer<PDFAppToolGUIPrepareScans> self(this);
    const PDFOCRPartOutcome outcome = startDetectionChunk();
    if (!self)
    {
        return outcome;
    }
    if (!outcome.isDone())
    {
        clearDetectionChain();
    }

    m_message = outcome.isDone() ? QString() : outcome.reason;

    // The last call: the poll starts, the shell and the parts follow
    updateDetectionPoll();
    return outcome;
}

PDFOCRPartOutcome PDFAppToolGUIPrepareScans::startDetectionChunk()
{
    PDFScanPreparationSession* session = m_session.data();
    if (!session || m_detectionCursor >= m_detectionPages.size())
    {
        return PDFOCRPartOutcome::refused(getNotBuiltStatusText());
    }

    // Bound: MAXIMUM_DETECTION_PAGES pages per call; the chain is linear in the checked pages
    const size_t count = qMin(m_detectionPages.size() - m_detectionCursor, size_t(PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES));
    const std::vector<PDFInteger> chunk(m_detectionPages.cbegin() + std::ptrdiff_t(m_detectionCursor), m_detectionPages.cbegin() + std::ptrdiff_t(m_detectionCursor + count));
    const PDFOCRPartOutcome outcome = session->startDetection(chunk);
    if (outcome.isDone())
    {
        m_detectionCursor += count;
        m_detectionChunk = int(count);
    }
    return outcome;
}

void PDFAppToolGUIPrepareScans::clearDetectionChain()
{
    // R13c-1: nothing of the chain stays for the next one (its totals neither)
    m_detectionPages.clear();
    m_detectionCursor = 0;
    m_detectionTotal = 0;
    m_detectionDone = 0;
    m_detectionChunk = 0;
    m_isDetectionQueued = false;
}

void PDFAppToolGUIPrepareScans::onNextDetectionQueued()
{
    if (!m_isDetectionQueued)
    {
        return;
    }
    m_isDetectionQueued = false;
    if (PDFDeferredDeletion::isRetired(this) || !m_session)
    {
        return;
    }

    // Stop, a new revision or the end of the pages meanwhile: the chain ends, the detected values stay
    if (m_isDetectionStopRequested || m_session->getRevision() != m_detectionRevision || m_detectionCursor >= m_detectionPages.size())
    {
        clearDetectionChain();
        updateDetectionPoll();
        return;
    }

    QPointer<PDFAppToolGUIPrepareScans> self(this);
    const PDFOCRPartOutcome outcome = startDetectionChunk();
    if (!self)
    {
        return;
    }
    if (!outcome.isDone())
    {
        clearDetectionChain();
        m_message = outcome.reason;
    }

    // The last call
    updateDetectionPoll();
}

PDFScanPreparationDetectionProgress PDFAppToolGUIPrepareScans::getChainProgress() const
{
    PDFScanPreparationDetectionProgress progress;
    if (!m_session)
    {
        return progress;
    }

    if (m_session->isDetecting())
    {
        // The call that runs, counted over the chain: the pages of the finished calls before it
        progress = m_session->getDetectionProgress();
        if (m_detectionTotal > 0)
        {
            progress.totalPages = m_detectionTotal;
            progress.finishedPages = qMin(progress.totalPages, m_detectionDone + progress.finishedPages);
        }
        progress.isStopping = progress.isStopping || m_isDetectionStopRequested;
    }
    else if (m_isDetectionQueued)
    {
        // Between two calls of the chain
        progress.isRunning = true;
        progress.isStopping = m_isDetectionStopRequested;
        progress.totalPages = m_detectionTotal;
        progress.finishedPages = m_detectionDone;
    }
    return progress;
}

void PDFAppToolGUIPrepareScans::showMessage(const QString& text)
{
    if (m_message == text)
    {
        return;
    }

    m_message = text;
    updateStatusText();

    // The last statement
    Q_EMIT messageChanged();
}

bool PDFAppToolGUIPrepareScans::isDetectionPolled() const
{
    return m_detectionTimer && m_detectionTimer->isActive();
}

void PDFAppToolGUIPrepareScans::updateDetectionPoll()
{
    const bool isDetecting = m_session && !PDFDeferredDeletion::isRetired(this) && isOwnRunActive();
    if (isDetecting && !m_detectionTimer->isActive())
    {
        m_detectionTimer->start();
    }
    else if (!isDetecting && m_detectionTimer->isActive())
    {
        m_detectionTimer->stop();
    }
    m_detectionProgress = isDetecting ? getChainProgress() : PDFScanPreparationDetectionProgress();

    updateAnnouncedWork();

    // R13c-10: the table view follows the one predicate (the canvas and Undo / Redo read it themselves)
    if (PDFAppPrepareTableView* table = m_tableView.data())
    {
        table->setEditLocked(isDetecting, PDFAppPreparePanelTexts::getDetectingReason());
    }

    QPointer<PDFAppToolGUIPrepareScans> self(this);
    updateShellState();
    if (self)
    {
        // The last statement
        Q_EMIT detectionStateChanged();
    }
}

void PDFAppToolGUIPrepareScans::updateAnnouncedWork()
{
    PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(m_canvasZone.data());
    if (!announcer || !announcer->isWorkWanted())
    {
        return;
    }

    PDFAppOcrAnnouncer::Work work;
    work.isRunning = m_detectionProgress.isRunning;
    work.isStopping = m_detectionProgress.isStopping;
    work.done = m_detectionProgress.finishedPages;
    work.total = m_detectionProgress.totalPages;
    work.name = tr("Detection");
    work.startText = m_detectionProgress.totalPages == 1 ? tr("The detection has started: %Ln page.", nullptr, m_detectionProgress.totalPages) : tr("The detection has started: %Ln pages.", nullptr, m_detectionProgress.totalPages);
    work.stopText = tr("The detection is being stopped. The detected values stay.");
    if (!m_message.isEmpty())
    {
        // The next pages of the detection were refused
        work.endText = m_message;
    }
    else if (m_session && m_session->getRevision() != m_detectionRevision)
    {
        work.endText = tr("The detection has ended, the document was changed.");
    }
    else
    {
        work.endText = m_isDetectionStopRequested ? tr("The detection was stopped. The detected values stay.") : tr("The detection has finished.");
    }
    announcer->updateWork(work);
}

void PDFAppToolGUIPrepareScans::onDetectionPoll()
{
    if (!m_session || PDFDeferredDeletion::isRetired(this))
    {
        m_detectionTimer->stop();
        return;
    }

    if (!isOwnRunActive())
    {
        // The end comes by detectionFinished; the poll stops at once anyway
        updateDetectionPoll();
        return;
    }

    // Only a change of the polled values is told (the card, the header, the Stop button)
    const PDFScanPreparationDetectionProgress progress = getChainProgress();
    if (!PDFAppToolGUIPrepareScansHelper::isSameProgress(progress, m_detectionProgress))
    {
        // The last call
        updateDetectionPoll();
    }
}

QString PDFAppToolGUIPrepareScans::getPageStatusText(PDFInteger pageIndex, const PDFScanPreparationPageSettings& settings, const PDFScanPreparationPageFacts& facts)
{
    const QString page = PDFAppLocale::formatNumber(qint64(pageIndex) + 1);
    if (settings.splitMode != PDFScanPreparationPageSettings::SplitMode::None)
    {
        // Frame r1.4
        return tr("Page %1: a two-page spread · drag the orange split line, the gutter band is left out of both pages").arg(page);
    }

    // Frame r1.0: "Page 3: skew 1.84° detected · crop to content with 5 mm margin · drag the handles or the split line
    // on the page"
    QStringList parts;
    if (facts.isDetected && std::isfinite(facts.detectedSkew))
    {
        parts << tr("Page %1: skew %2° detected").arg(page, PDFAppLocale::getUiLocale().toString(facts.detectedSkew, 'f', 2));
    }
    else
    {
        parts << tr("Page %1: not detected yet").arg(page);
    }

    const QString margin = PDFAppToolGUIPrepareScansHelper::formatMillimeters(settings.cropMargin);
    switch (settings.cropMode)
    {
        case PDFScanPreparationPageSettings::CropMode::Automatic:
            parts << tr("crop to content with %1 mm margin").arg(margin);
            break;
        case PDFScanPreparationPageSettings::CropMode::SameSize:
            parts << tr("same size on all pages with %1 mm margin").arg(margin);
            break;
        case PDFScanPreparationPageSettings::CropMode::Manual:
            parts << tr("manual crop");
            break;
        case PDFScanPreparationPageSettings::CropMode::None:
            break;
    }
    parts << tr("drag the handles or the split line on the page");
    return parts.join(QStringLiteral(" · "));
}

QString PDFAppToolGUIPrepareScans::getDetectingStatusText(const PDFScanPreparationDetectionProgress& progress)
{
    return tr("Detecting the skew, the content and the spine of the checked pages… %1 of %2").arg(PDFAppLocale::formatNumber(progress.finishedPages), PDFAppLocale::formatNumber(progress.totalPages));
}

QString PDFAppToolGUIPrepareScans::getGridStatusText(double gridSpacing)
{
    const QLocale locale = PDFAppLocale::getUiLocale();
    return tr("Grid %1 mm · keys [ and ] rotate by %2°, with Shift by %3°").arg(PDFAppToolGUIPrepareScansHelper::formatMillimeters(gridSpacing),
                                                                                    locale.toString(PDFScanPreparationSession::ANGLE_STEP, 'f', 2),
                                                                                    locale.toString(PDFScanPreparationSession::ANGLE_STEP * 10.0, 'f', 1));
}

QString PDFAppToolGUIPrepareScans::getDetectionStopText(const PDFScanPreparationDetectionProgress& progress)
{
    return progress.isStopping ? tr("Stopping…") : tr("Stop (%1/%2)").arg(PDFAppLocale::formatNumber(progress.finishedPages), PDFAppLocale::formatNumber(progress.totalPages));
}

QString PDFAppToolGUIPrepareScans::getConfirmDisabledReason() const
{
    if (!m_session)
    {
        return getNotBuiltStatusText();
    }
    if (isOwnRunActive())
    {
        return tr("Wait until the detection ends or stop it.");
    }

    const PDFScanPreparationForecast forecast = m_session->getForecast();
    if (!forecast.outcome.isDone())
    {
        return forecast.outcome.reason.isEmpty() ? getNotBuiltStatusText() : forecast.outcome.reason;
    }
    if (!forecast.canPrepare())
    {
        return tr("No page would change. Detect the checked pages or change the settings of a page.");
    }
    return QString();
}

QWidget* PDFAppToolGUIPrepareScans::createToolActions(QWidget* parent)
{
    ensureSession();
    PDFAppPreparePageToolbar* toolbar = new PDFAppPreparePageToolbar(this, parent);
    toolbar->setObjectName(QLatin1String(ZONE_TOOLBAR));
    toolbar->attachHost(m_canvasZone.data());
    m_toolbarZone = toolbar;
    return toolbar;
}

QWidget* PDFAppToolGUIPrepareScans::createLeftPanel(QWidget* parent)
{
    ensureSession();
    m_pagesZone = new PDFAppPreparePagesPanel(this, parent);
    return m_pagesZone.data();
}

QWidget* PDFAppToolGUIPrepareScans::createRightPanel(QWidget* parent)
{
    ensureSession();
    m_panelZone = new PDFAppPrepareSettingsPanel(this, parent);
    return m_panelZone.data();
}

QWidget* PDFAppToolGUIPrepareScans::createCanvasPage(QWidget* parent)
{
    ensureSession();
    PDFAppPrepareCanvasHost* host = new PDFAppPrepareCanvasHost(parent);
    host->setObjectName(QLatin1String(ZONE_CANVAS));
    m_canvasZone = host;

    // The page view (the default kind)
    PDFAppPreparePageCanvas* canvas = new PDFAppPreparePageCanvas(this, host);
    host->setView(PDFAppPrepareViewKind::Page, canvas);
    m_pageCanvas = canvas;
    installCanvasKeys(canvas);

    // ---- WIRE: the views of PREPVIEWS - the table (r1.2) and the result (r1.3) over the session, children of the host
    // (so in the subtree the shell owns and retires with the tool); the current page both ways, their status texts
    PDFAppPrepareTableView* table = new PDFAppPrepareTableView(m_session.data(), host);
    table->setCurrentPage(m_currentPage);
    table->setEditLocked(isOwnRunActive(), PDFAppPreparePanelTexts::getDetectingReason());
    host->setView(PDFAppPrepareViewKind::Table, table);
    m_tableView = table;
    PDFAppPrepareResultView* result = new PDFAppPrepareResultView(m_session.data(), host);
    result->setCurrentPage(m_currentPage);
    host->setView(PDFAppPrepareViewKind::Result, result);
    m_resultView = result;
    PDFDeferredDeletion::connect(table, &PDFAppPrepareTableView::currentPageChanged, this, &PDFAppToolGUIPrepareScans::onTableCurrentPageChanged);
    PDFDeferredDeletion::connect(table, &PDFAppPrepareTableView::statusTextChanged, this, &PDFAppToolGUIPrepareScans::onViewStatusTextChanged);
    PDFDeferredDeletion::connect(result, &PDFAppPrepareResultView::statusTextChanged, this, &PDFAppToolGUIPrepareScans::onViewStatusTextChanged);

    // The kind the user had (the zone is made again after a change of the language); the parts are outside of the
    // subtree of the GUI
    host->setCurrentKind(PDFAppPrepareViewKind(m_viewKind));
    PDFDeferredDeletion::connect(host, &PDFAppPrepareCanvasHost::currentKindChanged, this, &PDFAppToolGUIPrepareScans::onViewKindChanged);
    PDFDeferredDeletion::connect(canvas, &PDFAppPreparePageCanvas::refusalChanged, this, &PDFAppToolGUIPrepareScans::onCanvasRefusalChanged);
    PDFDeferredDeletion::connect(canvas, &PDFAppPreparePageCanvas::zoomChanged, this, &PDFAppToolGUIPrepareScans::onCanvasZoomChanged);
    if (PDFAppPreparePageToolbar* toolbar = qobject_cast<PDFAppPreparePageToolbar*>(m_toolbarZone.data()))
    {
        toolbar->attachHost(host);
    }
    return host;
}

QString PDFAppToolGUIPrepareScans::getConfirmText() const
{
    // Frames convert-prepare-scans*
    return tr("Prepare Pages");
}

QString PDFAppToolGUIPrepareScans::getConfirmIconName() const
{
    return QStringLiteral("check");
}

bool PDFAppToolGUIPrepareScans::isConfirmEnabled() const
{
    // Enabled when a page would change, no detection runs and the question r1.7 is not open
    return m_session && !isOwnRunActive() && !m_layerQuestion && m_session->getForecast().canPrepare();
}

QString PDFAppToolGUIPrepareScans::getStatusText() const
{
    if (!m_session)
    {
        return getNotBuiltStatusText();
    }
    if (isOwnRunActive())
    {
        // Frame r1.1
        return getDetectingStatusText(m_detectionProgress);
    }
    if (!m_message.isEmpty())
    {
        return m_message;
    }

    const PDFAppPrepareCanvasHost* host = m_canvasZone.data();
    if (host && host->getCurrentKind() == PDFAppPrepareViewKind::Table && m_tableView)
    {
        // Frame r1.2: "Table view · sorted by detected skew"
        return m_tableView->getStatusText();
    }
    if (host && host->getCurrentKind() == PDFAppPrepareViewKind::Result && m_resultView)
    {
        // Frame r1.3: "Result view · output pages of page 4"
        return m_resultView->getStatusText();
    }
    if (host && host->getCurrentKind() != PDFAppPrepareViewKind::Page)
    {
        return PDFAppPrepareCanvasHost::getViewName(host->getCurrentKind());
    }
    if (m_session->getForecast().outcome.status == PDFOCRPartStatus::NotBuilt)
    {
        return getNotBuiltStatusText();
    }
    if (m_currentPage < 0 || m_currentPage >= m_session->getPageCount())
    {
        return tr("The document has no page to prepare.");
    }

    // R13c-6: the page view says why "Prepare Pages" is disabled (the frames r1.2 / r1.3 of the other views keep their
    // texts); the text of the page while it is enabled
    if (!isConfirmEnabled())
    {
        const QString reason = getConfirmDisabledReason();
        if (!reason.isEmpty())
        {
            return reason;
        }
    }
    return getPageStatusText(m_currentPage, m_session->getPageSettings(m_currentPage), m_session->getPageFacts(m_currentPage));
}

bool PDFAppToolGUIPrepareScans::isOwnRunActive() const
{
    // A call of the session runs, or the next call of the chain is queued
    return m_session && (m_session->isDetecting() || m_isDetectionQueued);
}

void PDFAppToolGUIPrepareScans::stopOwnRun()
{
    if (!m_session)
    {
        return;
    }

    // "Stop keeps the detected values": the chain starts nothing more; the session returns at once; "Stopping…"
    // until detectionFinished. Between two calls the chain simply ends.
    m_isDetectionStopRequested = true;
    if (!m_session->isDetecting())
    {
        clearDetectionChain();
        updateDetectionPoll();
        return;
    }

    QPointer<PDFAppToolGUIPrepareScans> self(this);
    m_session->stopDetection();
    if (self)
    {
        onDetectionPoll();
    }
}

QString PDFAppToolGUIPrepareScans::getStopText() const
{
    return isOwnRunActive() ? getDetectionStopText(m_detectionProgress) : BaseClass::getStopText();
}

bool PDFAppToolGUIPrepareScans::isStopEnabled() const
{
    return isOwnRunActive() ? !m_detectionProgress.isStopping : BaseClass::isStopEnabled();
}

bool PDFAppToolGUIPrepareScans::confirmWithoutRun()
{
    // The answer of r1.7 is given: the run of the shell goes on (the queued confirm of onConfirmQueued)
    if (m_confirmedLayerAction.has_value())
    {
        return false;
    }

    if (!m_session || m_layerQuestion || m_isConfirmQueued || PDFDeferredDeletion::isRetired(this))
    {
        return true;
    }

    // R13c-3: a value being typed is a value of the run (Ctrl+Enter does not move the focus; the shell commits only its
    // own setting controls after this hook): the spins of the right panel and an open editor of the table view commit
    // first - each a write of the session, whose slots run - and the question is computed after them
    QPointer<PDFAppToolGUIPrepareScans> guard(this);
    if (PDFAppPrepareSettingsPanel* panel = qobject_cast<PDFAppPrepareSettingsPanel*>(m_panelZone.data()))
    {
        panel->commitPendingValues();
    }
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return true;
    }
    if (PDFAppPrepareTableView* table = m_tableView.data())
    {
        table->commitOpenEditor();
    }
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_session || m_layerQuestion || m_isConfirmQueued || !isConfirmEnabled())
    {
        // A commit that leaves nothing to prepare (or refused) runs nothing; its reason is in the status bar
        return true;
    }

    PDFScanPreparationSession* session = m_session.data();
    QWidget* parent = getDialogParent();
    if (!parent)
    {
        return true;
    }

    // "Prepare Pages" asks first (frame r1.7); without a changed page with a text layer from PDF4QT the question answers
    // Skip from the event loop and shows nothing. The answer is never inside of ask; the run is started from the event
    // loop with the plan of the answer, on the revision of the question only.
    m_questionDocument = m_document;
    m_questionVersion = m_documentVersion;
    m_questionRevision = session->getRevision();
    QPointer<PDFAppToolGUIPrepareScans> self(this);
    PDFAppPrepareLayerQuestion* question = PDFAppPrepareLayerQuestion::ask(session, m_facts, parent);
    if (!self)
    {
        return true;
    }

    // The question belongs to this GUI: the end of the tool closes it unanswered (it lies in the canvas area of the tab)
    PDFDeferredDeletion::setOwner(question, this);
    m_layerQuestion = question;
    PDFDeferredDeletion::connect(question, &PDFAppPrepareLayerQuestion::answered, this, &PDFAppToolGUIPrepareScans::onLayerAnswered);

    // The last call: the confirm button is disabled while the question is open
    updateShellState();
    return true;
}

void PDFAppToolGUIPrepareScans::onLayerAnswered(PDFAppPrepareLayerQuestion::Answer answer)
{
    m_layerQuestion = nullptr;
    if (PDFDeferredDeletion::isRetired(this) || !m_session)
    {
        return;
    }

    // Every answer is honored: Cancel runs nothing; Skip and Remove the Text Layer run with their plan. A revision that
    // came after the question (the question answers Cancel itself while it is open) runs nothing either.
    const std::optional<PDFScanPreparation::LayerAction> action = PDFAppPrepareLayerQuestion::toLayerAction(answer);
    const bool isSameRevision = m_document == m_questionDocument && m_documentVersion == m_questionVersion && m_session->getRevision() == m_questionRevision;
    if (!action.has_value() || !isSameRevision)
    {
        updateShellState();
        return;
    }

    m_confirmedLayerAction = action;

    // The answer is delivered inside of the end of the dialog: the shell runs from the event loop
    if (!m_isConfirmQueued)
    {
        m_isConfirmQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppToolGUIPrepareScans::onConfirmQueued, Qt::QueuedConnection);
    }
}

void PDFAppToolGUIPrepareScans::onConfirmQueued()
{
    m_isConfirmQueued = false;
    PDFDocumentToolShell* shell = getShell();
    if (PDFDeferredDeletion::isRetired(this) || !shell || !m_session || !m_confirmedLayerAction.has_value())
    {
        m_confirmedLayerAction.reset();
        return;
    }

    // A new version of the document between the answer and now: nothing planned on the old revision runs
    if (m_document != m_questionDocument || m_documentVersion != m_questionVersion || m_session->getRevision() != m_questionRevision)
    {
        m_confirmedLayerAction.reset();
        updateShellState();
        return;
    }

    // The run of the shell with the plan of the answer (prepareEnvironment); a confirmation the shell does not take now
    // (another state, the owner password asked) forgets the answer - the next press asks again. The last call but the
    // reset.
    QPointer<PDFAppToolGUIPrepareScans> guard(this);
    shell->confirm();
    if (guard)
    {
        m_confirmedLayerAction.reset();
    }
}

QWidget* PDFAppToolGUIPrepareScans::getDialogParent() const
{
    // The canvas area of the tab (the scrim of the dialogs of a tool), else the window of a zone
    PDFAppToolHost* host = getShell() ? getHost() : nullptr;
    if (QWidget* area = host ? host->getCanvasArea() : nullptr)
    {
        return area;
    }
    for (QWidget* zone : { static_cast<QWidget*>(m_canvasZone.data()), m_toolbarZone.data(), m_panelZone.data(), m_pagesZone.data() })
    {
        if (zone)
        {
            return zone->window();
        }
    }
    return nullptr;
}

void PDFAppToolGUIPrepareScans::prepareEnvironment(PDFAppToolRunEnvironment* environment) const
{
    BaseClass::prepareEnvironment(environment);
    if (environment && m_session)
    {
        // ONE plan per run: the run gets its own instance of the tool with the plan of the session (no other run
        // reaches it), made with the answer of the question r1.7 (confirmWithoutRun); a run without an answer (none is
        // started so) skips the changed pages with a text layer - Skip changes nothing on them
        environment->runTool = std::make_shared<PDFDocumentToolPrepareScans>(m_session->createPlan(m_confirmedLayerAction.value_or(PDFScanPreparation::LayerAction::Skip)));
    }
}

std::vector<PDFSecurityHandler::Permission> PDFAppToolGUIPrepareScans::getRunPermissions() const
{
    // R13c-2, ISO 32000-2 Table 22: every run changes the pages (bit 4, Modify); a run that splits a page inserts one
    // (bit 11, Assemble - the rule of PDFDocumentToolPrepareScans::getRequiredPermissions). The run is the one of the
    // answer of r1.7 (asked after it, onConfirmQueued): its split pages are those of the facts of that answer (a Skip
    // leaves a split page with a text layer as it is), so no plan is made for the question. R13d-2: the facts of an answer
    // split a page exactly when its plan does (PDFScanPreparationToolPlan::hasSplitPage, the rule of the core: the plan
    // of Skip gives such a page its single unchanged output) - the row runPermissionsFollowThePlan compares both.
    std::vector<PDFSecurityHandler::Permission> permissions = BaseClass::getRunPermissions();
    permissions.push_back(PDFSecurityHandler::Permission::Modify);
    if (m_session && PDFAppPrepareFacts::create(m_session.data(), m_confirmedLayerAction.value_or(PDFScanPreparation::LayerAction::Skip)).getSplitPages() > 0)
    {
        permissions.push_back(PDFSecurityHandler::Permission::Assemble);
    }
    return permissions;
}

void PDFAppToolGUIPrepareScans::fillResultInput(PDFAppToolResultInput* input) const
{
    BaseClass::fillResultInput(input);
    if (!input)
    {
        return;
    }

    // r1.8 shows what was WRITTEN: the counts and the notes of the result of the run (owner 2026-12-20: the notes from the
    // run, not from the forecast); the facts of the run of the core are replaced by the rows of the frame (one home of
    // the texts: PDFAppPrepareFacts)
    const PDFAppPrepareFacts facts = PDFAppPrepareFacts::fromResult(input->result);
    facts.fill(input);
}

PDFAppToolUndoTarget* PDFAppToolGUIPrepareScans::getOwnUndoTarget()
{
    return m_undoTarget;
}

bool PDFAppToolGUIPrepareScans::hasUnsavedWork() const
{
    return m_session && m_session->hasChanges();
}

bool PDFAppToolGUIPrepareScans::isWorkOnlyInTool() const
{
    // The settings of the pages were made by hand or detected: a save of the document does not write them
    return true;
}

bool PDFAppToolGUIPrepareScans::isDocumentReloadDeferred() const
{
    // The settings belong to the pages of this version: other pages would start again without them, and a new version ends
    // the detection
    return hasUnsavedWork() || isOwnRunActive();
}

PDFAppToolCloseQuestion PDFAppToolGUIPrepareScans::getCloseQuestion() const
{
    // No frame: the generic question of the shell (owner 2026-11-20)
    PDFAppToolCloseQuestion question;
    if (!m_session)
    {
        return question;
    }

    const PDFScanPreparationForecast forecast = m_session->getForecast();
    // English has its singular in the source: no translation file is loaded for it
    if (forecast.outcome.isDone() && forecast.changedPages > 0)
    {
        question.title = forecast.changedPages == 1 ? tr("Discard the settings of %Ln changed page?", nullptr, forecast.changedPages)
                                                    : tr("Discard the settings of %Ln changed pages?", nullptr, forecast.changedPages);
    }
    else
    {
        question.title = tr("Discard the settings of the pages?");
    }
    question.text = tr("The pages of the document stay as they are; the detected values and the settings of the pages are lost.");
    question.keepText = tr("Keep Preparing");
    question.discardText = tr("Discard Settings");

    // An answer holds, while the detection changes further pages (owner 2026-12-26): its values come again by a new
    // detection. The settings made by hand are the work, about which a leave asks again.
    question.lostWork = QStringLiteral("settings");
    const PDFInteger pageCount = m_session->getPageCount();
    for (PDFInteger i = 0; i < pageCount; ++i)
    {
        const PDFScanPreparationPageSettings settings = m_session->getPageSettings(i);
        if (settings.isDeskewEdited)
        {
            question.lostWork += QStringLiteral(";%1 deskew %2 %3").arg(i).arg(int(settings.isDeskewOn)).arg(settings.deskewAngle);
        }
        if (settings.isSplitEdited)
        {
            question.lostWork += QStringLiteral(";%1 split %2 %3 %4 %5").arg(i).arg(int(settings.splitMode)).arg(settings.splitPosition).arg(settings.gutterWidth).arg(int(settings.isSecondFirst));
        }
        if (settings.isCropEdited)
        {
            const QRectF& crop = settings.manualCrop;
            question.lostWork += QStringLiteral(";%1 crop %2 %3 %4 %5 %6 %7").arg(i).arg(int(settings.cropMode)).arg(settings.cropMargin).arg(crop.x()).arg(crop.y()).arg(crop.width()).arg(crop.height());
        }
    }
    return question;
}

void PDFAppToolGUIPrepareScans::onDocumentChanged()
{
    BaseClass::onDocumentChanged();

    // A new version of the document under the tool: a new revision of the session (the last call - the slots of the
    // parts run)
    if (m_session && !PDFDeferredDeletion::isRetired(this))
    {
        updateRevision();
    }
}

PDFAppToolCommandState PDFAppToolGUIPrepareScans::getDocumentCommandState(const QString& commandId) const
{
    const bool isZoomCommand = commandId == PDFAppCommands::zoomIn() || commandId == PDFAppCommands::zoomOut() || commandId == PDFAppCommands::actualSize() ||
                               commandId == PDFAppCommands::fitPage() || commandId == PDFAppCommands::fitWidth() || commandId == PDFAppCommands::fitHeight();
    if (!isZoomCommand || PDFDeferredDeletion::isRetired(this))
    {
        return PDFAppToolCommandState::NotHandled;
    }

    // B-1: the zoom of the page view while it is shown (enabled until the bound itself, Fit Page and Actual Size
    // always); the other views and the zooms the page view has not are disabled
    const PDFAppPreparePageCanvas* canvas = m_pageCanvas.data();
    const PDFAppPrepareCanvasHost* host = m_canvasZone.data();
    const bool isPageShown = canvas && host && !PDFDeferredDeletion::isRetired(canvas) && host->getCurrentKind() == PDFAppPrepareViewKind::Page && canvas->getShownPage() >= 0;
    if (commandId == PDFAppCommands::fitWidth() || commandId == PDFAppCommands::fitHeight())
    {
        // The page view has no such zoom: it never works in this tool
        return PDFAppToolCommandState::NeverHere;
    }
    if (!isPageShown)
    {
        return PDFAppToolCommandState::Disabled;
    }

    constexpr qreal epsilon = 1e-9;
    if (commandId == PDFAppCommands::zoomIn())
    {
        return canvas->getZoom() < canvas->getMaximumZoom() - epsilon ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }
    if (commandId == PDFAppCommands::zoomOut())
    {
        return canvas->getZoom() > canvas->getMinimumZoom() + epsilon ? PDFAppToolCommandState::Enabled : PDFAppToolCommandState::Disabled;
    }
    return PDFAppToolCommandState::Enabled;
}

bool PDFAppToolGUIPrepareScans::handleDocumentCommand(const QString& commandId)
{
    PDFAppPreparePageCanvas* canvas = m_pageCanvas.data();
    if (!canvas || getDocumentCommandState(commandId) != PDFAppToolCommandState::Enabled)
    {
        return false;
    }

    // The canvas zooms itself; its zoomChanged updates the status bar and the commands (the last call)
    if (commandId == PDFAppCommands::zoomIn())
    {
        canvas->zoomIn();
    }
    else if (commandId == PDFAppCommands::zoomOut())
    {
        canvas->zoomOut();
    }
    else if (commandId == PDFAppCommands::actualSize())
    {
        canvas->zoomActualSize();
    }
    else
    {
        canvas->fitPage();
    }
    return true;
}

QString PDFAppToolGUIPrepareScans::getDocumentCommandReason(const QString& commandId) const
{
    const PDFAppPrepareCanvasHost* host = m_canvasZone.data();
    if (!m_session || m_session->getPageCount() <= 0)
    {
        return PDFAppCommandReasons::noPages();
    }
    if (host && host->getCurrentKind() != PDFAppPrepareViewKind::Page)
    {
        return tr("Return to the page view first");
    }
    if (commandId == PDFAppCommands::zoomIn())
    {
        return tr("Largest zoom");
    }
    if (commandId == PDFAppCommands::zoomOut())
    {
        return tr("Smallest zoom");
    }
    return BaseClass::getDocumentCommandReason(commandId);
}

QString PDFAppToolGUIPrepareScans::getConfirmRefusalReason() const
{
    // The status bar says the same in a sentence (getConfirmDisabledReason)
    if (isOwnRunActive())
    {
        return PDFAppCommandReasons::operationRunning();
    }
    if (m_session && m_session->getForecast().outcome.isDone() && !m_session->getForecast().canPrepare())
    {
        return tr("No page would change");
    }
    return BaseClass::getConfirmRefusalReason();
}

std::vector<PDFAppToolKeyGroup> PDFAppToolGUIPrepareScans::getKeyGroups() const
{
    using K = PDFAppOcrKeys;
    std::vector<PDFAppToolKeyGroup> groups = { PDFAppToolKeyGroup::createToolGroup() };
    const PDFAppPrepareCanvasHost* host = m_canvasZone.data();
    if (!m_session || !host || PDFDeferredDeletion::isRetired(this))
    {
        return groups;
    }

    if (host->getCurrentKind() == PDFAppPrepareViewKind::Table)
    {
        // The detection locks the values of the table, not its order
        PDFAppToolKeyGroup group = K::getKeyGroup(K::Part::PrepareTable);
        for (PDFAppToolKey& key : group.keys)
        {
            key.setAvailable(key.id != K::EditSkew || !isOwnRunActive(), PDFAppCommandReasons::operationRunning());
        }
        groups.push_back(std::move(group));
    }
    else if (host->getCurrentKind() == PDFAppPrepareViewKind::Page)
    {
        const bool hasPage = m_pageCanvas && m_pageCanvas->getShownPage() >= 0;
        const PDFScanPreparationPageSettings settings = hasPage ? m_session->getPageSettings(m_pageCanvas->getShownPage()) : PDFScanPreparationPageSettings();
        const bool isManualCrop = settings.cropMode == PDFScanPreparationPageSettings::CropMode::Manual && settings.manualCrop.isValid();
        PDFAppToolKeyGroup group = K::getKeyGroup(K::Part::PreparePage);
        for (PDFAppToolKey& key : group.keys)
        {
            switch (key.id)
            {
                case K::ZoomIn:
                case K::ZoomOut:
                {
                    const QString commandId = key.id == K::ZoomIn ? PDFAppCommands::zoomIn() : PDFAppCommands::zoomOut();
                    key.setAvailable(getDocumentCommandState(commandId) == PDFAppToolCommandState::Enabled, getDocumentCommandReason(commandId));
                    break;
                }

                case K::FitPage:
                    break;

                case K::Move:
                case K::Resize:
                    key.setAvailable(isManualCrop && !isOwnRunActive(), isOwnRunActive() ? PDFAppCommandReasons::operationRunning() : tr("Choose the crop Manual first"));
                    break;

                default:
                    key.setAvailable(!isOwnRunActive(), PDFAppCommandReasons::operationRunning());
                    break;
            }
        }
        if (!hasPage)
        {
            group.setUnavailable(PDFAppCommandReasons::noPages());
        }
        groups.push_back(std::move(group));
    }
    groups.push_back(getEditingKeyGroup(K::getKeyGroup(K::Part::PrepareList)));
    return groups;
}

QList<QKeySequence> PDFAppToolGUIPrepareScans::getFitPageShortcuts() const
{
    const PDFAppContext* context = getContext();
    const PDFAppCommandRegistry* registry = context ? context->getCommandRegistry() : nullptr;
    if (!registry)
    {
        return QList<QKeySequence>();
    }

    PDFAppCommandRegistry::UserShortcuts userShortcuts;
    if (context->getDatabase())
    {
        PDFDatabaseError error;
        userShortcuts = context->getShortcuts().getShortcuts(&error);
        if (error.isError())
        {
            userShortcuts.clear();
        }
    }

    const std::map<QString, QList<QKeySequence>> activeShortcuts = registry->getActiveShortcuts(userShortcuts);
    const auto it = activeShortcuts.find(PDFAppCommands::fitPage());
    return it != activeShortcuts.end() ? it->second : QList<QKeySequence>();
}

void PDFAppToolGUIPrepareScans::onShortcutsChanged()
{
    // The key changed in Settings works at once also in an open tool
    if (QAction* action = m_pageCanvas ? m_pageCanvas->findChild<QAction*>(QStringLiteral("preparePageKey:") + PDFAppCommands::fitPage(), Qt::FindDirectChildrenOnly) : nullptr)
    {
        action->setShortcuts(getFitPageShortcuts());
    }
}

void PDFAppToolGUIPrepareScans::installCanvasKeys(QWidget* canvas)
{
    followShortcuts();

    // A child of the page view (closed with it)
    QAction* action = new QAction(canvas);
    action->setObjectName(QStringLiteral("preparePageKey:") + PDFAppCommands::fitPage());
    action->setShortcuts(getFitPageShortcuts());
    action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    canvas->addAction(action);
    PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppToolGUIPrepareScans::onFitPageTriggered);
}

void PDFAppToolGUIPrepareScans::onFitPageTriggered()
{
    // As the command of the application: the page view zooms itself (the last call)
    if (!PDFDeferredDeletion::isRetired(this))
    {
        handleDocumentCommand(PDFAppCommands::fitPage());
    }
}

QString PDFAppToolGUIPrepareScans::getOwnTabPageText() const
{
    if (!m_session || m_currentPage < 0 || m_currentPage >= m_session->getPageCount())
    {
        return QString();
    }

    // "Page 3 of 48" (the page of the tool)
    return tr("Page %1 of %2").arg(PDFAppLocale::formatNumber(qint64(m_currentPage) + 1), PDFAppLocale::formatNumber(qint64(m_session->getPageCount())));
}

QString PDFAppToolGUIPrepareScans::getOwnTabZoomText() const
{
    // The zoom of the page view while it is shown ("151 %"); the table and the result view have none
    const PDFAppPreparePageCanvas* canvas = m_pageCanvas.data();
    const PDFAppPrepareCanvasHost* host = m_canvasZone.data();
    if (!canvas || !host || host->getCurrentKind() != PDFAppPrepareViewKind::Page || canvas->getShownPage() < 0)
    {
        return QString();
    }
    return canvas->getZoomText();
}

bool PDFAppToolGUIPrepareScans::hasOwnStatusItems() const
{
    // The items of the tool come with its canvas zone; until then the view of the tab shows its own
    return m_canvasZone && m_session;
}

void PDFAppToolGUIPrepareScans::onCanvasZoomChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The zoom item of the status bar, then the zoom commands (the last call: the slots of the tab run)
    QPointer<PDFAppToolGUIPrepareScans> self(this);
    updateStatusText();
    if (self && !PDFDeferredDeletion::isRetired(this))
    {
        updateDocumentCommands();
    }
}

bool PDFAppToolGUIPrepareScans::handleEscape()
{
    // Esc ends a drag of the page view without a write; otherwise the shell leaves the tool
    if (m_pageCanvas && m_pageCanvas->isDragging())
    {
        m_pageCanvas->cancelDrag();
        return true;
    }
    return BaseClass::handleEscape();
}

void PDFAppToolGUIPrepareScans::updateShellState()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The reason of a disabled "Prepare Pages" (R13c-6, owner 2026-12-19: the confirm button of the shell gets no tooltip
    // from the tool): the accessible description of the button and the status text of the tool (getStatusText)
    QPointer<PDFAppToolGUIPrepareScans> self(this);
    updateConfirmState();
    if (!self)
    {
        return;
    }

    const PDFAppToolToolbar* toolbar = getShell() ? getToolbar() : nullptr;
    if (QPushButton* confirm = toolbar ? toolbar->getConfirmButton() : nullptr)
    {
        confirm->setAccessibleDescription(isConfirmEnabled() ? QString() : getConfirmDisabledReason());
    }

    // An open question before leaving names the number of the changed pages: the detection goes on under it
    updateCloseQuestion();
    updateStatusText();
    if (self && !PDFDeferredDeletion::isRetired(this))
    {
        // The dot of the tab follows the changes of the pages (the last call)
        updateOwnTabState();
    }
}

void PDFAppToolGUIPrepareScans::onSessionRevisionChanged()
{
    if (!m_session || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The current page is kept by its index when the revision has it, else the last page; nothing of the old revision
    const PDFInteger pageCount = m_session->getPageCount();
    const PDFInteger oldPage = m_currentPage;
    m_currentPage = pageCount > 0 ? qBound<PDFInteger>(0, m_currentPage, pageCount - 1) : -1;
    m_message.clear();

    // A new revision cancels the detection (the session emits no detectionFinished then): the chain ends
    clearDetectionChain();

    QPointer<PDFAppToolGUIPrepareScans> self(this);
    updateDetectionPoll();
    if (self && oldPage != m_currentPage)
    {
        // The last statement
        Q_EMIT currentPageChanged();
    }
}

void PDFAppToolGUIPrepareScans::onSessionPageChanged(qint64 pageIndex)
{
    // The counts of the forecast and the texts of the current page (constant). The end of a detection reports up to 2 000
    // pages in one turn of the event loop: onSessionDetectionFinished follows them in the same turn and updates once
    Q_UNUSED(pageIndex);
    if (m_detectionChunk == 0)
    {
        updateShellState();
    }
}

void PDFAppToolGUIPrepareScans::onSessionPagesChanged()
{
    updateShellState();
}

void PDFAppToolGUIPrepareScans::onSessionDetectionFinished()
{
    // The call of the chain has ended: the next one from the event loop (never inside of the emission of the session),
    // unless the user stopped or every page was asked; then everything is restored (the poll stops, the confirm, the
    // sections and the header follow)
    m_detectionDone += m_detectionChunk;
    m_detectionChunk = 0;
    const bool isNext = !m_isDetectionStopRequested && m_session && !PDFDeferredDeletion::isRetired(this) && m_detectionCursor < m_detectionPages.size() &&
                        m_session->getRevision() == m_detectionRevision;
    if (isNext)
    {
        if (!m_isDetectionQueued)
        {
            m_isDetectionQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppToolGUIPrepareScans::onNextDetectionQueued, Qt::QueuedConnection);
        }
    }
    else
    {
        clearDetectionChain();
    }
    updateDetectionPoll();
}

void PDFAppToolGUIPrepareScans::onCurrentPageChanged()
{
    // The views show the page; they emit nothing back (no loop)
    if (PDFAppPrepareTableView* table = m_tableView.data())
    {
        table->setCurrentPage(m_currentPage);
    }
    if (PDFAppPrepareResultView* result = m_resultView.data())
    {
        result->setCurrentPage(m_currentPage);
    }
}

void PDFAppToolGUIPrepareScans::onTableCurrentPageChanged(qint64 pageIndex)
{
    // The user chose a row of the table (from the event loop): the current page of the tool (the last call)
    if (!PDFDeferredDeletion::isRetired(this))
    {
        setCurrentPage(PDFInteger(pageIndex));
    }
}

void PDFAppToolGUIPrepareScans::onViewStatusTextChanged()
{
    updateStatusText();
}

void PDFAppToolGUIPrepareScans::onSessionUndoChanged()
{
    updateShellState();
}

void PDFAppToolGUIPrepareScans::onCanvasRefusalChanged()
{
    // The reason of a refused drag or key; a drag or a key that was taken clears the message (a new command speaks)
    if (const PDFAppPreparePageCanvas* canvas = m_pageCanvas.data())
    {
        // The last call
        showMessage(canvas->getRefusalText());
    }
}

void PDFAppToolGUIPrepareScans::onViewKindChanged()
{
    if (const PDFAppPrepareCanvasHost* host = m_canvasZone.data())
    {
        m_viewKind = int(host->getCurrentKind());
    }
    m_message.clear();

    // The status, the zoom item and the zoom commands follow the view (B-1); the last call
    QPointer<PDFAppToolGUIPrepareScans> self(this);
    updateStatusText();
    if (self && !PDFDeferredDeletion::isRetired(this))
    {
        updateDocumentCommands();
    }
}

void PDFAppToolGUIPrepareScans::onUndoRefused(const QString& reason)
{
    showMessage(reason);
}

void PDFAppToolGUIPrepareScans::retire()
{
    BaseClass::retire();

    // Nothing waits and nothing is emitted: a late result of the detection or of the preview is
    // dropped by the session
    m_detectionTimer->stop();
    clearDetectionChain();
    m_confirmedLayerAction.reset();
    if (m_session)
    {
        m_session->disconnect(this);
        m_session->cancel();
    }
}

}   // namespace pdf

#include "moc_pdfapptoolgui_preparescans.cpp"
