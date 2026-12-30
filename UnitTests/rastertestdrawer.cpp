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

#include "rastertestdrawer.h"

#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfrasterscenerecorder.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdfrenderer.h"
#include "pdftilerenderer.h"

#include <stdexcept>
#include <utility>

namespace pdftest
{

RasterTestTileDrawer::Page RasterTestTileDrawer::createPage(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const
{
    // The caches take a document, which they do not change
    pdf::PDFOptionalContentActivity activity(&document, pdf::OCUsage::View, nullptr);
    const pdf::PDFModifiedDocument modifiedDocument(const_cast<pdf::PDFDocument*>(&document), &activity);
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);

    const pdf::PDFPage* page = document.getCatalog()->getPage(size_t(pageIndex));
    pdf::PDFRasterDrawListSettings settings;
    settings.size = options.size;
    settings.toDevice = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), QSizeF(options.size)));

    // The color management reads the profiles of the system, which takes long. It depends on the document only by its output intents.
    static const pdf::PDFCMSPointer cms = createColorManagement(pdf::PDFDocument(), RasterTestDrawOptions::ColorManagement::LittleCms);
    const bool isShared = options.colorManagement == RasterTestDrawOptions::ColorManagement::LittleCms && document.getCatalog()->getOutputIntents().empty();
    settings.cms = isShared ? cms : createColorManagement(document, options.colorManagement);
    settings.shortcuts = m_shortcuts;
    if (m_kind == RasterTestImage::Kind::PageGroup)
    {
        // A picture on the paper is what a device with the process components shows: the spot inks are painted by their alternate colors
        settings.inks.assign(options.spotInks.cbegin(), options.spotInks.cend());
    }
    settings.pageIntent = m_pageIntent;
    settings.filter = m_filter;

    static const char* const DEVICE_NAMES[] = { "DeviceGray", "DeviceRGB", "DeviceCMYK" };
    settings.pageColorSpace = pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document, &iccProfileCache, DEVICE_NAMES[int(options.pageSpace.model)]);

    const pdf::PDFRasterContentFactory sourceFactory;
    settings.sourceFactory = &sourceFactory;
    if (m_settingsFunction)
    {
        m_settingsFunction(settings);
    }

    Page result;
    result.scene = pdf::PDFRasterSceneRecorder::record(page, &document, &fontCache, &iccProfileCache, settings.cms.data(), &activity, options.control, &result.errors);
    if (result.scene)
    {
        result.drawList = std::make_unique<pdf::PDFRasterDrawList>(*result.scene, settings);
        result.errors.append(result.drawList->getErrors());
    }
    return result;
}

QStringList RasterTestTileDrawer::getMissingFeatures(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const
{
    const Page page = createPage(document, pageIndex, options);
    if (!page.drawList)
    {
        throw std::logic_error("the recording of a page was canceled");
    }

    using DrawList = pdf::PDFRasterDrawList;
    static const std::pair<DrawList::Feature, const char*> FEATURES[] = { { DrawList::FeatureImage, "images" }, { DrawList::FeatureShading, "shadings" }, { DrawList::FeatureTiling, "tiling patterns" },
                                                                         { DrawList::FeatureSoftMask, "soft masks" } };
    QStringList features;
    for (const auto& [feature, name] : FEATURES)
    {
        if (page.drawList->getMissingFeatures().testFlag(feature))
        {
            features << QString::fromLatin1(name);
        }
    }
    return features;
}

RasterTestImage RasterTestTileDrawer::draw(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, const RasterTestDrawOptions& options) const
{
    RasterTestImage result;
    result.kind = m_kind;

    const Page page = createPage(document, pageIndex, options);
    for (const pdf::PDFRenderError& error : page.errors)
    {
        result.errors << error.message;
    }
    if (!page.drawList || !page.drawList->isValid())
    {
        result.errors << "The page cannot be drawn.";
        return result;
    }

    const QRect rect(QPoint(0, 0), options.size);
    if (m_kind == RasterTestImage::Kind::PageGroup)
    {
        pdf::PDFRasterFloatSink sink(*page.drawList);
        if (!pdf::PDFTileRenderer(*page.drawList, sink).draw(rect, options.control))
        {
            result.errors << "The drawing was canceled.";
            return result;
        }
        const int componentCount = page.drawList->getSpaceComponentCount(0);
        result.channels = RasterTestImage::getProcessChannels(componentCount == 1 ? RasterColorSpace::Model::Gray : componentCount == 3 ? RasterColorSpace::Model::RGB : RasterColorSpace::Model::CMYK);
        for (const QByteArray& ink : page.drawList->getInks())
        {
            result.channels << ink;
        }
        result.channels << "Alpha";
        result.values = sink.getValues();
    }
    else
    {
        pdf::PDFRasterImageSink sink(*page.drawList, pdf::PDFRasterImageSink::Depth::Bits16, pdf::PDFRGB{ 1.0f, 1.0f, 1.0f });
        if (!pdf::PDFTileRenderer(*page.drawList, sink).draw(rect, options.control))
        {
            result.errors << "The drawing was canceled.";
            return result;
        }
        result.channels = RasterTestImage::getProcessChannels(RasterColorSpace::Model::RGB);
        result.values.reserve(size_t(rect.width()) * size_t(rect.height()) * 3);
        for (int y = 0; y < rect.height(); ++y)
        {
            const QRgba64* row = reinterpret_cast<const QRgba64*>(sink.getImage().constScanLine(y));
            for (int x = 0; x < rect.width(); ++x)
            {
                result.values.insert(result.values.end(), { float(row[x].red()) / 65535.0f, float(row[x].green()) / 65535.0f, float(row[x].blue()) / 65535.0f });
            }
        }
    }
    result.width = rect.width();
    result.height = rect.height();
    return result;
}

}   // namespace pdftest
