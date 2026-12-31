// pdfocrcompressionpreview.cpp | Pdf4QtLibCore/sources/pdfocrcompressionpreview.cpp | rev 1.8.0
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

#include "pdfocrcompressionpreview.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrsession.h"
#include "pdfocrtask.h"
#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfimage.h"
#include "pdfimagecompressor.h"
#include "pdfimageoptimizer.h"
#include "pdfimagescaling.h"

#include <QLatin1String>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>

#include "pdfdbgheap.h"

namespace pdf
{

/// The control of one work: canceled when its runner cancels it (the end of the owner) or when a
/// newer request superseded it (the flag set in the GUI thread)
class PDFOCRCompressionPreviewControl : public PDFOperationControl
{
public:
    explicit PDFOCRCompressionPreviewControl(const PDFOperationControl* runnerControl, const std::atomic<bool>* superseded) :
        m_runnerControl(runnerControl),
        m_superseded(superseded)
    {

    }

    virtual bool isOperationCanceled() const override
    {
        return m_superseded->load(std::memory_order_acquire) || PDFOperationControl::isOperationCanceled(m_runnerControl);
    }

private:
    const PDFOperationControl* m_runnerControl;
    const std::atomic<bool>* m_superseded;
};

/// What the work of the preview of one image needs: plain values taken in the GUI thread (the
/// environment keeps the document of the revision alive; no pointer into the state)
struct PDFOCRCompressionPreviewInput
{
    PDFOCRRevisionEnvironmentPointer environment;
    quint64 revision = 0;
    quint64 request = 0;
    PDFInteger pageIndex = -1;
    int imageIndex = 0;
    PDFOCRCompressionSettings settings;
    std::set<PDFInteger> pagesToWrite;
    qint64 memoryBudget = 0;
    std::shared_ptr<std::atomic<bool>> superseded;
};

/// What the work of the estimate needs
struct PDFOCRCompressionEstimateInput
{
    PDFOCRRevisionEnvironmentPointer environment;
    quint64 revision = 0;
    PDFOCRCompressionSettings settings;
    std::vector<PDFInteger> pagesToWrite;   ///< Ascending
    qint64 memoryBudget = 0;
    std::shared_ptr<std::atomic<bool>> superseded;
};

/// The works of the preview and of the estimate (any thread: they read only their input)
class PDFOCRCompressionPreviewHelper
{
public:
    PDFOCRCompressionPreviewHelper() = delete;

    /// The most images of a page the preview lists (PDFOCRCompressionPreview::MaximumPageImages)
    static constexpr int MaximumPageImages = PDFOCRCompressionPreview::MaximumPageImages;

    /// The most characters of a name of a filter the preview does not know
    static constexpr int MaximumUnknownFilterLength = 32;

    static PDFOCRCompressionImagePreview computeImage(const PDFOCRCompressionPreviewInput& input, const PDFOperationControl* control);
    static PDFOCRCompressionEstimate computeEstimate(const PDFOCRCompressionEstimateInput& input, const PDFOperationControl* control);

    /// The image XObjects the page draws, in the order of their first drawing, each once (the
    /// walk of the compression: inline images and the content hidden for an export are not
    /// images a write compresses); at most MaximumPageImages. Nothing is decoded.
    static std::vector<PDFObjectReference> getPageImages(const PDFImageCompressor::Environment& environment, PDFInteger pageIndex, const PDFOperationControl* control);

    /// The size the dictionary of the image declares (an empty size when it declares none)
    static QSize getDeclaredSize(const PDFDocument* document, PDFObjectReference reference);

    /// The bytes of the stream of the image in the document (0 for another object)
    static qint64 getStreamBytes(const PDFDocument* document, PDFObjectReference reference);

    /// The name of the encoding of the last filter of an image ("JPEG", "JBIG2", ...)
    static QString getEncodingName(const QString& filter);

    /// Decodes the image \p reference the page draws (only that one is decoded); a null image with
    /// \p error when it cannot be decoded
    static QImage decodeImage(const PDFImageCompressor::Environment& environment, PDFInteger pageIndex, PDFObjectReference reference, const PDFOperationControl* control, QString* error);

    /// The settings a compression of \p pages takes, so that it decides as the write of
    /// \p pagesToWrite: an image the write leaves as it is because a page that is not written
    /// draws it (PDFOCRCompressionSettings::compressSharedImages off) is excluded, every other one
    /// is compressed although a page outside of \p pages draws it. \p sharedImages (may be
    /// nullptr) gets the images excluded so. Linear in the uses of the images.
    static PDFOCRCompressionSettings getSettingsOfWrite(const PDFOCRCompressionSettings& settings,
                                                        const std::map<PDFObjectReference, std::vector<PDFInteger>>& usage,
                                                        const std::set<PDFInteger>& pages,
                                                        const std::set<PDFInteger>& pagesToWrite,
                                                        std::set<PDFObjectReference>* sharedImages);

    /// At most PDFOCRCompressionPreview::EstimateSamplePages pages spread evenly over \p pages
    static std::vector<PDFInteger> getSamplePages(const std::vector<PDFInteger>& pages);

    /// The image was compressed by a mode, which may change its pixels
    static bool isLossyResult(const PDFOCRCompressionSettings& settings, const PDFOCRCompressionImageResult& image);

    /// The whole factor reducing \p size to at most PDFOCRCompressionPreview::MaximumPreviewPixels pixels
    static int getReduction(QSize size);

    /// The image reduced by the whole factor \p reduction
    static QImage reduce(const QImage& image, int reduction);

    /// A text scan or a black and white image (the classes of PDFOCRImageCompressor)
    static bool isTextScanImage(const QImage& image);
};

std::vector<PDFObjectReference> PDFOCRCompressionPreviewHelper::getPageImages(const PDFImageCompressor::Environment& environment, PDFInteger pageIndex, const PDFOperationControl* control)
{
    std::vector<PDFObjectReference> images;
    std::set<PDFObjectReference> seen;

    // Bounded by the drawings of the content of the page (the content processor) and by MaximumPageImages
    environment.processPagePlacements(pageIndex, [&images, &seen](PDFObjectReference reference, QPointF inches)
    {
        Q_UNUSED(inches);
        if (reference.isValid() && images.size() < size_t(MaximumPageImages) && seen.insert(reference).second)
        {
            images.push_back(reference);
        }
    }, control);
    return images;
}

QSize PDFOCRCompressionPreviewHelper::getDeclaredSize(const PDFDocument* document, PDFObjectReference reference)
{
    const PDFObject& object = document->getObjectByReference(reference);
    const PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : nullptr;
    if (!dictionary)
    {
        return QSize();
    }

    // A size outside of int is a hostile value: it is the largest one (refused by the bound)
    PDFDocumentDataLoaderDecorator loader(document);
    const PDFInteger width = loader.readIntegerFromDictionary(dictionary, "Width", 0);
    const PDFInteger height = loader.readIntegerFromDictionary(dictionary, "Height", 0);
    const auto clamp = [](PDFInteger value) { return int(qBound<PDFInteger>(0, value, PDFInteger(std::numeric_limits<int>::max()))); };
    return QSize(clamp(width), clamp(height));
}

qint64 PDFOCRCompressionPreviewHelper::getStreamBytes(const PDFDocument* document, PDFObjectReference reference)
{
    const PDFObject& object = document->getObjectByReference(reference);
    const QByteArray* content = object.isStream() ? object.getStream()->getContent() : nullptr;
    return content ? qint64(content->size()) : 0;
}

QString PDFOCRCompressionPreviewHelper::getEncodingName(const QString& filter)
{
    if (filter.isEmpty())
    {
        return PDFOCRCompressionPreview::tr("uncompressed");
    }
    if (filter == QLatin1String("DCTDecode") || filter == QLatin1String("DCT"))
    {
        return QStringLiteral("JPEG");
    }
    if (filter == QLatin1String("JPXDecode"))
    {
        return QStringLiteral("JPEG 2000");
    }
    if (filter == QLatin1String("JBIG2Decode"))
    {
        return QStringLiteral("JBIG2");
    }
    if (filter == QLatin1String("CCITTFaxDecode") || filter == QLatin1String("CCF"))
    {
        return QStringLiteral("CCITT");
    }
    if (filter == QLatin1String("FlateDecode") || filter == QLatin1String("Fl"))
    {
        return QStringLiteral("Flate");
    }
    if (filter == QLatin1String("LZWDecode") || filter == QLatin1String("LZW"))
    {
        return QStringLiteral("LZW");
    }
    if (filter == QLatin1String("RunLengthDecode") || filter == QLatin1String("RL"))
    {
        return QStringLiteral("RunLength");
    }

    // Another name of the file is shown only by its letters and digits (R12b-1: the name is bytes of
    // the document, a label could read markup in it), never longer than a name of a filter
    QString name;
    for (const QChar character : filter)
    {
        if (name.size() >= MaximumUnknownFilterLength)
        {
            break;
        }

        const char16_t code = character.unicode();
        if ((code >= u'A' && code <= u'Z') || (code >= u'a' && code <= u'z') || (code >= u'0' && code <= u'9'))
        {
            name.append(character);
        }
    }
    return name;
}

QImage PDFOCRCompressionPreviewHelper::decodeImage(const PDFImageCompressor::Environment& environment, PDFInteger pageIndex, PDFObjectReference reference, const PDFOperationControl* control, QString* error)
{
    QImage decoded;
    bool isDecoded = false;

    // Only this image is created and decoded: the filter skips the others without decoding them
    environment.processPage(pageIndex, [&](const PDFImage& image, const PDFStream* stream, PDFObjectReference drawn, QPointF dpi)
    {
        Q_UNUSED(stream);
        Q_UNUSED(dpi);
        if (isDecoded || drawn != reference)
        {
            return;
        }

        isDecoded = true;
        try
        {
            PDFRenderErrorReporterDummy reporter;
            decoded = image.getImage(environment.getCMS(), &reporter, control);
        }
        catch (const PDFException& exception)
        {
            *error = exception.getMessage();
        }
    }, control, [reference](PDFObjectReference drawn) { return drawn == reference; });

    if (decoded.isNull() && error->isEmpty())
    {
        *error = PDFOCRCompressionPreview::tr("The image cannot be decoded.");
    }
    return decoded;
}

PDFOCRCompressionSettings PDFOCRCompressionPreviewHelper::getSettingsOfWrite(const PDFOCRCompressionSettings& settings,
                                                                             const std::map<PDFObjectReference, std::vector<PDFInteger>>& usage,
                                                                             const std::set<PDFInteger>& pages,
                                                                             const std::set<PDFInteger>& pagesToWrite,
                                                                             std::set<PDFObjectReference>* sharedImages)
{
    PDFOCRCompressionSettings result = settings;
    if (settings.compressSharedImages)
    {
        return result;
    }

    // The rule of PDFOCRImageCompressor (an image another page has in its resources is left as it
    // is when that page is not written), decided for the pages of the write, not for the sample.
    // Bounded by the uses of the images of the document.
    std::set<PDFObjectReference> excluded(settings.excludedImages.cbegin(), settings.excludedImages.cend());
    for (const auto& [reference, users] : usage)
    {
        const bool isOnPages = std::any_of(users.cbegin(), users.cend(), [&pages](PDFInteger page) { return pages.count(page) > 0; });
        if (!isOnPages)
        {
            continue;
        }

        const bool isShared = std::any_of(users.cbegin(), users.cend(), [&pagesToWrite](PDFInteger page) { return pagesToWrite.count(page) == 0; });
        if (isShared)
        {
            if (sharedImages)
            {
                sharedImages->insert(reference);
            }
            if (excluded.insert(reference).second)
            {
                result.excludedImages.push_back(reference);
            }
        }
    }

    result.compressSharedImages = true;
    return result;
}

std::vector<PDFInteger> PDFOCRCompressionPreviewHelper::getSamplePages(const std::vector<PDFInteger>& pages)
{
    std::vector<PDFInteger> sample;
    const size_t count = std::min(pages.size(), size_t(PDFOCRCompressionPreview::EstimateSamplePages));

    // The middle of each of the equal parts of the pages: distinct indices while count <= pages
    for (size_t i = 0; i < count; ++i)
    {
        sample.push_back(pages[((2 * i + 1) * pages.size()) / (2 * count)]);
    }
    return sample;
}

bool PDFOCRCompressionPreviewHelper::isLossyResult(const PDFOCRCompressionSettings& settings, const PDFOCRCompressionImageResult& image)
{
    if (image.action != PDFOCRCompressionImageResult::Action::Compressed)
    {
        return false;
    }

    // The text scans become black and white; the image optimizer of Custom may change any image
    return settings.mode == PDFOCRCompressionMode::Custom ||
           (settings.mode == PDFOCRCompressionMode::BitonalTextScans && image.imageClass == PDFOCRCompressionImageResult::ImageClass::TextScan);
}

int PDFOCRCompressionPreviewHelper::getReduction(QSize size)
{
    int reduction = 1;
    const auto pixelsOf = [size](int factor) { return qint64(size.width() / factor) * qint64(size.height() / factor); };

    // At most a few steps: the factor grows while the reduced image is above the bound
    while (pixelsOf(reduction) > PDFOCRCompressionPreview::MaximumPreviewPixels)
    {
        ++reduction;
    }
    return reduction;
}

QImage PDFOCRCompressionPreviewHelper::reduce(const QImage& image, int reduction)
{
    if (reduction <= 1 || image.isNull())
    {
        return image;
    }
    return PDFImageScaling::resize(image, QSize(qMax(1, image.width() / reduction), qMax(1, image.height() / reduction)));
}

bool PDFOCRCompressionPreviewHelper::isTextScanImage(const QImage& image)
{
    return PDFImage::canBeConvertedToMonochromatic(image) || PDFOCRImageCompressor::isTextScan(image);
}

PDFOCRCompressionImagePreview PDFOCRCompressionPreviewHelper::computeImage(const PDFOCRCompressionPreviewInput& input, const PDFOperationControl* control)
{
    PDFOCRCompressionImagePreview preview;
    preview.revision = input.revision;
    preview.request = input.request;
    preview.pageIndex = input.pageIndex;
    preview.imageIndex = input.imageIndex;
    preview.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };

    const PDFDocument* document = input.environment->getDocument();
    const PDFImageCompressor::Environment environment(document, PDFCMSPointer(new PDFCMSGeneric()));

    // The images of the page (nothing decoded)
    const std::vector<PDFObjectReference> images = getPageImages(environment, input.pageIndex, control);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return preview;
    }

    preview.imageCount = int(images.size());
    if (images.empty())
    {
        preview.outcome = PDFOCRPartOutcome::refused(PDFOCRCompressionPreview::tr("Page %1 has no image that could be compressed.").arg(input.pageIndex + 1));
        return preview;
    }
    if (input.imageIndex < 0 || input.imageIndex >= preview.imageCount)
    {
        preview.outcome = PDFOCRPartOutcome::refused(PDFOCRCompressionPreview::tr("Page %1 has no image %2.").arg(input.pageIndex + 1).arg(input.imageIndex + 1));
        return preview;
    }

    // The facts of the image, read from its dictionary
    const PDFObjectReference selected = images[size_t(input.imageIndex)];
    const PDFObject& selectedObject = document->getObjectByReference(selected);
    preview.image = selected;
    preview.pixelSize = getDeclaredSize(document, selected);
    preview.originalBytes = getStreamBytes(document, selected);
    preview.originalEncoding = getEncodingName(PDFImageOptimizer::readFilterName(document, selectedObject.isStream() ? selectedObject.getStream()->getDictionary() : nullptr));
    preview.isExcluded = input.settings.isExcluded(selected);

    // C-1, R12a-7: the images of the page a lossy write keeps as they are (nothing decoded)
    const bool isLossy = input.settings.isLossy();
    std::set<PDFObjectReference> kept;
    if (isLossy)
    {
        kept = PDFOCRImageCompressor::getImagesKeptByLossyModes(document, { input.pageIndex }, control);
        preview.keptImages = int(kept.size());
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return preview;
        }
    }

    // THE BOUND OF THE PREVIEW, before anything is decoded. The shown image above it is not previewed,
    // and a lossy write keeps it as it is. Another image of the page above it: a lossy compression of
    // the page skips it by its dictionary without decoding it (PDFOCRImageCompressor), a compression
    // that is not lossy would decode it - such a page is not previewed then.
    for (size_t i = 0; i < images.size(); ++i)
    {
        const bool isSelected = i == size_t(input.imageIndex);
        const QSize size = isSelected ? preview.pixelSize : getDeclaredSize(document, images[i]);
        if (qint64(size.width()) * qint64(size.height()) <= PDFOCRCompressionPreview::MaximumPreviewPixels || (!isSelected && isLossy))
        {
            continue;
        }

        QString text;
        if (isSelected)
        {
            preview.isKept = isLossy;
            text = isLossy ? PDFOCRCompressionPreview::tr("The image has %1 × %2 pixels: an image of more than 80 megapixels is not previewed, so a lossy compression keeps it as it is.").arg(size.width()).arg(size.height())
                           : PDFOCRCompressionPreview::tr("The image has %1 × %2 pixels: an image of more than 80 megapixels is not previewed.").arg(size.width()).arg(size.height());
        }
        else
        {
            text = PDFOCRCompressionPreview::tr("Image %1 of the page has %2 × %3 pixels: a page with an image of more than 80 megapixels is not previewed.").arg(i + 1).arg(size.width()).arg(size.height());
        }
        preview.outcome = PDFOCRPartOutcome::refused(text);
        return preview;
    }

    // The original
    QString error;
    QImage before = decodeImage(environment, input.pageIndex, selected, control, &error);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return preview;
    }
    if (before.isNull())
    {
        preview.outcome = PDFOCRPartOutcome::failed(error);
        return preview;
    }

    // The decoder may follow the size of the stream (a DCT or JPX stream carries its own one): above
    // the bound the image is not previewed, and a lossy write keeps it as it is (PDFOCRImageCompressor)
    if (isLossy && qint64(before.width()) * qint64(before.height()) > PDFOCRCompressionPreview::MaximumPreviewPixels)
    {
        preview.isKept = true;
        preview.keptImages += kept.count(selected) ? 0 : 1;
        preview.outcome = PDFOCRPartOutcome::refused(PDFOCRCompressionPreview::tr("The image has %1 × %2 pixels: an image of more than 80 megapixels is not previewed, so a lossy compression keeps it as it is.").arg(before.width()).arg(before.height()));
        return preview;
    }

    // The compression of the page as a write of the pages to write compresses it (the stream sizes
    // are those of the write): the images of the page are encoded, the document is not changed
    const std::map<PDFObjectReference, std::vector<PDFInteger>> usage = PDFOCRImageCompressor::getImageUsage(document);
    PDFOCRCompressionSettings settings = getSettingsOfWrite(input.settings, usage, { input.pageIndex }, input.pagesToWrite, nullptr);

    // R12c-3: the images this preview cannot show stay as they are (as in the write of the tool)
    settings.keepsUnpreviewableImages = true;
    PDFOCRCompressionReport report;
    const PDFDocument compressed = PDFOCRImageCompressor::compress(document, { input.pageIndex }, settings, input.memoryBudget, control, &report);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return preview;
    }

    // Bounded by the images of the page
    const PDFOCRCompressionImageResult* result = nullptr;
    for (const PDFOCRCompressionImageResult& image : report.images)
    {
        const bool isCompressed = image.action == PDFOCRCompressionImageResult::Action::Compressed;
        preview.pageBytesBefore += image.originalBytes;
        preview.pageBytesAfter += isCompressed ? image.newBytes : image.originalBytes;
        if (image.reference == selected)
        {
            result = &image;
        }
    }

    // The kind: the class of the compressor, or (an image it did not decode: excluded, shared,
    // not supported) the same rules on the original
    using ImageClass = PDFOCRCompressionImageResult::ImageClass;
    const bool isKnownClass = result && result->imageClass != ImageClass::Unknown;
    const bool isTextScan = isKnownClass ? (result->imageClass == ImageClass::TextScan || result->imageClass == ImageClass::Bitonal) : isTextScanImage(before);
    preview.kind = isTextScan ? PDFOCRCompressionImagePreview::Kind::TextScan : PDFOCRCompressionImagePreview::Kind::Picture;

    QImage after = before;
    preview.newBytes = preview.originalBytes;
    preview.newEncoding = preview.originalEncoding;
    if (result && result->action == PDFOCRCompressionImageResult::Action::Compressed)
    {
        // The compressed image as a reader decodes the stream a write would store
        const PDFImageCompressor::Environment compressedEnvironment(&compressed, PDFCMSPointer(new PDFCMSGeneric()));
        after = decodeImage(compressedEnvironment, input.pageIndex, selected, control, &error);
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return preview;
        }
        if (after.isNull())
        {
            preview.outcome = PDFOCRPartOutcome::failed(error);
            return preview;
        }

        preview.isCompressed = true;
        preview.newBytes = result->newBytes;
        preview.newEncoding = result->encoding;
    }

    // The images handed to the GUI hold at most MaximumPreviewPixels pixels each
    preview.reduction = std::max(getReduction(before.size()), getReduction(after.size()));
    preview.before = reduce(before, preview.reduction);
    preview.after = reduce(after, preview.reduction);
    preview.outcome = PDFOCRPartOutcome::done();
    return preview;
}

PDFOCRCompressionEstimate PDFOCRCompressionPreviewHelper::computeEstimate(const PDFOCRCompressionEstimateInput& input, const PDFOperationControl* control)
{
    PDFOCRCompressionEstimate estimate;
    estimate.revision = input.revision;
    estimate.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };

    const PDFDocument* document = input.environment->getDocument();
    const std::set<PDFInteger> pagesToWrite(input.pagesToWrite.cbegin(), input.pagesToWrite.cend());

    // The images of the pages to write, each once, without decoding them (bounded by the uses of
    // the images of the document)
    const std::map<PDFObjectReference, std::vector<PDFInteger>> usage = PDFOCRImageCompressor::getImageUsage(document);
    std::set<PDFObjectReference> imagesToWrite;
    for (const auto& [reference, users] : usage)
    {
        if (std::any_of(users.cbegin(), users.cend(), [&pagesToWrite](PDFInteger page) { return pagesToWrite.count(page) > 0; }))
        {
            imagesToWrite.insert(reference);
            estimate.bytesBefore += getStreamBytes(document, reference);
        }
    }
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return estimate;
    }

    // R12a-16: the images the write leaves as they are count unscaled on both sides - shared with a
    // page that is not written (compressSharedImages off), excluded by the user, and (C-1, R12a-7)
    // those a lossy mode keeps because the preview cannot show them
    std::set<PDFObjectReference> untouched;
    getSettingsOfWrite(input.settings, usage, pagesToWrite, pagesToWrite, &untouched);
    untouched.insert(input.settings.excludedImages.cbegin(), input.settings.excludedImages.cend());
    if (input.settings.isLossy())
    {
        const std::set<PDFObjectReference> kept = PDFOCRImageCompressor::getImagesKeptByLossyModes(document, input.pagesToWrite, control);
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return estimate;
        }
        estimate.keptImages = int(kept.size());
        untouched.insert(kept.cbegin(), kept.cend());
    }

    qint64 untouchedBytes = 0;
    for (const PDFObjectReference& reference : untouched)
    {
        if (imagesToWrite.count(reference))
        {
            untouchedBytes += getStreamBytes(document, reference);
        }
    }

    // The compression of the sample, decided as the write of all pages decides
    const std::vector<PDFInteger> sample = getSamplePages(input.pagesToWrite);
    const std::set<PDFInteger> samplePages(sample.cbegin(), sample.cend());
    PDFOCRCompressionSettings settings = getSettingsOfWrite(input.settings, usage, samplePages, pagesToWrite, nullptr);

    // R12c-3: the images the preview cannot show stay as they are (as in the write of the tool)
    settings.keepsUnpreviewableImages = true;
    PDFOCRCompressionReport report;
    PDFOCRImageCompressor::compress(document, sample, settings, input.memoryBudget, control, &report);
    if (PDFOperationControl::isOperationCanceled(control))
    {
        return estimate;
    }

    // Bounded by the images of the sample; the ratio only of the images the write may compress
    qint64 sampleBefore = 0;
    qint64 sampleAfter = 0;
    for (const PDFOCRCompressionImageResult& image : report.images)
    {
        if (isLossyResult(input.settings, image))
        {
            ++estimate.lossyImages;
        }
        if (untouched.count(image.reference))
        {
            continue;
        }

        const bool isCompressed = image.action == PDFOCRCompressionImageResult::Action::Compressed;
        sampleBefore += image.originalBytes;
        sampleAfter += isCompressed ? image.newBytes : image.originalBytes;
    }
    estimate.images = int(report.images.size());

    // The images of all pages the write may compress scaled by the ratio of the sample (inventory
    // CP04), the others as they are
    const qint64 compressibleBytes = estimate.bytesBefore - untouchedBytes;
    estimate.bytesAfter = estimate.bytesBefore;
    if (sampleBefore > 0)
    {
        estimate.bytesAfter = untouchedBytes + qint64(std::llround(double(compressibleBytes) * double(sampleAfter) / double(sampleBefore)));
    }
    estimate.outcome = PDFOCRPartOutcome::done();
    return estimate;
}

// -------------------------------------------------------------------------
// PDFOCRCompressionPreview
// -------------------------------------------------------------------------

PDFOCRCompressionPreview::PDFOCRCompressionPreview(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_previewRunner(new PDFOCRTaskRunner(this)),
    m_estimateRunner(new PDFOCRTaskRunner(this))
{
    connect(m_previewRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRCompressionPreview::onPreviewFinished);
    connect(m_estimateRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRCompressionPreview::onEstimateFinished);
    if (state)
    {
        connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFOCRCompressionPreview::onRevisionChanged);
    }

    m_imagePreview.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    m_pagePreview.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    m_estimate.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
}

PDFOCRCompressionPreview::~PDFOCRCompressionPreview()
{
    // The runners (children) cancel their works: a late result reaches nobody, nothing waits. The
    // state is not touched (it may be gone already).
    for (const std::shared_ptr<std::atomic<bool>>& superseded : { m_previewSuperseded, m_estimateSuperseded })
    {
        if (superseded)
        {
            superseded->store(true, std::memory_order_release);
        }
    }
}

QString PDFOCRCompressionPreview::getKeptImagesReason()
{
    return tr("An image of more than 80 megapixels, or beyond the first %1 images of a page, cannot be previewed, so a lossy compression keeps it as it is.").arg(MaximumPageImages);
}

PDFOCRApplyRequest PDFOCRCompressionPreview::getSessionRequest() const
{
    PDFOCRDocumentState* state = m_state.data();
    return state ? state->getSessionData<PDFOCRApplyRequest>() : PDFOCRApplyRequest();
}

PDFOCRPartOutcome PDFOCRCompressionPreview::requestEstimate(const PDFOCRCompressionSettings& settings)
{
    PDFOCRDocumentState* state = m_state.data();
    if (!state || !state->getEnvironment())
    {
        return PDFOCRPartOutcome::refused(PDFOCRApplyPlanner::getNoDocumentText());
    }

    const QStringList errors = settings.validate();
    if (!errors.isEmpty())
    {
        return PDFOCRPartOutcome::refused(errors.front());
    }

    // The pages of the write of the page's request, by the ONE rule of the writing
    EstimateRequest request;
    request.settings = settings;
    request.pagesToWrite = PDFOCRApplyPlanner::getPagesToWrite(state, getSessionRequest());
    std::sort(request.pagesToWrite.begin(), request.pagesToWrite.end());
    if (request.pagesToWrite.empty())
    {
        return PDFOCRPartOutcome::refused(PDFOCRApplyPlanner::getNothingToWriteText());
    }

    // The newest request wins; it waits for the end of the running work
    m_waitingEstimate = std::move(request);
    if (m_estimateSuperseded)
    {
        m_estimateSuperseded->store(true, std::memory_order_release);
        return PDFOCRPartOutcome::done();
    }

    startWaitingEstimate();
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFOCRCompressionPreview::requestPreview(const PDFOCRCompressionSettings& settings, PDFInteger pageIndex)
{
    quint64 number = 0;
    const PDFOCRPartOutcome outcome = requestImagePreview(getSessionRequest(), settings, pageIndex, 0, &number);
    if (outcome.isDone() && m_waitingPreview && m_waitingPreview->number == number)
    {
        m_waitingPreview->isPagePreview = true;
    }
    else if (outcome.isDone() && m_runningPreview && m_runningPreview->number == number)
    {
        m_runningPreview->isPagePreview = true;
    }
    return outcome;
}

void PDFOCRCompressionPreview::cancel()
{
    for (const std::shared_ptr<std::atomic<bool>>& superseded : { m_previewSuperseded, m_estimateSuperseded })
    {
        if (superseded)
        {
            superseded->store(true, std::memory_order_release);
        }
    }
    m_waitingPreview.reset();
    m_waitingEstimate.reset();
}

PDFOCRCompressionEstimate PDFOCRCompressionPreview::getEstimate() const
{
    return m_estimate;
}

PDFOCRCompressionPagePreview PDFOCRCompressionPreview::getPreview() const
{
    return m_pagePreview;
}

PDFOCRPartOutcome PDFOCRCompressionPreview::confirm(const PDFOCRCompressionSettings& settings)
{
    return confirm(getSessionRequest(), settings, nullptr);
}

bool PDFOCRCompressionPreview::isConfirmed(const PDFOCRCompressionSettings& settings) const
{
    return isConfirmed(getSessionRequest(), settings);
}

PDFOCRPartOutcome PDFOCRCompressionPreview::requestImagePreview(const PDFOCRApplyRequest& applyRequest,
                                                                const PDFOCRCompressionSettings& settings,
                                                                PDFInteger pageIndex,
                                                                int imageIndex,
                                                                quint64* request)
{
    if (request)
    {
        *request = 0;
    }

    PDFOCRDocumentState* state = m_state.data();
    if (!state || !state->getEnvironment())
    {
        return PDFOCRPartOutcome::refused(PDFOCRApplyPlanner::getNoDocumentText());
    }

    const QStringList errors = settings.validate();
    if (!errors.isEmpty())
    {
        return PDFOCRPartOutcome::refused(errors.front());
    }

    // Only a page a write would write (the ONE rule of the writing)
    ImageRequest imageRequest;
    imageRequest.pagesToWrite = PDFOCRApplyPlanner::getPagesToWrite(state, applyRequest);
    if (std::find(imageRequest.pagesToWrite.cbegin(), imageRequest.pagesToWrite.cend(), pageIndex) == imageRequest.pagesToWrite.cend())
    {
        return PDFOCRPartOutcome::refused(tr("Page %1 is not written into the PDF, so its images are not compressed.").arg(pageIndex + 1));
    }
    if (imageIndex < 0)
    {
        return PDFOCRPartOutcome::refused(tr("Page %1 has no image %2.").arg(pageIndex + 1).arg(imageIndex + 1));
    }

    imageRequest.number = ++m_lastRequest;
    imageRequest.pageIndex = pageIndex;
    imageRequest.imageIndex = imageIndex;
    imageRequest.settings = settings;
    if (request)
    {
        *request = imageRequest.number;
    }

    // The newest request wins: a running work is superseded (its result is dropped without a
    // signal) and the request waits for its end - one work at a time
    m_waitingPreview = std::move(imageRequest);
    if (m_previewSuperseded)
    {
        m_previewSuperseded->store(true, std::memory_order_release);
        return PDFOCRPartOutcome::done();
    }

    startWaitingPreview();
    return PDFOCRPartOutcome::done();
}

PDFOCRCompressionImagePreview PDFOCRCompressionPreview::getImagePreview() const
{
    return m_imagePreview;
}

PDFOCRPartOutcome PDFOCRCompressionPreview::confirm(const PDFOCRApplyRequest& applyRequest, const PDFOCRCompressionSettings& settings, int* pageCount)
{
    // THE ONE HOME of the confirmation is the planner
    const PDFOCRPartOutcome outcome = PDFOCRApplyPlanner::confirmCompression(m_state.data(), applyRequest, settings, pageCount);
    if (outcome.isDone())
    {
        Q_EMIT confirmationChanged();
    }
    return outcome;
}

bool PDFOCRCompressionPreview::isConfirmed(const PDFOCRApplyRequest& applyRequest, const PDFOCRCompressionSettings& settings) const
{
    const PDFOCRDocumentState* state = m_state.data();
    return state && PDFOCRApplyPlanner::isCompressionConfirmed(state, settings, PDFOCRApplyPlanner::getPagesToWrite(state, applyRequest));
}

void PDFOCRCompressionPreview::startWaitingPreview()
{
    PDFOCRDocumentState* state = m_state.data();
    if (!m_waitingPreview || !state || !state->getEnvironment())
    {
        m_waitingPreview.reset();
        return;
    }

    ImageRequest request = std::move(*m_waitingPreview);
    m_waitingPreview.reset();

    // The data of the work: plain values of now
    PDFOCRCompressionPreviewInput input;
    input.environment = state->getEnvironment();
    input.revision = state->getRevision();
    input.request = request.number;
    input.pageIndex = request.pageIndex;
    input.imageIndex = request.imageIndex;
    input.settings = request.settings;
    input.pagesToWrite = std::set<PDFInteger>(request.pagesToWrite.cbegin(), request.pagesToWrite.cend());
    input.memoryBudget = state->getSession()->getConfiguration().memoryBudget;
    input.superseded = std::make_shared<std::atomic<bool>>(false);

    m_previewSuperseded = input.superseded;
    m_runningPreview = std::move(request);
    m_runningPreviewRevision = input.revision;
    m_previewRunner->start([input = std::move(input)](PDFOCRTaskControl* control) -> std::any
    {
        const PDFOCRCompressionPreviewControl previewControl(control, input.superseded.get());
        return PDFOCRCompressionPreviewHelper::computeImage(input, &previewControl);
    });
}

void PDFOCRCompressionPreview::startWaitingEstimate()
{
    PDFOCRDocumentState* state = m_state.data();
    if (!m_waitingEstimate || !state || !state->getEnvironment())
    {
        m_waitingEstimate.reset();
        return;
    }

    EstimateRequest request = std::move(*m_waitingEstimate);
    m_waitingEstimate.reset();

    PDFOCRCompressionEstimateInput input;
    input.environment = state->getEnvironment();
    input.revision = state->getRevision();
    input.settings = request.settings;
    input.pagesToWrite = request.pagesToWrite;
    input.memoryBudget = state->getSession()->getConfiguration().memoryBudget;
    input.superseded = std::make_shared<std::atomic<bool>>(false);

    m_estimateSuperseded = input.superseded;
    m_runningEstimate = std::move(request);
    m_runningEstimateRevision = input.revision;
    m_estimateRunner->start([input = std::move(input)](PDFOCRTaskControl* control) -> std::any
    {
        const PDFOCRCompressionPreviewControl estimateControl(control, input.superseded.get());
        return PDFOCRCompressionPreviewHelper::computeEstimate(input, &estimateControl);
    });
}

void PDFOCRCompressionPreview::onPreviewFinished(int generation)
{
    Q_UNUSED(generation);

    const bool isSuperseded = !m_previewSuperseded || m_previewSuperseded->load(std::memory_order_acquire);
    const PDFOCRCompressionImagePreview* answer = m_previewRunner->getResultOf<PDFOCRCompressionImagePreview>();
    const PDFOCRDocumentState* state = m_state.data();
    std::optional<ImageRequest> answered;
    if (!isSuperseded && state && state->isCurrentRevision(m_runningPreviewRevision) && m_runningPreview)
    {
        answered = m_runningPreview;
        if (answer && answer->outcome.status != PDFOCRPartStatus::Canceled)
        {
            m_imagePreview = *answer;
        }
        else
        {
            // The work ended by an error of the document
            m_imagePreview = PDFOCRCompressionImagePreview();
            m_imagePreview.outcome = PDFOCRPartOutcome::failed(m_previewRunner->getErrorText());
            m_imagePreview.revision = m_runningPreviewRevision;
            m_imagePreview.request = m_runningPreview->number;
            m_imagePreview.pageIndex = m_runningPreview->pageIndex;
            m_imagePreview.imageIndex = m_runningPreview->imageIndex;
        }

        if (answered->isPagePreview)
        {
            m_pagePreview.outcome = m_imagePreview.outcome;
            m_pagePreview.revision = m_imagePreview.revision;
            m_pagePreview.pageIndex = m_imagePreview.pageIndex;
            m_pagePreview.before = m_imagePreview.before;
            m_pagePreview.after = m_imagePreview.after;
        }
    }

    m_previewSuperseded.reset();
    m_runningPreview.reset();
    m_runningPreviewRevision = 0;

    // The newest request waited for the end of the superseded work
    if (m_waitingPreview)
    {
        startWaitingPreview();
    }

    // Last: a slot may delete this object
    if (answered)
    {
        if (answered->isPagePreview)
        {
            Q_EMIT previewReady();
        }
        else
        {
            Q_EMIT imagePreviewReady(answered->number);
        }
    }
}

void PDFOCRCompressionPreview::onEstimateFinished(int generation)
{
    Q_UNUSED(generation);

    const bool isSuperseded = !m_estimateSuperseded || m_estimateSuperseded->load(std::memory_order_acquire);
    const PDFOCRCompressionEstimate* answer = m_estimateRunner->getResultOf<PDFOCRCompressionEstimate>();
    const PDFOCRDocumentState* state = m_state.data();
    bool isAnswered = false;
    if (!isSuperseded && state && state->isCurrentRevision(m_runningEstimateRevision) && m_runningEstimate)
    {
        if (answer && answer->outcome.status != PDFOCRPartStatus::Canceled)
        {
            m_estimate = *answer;
        }
        else
        {
            m_estimate = PDFOCRCompressionEstimate();
            m_estimate.outcome = PDFOCRPartOutcome::failed(m_estimateRunner->getErrorText());
            m_estimate.revision = m_runningEstimateRevision;
        }
        isAnswered = true;
    }

    m_estimateSuperseded.reset();
    m_runningEstimate.reset();
    m_runningEstimateRevision = 0;

    if (m_waitingEstimate)
    {
        startWaitingEstimate();
    }

    // Last: a slot may delete this object
    if (isAnswered)
    {
        Q_EMIT estimateReady();
    }
}

void PDFOCRCompressionPreview::onRevisionChanged()
{
    // The images are other objects now: nothing of the old revision is answered, the kept answers
    // are dropped
    cancel();
    m_imagePreview = PDFOCRCompressionImagePreview();
    m_imagePreview.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    m_pagePreview = PDFOCRCompressionPagePreview();
    m_pagePreview.outcome = m_imagePreview.outcome;
    m_estimate = PDFOCRCompressionEstimate();
    m_estimate.outcome = m_imagePreview.outcome;
}

}   // namespace pdf

#include "moc_pdfocrcompressionpreview.cpp"
