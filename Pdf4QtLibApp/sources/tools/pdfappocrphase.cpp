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
            button.text = tr("Recognize %Ln Pages", nullptr, qMax(0, facts.pagesToRecognize));
            button.iconName = QStringLiteral("play");
            button.isPrimary = true;
            button.isEnabled = facts.isEngineAvailable && facts.canStart && facts.pagesToRecognize > 0;
            button.isCancelShown = true;
            button.action = Action::StartRecognition;
            break;

        case PDFOCRPhase::Preparing:
        case PDFOCRPhase::Recognizing:
        case PDFOCRPhase::Applying:
            // "Stop (5/45)"
            button.text = tr("Stop (%1/%2)").arg(PDFAppLocale::formatNumber(qMax(0, facts.finishedPages)), PDFAppLocale::formatNumber(qMax(0, facts.totalPages)));
            button.iconName = QStringLiteral("stop");
            button.isPrimary = false;
            button.isEnabled = true;
            button.isCancelShown = false;
            button.action = Action::Stop;
            break;

        case PDFOCRPhase::Stopping:
            button.text = tr("Stopping…");
            button.iconName = QStringLiteral("stop");
            button.isPrimary = false;
            button.isEnabled = false;
            button.isCancelShown = false;
            button.action = Action::None;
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
            return facts.isEngineAvailable ? tr("The document is not modified. Results appear in Review; Apply to PDF writes the invisible text layer.")
                                           : getNoEngineTitle();

        case PDFOCRPhase::Preparing:
            return tr("Preparing the recognition: language models, checking the pages…");

        case PDFOCRPhase::Recognizing:
        case PDFOCRPhase::Stopping:
        case PDFOCRPhase::Result:
        case PDFOCRPhase::Applying:
            // The texts of these phases carry the numbers of their part (workers, pages being
            // finished, seconds): the part that runs says them
            break;
    }
    return QString();
}

QString PDFAppOcrPhaseTexts::getNoEngineTitle()
{
    return tr("No OCR engine in this installation");
}

QString PDFAppOcrPhaseTexts::getNoEngineText()
{
    return tr("This installation of PDF4QT has no OCR engine, so a new recognition cannot be started. You can still open a saved OCR project to review, export and apply it, and manage the language models.");
}

}   // namespace pdf
