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

#include "pdfappocrphase.h"
#include "pdfapplocale.h"
#include "pdfappocrexportdialog.h"
#include "pdfappocroutputsection.h"
#include "pdfappocrworkspace.h"

namespace pdf
{

PDFAppOcrConfirmButton PDFAppOcrPhaseTexts::getConfirmButton(const PDFAppOcrConfirmFacts& facts)
{
    using Action = PDFAppOcrConfirmButton::Action;

    PDFAppOcrConfirmButton button;
    switch (facts.phase)
    {
        case PDFOCRPhase::Setup:
            // "Recognize 45 Pages"
            button.text = facts.pagesToRecognize == 1 ? tr("Recognize 1 Page") : tr("Recognize %Ln Pages", nullptr, qMax(0, facts.pagesToRecognize));
            button.iconName = QStringLiteral("play");
            button.isPrimary = true;
            button.isEnabled = facts.isEngineAvailable && facts.canStart && facts.pagesToRecognize > 0;
            button.isCancelShown = true;
            button.action = Action::StartRecognition;
            break;

        case PDFOCRPhase::Preparing:
        case PDFOCRPhase::Recognizing:
        case PDFOCRPhase::Applying:
        {
            // "Stop (5/45)" on the shell's own Stop button (owner 2026-12-16); the confirm button, which the shell
            // hides, has the same text without an action. A write shows the page being written (frame 86,
            // "Stop (31/43)": the rule of the status and of the card), a recognition its finished pages.
            const int shown = facts.phase == PDFOCRPhase::Applying ? PDFAppOcrWorkspace::getShownWritePage(facts.finishedPages, facts.totalPages) : facts.finishedPages;
            button.text = tr("Stop (%1/%2)").arg(PDFAppLocale::formatNumber(qMax(0, shown)), PDFAppLocale::formatNumber(qMax(0, facts.totalPages)));
            if (facts.isRerunning && facts.phase != PDFOCRPhase::Applying)
            {
                // The rerun of a word or a line has no pages to count (no frame: the Stop of the shell without a count)
                button.text = tr("Stop");
            }
            button.iconName = QStringLiteral("stop");
            button.isPrimary = false;
            button.isEnabled = false;
            button.isCancelShown = false;
            button.action = Action::None;
            button.isStopShown = true;
            button.stopText = button.text;
            button.isStopEnabled = true;
            break;
        }

        case PDFOCRPhase::Stopping:
            button.text = tr("Stopping…");
            button.iconName = QStringLiteral("stop");
            button.isPrimary = false;
            button.isEnabled = false;
            button.isCancelShown = false;
            button.action = Action::None;
            button.isStopShown = true;
            button.stopText = button.text;
            button.isStopEnabled = false;
            break;

        case PDFOCRPhase::Result:
            button.text = tr("Apply to PDF");
            button.iconName = QStringLiteral("check");
            button.isPrimary = true;
            button.isEnabled = facts.canApply;
            button.isCancelShown = true;
            button.action = Action::Apply;
            break;
    }
    return button;
}

QString PDFAppOcrPhaseTexts::getStatusText(const PDFAppOcrConfirmFacts& facts)
{
    switch (facts.phase)
    {
        case PDFOCRPhase::Setup:
        {
            if (!facts.isEngineAvailable)
            {
                return getNoEngineTitle();
            }

            // Why the run cannot start, or what it will do (frames 5, 46, 32), before the end of the last run
            if (facts.hasNoLanguage)
            {
                return tr("Recognition cannot be started: no language is checked");
            }
            if (!facts.missingModelsProfileName.isEmpty() && !facts.missingLanguageNames.isEmpty())
            {
                // Frame 43: the profile loaded with models that are not installed
                return tr("Profile %1 loaded · its models are not installed").arg(facts.missingModelsProfileName);
            }
            if (!facts.missingLanguageNames.isEmpty())
            {
                return tr("%1 models of %2 are not installed").arg(facts.profileName, joinNames(facts.missingLanguageNames));
            }
            if (!facts.otherEngineProfileName.isEmpty())
            {
                // Frame 44
                return tr("Profile %1 not loaded – its OCR engine is not available").arg(facts.otherEngineProfileName);
            }
            if (facts.regionConflictPage >= 0)
            {
                // Frame 45: the run cannot start
                return getRegionConflictStatusText(facts.regionConflictPage, facts.regionConflictFirst, facts.regionConflictSecond);
            }
            if (facts.isExportOnly)
            {
                // Frame 114
                return tr("Certified without permitted changes – the result can only be exported");
            }
            if (facts.reducedResolutionPages > 0)
            {
                return (facts.reducedResolutionPages == 1 ? tr("1 page is too large for %1 DPI – its resolution is reduced")
                                                          : tr("%Ln pages are too large for %1 DPI – their resolution is reduced", nullptr, facts.reducedResolutionPages))
                        .arg(PDFAppLocale::formatNumber(qRound64(facts.reducedRequestedDpi)));
            }
            if (!facts.replacedLayerPages.empty())
            {
                // Frame 18
                return facts.replacedLayerPages.size() == 1
                        ? tr("Pages that already have text: the text layer from PDF4QT on page %1 is recognized again and replaced").arg(PDFAppLocale::formatPageNumbers(facts.replacedLayerPages))
                        : tr("Pages that already have text: the text layers from PDF4QT on pages %1 are recognized again and replaced").arg(PDFAppLocale::formatPageNumbers(facts.replacedLayerPages));
            }
            if (facts.isDrawnRegionsPolicy)
            {
                // Frame 19
                return getDrawnRegionsStatusText();
            }

            const QString pageText = getCurrentPageText(facts);
            if (!pageText.isEmpty())
            {
                return pageText;
            }

            const QString lastRun = getLastRunText(facts);
            if (!lastRun.isEmpty())
            {
                return lastRun;
            }

            // navrh.md 3.1; Review is named only when its tab is built
            return facts.isReviewShown ? tr("The document is not modified. Results appear in Review; Apply to PDF writes the invisible text layer.")
                                       : tr("The document is not modified. Apply to PDF writes the invisible text layer.");
        }

        case PDFOCRPhase::Preparing:
            return tr("Preparing the recognition: language models, checking the pages…");

        case PDFOCRPhase::Recognizing:
            if (facts.isRerunning)
            {
                // The rerun of a word or a line (no frame; its own text comes from its part while it runs)
                return tr("Recognizing the selected area again · Stop keeps the current text");
            }
            if (facts.workerCount > 0)
            {
                // Frame 50: "Recognizing 45 pages with 2 workers · closing the tab stops the recognition"
                return tr("Recognizing %1 with %2 · closing the tab stops the recognition")
                        .arg(facts.totalPages == 1 ? tr("1 page") : tr("%Ln pages", nullptr, qMax(0, facts.totalPages)),
                             facts.workerCount == 1 ? tr("1 worker") : tr("%Ln workers", nullptr, facts.workerCount));
            }

            // The job has not started yet (no worker count)
            return facts.totalPages == 1 ? tr("Recognizing 1 page · closing the tab stops the recognition")
                                         : tr("Recognizing %Ln pages · closing the tab stops the recognition", nullptr, qMax(0, facts.totalPages));

        case PDFOCRPhase::Stopping:
            if (facts.isRerunning)
            {
                // No frame: the rerun of a word or a line stops
                return tr("Stopping the recognition of the selected area – the current text is kept");
            }

            // Frame 52: the pages the job still finishes
            if (facts.activePages.size() == 1)
            {
                return tr("Stopping: page %1 is being finished").arg(PDFAppLocale::formatNumber(qint64(facts.activePages.front()) + 1));
            }
            if (facts.activePages.size() > 1)
            {
                // "9 and 11" (bounded by the workers of the job)
                QStringList numbers;
                for (const PDFInteger pageIndex : facts.activePages)
                {
                    numbers << PDFAppLocale::formatNumber(qint64(pageIndex) + 1);
                }
                return tr("Stopping: pages %1 are being finished").arg(joinNames(numbers));
            }
            return tr("Stopping: the pages in work are being finished");

        case PDFOCRPhase::Result:
        {
            // Frame 115: the result can only be exported
            if (facts.isExportOnly)
            {
                return tr("Certified without permitted changes – Export in the toolbar saves the recognized text");
            }

            // Stage O4: the lossy compression waits for the preview (frame 35), the text may not leave the tool (103),
            // the compression is confirmed (39)
            if (facts.isCompressionNotConfirmed)
            {
                return PDFAppOcrOutputBlock::getNotConfirmedStatusText();
            }
            if (facts.isCopyRefused)
            {
                return PDFAppOcrExportTexts::getNotPermittedStatusText();
            }
            if (facts.confirmedCompressionPages > 0)
            {
                return PDFAppOcrOutputBlock::getConfirmedStatusText(facts.confirmedCompressionPages);
            }

            // The current page (frames 56, 117), else the end of the run, which made the result (frames 53 - 57)
            const QString pageText = getCurrentPageText(facts);
            return pageText.isEmpty() ? getLastRunText(facts) : pageText;
        }

        case PDFOCRPhase::Applying:
            // The write is the shell's run, whose status is PDFDocumentToolGUI::getRunningStatusText; while its
            // result dialog decides, frame 89 says that every page with a result is written
            if (facts.isApplyOfAllResults)
            {
                return tr("No checked page has a result – all pages with a result are written");
            }
            break;
    }
    return QString();
}

QString PDFAppOcrPhaseTexts::getCurrentPageText(const PDFAppOcrConfirmFacts& facts)
{
    if (facts.currentPage < 0)
    {
        return QString();
    }

    const QString pageNumber = PDFAppLocale::formatNumber(qint64(facts.currentPage) + 1);
    if (facts.isCurrentPageWithoutText)
    {
        // Frame 56
        return tr("Page %1: no text found · picture only").arg(pageNumber);
    }
    if (facts.currentPageSkew > 0.0)
    {
        // Frame 117
        return tr("Page %1: skew %2° detected by the analysis").arg(pageNumber, PDFAppLocale::getUiLocale().toString(facts.currentPageSkew, 'f', 1));
    }
    return QString();
}

QString PDFAppOcrPhaseTexts::getLastRunText(const PDFAppOcrConfirmFacts& facts)
{
    if (!facts.hasLastRun)
    {
        return QString();
    }

    // "92 s": whole seconds of the locale of the application
    const QString duration = tr("%1 s").arg(PDFAppLocale::formatNumber(qMax<qint64>(0, (facts.lastRunMilliseconds + 500) / 1000)));
    if (facts.wasLastRunStopped)
    {
        // Frames 53, 54
        if (facts.lastRunKeptResults > 0)
        {
            return facts.lastRunKeptResults == 1 ? tr("Stopped after %1 · previous results of 1 page were kept").arg(duration)
                                                 : tr("Stopped after %1 · previous results of %Ln pages were kept", nullptr, facts.lastRunKeptResults).arg(duration);
        }
        return tr("Stopped after %1").arg(duration);
    }

    // Frames 55, 57
    if (facts.lastRunFailedPages > 0)
    {
        return facts.lastRunFailedPages == 1 ? tr("Recognition finished in %1 · 1 page failed").arg(duration)
                                             : tr("Recognition finished in %1 · %Ln pages failed", nullptr, facts.lastRunFailedPages).arg(duration);
    }
    return tr("Recognition finished in %1").arg(duration);
}

QString PDFAppOcrPhaseTexts::joinNames(const QStringList& names)
{
    // "Czech and English", "Czech, German and English" (bounded by the languages of a run)
    if (names.size() <= 1)
    {
        return names.isEmpty() ? QString() : names.front();
    }
    return tr("%1 and %2", "the last two names of a list").arg(names.mid(0, names.size() - 1).join(tr(", ", "the separator of the names of a list")), names.back());
}

QString PDFAppOcrPhaseTexts::getNoEngineTitle()
{
    return tr("No OCR engine in this installation");
}

QString PDFAppOcrPhaseTexts::getRegionConflictStatusText(PDFInteger pageIndex, const QString& firstName, const QString& secondName)
{
    return tr("Page %1: the regions “%2” and “%3” overlap").arg(PDFAppLocale::formatNumber(qint64(pageIndex) + 1), firstName, secondName);
}

QString PDFAppOcrPhaseTexts::getDrawnRegionsStatusText()
{
    return tr("Pages that already have text: only the drawn regions are recognized; a region over the existing text is not written");
}

QString PDFAppOcrPhaseTexts::getNoEngineText()
{
    return tr("This installation of PDF4QT has no OCR engine, so a new recognition cannot be started. You can still open a saved OCR project to review, export and apply it, and manage the language models.");
}

}   // namespace pdf
