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

#ifndef PDFOCRCOMPRESSIONPREVIEW_H
#define PDFOCRCOMPRESSIONPREVIEW_H

#include "pdfglobal.h"
#include "pdfocrcompression.h"
#include "pdfocrparts.h"

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRTaskRunner;
struct PDFOCRApplyRequest;

/// The estimate of a compression over the pages a writing would write
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCompressionEstimate
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O4; Canceled = superseded by newer settings
    quint64 revision = 0;
    qint64 bytesBefore = 0;
    qint64 bytesAfter = 0;
    int images = 0;
    int lossyImages = 0;

    /// C-1, R12a-7: the images of the pages to write a lossy write keeps as they are because the
    /// preview cannot show them (PDFOCRImageCompressor::getImagesKeptByLossyModes; 0 for a mode that
    /// is not lossy). Their bytes are in bytesBefore and, unchanged, in bytesAfter (R12a-16).
    int keptImages = 0;
};

/// One page before and after the compression
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCompressionPagePreview
{
    PDFOCRPartOutcome outcome;
    quint64 revision = 0;
    PDFInteger pageIndex = -1;
    QImage before;
    QImage after;
};

/// ONE IMAGE of a page before and after the compression (stage O4, K11; frames
/// convert-ocr-compression-preview and -preview-menus: the dialog shows one image at a time)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCompressionImagePreview
{
    enum class Kind
    {
        TextScan,   ///< "text scan": becomes black and white in the mode of the text scans
        Picture     ///< "picture": stays lossless in that mode
    };

    PDFOCRPartOutcome outcome;      ///< NotBuilt until the package; Refused / Failed with the reason; Done
    quint64 revision = 0;
    quint64 request = 0;            ///< The number requestImagePreview gave this request
    PDFInteger pageIndex = -1;
    int imageIndex = -1;            ///< 0 .. imageCount - 1, in the order the page draws its images
    int imageCount = 0;             ///< "image 1 of 1": the images of the page a write would look at
    PDFObjectReference image;       ///< The image object (what "Exclude this image" adds to the settings)
    QSize pixelSize;                ///< "2,480 x 3,508 px": the real size of the image
    Kind kind = Kind::Picture;
    qint64 originalBytes = 0;       ///< "Original: 1.42 MB, JPEG": the stream of the image in the document
    QString originalEncoding;
    qint64 newBytes = 0;            ///< "New: 164 KB, JBIG2 (generic region)": the stream a write would store
    QString newEncoding;
    bool isCompressed = false;      ///< "Result: compressed"; false = kept as it is (not smaller, excluded, not an image to compress)
    bool isExcluded = false;        ///< In PDFOCRCompressionSettings::excludedImages of the request
    qint64 pageBytesBefore = 0;     ///< "Images of the page: 1.42 MB -> 164 KB"
    qint64 pageBytesAfter = 0;
    QImage before;                  ///< At most PDFOCRCompressionPreview::MaximumPreviewPixels pixels each
    QImage after;
    int reduction = 1;              ///< > 1: both images are reduced by this whole factor to fit the bound (the dialog says so)

    /// C-1, R12a-7: the shown image cannot be previewed, so a lossy write keeps it as it is (the
    /// outcome is Refused with the reason, which says so; pixelSize and the bytes are filled)
    bool isKept = false;

    /// C-1, R12a-7: the images of the page a lossy write keeps as they are because the preview cannot
    /// show them (above MaximumPreviewPixels by the declared size, or beyond the imageCount listed
    /// ones); 0 for a mode that is not lossy. PDFOCRCompressionPreview::getKeptImagesReason says why.
    int keptImages = 0;
};

/// THE ESTIMATE, THE PREVIEW AND THE CONFIRMATION OF THE COMPRESSION (requirement W14). BUILT BY
/// STAGE O4 (package of the compression); until then every request answers NotBuilt.
///
/// THE CONTRACT OF STAGE O4 (K11; the package of the output builds exactly this):
///
/// The modes: Off and Lossless are written as in stage O2. BitonalTextScans and Custom are LOSSY
/// (PDFOCRCompressionSettings::isLossy) and are written only after the confirmation below.
///
/// The estimate (requestEstimate; frame convert-ocr-compression: "Images of 43 pages to write:
/// 59.8 MB -> about 9.6 MB (estimated from 4 pages)") compresses the images of at most
/// EstimateSamplePages pages spread evenly over the pages to write and scales the result;
/// PDFOCRCompressionEstimate::images are the images of the sample.
///
/// The preview of one image (requestImagePreview): every request gets a number; ONLY the request
/// with the newest number is ever answered - a superseded one is canceled inside of its image and
/// its result is dropped without a signal (getImagePreview keeps the last answered one). The
/// compressor runs on the real image (the stream sizes are those of a write); the two QImage
/// handed to the GUI hold at most MaximumPreviewPixels pixels each (a larger image is reduced by
/// a whole factor, PDFOCRCompressionImagePreview::reduction). An image above
/// PDFOCRImageCompressor's own bounds is answered Refused with the compressor's reason, as a
/// write skips it. The encoding runs in ONE work of a PDFOCRTaskRunner of the part (never in the
/// GUI thread, never a thread per request); the work holds the environment of the revision and
/// reads no session; its result comes back by a queued call with the request number.
///
/// THE CONFIRMATION IS THE GATE OF THE WRITE and has ONE home, PDFOCRApplyPlanner
/// (PDFOCRCompressionConfirmation in the revision data of the state): confirm() and
/// isConfirmed() here only forward to PDFOCRApplyPlanner::confirmCompression and
/// isCompressionConfirmed, and the forecast of the apply asks the same function - the Output
/// section, the result card (the callout "Lossy compression is not confirmed"), the confirm
/// button and the status all read the forecast, nobody keeps a flag. "Confirm for N Pages" of the
/// dialog, in this order: the settings of the dialog (threshold, excluded images) are stored into
/// the configuration of the session, THEN confirm(request, those settings) - so no listener of the
/// configuration sees a confirmation of other settings. "Cancel" changes nothing. What loses the
/// confirmation is written at PDFOCRCompressionConfirmation; the package also empties
/// PDFOCRCompressionSettings::excludedImages of the configuration on every new revision (they are
/// references into the old document).
///
/// The pages it works on are those of PDFOCRApplyPlanner::getPagesToWrite - the ONE rule of the
/// writing (finding D2). The estimate and the preview are each ONE asynchronous work (a
/// PDFOCRTaskRunner of the part each; the newest request wins); the work is cancelable INSIDE of
/// the image walk of a page too (the operation control goes down into PDFOCRImageCompressor and its
/// getImageUsage).
///
/// THE CONFIRMATION of a lossy compression is a value, not a flag somebody sets: isConfirmed() is
/// true only while the settings confirmed by confirm() are EQUAL to the settings of now, including
/// the excluded images, and the revision is the same; any change loses it. It lives in the
/// revision data of the state.
///
/// Reports: estimateReady(), previewReady(); each last, never for a superseded request. Never a
/// wait, never a question. Thread: the thread of the state (GUI).
/// Bounds: the estimate is linear in the images of the pages to write; the preview holds two images
/// of one page.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRCompressionPreview : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRCompressionPreview(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRCompressionPreview() override;

    PDFOCRPartOutcome requestEstimate(const PDFOCRCompressionSettings& settings);
    PDFOCRPartOutcome requestPreview(const PDFOCRCompressionSettings& settings, PDFInteger pageIndex);
    void cancel();

    PDFOCRCompressionEstimate getEstimate() const;
    PDFOCRCompressionPagePreview getPreview() const;

    PDFOCRPartOutcome confirm(const PDFOCRCompressionSettings& settings);
    bool isConfirmed(const PDFOCRCompressionSettings& settings) const;

    // ------------------------------------------------------------------ stage O4 (K11; see the class)

    /// The most pixels of each image of a preview handed to the GUI (80 megapixels: an A3 scan at
    /// 600 DPI fits whole)
    static constexpr qint64 MaximumPreviewPixels = PDFOCRImageCompressor::MaximumLossyPixels;

    /// The most images of a page the preview lists (the rest of a hostile page is not offered; a
    /// scan has one); a lossy write keeps the others as they are (C-1, R12a-7)
    static constexpr int MaximumPageImages = PDFOCRImageCompressor::MaximumLossyPageImages;

    /// The most pages whose images an estimate compresses
    static constexpr int EstimateSamplePages = 4;

    /// C-1, R12a-7: why a lossy write keeps an image as it is (the images counted by
    /// PDFOCRCompressionImagePreview::keptImages and PDFOCRCompressionEstimate::keptImages): plain
    /// text written by the tool
    static QString getKeptImagesReason();

    /// The preview of image \p imageIndex of the page with \p settings (the settings of the dialog,
    /// not necessarily those of the session). \p request gets the number of the request (never 0).
    /// Refused for a page a write would not write (PDFOCRApplyPlanner::getPagesToWrite of
    /// \p applyRequest) and for an image the page does not have.
    PDFOCRPartOutcome requestImagePreview(const PDFOCRApplyRequest& applyRequest,
                                          const PDFOCRCompressionSettings& settings,
                                          PDFInteger pageIndex,
                                          int imageIndex,
                                          quint64* request);

    /// The answer of the newest answered request (outcome NotBuilt before the package)
    PDFOCRCompressionImagePreview getImagePreview() const;

    /// "Confirm for N Pages" and its question, for the pages \p applyRequest writes: forwards to
    /// PDFOCRApplyPlanner::confirmCompression / isCompressionConfirmed (the overloads without a
    /// request above mean a default PDFOCRApplyRequest). confirm emits confirmationChanged last.
    PDFOCRPartOutcome confirm(const PDFOCRApplyRequest& applyRequest, const PDFOCRCompressionSettings& settings, int* pageCount);
    bool isConfirmed(const PDFOCRApplyRequest& applyRequest, const PDFOCRCompressionSettings& settings) const;

Q_SIGNALS:
    void estimateReady();
    void previewReady();

    /// The answer of the newest requestImagePreview is in getImagePreview (never for a superseded one)
    void imagePreviewReady(quint64 request);

    /// confirm() stored a confirmation (a lost one is not reported: the forecast of the apply is
    /// asked again by whoever changed the settings, the pages or the revision)
    void confirmationChanged();

private:
    // ------------------------------------------------------------------ the package of the output (O4)

    /// One request of the preview of an image (requestImagePreview or requestPreview)
    struct ImageRequest
    {
        quint64 number = 0;                         ///< The number requestImagePreview gave
        bool isPagePreview = false;                 ///< requestPreview: answered by previewReady
        PDFInteger pageIndex = -1;
        int imageIndex = 0;
        PDFOCRCompressionSettings settings;
        std::vector<PDFInteger> pagesToWrite;       ///< Ascending (PDFOCRApplyPlanner::getPagesToWrite)
    };

    /// One request of the estimate
    struct EstimateRequest
    {
        PDFOCRCompressionSettings settings;
        std::vector<PDFInteger> pagesToWrite;
    };

    void onPreviewFinished(int generation);
    void onEstimateFinished(int generation);
    void onRevisionChanged();

    /// Starts the waiting request when no work runs (one work of each kind at a time)
    void startWaitingPreview();
    void startWaitingEstimate();

    /// The request of the page (the request the page stores in the session data of the state; a
    /// default one when the page has stored none)
    PDFOCRApplyRequest getSessionRequest() const;

    QPointer<PDFOCRDocumentState> m_state;
    PDFOCRTaskRunner* m_previewRunner = nullptr;            ///< A child
    PDFOCRTaskRunner* m_estimateRunner = nullptr;           ///< A child
    quint64 m_lastRequest = 0;

    std::optional<ImageRequest> m_waitingPreview;           ///< The newest request, waiting for the end of the running work
    std::optional<ImageRequest> m_runningPreview;
    quint64 m_runningPreviewRevision = 0;
    std::shared_ptr<std::atomic<bool>> m_previewSuperseded; ///< Of the running work (nullptr = none runs)

    std::optional<EstimateRequest> m_waitingEstimate;
    std::optional<EstimateRequest> m_runningEstimate;
    quint64 m_runningEstimateRevision = 0;
    std::shared_ptr<std::atomic<bool>> m_estimateSuperseded;

    PDFOCRCompressionImagePreview m_imagePreview;
    PDFOCRCompressionPagePreview m_pagePreview;
    PDFOCRCompressionEstimate m_estimate;
};

}   // namespace pdf

#endif // PDFOCRCOMPRESSIONPREVIEW_H
