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

#ifndef PDFOCRREVIEWEDITS_H
#define PDFOCRREVIEWEDITS_H

#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"

namespace pdf
{

class PDFOCRDocumentState;

/// THE GUARD AND THE SPECIAL EDITS OF THE REVIEW (requirement W17, words and lines). BUILT BY
/// STAGE O3 (package of the review); until then every function answers NotBuilt and changes
/// nothing.
///
/// THE GUARD: getPageEditGuard(page) is the ONE answer to "may this page be edited now" - Refused
/// with the reason while the page is in the running job (PDFOCRDocumentState::isPageInWork, which
/// the run and the rerun publish - this class never knows the run), while its result does not match the held
/// revision (PDFOCRDocumentState::ResultMatch::Pending or Changed), while the activity is Applying
/// or Stopping, or when the page has no result. Every edit of the review (the panel, the canvas,
/// Find and Replace, the rerun) asks it first and then calls the edit of PDFOCRSession, which makes
/// the undo step. The plain edits of a word or a line are NOT repeated here.
///
/// The special edits that need more than the session:
///   - addTextLine: a text line on a page without a result creates the page as NoText with the
///     fingerprint of the held revision (asked from the state; when it is not known yet the edit is
///     Refused and the pass is asked to serve the page first - nothing waits);
///   - addUserWord: the word is added to the user words of the configuration of the session within
///     the bounds of PDFOCRConfiguration (MaximumUserEntryCount, MaximumUserEntryLength).
///
/// Thread: the thread of the state (GUI). No thread of its own, no question, no file.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRReviewEdits
{
public:
    explicit PDFOCRReviewEdits(PDFOCRDocumentState* state);

    PDFOCRPartOutcome getPageEditGuard(PDFInteger pageIndex) const;
    PDFOCRPartOutcome addTextLine(PDFInteger pageIndex, const QString& text, const PDFOCRQuad& quad, int* newLineId);
    PDFOCRPartOutcome addUserWord(const QString& word);

private:
    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCRREVIEWEDITS_H
