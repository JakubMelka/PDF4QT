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

#include "pdfocrheadlessrun.h"
#include "pdfdocumentpageoperations.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumentwriter.h"
#include "pdffilerename.h"
#include "pdfocrapplyplan.h"
#include "pdfocrbatchcommit.h"
#include "pdfocrengine.h"
#include "pdfocrexportjob.h"
#include "pdfocrproject.h"
#include "pdfocrruntime.h"
#include "pdfocrtask.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <any>
#include <map>
#include <set>
#include <utility>

namespace pdf
{

// Stage O6 (package BATCHCORE). Built before it: isCompressionAllowed (stage O1) and the gates of the permissions
// getTextLayerGate, getTextGate, getOutputGate with getGateText (K12, the contracts of stage O6).

/// What the work of the text layer returns (plain data). The document and the holder of the files are MOVED out by
/// the owner (mutable: the runner keeps its copy of a result until its next start - the files must not wait for it)
struct PDFOCRHeadlessWriteOutput
{
    PDFOCRPartOutcome outcome;
    mutable PDFDocumentPointer document;                    ///< The written document (null = nothing written)
    mutable std::shared_ptr<PDFOCRBatchCommit> commit;      ///< The file of the PDF under its temporary name (may be empty)
    bool isCertificationRemoved = false;
    bool isConformanceRemoved = false;
    QStringList lossNotes;      ///< R13a-6: the texts of the facts "certification" and "conformance" of the tool, in this order
    std::vector<PDFInteger> removedLayerPages;                      ///< PDFOCRHeadlessResult::removedLayerPages
    std::vector<PDFOCRHeadlessNotWrittenPage> notWrittenPages;      ///< PDFOCRHeadlessResult::notWrittenPages
};

/// What the work of Output::Text returns (the text is moved out by the owner)
struct PDFOCRHeadlessTextOutput
{
    mutable QString text;
    mutable std::map<PDFInteger, QString> pageTexts;    ///< Stage O7: isTextPerPage - the text by the page index (text is empty)
    bool isCut = false;
};

/// The rules of the run without a review that have no other home
class PDFOCRHeadlessRunHelper
{
public:
    PDFOCRHeadlessRunHelper() = delete;

    /// The run refused before anything was started: a check with the gate and its sentence
    static PDFOCRHeadlessCheck refuse(PDFOCRHeadlessGate gate, const QString& reason = QString())
    {
        PDFOCRHeadlessCheck check;
        check.gate = gate;
        check.outcome = PDFOCRPartOutcome::refused(reason.isEmpty() ? PDFOCRHeadlessRun::getGateText(gate) : reason);
        return check;
    }

    /// The pages of the request, ascending and without a duplicate (empty = all pages of the document)
    static std::vector<PDFInteger> getPages(const PDFOCRHeadlessRequest& request, PDFInteger pageCount)
    {
        std::vector<PDFInteger> pages;
        if (request.pages.empty())
        {
            pages.reserve(size_t(qMax<PDFInteger>(pageCount, 0)));
            for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
            {
                pages.push_back(pageIndex);
            }
            return pages;
        }

        const std::set<PDFInteger> unique(request.pages.cbegin(), request.pages.cend());
        pages.assign(unique.cbegin(), unique.cend());
        return pages;
    }

    /// The structure of the request (the gate InvalidRequest): pages of the document, the exports, the files.
    /// \returns the reason, empty = valid
    static QString getInvalidRequestReason(const PDFOCRHeadlessRequest& request, PDFInteger pageCount)
    {
        const QString invalid = PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate::InvalidRequest);
        for (const PDFInteger pageIndex : request.pages)
        {
            if (pageIndex < 0 || pageIndex >= pageCount)
            {
                return invalid;
            }
        }

        if (!request.documentFileName.isEmpty() && request.output != PDFOCRHeadlessRequest::Output::TextLayer)
        {
            return invalid;
        }
        if (request.output == PDFOCRHeadlessRequest::Output::ExportsOnly && request.exports.empty())
        {
            return invalid;
        }
        if (request.exports.size() > size_t(PDFOCRHeadlessRun::MAXIMUM_EXPORTS))
        {
            return invalid;
        }

        // Each format once, one file per format, never a file per page; no two outputs share a name
        std::set<PDFOCRExportOptions::Format> formats;
        QSet<QString> names;
        if (!request.documentFileName.isEmpty())
        {
            names.insert(QDir::cleanPath(request.documentFileName).toCaseFolded());
        }
        for (const PDFOCRHeadlessExport& output : request.exports)
        {
            if (output.fileName.isEmpty() || output.options.isFilePerPage || !formats.insert(output.options.format).second)
            {
                return invalid;
            }

            const QString key = QDir::cleanPath(output.fileName).toCaseFolded();
            if (names.contains(key))
            {
                return invalid;
            }
            names.insert(key);
        }

        // A target that is a folder, read-only or in no folder fails the run before the recognition (the commit
        // checks again). A target that exists and is kept is no refusal.
        QStringList targets;
        std::vector<bool> replaces;
        if (!request.documentFileName.isEmpty())
        {
            targets << request.documentFileName;
            replaces.push_back(request.replaceExistingDocument);
        }
        for (const PDFOCRHeadlessExport& output : request.exports)
        {
            targets << output.fileName;
            replaces.push_back(output.replaceExisting);
        }
        for (qsizetype i = 0; i < targets.size(); ++i)
        {
            const QFileInfo target(targets[i]);
            if (!replaces[size_t(i)] && target.isFile() && !PDFFileRename::isLink(targets[i]))
            {
                continue;
            }
            const QString refusal = PDFOCRBatchCommit::getTargetRefusal(targets[i]);
            if (!refusal.isEmpty())
            {
                return refusal;
            }
        }

        return QString();
    }

    /// The words of a record that are not discarded, and of them those to review
    static void countWords(const PDFOCRPageResult& record, const PDFOCRReviewCriteria& criteria, int* words, int* reviewWords)
    {
        *words = 0;
        *reviewWords = 0;

        // Bounded by the words of the record (PDFOCRValidator)
        for (const PDFOCRBlock& block : record.blocks)
        {
            for (const PDFOCRLine& line : block.lines)
            {
                for (const PDFOCRWord& word : line.words)
                {
                    if (word.reviewState == PDFOCRReviewState::Discarded)
                    {
                        continue;
                    }
                    ++*words;
                    if (PDFOCRReview::requiresReview(word, criteria))
                    {
                        ++*reviewWords;
                    }
                }
            }
        }
    }

    /// THE WORK OF THE TEXT LAYER (a thread of the pool): the apply of the planner over PDFDocumentToolOcr - the very
    /// path of the page of the tool - then the file of the PDF under a temporary name beside its target. A copy of an
    /// encrypted document must keep its encryption: a writer that could not keep it fails the run.
    static std::any write(const PDFOCRToolPlan& plan, const PDFDocumentToolContext& context, const QString& target, bool replaceExisting,
                          const std::shared_ptr<std::atomic<int>>& phase, PDFOCRTaskControl* control)
    {
        PDFOCRHeadlessWriteOutput output;

        const PDFDocumentToolOcr tool(plan);
        const PDFDocumentToolResult result = tool.execute(context, QVariantMap(), control, nullptr);
        if (control->isOperationCanceled() || result.status == PDFDocumentToolResultStatus::Stopped)
        {
            return std::any();
        }

        if (result.status != PDFDocumentToolResultStatus::Success || result.documents.empty() || !result.documents.front().document)
        {
            // The reason of the tool names no recognized word without CopyContent (decision D)
            output.outcome = result.status == PDFDocumentToolResultStatus::NothingToDo ? PDFOCRPartOutcome::refused(result.message) : PDFOCRPartOutcome::failed(result.message);
            return output;
        }

        output.document = result.documents.front().document;
        output.isCertificationRemoved = result.data.value(QStringLiteral("certified")).toBool();
        output.isConformanceRemoved = result.data.contains(QStringLiteral("conformanceRemoved"));

        // R13a-6: what the copy lost, in the very words of the tool (its facts; bounded by the facts of one result)
        for (const char* id : { "certification", "conformance" })
        {
            for (const PDFDocumentToolFact& fact : result.facts)
            {
                if (fact.id == QLatin1String(id) && !fact.value.isEmpty())
                {
                    output.lossNotes << (fact.title.isEmpty() ? fact.value : PDFOCRHeadlessRun::tr("%1: %2").arg(fact.title, fact.value));
                    break;
                }
            }
        }

        // The pages that lost their earlier layer and the pages without a new one, as the tool reports them (page numbers
        // from 1; bounded by the pages of the plan)
        for (const QJsonValue& value : result.data.value(QStringLiteral("layerRemovedPages")).toArray())
        {
            output.removedLayerPages.push_back(value.toInteger() - 1);
        }
        std::sort(output.removedLayerPages.begin(), output.removedLayerPages.end());
        for (const QJsonValue& value : result.data.value(QStringLiteral("notWritten")).toArray())
        {
            const QJsonObject page = value.toObject();
            output.notWrittenPages.push_back({ page.value(QStringLiteral("page")).toInteger() - 1, page.value(QStringLiteral("reason")).toString() });
        }

        // The copy keeps the encryption and the permissions of its source (Table 20, /Encrypt; Table 22): the same
        // /Encrypt dictionary and a handler of the same mode, or the run fails - never an open copy
        const PDFDocument* source = context.getDocument();
        if (!PDFDocumentWriter::hasSameEncryption(output.document.data(), source))
        {
            output.document.reset();
            output.outcome = PDFOCRPartOutcome::failed(PDFOCRHeadlessRun::tr("The copy with the text layer would not keep the encryption of the document; nothing was written."));
            return output;
        }

        if (!target.isEmpty())
        {
            phase->store(1, std::memory_order_release);

            output.commit = std::make_shared<PDFOCRBatchCommit>();
            const QString temporary = PDFOCRBatchCommit::createTemporaryName(target);
            QString errorText;
            if (temporary.isEmpty() || !output.commit->add(temporary, target, replaceExisting))
            {
                errorText = PDFOCRHeadlessRun::tr("No temporary file can be made beside %1.").arg(QDir::toNativeSeparators(target));
            }
            else
            {
                // NewOnly: a file that appeared under the temporary name is never touched
                QFile file(temporary);
                if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                {
                    errorText = PDFOCRHeadlessRun::tr("The output cannot be written: %1 (%2).").arg(QDir::toNativeSeparators(target), file.errorString());
                }
                else
                {
                    const PDFOperationResult written = PDFDocumentWriter(nullptr).write(&file, output.document.data());
                    file.close();
                    if (!written)
                    {
                        errorText = PDFOCRHeadlessRun::tr("The output cannot be written: %1 (%2).").arg(QDir::toNativeSeparators(target), written.getErrorMessage());
                    }
                }
            }

            if (!errorText.isEmpty())
            {
                // The holder removes what was written
                output.commit.reset();
                output.document.reset();
                output.outcome = PDFOCRPartOutcome::failed(errorText);
                return output;
            }
        }

        if (control->isOperationCanceled())
        {
            return std::any();
        }

        output.outcome = PDFOCRPartOutcome::done();
        return output;
    }

    /// THE WORK OF Output::Text: the text of the recognized pages (PDFOCRTextExporter), at most
    /// PDFOCRHeadlessRun::MAXIMUM_TEXT_SIZE characters
    static std::any collectText(const std::shared_ptr<const std::vector<PDFOCRPageResult>>& pages, PDFOCRTaskControl* control)
    {
        std::vector<const PDFOCRPageResult*> pointers;
        pointers.reserve(pages->size());
        for (const PDFOCRPageResult& page : *pages)
        {
            pointers.push_back(&page);
        }

        PDFOCRHeadlessTextOutput output;
        output.text = PDFOCRTextExporter::exportText(pointers, PDFOCRTextExporter::Options(), nullptr);
        if (control->isOperationCanceled())
        {
            return std::any();
        }
        if (output.text.size() > PDFOCRHeadlessRun::MAXIMUM_TEXT_SIZE)
        {
            output.text.truncate(qsizetype(PDFOCRHeadlessRun::MAXIMUM_TEXT_SIZE));
            output.isCut = true;
        }
        return output;
    }

    /// THE WORK OF Output::Text with isTextPerPage (stage O7): the same text of every page (PDFOCRTextExporter), one
    /// page after another. MAXIMUM_TEXT_SIZE bounds all pages together: the page that crosses it is cut, the pages
    /// behind it have no text
    static std::any collectPageTexts(const std::shared_ptr<const std::vector<PDFOCRPageResult>>& pages, PDFOCRTaskControl* control)
    {
        PDFOCRHeadlessTextOutput output;
        qint64 remaining = PDFOCRHeadlessRun::MAXIMUM_TEXT_SIZE;

        // The record says which page it is: no separator with its number in the text
        PDFOCRTextExporter::Options options;
        options.pageSeparator = PDFOCRTextExporter::PageSeparator::None;
        for (const PDFOCRPageResult& page : *pages)
        {
            if (control->isOperationCanceled())
            {
                return std::any();
            }
            QString text = PDFOCRTextExporter::exportText({ &page }, options, nullptr);
            if (text.size() > remaining)
            {
                text.truncate(qsizetype(remaining));
                output.isCut = true;
            }
            remaining -= text.size();
            output.pageTexts[page.pageIndex] = std::move(text);
        }
        return output;
    }

    /// "Page 2 could not be recognized" and the failed pages of a run that may not write with them
    static QString getFailedPagesText(int failedPages)
    {
        return PDFOCRHeadlessRun::tr("%Ln page(s) could not be recognized; nothing was written (Write results even if pages fail is off).", nullptr, failedPages);
    }
};

PDFOCRHeadlessRun::PDFOCRHeadlessRun(PDFOCRRuntime* runtime, QObject* parent) :
    QObject(parent),
    m_runtime(runtime)
{
    m_runner = new PDFOCRTaskRunner(this);
    connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRHeadlessRun::onWriteFinished);
}

PDFOCRHeadlessRun::~PDFOCRHeadlessRun()
{
    // THE END OF THE OWNER: the job is released (PDFOCRRun::abandon - its report reaches nobody, the run is
    // disconnected first), the works are canceled (their holders remove their files), the files not committed are
    // removed; nothing is emitted, nothing is waited for. The parts go before the state they read.
    releaseParts();
    m_commit.reset();
    delete m_state;
    m_state = nullptr;

    if (m_hasLease)
    {
        m_hasLease = false;
        if (PDFOCRRuntime* runtime = m_runtime.data())
        {
            runtime->releaseRecognitionLease(this);
        }
    }
}

bool PDFOCRHeadlessRun::isCompressionAllowed(const PDFOCRHeadlessRequest& request)
{
    return isCompressionModeAllowed(request.compression.mode) && isCompressionModeAllowed(request.configuration.compression.mode);
}

bool PDFOCRHeadlessRun::isCompressionModeAllowed(PDFOCRCompressionMode mode)
{
    switch (mode)
    {
        case PDFOCRCompressionMode::Off:
        case PDFOCRCompressionMode::Lossless:
            return true;

        case PDFOCRCompressionMode::BitonalTextScans:
        case PDFOCRCompressionMode::Custom:
            return false;
    }

    return false;
}

PDFOCRHeadlessGate PDFOCRHeadlessRun::getTextLayerGate(const PDFOCRDocumentFacts& facts)
{
    // ISO 32000-2, Table 22, bit 4: the layer is new content of the pages
    if (!facts.canModify)
    {
        return PDFOCRHeadlessGate::ModifyNotPermitted;
    }

    // 12.8.2.2, Table 257: /P 1 permits no change, so not even a copy with the layer is offered (the rule
    // of the apply planner, PDFOCRApplyPlanner::getCertifiedNoChangesText)
    if (facts.certificationPermissions == PDFOCRApplyProcessor::CertificationPermissions::NoChanges)
    {
        return PDFOCRHeadlessGate::CertifiedNoChanges;
    }

    return PDFOCRHeadlessGate::None;
}

PDFOCRHeadlessGate PDFOCRHeadlessRun::getTextGate(const PDFOCRDocumentFacts& facts)
{
    // Table 22, bit 5: recognized text is content of the document
    return facts.canCopyContent ? PDFOCRHeadlessGate::None : PDFOCRHeadlessGate::CopyNotPermitted;
}

PDFOCRHeadlessGate PDFOCRHeadlessRun::getOutputGate(const PDFOCRHeadlessRequest& request)
{
    PDFOCRHeadlessGate gate = PDFOCRHeadlessGate::None;
    switch (request.output)
    {
        case PDFOCRHeadlessRequest::Output::TextLayer:
            gate = getTextLayerGate(request.facts);
            break;

        case PDFOCRHeadlessRequest::Output::Text:
        case PDFOCRHeadlessRequest::Output::ExportsOnly:
            gate = getTextGate(request.facts);
            break;
    }

    if (gate == PDFOCRHeadlessGate::None && !request.exports.empty())
    {
        gate = getTextGate(request.facts);
    }
    return gate;
}

QString PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate gate)
{
    switch (gate)
    {
        case PDFOCRHeadlessGate::None:
            return QString();

        case PDFOCRHeadlessGate::NoDocument:
            return tr("There is no document to recognize.");

        case PDFOCRHeadlessGate::InvalidRequest:
            return tr("The request of the recognition is not valid.");

        case PDFOCRHeadlessGate::InvalidConfiguration:
            return tr("The settings of the recognition are not valid.");

        case PDFOCRHeadlessGate::CompressionNotAllowed:
            return tr("A lossy compression of the images is written only after its preview in Recognize Text.");

        case PDFOCRHeadlessGate::EngineUnavailable:
            return tr("The OCR engine is not available.");

        case PDFOCRHeadlessGate::MissingModels:
            return tr("The language models of the recognition are not installed.");

        case PDFOCRHeadlessGate::ModifyNotPermitted:
            return tr("The permissions of the document do not allow changing it.");

        case PDFOCRHeadlessGate::CertifiedNoChanges:
            return tr("The document is certified without permitted changes.");

        case PDFOCRHeadlessGate::CopyNotPermitted:
            // The sentence of the frame convert-ocr-export-not-permitted
            return tr("The permissions of the document do not allow copying its content.");

        case PDFOCRHeadlessGate::Busy:
            return tr("A recognition is already running.");

        case PDFOCRHeadlessGate::ShutDown:
            return tr("The application is closing.");
    }

    return QString();
}

QString PDFOCRHeadlessRun::getSignaturesLostText()
{
    // Also told where no copy is written (the text layer kept in the open document)
    return tr("Signatures: the signatures of the document do not cover the added text layer");
}

QString PDFOCRHeadlessRun::getRemovedLayerText(const std::vector<PDFInteger>& pageIndices)
{
    if (pageIndices.empty())
    {
        return QString();
    }

    const QString pages = PDFDocumentPageOperations::formatPageNumbers(pageIndices);
    return pageIndices.size() == 1 ? tr("Page %1 has no text layer any more: no text was recognized there and the earlier layer was removed.").arg(pages)
                                   : tr("Pages %1 have no text layer any more: no text was recognized there and the earlier layers were removed.").arg(pages);
}

PDFOCRHeadlessCheck PDFOCRHeadlessRun::check(const PDFOCRHeadlessRequest& request, const PDFOCRRuntime* runtime)
{
    using Helper = PDFOCRHeadlessRunHelper;

    // The order of the class: the document and the request, the runtime, the configuration, the compression, the
    // engine, the models (never downloaded), the permissions of the outputs
    if (!request.environment)
    {
        return Helper::refuse(PDFOCRHeadlessGate::NoDocument);
    }

    const QString invalidRequest = Helper::getInvalidRequestReason(request, request.environment->getPageCount());
    if (!invalidRequest.isEmpty())
    {
        return Helper::refuse(PDFOCRHeadlessGate::InvalidRequest, invalidRequest);
    }

    if (!runtime || runtime->isShutDown())
    {
        return Helper::refuse(PDFOCRHeadlessGate::ShutDown);
    }

    if (!request.configuration.validate().isEmpty())
    {
        return Helper::refuse(PDFOCRHeadlessGate::InvalidConfiguration);
    }

    if (!isCompressionAllowed(request))
    {
        return Helper::refuse(PDFOCRHeadlessGate::CompressionNotAllowed);
    }

    std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(request.configuration.engineId);
    QString unavailableReason;
    if (!factory || !factory->isAvailable(&unavailableReason))
    {
        return Helper::refuse(PDFOCRHeadlessGate::EngineUnavailable);
    }

    // The model list of the runtime; before its first refresh the preparation of the run resolves the models (and
    // fails the run with the missing one) - nothing is ever downloaded
    if (factory->usesManagedModels() && runtime->isModelListReady())
    {
        const QStringList missing = runtime->getModelManager()->getMissingModels(request.configuration.engineId, request.configuration.languages, request.configuration.profile);
        if (!missing.isEmpty())
        {
            PDFOCRHeadlessCheck check = Helper::refuse(PDFOCRHeadlessGate::MissingModels);
            check.missingModels = missing;
            return check;
        }
    }

    const PDFOCRHeadlessGate gate = getOutputGate(request);
    if (gate != PDFOCRHeadlessGate::None)
    {
        return Helper::refuse(gate);
    }

    PDFOCRHeadlessCheck check;
    check.outcome = PDFOCRPartOutcome::done();
    return check;
}

PDFOCRPartOutcome PDFOCRHeadlessRun::start(const PDFOCRHeadlessRequest& request)
{
    using Helper = PDFOCRHeadlessRunHelper;

    if (m_isRunning)
    {
        return PDFOCRPartOutcome::refused(getGateText(PDFOCRHeadlessGate::Busy));
    }

    PDFOCRRuntime* runtime = m_runtime.data();
    const PDFOCRHeadlessCheck check = PDFOCRHeadlessRun::check(request, runtime);
    if (!check.outcome.isDone())
    {
        return check.outcome;
    }

    // R13a-5: no recognition starts while an import or a removal of models runs - before the lease and every part
    const PDFOCRRuntimeRefusal modelWork = runtime ? runtime->getRecognitionStartRefusal() : PDFOCRRuntimeRefusal::ShutDown;
    if (modelWork != PDFOCRRuntimeRefusal::None)
    {
        return PDFOCRPartOutcome::refused(PDFOCRRuntime::getRefusalText(modelWork));
    }

    // The parts of an earlier run are gone (their last signal was delivered before finished)
    releaseParts();
    delete m_state;
    m_state = nullptr;

    // ONE PATH, NO SECOND RULE: a state of its own with the configuration of the request (its compression is the one of
    // the write), the facts of the request, every page of the request checked
    ++m_runNumber;
    m_request = request;
    m_result = PDFOCRHeadlessResult();
    m_result.isSourceEncrypted = request.facts.isEncrypted;
    m_commit.reset();
    m_exportTemporaryNames.clear();
    m_nextExport = 0;
    m_pendingReport.reset();
    m_applyOutcome.reset();

    m_state = new PDFOCRDocumentState(this);
    PDFOCRConfiguration configuration = request.configuration;
    configuration.compression = request.compression;
    m_state->getSession()->setConfiguration(configuration);
    m_state->setRevision(request.environment, request.facts);

    const std::vector<PDFInteger> pages = Helper::getPages(request, m_state->getPageCount());
    m_state->setCheckedPages(std::set<PDFInteger>(pages.cbegin(), pages.cend()));

    // The plan with the policy of the request: a page that would need a question is skipped with its reason
    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(PDFOCRRunPlanner::createInput(m_state, pages, request.policy, runtime));
    if (!plan.canStartAfterAnalysis())
    {
        delete m_state;
        m_state = nullptr;
        return PDFOCRPartOutcome::refused(plan.refusal.isEmpty() ? PDFOCRRunPlanner::getRefusal(plan) : plan.refusal);
    }

    m_run = new PDFOCRRun(m_state, runtime, this);
    connect(m_run, &PDFOCRRun::finished, this, &PDFOCRHeadlessRun::onRunFinished);

    // The lease of the run: no model is managed under it, also between the recognition and the write. The state first:
    // the lease emits activeRecognitionCountChanged, whose slots are foreign code (R13a-9: this may be gone after it)
    m_hasLease = true;
    m_isRunning = true;
    m_isStopping = false;
    m_stage = Stage::Recognizing;
    m_timer.start();

    QPointer<PDFOCRHeadlessRun> self(this);
    runtime->acquireRecognitionLease(this);
    if (!self)
    {
        return PDFOCRPartOutcome::done();
    }
    if (!m_isRunning)
    {
        // Given up by a slot of the lease (abandon): nothing runs and nothing will be emitted
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    m_isStarting = true;
    const PDFOCRPartOutcome started = m_run->start(plan);
    if (!self)
    {
        return PDFOCRPartOutcome::done();
    }
    if (!m_isRunning)
    {
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }
    m_isStarting = false;

    if (!started.isDone())
    {
        // Nothing was started: no finished
        m_isRunning = false;
        m_stage = Stage::Idle;
        m_pendingReport.reset();
        releaseParts();
        delete m_state;
        m_state = nullptr;
        if (m_hasLease)
        {
            m_hasLease = false;
            runtime->releaseRecognitionLease(this);
        }
        return started;
    }

    if (m_pendingReport)
    {
        // The run ended inside of its start (the runtime went away): its report is taken from the event loop, so
        // finished never comes before start() has returned
        QMetaObject::invokeMethod(this, &PDFOCRHeadlessRun::onRunFinishedQueued, Qt::QueuedConnection, m_runNumber);
    }
    return PDFOCRPartOutcome::done();
}

void PDFOCRHeadlessRun::stop()
{
    if (!m_isRunning || m_isStopping)
    {
        return;
    }
    m_isStopping = true;

    switch (m_stage)
    {
        case Stage::Recognizing:
            // The run ends Canceled by itself (at once in its preparation, with its job otherwise)
            if (m_run && !m_pendingReport)
            {
                // A run stopped in its preparation reports at once: its report is taken from the event loop, so
                // finished never comes inside of stop()
                m_isStarting = true;
                QPointer<PDFOCRHeadlessRun> self(this);
                m_run->stop();
                if (!self)
                {
                    return;
                }
                m_isStarting = false;
                if (m_pendingReport)
                {
                    QMetaObject::invokeMethod(this, &PDFOCRHeadlessRun::onRunFinishedQueued, Qt::QueuedConnection, m_runNumber);
                }
            }
            break;

        case Stage::Idle:
        case Stage::Writing:
        case Stage::Exporting:
        case Stage::Collecting:
            // The works are canceled (their holders remove their files); the end comes from the event loop
            m_runner->cancel();
            if (m_exportJob)
            {
                disconnect(m_exportJob, nullptr, this, nullptr);
                m_exportJob->cancel();
            }
            QMetaObject::invokeMethod(this, &PDFOCRHeadlessRun::onStopQueued, Qt::QueuedConnection, m_runNumber);
            break;
    }
}

void PDFOCRHeadlessRun::abandon()
{
    ++m_abandonCount;
    if (!m_isRunning)
    {
        return;
    }

    // The run first: every slot and every queued call of this object finds it ended
    m_isRunning = false;
    m_isStopping = false;
    m_isStarting = false;
    m_stage = Stage::Idle;
    m_pendingReport.reset();
    if (m_applyOutcome)
    {
        // A write that has not begun yet refuses to begin
        m_applyOutcome->abandon();
        m_applyOutcome.reset();
    }
    m_writePhase.reset();

    // The holder of the files not committed removes them; a write in progress removes its own with its canceled work
    m_commit.reset();
    m_exportTemporaryNames.clear();
    m_result = PDFOCRHeadlessResult();
    m_request = PDFOCRHeadlessRequest();

    // The parts are disconnected before they are given up (PDFOCRRun::abandon reports) and deleted from the event loop:
    // one of them may be emitting further up the stack
    QPointer<PDFOCRHeadlessRun> self(this);
    releaseParts();
    if (!self)
    {
        return;
    }
    if (m_state)
    {
        m_state->deleteLater();
        m_state = nullptr;
    }

    // The last statement: the slots of the lease are foreign code
    if (m_hasLease)
    {
        m_hasLease = false;
        if (PDFOCRRuntime* runtime = m_runtime.data())
        {
            runtime->releaseRecognitionLease(this);
        }
    }
}

bool PDFOCRHeadlessRun::isRunning() const
{
    return m_isRunning;
}

PDFOCRHeadlessProgress PDFOCRHeadlessRun::getProgress() const
{
    PDFOCRHeadlessProgress progress;
    if (!m_isRunning)
    {
        return progress;
    }

    progress.elapsedMilliseconds = m_timer.isValid() ? m_timer.elapsed() : 0;
    if (m_run)
    {
        progress.run = m_run->getProgress();
    }

    if (m_isStopping)
    {
        progress.phase = PDFOCRHeadlessProgress::Phase::Stopping;
        return progress;
    }

    switch (m_stage)
    {
        case Stage::Idle:
            progress.phase = PDFOCRHeadlessProgress::Phase::Idle;
            break;

        case Stage::Recognizing:
            progress.phase = progress.run.isPreparing ? PDFOCRHeadlessProgress::Phase::Preparing : PDFOCRHeadlessProgress::Phase::Recognizing;
            break;

        case Stage::Writing:
            progress.phase = (m_writePhase && m_writePhase->load(std::memory_order_acquire) > 0) ? PDFOCRHeadlessProgress::Phase::Saving : PDFOCRHeadlessProgress::Phase::Writing;
            break;

        case Stage::Exporting:
        case Stage::Collecting:
            progress.phase = PDFOCRHeadlessProgress::Phase::Saving;
            break;
    }

    // The written pages: counted by the write in its thread (atomics of the outcome)
    if (m_applyOutcome)
    {
        progress.pagesToWrite = m_applyOutcome->getPageCount();
        progress.writtenPages = m_applyOutcome->getWrittenPageCount();
    }
    return progress;
}

void PDFOCRHeadlessRun::onRunFinished(const PDFOCRRunReport& report)
{
    if (!m_isRunning || m_stage != Stage::Recognizing || sender() != m_run)
    {
        return;
    }

    if (m_isStarting)
    {
        m_pendingReport = report;
        return;
    }

    takeRunReport(report);
}

void PDFOCRHeadlessRun::onRunFinishedQueued(quint64 runNumber)
{
    if (runNumber != m_runNumber || !m_isRunning || m_stage != Stage::Recognizing || !m_pendingReport)
    {
        return;
    }

    const PDFOCRRunReport report = *m_pendingReport;
    m_pendingReport.reset();
    takeRunReport(report);
}

void PDFOCRHeadlessRun::onNextExportQueued(quint64 runNumber)
{
    if (runNumber == m_runNumber)
    {
        startNextExport();
    }
}

void PDFOCRHeadlessRun::onStopQueued(quint64 runNumber)
{
    if (runNumber == m_runNumber && m_isRunning && m_isStopping)
    {
        finishCanceled();
    }
}

void PDFOCRHeadlessRun::fillRecords(PDFOCRHeadlessResult* result) const
{
    using Helper = PDFOCRHeadlessRunHelper;

    result->pages.clear();
    result->recognizedPages = 0;
    result->failedPages = 0;
    result->skippedPages = 0;
    result->words = 0;
    result->reviewWords = 0;
    if (!m_state)
    {
        return;
    }

    // The plans of the skipped pages of the final plan (the run data); a page of the run is a page to recognize
    std::map<PDFInteger, PDFOCRRunPagePlan> skipped;
    if (const PDFOCRRunData* data = m_state->findRevisionData<PDFOCRRunData>())
    {
        for (const PDFOCRRunPagePlan& page : data->skippedPages)
        {
            skipped[page.pageIndex] = page;
        }
    }

    const PDFOCRSession* session = m_state->getSession();
    const PDFOCRReviewCriteria criteria = session->getReviewCriteria();
    const bool canCopyContent = m_request.facts.canCopyContent;

    // Bounded by the pages of the request
    for (const PDFInteger pageIndex : Helper::getPages(m_request, m_state->getPageCount()))
    {
        PDFOCRHeadlessPageRecord record;
        record.pageIndex = pageIndex;
        auto skippedIt = skipped.find(pageIndex);
        if (skippedIt != skipped.cend())
        {
            record.plan = skippedIt->second;
        }
        else
        {
            record.plan.pageIndex = pageIndex;
            record.plan.outcome = PDFOCRRunPagePlan::Outcome::Recognize;
        }

        if (const PDFOCRPageResult* page = session->getPage(pageIndex))
        {
            record.state = page->state;
            if (page->hasResult())
            {
                Helper::countWords(*page, criteria, &record.words, &record.reviewWords);
                ++result->recognizedPages;
                result->words += record.words;
                result->reviewWords += record.reviewWords;
            }
            else if (page->state == PDFOCRPageState::Error)
            {
                ++result->failedPages;

                // The error of a page may quote nothing of the text, but the notes of an engine might: without
                // CopyContent only the code of the error is named (finding D6)
                record.errorText = canCopyContent ? page->error.message : tr("The page could not be recognized.");
            }
            else if (page->state == PDFOCRPageState::Skipped)
            {
                ++result->skippedPages;
                record.errorText = page->skipReason;
            }
        }
        else if (skippedIt != skipped.cend())
        {
            record.state = PDFOCRPageState::Skipped;
            record.errorText = skippedIt->second.skipText;
            ++result->skippedPages;
        }
        result->pages.push_back(std::move(record));
    }
}

void PDFOCRHeadlessRun::takeRunReport(const PDFOCRRunReport& report)
{
    fillRecords(&m_result);

    if (m_isStopping || report.outcome.status == PDFOCRPartStatus::Canceled)
    {
        finishCanceled();
        return;
    }

    if (!report.outcome.isDone())
    {
        // The reason of the run (a missing model, nothing to recognize, the runtime gone): nothing is written. The
        // reason of a run names no recognized word.
        PDFOCRHeadlessResult result = m_result;
        result.outcome = report.outcome;
        finish(std::move(result));
        return;
    }

    // "Write results even if pages fail" off: one failed page and nothing is written
    if (m_result.failedPages > 0 && !m_request.allowPageErrors)
    {
        PDFOCRHeadlessResult result = m_result;
        result.outcome = PDFOCRPartOutcome::failed(PDFOCRHeadlessRunHelper::getFailedPagesText(m_result.failedPages));
        finish(std::move(result));
        return;
    }

    if (m_request.output == PDFOCRHeadlessRequest::Output::Text)
    {
        // Output::Text: the copy of the results with text, the text made off the thread (getTextGate was checked)
        std::shared_ptr<std::vector<PDFOCRPageResult>> pages = std::make_shared<std::vector<PDFOCRPageResult>>();
        const PDFOCRSession* session = m_state->getSession();
        for (const PDFOCRHeadlessPageRecord& record : m_result.pages)
        {
            const PDFOCRPageResult* page = session->getPage(record.pageIndex);
            if (page && page->hasResult())
            {
                pages->push_back(*page);
            }
        }

        m_stage = Stage::Collecting;
        disconnect(m_runner, nullptr, this, nullptr);
        connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRHeadlessRun::onTextFinished);
        std::shared_ptr<const std::vector<PDFOCRPageResult>> workPages = std::move(pages);
        const bool isTextPerPage = m_request.isTextPerPage;
        m_runner->start([workPages, isTextPerPage](PDFOCRTaskControl* control)
        {
            return isTextPerPage ? PDFOCRHeadlessRunHelper::collectPageTexts(workPages, control) : PDFOCRHeadlessRunHelper::collectText(workPages, control);
        });
        return;
    }

    startWrite();
}

void PDFOCRHeadlessRun::startWrite()
{
    if (m_request.output != PDFOCRHeadlessRequest::Output::TextLayer)
    {
        m_commit = std::make_shared<PDFOCRBatchCommit>();
        startNextExport();
        return;
    }

    // The apply planner decides which page is written - review-only pages, certification, an export-only engine,
    // the fingerprints - with its own sentence
    PDFOCRApplyRequest applyRequest;
    applyRequest.kind = PDFOCRToolPlan::Kind::Apply;
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(m_state, applyRequest);
    if (plan.kind == PDFOCRToolPlan::Kind::None)
    {
        const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(m_state, applyRequest);
        const QString reason = forecast.gates.isEmpty() ? PDFOCRApplyPlanner::getNothingToWriteText() : forecast.gates.front();
        if (m_request.exports.empty())
        {
            PDFOCRHeadlessResult result = m_result;
            result.outcome = PDFOCRPartOutcome::refused(reason);
            finish(std::move(result));
            return;
        }

        // The exports are written without the PDF; the reason why it is not is the notice of the result
        m_result.outcome.reason = reason;
        m_commit = std::make_shared<PDFOCRBatchCommit>();
        startNextExport();
        return;
    }

    m_applyOutcome = plan.outcome;
    m_writePhase = std::make_shared<std::atomic<int>>(0);

    PDFDocumentToolInputDocument input;
    input.document = m_request.environment->getDocumentPointer();
    input.fileName = m_request.facts.fileName;
    const PDFDocumentToolContext context = PDFDocumentToolContext::create(input);

    m_stage = Stage::Writing;
    disconnect(m_runner, nullptr, this, nullptr);
    connect(m_runner, &PDFOCRTaskRunner::finished, this, &PDFOCRHeadlessRun::onWriteFinished);
    const QString target = m_request.documentFileName;
    const bool replaceExisting = m_request.replaceExistingDocument;
    const std::shared_ptr<std::atomic<int>> phase = m_writePhase;
    m_runner->start([plan, context, target, replaceExisting, phase](PDFOCRTaskControl* control)
    {
        return PDFOCRHeadlessRunHelper::write(plan, context, target, replaceExisting, phase, control);
    });
}

void PDFOCRHeadlessRun::onWriteFinished(int generation)
{
    Q_UNUSED(generation);
    if (!m_isRunning || m_stage != Stage::Writing || m_isStopping)
    {
        return;
    }

    const PDFOCRHeadlessWriteOutput* output = m_runner->getResultOf<PDFOCRHeadlessWriteOutput>();
    if (!output)
    {
        const QString errorText = m_runner->getErrorText();
        PDFOCRHeadlessResult result = m_result;
        result.outcome = PDFOCRPartOutcome::failed(errorText.isEmpty() ? tr("The text layer was not written.") : errorText);
        finish(std::move(result));
        return;
    }

    if (!output->outcome.isDone())
    {
        PDFOCRHeadlessResult result = m_result;
        result.outcome = output->outcome;
        finish(std::move(result));
        return;
    }

    // The result of the work is moved out of the runner: the holder of the files and the document are this run's alone
    m_result.document = std::move(output->document);
    m_result.isCertificationRemoved = output->isCertificationRemoved;
    m_result.isConformanceRemoved = output->isConformanceRemoved;
    m_result.hadSignatures = m_request.facts.hasSignatures;
    m_result.lossNotes = output->lossNotes;
    if (m_result.hadSignatures && !m_result.isCertificationRemoved)
    {
        // The certification is a signature too: its removal says it already (as the tool says it once)
        m_result.lossNotes << getSignaturesLostText();
    }
    m_result.removedLayerPages = output->removedLayerPages;
    m_result.notWrittenPages = output->notWrittenPages;
    m_commit = std::move(output->commit);
    if (!m_commit)
    {
        m_commit = std::make_shared<PDFOCRBatchCommit>();
    }
    startNextExport();
}

void PDFOCRHeadlessRun::startNextExport()
{
    if (!m_isRunning)
    {
        // Queued after an export: the run was given up meanwhile
        return;
    }
    if (m_nextExport >= m_request.exports.size())
    {
        commitAndFinish();
        return;
    }

    const PDFOCRHeadlessExport& output = m_request.exports[m_nextExport];
    const QString temporary = PDFOCRBatchCommit::createTemporaryName(output.fileName);

    // The temporary name is in the holder before anything is written: a file the export leaves there is removed with
    // the holder when the run does not end
    if (temporary.isEmpty() || !m_commit->add(temporary, output.fileName, output.replaceExisting))
    {
        PDFOCRHeadlessResult result = m_result;
        result.document.reset();
        result.outcome = PDFOCRPartOutcome::failed(tr("No temporary file can be made beside %1.").arg(QDir::toNativeSeparators(output.fileName)));
        finish(std::move(result));
        return;
    }

    // THE EXPORT JOB of the tool (its gate getCopyTextGuard, its formats, its neutralized text) writes the file of the
    // format onto the temporary name by its own two-phase commit; the commit of the run renames it at the end
    delete m_exportJob;
    m_exportJob = new PDFOCRExportJob(m_state, this);
    connect(m_exportJob, &PDFOCRExportJob::finished, this, &PDFOCRHeadlessRun::onExportFinished);

    PDFOCRExportRequest request;
    request.scope = PDFOCRExportRequest::Scope::AllResults;
    request.options = output.options;
    request.fileName = temporary;
    ++m_nextExport;

    m_stage = Stage::Exporting;
    QPointer<PDFOCRHeadlessRun> self(this);
    const PDFOCRPartOutcome started = m_exportJob->start(request);
    if (!self || !m_isRunning || m_stage != Stage::Exporting)
    {
        return;
    }

    if (!started.isDone())
    {
        // The reason of the export job (no text to export, invalid options) - a gate names no recognized word
        PDFOCRHeadlessResult result = m_result;
        result.document.reset();
        result.outcome = started.status == PDFOCRPartStatus::Refused ? PDFOCRPartOutcome::refused(started.reason) : PDFOCRPartOutcome::failed(started.reason);
        finish(std::move(result));
    }
}

void PDFOCRHeadlessRun::onExportFinished(const PDFOCRExportReport& report)
{
    if (!m_isRunning || m_stage != Stage::Exporting || sender() != m_exportJob || m_isStopping)
    {
        return;
    }

    if (!report.outcome.isDone())
    {
        PDFOCRHeadlessResult result = m_result;
        result.document.reset();
        result.outcome = report.outcome.status == PDFOCRPartStatus::Canceled ? PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() } : PDFOCRPartOutcome::failed(report.outcome.reason);
        finish(std::move(result));
        return;
    }

    // The next export from the event loop: the job that emits is not deleted under its own signal
    QMetaObject::invokeMethod(this, &PDFOCRHeadlessRun::onNextExportQueued, Qt::QueuedConnection, m_runNumber);
}

void PDFOCRHeadlessRun::onTextFinished(int generation)
{
    Q_UNUSED(generation);
    if (!m_isRunning || m_stage != Stage::Collecting || m_isStopping)
    {
        return;
    }

    PDFOCRHeadlessResult result = m_result;
    if (const PDFOCRHeadlessTextOutput* output = m_runner->getResultOf<PDFOCRHeadlessTextOutput>())
    {
        result.text = std::move(output->text);
        result.isTextCut = output->isCut;
        for (PDFOCRHeadlessPageRecord& record : result.pages)
        {
            // isTextPerPage: a page without a result has no text
            auto it = output->pageTexts.find(record.pageIndex);
            if (it != output->pageTexts.end())
            {
                record.text = std::move(it->second);
            }
        }
        result.outcome = PDFOCRPartOutcome::done();
    }
    else
    {
        const QString errorText = m_runner->getErrorText();
        result.outcome = PDFOCRPartOutcome::failed(errorText.isEmpty() ? tr("The text could not be collected.") : errorText);
    }
    finish(std::move(result));
}

void PDFOCRHeadlessRun::commitAndFinish()
{
    if (!m_isRunning || m_isStopping)
    {
        return;
    }

    PDFOCRHeadlessResult result = m_result;
    QString errorText;
    if (m_commit && m_commit->getCount() > 0)
    {
        // THE COMMIT POINT of the files of the run, in this thread (as the export job commits its files). R13a-3: a
        // target that is the input of the request (its path key, asked again right before each rename) is never touched
        m_commit->setProtectedKey(m_request.inputPathKey);
        if (!m_commit->commit(&errorText))
        {
            result.document.reset();
            result.outcome = PDFOCRPartOutcome::failed(errorText);
            finish(std::move(result));
            return;
        }

        QString notice;
        m_commit->finalize(&notice);
        result.writtenFiles = m_commit->getWrittenFiles();
        result.keptFiles = m_commit->getKeptFiles();
        if (!notice.isEmpty())
        {
            result.outcome.reason = result.outcome.reason.isEmpty() ? notice : result.outcome.reason + QLatin1Char(' ') + notice;
        }
    }

    // Done; a reason of a Done result is a notice (the PDF left out by the planner, a replaced file kept)
    result.outcome.status = PDFOCRPartStatus::Done;
    finish(std::move(result));
}

void PDFOCRHeadlessRun::finishCanceled()
{
    PDFOCRHeadlessResult result = m_result;
    result.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, tr("The recognition was stopped; nothing was written.") };
    result.document.reset();
    result.text.clear();
    result.writtenFiles.clear();
    result.keptFiles.clear();
    finish(std::move(result));
}

void PDFOCRHeadlessRun::releaseParts()
{
    // Nothing of the parts reaches this object any more; the run releases its own job, the works are canceled
    if (PDFOCRRun* run = std::exchange(m_run, nullptr))
    {
        disconnect(run, nullptr, this, nullptr);
        run->abandon();
        run->deleteLater();
    }
    if (m_exportJob)
    {
        disconnect(m_exportJob, nullptr, this, nullptr);
        m_exportJob->cancel();
        m_exportJob->deleteLater();
        m_exportJob = nullptr;
    }
    m_runner->cancel();
}

void PDFOCRHeadlessRun::finish(PDFOCRHeadlessResult result)
{
    if (!m_isRunning)
    {
        return;
    }

    // The run first: a slot of finished finds it ended and may start the next one or delete this object
    m_isRunning = false;
    m_isStopping = false;
    m_stage = Stage::Idle;
    m_pendingReport.reset();
    result.gate = PDFOCRHeadlessGate::None;
    result.elapsedMilliseconds = m_timer.isValid() ? m_timer.elapsed() : 0;
    if (!result.outcome.isDone())
    {
        // Nothing of a run that did not end Done is in place: its holder removes the temporary files
        result.document.reset();
        result.text.clear();
        result.writtenFiles.clear();
        result.keptFiles.clear();
    }

    m_commit.reset();
    m_applyOutcome.reset();
    m_writePhase.reset();
    m_result = PDFOCRHeadlessResult();
    m_request = PDFOCRHeadlessRequest();

    // The state with its environment (the document) is given up now - the memory of one document; the parts that may
    // be emitting are deleted from the event loop
    releaseParts();
    if (m_state)
    {
        m_state->deleteLater();
        m_state = nullptr;
    }

    // R13a-9: the release emits activeRecognitionCountChanged, whose slots are foreign code - this may be gone after it
    // (or given up by abandon(), which emits nothing)
    QPointer<PDFOCRHeadlessRun> self(this);
    const quint64 abandonCount = m_abandonCount;
    if (m_hasLease)
    {
        m_hasLease = false;
        if (PDFOCRRuntime* runtime = m_runtime.data())
        {
            runtime->releaseRecognitionLease(this);
        }
    }
    if (!self || m_abandonCount != abandonCount)
    {
        return;
    }

    // The last call
    Q_EMIT finished(result);
}

}   // namespace pdf

#include "moc_pdfocrheadlessrun.cpp"
