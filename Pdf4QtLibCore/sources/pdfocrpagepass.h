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

#ifndef PDFOCRPAGEPASS_H
#define PDFOCRPAGEPASS_H

#include "pdfglobal.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrparts.h"

#include <QImage>
#include <QObject>
#include <QSize>

#include <optional>
#include <set>
#include <vector>

namespace pdf
{

class PDFOCRTaskRunner;

/// One page as data for its row, its tooltip and the info of the current page (requirement W15).
/// The names of the states and of the classes, and every sentence, are texts of the GUI.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRPageFacts
{
    PDFInteger pageIndex = -1;
    QString pageLabel;                          ///< Only when it differs from the number of the page
    bool isAnalyzed = false;                    ///< The pass has visited the page ("not analyzed yet" is a visible state)
    PDFOCRPageContentClass contentClass = PDFOCRPageContentClass::Unknown;
    bool hasOwnLayer = false;
    bool hasResult = false;
    PDFOCRPageState state = PDFOCRPageState::Pending;
    PDFOCRDocumentState::ResultMatch match = PDFOCRDocumentState::ResultMatch::Matching;
    int wordCount = 0;
    int reviewWordCount = 0;
    bool isCorrected = false;
    bool isReviewOnly = false;
    bool hasOwnSettings = false;                ///< A page exception is switched on
    bool hasPerspective = false;
    int regionCount = 0;
    int regionsWithoutText = 0;                 ///< Inclusive regions of a recognized page without a word (EDIT-11)
    std::optional<double> skewAngle;            ///< Degrees, from the analysis or the last recognition - a value, never parsed from a text (D10)
    bool isEmptyResultOfNonEmptyPage = false;   ///< "No text was found, although the page is not empty"
    PDFOCRError error;
};

/// The megapixels and the memory of a set of pages at the EFFECTIVE resolution of each page (D9)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRWorkEstimate
{
    double megapixels = 0.0;
    qint64 rasterBytes = 0;
    int tooLargePages = 0;
};

/// THE BACKGROUND PASS OVER THE PAGES (requirement W02) and the page as data (W15, W16).
/// BUILT BY STAGE O2 (package of the pages); until then every request answers NotBuilt.
///
/// What it does: for the held revision of the state it visits every page once - analysis, page
/// fingerprint, the own text layer if it is bound and valid - and hands each result to the state
/// with the revision it was computed for (PDFOCRDocumentState::setPageAnalysis, setPageFingerprint;
/// an own layer becomes the result of the page only when the session has none and the page is in
/// no job - PDFOCRDocumentState::isPageInWork, published by the run and the rerun). Each page is a
/// work over the caches of the environment and holds its own PDFOCRFontCacheGuard while it is
/// analyzed (the cache shrinks between the pages). The VISIBLE pages are served first, then the others from the first visible page
/// outwards. Thumbnails are computed only for the pages asked for (the visible rows) at the asked
/// size and kept in a cache of at most MAXIMUM_THUMBNAILS images. The fingerprint of the document
/// is NOT part of the pass (the 200-page rule of the old dialog is gone): the project part asks for
/// it when it needs it, asynchronously and cancelable.
///
/// How it works: ONE asynchronous job (a PDFOCRTaskRunner of the part) that fans out over the
/// pages by PDFExecutionPolicy::execute in batches of BATCH_SIZE pages and delivers each batch
/// before it starts the next (so a visible page never waits for the whole document). Its control
/// is asked before every page; the fingerprints use the cancelable overloads. A new revision
/// (PDFOCRDocumentState::revisionChanged) cancels the pass and starts it again for the new one.
///
/// Reports: pageReady(page) after the state has the data of a page; thumbnailReady(page);
/// finished() once per pass. Progress: getVisitedPages. Never a wait, never a question.
///
/// BUDGET (the row of stage O2 with a generated document of 2 000 pages must show all of it, by
/// counts and by order, never by a time):
///   - the first pageReady signals are those of the visible pages, whatever their indices; no page
///     outside of the visible ones is delivered before all visible ones are;
///   - at most MAXIMUM_THUMBNAILS thumbnails exist after the view has scrolled over all pages;
///   - per page the pass keeps nothing itself: the state keeps one analysis and one fingerprint;
///   - a new revision in the middle: no data of the old revision reaches the state afterwards (the
///     state refuses them) and the old pass visits fewer than all pages (its control was asked);
///   - getPageFacts(page) reads one page (constant in the page count); nothing of this class is
///     linear in the page count per user action.
///
/// Thread: the thread of the state (GUI). Hostile input: the analysis and the fingerprint of a page
/// are bounded by PDFOCRPagePreparer; a page that throws is delivered as analyzed with an error.
///
/// Lifetime: a child of the workspace of the page, destroyed BEFORE the state (the workspace's
/// destructor deletes it first). Its destructor touches nothing but its own members (the runner
/// cancels its work; the state is not read or written there) - a work in flight holds only its
/// copies (the environment, the revision number).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRPagePass : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRPagePass(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRPagePass() override;

    static constexpr int MAXIMUM_THUMBNAILS = 256;
    static constexpr int BATCH_SIZE = 16;

    /// Starts (or restarts) the pass for the held revision
    PDFOCRPartOutcome start();
    void cancel();
    bool isRunning() const;
    PDFInteger getVisitedPages() const;

    /// The pages the view shows now (served first) and the size of their thumbnails in device
    /// pixels (an empty size = no thumbnails)
    void setVisiblePages(const std::vector<PDFInteger>& pages, QSize thumbnailSize);

    /// The thumbnail of a page; null = not computed (yet, or dropped from the cache)
    QImage getThumbnail(PDFInteger pageIndex) const;

    /// The page as data (W15)
    PDFOCRPageFacts getPageFacts(PDFInteger pageIndex) const;

    /// The helper selections of Check Pages (W16, PG08): the heuristic rules live here
    enum class Selection
    {
        WithoutText,        ///< No own layer and the class Image or Empty
        WithOwnLayer,
        WithErrors,         ///< The state Error or Canceled
        ToReview            ///< A result with words to review
    };
    std::set<PDFInteger> select(Selection selection) const;

    /// The work of a set of pages (PG10, PG12)
    PDFOCRWorkEstimate estimate(const std::set<PDFInteger>& pages) const;

Q_SIGNALS:
    void pageReady(qint64 pageIndex);
    void thumbnailReady(qint64 pageIndex);
    void finished();

private:
    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCRPAGEPASS_H
