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

#ifndef PDFOCRHEADLESSRUN_H
#define PDFOCRHEADLESSRUN_H

#include "pdfglobal.h"
#include "pdfocrcompression.h"
#include "pdfocrconfiguration.h"
#include "pdfocrenvironment.h"
#include "pdfocrparts.h"
#include "pdfocrrunplanner.h"

#include <QObject>

#include <vector>

namespace pdf
{

class PDFOCRRuntime;

/// One run without a review
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessRequest
{
    enum class Output
    {
        TextLayer,      ///< The result is a new document with the text layer (the shell or the batch decides where it goes)
        Text            ///< The result is the recognized text; needs the CopyContent permission
    };

    PDFOCRRevisionEnvironmentPointer environment;   ///< The document and its own caches
    std::vector<PDFInteger> pages;                  ///< Empty = all

    /// The recognition. Its compression (PDFOCRConfiguration::compression, for example of the
    /// stored configuration) is NEVER used for a write; a lossy mode there refuses the request
    /// (isCompressionAllowed)
    PDFOCRConfiguration configuration;
    PDFOCRRunPolicy policy;                         ///< Every decision the dialog asked is given here
    Output output = Output::TextLayer;

    /// THE ONE HOME of the compression of the write; only a mode isCompressionModeAllowed accepts
    PDFOCRCompressionSettings compression;
};

/// One page of the report of a run without a review
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessPageRecord
{
    PDFInteger pageIndex = -1;
    PDFOCRRunPagePlan plan;
    PDFOCRPageState state = PDFOCRPageState::Pending;
    int words = 0;
    int reviewWords = 0;
    QString errorText;
};

/// The result of a run without a review
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessResult
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O6
    PDFDocumentPointer document;    ///< Output::TextLayer: the new document; null = nothing was written
    QString text;                   ///< Output::Text
    std::vector<PDFOCRHeadlessPageRecord> pages;
};

/// THE RUN WITHOUT A REVIEW (requirement W10, decision 7 of the plan): for the assistant (stage O7)
/// and the batch (stage O6). BUILT BY STAGE O6 (package of the batch), which also moves
/// PDFOCRDocumentRunner (PdfTool ocr) onto PDFOCRRunPlanner::plan so that only one planning is
/// left; until then start() answers NotBuilt and starts nothing.
///
/// Order of the gates, all BEFORE the recognition starts and each a Refused outcome with its
/// reason: the configuration is valid; the engine is available; the models are installed (a model
/// is NEVER downloaded here); a run that writes needs Modify and must not break a certification
/// (the shell decides the signatures); a run that returns text needs CopyContent (finding D6: the
/// text of a document without the permission never leaves it - not into a result, a log or an
/// error message); the compression of the request is allowed by isCompressionAllowed (the write
/// uses PDFOCRHeadlessRequest::compression only, never the compression of the configuration -
/// the old PDFOCRDocumentRunner writes with configuration.compression: stage O6 moves it onto this
/// rule).
///
/// How: plan (PDFOCRRunPlanner::plan with the given policy; a page that would need a question is
/// skipped with its reason in the record), recognize (a job of PDFOCRRuntime with the environment
/// of the request), write or collect the text. NO event loop of its own and no wait: the caller
/// gets finished(result) in its thread (the old PDFOCRDocumentRunner has a QEventLoop - it is not
/// used from the GUI thread).
///
/// Thread: the thread of the owner; the owner may be retired while it runs (the runtime owns the
/// job, the result is then dropped). Bounds: the pages of the request; the text of a result is
/// bounded by MAXIMUM_TEXT_SIZE characters (the rest is reported as cut).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRHeadlessRun : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRHeadlessRun(PDFOCRRuntime* runtime, QObject* parent);
    virtual ~PDFOCRHeadlessRun() override;

    static constexpr qint64 MAXIMUM_TEXT_SIZE = qint64(64) << 20;

    /// THE ONE RULE of the compression of a run without a review (owner 2026-12-16): nothing
    /// lossy is written unseen, so only Off and Lossless. Built in O1 (the panels of O6 / O7 ask it).
    static bool isCompressionModeAllowed(PDFOCRCompressionMode mode);

    /// The rule for a whole request: the compression of the write is allowed, and the
    /// configuration carries no lossy mode either (it is never used for the write - a lossy mode
    /// there is a request that was put together wrong, for example from a stored configuration)
    static bool isCompressionAllowed(const PDFOCRHeadlessRequest& request);

    PDFOCRPartOutcome start(const PDFOCRHeadlessRequest& request);
    void stop();
    bool isRunning() const;

Q_SIGNALS:
    void finished(const pdf::PDFOCRHeadlessResult& result);

private:
    PDFOCRRuntime* m_runtime = nullptr;
};

}   // namespace pdf

#endif // PDFOCRHEADLESSRUN_H
