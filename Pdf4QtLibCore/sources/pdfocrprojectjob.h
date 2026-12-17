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

#ifndef PDFOCRPROJECTJOB_H
#define PDFOCRPROJECTJOB_H

#include "pdfglobal.h"
#include "pdfocrparts.h"

#include <QObject>

#include <vector>

namespace pdf
{

class PDFOCRDocumentState;

/// What an opened project file says about the held revision, BEFORE anything is loaded: the GUI
/// shows it and the user chooses
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRProjectMatch
{
    PDFOCRPartOutcome outcome;                  ///< NotBuilt until stage O4; Failed = the file cannot be read (the reason)
    quint64 revision = 0;
    QString fileName;
    bool isSameDocument = false;                ///< The fingerprint of the document is equal
    std::vector<PDFInteger> matchingPages;
    std::vector<PDFInteger> changedPages;       ///< Loaded for review only when the user asks for all
    std::vector<PDFInteger> missingPages;       ///< Beyond the pages of the document
    bool isEngineReplaced = false;              ///< The engine of the project is not available (load rule of PDFOCRSettings)
    QString projectEngineId;
};

/// How the user answered the match
enum class PDFOCRProjectLoadChoice
{
    MatchingPagesOnly,
    AllPagesForReview
};

/// THE PROJECT FILE: SAVE AND OPEN (requirement W08). BUILT BY STAGE O4 (package of the project);
/// until then every request answers NotBuilt and reads or writes nothing.
///
/// Save: the fingerprints still missing (the document's too) are computed first by the cancelable
/// overloads of PDFOCRPagePreparer, then the project is serialized and written off the thread (a
/// temporary name, renamed at the end). Open has TWO steps: open(file) reads and validates the
/// file off the thread - the configuration of a project is untrusted: PDFOCRConfiguration::validate
/// and the load rules of PDFOCRSettings are applied before anything is adopted - and reports the
/// PDFOCRProjectMatch; load(choice) then adopts it in the GUI thread (changed pages review only,
/// the checked pages restored, the history of the session cleared).
///
/// One request at a time; a request while the activity of the state is not None is Refused (a
/// run that is finishing first, then the project - decision T3: nothing is queued silently). A new
/// revision cancels a running request and drops an unanswered match.
///
/// Reports: saved(outcome), opened() (getMatch has the answer), loaded(outcome); each last, once
/// per request. Never a wait, never a question; the file comes from PDFAppFileDialogs.
/// Thread: the thread of the state (GUI).
/// Bounds: PDFOCRProjectSerializer bounds the size of a file and of every list in it.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRProjectJob : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRProjectJob(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRProjectJob() override;

    PDFOCRPartOutcome save(const QString& fileName);
    PDFOCRPartOutcome open(const QString& fileName);
    PDFOCRPartOutcome load(PDFOCRProjectLoadChoice choice);
    void cancel();
    bool isRunning() const;

    bool hasMatch() const;
    PDFOCRProjectMatch getMatch() const;

    /// The file of the project of the session (empty = never saved); "Save Project" writes there
    QString getProjectFileName() const;

Q_SIGNALS:
    void saved(const pdf::PDFOCRPartOutcome& outcome);
    void opened();
    void loaded(const pdf::PDFOCRPartOutcome& outcome);

private:
    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCRPROJECTJOB_H
