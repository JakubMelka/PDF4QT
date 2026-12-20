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

#ifndef PDFAPPOCRPHASE_H
#define PDFAPPOCRPHASE_H

#include "pdfappglobal.h"
#include "pdfocrdocumentstate.h"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <vector>

namespace pdf
{

/// What the confirm button and the status bar of the tool depend on: the phase of the core
/// (PDFOCRDocumentState::getPhase) and a few numbers. Plain values; the workspace fills them.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrConfirmFacts
{
    PDFOCRPhase phase = PDFOCRPhase::Setup;
    bool isEngineAvailable = false;
    bool canStart = false;          ///< Setup: the run can start, also with pages the run analyzes first (PDFOCRRunPlan::canStartAfterAnalysis)
    int pagesToRecognize = 0;       ///< Setup: the pages the run would recognize, with the pages not analyzed yet (recognizeCount + unanalyzedCount)
    bool canApply = false;          ///< Result: a writing has something to write and no gate refuses it
    int finishedPages = 0;          ///< Preparing, Recognizing, Stopping, Applying: the pages done (Applying: the pages the write has finished)
    int totalPages = 0;             ///< Preparing, Recognizing, Stopping, Applying: the pages of the job, of the write

    // Setup: what the kept plan says about the start (frames 5, 32, 46)
    bool hasNoLanguage = false;             ///< No language is checked (frame 5)
    QString profileName;                    ///< The profile of the models ("Quality"), with missingLanguageNames
    QStringList missingLanguageNames;       ///< The languages without an installed model, by their names (frame 46)
    int reducedResolutionPages = 0;         ///< Pages whose resolution the run reduces (frame 32)
    double reducedRequestedDpi = 0.0;       ///< The resolution they asked for
    bool isReviewShown = false;             ///< The tab Review is built (the default text names it only then)

    // Setup (R10c-13): the notice of the profile of the panel (frames 43, 44), the pages whose text layer
    // from PDF4QT the plan recognizes again (frame 18)
    QString missingModelsProfileName;       ///< The profile was loaded, its models are not installed (43)
    QString otherEngineProfileName;         ///< The profile was not loaded: saved for another OCR engine (44)
    std::vector<PDFInteger> replacedLayerPages; ///< Ascending; bounded by the pages of the plan

    // Setup, Result (R10c-13): the plan can only export (frames 114, 115), the facts of the current page
    // (frames 56, 117; PDFOCRPagePass::getPageFacts)
    bool isExportOnly = false;
    PDFInteger currentPage = -1;
    bool isCurrentPageWithoutText = false;  ///< Its result found no text, the page is not empty ("Picture only")
    double currentPageSkew = 0.0;           ///< The skew the analysis found (degrees), 0 below PDFAppOcrPageTexts::MINIMUM_SKEW_DEGREES

    // Applying (R10c-13): the plan of the write takes every page with a result - no checked page has one (frame 89)
    bool isApplyOfAllResults = false;

    // Stopping: the pages the job still finishes (frame 52)
    std::vector<PDFInteger> activePages;

    // Recognizing (frame 50): the workers the job really uses (PDFOCRRunProgress::workerCount; 0 = no job yet)
    int workerCount = 0;

    // Recognizing, Stopping (stage O3): the activity is the rerun of a word or a line of the review, not a run of pages
    // (PDFOCRRerun::isRunning while no PDFOCRRun runs) - no count of pages, Stop stops the rerun
    bool isRerunning = false;

    // The last run of the held revision (frames 53 - 55, 57): shown in Setup and Result until a new run, a
    // write or a new revision
    bool hasLastRun = false;
    bool wasLastRunStopped = false;
    qint64 lastRunMilliseconds = 0;
    int lastRunFailedPages = 0;
    int lastRunKeptResults = 0;

    // Setup (stage O4): the first page of the plan whose regions overlap (frame 45; -1 = none) with the names of the
    // first pair, and the policy "Recognize only the drawn regions" (frame 19)
    PDFInteger regionConflictPage = -1;
    QString regionConflictFirst;
    QString regionConflictSecond;
    bool isDrawnRegionsPolicy = false;

    // Result (stage O4): the lossy compression waits for its confirmation (frame 35), the pages it is confirmed for
    // (frame 39; 0 = none or not lossy), the permissions do not allow copying the recognized text (frame 103)
    bool isCompressionNotConfirmed = false;
    int confirmedCompressionPages = 0;
    bool isCopyRefused = false;
};

/// The confirm button and the Stop button of a phase
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrConfirmButton
{
    /// What a press of the confirm button does
    enum class Action
    {
        StartRecognition,   ///< Not a run of the shell: PDFOCRRun (PDFDocumentToolGUI::confirmWithoutRun)
        None,               ///< Nothing: a recognition or a write runs (their Stop is the shell's own Stop button)
        Apply               ///< The run of the shell: PDFDocumentToolOcr with the plan of the apply
    };

    QString text;
    QString iconName;
    bool isPrimary = true;          ///< false = the Secondary look while a recognition or a write runs
    bool isEnabled = false;
    bool isCancelShown = true;      ///< Cancel of the toolbar is hidden while Stop / Stopping… is shown
    Action action = Action::None;

    /// THE STOP (owner 2026-12-16): the shell's own Stop button with the count, never the confirm
    /// button in another role. Shown while a recognition is prepared, runs or stops (the work of the
    /// tool's own: PDFDocumentToolGUI::isOwnRunActive) and while the shell's run writes the text layer.
    bool isStopShown = false;
    QString stopText;               ///< "Stop (5/45)", "Stopping…"
    bool isStopEnabled = false;     ///< "Stopping…" takes no press

    bool operator==(const PDFAppOcrConfirmButton&) const = default;
};

/// THE PHASES OF THE TOOL AS TEXTS (navrh.md 3.2, frames 1, 48, 50, 52, 55, 86 and -no-engine):
/// one pure function from the phase to the confirm button and the Stop button, and one to the
/// status text. No widget, no state; the texts are those of the frames. The GUI of the tool answers
/// getConfirmText, getConfirmIconName, isConfirmEnabled, confirmWithoutRun, isOwnRunActive,
/// getStopText and isStopEnabled of the shell from it.
///
/// While a recognition or a write runs the frames draw "Stop (5/45)" in the place of the confirm
/// button; the shell wins (owner 2026-12-16): its own Stop button carries the text with the count,
/// the confirm button is hidden by the shell as for every running tool (it says the same text, with
/// the Secondary look, disabled, without an action) and Cancel is hidden.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPhaseTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPhaseTexts)

public:
    PDFAppOcrPhaseTexts() = delete;

    static PDFAppOcrConfirmButton getConfirmButton(const PDFAppOcrConfirmFacts& facts);

    /// The status text of the phase; empty = the phase has none of its own here (the part that
    /// runs says it)
    static QString getStatusText(const PDFAppOcrConfirmFacts& facts);

    /// The end of the last run ("Recognition finished in 92 s", "Stopped after 16 s"; frames 53 -
    /// 57); empty without one
    static QString getLastRunText(const PDFAppOcrConfirmFacts& facts);

    /// What the current page says ("Page 9: no text found · picture only", "Page 10: skew 1.8°
    /// detected by the analysis"; frames 56, 117); empty without such a fact
    static QString getCurrentPageText(const PDFAppOcrConfirmFacts& facts);

    /// "Czech and English", "Czech, German and English"
    static QString joinNames(const QStringList& names);

    /// The texts of an installation without an engine (frame convert-ocr-no-engine)
    static QString getNoEngineTitle();
    static QString getNoEngineText();

    /// Frame 45: "Page 3: the regions “Text block” and “Paragraph” overlap"
    static QString getRegionConflictStatusText(PDFInteger pageIndex, const QString& firstName, const QString& secondName);

    /// Frame 19: the status of the policy "Recognize only the drawn regions"
    static QString getDrawnRegionsStatusText();
};

}   // namespace pdf

#endif // PDFAPPOCRPHASE_H
