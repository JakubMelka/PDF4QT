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

#include "pdfocrreplacejob.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"
#include "pdfocrtask.h"

#include <QThreadPool>

#include <algorithm>
#include <any>
#include <iterator>
#include <memory>
#include <utility>

namespace pdf
{

/// The work of one window (P1, P2)
class PDFOCRReplaceJobHelper
{
public:
    PDFOCRReplaceJobHelper() = delete;

    /// What the work gets: copies of everything
    struct Input
    {
        PDFOCRConfiguration configuration;
        QString text;
        QString replacement;
        PDFOCRSession::FindOptions options;
        std::vector<std::pair<PDFInteger, PDFOCRPageResult>> pages;
    };

    /// A page of the window after the work
    struct PageOutput
    {
        PDFInteger pageIndex = -1;
        int occurrences = 0;            ///< 0 = the record is not changed (and not returned)
        bool isLineTooLong = false;
        PDFOCRSession::PreparedRecord page;
    };

    /// Shared, so the records are moved and never copied again (std::any copies its value)
    using OutputPointer = std::shared_ptr<std::vector<PageOutput>>;

    /// Moves the records out of \p input; asks the control before every page and counts it
    static OutputPointer compute(Input& input, PDFOCRTaskControl* control)
    {
        OutputPointer output = std::make_shared<std::vector<PageOutput>>();
        output->reserve(input.pages.size());

        // P2: the replacement is the one of the session, over a session of this work alone
        PDFOCRSession session(nullptr);
        session.setConfiguration(std::move(input.configuration));
        for (auto& [pageIndex, record] : input.pages)
        {
            if (control->isOperationCanceled())
            {
                return output;
            }

            // The record as it is: setPageResult would take it for a new recognition
            session.getOrCreatePage(pageIndex) = std::move(record);

            PageOutput pageOutput;
            pageOutput.pageIndex = pageIndex;
            const std::vector<PDFOCRSession::FindHit> hits = session.find({ pageIndex }, input.text, input.options);
            if (!PDFOCRReviewEdits::isReplacementAlignable(*session.getPage(pageIndex), hits, input.replacement))
            {
                pageOutput.isLineTooLong = true;
            }
            else if (!hits.empty())
            {
                pageOutput.occurrences = session.replaceAll({ pageIndex }, input.text, input.replacement, input.options);
                if (pageOutput.occurrences > 0)
                {
                    pageOutput.page = PDFOCRSession::prepareRecord(pageIndex, std::move(session.getOrCreatePage(pageIndex)));
                }
                session.clearHistory();
            }
            output->push_back(std::move(pageOutput));
            control->addDone();
        }
        return output;
    }
};

PDFOCRReplaceJob::PDFOCRReplaceJob(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_runner(new PDFOCRTaskRunner(this))
{
    connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRReplaceJob::onWindowFinished);
    if (state)
    {
        // The records of the session: an analysis or a fingerprint the state gets changes no record
        connect(state->getSession(), &PDFOCRSession::pageChanged, this, &PDFOCRReplaceJob::onSessionPageChanged);
        connect(state->getSession(), &PDFOCRSession::pagesChanged, this, &PDFOCRReplaceJob::onSessionReplaced);
        connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRReplaceJob::onSessionReplaced);
    }
}

PDFOCRReplaceJob::~PDFOCRReplaceJob()
{
    // The work is canceled, its late result reaches nobody; no signal from the destructor
    m_runner->cancel();
    releaseRecords();
}

PDFOCRPartOutcome PDFOCRReplaceJob::start(const PDFOCRReplaceRequest& request)
{
    if (!m_state || m_state->getRevision() == 0)
    {
        return PDFOCRPartOutcome::refused(tr("No document is open in the tool."));
    }
    if (m_isRunning)
    {
        return PDFOCRPartOutcome::refused(tr("Replace All is running; the next one can be started when it ends."));
    }
    if (request.text.isEmpty())
    {
        return PDFOCRPartOutcome::refused(tr("There is no text to find."));
    }

    m_request = request;
    m_waitingPages = std::set<PDFInteger>(request.pages.cbegin(), request.pages.cend());
    m_request.pages.assign(m_waitingPages.cbegin(), m_waitingPages.cend());
    m_isRunning = true;
    startWindow();
    return PDFOCRPartOutcome::done();
}

void PDFOCRReplaceJob::stop()
{
    // A take-over is one turn of the event loop: what asks for the stop inside of it comes too late
    if (!m_isRunning || m_isStopping || m_isTakingOver)
    {
        return;
    }

    clearRun();
    m_isRunning = true;
    m_isStopping = true;
    QMetaObject::invokeMethod(this, &PDFOCRReplaceJob::onStopped, Qt::QueuedConnection);
}

bool PDFOCRReplaceJob::isRunning() const
{
    return m_isRunning;
}

int PDFOCRReplaceJob::getDone() const
{
    // The pages of the window in work count as the work finishes them
    const qint64 window = qint64(m_windowPages.size());
    return int(qint64(m_request.pages.size()) - qint64(m_waitingPages.size()) - window + qMin(window, m_runner->getDone()));
}

int PDFOCRReplaceJob::getTotal() const
{
    return int(m_request.pages.size());
}

void PDFOCRReplaceJob::startWindow()
{
    // Bounded: at most WINDOW_PAGES pages, and no further page after WINDOW_WORDS words
    std::shared_ptr<PDFOCRReplaceJobHelper::Input> input = std::make_shared<PDFOCRReplaceJobHelper::Input>();
    const PDFOCRSession* session = m_state->getSession();
    qint64 words = 0;
    while (!m_waitingPages.empty() && int(m_windowPages.size()) < WINDOW_PAGES && words < WINDOW_WORDS)
    {
        const PDFInteger pageIndex = *m_waitingPages.begin();
        m_waitingPages.erase(m_waitingPages.begin());

        // A page without a record has nothing to replace; the last check leaves it out
        if (const PDFOCRPageResult* record = session->getPage(pageIndex))
        {
            words += qint64(record->getWordCount());
            input->pages.emplace_back(pageIndex, *record);
            m_windowPages.insert(pageIndex);
        }
    }

    input->configuration = session->getConfiguration();
    input->text = m_request.text;
    input->replacement = m_request.replacement;
    input->options = m_request.options;
    m_runner->start([input = std::move(input)](PDFOCRTaskControl* control) -> std::any
    {
        return PDFOCRReplaceJobHelper::compute(*input, control);
    });
}

void PDFOCRReplaceJob::onWindowFinished(int generation)
{
    if (!m_isRunning || m_isStopping || generation != m_runner->getGeneration())
    {
        return;
    }

    if (!m_state)
    {
        // P5: a closed document has no report
        clearRun();
        return;
    }

    const PDFOCRReplaceJobHelper::OutputPointer* output = m_runner->getResultOf<PDFOCRReplaceJobHelper::OutputPointer>();
    if (!output)
    {
        PDFOCRReplaceReport report;
        report.outcome = PDFOCRPartOutcome::failed(m_runner->getErrorText());
        clearRun();
        Q_EMIT finished(report);
        return;
    }

    for (PDFOCRReplaceJobHelper::PageOutput& pageOutput : **output)
    {
        // P4: a page changed after its copy left the window, its new record waits
        if (m_windowPages.count(pageOutput.pageIndex) == 0)
        {
            continue;
        }
        if (pageOutput.isLineTooLong)
        {
            m_longLinePages.insert(pageOutput.pageIndex);
        }
        else if (pageOutput.occurrences > 0)
        {
            m_records.insert_or_assign(pageOutput.pageIndex, Record{ std::move(pageOutput.page), pageOutput.occurrences });
        }
    }
    m_windowPages.clear();

    if (!m_waitingPages.empty())
    {
        startWindow();
        return;
    }
    takeOver();
}

void PDFOCRReplaceJob::takeOver()
{
    PDFOCRReplaceReport report;
    report.outcome = PDFOCRPartOutcome::done();

    // The last check: what cannot be edited now, or has a line above the bound, is left out
    std::vector<PDFInteger> pages = PDFOCRReviewEdits(m_state).getEditablePages(m_request.pages);
    std::erase_if(pages, [this](PDFInteger pageIndex) { return m_longLinePages.count(pageIndex) > 0; });
    std::set_difference(m_request.pages.cbegin(), m_request.pages.cend(), pages.cbegin(), pages.cend(), std::back_inserter(report.leftOutPages));

    std::vector<PDFOCRSession::PreparedRecord> records;
    std::map<PDFInteger, int> occurrences;
    for (const PDFInteger pageIndex : pages)
    {
        auto it = m_records.find(pageIndex);
        if (it != m_records.end())
        {
            occurrences[pageIndex] = it->second.occurrences;
            records.push_back(std::move(it->second.page));
        }
    }

    if (!records.empty())
    {
        // ONE step with the text of PDFOCRSession::replaceAll. Its signals run foreign code
        m_isTakingOver = true;
        QPointer<PDFOCRReplaceJob> self(this);
        report.changedPages = m_state->getSession()->replacePreparedRecords(std::move(records), PDFTranslationContext::tr("Replace all"));
        if (!self)
        {
            return;
        }
        for (const PDFInteger pageIndex : report.changedPages)
        {
            report.occurrences += occurrences[pageIndex];
        }
    }

    clearRun();
    Q_EMIT finished(report);
}

void PDFOCRReplaceJob::clearRun()
{
    m_runner->cancel();
    m_request = PDFOCRReplaceRequest();
    m_waitingPages.clear();
    m_windowPages.clear();
    releaseRecords();
    m_longLinePages.clear();
    m_isRunning = false;
    m_isStopping = false;
    m_isTakingOver = false;
}

void PDFOCRReplaceJob::releaseRecords()
{
    // The records of a stopped run may be those of thousands of pages: a thread of the pool frees them
    if (!m_records.empty())
    {
        PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), [records = std::exchange(m_records, std::map<PDFInteger, Record>())]() mutable { records.clear(); });
    }
}

void PDFOCRReplaceJob::onSessionPageChanged(qint64 pageIndex)
{
    if (!m_isRunning || m_isStopping || m_isTakingOver ||
        !std::binary_search(m_request.pages.cbegin(), m_request.pages.cend(), PDFInteger(pageIndex)))
    {
        return;
    }

    // P4: the page is computed again from its new record (one change costs one page)
    m_records.erase(PDFInteger(pageIndex));
    m_longLinePages.erase(PDFInteger(pageIndex));
    m_windowPages.erase(PDFInteger(pageIndex));
    m_waitingPages.insert(PDFInteger(pageIndex));
}

void PDFOCRReplaceJob::onSessionReplaced()
{
    // P5: a new revision, a project loaded over the results, records moved to other pages - the pages the user
    // confirmed are not these any more
    stop();
}

void PDFOCRReplaceJob::onStopped()
{
    if (!m_isStopping)
    {
        return;
    }

    const bool isStateAlive = m_state != nullptr;
    clearRun();
    if (isStateAlive)
    {
        PDFOCRReplaceReport report;
        report.outcome.status = PDFOCRPartStatus::Canceled;
        Q_EMIT finished(report);
    }
}

}   // namespace pdf

#include "moc_pdfocrreplacejob.cpp"
