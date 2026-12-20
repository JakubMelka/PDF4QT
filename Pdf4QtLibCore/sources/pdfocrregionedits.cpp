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

#include "pdfocrregionedits.h"
#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrrunplanner.h"
#include "pdfocrsession.h"
#include "pdfpage.h"

#include <QLineF>
#include <QPointer>

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Helpers of the edits of the regions
class PDFOCRRegionEditsHelper
{
public:
    PDFOCRRegionEditsHelper() = delete;

    /// The order of the sweep of the conflicts (the planner's: by the left edge)
    static bool isLeftOf(const PDFOCRRegion* left, const PDFOCRRegion* right)
    {
        return left->rect.normalized().left() < right->rect.normalized().left();
    }

    /// The own settings of a region can be used (see PDFOCRRegionEdits)
    static bool isValidOverride(const PDFOCRRegionOverride& configuration)
    {
        if (configuration.languages.size() > PDFOCRConfiguration::MaximumLanguageCount ||
            !std::all_of(configuration.languages.cbegin(), configuration.languages.cend(), &PDFOCRConfiguration::isValidLanguageIdentifier))
        {
            return false;
        }

        if (configuration.segmentation != -1 && !isLayout(configuration.segmentation))
        {
            return false;
        }

        return configuration.rotation == -1 || isRotation(configuration.rotation);
    }

    /// A layout of the engine (bounded by the layouts)
    static bool isLayout(int value)
    {
        const std::vector<PDFOCRLayout>& layouts = PDFOCRConfiguration::getLayouts();
        return std::any_of(layouts.cbegin(), layouts.cend(), [value](PDFOCRLayout layout) { return int(layout) == value; });
    }

    static bool isRotation(int value)
    {
        return value == 0 || value == 90 || value == 180 || value == 270;
    }

    /// The same box of two pages (the corners of a perspective are coordinates of the page)
    static bool isSameBox(const QRectF& first, const QRectF& second)
    {
        constexpr qreal TOLERANCE = 0.01;
        return std::abs(first.left() - second.left()) <= TOLERANCE && std::abs(first.top() - second.top()) <= TOLERANCE &&
               std::abs(first.width() - second.width()) <= TOLERANCE && std::abs(first.height() - second.height()) <= TOLERANCE;
    }

    /// The page has an own value the dialog of the page or an old project gave it (not the perspective)
    static bool hasOwnValue(const PDFOCRPageOverride& pageOverride)
    {
        return pageOverride.languages || pageOverride.layout || pageOverride.rotation || pageOverride.dpi || pageOverride.autoOrientation || pageOverride.deskew;
    }
};

PDFOCRRegionEdits::PDFOCRRegionEdits(PDFOCRDocumentState* state) :
    m_state(state)
{

}

QRectF PDFOCRRegionEdits::getCropBox(PDFInteger pageIndex, int* rotation) const
{
    if (rotation)
    {
        *rotation = 0;
    }

    if (!m_state || !m_state->getEnvironment() || pageIndex < 0 || pageIndex >= m_state->getPageCount())
    {
        return QRectF();
    }

    const PDFCatalog* catalog = m_state->getEnvironment()->getDocument()->getCatalog();
    const PDFPage* page = catalog ? catalog->getPage(size_t(pageIndex)) : nullptr;
    if (!page)
    {
        return QRectF();
    }

    if (rotation)
    {
        switch (page->getPageRotation())
        {
            case PageRotation::None:
                *rotation = 0;
                break;

            case PageRotation::Rotate90:
                *rotation = 90;
                break;

            case PageRotation::Rotate180:
                *rotation = 180;
                break;

            case PageRotation::Rotate270:
                *rotation = 270;
                break;
        }
    }

    return page->getCropBox().normalized();
}

// -------------------------------------------------------------------------
// The guard of the regions
// -------------------------------------------------------------------------

PDFOCRPageEditRefusal PDFOCRRegionEdits::getRegionEditRefusal(PDFInteger pageIndex) const
{
    // The guard of the review; a page without a result may get regions
    const PDFOCRPageEditRefusal refusal = PDFOCRReviewEdits(m_state).getPageEditRefusal(pageIndex);
    return refusal == PDFOCRPageEditRefusal::NoResult ? PDFOCRPageEditRefusal::None : refusal;
}

PDFOCRPartOutcome PDFOCRRegionEdits::getRegionEditGuard(PDFInteger pageIndex) const
{
    const PDFOCRPageEditRefusal refusal = getRegionEditRefusal(pageIndex);
    return refusal == PDFOCRPageEditRefusal::None ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getRefusalText(refusal, pageIndex));
}

QString PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal refusal, PDFInteger pageIndex)
{
    const QString page = QString::number(pageIndex + 1);
    switch (refusal)
    {
        case PDFOCRPageEditRefusal::None:
        case PDFOCRPageEditRefusal::NoResult:
        case PDFOCRPageEditRefusal::FingerprintUnknown:
            break;

        case PDFOCRPageEditRefusal::NoRevision:
            return tr("No document is open in the tool.");

        case PDFOCRPageEditRefusal::NoPage:
            return tr("The page is not in the document.");

        case PDFOCRPageEditRefusal::Applying:
            return tr("The text layer is being written. Regions and page settings can be changed again when the writing has ended.");

        case PDFOCRPageEditRefusal::Stopping:
            return tr("The recognition is stopping. Regions and page settings can be changed again when it has stopped.");

        case PDFOCRPageEditRefusal::InWork:
            return tr("Page %1 is being recognized. Its regions and settings can be changed after its recognition has finished.").arg(page);

        case PDFOCRPageEditRefusal::Pending:
            return tr("Page %1 is being compared with the changed document. Try again in a moment.").arg(page);

        case PDFOCRPageEditRefusal::Changed:
            return tr("The content of page %1 has changed since it was recognized. Recognize the page again to change its regions.").arg(page);
    }

    return QString();
}

// -------------------------------------------------------------------------
// The regions
// -------------------------------------------------------------------------

std::vector<PDFOCRRegion> PDFOCRRegionEdits::getRegions(PDFInteger pageIndex) const
{
    const PDFOCRPageResult* record = m_state ? m_state->getSession()->getPage(pageIndex) : nullptr;
    return record ? record->regions : std::vector<PDFOCRRegion>();
}

PDFOCRPartOutcome PDFOCRRegionEdits::checkRegion(PDFInteger pageIndex, const PDFOCRRegion& region, QRectF* clippedRect) const
{
    if (clippedRect)
    {
        *clippedRect = QRectF();
    }

    const QRectF cropBox = getCropBox(pageIndex, nullptr);
    if (!cropBox.isValid())
    {
        return getInvalidCropBoxRefusal(pageIndex);
    }

    return checkRegionOfPage(region, cropBox, clippedRect);
}

PDFOCRPartOutcome PDFOCRRegionEdits::getInvalidCropBoxRefusal(PDFInteger pageIndex) const
{
    const bool hasRevision = m_state && m_state->getEnvironment();
    if (!hasRevision)
    {
        return PDFOCRPartOutcome::refused(getRefusalText(PDFOCRPageEditRefusal::NoRevision, pageIndex));
    }
    if (pageIndex < 0 || pageIndex >= m_state->getPageCount())
    {
        return PDFOCRPartOutcome::refused(getRefusalText(PDFOCRPageEditRefusal::NoPage, pageIndex));
    }
    return PDFOCRPartOutcome::refused(getEmptyCropBoxText(pageIndex));
}

QString PDFOCRRegionEdits::getEmptyCropBoxText(PDFInteger pageIndex)
{
    return tr("Page %1 has no visible area (its crop box is empty), so it has no regions, page settings or corners.").arg(pageIndex + 1);
}

PDFOCRPartOutcome PDFOCRRegionEdits::checkRegionOfPage(const PDFOCRRegion& region, const QRectF& cropBox, QRectF* clippedRect)
{
    if (clippedRect)
    {
        *clippedRect = QRectF();
    }

    // The rectangle: finite, then what of it lies on the page
    const QRectF rect = region.rect.normalized();
    if (!PDFOCRValidator::isValidRect(rect, 1.0e6))
    {
        return PDFOCRPartOutcome::refused(getInvalidRegionText());
    }

    const QRectF clipped = rect.intersected(cropBox);
    if (clipped.width() < MinimumRegionSize || clipped.height() < MinimumRegionSize)
    {
        return PDFOCRPartOutcome::refused(getRegionTooSmallText());
    }

    if (region.name.size() > MaximumRegionNameLength || !PDFOCRValidator::isValidText(region.name))
    {
        return PDFOCRPartOutcome::refused(getInvalidRegionNameText());
    }

    const bool isTypeValid = region.type == PDFOCRRegionType::Recognize || region.type == PDFOCRRegionType::Exclude;
    if (!isTypeValid || region.order < 0 || region.order > MaximumRegionOrder || !PDFOCRRegionEditsHelper::isValidOverride(region.configuration))
    {
        return PDFOCRPartOutcome::refused(getInvalidRegionSettingsText());
    }

    if (clippedRect)
    {
        *clippedRect = clipped;
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRRegionEdits::addRegion(PDFInteger pageIndex, const PDFOCRRegion& region, int* regionId)
{
    if (regionId)
    {
        *regionId = 0;
    }

    const PDFOCRPartOutcome guard = getRegionEditGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    QRectF clipped;
    const PDFOCRPartOutcome check = checkRegion(pageIndex, region, &clipped);
    if (!check.isDone())
    {
        return check;
    }

    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageResult* record = session->getPage(pageIndex);
    if (record && record->regions.size() >= size_t(PDFOCRValidator::MaximumRegionsPerPage))
    {
        return PDFOCRPartOutcome::refused(getTooManyRegionsText());
    }

    PDFOCRRegion added = region;
    added.id = 0;
    added.rect = clipped;

    // "After the last one" is the session's (the highest order + 1); the regions of a loaded
    // project may have any order, so the bound is kept here
    if (added.order == 0 && record)
    {
        for (const PDFOCRRegion& existing : record->regions)
        {
            if (existing.order >= MaximumRegionOrder)
            {
                added.order = MaximumRegionOrder;
                break;
            }
        }
    }

    // The last call: the session emits
    const int id = session->addRegion(pageIndex, std::move(added));
    if (id == 0)
    {
        return PDFOCRPartOutcome::refused(getInvalidRegionText());
    }

    if (regionId)
    {
        *regionId = id;
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRRegionEdits::changeRegion(PDFInteger pageIndex, const PDFOCRRegion& region)
{
    const PDFOCRPartOutcome guard = getRegionEditGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageResult* record = session->getPage(pageIndex);
    const PDFOCRRegion* existing = record ? record->findRegion(region.id) : nullptr;
    if (!existing)
    {
        return PDFOCRPartOutcome::refused(getNoRegionText());
    }

    QRectF clipped;
    const PDFOCRPartOutcome check = checkRegion(pageIndex, region, &clipped);
    if (!check.isDone())
    {
        return check;
    }

    PDFOCRRegion changed = region;
    changed.rect = clipped;
    if (changed.order == 0)
    {
        changed.order = existing->order;
    }

    // Nothing changes: no undo step
    if (changed == *existing)
    {
        return PDFOCRPartOutcome::done();
    }

    // The last call: the session emits
    return session->updateRegion(pageIndex, changed) ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getInvalidRegionText());
}

PDFOCRPartOutcome PDFOCRRegionEdits::removeRegion(PDFInteger pageIndex, int regionId)
{
    const PDFOCRPartOutcome guard = getRegionEditGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageResult* record = session->getPage(pageIndex);
    if (!record || !record->findRegion(regionId))
    {
        return PDFOCRPartOutcome::refused(getNoRegionText());
    }

    // The last call: the session emits
    return session->removeRegion(pageIndex, regionId) ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getNoRegionText());
}

PDFOCRPartOutcome PDFOCRRegionEdits::getRegionsFromBlocksGuard(PDFInteger pageIndex) const
{
    const PDFOCRPartOutcome guard = getRegionEditGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    const PDFOCRPageResult* record = m_state->getSession()->getPage(pageIndex);
    if (!record || !record->hasResult())
    {
        return PDFOCRPartOutcome::refused(getRegionsAfterRecognitionText());
    }

    // The blocks the session would give a region (bounded by the blocks of the page)
    size_t blockCount = 0;
    for (const PDFOCRBlock& block : record->blocks)
    {
        if (block.regionId == -1 && !block.lines.empty())
        {
            ++blockCount;
        }
    }

    if (blockCount == 0)
    {
        return PDFOCRPartOutcome::refused(getNoBlockWithoutRegionText());
    }

    if (record->regions.size() + blockCount > size_t(PDFOCRValidator::MaximumRegionsPerPage))
    {
        return PDFOCRPartOutcome::refused(getTooManyRegionsText());
    }

    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRRegionEdits::createRegionsFromBlocks(PDFInteger pageIndex, int* regionCount)
{
    if (regionCount)
    {
        *regionCount = 0;
    }

    const PDFOCRPartOutcome guard = getRegionsFromBlocksGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    // The last call: the session emits
    const int count = m_state->getSession()->createRegionsFromBlocks(pageIndex);
    if (count <= 0)
    {
        return PDFOCRPartOutcome::refused(getNoBlockWithoutRegionText());
    }

    if (regionCount)
    {
        *regionCount = count;
    }
    return PDFOCRPartOutcome::done();
}

QStringList PDFOCRRegionEdits::getRegionConflicts(PDFInteger pageIndex) const
{
    const PDFOCRPageResult* record = m_state ? m_state->getSession()->getPage(pageIndex) : nullptr;
    if (!record || record->regions.size() < 2)
    {
        return QStringList();
    }

    // The rule of the planner itself: the plan of this one page (not analyzed: the planner looks
    // at its regions first), from which only the conflicts are read
    PDFOCRRunPageInput page;
    page.pageIndex = pageIndex;
    page.regions = record->regions;

    PDFOCRRunPlanInput input;
    input.pages.push_back(std::move(page));

    QStringList conflicts;
    for (const auto& [conflictPage, text] : PDFOCRRunPlanner::plan(input).regionConflicts)
    {
        Q_UNUSED(conflictPage);
        conflicts << text;
    }
    return conflicts;
}

std::vector<PDFOCRRegionOverlap> PDFOCRRegionEdits::getRegionOverlaps(PDFInteger pageIndex) const
{
    const PDFOCRPageResult* record = m_state ? m_state->getSession()->getPage(pageIndex) : nullptr;
    return record ? findRegionOverlaps(record->regions) : std::vector<PDFOCRRegionOverlap>();
}

std::vector<PDFOCRRegionOverlap> PDFOCRRegionEdits::findRegionOverlaps(const std::vector<PDFOCRRegion>& regions)
{
    std::vector<PDFOCRRegionOverlap> overlaps;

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
        return overlaps;
    }

    // The sweep of the planner (PDFOCRRunPlanner, RG07): the regions by their left edge, each
    // compared with the regions that still reach it
    std::stable_sort(inclusive.begin(), inclusive.end(), &PDFOCRRegionEditsHelper::isLeftOf);

    std::vector<const PDFOCRRegion*> active;
    for (const PDFOCRRegion* region : inclusive)
    {
        const QRectF rect = region->rect.normalized();
        std::erase_if(active, [&rect](const PDFOCRRegion* other) { return other->rect.normalized().right() <= rect.left(); });

        for (const PDFOCRRegion* other : active)
        {
            const QRectF otherRect = other->rect.normalized();
            if (otherRect.intersects(rect) && !(other->configuration == region->configuration))
            {
                overlaps.push_back(PDFOCRRegionOverlap{ other->id, region->id, otherRect.intersected(rect) });
                if (overlaps.size() >= size_t(MaximumOverlaps))
                {
                    return overlaps;
                }
            }
        }

        active.push_back(region);
    }

    return overlaps;
}

// -------------------------------------------------------------------------
// The page exception
// -------------------------------------------------------------------------

PDFOCRPageEditRefusal PDFOCRRegionEdits::getPageSettingsRefusal(PDFInteger pageIndex) const
{
    if (!m_state || !m_state->getEnvironment())
    {
        return PDFOCRPageEditRefusal::NoRevision;
    }

    if (pageIndex < 0 || pageIndex >= m_state->getPageCount())
    {
        return PDFOCRPageEditRefusal::NoPage;
    }

    switch (m_state->getActivity())
    {
        case PDFOCRActivity::Applying:
            return PDFOCRPageEditRefusal::Applying;

        case PDFOCRActivity::Stopping:
            return PDFOCRPageEditRefusal::Stopping;

        case PDFOCRActivity::None:
        case PDFOCRActivity::Preparing:
        case PDFOCRActivity::Recognizing:
            break;
    }

    return m_state->isPageInWork(pageIndex) ? PDFOCRPageEditRefusal::InWork : PDFOCRPageEditRefusal::None;
}

PDFOCRPartOutcome PDFOCRRegionEdits::getPageSettingsGuard(PDFInteger pageIndex) const
{
    const PDFOCRPageEditRefusal refusal = getPageSettingsRefusal(pageIndex);
    return refusal == PDFOCRPageEditRefusal::None ? PDFOCRPartOutcome::done() : PDFOCRPartOutcome::refused(getRefusalText(refusal, pageIndex));
}

bool PDFOCRRegionEdits::isPageExceptionOn(PDFInteger pageIndex) const
{
    if (!m_state)
    {
        return false;
    }

    const PDFOCRSession* session = m_state->getSession();
    const std::optional<PDFOCRPageOverride> pageOverride = session->getPageOverride(pageIndex);
    if (pageOverride && PDFOCRRegionEditsHelper::hasOwnValue(*pageOverride))
    {
        return true;
    }

    const PDFOCRPageResult* record = session->getPage(pageIndex);
    return record && record->blankDetectionOverridden;
}

PDFOCRPartOutcome PDFOCRRegionEdits::setPageExceptionOn(PDFInteger pageIndex, bool on)
{
    if (!on)
    {
        return clearPageSettings(pageIndex);
    }

    const PDFOCRPartOutcome guard = getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    // The common values of now become the page's own (an own list of languages is never empty)
    const PDFOCRConfiguration& configuration = m_state->getSession()->getConfiguration();
    PDFOCRPageSettings settings = getPageSettings(pageIndex);
    if (!settings.languages && !configuration.languages.isEmpty())
    {
        settings.languages = configuration.languages;
    }
    if (!settings.layout)
    {
        settings.layout = configuration.layout;
    }
    if (!settings.rotation)
    {
        settings.rotation = configuration.preprocessing.rotation;
    }
    return setPageSettings(pageIndex, settings);
}

PDFOCRPageSettings PDFOCRRegionEdits::getPageSettings(PDFInteger pageIndex) const
{
    PDFOCRPageSettings settings;
    if (!m_state)
    {
        return settings;
    }

    const PDFOCRSession* session = m_state->getSession();
    if (const std::optional<PDFOCRPageOverride> pageOverride = session->getPageOverride(pageIndex))
    {
        settings.languages = pageOverride->languages;
        settings.layout = pageOverride->layout;
        settings.rotation = pageOverride->rotation;
    }

    const PDFOCRPageResult* record = session->getPage(pageIndex);
    settings.recognizeIfBlank = record && record->blankDetectionOverridden;
    return settings;
}

PDFOCRPartOutcome PDFOCRRegionEdits::checkPageSettings(const PDFOCRPageSettings& settings)
{
    if (settings.languages)
    {
        const QStringList& languages = *settings.languages;
        if (languages.isEmpty() || languages.size() > PDFOCRConfiguration::MaximumLanguageCount ||
            !std::all_of(languages.cbegin(), languages.cend(), &PDFOCRConfiguration::isValidLanguageIdentifier))
        {
            return PDFOCRPartOutcome::refused(getInvalidPageSettingsText());
        }
    }

    if (settings.layout && !PDFOCRRegionEditsHelper::isLayout(int(*settings.layout)))
    {
        return PDFOCRPartOutcome::refused(getInvalidPageSettingsText());
    }

    if (settings.rotation && !PDFOCRRegionEditsHelper::isRotation(*settings.rotation))
    {
        return PDFOCRPartOutcome::refused(getInvalidPageSettingsText());
    }

    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRRegionEdits::checkPageOverride(const PDFOCRPageOverride& pageOverride, const QRectF& cropBox)
{
    PDFOCRPageSettings settings;
    settings.languages = pageOverride.languages;
    settings.layout = pageOverride.layout;
    settings.rotation = pageOverride.rotation;
    const PDFOCRPartOutcome check = checkPageSettings(settings);
    if (!check.isDone())
    {
        return check;
    }

    if (pageOverride.dpi)
    {
        const double dpi = *pageOverride.dpi;
        if (!std::isfinite(dpi) || dpi < PDFOCRConfiguration::MinimumDpi || dpi > PDFOCRConfiguration::MaximumDpi)
        {
            return PDFOCRPartOutcome::refused(getInvalidPageSettingsText());
        }
    }

    return pageOverride.perspective ? validatePerspectiveOfPage(*pageOverride.perspective, cropBox) : PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRRegionEdits::setPageSettings(PDFInteger pageIndex, const PDFOCRPageSettings& settings)
{
    const PDFOCRPartOutcome guard = getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    const PDFOCRPartOutcome check = checkPageSettings(settings);
    if (!check.isDone())
    {
        return check;
    }

    // What the dialog shows is replaced; the rest of the override stays (the perspective, the
    // values of an old project)
    QPointer<PDFOCRDocumentState> state(m_state);
    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageOverride oldOverride = session->getPageOverride(pageIndex).value_or(PDFOCRPageOverride());
    PDFOCRPageOverride newOverride = oldOverride;
    newOverride.languages = settings.languages;
    newOverride.layout = settings.layout;
    newOverride.rotation = settings.rotation;

    // The blank switch lives in the record of the page; a record is made only to switch it on
    const PDFOCRPageResult* record = session->getPage(pageIndex);
    const bool wasBlankOverridden = record && record->blankDetectionOverridden;
    if (wasBlankOverridden != settings.recognizeIfBlank)
    {
        session->setBlankDetectionOverridden(pageIndex, settings.recognizeIfBlank);
        if (!state)
        {
            return PDFOCRPartOutcome::done();
        }
    }

    // The last call: the session emits
    if (!(newOverride == oldOverride))
    {
        session->setPageOverride(pageIndex, std::move(newOverride));
    }
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRRegionEdits::clearPageSettings(PDFInteger pageIndex)
{
    const PDFOCRPartOutcome guard = getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    // Every own value but the perspective goes (also those of an old project the dialog does not have)
    QPointer<PDFOCRDocumentState> state(m_state);
    PDFOCRSession* session = m_state->getSession();
    const PDFOCRPageOverride oldOverride = session->getPageOverride(pageIndex).value_or(PDFOCRPageOverride());
    PDFOCRPageOverride newOverride;
    newOverride.perspective = oldOverride.perspective;

    const PDFOCRPageResult* record = session->getPage(pageIndex);
    if (record && record->blankDetectionOverridden)
    {
        session->setBlankDetectionOverridden(pageIndex, false);
        if (!state)
        {
            return PDFOCRPartOutcome::done();
        }
    }

    // The last call: the session emits
    if (!(newOverride == oldOverride))
    {
        session->setPageOverride(pageIndex, std::move(newOverride));
    }
    return PDFOCRPartOutcome::done();
}

// -------------------------------------------------------------------------
// The perspective
// -------------------------------------------------------------------------

PDFOCRPartOutcome PDFOCRRegionEdits::validatePerspective(PDFInteger pageIndex, const PDFOCRQuad& corners) const
{
    const QRectF cropBox = getCropBox(pageIndex, nullptr);
    if (!cropBox.isValid())
    {
        return getInvalidCropBoxRefusal(pageIndex);
    }

    return validatePerspectiveOfPage(corners, cropBox);
}

PDFOCRPartOutcome PDFOCRRegionEdits::validatePerspectiveOfPage(const PDFOCRQuad& corners, const QRectF& cropBox)
{
    // The rule of the preparer, which corrects the image (finite, convex, no sharp angle, a fifth of the page)
    const QString error = PDFOCRPagePreparer::validatePerspective(corners, cropBox);
    if (!error.isEmpty())
    {
        return PDFOCRPartOutcome::refused(error);
    }

    // The corners lie on the page
    const QRectF bounds = cropBox.adjusted(-PerspectiveTolerance, -PerspectiveTolerance, PerspectiveTolerance, PerspectiveTolerance);
    for (const QPointF& point : corners.points)
    {
        if (!bounds.contains(point))
        {
            return PDFOCRPartOutcome::refused(getPerspectiveOutsideText());
        }
    }

    // J-3: the corrected image of the preparer has the longer of each two opposite edges of the corners as its sides
    // (PDFOCRPagePreparer::preprocess); in the units of the page against the crop box, so the ratio is the one of the
    // pixels of the raster at any resolution - at most MaximumPerspectiveScale times the raster
    const auto edge = [&corners](size_t from, size_t to) { return QLineF(corners.points[from], corners.points[to]).length(); };
    const qreal corrected = qMax(edge(0, 1), edge(2, 3)) * qMax(edge(1, 2), edge(3, 0));
    const qreal page = qAbs(cropBox.width() * cropBox.height());
    if (page > 0.0 && corrected > MaximumPerspectiveScale * page)
    {
        return PDFOCRPartOutcome::refused(getPerspectiveTooLargeText());
    }

    return PDFOCRPartOutcome::done();
}

QString PDFOCRRegionEdits::getPerspectiveTooLargeText()
{
    return tr("The corrected page would have more than twice the pixels of the page: move the corners closer to the edges of the document.");
}

std::optional<PDFOCRQuad> PDFOCRRegionEdits::getPerspective(PDFInteger pageIndex) const
{
    const std::optional<PDFOCRPageOverride> pageOverride = m_state ? m_state->getSession()->getPageOverride(pageIndex) : std::nullopt;
    return pageOverride ? pageOverride->perspective : std::nullopt;
}

PDFOCRPartOutcome PDFOCRRegionEdits::setPerspective(PDFInteger pageIndex, const PDFOCRQuad& corners)
{
    const PDFOCRPartOutcome guard = getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    const PDFOCRPartOutcome check = validatePerspective(pageIndex, corners);
    if (!check.isDone())
    {
        return check;
    }

    PDFOCRSession* session = m_state->getSession();
    PDFOCRPageOverride pageOverride = session->getPageOverride(pageIndex).value_or(PDFOCRPageOverride());
    if (pageOverride.perspective && *pageOverride.perspective == corners)
    {
        return PDFOCRPartOutcome::done();
    }

    // The last call: the session emits
    pageOverride.perspective = corners;
    session->setPageOverride(pageIndex, std::move(pageOverride));
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRRegionEdits::clearPerspective(PDFInteger pageIndex)
{
    const PDFOCRPartOutcome guard = getPageSettingsGuard(pageIndex);
    if (!guard.isDone())
    {
        return guard;
    }

    PDFOCRSession* session = m_state->getSession();
    std::optional<PDFOCRPageOverride> pageOverride = session->getPageOverride(pageIndex);
    if (!pageOverride || !pageOverride->perspective)
    {
        return PDFOCRPartOutcome::done();
    }

    // The last call: the session emits
    pageOverride->perspective.reset();
    session->setPageOverride(pageIndex, std::move(*pageOverride));
    return PDFOCRPartOutcome::done();
}

PDFOCRPerspectiveCopy PDFOCRRegionEdits::copyPerspectiveToCheckedPages(PDFInteger sourcePageIndex)
{
    PDFOCRPerspectiveCopy copy;
    copy.outcome = PDFOCRPartOutcome::done();

    // The source: a page of the document with valid corners; nothing while every page is refused
    int sourceRotation = 0;
    const QRectF sourceBox = getCropBox(sourcePageIndex, &sourceRotation);
    const std::optional<PDFOCRQuad> corners = getPerspective(sourcePageIndex);
    if (sourceBox.isValid() && !corners)
    {
        copy.outcome = PDFOCRPartOutcome::refused(getNoPerspectiveText());
        return copy;
    }

    const PDFOCRPartOutcome check = corners ? validatePerspective(sourcePageIndex, *corners) : validatePerspective(sourcePageIndex, PDFOCRQuad());
    if (!check.isDone())
    {
        copy.outcome = check;
        return copy;
    }

    const PDFOCRActivity activity = m_state->getActivity();
    if (activity == PDFOCRActivity::Applying || activity == PDFOCRActivity::Stopping)
    {
        const PDFOCRPageEditRefusal refusal = activity == PDFOCRActivity::Applying ? PDFOCRPageEditRefusal::Applying : PDFOCRPageEditRefusal::Stopping;
        copy.outcome = PDFOCRPartOutcome::refused(getRefusalText(refusal, sourcePageIndex));
        return copy;
    }

    // The checked pages of the same box and rotation, decided before anything is written (a slot
    // of a write may change the checked pages); bounded by the checked pages
    std::vector<PDFInteger> targets;
    for (const PDFInteger pageIndex : m_state->getCheckedPages())
    {
        if (pageIndex == sourcePageIndex)
        {
            continue;
        }

        int rotation = 0;
        const QRectF box = getCropBox(pageIndex, &rotation);
        if (!box.isValid() || rotation != sourceRotation || !PDFOCRRegionEditsHelper::isSameBox(box, sourceBox))
        {
            ++copy.differentPages;
        }
        else if (m_state->isPageInWork(pageIndex))
        {
            ++copy.refusedPages;
        }
        else
        {
            targets.push_back(pageIndex);
        }
    }

    // The writes last: each one emits (the state is not deleted by a slot, by its own rule; the
    // guard keeps the loop from a state that went all the same)
    copy.changedPages = int(targets.size());
    QPointer<PDFOCRDocumentState> state(m_state);
    for (const PDFInteger pageIndex : targets)
    {
        if (!state)
        {
            break;
        }

        PDFOCRSession* session = state->getSession();
        PDFOCRPageOverride pageOverride = session->getPageOverride(pageIndex).value_or(PDFOCRPageOverride());
        if (pageOverride.perspective && *pageOverride.perspective == *corners)
        {
            continue;
        }

        pageOverride.perspective = *corners;
        session->setPageOverride(pageIndex, std::move(pageOverride));
    }

    return copy;
}

PDFOCRPartOutcome PDFOCRRegionEdits::copyPerspective(PDFInteger sourcePageIndex, int* changedPages)
{
    const PDFOCRPerspectiveCopy copy = copyPerspectiveToCheckedPages(sourcePageIndex);
    if (changedPages)
    {
        *changedPages = copy.changedPages;
    }
    return copy.outcome;
}

// -------------------------------------------------------------------------
// The texts of the refusals
// -------------------------------------------------------------------------

QString PDFOCRRegionEdits::getInvalidRegionText()
{
    return tr("The rectangle of the region is not valid.");
}

QString PDFOCRRegionEdits::getRegionTooSmallText()
{
    return tr("The region is too small or lies outside of the page.");
}

QString PDFOCRRegionEdits::getTooManyRegionsText()
{
    return tr("A page can have at most %1 regions.").arg(PDFOCRValidator::MaximumRegionsPerPage);
}

QString PDFOCRRegionEdits::getInvalidRegionNameText()
{
    return tr("The name of the region is longer than %1 characters or contains characters that cannot be used.").arg(MaximumRegionNameLength);
}

QString PDFOCRRegionEdits::getInvalidRegionSettingsText()
{
    return tr("The settings of the region are not valid.");
}

QString PDFOCRRegionEdits::getNoRegionText()
{
    return tr("The region is not on the page any more.");
}

QString PDFOCRRegionEdits::getNoBlockWithoutRegionText()
{
    return tr("Every block of the page already has its region.");
}

QString PDFOCRRegionEdits::getRegionsAfterRecognitionText()
{
    return tr("Available after the recognition");
}

QString PDFOCRRegionEdits::getInvalidPageSettingsText()
{
    return tr("The settings of the page are not valid.");
}

QString PDFOCRRegionEdits::getPerspectiveOutsideText()
{
    return tr("The corners of the perspective correction must lie on the page.");
}

QString PDFOCRRegionEdits::getNoPerspectiveText()
{
    return tr("The page has no corners of the perspective correction.");
}

}   // namespace pdf
