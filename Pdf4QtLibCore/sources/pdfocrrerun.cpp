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

#include "pdfocrrerun.h"
#include "pdfdocument.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrjobcontroller.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrreviewedits.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"
#include "pdfocrtask.h"

#include <QHash>
#include <QPolygonF>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace pdf
{

/// What the preparation of a rerun computed off the thread (plain data)
struct PDFOCRRerunPreparation
{
    bool hasModels = false;                     ///< The models were resolved by this work
    PDFOCRModelManager::ResolveData models;
    bool hasAnalysis = false;                   ///< The page was analyzed by this work
    PDFOCRPageAnalysis analysis;
};

/// Helpers of the rerun
class PDFOCRRerunHelper
{
public:
    PDFOCRRerunHelper() = delete;

    /// A pair of equal words of the two sides of compare()
    struct Match
    {
        int current = 0;
        int recognized = 0;
    };

    /// The text of the words of a new recognition (the words without a text left out)
    static QString joinTexts(const std::vector<PDFOCRWord>& words)
    {
        QStringList texts;
        for (const PDFOCRWord& word : words)
        {
            texts << word.text;
        }
        return texts.join(QChar(' '));
    }

    /// A word corrected by hand: its text or its box (the replacement loses it)
    static bool isCorrected(const PDFOCRWord& word)
    {
        return word.reviewState == PDFOCRReviewState::Modified || word.isTextModified();
    }

    /// The word of the current side (the discarded words are no text of the page)
    static bool isCompared(const PDFOCRWord& word)
    {
        return word.reviewState != PDFOCRReviewState::Discarded && !word.text.trimmed().isEmpty();
    }

    /// The words of one line of the page, numbered as \p blockNumber, \p lineNumber; \p markDecided:
    /// the replacement drops the review of every word (a page)
    static void addLine(const PDFOCRLine& line, int blockNumber, int lineNumber, bool markDecided, std::vector<PDFOCRRerunCompareWord>* words)
    {
        for (const PDFOCRWord& word : line.words)
        {
            if (isCompared(word))
            {
                PDFOCRRerunCompareWord compareWord{ word.text, blockNumber, lineNumber, isCorrected(word) };
                compareWord.isDecided = markDecided && word.reviewState != PDFOCRReviewState::Unreviewed;
                words->push_back(std::move(compareWord));
            }
        }
    }

    /// Finds the block and line numbers of the line (from 1; false when it is not on the page)
    static bool findLineNumbers(const PDFOCRPageResult& page, int lineId, int* blockNumber, int* lineNumber)
    {
        // Bounded by the lines of the page
        for (size_t blockIndex = 0; blockIndex < page.blocks.size(); ++blockIndex)
        {
            const PDFOCRBlock& block = page.blocks[blockIndex];
            for (size_t lineIndex = 0; lineIndex < block.lines.size(); ++lineIndex)
            {
                if (block.lines[lineIndex].id == lineId)
                {
                    *blockNumber = int(blockIndex) + 1;
                    *lineNumber = int(lineIndex) + 1;
                    return true;
                }
            }
        }
        return false;
    }

    /// The matches of the words in [currentBegin, currentEnd) x [recognizedBegin, recognizedEnd)
    /// by the longest common subsequence, when the gap has at most MaximumGapCells cells; a larger
    /// gap has no match (it counts as changed as a whole)
    static void matchGap(const std::vector<PDFOCRRerunCompareWord>& current, const std::vector<QString>& recognized,
                         int currentBegin, int currentEnd, int recognizedBegin, int recognizedEnd, std::vector<Match>* matches)
    {
        // The equal words at the start and at the end of the gap first (linear)
        std::vector<Match> tail;
        while (currentBegin < currentEnd && recognizedBegin < recognizedEnd && current[currentBegin].text == recognized[recognizedBegin])
        {
            matches->push_back(Match{ currentBegin++, recognizedBegin++ });
        }
        while (currentBegin < currentEnd && recognizedBegin < recognizedEnd && current[currentEnd - 1].text == recognized[recognizedEnd - 1])
        {
            tail.push_back(Match{ --currentEnd, --recognizedEnd });
        }

        const qint64 rows = currentEnd - currentBegin;
        const qint64 columns = recognizedEnd - recognizedBegin;
        if (rows > 0 && columns > 0 && rows * columns <= PDFOCRRerun::MaximumGapCells)
        {
            // The table of the lengths of the common subsequences of the suffixes
            const qint64 width = columns + 1;
            std::vector<int> lengths(size_t((rows + 1) * width), 0);
            for (qint64 i = rows - 1; i >= 0; --i)
            {
                for (qint64 j = columns - 1; j >= 0; --j)
                {
                    const size_t cell = size_t(i * width + j);
                    if (current[size_t(currentBegin + i)].text == recognized[size_t(recognizedBegin + j)])
                    {
                        lengths[cell] = lengths[size_t((i + 1) * width + j + 1)] + 1;
                    }
                    else
                    {
                        lengths[cell] = qMax(lengths[size_t((i + 1) * width + j)], lengths[size_t(i * width + j + 1)]);
                    }
                }
            }

            qint64 i = 0;
            qint64 j = 0;
            while (i < rows && j < columns)
            {
                if (current[size_t(currentBegin + i)].text == recognized[size_t(recognizedBegin + j)])
                {
                    matches->push_back(Match{ int(currentBegin + i), int(recognizedBegin + j) });
                    ++i;
                    ++j;
                }
                else if (lengths[size_t((i + 1) * width + j)] >= lengths[size_t(i * width + j + 1)])
                {
                    ++i;
                }
                else
                {
                    ++j;
                }
            }
        }

        matches->insert(matches->end(), tail.rbegin(), tail.rend());
    }

    /// The equal words of both sides in their order (see PDFOCRRerun::compare): the words that
    /// occur exactly once on each side are the anchors; the longest increasing run of them (in the
    /// order of the recognized side) is kept, the gaps between them are matched by matchGap
    static std::vector<Match> match(const std::vector<PDFOCRRerunCompareWord>& current, const std::vector<QString>& recognized)
    {
        // The count and the last position of every text on both sides (linear)
        struct Occurrence
        {
            int currentCount = 0;
            int currentIndex = -1;
            int recognizedCount = 0;
            int recognizedIndex = -1;
        };

        QHash<QString, Occurrence> occurrences;
        for (int i = 0; i < int(current.size()); ++i)
        {
            Occurrence& occurrence = occurrences[current[size_t(i)].text];
            ++occurrence.currentCount;
            occurrence.currentIndex = i;
        }
        for (int j = 0; j < int(recognized.size()); ++j)
        {
            auto it = occurrences.find(recognized[size_t(j)]);
            if (it != occurrences.end())
            {
                ++it->recognizedCount;
                it->recognizedIndex = j;
            }
        }

        std::vector<Match> anchors;
        for (int i = 0; i < int(current.size()); ++i)
        {
            const Occurrence& occurrence = occurrences[current[size_t(i)].text];
            if (occurrence.currentCount == 1 && occurrence.recognizedCount == 1)
            {
                anchors.push_back(Match{ i, occurrence.recognizedIndex });
            }
        }

        // The longest increasing run of the anchors by their recognized index (patience sorting,
        // O(k log k)): tails[l] = the anchor ending the best run of length l + 1
        std::vector<int> tails;
        std::vector<int> previous(anchors.size(), -1);
        for (int k = 0; k < int(anchors.size()); ++k)
        {
            auto it = std::lower_bound(tails.begin(), tails.end(), anchors[size_t(k)].recognized,
                                       [&anchors](int anchor, int value) { return anchors[size_t(anchor)].recognized < value; });
            const size_t length = size_t(std::distance(tails.begin(), it));
            if (length > 0)
            {
                previous[size_t(k)] = tails[length - 1];
            }
            if (it == tails.end())
            {
                tails.push_back(k);
            }
            else
            {
                *it = k;
            }
        }

        std::vector<Match> kept;
        for (int k = tails.empty() ? -1 : tails.back(); k >= 0; k = previous[size_t(k)])
        {
            kept.push_back(anchors[size_t(k)]);
        }
        std::reverse(kept.begin(), kept.end());

        // The gaps around the anchors (bounded: each gap by MaximumGapCells)
        std::vector<Match> matches;
        int currentBegin = 0;
        int recognizedBegin = 0;
        for (const Match& anchor : kept)
        {
            matchGap(current, recognized, currentBegin, anchor.current, recognizedBegin, anchor.recognized, &matches);
            matches.push_back(anchor);
            currentBegin = anchor.current + 1;
            recognizedBegin = anchor.recognized + 1;
        }
        matchGap(current, recognized, currentBegin, int(current.size()), recognizedBegin, int(recognized.size()), &matches);
        return matches;
    }
};

PDFOCRRerun::PDFOCRRerun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_runtime(runtime),
    m_runtimeGuard(runtime),
    m_lastOutcome(PDFOCRPartOutcome::refused(getNoCandidateText()))
{
    m_preparationRunner = new PDFOCRTaskRunner(this);
    m_compareTimer = new QTimer(this);
    m_compareTimer->setSingleShot(true);
    m_compareTimer->setInterval(0);

    connect(m_preparationRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRRerun::onPreparationFinished);
    connect(m_compareTimer, &QTimer::timeout, this, &PDFOCRRerun::onCompareReady);
    if (m_state)
    {
        connect(m_state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRRerun::onRevisionChanged);
    }
}

PDFOCRRerun::~PDFOCRRerun()
{
    // Nothing of the state or of the runtime is touched here: the runner cancels the preparation in
    // its destructor, the runtime releases a running job of this interested object by itself
}

QString PDFOCRRerun::getNoCandidateText()
{
    return PDFTranslationContext::tr("No new recognition waits for a choice.");
}

QString PDFOCRRerun::getNoBoxText()
{
    return PDFTranslationContext::tr("The text has no box on the page; there is nothing to recognize again.");
}

QRectF PDFOCRRerun::getArea(const PDFOCRQuad& quad)
{
    // The unit vectors along the baseline and from the baseline to the top of the box
    const QPointF direction = quad.direction();
    const QPointF normal(-direction.y(), direction.x());
    const QPointF side = quad.points[3] - quad.points[0];
    const QPointF up = (normal.x() * side.x() + normal.y() * side.y()) < 0.0 ? -normal : normal;

    const double margin = quad.height() * 0.25;
    const QPointF along = direction * margin;
    const QPointF across = up * margin;
    const QPolygonF grown({ quad.points[0] - along - across,
                            quad.points[1] + along - across,
                            quad.points[2] + along + across,
                            quad.points[3] - along + across });
    return grown.boundingRect();
}

QString PDFOCRRerun::getBusyText()
{
    return PDFTranslationContext::tr("The tool is busy; the text can be recognized again when its current work ends.");
}

QString PDFOCRRerun::getNoPageCandidateText(PDFInteger pageIndex)
{
    return PDFTranslationContext::tr("No new recognition of page %1 waits for a comparison.").arg(pageIndex + 1);
}

QString PDFOCRRerun::getTextChangedText()
{
    return PDFTranslationContext::tr("The text has changed since it was recognized again; the current text is kept.");
}

QString PDFOCRRerun::getRevisionChangedText()
{
    return PDFTranslationContext::tr("The document has changed; the text was not recognized again.");
}

bool PDFOCRRerun::isRunning() const
{
    return m_isRunning;
}

bool PDFOCRRerun::isRerunAlive(const QPointer<PDFOCRRerun>& self, quint64 generation) const
{
    return self && m_isRunning && m_generation == generation && m_state && m_state->isCurrentRevision(m_revision);
}

QString PDFOCRRerun::getNoRegionText()
{
    return PDFTranslationContext::tr("The region is not on the page any more; there is nothing to recognize again.");
}

QString PDFOCRRerun::getExcludedRegionText()
{
    return PDFTranslationContext::tr("An excluded region is never recognized.");
}

QString PDFOCRRerun::getRegionChangedText()
{
    return PDFTranslationContext::tr("The region was moved, resized or given other settings after it was recognized again; the current text is kept.");
}

PDFOCRPartOutcome PDFOCRRerun::start(const PDFOCRRerunTarget& target)
{
    if (m_isRunning)
    {
        return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("The text is already being recognized again."));
    }

    if (!m_state)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    }

    if (target.kind == PDFOCRRerunTarget::Kind::None || target.pageIndex < 0 || target.pageIndex >= m_state->getPageCount())
    {
        return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("Select a word or a line first."));
    }

    // The one guard of an edit: a page in work, without a result, outdated, while the layer is written
    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(m_state).getPageEditGuard(target.pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    // One recognition at a time: never beside a run, a stop or an apply (the transition is not taken)
    if (m_state->getActivity() != PDFOCRActivity::None)
    {
        return PDFOCRPartOutcome::refused(getBusyText());
    }

    if (target.kind == PDFOCRRerunTarget::Kind::Page)
    {
        const PDFOCRRunData* runData = m_state->getRevisionData<PDFOCRRunData>(m_state->getRevision());
        if (!runData || runData->candidates.count(target.pageIndex) == 0)
        {
            return PDFOCRPartOutcome::refused(getNoPageCandidateText(target.pageIndex));
        }

        // The candidate of the run is compared from the event loop: never inside start()
        m_target = target;
        m_revision = m_state->getRevision();
        ++m_generation;
        m_isRunning = true;
        m_isStopping = false;
        m_isPreparing = false;
        m_hasActivity = false;
        m_hasResult = false;
        if (PDFOCRRerunData* data = m_state->getRevisionData<PDFOCRRerunData>(m_revision))
        {
            *data = PDFOCRRerunData();
        }
        m_compareTimer->start();
        return PDFOCRPartOutcome::done();
    }

    return startArea(target);
}

PDFOCRPartOutcome PDFOCRRerun::startArea(const PDFOCRRerunTarget& target)
{
    // A job needs the runtime (a comparison of a page does not)
    PDFOCRRuntime* runtime = m_runtimeGuard.data();
    if (!runtime || runtime->isShutDown())
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    }

    // R13a-5: a rerun resolves models and recognizes too - not while an import or a removal of models runs
    const PDFOCRRuntimeRefusal modelWork = runtime->getRecognitionStartRefusal();
    if (modelWork != PDFOCRRuntimeRefusal::None)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(modelWork));
    }

    const PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageResult* page = session->getPage(target.pageIndex);
    const PDFOCRRevisionEnvironmentPointer environment = m_state->getEnvironment();
    if (!page || !environment || !environment->getDocument())
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoResult, target.pageIndex));
    }

    // The box of the word or of the line, the rectangle of the region
    PDFOCRQuad quad;
    const PDFOCRRegion* targetRegion = nullptr;
    if (target.kind == PDFOCRRerunTarget::Kind::Region)
    {
        targetRegion = page->findRegion(target.id);
        if (!targetRegion)
        {
            return PDFOCRPartOutcome::refused(getNoRegionText());
        }
        if (targetRegion->type == PDFOCRRegionType::Exclude)
        {
            return PDFOCRPartOutcome::refused(getExcludedRegionText());
        }
    }
    else if (target.kind == PDFOCRRerunTarget::Kind::Word)
    {
        const PDFOCRWord* word = page->findWord(target.id);
        if (!word)
        {
            return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText());
        }
        quad = word->quad;
    }
    else
    {
        const PDFOCRLine* line = page->findLine(target.id);
        if (!line)
        {
            return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getInvalidLineText());
        }

        // The new words of a line name all its words as their predecessors (SECURITY_TODO item 100)
        const PDFOCRPartOutcome lineGuard = PDFOCRReviewEdits(m_state).getLineAlignGuard(target.pageIndex, target.id);
        if (!lineGuard.isDone())
        {
            return lineGuard;
        }
        quad = line->quad;
    }

    // A box of zero size (a project, an imported layer) has nothing to recognize
    if (!targetRegion && !quad.isValid())
    {
        return PDFOCRPartOutcome::refused(getNoBoxText());
    }

    // A margin of a quarter of the height of the box (perpendicular to its baseline - on a turned
    // page too), grown along the box and its normal, then clipped by the page (an area outside of
    // it is nothing to recognize); a region is its rectangle
    const PDFPage* pdfPage = environment->getDocument()->getCatalog()->getPage(size_t(target.pageIndex));
    const QRectF pageBox = pdfPage ? pdfPage->getMediaBox().normalized() : QRectF();
    QRectF area = (targetRegion ? targetRegion->rect.normalized() : getArea(quad)).intersected(pageBox);

    if (area.isEmpty())
    {
        return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("The selected area lies outside of the page."));
    }

    QString currentText;
    std::vector<PDFOCRRerunCompareWord> currentWords;
    int blockNumber = 0;
    int lineNumber = 0;
    if (!getCurrentWords(target, &currentText, &currentWords, &blockNumber, &lineNumber))
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getNoWordText());
    }

    // The configuration of the page in the session of now (the models of the held revision's session)
    PDFOCRConfiguration configuration = session->getEffectiveConfiguration(target.pageIndex);
    std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(configuration.engineId);
    if (!factory)
    {
        return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("The recognition engine is not available."));
    }

    // A region keeps the layout of the page (the job applies the overrides of the region itself)
    if (!targetRegion)
    {
        configuration.layout = target.kind == PDFOCRRerunTarget::Kind::Word ? PDFOCRLayout::SingleWord : PDFOCRLayout::SingleLine;
    }
    configuration.workerCount = 1;
    configuration.detectBlankPages = false;

    // An orientation cannot be detected from one line: the orientation the page result has is used
    if (configuration.preprocessing.autoOrientation && page->orientation &&
        (!page->orientation->confidence || *page->orientation->confidence >= PDFOCRPagePreparer::MinimumOrientationConfidence))
    {
        configuration.preprocessing.rotation = page->orientation->rotation;
    }
    configuration.preprocessing.autoOrientation = false;

    // The one temporary region of the area; the exclusions of the page stay. Its id is above every
    // region of the page (bounded by the regions of the page)
    std::vector<PDFOCRRegion> regions;
    int regionId = 1;
    for (const PDFOCRRegion& region : page->regions)
    {
        regionId = qMax(regionId, region.id < std::numeric_limits<int>::max() ? region.id + 1 : region.id);
        if (region.type == PDFOCRRegionType::Exclude)
        {
            regions.push_back(region);
        }
    }
    if (targetRegion)
    {
        // The region itself with its id and its overrides: its new blocks name it
        PDFOCRRegion region = *targetRegion;
        region.rect = area;
        regions.push_back(std::move(region));
    }
    else
    {
        PDFOCRRegion temporaryRegion;
        temporaryRegion.id = regionId;
        temporaryRegion.type = PDFOCRRegionType::Recognize;
        temporaryRegion.rect = area;
        temporaryRegion.order = 1;
        regions.push_back(temporaryRegion);
    }

    // The rerun first, the state after it (its signals run slots)
    m_target = target;
    m_revision = m_state->getRevision();
    ++m_generation;
    m_isRunning = true;
    m_isStopping = false;
    m_isPreparing = true;
    m_hasActivity = true;
    m_hasResult = false;
    m_configuration = configuration;
    m_area = area;
    m_regions = std::move(regions);
    m_currentText = currentText;
    m_targetRegion = targetRegion ? std::optional<PDFOCRRegion>(*targetRegion) : std::nullopt;
    if (PDFOCRRerunData* data = m_state->getRevisionData<PDFOCRRerunData>(m_revision))
    {
        *data = PDFOCRRerunData();
    }

    const quint64 revision = m_revision;
    const quint64 generation = m_generation;
    QPointer<PDFOCRRerun> self(this);

    // The work: the models (never a download) and the analysis when the state has none yet
    PDFOCRRecognitionLeasePointer lease = runtime->createRecognitionLease();
    PDFOCRModelManager::ResolveTask resolveTask;
    if (factory->usesManagedModels())
    {
        resolveTask = runtime->getModelManager()->createResolveTask(configuration.engineId, configuration.languages, configuration.profile);
    }
    const PDFInteger pageIndex = target.pageIndex;
    const bool needsAnalysis = m_state->getPageAnalysis(pageIndex) == nullptr;
    m_preparationRunner->start([lease, environment, resolveTask, pageIndex, needsAnalysis](PDFOCRTaskControl* control) -> std::any
    {
        // The lease and the environment are captured: they live as long as the work (see PDFOCRTaskRunner)
        Q_UNUSED(lease);
        PDFOCRRerunPreparation preparation;
        if (resolveTask && !PDFOperationControl::isOperationCanceled(control))
        {
            preparation.models = resolveTask();
            preparation.hasModels = true;
            if (preparation.models.error)
            {
                return preparation;
            }
        }
        if (needsAnalysis && !PDFOperationControl::isOperationCanceled(control))
        {
            PDFOCRFontCacheGuard fontCacheGuard(environment.get());
            preparation.analysis = environment->createPreparer().analyze(pageIndex, control);
            preparation.hasAnalysis = true;
        }
        return preparation;
    });

    // The page is in work and the activity is Recognizing (the state's signals run slots)
    m_state->setPagesInWork(revision, { pageIndex });
    if (isRerunAlive(self, generation))
    {
        m_state->setActivity(PDFOCRActivity::Recognizing);
    }
    return PDFOCRPartOutcome::done();
}

bool PDFOCRRerun::getCurrentWords(const PDFOCRRerunTarget& target, QString* text, std::vector<PDFOCRRerunCompareWord>* words, int* blockNumber, int* lineNumber) const
{
    const PDFOCRPageResult* page = m_state ? m_state->getSession()->getPage(target.pageIndex) : nullptr;
    if (!page)
    {
        return false;
    }

    switch (target.kind)
    {
        case PDFOCRRerunTarget::Kind::Word:
        {
            const PDFOCRWord* word = page->findWord(target.id);
            const PDFOCRLine* line = page->findLineOfWord(target.id);
            if (!word || !line || !PDFOCRRerunHelper::findLineNumbers(*page, line->id, blockNumber, lineNumber))
            {
                return false;
            }
            *text = word->text;
            PDFOCRRerunHelper::addLine(*line, *blockNumber, *lineNumber, false, words);
            return true;
        }

        case PDFOCRRerunTarget::Kind::Line:
        {
            const PDFOCRLine* line = page->findLine(target.id);
            if (!line || !PDFOCRRerunHelper::findLineNumbers(*page, line->id, blockNumber, lineNumber))
            {
                return false;
            }
            *text = line->getText();
            PDFOCRRerunHelper::addLine(*line, *blockNumber, *lineNumber, false, words);
            return true;
        }

        case PDFOCRRerunTarget::Kind::Page:
        {
            // Bounded by the words of the page
            *text = page->getText();
            for (size_t blockIndex = 0; blockIndex < page->blocks.size(); ++blockIndex)
            {
                const PDFOCRBlock& block = page->blocks[blockIndex];
                for (size_t lineIndex = 0; lineIndex < block.lines.size(); ++lineIndex)
                {
                    PDFOCRRerunHelper::addLine(block.lines[lineIndex], int(blockIndex) + 1, int(lineIndex) + 1, true, words);
                }
            }
            return true;
        }

        case PDFOCRRerunTarget::Kind::Region:
        {
            // The words of the region by the ONE rule of the apply (PDFOCRSession::isWordOfRegion, R12a-4): the
            // blocks that name it and the words of the blocks of the whole page inside it (bounded by the words of
            // the page); none = no text
            const PDFOCRRegion* region = page->findRegion(target.id);
            if (!region)
            {
                return false;
            }
            QStringList lineTexts;
            for (size_t blockIndex = 0; blockIndex < page->blocks.size(); ++blockIndex)
            {
                const PDFOCRBlock& block = page->blocks[blockIndex];
                for (size_t lineIndex = 0; lineIndex < block.lines.size(); ++lineIndex)
                {
                    PDFOCRLine regionLine = block.lines[lineIndex];
                    std::erase_if(regionLine.words, [&block, region](const PDFOCRWord& word) { return !PDFOCRSession::isWordOfRegion(block, word, *region); });
                    if (regionLine.words.empty())
                    {
                        continue;
                    }
                    lineTexts << regionLine.getText();
                    PDFOCRRerunHelper::addLine(regionLine, int(blockIndex) + 1, int(lineIndex) + 1, false, words);
                }
            }
            *text = lineTexts.join(QChar('\n'));
            return true;
        }

        case PDFOCRRerunTarget::Kind::None:
            break;
    }

    return false;
}

void PDFOCRRerun::onPreparationFinished(int workGeneration)
{
    Q_UNUSED(workGeneration);

    if (!m_isRunning || !m_isPreparing)
    {
        return;
    }

    const PDFOCRRerunPreparation* result = m_preparationRunner->getResultOf<PDFOCRRerunPreparation>();
    if (!result)
    {
        const QString errorText = m_preparationRunner->getErrorText();
        finish(createEnded(PDFOCRPartOutcome::failed(errorText.isEmpty() ? PDFTranslationContext::tr("Unexpected error.") : errorText)), std::vector<PDFOCRWord>());
        return;
    }

    const PDFOCRRerunPreparation preparation = *result;
    if (preparation.hasModels && preparation.models.error)
    {
        // A missing or damaged model (never a download)
        finish(createEnded(PDFOCRPartOutcome::failed(preparation.models.error.message)), std::vector<PDFOCRWord>());
        return;
    }

    const quint64 generation = m_generation;
    QPointer<PDFOCRRerun> self(this);
    if (preparation.hasAnalysis)
    {
        m_state->setPageAnalysis(m_revision, m_target.pageIndex, preparation.analysis);
        if (!isRerunAlive(self, generation))
        {
            return;
        }
    }

    PDFOCRResolvedModelSet models;
    if (preparation.hasModels)
    {
        models = preparation.models.set;
    }
    else
    {
        // An engine without managed models
        models.dataPath = QStringLiteral("-");
        models.languages = m_configuration.languages;
        models.profile = m_configuration.profile;
    }
    startJob(models);
}

void PDFOCRRerun::startJob(const PDFOCRResolvedModelSet& models)
{
    PDFOCRRuntime* runtime = m_runtimeGuard.data();
    const PDFOCRRevisionEnvironmentPointer environment = m_state->getEnvironment();
    const PDFOCRPageAnalysis* analysis = m_state->getPageAnalysis(m_target.pageIndex);
    const QByteArray fingerprint = m_state->getPageFingerprint(m_target.pageIndex);
    const PDFOCRPageResult* page = m_state->getSession()->getPage(m_target.pageIndex);
    if (!runtime || !environment || !analysis || !page)
    {
        finish(createEnded(PDFOCRPartOutcome::failed(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown))), std::vector<PDFOCRWord>());
        return;
    }

    PDFOCRPageTask task;
    task.pageIndex = m_target.pageIndex;
    task.configuration = m_configuration;
    task.pageLabel = PDFOCRPagePreparer::getPageLabel(environment->getDocument(), m_target.pageIndex);
    task.pageFingerprint = fingerprint;
    task.analysis = *analysis;
    task.maskedRectangles = task.analysis.annotationRectangles;
    task.maskedRectangles.insert(task.maskedRectangles.end(), task.analysis.redactionRectangles.begin(), task.analysis.redactionRectangles.end());
    if (!page->reviewOnly)
    {
        // A page, whose result is written, never gets its existing text recognized again (RN06)
        task.maskedRectangles.insert(task.maskedRectangles.end(), task.analysis.textRectangles.begin(), task.analysis.textRectangles.end());
    }
    task.regions = m_regions;
    task.generation = page->generation + 1;
    task.skipBlankDetection = true;

    PDFOCRJobDescription description;
    description.jobId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    description.documentFingerprint = m_state->getDocumentFingerprint();
    description.configuration = m_configuration;
    description.models = models;
    description.pages.push_back(std::move(task));

    PDFOCRRuntimeRefusal refusal = PDFOCRRuntimeRefusal::None;
    PDFOCRRuntimeJob* job = runtime->startJob(environment, std::move(description), this, &refusal);
    if (!job)
    {
        finish(createEnded(PDFOCRPartOutcome::failed(PDFOCRRuntime::getRefusalText(refusal))), std::vector<PDFOCRWord>());
        return;
    }

    m_job = job;
    m_jobObject = job;
    m_isPreparing = false;

    // The job belongs to the runtime: its results come queued in this thread (PDFOCRRuntimeJob)
    connect(job, &PDFOCRRuntimeJob::pageFinished, this, &PDFOCRRerun::onJobPageFinished);
    connect(job, &PDFOCRRuntimeJob::finished, this, &PDFOCRRerun::onJobFinished);
    connect(job, &QObject::destroyed, this, &PDFOCRRerun::onJobDestroyed);

    if (m_isStopping)
    {
        job->stop();
    }
}

void PDFOCRRerun::onJobPageFinished(const PDFOCRPageResult& result)
{
    if (!m_isRunning || sender() != m_jobObject || result.pageIndex != m_target.pageIndex)
    {
        return;
    }

    m_hasResult = true;
    std::vector<PDFOCRWord> words;
    PDFOCRPageResult regionResult;
    PDFOCRRerunCandidate candidate = createAreaCandidate(result, &words, &regionResult);
    if (m_target.kind == PDFOCRRerunTarget::Kind::Region)
    {
        // The words of a region are its blocks (kept in regionResult)
        words.clear();
    }
    finish(std::move(candidate), std::move(words), std::move(regionResult));
}

void PDFOCRRerun::onJobFinished(const PDFOCRJobSummary& summary)
{
    if (!m_isRunning || sender() != m_jobObject || m_hasResult)
    {
        return;
    }

    // The job ended without the page: stopped before it, or a critical error of the job
    if (summary.criticalError)
    {
        finish(createEnded(PDFOCRPartOutcome::failed(summary.criticalError.message)), std::vector<PDFOCRWord>());
    }
    else
    {
        finish(createEnded(PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, PDFTranslationContext::tr("The recognition was stopped; the current text is kept.") }), std::vector<PDFOCRWord>());
    }
}

void PDFOCRRerun::onJobDestroyed(QObject* object)
{
    // Only the address is compared (the job is being destroyed) and only the pointer is forgotten
    // here: joined and deleted by PDFOCRRuntime::shutdown without its finished signal, the rerun
    // ends from the event loop (never inside the destructor of the job)
    if (m_isRunning && object && object == m_jobObject && !m_isPreparing)
    {
        m_jobObject = nullptr;
        m_lostGeneration = m_generation;
        QMetaObject::invokeMethod(this, &PDFOCRRerun::onJobLost, Qt::QueuedConnection);
    }
}

void PDFOCRRerun::onJobLost()
{
    // The rerun that lost its job (not a later one), still without an end
    if (!m_isRunning || m_generation != m_lostGeneration || m_jobObject)
    {
        return;
    }

    finish(createEnded(PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown) }), std::vector<PDFOCRWord>());
}

PDFOCRRerunCandidate PDFOCRRerun::createAreaCandidate(const PDFOCRPageResult& result, std::vector<PDFOCRWord>* words, PDFOCRPageResult* regionResult) const
{
    PDFOCRRerunCandidate candidate;
    candidate.revision = m_revision;
    candidate.target = m_target;
    candidate.currentText = m_currentText;

    if (result.state == PDFOCRPageState::Error || result.state == PDFOCRPageState::Canceled)
    {
        const bool isCanceled = result.state == PDFOCRPageState::Canceled || result.error.code == PDFOCRErrorCode::Canceled;
        candidate.result = PDFOCRRerunCandidate::Result::Failed;
        candidate.outcome = isCanceled ? PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, PDFTranslationContext::tr("The recognition was stopped; the current text is kept.") }
                                       : PDFOCRPartOutcome::failed(result.error.message.isEmpty() ? PDFTranslationContext::tr("The recognition failed.") : result.error.message);
        return candidate;
    }

    // The words with a text (bounded by the words of the result)
    for (const PDFOCRWord* word : result.getWords())
    {
        if (!word->text.trimmed().isEmpty())
        {
            words->push_back(*word);
        }
    }

    candidate.outcome = PDFOCRPartOutcome::done();
    if (words->empty())
    {
        candidate.result = PDFOCRRerunCandidate::Result::NothingFound;
        return candidate;
    }

    candidate.result = PDFOCRRerunCandidate::Result::Found;
    candidate.newText = PDFOCRRerunHelper::joinTexts(*words);
    if (m_target.kind == PDFOCRRerunTarget::Kind::Region)
    {
        *regionResult = result;
    }

    // The comparison: the line of the target, the word replaced by the new words (or the whole line)
    QString currentText;
    std::vector<PDFOCRRerunCompareWord> currentWords;
    getCurrentWords(m_target, &currentText, &currentWords, &candidate.blockNumber, &candidate.lineNumber);

    std::vector<QString> recognized;
    if (m_target.kind == PDFOCRRerunTarget::Kind::Word)
    {
        const PDFOCRPageResult* page = m_state->getSession()->getPage(m_target.pageIndex);
        const PDFOCRLine* line = page ? page->findLineOfWord(m_target.id) : nullptr;
        if (line)
        {
            for (const PDFOCRWord& word : line->words)
            {
                if (word.id == m_target.id)
                {
                    for (const PDFOCRWord& newWord : *words)
                    {
                        recognized.push_back(newWord.text);
                    }
                }
                else if (PDFOCRRerunHelper::isCompared(word))
                {
                    recognized.push_back(word.text);
                }
            }
        }
    }
    else
    {
        for (const PDFOCRWord& word : *words)
        {
            recognized.push_back(word.text);
        }
    }

    candidate.comparison = compare(currentWords, recognized);
    return candidate;
}

PDFOCRRerunCandidate PDFOCRRerun::comparePage(PDFInteger pageIndex) const
{
    if (!m_state)
    {
        PDFOCRRerunCandidate candidate;
        candidate.result = PDFOCRRerunCandidate::Result::Failed;
        candidate.outcome = PDFOCRPartOutcome::refused(getNoPageCandidateText(pageIndex));
        return candidate;
    }
    return createPageCandidate(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, pageIndex, 0 }, m_state->getRevision());
}

void PDFOCRRerun::dropPageCandidate(PDFInteger pageIndex)
{
    if (PDFOCRRunData* runData = m_state ? m_state->getRevisionData<PDFOCRRunData>(m_state->getRevision()) : nullptr)
    {
        runData->candidates.erase(pageIndex);
    }
}

bool PDFOCRRerun::isSameText(const PDFOCRRerunComparison& comparison)
{
    return comparison.changedWords == 0 && comparison.lostCorrections == 0 && comparison.lostReviews == 0;
}

PDFOCRRerunCandidate PDFOCRRerun::createPageCandidate(const PDFOCRRerunTarget& target, quint64 revision) const
{
    PDFOCRRerunCandidate candidate;
    candidate.revision = revision;
    candidate.target = target;

    const PDFOCRRunData* runData = m_state->getRevisionData<PDFOCRRunData>(revision);
    auto it = runData ? runData->candidates.find(target.pageIndex) : std::map<PDFInteger, PDFOCRPageResult>::const_iterator();
    std::vector<PDFOCRRerunCompareWord> currentWords;
    int blockNumber = 0;
    int lineNumber = 0;
    if (!runData || it == runData->candidates.cend() || !getCurrentWords(target, &candidate.currentText, &currentWords, &blockNumber, &lineNumber))
    {
        candidate.result = PDFOCRRerunCandidate::Result::Failed;
        candidate.outcome = PDFOCRPartOutcome::refused(getNoPageCandidateText(target.pageIndex));
        return candidate;
    }

    std::vector<QString> recognized;
    for (const PDFOCRWord* word : it->second.getWords())
    {
        if (PDFOCRRerunHelper::isCompared(*word))
        {
            recognized.push_back(word->text);
        }
    }

    candidate.outcome = PDFOCRPartOutcome::done();
    if (recognized.empty())
    {
        candidate.result = PDFOCRRerunCandidate::Result::NothingFound;
        return candidate;
    }

    candidate.result = PDFOCRRerunCandidate::Result::Found;
    candidate.newText = it->second.getText();
    candidate.comparison = compare(currentWords, recognized);

    // The Not text marks of the page are no compared words: the replacement drops them too
    // (bounded by the words of the page)
    if (const PDFOCRPageResult* page = m_state->getSession()->getPage(target.pageIndex))
    {
        for (const PDFOCRWord* word : page->getWords())
        {
            if (word->reviewState == PDFOCRReviewState::Discarded)
            {
                ++candidate.comparison.lostReviews;
            }
        }
    }
    return candidate;
}

void PDFOCRRerun::onCompareReady()
{
    if (!m_isRunning || m_target.kind != PDFOCRRerunTarget::Kind::Page || !m_state || !m_state->isCurrentRevision(m_revision))
    {
        return;
    }

    PDFOCRRerunCandidate candidate = createPageCandidate(m_target, m_revision);
    if (candidate.result != PDFOCRRerunCandidate::Result::Found)
    {
        // Nothing to choose: the current text stays, the run's candidate is dropped (a refusal keeps it)
        if (candidate.outcome.isDone())
        {
            if (PDFOCRRunData* runData = m_state->getRevisionData<PDFOCRRunData>(m_revision))
            {
                runData->candidates.erase(m_target.pageIndex);
            }
        }
    }
    finish(std::move(candidate), std::vector<PDFOCRWord>());
}

PDFOCRRerunCandidate PDFOCRRerun::createEnded(PDFOCRPartOutcome outcome) const
{
    PDFOCRRerunCandidate candidate;
    candidate.outcome = std::move(outcome);
    candidate.revision = m_revision;
    candidate.target = m_target;
    candidate.result = PDFOCRRerunCandidate::Result::Failed;
    candidate.currentText = m_currentText;
    return candidate;
}

void PDFOCRRerun::releaseWork()
{
    if (PDFOCRRuntime* runtime = m_runtimeGuard.data())
    {
        runtime->releaseJobsOf(this);
    }
    if (PDFOCRRuntimeJob* job = m_job.data())
    {
        disconnect(job, nullptr, this, nullptr);
    }
    m_job.clear();
    m_jobObject = nullptr;
    m_preparationRunner->cancel();
    m_compareTimer->stop();
}

void PDFOCRRerun::finish(PDFOCRRerunCandidate candidate, std::vector<PDFOCRWord> words)
{
    finish(std::move(candidate), std::move(words), PDFOCRPageResult());
}

void PDFOCRRerun::finish(PDFOCRRerunCandidate candidate, std::vector<PDFOCRWord> words, PDFOCRPageResult regionResult)
{
    // The rerun first: it ends, its job goes back to the runtime
    releaseWork();
    m_isRunning = false;
    m_isStopping = false;
    m_isPreparing = false;
    m_lastOutcome = candidate.outcome;

    const quint64 revision = m_revision;
    const bool hadActivity = m_hasActivity;
    m_hasActivity = false;
    QPointer<PDFOCRRerun> self(this);

    if (m_state && m_state->isCurrentRevision(revision))
    {
        if (PDFOCRRerunData* data = m_state->getRevisionData<PDFOCRRerunData>(revision))
        {
            data->hasCandidate = true;
            data->candidate = std::move(candidate);
            data->words = std::move(words);
            data->regionResult = std::move(regionResult);
            data->region = m_targetRegion;
        }

        // The state back (its signals run slots)
        if (hadActivity)
        {
            m_state->removePageInWork(revision, m_target.pageIndex);
            if (!self)
            {
                return;
            }
            m_state->setActivity(PDFOCRActivity::None);
            if (!self)
            {
                return;
            }
        }
    }

    Q_EMIT candidateReady();
}

void PDFOCRRerun::stop()
{
    if (!m_isRunning || m_isStopping)
    {
        return;
    }

    if (m_target.kind == PDFOCRRerunTarget::Kind::Page || m_isPreparing)
    {
        // Nothing was recognized: the rerun ends now (a canceled work holds its lease until its data die)
        finish(createEnded(PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, PDFTranslationContext::tr("The recognition was stopped; the current text is kept.") }), std::vector<PDFOCRWord>());
        return;
    }

    m_isStopping = true;
    if (PDFOCRRuntimeJob* job = m_job.data())
    {
        job->stop();
    }
    m_state->setActivity(PDFOCRActivity::Stopping);
}

void PDFOCRRerun::cancel()
{
    // No signal of the rerun and no wait (the retire of the tool): the job goes back to the runtime;
    // the state's signals of the end below are emitted (see the class)
    const bool wasRunning = m_isRunning;
    const bool hadActivity = m_hasActivity;
    releaseWork();
    m_isRunning = false;
    m_isStopping = false;
    m_isPreparing = false;
    m_hasActivity = false;

    if (wasRunning)
    {
        m_lastOutcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, PDFTranslationContext::tr("The recognition was stopped; the current text is kept.") };
    }

    // The state back, as the end of a rerun does it (the state's signals run slots - not of the rerun)
    QPointer<PDFOCRRerun> self(this);
    if (wasRunning && hadActivity && m_state && m_state->isCurrentRevision(m_revision))
    {
        m_state->removePageInWork(m_revision, m_target.pageIndex);
        if (self && m_state->getActivity() != PDFOCRActivity::None)
        {
            m_state->setActivity(PDFOCRActivity::None);
        }
    }
}

void PDFOCRRerun::onRevisionChanged()
{
    // The state holds another revision: its activity and pages in work ended there, the candidate
    // is dropped with the revision data; a running rerun ends Canceled, once
    m_compareTimer->stop();
    if (!m_isRunning)
    {
        return;
    }

    m_hasActivity = false;
    finish(createEnded(PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, getRevisionChangedText() }), std::vector<PDFOCRWord>());
}

bool PDFOCRRerun::hasCandidate() const
{
    if (!m_state || m_isRunning)
    {
        return false;
    }

    const PDFOCRRerunData* data = m_state->getRevisionData<PDFOCRRerunData>(m_state->getRevision());
    return data && data->hasCandidate && data->candidate.result == PDFOCRRerunCandidate::Result::Found;
}

PDFOCRRerunCandidate PDFOCRRerun::getCandidate() const
{
    const PDFOCRRerunData* data = m_state && !m_isRunning ? m_state->getRevisionData<PDFOCRRerunData>(m_state->getRevision()) : nullptr;
    if (data && data->hasCandidate)
    {
        return data->candidate;
    }

    PDFOCRRerunCandidate candidate;
    candidate.outcome = m_isRunning ? PDFOCRPartOutcome::refused(PDFTranslationContext::tr("The text is already being recognized again.")) : m_lastOutcome;
    candidate.target = m_target;
    return candidate;
}

std::vector<PDFInteger> PDFOCRRerun::getComparePages() const
{
    std::vector<PDFInteger> pages;
    const PDFOCRRunData* runData = m_state ? m_state->getRevisionData<PDFOCRRunData>(m_state->getRevision()) : nullptr;
    if (runData)
    {
        // Bounded by the candidates of the run (pages of the document)
        pages.reserve(runData->candidates.size());
        for (const auto& item : runData->candidates)
        {
            pages.push_back(item.first);
        }
    }
    return pages;
}

PDFOCRPartOutcome PDFOCRRerun::applyCandidate(bool accept)
{
    if (!hasCandidate())
    {
        return PDFOCRPartOutcome::refused(getNoCandidateText());
    }

    // One rerun, one decision: the candidate is dropped first in every case
    const quint64 revision = m_state->getRevision();
    PDFOCRRerunData* data = m_state->getRevisionData<PDFOCRRerunData>(revision);
    const PDFOCRRerunCandidate candidate = data->candidate;
    const std::vector<PDFOCRWord> words = std::move(data->words);
    const PDFOCRPageResult regionResult = std::move(data->regionResult);
    const std::optional<PDFOCRRegion> recognizedRegion = std::move(data->region);
    *data = PDFOCRRerunData();

    std::optional<PDFOCRPageResult> pageCandidate;
    if (candidate.target.kind == PDFOCRRerunTarget::Kind::Page)
    {
        if (PDFOCRRunData* runData = m_state->getRevisionData<PDFOCRRunData>(revision))
        {
            auto it = runData->candidates.find(candidate.target.pageIndex);
            if (it != runData->candidates.end())
            {
                pageCandidate = std::move(it->second);
                runData->candidates.erase(it);
            }
        }
    }

    m_lastOutcome = PDFOCRPartOutcome::refused(getNoCandidateText());
    if (!accept)
    {
        return PDFOCRPartOutcome::done();
    }

    const PDFOCRPartOutcome guard = PDFOCRReviewEdits(m_state).getPageEditGuard(candidate.target.pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    // R12a-11: the region must be the one that was recognized (its place and its settings decide the new words)
    if (candidate.target.kind == PDFOCRRerunTarget::Kind::Region)
    {
        const PDFOCRPageResult* page = m_state->getSession()->getPage(candidate.target.pageIndex);
        const PDFOCRRegion* region = page ? page->findRegion(candidate.target.id) : nullptr;
        if (!region || !recognizedRegion || region->rect != recognizedRegion->rect || region->type != recognizedRegion->type ||
            region->configuration != recognizedRegion->configuration)
        {
            return PDFOCRPartOutcome::refused(getRegionChangedText());
        }
    }

    // The text the user compared with must be the text of now
    QString currentText;
    std::vector<PDFOCRRerunCompareWord> currentWords;
    int blockNumber = 0;
    int lineNumber = 0;
    if (!getCurrentWords(candidate.target, &currentText, &currentWords, &blockNumber, &lineNumber) || currentText != candidate.currentText)
    {
        return PDFOCRPartOutcome::refused(getTextChangedText());
    }

    // ONE undo step of the session (the new words name the old ones as their predecessors)
    PDFOCRSession* session = m_state->getSession();
    switch (candidate.target.kind)
    {
        case PDFOCRRerunTarget::Kind::Word:
            if (session->replaceWord(candidate.target.pageIndex, candidate.target.id, words))
            {
                return PDFOCRPartOutcome::done();
            }
            break;

        case PDFOCRRerunTarget::Kind::Line:
        {
            // Every new word names every old word as its predecessor: both sides are bounded (item 100)
            const PDFOCRPartOutcome lineGuard = PDFOCRReviewEdits(m_state).getLineAlignGuard(candidate.target.pageIndex, candidate.target.id);
            if (!lineGuard.isDone())
            {
                return lineGuard;
            }
            if (qsizetype(words.size()) > PDFOCRReviewEdits::MaximumAlignedLineWords)
            {
                return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getLineTooLongText());
            }
            if (session->replaceLineWords(candidate.target.pageIndex, candidate.target.id, words))
            {
                return PDFOCRPartOutcome::done();
            }
            break;
        }

        case PDFOCRRerunTarget::Kind::Page:
        {
            if (!pageCandidate)
            {
                break;
            }

            // Recognized as review-only by the run: the page becomes review-only too (writing nothing
            // is safe) - inside the one undo step, so its Undo restores the record and the flag
            if (!session->applyCandidate(candidate.target.pageIndex, *pageCandidate, PDFOCRSession::CandidateMode::ReplaceAndMarkReviewOnly, -1))
            {
                break;
            }
            return PDFOCRPartOutcome::done();
        }

        case PDFOCRRerunTarget::Kind::Region:
        {
            // The blocks of the region are replaced by the new blocks of the region, in place
            if (session->applyCandidate(candidate.target.pageIndex, regionResult, PDFOCRSession::CandidateMode::ReplaceRegion, candidate.target.id))
            {
                return PDFOCRPartOutcome::done();
            }
            break;
        }

        case PDFOCRRerunTarget::Kind::None:
            break;
    }

    return PDFOCRPartOutcome::refused(PDFTranslationContext::tr("The text cannot be replaced; the current text is kept."));
}

PDFOCRRerunComparison PDFOCRRerun::compare(const std::vector<PDFOCRRerunCompareWord>& current, const std::vector<QString>& recognized)
{
    PDFOCRRerunComparison comparison;
    const std::vector<PDFOCRRerunHelper::Match> matches = PDFOCRRerunHelper::match(current, recognized);

    // The flags of the words and the line of every recognized word: a matched one has the line of
    // its match; a changed one the line of the first changed current word of its run, else of the
    // current word before the run, else of the one after it
    std::vector<bool> isCurrentChanged(current.size(), true);
    std::vector<bool> isRecognizedChanged(recognized.size(), true);
    std::vector<int> recognizedLine(recognized.size(), -1);    // index of a current word of the line, -1 = none

    int currentPosition = 0;
    int recognizedPosition = 0;
    auto closeRun = [&](int currentEnd, int recognizedEnd)
    {
        const int removed = currentEnd - currentPosition;
        const int inserted = recognizedEnd - recognizedPosition;
        if (removed > 0 || inserted > 0)
        {
            comparison.changedWords += qMax(removed, inserted);
            for (int i = currentPosition; i < currentEnd; ++i)
            {
                if (current[size_t(i)].isCorrected)
                {
                    ++comparison.lostCorrections;
                }
            }

            int lineWord = -1;
            if (removed > 0)
            {
                lineWord = currentPosition;
            }
            else if (currentPosition > 0)
            {
                lineWord = currentPosition - 1;
            }
            else if (currentEnd < int(current.size()))
            {
                lineWord = currentEnd;
            }
            for (int j = recognizedPosition; j < recognizedEnd; ++j)
            {
                recognizedLine[size_t(j)] = lineWord;
            }
        }
    };

    for (const PDFOCRRerunHelper::Match& match : matches)
    {
        closeRun(match.current, match.recognized);
        isCurrentChanged[size_t(match.current)] = false;
        isRecognizedChanged[size_t(match.recognized)] = false;
        recognizedLine[size_t(match.recognized)] = match.current;
        currentPosition = match.current + 1;
        recognizedPosition = match.recognized + 1;
    }
    closeRun(int(current.size()), int(recognized.size()));

    // A decided word loses its review, unless it is a lost correction already
    for (size_t i = 0; i < current.size(); ++i)
    {
        if (current[i].isDecided && !(current[i].isCorrected && isCurrentChanged[i]))
        {
            ++comparison.lostReviews;
        }
    }

    // The lines in the order of the current text (bounded by the words of both sides)
    std::map<std::pair<int, int>, size_t> lineIndices;
    std::vector<PDFOCRRerunLineDifference> lines;
    std::vector<bool> hasChange;
    auto getLine = [&](int blockNumber, int lineNumber) -> size_t
    {
        const std::pair<int, int> key(blockNumber, lineNumber);
        auto it = lineIndices.find(key);
        if (it != lineIndices.end())
        {
            return it->second;
        }
        PDFOCRRerunLineDifference line;
        line.blockNumber = blockNumber;
        line.lineNumber = lineNumber;
        lines.push_back(std::move(line));
        hasChange.push_back(false);
        lineIndices[key] = lines.size() - 1;
        return lines.size() - 1;
    };

    for (size_t i = 0; i < current.size(); ++i)
    {
        const size_t lineIndex = getLine(current[i].blockNumber, current[i].lineNumber);
        lines[lineIndex].current.push_back(PDFOCRRerunToken{ current[i].text, isCurrentChanged[i], current[i].isCorrected });
        hasChange[lineIndex] = hasChange[lineIndex] || isCurrentChanged[i];
    }
    for (size_t j = 0; j < recognized.size(); ++j)
    {
        const int lineWord = recognizedLine[j];
        const size_t lineIndex = lineWord >= 0 ? getLine(current[size_t(lineWord)].blockNumber, current[size_t(lineWord)].lineNumber) : getLine(0, 0);
        lines[lineIndex].recognized.push_back(PDFOCRRerunToken{ recognized[j], isRecognizedChanged[j], false });
        hasChange[lineIndex] = hasChange[lineIndex] || isRecognizedChanged[j];
    }

    for (size_t k = 0; k < lines.size(); ++k)
    {
        if (!hasChange[k])
        {
            continue;
        }
        if (int(comparison.lines.size()) < PDFOCRRerunComparison::MaximumLines)
        {
            comparison.lines.push_back(std::move(lines[k]));
        }
        else
        {
            ++comparison.omittedLines;
        }
    }
    return comparison;
}

}   // namespace pdf

#include "moc_pdfocrrerun.cpp"
