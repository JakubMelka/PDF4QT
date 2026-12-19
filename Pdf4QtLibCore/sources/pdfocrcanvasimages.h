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

#ifndef PDFOCRCANVASIMAGES_H
#define PDFOCRCANVASIMAGES_H

#include "pdfglobal.h"
#include "pdfocrparts.h"

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QTransform>

#include <atomic>
#include <memory>
#include <optional>

namespace pdf
{

class PDFOCRDocumentState;
class PDFOCRTaskRunner;

/// What the canvas asks for
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCanvasImageRequest
{
    enum class Kind
    {
        Original,       ///< The raster of the page as it is (caption "Original")
        Working         ///< The image the engine gets or got (the preprocessing; annotations, redactions and regions masked)
    };

    PDFInteger pageIndex = -1;
    Kind kind = Kind::Original;
    QSize maximumSize;          ///< Device pixels of the view; the image is never larger

    bool operator==(const PDFOCRCanvasImageRequest&) const = default;
};

/// One image of the canvas with everything the canvas needs to draw over it
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCanvasImage
{
    /// Which settings the working image shows (the GUI owns the texts of the caption)
    enum class Caption
    {
        Original,
        CurrentSettings,        ///< No result: the preprocessing of the settings of now
        LastRecognition         ///< A result: the orientation and the resolution of its recognition
    };

    PDFOCRPartOutcome outcome;      ///< NotBuilt before the first answer; Done = the image; Failed = the page cannot be rendered (the reason)
    quint64 revision = 0;           ///< The revision the image was computed for
    PDFOCRCanvasImageRequest request;
    Caption caption = Caption::Original;
    QImage image;

    /// From the canonical page space (points of the unrotated user space of the page, the space of
    /// the words of a result) to the pixels of the image, which shows the rotated crop box (a working
    /// image: after the orientation and the deskew of its preprocessing)
    QTransform pageToImage;

    /// The size in pixels of the raster the image was made of: the image the engine gets or got
    /// for Working ("Working image of the last recognition, 2,480 × 3,508 pixels"); the image itself
    /// is that raster scaled down to the asked size. Equal to the size of the image for Original.
    QSize fullSize;

    /// CurrentSettings with the automatic orientation: the orientation is decided only by the
    /// engine during the recognition, so the image shows the page without it
    bool isOrientationPending = false;

    /// LastRecognition: the preprocessing of the settings of now differs from the one the
    /// recognition used, as its result records it (PDFOCRPageGeometry::pipeline: rotation, deskew,
    /// perspective, grayscale, inversion, noise removal, Otsu binarization). The image is made with
    /// the preprocessing of now (the orientation and the resolution of the recognition): the
    /// caption names the settings of now. False for every other caption.
    bool isPreprocessingChanged = false;
};

/// THE IMAGES OF THE CANVAS (requirement W13, SH04 of the inventory). BUILT BY STAGE O2 (package of
/// the canvas).
///
/// ONE image at a time and the newest request wins. A request while a work runs does not start a
/// second work: the running work is SUPERSEDED (its control says canceled, so it ends at its next
/// check, and it delivers nothing) and the newest request waits until it has returned; a later
/// request replaces the waiting one. So at most ONE superseded work of this object runs while the
/// newest waits, however fast the canvas asks (scrolling through 2 000 pages leaves no pile of
/// canceled renders in the global pool - R9a-16). The work runs through a PDFOCRTaskRunner of this
/// object and renders with the environment of the held revision (PDFOCRRevisionEnvironment::
/// createPreparer, its own PDFOCRFontCacheGuard) and never touches the caches of the tab. A new
/// revision supersedes the work, drops the waiting request and the image (getImage answers
/// NotBuilt again); the canvas asks again.
///
/// What the work computes (the data of the request are taken from the state in the GUI thread at
/// the start of the work, plain values; the work holds no pointer into the state):
///  - Original: the page (PDFOCRPagePreparer::rasterize: the features of the rasterization, no
///    annotations) at the resolution, at which the rotated crop box fills the asked size;
///  - Working: the image the engine gets, as the job builds it - the raster at the resolution of
///    the configuration of the page (PDFOCRSession::getEffectiveConfiguration) with the annotations
///    and the unapplied redactions of the analysis of the page masked, the preprocessing of the
///    configuration, the regions of the page masked - or, for a page with a result, at the
///    requested resolution and with the orientation of its last recognition (caption
///    LastRecognition); then scaled down to the asked size (fullSize keeps its size).
///
/// Reports: imageReady() after getImage() has the answer of the LAST request (also a failed one).
/// A superseded or canceled request is never answered. Never a wait. Thread: the thread of the
/// state (GUI). The state is held by QPointer: a state that is gone refuses every request.
///
/// Bounds: the image handed to the canvas has at most the asked size and never more than
/// MaximumImagePixels pixels (64 MiB at 32 bits per pixel); the raster a work renders for the
/// working image is bounded by PDFOCRPagePreparer::DefaultMaximumPixels (the bound of the engine).
/// At most three images live: the one of getImage, the one of the running work and the one of a
/// superseded work, which still runs. Nothing is cached per page.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRCanvasImages : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRCanvasImages(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRCanvasImages() override;

    /// The largest image handed to the canvas (pixels)
    static constexpr qint64 MaximumImagePixels = qint64(16) * 1024 * 1024;

    /// Takes the request (see the class). \returns Done when it is computed or waits for the
    /// superseded work; Refused (with the reason) without a held revision, for a page outside of
    /// the document or for an empty size - then nothing changes
    PDFOCRPartOutcome request(const PDFOCRCanvasImageRequest& request);

    /// Supersedes the running work and drops the waiting request: nothing is delivered for them
    void cancel();

    /// A work runs for the last request or the last request waits for a superseded work
    bool isRunning() const;

    /// The request, which runs or waits and will be answered (empty without one)
    const std::optional<PDFOCRCanvasImageRequest>& getPendingRequest() const { return m_answeredRequest; }

    /// The answer of the last finished request; outcome NotBuilt / an empty image before the first
    const PDFOCRCanvasImage& getImage() const { return m_image; }

    /// The number of the works started since the creation (the bound of the superseded works; tests)
    int getStartedWorkCount() const { return m_startedWorkCount; }

Q_SIGNALS:
    void imageReady();

private:
    void onRevisionChanged();
    void onWorkFinished(int generation);

    /// Starts the work of the waiting request
    void startWaitingRequest();

    QPointer<PDFOCRDocumentState> m_state;
    PDFOCRTaskRunner* m_runner = nullptr;                   ///< A child
    std::shared_ptr<std::atomic<bool>> m_superseded;        ///< The flag of the running work; nullptr = none runs
    std::optional<PDFOCRCanvasImageRequest> m_runningRequest;
    quint64 m_runningRevision = 0;
    std::optional<PDFOCRCanvasImageRequest> m_waitingRequest;
    std::optional<PDFOCRCanvasImageRequest> m_answeredRequest;  ///< The request whose answer comes (running or waiting)
    PDFOCRCanvasImage m_image;
    int m_startedWorkCount = 0;
};

/// What a snippet shows (stage O3, builds B3 and B7)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCanvasSnippetRequest
{
    quint64 key = 0;            ///< The caller's own key of the request (the word, the drawn rectangle); 0 = none
    PDFInteger pageIndex = -1;
    quint64 revision = 0;       ///< The revision the rectangles belong to
    QRectF pageRect;            ///< The area of the snippet in the canonical page space
    QRectF markRect;            ///< The area marked in it (the word) in the canonical page space; empty = no mark
    QSize maximumSize;          ///< The largest snippet in pixels (the widget that shows it)

    bool operator==(const PDFOCRCanvasSnippetRequest&) const = default;
};

/// One snippet: a part of a canvas image (an empty image = none yet, the caller shows its placeholder)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCanvasSnippet
{
    PDFOCRCanvasSnippetRequest request;     ///< The request it answers
    QImage image;
    QRectF markRect;                        ///< The mark in the pixels of the image (empty = none)
};

/// THE SNIPPETS OF THE CANVAS IMAGES (stage O3, builds B3 and B7): the image of the current word in its line in
/// the card of the tab Review (frames convert-ocr-review 59, -review-word 63, -review-corrected 64) and of the drawn
/// rectangle in the dialog Add text line (frame convert-ocr-text-line 73). A snippet is CUT from an image the canvas
/// has already (PDFOCRCanvasImages::getImage of the shown page) - nothing is rendered for it, nothing per word of the
/// document.
///
/// ONE request at a time: request() replaces the pending one (a superseded request is never answered) and drops the
/// snippet of another key (the caller shows its placeholder). The caller offers the images it sees (offer: the image
/// of now at the request, then every PDFOCRCanvasImages::imageReady); the image of the page and of the revision of
/// the pending request answers it - a late image of another page or of another revision is ignored and the request
/// keeps waiting. snippetReady() is emitted (last) after getSnippet() has the answer.
///
/// Bounds: a snippet has at most the asked size and never more than MaximumSnippetPixels pixels; the cut is bounded by
/// the image of the canvas (PDFOCRCanvasImages::MaximumImagePixels). Nothing is kept per page. GUI thread.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRCanvasSnippets : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRCanvasSnippets(QObject* parent);
    virtual ~PDFOCRCanvasSnippets() override;

    /// The largest snippet (pixels)
    static constexpr qint64 MaximumSnippetPixels = qint64(512) * 512;

    /// Takes the request (see the class). \returns Done; Refused (nothing changes) for a request without a page, with
    /// an empty area or an empty size. The same request again changes nothing (an answer stays).
    PDFOCRPartOutcome request(const PDFOCRCanvasSnippetRequest& request);

    /// Drops the pending request and the snippet
    void cancel();

    /// An image the caller sees: it answers the pending request when it is a done image of its page and revision
    /// (\returns it answered; the signal is the last call)
    bool offer(const PDFOCRCanvasImage& image);

    const std::optional<PDFOCRCanvasSnippetRequest>& getPendingRequest() const { return m_pendingRequest; }
    const PDFOCRCanvasSnippet& getSnippet() const { return m_snippet; }

    /// The requests answered since the creation (tests)
    int getAnsweredCount() const { return m_answeredCount; }

    /// The snippet of the request cut from the image (an empty image when the image does not show the area)
    static PDFOCRCanvasSnippet cut(const PDFOCRCanvasImage& image, const PDFOCRCanvasSnippetRequest& request);

Q_SIGNALS:
    void snippetReady();

private:
    std::optional<PDFOCRCanvasSnippetRequest> m_pendingRequest;
    PDFOCRCanvasSnippet m_snippet;
    int m_answeredCount = 0;
};

}   // namespace pdf

#endif // PDFOCRCANVASIMAGES_H
