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

#ifndef PDFOCRREGIONEDITS_H
#define PDFOCRREGIONEDITS_H

#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"

#include <QStringList>

#include <vector>

namespace pdf
{

class PDFOCRDocumentState;

/// THE EDITS OF THE REGIONS, OF THE PAGE EXCEPTIONS AND OF THE PERSPECTIVE (requirement W17,
/// regions). BUILT BY STAGE O4 (package of the regions); until then every function answers
/// NotBuilt and changes nothing.
///
/// What it guards and does, each edit ONE undo step of the session:
///   - regions of a page: add, change, remove are edits of PDFOCRSession behind the page guard of
///     PDFOCRReviewEdits::getPageEditGuard (a page WITHOUT a result may get regions: only the
///     running job - PDFOCRDocumentState::isPageInWork - and the activity forbid it); at most
///     PDFOCRValidator's count of regions per page;
///   - getRegionConflicts: the overlapping inclusive regions with different settings of a page as
///     sentences - the same rule PDFOCRRunPlanner uses to stop a run (it lives in the planner; this
///     function forwards);
///   - the page exception "switched on": a page can have its exception switched on with values
///     equal to the common ones; the switch is working data of the session (getSessionData), the
///     values are the PDFOCRPageOverride of the session;
///   - the perspective: validatePerspective (four corners inside of the page, a convex quad, a
///     minimum area) and copyPerspective to the pages of the same crop box and rotation (the count
///     of the changed pages comes back).
///
/// Thread: the thread of the state (GUI). No thread of its own, no question, no file.
/// Bounds: linear in the regions of one page; copyPerspective linear in the pages.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRegionEdits
{
public:
    explicit PDFOCRRegionEdits(PDFOCRDocumentState* state);

    PDFOCRPartOutcome getRegionEditGuard(PDFInteger pageIndex) const;
    QStringList getRegionConflicts(PDFInteger pageIndex) const;

    bool isPageExceptionOn(PDFInteger pageIndex) const;
    PDFOCRPartOutcome setPageExceptionOn(PDFInteger pageIndex, bool on);

    PDFOCRPartOutcome validatePerspective(PDFInteger pageIndex, const PDFOCRQuad& corners) const;
    PDFOCRPartOutcome copyPerspective(PDFInteger sourcePageIndex, int* changedPages);

private:
    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCRREGIONEDITS_H
