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

#ifndef PDFSCANPREPARATIONSESSION_H
#define PDFSCANPREPARATIONSESSION_H

#include "pdfglobal.h"
#include "pdfocrenvironment.h"
#include "pdfocrparts.h"

#include <QObject>
#include <QStringList>

namespace pdf
{

/// What Prepare Scanned Pages would do, as data of its panel
struct PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationForecast
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O8
    quint64 revision = 0;
    int sourcePages = 0;
    int outputPages = 0;            ///< A split page makes two
    int changedPages = 0;
    QStringList warnings;           ///< Each one sentence (a page with an own text layer, a page with vector content, ...)
};

/// THE SESSION OF PREPARE SCANNED PAGES WITHOUT WIDGETS (requirement W20). BUILT BY STAGE O8
/// (the tool Prepare Scanned Pages, a tool of its own with its own page); until then every request
/// answers NotBuilt. A SEPARATE class from the parts of Recognize Text: it shares with them only
/// the revision environment, the task runner and the storage (PDFOCRSettings::SCOPE_PREPARE_SCANS).
///
/// What it holds for the held revision: the settings of every page with the flag "edited by the
/// user" (a proposal never overwrites an edited value); the proposals of the detection (skew with
/// the minimum angle, orientation with the confidence 30, split, crop) computed by ONE asynchronous
/// work that fans out over the pages by PDFExecutionPolicy; the rule "same size" (the median per
/// odd / even output page); the output pages; the forecast with its warnings; the render of one
/// result page (bounded by PDFOCRPagePreparer::DefaultMaximumPixels, cancelable, the newest request
/// wins).
///
/// The writing is a run of the core tool of Prepare Scanned Pages through the shell with a plan
/// and a ticket of the held revision (as PDFDocumentToolOcr does); the decision about an own text
/// layer of a changed page is an input of the plan, never a question.
///
/// Reports: proposalsReady(), previewReady(); each last. Never a wait. Thread: the thread of the
/// owner (GUI). Bounds: the per-page settings are linear in the pages; nothing else is kept per
/// page.
class PDF4QTLIBCORESHARED_EXPORT PDFScanPreparationSession : public QObject
{
    Q_OBJECT

public:
    explicit PDFScanPreparationSession(QObject* parent);
    virtual ~PDFScanPreparationSession() override;

    /// A new revision of the document: the settings of the pages that still exist are kept
    PDFOCRPartOutcome setRevision(PDFOCRRevisionEnvironmentPointer environment);

    PDFOCRPartOutcome startProposals();
    void cancel();
    bool isRunning() const;

    PDFScanPreparationForecast getForecast() const;

Q_SIGNALS:
    void proposalsReady();
    void previewReady();

private:
    PDFOCRRevisionEnvironmentPointer m_environment;
};

}   // namespace pdf

#endif // PDFSCANPREPARATIONSESSION_H
