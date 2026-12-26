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

#ifndef PDFOCRPARTS_H
#define PDFOCRPARTS_H

#include "pdfglobal.h"

#include <QString>

namespace pdf
{

// THE PARTS OF THE CORE OF RECOGNIZE TEXT (the working name of the plan was PDFOCRWorkspace; one
// class with twenty-two duties was not built). Each part has ONE duty, files of its own and one
// stage that builds it; the stage owns the files of the part and nobody else edits them. Every
// part obeys the same rules:
//
//   - widget free, one object per open tool (or per run), in the thread of its owner (GUI);
//   - it works on the held revision of PDFOCRDocumentState and hands its results in there with the
//     revision they were computed for; a plan starts with a PDFOCRPlanTicket;
//   - work off the thread goes through a PDFOCRTaskRunner of the part (start, cancel, generation,
//     the result in the thread of the owner, the progress as values); per-page parallel work inside
//     of a work only through PDFExecutionPolicy; a recognition job only through PDFOCRRuntime;
//   - it NEVER asks the user and never blocks: what the old dialog asked is an input (a policy) or
//     comes back as data the GUI draws; a refusal is a PDFOCRPartOutcome (a status and a
//     translated reason);
//   - it never reads a locale, a QSettings or a widget;
//   - its signals are emitted last and never from a destructor.
//
// built in O1: PDFOCRTaskRunner (pdfocrtask.h), PDFOCRRevisionEnvironment (pdfocrenvironment.h),
// PDFOCRRuntime (pdfocrruntime.h), PDFOCRDocumentState (pdfocrdocumentstate.h), PDFOCRSettings
// (pdfocrsettings.h), the frame of PDFDocumentToolOcr (pdfdocumenttool_ocr.h).
//
// declared in O1, built later (each header says its stage; until then every function answers
// NotBuilt): PDFOCRPagePass and PDFOCRPageFacts (pdfocrpagepass.h, O2), PDFOCRLanguageList
// (pdfocrlanguages.h, O2), PDFOCRRunPlanner (pdfocrrunplanner.h, O2), PDFOCRRun (pdfocrrun.h, O2),
// PDFOCRApplyPlanner (pdfocrapplyplan.h, O2), PDFOCRCanvasImages (pdfocrcanvasimages.h, O2),
// PDFOCRRerun and PDFOCRReviewEdits (pdfocrrerun.h, pdfocrreviewedits.h, O3), PDFOCRRegionEdits
// (pdfocrregionedits.h, O4), PDFOCRExportJob (pdfocrexportjob.h, O4), PDFOCRProjectJob
// (pdfocrprojectjob.h, O4), PDFOCRCompressionPreview (pdfocrcompressionpreview.h, O4),
// PDFOCRHeadlessRun (pdfocrheadlessrun.h, O6), PDFScanPreparationSession
// (pdfscanpreparationsession.h, O8).
//
// built in O3 before its packages: PDFOCRReviewEdits (pdfocrreviewedits.h: the guard of an edit,
// the special edits, Undo / Redo, the permission CopyContent) and PDFOCRReviewCursor
// (pdfocrreviewcursor.h: the current word, the order and the counts of the review, the commands of
// a word). The packages of the review call them and never keep a rule of their own beside them.
//
// built in O4 (regions and outputs): PDFOCRRegionEdits (pdfocrregionedits.h: the one way of the
// regions, the page exceptions and the perspective, their guards and bounds; built before the
// packages), the rule of unsaved work in PDFOCRDocumentState (hasUnsavedWork, beginWorkSave /
// endWorkSave, setProjectResults, markPageWritten), the confirmation of a lossy compression
// (PDFOCRCompressionConfirmation and the functions of PDFOCRApplyPlanner), PDFOCRCompressionPreview,
// PDFOCRExportJob, PDFOCRProjectJob with PDFOCRProjectRules (pdfocrprojectrules.h: the one gate of a
// save and the bounds of a project file), and the target Region of PDFOCRRerun. Each GUI part owns
// its job as a child; a job cancels itself on a new revision and in its destructor.
//
// declared in the joint stage O5 + O6 + O8 (K12), built by its packages (each header is the
// contract; until then every function answers NotBuilt): the run without a review and its gates
// (PDFOCRHeadlessRun, pdfocrheadlessrun.h - the gates are built; package BATCHCORE), the batch
// (PDFOCRBatchJob and PDFOCRBatchSettings, pdfocrbatchjob.h - the settings and the names of the
// outputs are built; BATCHCORE), the session of Prepare Scanned Pages (PDFScanPreparationSession,
// pdfscanpreparationsession.h - the stored defaults are built; PREPCORE) with its tool
// (PDFDocumentToolPrepareScans, pdfdocumenttool_preparescans.h - the check of a plan is built),
// the work of the language manager (PDFOCRRuntime, part (e); LANG) and its table without widgets
// (PDFOCRModelView, pdfocrmodelview.h - built). The two new tools are tools of their own: they
// share the runtime, the task runner, the environment and the storage with Recognize Text and
// nothing of its state.

/// How a request to a part ended
enum class PDFOCRPartStatus
{
    Done,           ///< The request was taken (an asynchronous one: started)
    NotBuilt,       ///< The part belongs to a later stage: NOTHING was done and there is no result
    Refused,        ///< The request cannot be done now; the reason says why
    Canceled,
    Failed
};

/// The answer of a part to a request: never a message box
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRPartOutcome
{
    PDFOCRPartStatus status = PDFOCRPartStatus::NotBuilt;
    QString reason;     ///< Translated; empty for Done

    bool isDone() const { return status == PDFOCRPartStatus::Done; }

    static PDFOCRPartOutcome done() { return PDFOCRPartOutcome{ PDFOCRPartStatus::Done, QString() }; }

    /// The answer of a part that is not built yet: the reason names the stage ("O2")
    static PDFOCRPartOutcome notBuilt(const char* stage);
    static PDFOCRPartOutcome refused(const QString& reason) { return PDFOCRPartOutcome{ PDFOCRPartStatus::Refused, reason }; }
    static PDFOCRPartOutcome failed(const QString& reason) { return PDFOCRPartOutcome{ PDFOCRPartStatus::Failed, reason }; }
};

}   // namespace pdf

#endif // PDFOCRPARTS_H
