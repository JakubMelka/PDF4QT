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

namespace pdf
{

/// What the confirm button and the status bar of the tool depend on: the phase of the core
/// (PDFOCRDocumentState::getPhase) and a few numbers. Plain values; the workspace fills them.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrConfirmFacts
{
    PDFOCRPhase phase = PDFOCRPhase::Setup;
    bool isEngineAvailable = false;
    bool canStart = false;          ///< Setup: the plan of the run can start (PDFOCRRunPlan::canStart)
    int pagesToRecognize = 0;       ///< Setup: the pages the run would recognize
    bool canApply = false;          ///< Result: a writing has something to write and no gate refuses it
    int finishedPages = 0;          ///< Preparing, Recognizing, Applying: the pages done
    int totalPages = 0;             ///< Preparing, Recognizing, Applying: the pages of the job
};

/// The confirm button of a phase
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrConfirmButton
{
    /// What a press does
    enum class Action
    {
        StartRecognition,   ///< Not a run of the shell: PDFOCRRun (PDFDocumentToolGUI::confirmWithoutRun)
        Stop,               ///< Stops the recognition, or the run of the shell that writes
        None,               ///< Stopping: nothing to press
        Apply               ///< The run of the shell: PDFDocumentToolOcr with the plan of the apply
    };

    QString text;
    QString iconName;
    bool isPrimary = true;          ///< false = the Secondary look of "Stop"
    bool isEnabled = false;
    bool isCancelShown = true;      ///< Cancel of the toolbar is hidden while the button says Stop / Stopping…
    Action action = Action::None;

    bool operator==(const PDFAppOcrConfirmButton&) const = default;
};

/// THE PHASES OF THE TOOL AS TEXTS (navrh.md 3.2, frames 1, 48, 50, 52, 55, 86 and -no-engine):
/// one pure function from the phase to the confirm button, and one to the status text. No widget,
/// no state; the texts are those of the frames. The GUI of the tool answers getConfirmText,
/// getConfirmIconName, isConfirmEnabled and confirmWithoutRun of the shell from it.
///
/// The shell of today draws one Primary confirm button and keeps Cancel: the Secondary look of
/// "Stop" and the hidden Cancel are values here, which the run package of stage O2 hands to the
/// shell when the phases Preparing / Recognizing first occur (no phase but Setup can occur in O1).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPhaseTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPhaseTexts)

public:
    PDFAppOcrPhaseTexts() = delete;

    static PDFAppOcrConfirmButton getConfirmButton(const PDFAppOcrConfirmFacts& facts);

    /// The status text of the phase; empty = the phase has none of its own here (the part that
    /// runs says it)
    static QString getStatusText(const PDFAppOcrConfirmFacts& facts);

    /// The texts of an installation without an engine (frame convert-ocr-no-engine)
    static QString getNoEngineTitle();
    static QString getNoEngineText();
};

}   // namespace pdf

#endif // PDFAPPOCRPHASE_H
