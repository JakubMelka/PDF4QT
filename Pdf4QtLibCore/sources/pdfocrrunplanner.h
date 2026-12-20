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

#ifndef PDFOCRRUNPLANNER_H
#define PDFOCRRUNPLANNER_H

#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrparts.h"
#include "pdfocrsettings.h"

#include <QSizeF>
#include <QStringList>

#include <map>
#include <utility>
#include <vector>

namespace pdf
{

class PDFOCRRuntime;

/// The decisions the old dialog asked by questions, as inputs of a run (settings of the tool,
/// parameters of an assistant, options of the batch)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunPolicy
{
    /// Pages with text and scanned images, and pages whose region lies over existing text (RN06)
    enum class MixedPages
    {
        Skip,               ///< "Skip them" - nothing is decided silently
        ReviewOnly,         ///< "Recognize for export only": all of them, never written
        MaskExistingText    ///< "Recognize the images with the text masked": only the maskable ones, the others are skipped
    };

    /// Pages with manual corrections (RN08)
    enum class CorrectedPages
    {
        Skip,       ///< "Keep corrections"
        Compare     ///< "Recognize and compare": the new result is a candidate (stage O3)
    };

    MixedPages mixedPages = MixedPages::Skip;
    CorrectedPages correctedPages = CorrectedPages::Skip;

    /// "Reduce resolution of large pages" (RN10); false = a too large page is an error of the page.
    /// The one default is the one of the settings (frame 29: on)
    bool allowReducedResolution = PDFOCRSettings::DEFAULT_REDUCE_LARGE_PAGES;
};

/// What the planning knows about one page (the caller fills it from the state and the session)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunPageInput
{
    PDFInteger pageIndex = -1;
    bool isAnalyzed = false;
    PDFOCRPageAnalysis analysis;
    std::vector<PDFOCRRegion> regions;
    PDFOCRConfiguration effectiveConfiguration;     ///< Common settings, the page exception
    QSizeF pageSize;                                ///< The rotated crop box in points (the raster size at a resolution)
    double userUnit = 1.0;
    bool hasResult = false;
    bool hasManualCorrections = false;
    bool wasReviewOnly = false;                     ///< The flag of the previous result (inherited by RN07)
};

/// Everything the planning reads: plain data, no document, no session, no registry
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunPlanInput
{
    PDFOCRPlanTicket ticket;
    PDFOCRConfiguration configuration;                  ///< The common settings
    std::vector<PDFOCRRunPageInput> pages;              ///< The pages to plan, ascending
    PDFOCRRunPolicy policy;
    bool isEngineAvailable = false;
    QString engineUnavailableReason;
    PDFOCREngineCapabilities capabilities;              ///< Of the engine of the configuration
    qint64 maximumRasterPixels = 0;                     ///< PDFOCRPagePreparer::DefaultMaximumPixels

    /// The engine of the configuration uses the language models of the model manager (an engine
    /// without managed models has nothing to check here)
    bool usesManagedModels = true;

    /// The model list was read (createInput with the runtime, after the first list of the runtime):
    /// a language of the run without a usable model is refused (frame convert-ocr-missing-models;
    /// never a download). false = not checked here, the preparation of the run resolves the models.
    bool isModelListKnown = false;
    QStringList usableLanguages;                        ///< Languages of the engine and the profile with a usable model

    /// The document allows no change (certified without permitted changes, frames
    /// convert-ocr-certified-no-changes*): the run is allowed, its results can only be reviewed and
    /// exported. Not a refusal of the run.
    bool isExportOnly = false;
};

/// The outcome of one page of a plan
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunPagePlan
{
    enum class Outcome
    {
        Recognize,
        Skip,               ///< With skipReason
        NeedsAnalysis       ///< The page was not analyzed yet: the run analyzes it and plans again
    };

    enum class SkipReason
    {
        None,
        VisibleText,            ///< "Skipped · visible text"
        MixedContent,           ///< "Skipped · text and scanned images"
        OwnLayer,               ///< "Skipped · text layer from PDF4QT"
        NeedsDecision,          ///< The policy of the mixed pages is Skip, or the page cannot be masked
        ManualCorrections,
        TooLarge                ///< Without the consent to a reduced resolution
    };

    PDFInteger pageIndex = -1;
    Outcome outcome = Outcome::Skip;
    SkipReason skipReason = SkipReason::None;
    bool isReviewOnly = false;          ///< Recognized for review and export only
    bool isTextMasked = false;          ///< The existing text is added to the masked rectangles
    bool isCompared = false;            ///< A corrected page: its result becomes a candidate
    bool isResolutionReduced = false;
    bool isRegionOverText = false;      ///< "Recognize only the drawn regions" (frame convert-ocr-drawn-regions): a region lies over the existing text, so the page is recognized for review and export only
    double requestedDpi = 0.0;
    double usedDpi = 0.0;
    QString skipText;                   ///< The translated reason of a skip (the tooltip, the skip reason of the session)
};

/// A plan of a run: what will happen with every page, and why the run cannot start. The GUI draws
/// it BEFORE the run as the forecast of the page rows, the note of the Recognition card and the
/// callouts (drawn regions, corrections exist, too large, overlapping regions) and then starts it.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRunPlan
{
    PDFOCRPlanTicket ticket;
    PDFOCRConfiguration configuration;
    PDFOCRRunPolicy policy;
    QStringList errors;                                 ///< Validation (configuration, engine, engine parameters); not empty = the run cannot start
    std::vector<std::pair<PDFInteger, QString>> regionConflicts;    ///< Pages with overlapping regions of different settings (RG07); not empty = the run cannot start
    std::vector<PDFOCRRunPagePlan> pages;
    QStringList languages;                              ///< The union of the common, page and region languages, in order (RN03)
    int recognizeCount = 0;
    int skipCount = 0;
    int unanalyzedCount = 0;

    QStringList missingLanguages;                       ///< Languages of the run without a usable model (an error says it too)
    bool isExportOnly = false;                          ///< PDFOCRRunPlanInput::isExportOnly
    QString refusal;                                    ///< Why canStart is false (the first reason, translated); empty when it is true

    bool canStart() const { return ticket.isValid() && errors.isEmpty() && regionConflicts.empty() && recognizeCount > 0 && unanalyzedCount == 0; }

    /// The run may be started although pages are not analyzed yet: PDFOCRRun analyzes the pages
    /// NeedsAnalysis in its preparation and plans again (frame convert-ocr-preparing, "checking the
    /// pages"); a page then planned as skipped is skipped
    bool canStartAfterAnalysis() const { return ticket.isValid() && errors.isEmpty() && regionConflicts.empty() && (recognizeCount > 0 || unanalyzedCount > 0); }
};

/// THE ONE PLANNING OF A RUN (requirement W03): the rules the old dialog had in startRecognition
/// and PDFOCRDocumentRunner has in a second copy. BUILT BY STAGE O2 (package of the run).
///
/// plan() is a PURE FUNCTION of its input: no document, no session, no thread, no question - so
/// the tool (the forecast and the start of a run), the run without a review (stage O6) and
/// PDFOCRDocumentRunner use the very same code. The runner (PdfTool ocr, the old batch) stays as
/// it is until stage O6 and moves onto plan() there, together with the permission gates of the
/// run without a review. Until then the runner keeps its own copy of these rules: a stage of
/// O2 - O5, which changes a rule here that the runner also has (pdfocrdocumentrunner.cpp), does
/// not change the runner but writes the change into its report as a note for stage O6, so the two
/// copies are made one again there.
///
/// Rules (inventory 5.3): the policy of the existing text per page with the region collisions
/// (PDFOCRPagePreparer::evaluateExistingTextPolicy) - under "Recognize only the drawn regions"
/// (PDFOCRExistingTextPolicy::AddInRegions, frame convert-ocr-drawn-regions) a page with an
/// inclusive region over its existing text is recognized for review and export only, whatever the
/// policy of the mixed pages says (isRegionOverText); the pages that need a decision by the given
/// policy (maskable = mixed content, no usable visible text, text rectangles, no region over the
/// text); review-only inheritance; corrected pages by the given policy; too large pages by the
/// given consent (PDFOCRPagePreparer::getLimitedDpi with the limits of the engine); overlapping
/// inclusive regions with different settings stop the run; the union of the languages.
///
/// Bounds: linear in the planned pages and their regions (10 000 regions per page by the model);
/// any thread.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRunPlanner
{
public:
    PDFOCRRunPlanner() = delete;

    /// Built by stage O2; until then a plan with the one error of PDFOCRPartOutcome::notBuilt
    static PDFOCRRunPlan plan(const PDFOCRRunPlanInput& input);

    /// The first reason why the plan cannot start now (PDFOCRRunPlan::refusal; plan() sets it): no
    /// ticket, an error, a conflict of regions, no page, pages not analyzed, no page to recognize;
    /// empty when canStart. For a plan whose pages were planned again one by one (the kept plan of
    /// the page of the tool), from its fields.
    static QString getRefusal(const PDFOCRRunPlan& plan);

    /// The input of a plan from the state of the document (GUI thread; one read per planned page).
    /// The engine of the configuration (availability, capabilities, managed models) is taken from
    /// PDFOCREngineRegistry; the models are not checked (isModelListKnown false).
    static PDFOCRRunPlanInput createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy);

    /// As above, and the usable models of the engine and the profile from the model list of the
    /// runtime (isModelListKnown once the runtime has read its first list). GUI thread.
    static PDFOCRRunPlanInput createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy, const PDFOCRRuntime* runtime);

    /// The input of the plan of a started run again (PDFOCRRun after its analysis, W03): as above
    /// with the runtime, but the common configuration, its engine and its models are those of
    /// \p configuration, and the effective configuration of a page is the one of
    /// \p pageConfigurations (a page without one gets \p configuration) - never the session of now.
    /// GUI thread.
    static PDFOCRRunPlanInput createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy, const PDFOCRRuntime* runtime,
                                          const PDFOCRConfiguration& configuration, const std::map<PDFInteger, PDFOCRConfiguration>& pageConfigurations);

    /// The resolution, which the page of the given size gets for the requested one under the
    /// limits (the arithmetic of PDFOCRPagePreparer::getLimitedDpi on the plain size of the page):
    /// \p pageSize the rotated crop box in points, \p userUnit its user unit (<= 0 or not finite
    /// = 1), \p maximumPixels and \p maximumDimension 0 = unlimited
    static double getLimitedDpi(QSizeF pageSize, double userUnit, double dpi, qint64 maximumPixels, int maximumDimension);
};

}   // namespace pdf

#endif // PDFOCRRUNPLANNER_H
