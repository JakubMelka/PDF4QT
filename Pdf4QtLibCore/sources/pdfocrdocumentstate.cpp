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

#include "pdfocrdocumentstate.h"
#include "pdfdocument.h"

#include <QFileInfo>
#include <QPointer>

#include <utility>

namespace pdf
{

/// Helpers of the state of a document
class PDFOCRDocumentStateHelper
{
public:
    PDFOCRDocumentStateHelper() = delete;

    /// The page has something the user can review, export or lose: a valid result, or a result
    /// marked outdated (a stale result is still shown and exported)
    static bool isResult(const PDFOCRPageResult* page)
    {
        return page && (page->hasResult() || page->state == PDFOCRPageState::Stale);
    }
};

// -------------------------------------------------------------------------
// PDFOCRDocumentFacts
// -------------------------------------------------------------------------

PDFOCRDocumentFacts PDFOCRDocumentFacts::create(const PDFDocument* document, const QString& fileName)
{
    const PDFOCRApplyProcessor::Context context = PDFOCRApplyProcessor::createContext(document, fileName);

    PDFOCRDocumentFacts facts;
    facts.fileName = fileName;
    facts.canModify = context.canModify;
    facts.canCopyContent = context.canCopyContent;
    facts.hasSignatures = context.hasSignatures;
    facts.isEncrypted = context.isEncrypted;
    facts.isTagged = context.isTagged;
    facts.certificationPermissions = context.certificationPermissions;
    facts.conformanceDeclarations = context.conformanceDeclarations;
    return facts;
}

PDFOCRApplyProcessor::Context PDFOCRDocumentFacts::createContext(const PDFDocument* document) const
{
    PDFOCRApplyProcessor::Context context;
    context.document = document;
    context.fileName = fileName;
    context.canModify = canModify;
    context.canCopyContent = canCopyContent;
    context.hasSignatures = hasSignatures;
    context.isEncrypted = isEncrypted;
    context.isTagged = isTagged;
    context.certificationPermissions = certificationPermissions;
    context.conformanceDeclarations = conformanceDeclarations;
    return context;
}

// -------------------------------------------------------------------------
// PDFOCRDocumentState
// -------------------------------------------------------------------------

PDFOCRDocumentState::PDFOCRDocumentState(QObject* parent) :
    QObject(parent)
{
    m_session = new PDFOCRSession(this);
    connect(m_session, &PDFOCRSession::pageChanged, this, &PDFOCRDocumentState::onSessionPageChanged);
    connect(m_session, &PDFOCRSession::pagesChanged, this, &PDFOCRDocumentState::onSessionPagesChanged);
    connect(m_session, &PDFOCRSession::undoRedoChanged, this, &PDFOCRDocumentState::onSessionUndoRedoChanged);
}

PDFOCRDocumentState::~PDFOCRDocumentState() = default;

PDFOCRRevisionChange PDFOCRDocumentState::setRevision(PDFOCRRevisionEnvironmentPointer environment, const PDFOCRDocumentFacts& facts)
{
    return takeRevision(std::move(environment), facts, nullptr, false, false);
}

PDFOCRRevisionChange PDFOCRDocumentState::setAppliedRevision(PDFOCRRevisionEnvironmentPointer environment,
                                                             const PDFOCRDocumentFacts& facts,
                                                             const std::map<PDFInteger, QByteArray>& writtenFingerprints)
{
    return takeRevision(std::move(environment), facts, &writtenFingerprints, true, true);
}

PDFOCRRevisionChange PDFOCRDocumentState::setAppliedRevision(PDFOCRRevisionEnvironmentPointer environment,
                                                             const PDFOCRDocumentFacts& facts,
                                                             const std::map<PDFInteger, QByteArray>& writtenFingerprints,
                                                             bool isTextWrittenWhole)
{
    return takeRevision(std::move(environment), facts, &writtenFingerprints, true, isTextWrittenWhole);
}

PDFOCRRevisionChange PDFOCRDocumentState::setRemovedRevision(PDFOCRRevisionEnvironmentPointer environment,
                                                             const PDFOCRDocumentFacts& facts,
                                                             const std::map<PDFInteger, QByteArray>& changedFingerprints)
{
    return takeRevision(std::move(environment), facts, &changedFingerprints, false, false);
}

PDFOCRRevisionChange PDFOCRDocumentState::takeRevision(PDFOCRRevisionEnvironmentPointer environment,
                                                       const PDFOCRDocumentFacts& facts,
                                                       const std::map<PDFInteger, QByteArray>* writtenFingerprints,
                                                       bool isApplied,
                                                       bool isTextWrittenWhole)
{
    PDFOCRRevisionChange change;
    if (!environment)
    {
        return change;
    }

    const PDFOCRPhase oldPhase = getPhase();

    m_environment = std::move(environment);
    m_facts = facts;
    ++m_revision;
    m_pageCount = m_environment->getPageCount();
    change.revision = m_revision;

    // Nothing computed for the old revision survives, and nothing of it runs for this state. The
    // apply, whose shell may still be committing, ends by itself (its own revision ends it).
    m_analyses.clear();
    m_fingerprints.clear();
    m_fingerprintPages.clear();
    m_documentFingerprint.clear();
    m_matches.clear();
    m_revisionData.clear();
    m_pagesInWork.clear();
    if (writtenFingerprints || m_activity != PDFOCRActivity::Applying)
    {
        m_activity = PDFOCRActivity::None;
    }

    PDFOCRDocumentIdentity identity;
    identity.fileName = QFileInfo(m_facts.fileName).fileName();
    identity.sourceHash = m_environment->getDocument()->getSourceDataHash();
    identity.pageCount = m_pageCount;
    identity.isEncrypted = m_facts.isEncrypted;

    // The results wait for the fingerprints of their pages in the new revision; a result without
    // its page is parked. Bounded by the records of the session.
    m_isUpdating = true;
    m_session->setDocument(m_environment->getDocument(), identity);
    m_resultPages.clear();
    std::map<PDFInteger, PDFInteger> parking;
    for (const PDFInteger pageIndex : m_session->getPages())
    {
        if (pageIndex < 0 || !PDFOCRDocumentStateHelper::isResult(m_session->getPage(pageIndex)))
        {
            continue;
        }

        if (pageIndex >= m_pageCount)
        {
            parking[pageIndex] = takeParkingIndex();
            change.droppedPages.push_back(pageIndex);
        }
        else
        {
            m_matches[pageIndex] = ResultMatch::Pending;
            m_resultPages.insert(pageIndex);
        }
    }

    if (!parking.empty())
    {
        m_session->renumberPages(parking, { });
        for (const auto& [from, to] : parking)
        {
            m_parked.insert(to);
            moveRecordSafety(from, to);
            auto markIt = m_markedResults.find(from);
            if (markIt != m_markedResults.end())
            {
                m_markedResults[to] = markIt->second;
                m_markedResults.erase(markIt);
            }
        }
    }

    // Every parked result looks for its page in this revision (a Pending result first waits for
    // the fingerprint of its own page)
    m_candidates.clear();
    m_candidateFingerprints.clear();
    for (const PDFInteger parkingIndex : m_parked)
    {
        addCandidate(parkingIndex);
    }
    change.discardedResults = discardParkedResults();

    // The written pages of the own apply match the new revision at once
    if (writtenFingerprints)
    {
        std::map<PDFInteger, QByteArray> rebound;
        for (const auto& [pageIndex, fingerprint] : *writtenFingerprints)
        {
            if (pageIndex < 0 || pageIndex >= m_pageCount || fingerprint.isEmpty() || m_resultPages.count(pageIndex) == 0)
            {
                continue;
            }

            unmarkResult(pageIndex);
            m_matches.erase(pageIndex);
            m_fingerprints[pageIndex] = fingerprint;
            m_fingerprintPages[fingerprint].insert(pageIndex);
            rebound[pageIndex] = fingerprint;
            change.appliedPages.push_back(pageIndex);
        }
        m_session->rebindPageFingerprints(rebound);

        // The unsaved work: the whole text of the written pages is in the document now, or (the
        // reviewed words only, the removal of the layer) it is not any more. R12a-9: the record names
        // the content of the written page now, which no saved project holds - it is saved no more
        // (a whole apply makes it safe again: written)
        for (const PDFInteger pageIndex : change.appliedPages)
        {
            m_savedRecords.erase(pageIndex);
            if (isApplied && isTextWrittenWhole)
            {
                m_writtenRecords.insert(pageIndex);
            }
            else
            {
                m_writtenRecords.erase(pageIndex);
            }
        }
    }
    m_isUpdating = false;
    m_areResultsApplied = writtenFingerprints != nullptr && isApplied;
    m_lastResultPage = -1;
    rebuildUnsavedRecords();

    for (const auto& [pageIndex, match] : m_matches)
    {
        if (match == ResultMatch::Pending)
        {
            change.pendingPages.push_back(pageIndex);
        }
    }

    m_checkedPages.erase(m_checkedPages.lower_bound(m_pageCount), m_checkedPages.end());

    QPointer<PDFOCRDocumentState> self(this);
    Q_EMIT revisionChanged();
    if (self)
    {
        Q_EMIT pagesChanged();
    }
    if (self && getPhase() != oldPhase)
    {
        Q_EMIT phaseChanged();
    }
    return change;
}

PDFOCRPlanTicket PDFOCRDocumentState::createPlanTicket() const
{
    PDFOCRPlanTicket ticket;
    if (m_environment)
    {
        ticket.revision = m_revision;
        ticket.document = m_environment->getDocumentPointer();
    }
    return ticket;
}

bool PDFOCRDocumentState::checkPlanTicket(const PDFOCRPlanTicket& ticket, QString* reason) const
{
    const bool isCurrent = ticket.isValid() && m_environment && ticket.revision == m_revision && ticket.document == m_environment->getDocumentPointer();
    if (!isCurrent && reason)
    {
        *reason = getStalePlanText();
    }
    return isCurrent;
}

QString PDFOCRDocumentState::getStalePlanText()
{
    return PDFTranslationContext::tr("The document has changed since this was prepared. Nothing was written; repeat the action.");
}

bool PDFOCRDocumentState::setPageAnalysis(quint64 revision, PDFInteger pageIndex, PDFOCRPageAnalysis analysis)
{
    if (!isCurrentRevision(revision) || pageIndex < 0 || pageIndex >= m_pageCount)
    {
        return false;
    }

    m_analyses[pageIndex] = std::move(analysis);
    Q_EMIT pageChanged(pageIndex);
    return true;
}

bool PDFOCRDocumentState::setPageFingerprint(quint64 revision, PDFInteger pageIndex, const QByteArray& fingerprint)
{
    if (!isCurrentRevision(revision) || pageIndex < 0 || pageIndex >= m_pageCount)
    {
        return false;
    }

    const PDFOCRPhase oldPhase = getPhase();

    auto oldIt = m_fingerprints.find(pageIndex);
    if (oldIt != m_fingerprints.end())
    {
        auto pagesIt = m_fingerprintPages.find(oldIt->second);
        if (pagesIt != m_fingerprintPages.end())
        {
            pagesIt->second.erase(pageIndex);
            if (pagesIt->second.empty())
            {
                m_fingerprintPages.erase(pagesIt);
            }
        }
    }
    m_fingerprints[pageIndex] = fingerprint;
    if (!fingerprint.isEmpty())
    {
        m_fingerprintPages[fingerprint].insert(pageIndex);
    }

    m_isUpdating = true;
    std::vector<PDFInteger> candidates;
    auto it = m_matches.find(pageIndex);
    if (it != m_matches.end() && it->second == ResultMatch::Pending)
    {
        const PDFOCRPageResult* result = m_session->getPage(pageIndex);
        if (result && !fingerprint.isEmpty() && result->pageFingerprint == fingerprint)
        {
            // Recognized on this very content: the result stays as it is. A result, which an
            // earlier revision had marked outdated, gets back what it was (the content of the
            // page came back, for example by an Undo of the tab).
            m_matches.erase(it);
            unmarkResult(pageIndex);
        }
        else
        {
            // Another content (or a fingerprint that failed): never written, shown as outdated,
            // and it looks for the page with its content
            it->second = ResultMatch::Changed;
            if (result && m_markedResults.count(pageIndex) == 0)
            {
                m_markedResults[pageIndex] = std::make_pair(result->state, result->reviewOnly);
            }
            m_session->setPageReviewOnly(pageIndex, true);
            m_session->markPagesStale({ pageIndex });
            addCandidate(pageIndex);
            candidates.push_back(pageIndex);
        }
    }

    // The page may take a result, which looks for this content
    const bool isMoved = placeResults({ pageIndex }, std::move(candidates));
    if (isMoved)
    {
        discardParkedResults();
    }
    m_isUpdating = false;
    updateResultPage(pageIndex);
    updateUnsavedRecord(pageIndex);

    QPointer<PDFOCRDocumentState> self(this);
    if (isMoved)
    {
        Q_EMIT pagesChanged();
    }
    else
    {
        Q_EMIT pageChanged(pageIndex);
    }
    if (self && getPhase() != oldPhase)
    {
        Q_EMIT phaseChanged();
    }
    return true;
}

bool PDFOCRDocumentState::setDocumentFingerprint(quint64 revision, const QByteArray& fingerprint)
{
    if (!isCurrentRevision(revision))
    {
        return false;
    }

    m_documentFingerprint = fingerprint;
    return true;
}

bool PDFOCRDocumentState::setPageResult(quint64 revision, PDFOCRPageResult result)
{
    const PDFInteger pageIndex = result.pageIndex;
    if (!isCurrentRevision(revision) || pageIndex < 0 || pageIndex >= m_pageCount)
    {
        return false;
    }

    const PDFOCRPhase oldPhase = getPhase();

    // Only a record that can be written is a result, which is not in the document yet: an error, a
    // canceled or skipped page after an apply leaves the applied results applied
    const bool isWritableRecord = result.hasResult();

    m_isUpdating = true;

    // An outdated result of the page is the user's work for another content: it is parked and
    // looks for its page, the new result takes the index
    std::vector<PDFInteger> candidates;
    if (getResultMatch(pageIndex) == ResultMatch::Changed)
    {
        const PDFInteger parkingIndex = takeParkingIndex();
        removeCandidate(pageIndex);

        // R12a-5: the new result is of the content the page has now, recognized with the page exception of the
        // page - the exception stays with the page (renumberPages drops it with the parked record otherwise)
        const std::optional<PDFOCRPageOverride> pageOverride = m_session->getPageOverride(pageIndex);
        m_session->renumberPages({ { pageIndex, parkingIndex } }, { });
        if (pageOverride)
        {
            m_session->setPageOverride(pageIndex, *pageOverride);
        }
        m_parked.insert(parkingIndex);
        moveRecordSafety(pageIndex, parkingIndex);
        updateUnsavedRecord(parkingIndex);
        auto markIt = m_markedResults.find(pageIndex);
        if (markIt != m_markedResults.end())
        {
            m_markedResults[parkingIndex] = markIt->second;
            m_markedResults.erase(markIt);
        }
        addCandidate(parkingIndex);
        candidates.push_back(parkingIndex);
    }

    m_session->setPageResult(std::move(result));

    // A result of this revision replaces whatever waited for a match
    m_matches.erase(pageIndex);
    m_markedResults.erase(pageIndex);
    removeCandidate(pageIndex);
    updateResultPage(pageIndex);

    // The unsaved work: a new record, in no file and not in the document
    setRecordChanged(pageIndex);
    updateUnsavedRecord(pageIndex);
    m_lastResultPage = pageIndex;
    const bool isMoved = placeResults({ }, std::move(candidates));
    discardParkedResults();
    m_isUpdating = false;
    if (isWritableRecord)
    {
        m_areResultsApplied = false;
    }

    QPointer<PDFOCRDocumentState> self(this);
    if (isMoved)
    {
        Q_EMIT pagesChanged();
    }
    else
    {
        Q_EMIT pageChanged(pageIndex);
    }
    if (self && getPhase() != oldPhase)
    {
        Q_EMIT phaseChanged();
    }
    return true;
}

const PDFOCRPageAnalysis* PDFOCRDocumentState::getPageAnalysis(PDFInteger pageIndex) const
{
    auto it = m_analyses.find(pageIndex);
    return it != m_analyses.end() ? &it->second : nullptr;
}

QByteArray PDFOCRDocumentState::getPageFingerprint(PDFInteger pageIndex) const
{
    auto it = m_fingerprints.find(pageIndex);
    return it != m_fingerprints.end() ? it->second : QByteArray();
}

PDFOCRDocumentState::ResultMatch PDFOCRDocumentState::getResultMatch(PDFInteger pageIndex) const
{
    auto it = m_matches.find(pageIndex);
    return it != m_matches.end() ? it->second : ResultMatch::Matching;
}

QByteArray PDFOCRDocumentState::getResultFingerprint(PDFInteger index) const
{
    const PDFOCRPageResult* page = m_session->getPage(index);
    return PDFOCRDocumentStateHelper::isResult(page) ? page->pageFingerprint : QByteArray();
}

void PDFOCRDocumentState::addCandidate(PDFInteger index)
{
    removeCandidate(index);
    const QByteArray fingerprint = getResultFingerprint(index);
    if (fingerprint.isEmpty())
    {
        // A result without a fingerprint never matches a page
        return;
    }

    m_candidates[fingerprint].insert(index);
    m_candidateFingerprints[index] = fingerprint;
}

void PDFOCRDocumentState::removeCandidate(PDFInteger index)
{
    auto it = m_candidateFingerprints.find(index);
    if (it == m_candidateFingerprints.end())
    {
        return;
    }

    auto candidatesIt = m_candidates.find(it->second);
    if (candidatesIt != m_candidates.end())
    {
        candidatesIt->second.erase(index);
        if (candidatesIt->second.empty())
        {
            m_candidates.erase(candidatesIt);
        }
    }
    m_candidateFingerprints.erase(it);
}

bool PDFOCRDocumentState::placeResults(std::vector<PDFInteger> targets, std::vector<PDFInteger> candidates)
{
    // Bounded: every move makes one result Matching at its page, and a Matching result never
    // moves again in the revision - at most one move per result; each step of the loop either
    // moves or consumes one entry of the two lists
    bool isMoved = false;
    while (!targets.empty() || !candidates.empty())
    {
        if (targets.empty())
        {
            // A result looks for a page of its content, which has no Matching result
            const PDFInteger source = candidates.back();
            candidates.pop_back();

            auto fingerprintIt = m_candidateFingerprints.find(source);
            if (fingerprintIt == m_candidateFingerprints.end())
            {
                continue;
            }

            auto pagesIt = m_fingerprintPages.find(fingerprintIt->second);
            if (pagesIt == m_fingerprintPages.end())
            {
                continue;
            }

            for (const PDFInteger page : pagesIt->second)
            {
                if (page != source && (m_resultPages.count(page) == 0 || getResultMatch(page) == ResultMatch::Changed))
                {
                    targets.push_back(page);
                    break;
                }
            }
            continue;
        }

        // A page of a known content, which has no Matching result, takes a result of that content
        const PDFInteger target = targets.back();
        targets.pop_back();

        auto fingerprintIt = m_fingerprints.find(target);
        if (fingerprintIt == m_fingerprints.end() || fingerprintIt->second.isEmpty())
        {
            continue;
        }

        if (m_resultPages.count(target) > 0 && getResultMatch(target) != ResultMatch::Changed)
        {
            continue;
        }

        auto candidatesIt = m_candidates.find(fingerprintIt->second);
        if (candidatesIt == m_candidates.end() || candidatesIt->second.empty())
        {
            continue;
        }

        const PDFInteger source = *candidatesIt->second.begin();
        if (source == target)
        {
            continue;
        }

        // The record at the target (an outdated result, or a record without a result) is parked
        std::map<PDFInteger, PDFInteger> renumbering;
        renumbering[source] = target;
        PDFInteger displaced = 0;
        const bool isTargetOccupied = m_session->getPage(target) != nullptr;
        if (isTargetOccupied)
        {
            displaced = takeParkingIndex();
            renumbering[target] = displaced;
        }

        removeCandidate(source);
        removeCandidate(target);
        m_session->renumberPages(renumbering, { });
        isMoved = true;

        // The marks follow their records: the displaced one first, then the moved one
        if (isTargetOccupied)
        {
            auto markIt = m_markedResults.find(target);
            if (markIt != m_markedResults.end())
            {
                m_markedResults[displaced] = markIt->second;
                m_markedResults.erase(markIt);
            }
            m_parked.insert(displaced);
            m_matches.erase(target);
            addCandidate(displaced);
            candidates.push_back(displaced);
        }

        auto sourceMarkIt = m_markedResults.find(source);
        if (sourceMarkIt != m_markedResults.end())
        {
            m_markedResults[target] = sourceMarkIt->second;
            m_markedResults.erase(sourceMarkIt);
        }

        if (isParkingIndex(source))
        {
            m_parked.erase(source);
        }
        else
        {
            // The page the result left may take another one
            m_resultPages.erase(source);
            m_matches.erase(source);
            targets.push_back(source);
        }

        // The result is at the page with its content: what it was before it was marked outdated
        m_matches.erase(target);
        m_resultPages.insert(target);
        unmarkResult(target);

        // The unsaved work follows the records: the displaced one first, then the moved one
        if (isTargetOccupied)
        {
            moveRecordSafety(target, displaced);
            updateUnsavedRecord(displaced);
        }
        moveRecordSafety(source, target);
        updateUnsavedRecord(source);
        updateUnsavedRecord(target);
    }

    return isMoved;
}

void PDFOCRDocumentState::unmarkResult(PDFInteger pageIndex)
{
    auto markIt = m_markedResults.find(pageIndex);
    if (markIt == m_markedResults.end())
    {
        return;
    }

    const std::pair<PDFOCRPageState, bool> marked = markIt->second;
    m_markedResults.erase(markIt);
    m_session->setPageState(pageIndex, marked.first);
    m_session->setPageReviewOnly(pageIndex, marked.second);
}

PDFInteger PDFOCRDocumentState::takeParkingIndex()
{
    // Downwards from -2: never an index of a page, never the "no page" value -1
    while (m_session->getPage(m_nextParkingIndex))
    {
        --m_nextParkingIndex;
    }
    return m_nextParkingIndex--;
}

int PDFOCRDocumentState::discardParkedResults()
{
    // The result parked first has the highest parking index
    std::set<PDFInteger> removed;
    while (int(m_parked.size()) > MaximumParkedResults)
    {
        const PDFInteger oldest = *m_parked.rbegin();
        m_parked.erase(oldest);
        removeCandidate(oldest);
        m_markedResults.erase(oldest);
        forgetRecordSafety(oldest);
        removed.insert(oldest);
    }

    if (!removed.empty())
    {
        m_session->renumberPages({ }, removed);
    }
    return int(removed.size());
}

bool PDFOCRDocumentState::setPagesInWork(quint64 revision, std::set<PDFInteger> pages)
{
    if (!isCurrentRevision(revision))
    {
        return false;
    }

    pages.erase(pages.begin(), pages.lower_bound(0));
    pages.erase(pages.lower_bound(m_pageCount), pages.end());
    if (pages != m_pagesInWork)
    {
        m_pagesInWork = std::move(pages);
        Q_EMIT pagesInWorkChanged();
    }
    return true;
}

bool PDFOCRDocumentState::removePageInWork(quint64 revision, PDFInteger pageIndex)
{
    if (!isCurrentRevision(revision))
    {
        return false;
    }

    if (m_pagesInWork.erase(pageIndex) > 0)
    {
        Q_EMIT pagesInWorkChanged();
    }
    return true;
}

void PDFOCRDocumentState::setCheckedPages(std::set<PDFInteger> pages)
{
    pages.erase(pages.begin(), pages.lower_bound(0));
    pages.erase(pages.lower_bound(m_pageCount), pages.end());
    if (pages == m_checkedPages)
    {
        return;
    }

    m_checkedPages = std::move(pages);
    Q_EMIT checkedPagesChanged();
}

void PDFOCRDocumentState::setPageChecked(PDFInteger pageIndex, bool isChecked)
{
    if (pageIndex < 0 || pageIndex >= m_pageCount || (m_checkedPages.count(pageIndex) > 0) == isChecked)
    {
        return;
    }

    if (isChecked)
    {
        m_checkedPages.insert(pageIndex);
    }
    else
    {
        m_checkedPages.erase(pageIndex);
    }
    Q_EMIT checkedPagesChanged();
}

bool PDFOCRDocumentState::isActivityTransitionAllowed(PDFOCRActivity from, PDFOCRActivity to)
{
    // The transitions of the design (PDFOCRActivity)
    switch (from)
    {
        case PDFOCRActivity::None:
            return to == PDFOCRActivity::Preparing || to == PDFOCRActivity::Recognizing || to == PDFOCRActivity::Applying;

        case PDFOCRActivity::Preparing:
            return to == PDFOCRActivity::Recognizing || to == PDFOCRActivity::Stopping || to == PDFOCRActivity::None;

        case PDFOCRActivity::Recognizing:
            return to == PDFOCRActivity::Stopping || to == PDFOCRActivity::None;

        case PDFOCRActivity::Stopping:
        case PDFOCRActivity::Applying:
            return to == PDFOCRActivity::None;
    }

    return false;
}

bool PDFOCRDocumentState::setActivity(PDFOCRActivity activity)
{
    if (m_activity == activity)
    {
        return true;
    }

    if (!isActivityTransitionAllowed(m_activity, activity))
    {
        return false;
    }

    const PDFOCRPhase oldPhase = getPhase();
    m_activity = activity;
    if (getPhase() != oldPhase)
    {
        Q_EMIT phaseChanged();
    }
    return true;
}

PDFOCRPhase PDFOCRDocumentState::getPhase() const
{
    switch (m_activity)
    {
        case PDFOCRActivity::Preparing:
            return PDFOCRPhase::Preparing;

        case PDFOCRActivity::Recognizing:
            return PDFOCRPhase::Recognizing;

        case PDFOCRActivity::Stopping:
            return PDFOCRPhase::Stopping;

        case PDFOCRActivity::Applying:
            return PDFOCRPhase::Applying;

        case PDFOCRActivity::None:
            break;
    }

    return hasResults() ? PDFOCRPhase::Result : PDFOCRPhase::Setup;
}

void PDFOCRDocumentState::markResultsApplied()
{
    m_areResultsApplied = true;

    // The unsaved work: the result taken last is the one read from the document
    if (m_lastResultPage >= 0)
    {
        markPageWritten(m_lastResultPage);
    }
}

// -------------------------------------------------------------------------
// The unsaved work
// -------------------------------------------------------------------------

bool PDFOCRDocumentState::isRecordUnsaved(PDFInteger index) const
{
    if (!PDFOCRDocumentStateHelper::isResult(m_session->getPage(index)) || m_savedRecords.count(index) > 0)
    {
        return false;
    }

    // Whole in the held document: written, and still the result of the content of its page
    const bool isInDocument = index >= 0 && index < m_pageCount && m_writtenRecords.count(index) > 0 && getResultMatch(index) == ResultMatch::Matching;
    return !isInDocument;
}

void PDFOCRDocumentState::updateUnsavedRecord(PDFInteger index)
{
    if (isRecordUnsaved(index))
    {
        m_unsavedRecords.insert(index);
    }
    else
    {
        m_unsavedRecords.erase(index);
    }
}

void PDFOCRDocumentState::setRecordChanged(PDFInteger index)
{
    ++m_recordChangeCount;
    m_savedRecords.erase(index);
    m_writtenRecords.erase(index);
    if (m_workSaveToken != 0)
    {
        m_changedDuringSave.insert(index);
    }
}

void PDFOCRDocumentState::moveRecordSafety(PDFInteger from, PDFInteger to)
{
    for (std::set<PDFInteger>* records : { &m_savedRecords, &m_writtenRecords, &m_changedDuringSave })
    {
        if (records->erase(from) > 0)
        {
            records->insert(to);
        }
        else
        {
            records->erase(to);
        }
    }
    m_unsavedRecords.erase(from);
}

void PDFOCRDocumentState::forgetRecordSafety(PDFInteger index)
{
    m_savedRecords.erase(index);
    m_writtenRecords.erase(index);
    m_changedDuringSave.erase(index);
    m_unsavedRecords.erase(index);
}

void PDFOCRDocumentState::rebuildUnsavedRecords()
{
    m_unsavedRecords.clear();
    for (const std::set<PDFInteger>* records : { &m_resultPages, &m_parked })
    {
        for (const PDFInteger index : *records)
        {
            if (isRecordUnsaved(index))
            {
                m_unsavedRecords.insert(index);
            }
        }
    }
}

quint64 PDFOCRDocumentState::beginWorkSave()
{
    m_changedDuringSave.clear();
    m_workSaveToken = m_nextWorkSaveToken++;
    return m_workSaveToken;
}

bool PDFOCRDocumentState::endWorkSave(quint64 token, bool isSaved)
{
    if (token == 0 || token != m_workSaveToken)
    {
        return false;
    }

    m_workSaveToken = 0;
    if (isSaved)
    {
        // What the file holds: every result of the session that has not changed since the save started
        for (const std::set<PDFInteger>* records : { &m_resultPages, &m_parked })
        {
            for (const PDFInteger index : *records)
            {
                if (m_changedDuringSave.count(index) == 0)
                {
                    m_savedRecords.insert(index);
                }
            }
        }
        rebuildUnsavedRecords();
    }
    m_changedDuringSave.clear();
    return true;
}

bool PDFOCRDocumentState::markPageWritten(PDFInteger pageIndex)
{
    if (m_resultPages.count(pageIndex) == 0 || getResultMatch(pageIndex) != ResultMatch::Matching)
    {
        return false;
    }

    m_writtenRecords.insert(pageIndex);
    updateUnsavedRecord(pageIndex);
    return true;
}

PDFOCRRevisionChange PDFOCRDocumentState::setProjectResults(const PDFOCRProject& project, const std::vector<PDFInteger>& pages)
{
    PDFOCRRevisionChange change;
    if (!m_environment || m_activity != PDFOCRActivity::None)
    {
        return change;
    }

    const PDFOCRPhase oldPhase = getPhase();
    change.revision = m_revision;

    // The records to load: of the project, never a parking index
    std::vector<PDFInteger> loadedPages;
    loadedPages.reserve(pages.size());
    for (const PDFInteger pageIndex : pages)
    {
        if (pageIndex >= 0 && project.pages.count(pageIndex) > 0)
        {
            loadedPages.push_back(pageIndex);
        }
    }

    // The state knows nothing of the old work before the session replaces its records (the
    // session reports the replacement to everybody: nobody finds a page of the state without its
    // record), and answers at the end
    m_isUpdating = true;
    m_resultPages.clear();
    m_matches.clear();
    m_markedResults.clear();
    m_candidates.clear();
    m_candidateFingerprints.clear();
    m_parked.clear();
    m_savedRecords.clear();
    m_writtenRecords.clear();
    m_unsavedRecords.clear();
    m_changedDuringSave.clear();
    m_workSaveToken = 0;
    m_lastResultPage = -1;
    m_session->loadProject(project, loadedPages);

    // By the rules of a new revision: a result waits for the fingerprint of its page, a result
    // without a page is parked; a record without a result and without a page is dropped
    std::map<PDFInteger, PDFInteger> parking;
    std::set<PDFInteger> removed;
    for (const PDFInteger pageIndex : m_session->getPages())
    {
        const bool isResult = PDFOCRDocumentStateHelper::isResult(m_session->getPage(pageIndex));
        if (pageIndex < 0 || (pageIndex >= m_pageCount && !isResult))
        {
            removed.insert(pageIndex);
        }
        else if (pageIndex >= m_pageCount)
        {
            parking[pageIndex] = takeParkingIndex();
            change.droppedPages.push_back(pageIndex);
        }
        else if (isResult)
        {
            m_matches[pageIndex] = ResultMatch::Pending;
            m_resultPages.insert(pageIndex);
        }
    }

    std::vector<PDFInteger> candidates;
    if (!parking.empty() || !removed.empty())
    {
        m_session->renumberPages(parking, removed);
        for (const auto& [from, to] : parking)
        {
            Q_UNUSED(from);
            m_parked.insert(to);
            addCandidate(to);
            candidates.push_back(to);
        }
    }
    change.discardedResults = discardParkedResults();

    // The loaded work is in its file
    m_savedRecords.insert(m_resultPages.cbegin(), m_resultPages.cend());
    m_savedRecords.insert(m_parked.cbegin(), m_parked.cend());

    // A parked result may be the content of a page, which has no result
    const bool isMoved = placeResults({ }, std::move(candidates));
    if (isMoved)
    {
        discardParkedResults();
    }
    m_isUpdating = false;
    m_areResultsApplied = false;
    rebuildUnsavedRecords();

    for (const auto& [pageIndex, match] : m_matches)
    {
        if (match == ResultMatch::Pending)
        {
            change.pendingPages.push_back(pageIndex);
        }
    }

    QPointer<PDFOCRDocumentState> self(this);
    Q_EMIT pagesChanged();
    if (self && getPhase() != oldPhase)
    {
        Q_EMIT phaseChanged();
    }

    // The fingerprints the page pass has delivered already decide at once (each call reports as a
    // delivery of the pass; a slot may have brought a new revision)
    const std::vector<PDFInteger> pendingPages = change.pendingPages;
    change.pendingPages.clear();
    for (const PDFInteger pageIndex : pendingPages)
    {
        if (!self || !isCurrentRevision(change.revision))
        {
            break;
        }

        auto it = m_fingerprints.find(pageIndex);
        if (it == m_fingerprints.end() || getResultMatch(pageIndex) != ResultMatch::Pending)
        {
            if (getResultMatch(pageIndex) == ResultMatch::Pending)
            {
                change.pendingPages.push_back(pageIndex);
            }
            continue;
        }

        const QByteArray fingerprint = it->second;
        setPageFingerprint(change.revision, pageIndex, fingerprint);
    }
    return change;
}

PDFOCRLeaveBlock PDFOCRDocumentState::getLeaveBlock() const
{
    // The one rule of the unsaved work (see the class); a parked result is work too: leaving loses it
    PDFOCRLeaveBlock block;
    block.hasUnsavedResults = hasUnsavedWork();
    block.isRecognizing = m_activity == PDFOCRActivity::Preparing || m_activity == PDFOCRActivity::Recognizing || m_activity == PDFOCRActivity::Stopping;
    block.isApplying = m_activity == PDFOCRActivity::Applying;
    return block;
}

bool PDFOCRDocumentState::refusesOutsideChanges() const
{
    // The one rule (see the class): a recognition is prepared or runs, an apply runs, or results
    // exist that are not in the document (not applied, or not matching the held revision)
    return m_activity != PDFOCRActivity::None || hasUnappliedResults();
}

bool PDFOCRDocumentState::updateResultPage(PDFInteger pageIndex)
{
    const bool wasEmpty = m_resultPages.empty();
    if (PDFOCRDocumentStateHelper::isResult(m_session->getPage(pageIndex)))
    {
        m_resultPages.insert(pageIndex);
    }
    else
    {
        m_resultPages.erase(pageIndex);
        m_matches.erase(pageIndex);
        m_markedResults.erase(pageIndex);
        removeCandidate(pageIndex);
    }
    return wasEmpty != m_resultPages.empty();
}

void PDFOCRDocumentState::onSessionPageChanged(qint64 pageIndex)
{
    if (m_isUpdating)
    {
        // The state changes the session itself and reports at the end of its function
        return;
    }

    if (pageIndex < 0)
    {
        // A parked record (an Undo or Redo of a step, which holds it): not a page of the
        // revision; its fingerprint may have changed with the snapshot
        if (m_parked.count(PDFInteger(pageIndex)) > 0)
        {
            addCandidate(PDFInteger(pageIndex));
            setRecordChanged(PDFInteger(pageIndex));
            updateUnsavedRecord(PDFInteger(pageIndex));
        }
        return;
    }

    m_areResultsApplied = false;
    const bool isPhaseChanged = updateResultPage(PDFInteger(pageIndex)) && m_activity == PDFOCRActivity::None;
    setRecordChanged(PDFInteger(pageIndex));
    updateUnsavedRecord(PDFInteger(pageIndex));
    if (getResultMatch(PDFInteger(pageIndex)) == ResultMatch::Changed)
    {
        addCandidate(PDFInteger(pageIndex));
    }

    QPointer<PDFOCRDocumentState> self(this);
    Q_EMIT pageChanged(pageIndex);
    if (self && isPhaseChanged)
    {
        Q_EMIT phaseChanged();
    }
}

void PDFOCRDocumentState::onSessionPagesChanged()
{
    if (m_isUpdating)
    {
        return;
    }

    // The pages of the session were replaced (a project, a replacement in all pages): one pass
    // over its records
    const bool wasEmpty = m_resultPages.empty();
    m_resultPages.clear();
    std::set<PDFInteger> parked;
    for (const PDFInteger pageIndex : m_session->getPages())
    {
        if (m_parked.count(pageIndex) > 0)
        {
            parked.insert(pageIndex);
        }
        else if (pageIndex >= 0 && pageIndex < m_pageCount && PDFOCRDocumentStateHelper::isResult(m_session->getPage(pageIndex)))
        {
            m_resultPages.insert(pageIndex);
        }
    }
    m_parked = std::move(parked);
    std::erase_if(m_matches, [this](const auto& item) { return m_resultPages.count(item.first) == 0; });
    std::erase_if(m_markedResults, [this](const auto& item) { return m_resultPages.count(item.first) == 0 && m_parked.count(item.first) == 0; });

    // The candidates again: the Changed results and the parked ones
    m_candidates.clear();
    m_candidateFingerprints.clear();
    for (const auto& [pageIndex, match] : m_matches)
    {
        if (match == ResultMatch::Changed)
        {
            addCandidate(pageIndex);
        }
    }
    for (const PDFInteger parkingIndex : m_parked)
    {
        addCandidate(parkingIndex);
    }

    m_areResultsApplied = false;
    const bool isPhaseChanged = wasEmpty != m_resultPages.empty() && m_activity == PDFOCRActivity::None;

    // The unsaved work: every record may have changed; a running save knows nothing of it
    m_savedRecords.clear();
    m_writtenRecords.clear();
    m_changedDuringSave.clear();
    m_workSaveToken = 0;
    m_lastResultPage = -1;
    rebuildUnsavedRecords();

    QPointer<PDFOCRDocumentState> self(this);
    Q_EMIT pagesChanged();
    if (self && isPhaseChanged)
    {
        Q_EMIT phaseChanged();
    }
}

void PDFOCRDocumentState::onSessionUndoRedoChanged()
{
    Q_EMIT undoRedoChanged();
}

}   // namespace pdf

#include "moc_pdfocrdocumentstate.cpp"
