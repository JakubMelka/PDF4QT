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

#ifndef PDFOCREXPORTJOB_H
#define PDFOCREXPORTJOB_H

#include "pdfglobal.h"
#include "pdfocrparts.h"
#include "pdfocrsettings.h"

#include <QObject>
#include <QStringList>

#include <utility>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;

/// What is exported
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRExportRequest
{
    enum class Scope
    {
        CurrentPage,
        CheckedPages,
        AllResults
    };

    Scope scope = Scope::AllResults;
    PDFInteger currentPage = -1;
    PDFOCRExportOptions options;
    QString fileName;               ///< Chosen by the user (PDFAppFileDialogs); with isFilePerPage the stem of the files
};

/// The report of an export
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRExportReport
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O4; Refused = no CopyContent permission; Failed = the file error
    int exportedPages = 0;
    int noTextPages = 0;
    qint64 words = 0;
    std::vector<std::pair<PDFInteger, QString>> skippedPages;   ///< With the reason of each
    QStringList files;              ///< Written files
    bool isSourceEncrypted = false; ///< A fact for the callout of the dialog ("the text leaves an encrypted document")
};

/// THE EXPORT OF THE RECOGNIZED TEXT - TXT, hOCR, ALTO, TSV (requirement W07). BUILT BY STAGE O4
/// (package of the export); until then start() answers NotBuilt and writes nothing.
///
/// Gate: the text leaves the document, so the export is Refused without the CopyContent
/// permission of the held revision (ISO 32000-2, Table 22, bit 5; PDFOCRDocumentFacts) - checked
/// in start(), BEFORE a file is opened.
///
/// How: start() copies the results of the scope out of the session (plain data), then ONE
/// asynchronous work (a PDFOCRTaskRunner of the part) formats and writes; a file is written to a
/// temporary name and renamed at the end, a canceled export leaves no file. The session is never
/// read off the thread.
///
/// Reports: finished(report) last, once per started export; getDone / getTotal pages while it
/// runs. Never a wait, never a question. Thread: the thread of the state (GUI).
/// Bounds: the pages of the scope; one page in memory at a time while writing.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRExportJob : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRExportJob(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRExportJob() override;

    PDFOCRPartOutcome start(const PDFOCRExportRequest& request);
    void cancel();
    bool isRunning() const;
    qint64 getDone() const;
    qint64 getTotal() const;

Q_SIGNALS:
    void finished(const pdf::PDFOCRExportReport& report);

private:
    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCREXPORTJOB_H
