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

#include "pdfocrprojectrules.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"

namespace pdf
{

PDFOCRPartOutcome PDFOCRProjectRules::getSavePermissionGuard(PDFOCRDocumentState* state)
{
    // Coordinator's decision 5 of stage O4: the project keeps the recognized text readable - the
    // same gate as the export and the clipboard
    return PDFOCRReviewEdits(state).getCopyTextGuard();
}

PDFOCRPartOutcome PDFOCRProjectRules::getSaveGuard(PDFOCRDocumentState* state)
{
    // The reason, which lasts, first: a document without the permission never allows a save
    if (!state || !state->getEnvironment())
    {
        return getOpenGuard(state);
    }
    const PDFOCRPartOutcome permission = getSavePermissionGuard(state);
    if (!permission.isDone())
    {
        return permission;
    }
    return getOpenGuard(state);
}

PDFOCRPartOutcome PDFOCRProjectRules::getOpenGuard(PDFOCRDocumentState* state)
{
    if (!state || !state->getEnvironment())
    {
        return PDFOCRPartOutcome::refused(PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoRevision, -1));
    }
    if (state->getActivity() != PDFOCRActivity::None)
    {
        return PDFOCRPartOutcome::refused(getBusyText());
    }
    return PDFOCRPartOutcome::done();
}

qint64 PDFOCRProjectRules::getJsonContainerBudget(qint64 fileSize)
{
    return qMax<qint64>(MinimumJsonContainerBudget, fileSize / MinimumBytesPerJsonContainer);
}

qint64 PDFOCRProjectRules::getProjectUnitBudget(qint64 fileSize)
{
    return qMax<qint64>(MinimumProjectUnitBudget, fileSize / MinimumBytesPerProjectUnit);
}

QString PDFOCRProjectRules::getBusyText()
{
    return tr("Not available while the text is recognized or written");
}

}   // namespace pdf
