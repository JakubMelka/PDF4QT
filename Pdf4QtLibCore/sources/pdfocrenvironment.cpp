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

#include "pdfocrenvironment.h"
#include "pdfcatalog.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdffont.h"
#include "pdfocrjobcontroller.h"

namespace pdf
{

PDFOCRRevisionEnvironment::PDFOCRRevisionEnvironment() = default;

PDFOCRRevisionEnvironment::~PDFOCRRevisionEnvironment()
{
    // The caches before the document they read (a guard of a work never outlives the environment)
    m_fontCache.reset();
    m_iccProfileCache.reset();
    m_optionalContentActivity.reset();
}

std::shared_ptr<const PDFOCRRevisionEnvironment> PDFOCRRevisionEnvironment::create(const PDFOCRRevisionSettings& settings)
{
    if (!settings.document)
    {
        return nullptr;
    }

    std::shared_ptr<PDFOCRRevisionEnvironment> environment(new PDFOCRRevisionEnvironment());
    environment->m_document = settings.document;
    environment->m_cms = settings.cms ? settings.cms : PDFCMSPointer(new PDFCMSGeneric());
    environment->m_meshQualitySettings = settings.meshQualitySettings;
    environment->m_rendererEngine = settings.rendererEngine;

    // The layers as the view of the tab shows them now: a frozen copy (IMAGE-03)
    environment->m_optionalContentActivity = std::make_unique<PDFOptionalContentActivity>(settings.document.data(), OCUsage::View, nullptr);
    const std::map<PDFObjectReference, OCState> ownStates = environment->m_optionalContentActivity->getStates();
    for (const auto& item : settings.optionalContentStates)
    {
        // Only the groups of this revision; the radio button groups are not applied again (the
        // states of the tab already obey them)
        if (ownStates.count(item.first))
        {
            environment->m_optionalContentActivity->setState(item.first, item.second, false);
        }
    }

    environment->m_fontCache = std::make_unique<PDFFontCache>(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    environment->m_iccProfileCache = std::make_unique<PDFICCProfileCache>();

    const PDFModifiedDocument modifiedDocument(settings.document, environment->m_optionalContentActivity.get());
    environment->m_fontCache->setDocument(modifiedDocument);
    environment->m_iccProfileCache->setDocument(settings.document.data());

    return environment;
}

PDFInteger PDFOCRRevisionEnvironment::getPageCount() const
{
    return PDFInteger(m_document->getCatalog()->getPageCount());
}

PDFOCRPagePreparer PDFOCRRevisionEnvironment::createPreparer() const
{
    return PDFOCRPagePreparer(m_document.data(), m_fontCache.get(), m_iccProfileCache.get(), m_cms.data(), m_optionalContentActivity.get(), m_meshQualitySettings, m_rendererEngine);
}

void PDFOCRRevisionEnvironment::applyTo(PDFOCRJobController* controller) const
{
    if (controller)
    {
        controller->setEnvironment(m_document.data(), m_fontCache.get(), m_iccProfileCache.get(), m_cms.data(), m_optionalContentActivity.get(), &m_meshQualitySettings, m_rendererEngine);
    }
}

// -------------------------------------------------------------------------
// PDFOCRFontCacheGuard
// -------------------------------------------------------------------------

PDFOCRFontCacheGuard::PDFOCRFontCacheGuard(const PDFOCRRevisionEnvironment* environment) :
    m_fontCache(environment ? environment->m_fontCache.get() : nullptr)
{
    if (m_fontCache)
    {
        // The guard is its own source: two guards never cancel each other
        m_fontCache->setCacheShrinkEnabled(this, false);
    }
}

PDFOCRFontCacheGuard::~PDFOCRFontCacheGuard()
{
    if (m_fontCache)
    {
        m_fontCache->setCacheShrinkEnabled(this, true);
    }
}

}   // namespace pdf
