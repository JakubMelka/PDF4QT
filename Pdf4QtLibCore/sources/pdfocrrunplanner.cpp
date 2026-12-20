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

#include "pdfocrrunplanner.h"
#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrruntime.h"
#include "pdfpage.h"

#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

namespace pdf
{

/// Helpers of the planning of a run
class PDFOCRRunPlannerHelper
{
public:
    PDFOCRRunPlannerHelper() = delete;

    /// Appends the languages not yet in the union (kept in its order)
    static void addLanguages(QStringList& languages, QSet<QString>& known, const QStringList& added)
    {
        for (const QString& language : added)
        {
            if (!known.contains(language))
            {
                known.insert(language);
                languages << language;
            }
        }
    }

    /// The name of a region in a text
    static QString getRegionName(const PDFOCRRegion& region)
    {
        return region.name.isEmpty() ? QString::number(region.id) : region.name;
    }

    /// Overlapping inclusive regions with different settings (RG07): the first conflict of the
    /// page or an empty text. A sweep over the regions sorted by their left edge: a region is
    /// compared only with the regions, which still reach its left edge.
    static QString findRegionConflict(PDFInteger pageIndex, const std::vector<PDFOCRRegion>& regions)
    {
        std::vector<const PDFOCRRegion*> inclusive;
        inclusive.reserve(regions.size());
        for (const PDFOCRRegion& region : regions)
        {
            if (region.type == PDFOCRRegionType::Recognize)
            {
                inclusive.push_back(&region);
            }
        }

        if (inclusive.size() < 2)
        {
            return QString();
        }

        std::stable_sort(inclusive.begin(), inclusive.end(), &PDFOCRRunPlannerHelper::isLeftOf);

        std::vector<const PDFOCRRegion*> active;
        for (const PDFOCRRegion* region : inclusive)
        {
            const QRectF rect = region->rect.normalized();
            std::erase_if(active, [&rect](const PDFOCRRegion* other) { return other->rect.normalized().right() <= rect.left(); });

            for (const PDFOCRRegion* other : active)
            {
                if (other->rect.normalized().intersects(rect) && !(other->configuration == region->configuration))
                {
                    return PDFTranslationContext::tr("Page %1: the regions “%2” and “%3” overlap and have different settings.")
                            .arg(pageIndex + 1).arg(getRegionName(*other), getRegionName(*region));
                }
            }

            active.push_back(region);
        }

        return QString();
    }

    static bool isLeftOf(const PDFOCRRegion* left, const PDFOCRRegion* right)
    {
        return left->rect.normalized().left() < right->rect.normalized().left();
    }

    /// The reason of a page skipped by the policy of the existing text
    static PDFOCRRunPagePlan::SkipReason getSkipReason(const PDFOCRPageAnalysis& analysis, bool isDecision)
    {
        if (analysis.hasOwnOCRLayer)
        {
            return PDFOCRRunPagePlan::SkipReason::OwnLayer;
        }
        if (analysis.contentClass == PDFOCRPageContentClass::Mixed)
        {
            return PDFOCRRunPagePlan::SkipReason::MixedContent;
        }
        return isDecision ? PDFOCRRunPagePlan::SkipReason::NeedsDecision : PDFOCRRunPagePlan::SkipReason::VisibleText;
    }

    /// The existing text of the page can be masked (RN06): a scan with a small invisible or
    /// foreign text, no visible text, and no region over the text
    static bool isMaskable(const PDFOCRRunPageInput& page)
    {
        const PDFOCRPageAnalysis& analysis = page.analysis;
        return analysis.contentClass == PDFOCRPageContentClass::Mixed &&
               !analysis.hasVisibleText &&
               !analysis.textRectangles.empty() &&
               PDFOCRPagePreparer::getRegionsCollidingWithText(analysis, page.regions).empty();
    }

    /// The input of the pages from the state; the common configuration and the configurations of
    /// the pages are \p configuration and \p pageConfigurations, or (nullptr) those of the session
    static PDFOCRRunPlanInput createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy,
                                          const PDFOCRConfiguration* configuration, const std::map<PDFInteger, PDFOCRConfiguration>* pageConfigurations);

    /// The usable models of the engine and the profile of the input from the model list of the runtime
    static void addModels(PDFOCRRunPlanInput& input, const PDFOCRRuntime* runtime);
};

double PDFOCRRunPlanner::getLimitedDpi(QSizeF pageSize, double userUnit, double dpi, qint64 maximumPixels, int maximumDimension)
{
    // The arithmetic of PDFOCRPagePreparer::getLimitedDpi and getRasterSize (IMAGE-01, ARCH-02)
    const double unit = userUnit > 0.0 && std::isfinite(userUnit) ? userUnit : 1.0;
    const double scale = PDF_POINT_TO_INCH * unit;
    const double widthInInches = pageSize.width() * scale;
    const double heightInInches = pageSize.height() * scale;
    const double areaInInches = widthInInches * heightInInches;

    if (!std::isfinite(areaInInches) || areaInInches <= 0.0)
    {
        return dpi;
    }

    double limitedDpi = dpi;
    if (maximumPixels > 0 && areaInInches * dpi * dpi > double(maximumPixels))
    {
        limitedDpi = std::floor(std::sqrt(double(maximumPixels) / areaInInches));
    }

    const double longerSide = qMax(widthInInches, heightInInches);
    if (maximumDimension > 0 && longerSide * limitedDpi > double(maximumDimension))
    {
        limitedDpi = std::min(limitedDpi, std::floor(double(maximumDimension) / longerSide));
    }

    if (limitedDpi >= dpi)
    {
        return dpi;
    }

    // The raster size is rounded, so the limit can still be exceeded by a few pixels
    for (int i = 0; i < 8 && limitedDpi > 1.0; ++i)
    {
        const double width = pageSize.width() * scale * limitedDpi;
        const double height = pageSize.height() * scale * limitedDpi;
        if (!std::isfinite(width) || !std::isfinite(height) || width <= 0.0 || height <= 0.0 ||
            width > double(std::numeric_limits<int>::max() / 4) || height > double(std::numeric_limits<int>::max() / 4))
        {
            limitedDpi -= 1.0;
            continue;
        }

        const qint64 rasterWidth = qMax(1, qRound(width));
        const qint64 rasterHeight = qMax(1, qRound(height));
        const bool fits = (maximumPixels <= 0 || rasterWidth * rasterHeight <= maximumPixels) &&
                          (maximumDimension <= 0 || (rasterWidth <= maximumDimension && rasterHeight <= maximumDimension));
        if (fits)
        {
            break;
        }
        limitedDpi -= 1.0;
    }

    return limitedDpi;
}

PDFOCRRunPlan PDFOCRRunPlanner::plan(const PDFOCRRunPlanInput& input)
{
    PDFOCRRunPlan plan;
    plan.ticket = input.ticket;
    plan.configuration = input.configuration;
    plan.policy = input.policy;
    plan.isExportOnly = input.isExportOnly;

    const PDFOCRConfiguration& configuration = input.configuration;
    const PDFOCRExistingTextPolicy textPolicy = configuration.existingTextPolicy;

    // Validation (RN02): the engine, the configuration, the parameters of the engine
    if (!input.isEngineAvailable)
    {
        QString text = PDFTranslationContext::tr("No OCR engine in this installation.");
        if (!input.engineUnavailableReason.isEmpty())
        {
            text += QChar(' ') + input.engineUnavailableReason;
        }
        plan.errors << text;
    }
    plan.errors << configuration.validate();
    if (input.isEngineAvailable)
    {
        QStringList parameterErrors;
        PDFOCRConfiguration::validateEngineParameters(configuration.engineParameters, input.capabilities.parameters, &parameterErrors);
        plan.errors << parameterErrors;
    }

    const qint64 maximumPixels = input.maximumRasterPixels > 0 ? input.maximumRasterPixels : PDFOCRPagePreparer::DefaultMaximumPixels;
    const QSize maximumImageSize = input.capabilities.maximumImageSize;
    const int maximumDimension = maximumImageSize.isEmpty() ? 0 : qMin(maximumImageSize.width(), maximumImageSize.height());

    QSet<QString> knownLanguages;
    PDFOCRRunPlannerHelper::addLanguages(plan.languages, knownLanguages, configuration.languages);

    // The pages: linear in the pages and their regions (the region sweep of a page is bounded by
    // the regions of the model)
    plan.pages.reserve(input.pages.size());
    for (const PDFOCRRunPageInput& page : input.pages)
    {
        PDFOCRRunPagePlan pagePlan;
        pagePlan.pageIndex = page.pageIndex;
        pagePlan.requestedDpi = page.effectiveConfiguration.dpi;
        pagePlan.usedDpi = pagePlan.requestedDpi;

        const QString conflict = PDFOCRRunPlannerHelper::findRegionConflict(page.pageIndex, page.regions);
        if (!conflict.isEmpty())
        {
            plan.regionConflicts.emplace_back(page.pageIndex, conflict);
        }

        if (!page.isAnalyzed)
        {
            // Analyzed by the preparation of the run, which plans again (RN04)
            pagePlan.outcome = PDFOCRRunPagePlan::Outcome::NeedsAnalysis;
            ++plan.unanalyzedCount;
            plan.pages.push_back(std::move(pagePlan));
            continue;
        }

        const bool hasInclusiveRegions = std::any_of(page.regions.cbegin(), page.regions.cend(), [](const PDFOCRRegion& region) { return region.type == PDFOCRRegionType::Recognize; });

        // The policy of the existing text, with the regions over the text (RN05) and the given
        // policy of the pages, which need a decision (RN06)
        QString reason;
        bool isRecognized = false;

        // "Recognize only the drawn regions" (frame convert-ocr-drawn-regions): a region over the existing text is
        // recognized for review and export only, whatever the policy of the mixed pages says - the words would lie over
        // the text, so they are never written; a page whose regions lie beside the text is decided below (written)
        const bool isRegionOverText = textPolicy == PDFOCRExistingTextPolicy::AddInRegions && !PDFOCRPagePreparer::getRegionsCollidingWithText(page.analysis, page.regions).empty();
        const PDFOCRPagePreparer::PolicyDecision decision = isRegionOverText ? PDFOCRPagePreparer::PolicyDecision::Recognize
                                                                             : PDFOCRPagePreparer::evaluateExistingTextPolicy(page.analysis, textPolicy, hasInclusiveRegions, &reason, &page.regions);
        pagePlan.isRegionOverText = isRegionOverText;
        pagePlan.isReviewOnly = isRegionOverText;
        switch (decision)
        {
            case PDFOCRPagePreparer::PolicyDecision::Recognize:
                isRecognized = true;
                break;

            case PDFOCRPagePreparer::PolicyDecision::Skip:
                pagePlan.skipReason = PDFOCRRunPlannerHelper::getSkipReason(page.analysis, false);
                pagePlan.skipText = reason;
                break;

            case PDFOCRPagePreparer::PolicyDecision::NeedsDecision:
            {
                switch (input.policy.mixedPages)
                {
                    case PDFOCRRunPolicy::MixedPages::Skip:
                        pagePlan.skipReason = PDFOCRRunPlannerHelper::getSkipReason(page.analysis, true);
                        pagePlan.skipText = PDFTranslationContext::tr("Page requires a manual decision (existing text). %1").arg(reason);
                        break;

                    case PDFOCRRunPolicy::MixedPages::ReviewOnly:
                        isRecognized = true;
                        pagePlan.isReviewOnly = true;
                        break;

                    case PDFOCRRunPolicy::MixedPages::MaskExistingText:
                        if (PDFOCRRunPlannerHelper::isMaskable(page))
                        {
                            isRecognized = true;
                            pagePlan.isTextMasked = true;
                        }
                        else
                        {
                            pagePlan.skipReason = PDFOCRRunPlannerHelper::getSkipReason(page.analysis, true);
                            pagePlan.skipText = PDFTranslationContext::tr("Page requires a manual decision, its existing text cannot be masked. %1").arg(reason);
                        }
                        break;
                }
                break;
            }
        }

        // Manual corrections are never replaced silently (RN08)
        if (isRecognized && page.hasManualCorrections)
        {
            if (input.policy.correctedPages == PDFOCRRunPolicy::CorrectedPages::Skip)
            {
                isRecognized = false;
                pagePlan.isReviewOnly = false;
                pagePlan.isTextMasked = false;
                pagePlan.skipReason = PDFOCRRunPagePlan::SkipReason::ManualCorrections;
                pagePlan.skipText = PDFTranslationContext::tr("The page contains manual corrections, they are kept.");
            }
            else
            {
                pagePlan.isCompared = true;
            }
        }

        // Review only (RN07): every page of the policy ReviewOnly; otherwise the flag of the
        // previous result is inherited, unless the page is writable now
        if (isRecognized)
        {
            if (textPolicy == PDFOCRExistingTextPolicy::ReviewOnly)
            {
                pagePlan.isReviewOnly = true;
            }
            else if (page.wasReviewOnly && !pagePlan.isReviewOnly && !pagePlan.isTextMasked)
            {
                if (PDFOCRPagePreparer::evaluateExistingTextPolicy(page.analysis, textPolicy, true, nullptr) != PDFOCRPagePreparer::PolicyDecision::Recognize ||
                    page.analysis.hasUsableVisibleText())
                {
                    pagePlan.isReviewOnly = true;
                }
            }
        }

        // A page too large for the memory limit or for the image size of the engine gets a reduced
        // resolution only with the consent (RN10)
        if (isRecognized)
        {
            const double limitedDpi = getLimitedDpi(page.pageSize, page.userUnit, pagePlan.requestedDpi, maximumPixels, maximumDimension);
            if (limitedDpi + 0.5 < pagePlan.requestedDpi)
            {
                pagePlan.usedDpi = limitedDpi;
                if (input.policy.allowReducedResolution && limitedDpi >= 1.0)
                {
                    pagePlan.isResolutionReduced = true;
                }
                else
                {
                    isRecognized = false;
                    pagePlan.isReviewOnly = false;
                    pagePlan.isTextMasked = false;
                    pagePlan.isCompared = false;
                    pagePlan.skipReason = PDFOCRRunPagePlan::SkipReason::TooLarge;
                    pagePlan.skipText = PDFTranslationContext::tr("The page is too large for the requested resolution (%1 DPI instead of %2 DPI). Select a lower resolution, or allow the reduced resolution.")
                            .arg(qRound(limitedDpi)).arg(qRound(pagePlan.requestedDpi));
                }
            }
        }

        if (isRecognized)
        {
            pagePlan.outcome = PDFOCRRunPagePlan::Outcome::Recognize;
            pagePlan.skipReason = PDFOCRRunPagePlan::SkipReason::None;
            ++plan.recognizeCount;

            // The union of the languages (RN03)
            PDFOCRRunPlannerHelper::addLanguages(plan.languages, knownLanguages, page.effectiveConfiguration.languages);
            for (const PDFOCRRegion& region : page.regions)
            {
                PDFOCRRunPlannerHelper::addLanguages(plan.languages, knownLanguages, region.configuration.languages);
            }
        }
        else
        {
            pagePlan.outcome = PDFOCRRunPagePlan::Outcome::Skip;
            ++plan.skipCount;
        }

        plan.pages.push_back(std::move(pagePlan));
    }

    // One model set of the run (RN03): bounded as the languages of one configuration
    if (plan.languages.size() > PDFOCRConfiguration::MaximumLanguageCount)
    {
        plan.errors << PDFTranslationContext::tr("A recognition can use at most %1 languages; the settings of the pages and the regions use %2.").arg(PDFOCRConfiguration::MaximumLanguageCount).arg(plan.languages.size());
    }

    // The models are never downloaded by a run: a missing one is a refusal (LG14)
    if (input.isEngineAvailable && input.usesManagedModels && input.isModelListKnown)
    {
        const QSet<QString> usable(input.usableLanguages.cbegin(), input.usableLanguages.cend());
        for (const QString& language : plan.languages)
        {
            if (!usable.contains(language))
            {
                plan.missingLanguages << language;
            }
        }

        if (!plan.missingLanguages.isEmpty())
        {
            plan.errors << PDFTranslationContext::tr("The language models of the profile %1 are not installed: %2. PDF4QT does not fall back to other models.")
                           .arg(PDFOCRConfiguration::getProfileName(configuration.profile), plan.missingLanguages.join(QStringLiteral(", ")));
        }
    }

    plan.refusal = getRefusal(plan);
    return plan;
}

QString PDFOCRRunPlanner::getRefusal(const PDFOCRRunPlan& plan)
{
    // The first reason why the run cannot start now
    if (!plan.ticket.isValid())
    {
        return PDFTranslationContext::tr("The tool has no document.");
    }
    if (!plan.errors.isEmpty())
    {
        return plan.errors.front();
    }
    if (!plan.regionConflicts.empty())
    {
        return plan.regionConflicts.front().second;
    }
    if (plan.pages.empty())
    {
        return PDFTranslationContext::tr("No page is checked.");
    }
    if (plan.unanalyzedCount > 0)
    {
        return PDFTranslationContext::tr("%n page(s) are not analyzed yet.", nullptr, plan.unanalyzedCount);
    }
    if (plan.recognizeCount == 0)
    {
        return PDFTranslationContext::tr("There is no page to recognize: every checked page is skipped.");
    }
    return QString();
}

PDFOCRRunPlanInput PDFOCRRunPlanner::createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy)
{
    return PDFOCRRunPlannerHelper::createInput(state, pages, policy, nullptr, nullptr);
}

PDFOCRRunPlanInput PDFOCRRunPlanner::createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy, const PDFOCRRuntime* runtime,
                                                 const PDFOCRConfiguration& configuration, const std::map<PDFInteger, PDFOCRConfiguration>& pageConfigurations)
{
    PDFOCRRunPlanInput input = PDFOCRRunPlannerHelper::createInput(state, pages, policy, &configuration, &pageConfigurations);
    PDFOCRRunPlannerHelper::addModels(input, runtime);
    return input;
}

void PDFOCRRunPlannerHelper::addModels(PDFOCRRunPlanInput& input, const PDFOCRRuntime* runtime)
{
    if (runtime && runtime->isModelListReady() && input.usesManagedModels)
    {
        // Bounded by the models of the catalog and of the folders
        const std::vector<PDFOCRModelInfo> models = runtime->getModelManager()->getUsableLanguageModels(input.configuration.engineId, input.configuration.profile, true);
        for (const PDFOCRModelInfo& model : models)
        {
            input.usableLanguages << model.language;
        }
        input.isModelListKnown = true;
    }
}

PDFOCRRunPlanInput PDFOCRRunPlannerHelper::createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy,
                                                      const PDFOCRConfiguration* configuration, const std::map<PDFInteger, PDFOCRConfiguration>* pageConfigurations)
{
    PDFOCRRunPlanInput input;
    input.policy = policy;
    input.maximumRasterPixels = PDFOCRPagePreparer::DefaultMaximumPixels;
    if (!state)
    {
        return input;
    }

    const PDFOCRSession* session = state->getSession();
    input.ticket = state->createPlanTicket();
    input.configuration = configuration ? *configuration : session->getConfiguration();
    input.isExportOnly = state->getFacts().certificationPermissions == PDFOCRApplyProcessor::CertificationPermissions::NoChanges;

    // The engine of the configuration (the registry is thread safe)
    if (std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(input.configuration.engineId))
    {
        input.isEngineAvailable = factory->isAvailable(&input.engineUnavailableReason);
        input.capabilities = factory->getCapabilities();
        input.usesManagedModels = factory->usesManagedModels();
    }
    else
    {
        input.isEngineAvailable = false;
        input.engineUnavailableReason = PDFTranslationContext::tr("OCR engine '%1' is not available.").arg(input.configuration.engineId);
    }

    // The pages of the held revision, ascending, each once
    std::vector<PDFInteger> sortedPages = pages;
    std::sort(sortedPages.begin(), sortedPages.end());
    sortedPages.erase(std::unique(sortedPages.begin(), sortedPages.end()), sortedPages.end());

    const PDFOCRRevisionEnvironmentPointer& environment = state->getEnvironment();
    const PDFCatalog* catalog = environment ? environment->getDocument()->getCatalog() : nullptr;
    const PDFInteger pageCount = state->getPageCount();

    input.pages.reserve(sortedPages.size());
    for (const PDFInteger pageIndex : sortedPages)
    {
        if (pageIndex < 0 || pageIndex >= pageCount)
        {
            continue;
        }

        PDFOCRRunPageInput page;
        page.pageIndex = pageIndex;
        if (const PDFOCRPageAnalysis* analysis = state->getPageAnalysis(pageIndex))
        {
            page.isAnalyzed = true;
            page.analysis = *analysis;
        }
        if (pageConfigurations)
        {
            auto it = pageConfigurations->find(pageIndex);
            page.effectiveConfiguration = it != pageConfigurations->cend() ? it->second : input.configuration;
        }
        else
        {
            page.effectiveConfiguration = session->getEffectiveConfiguration(pageIndex);
        }

        if (const PDFPage* pdfPage = catalog ? catalog->getPage(size_t(pageIndex)) : nullptr)
        {
            page.pageSize = pdfPage->getRotatedCropBox().size();
            page.userUnit = pdfPage->getUserUnit();
        }

        if (const PDFOCRPageResult* result = session->getPage(pageIndex))
        {
            page.regions = result->regions;
            page.hasResult = result->hasResult();
            page.hasManualCorrections = page.hasResult && session->hasManualCorrections(pageIndex);
            page.wasReviewOnly = result->reviewOnly;
        }

        input.pages.push_back(std::move(page));
    }

    return input;
}

PDFOCRRunPlanInput PDFOCRRunPlanner::createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy, const PDFOCRRuntime* runtime)
{
    PDFOCRRunPlanInput input = createInput(state, pages, policy);
    PDFOCRRunPlannerHelper::addModels(input, runtime);
    return input;
}

}   // namespace pdf
