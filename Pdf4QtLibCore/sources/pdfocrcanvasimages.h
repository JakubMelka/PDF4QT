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
#include <QSize>
#include <QTransform>

namespace pdf
{

class PDFOCRDocumentState;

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

    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O2; Failed = the page cannot be rendered (the reason)
    quint64 revision = 0;           ///< The revision the image was computed for
    PDFOCRCanvasImageRequest request;
    Caption caption = Caption::Original;
    QImage image;
    QTransform pageToImage;         ///< From the page space (points, the rotated crop box) to the pixels of the image
};

/// THE IMAGES OF THE CANVAS (requirement W13). BUILT BY STAGE O2 (package of the canvas).
///
/// ONE image at a time and the newest request wins: request() cancels a running computation (a
/// PDFOCRTaskRunner of the part; the superseded work reports nothing). The work renders with the
/// environment of the held revision (PDFOCRRevisionEnvironment::createPreparer) and never touches
/// the caches of the tab. A new revision cancels the work and drops the image; the canvas asks
/// again.
///
/// Reports: imageReady() after getImage() has the answer of the LAST request (also a failed one).
/// Never a wait. Thread: the thread of the state (GUI).
///
/// Bounds: one image of at most the asked size and never more than
/// PDFOCRPagePreparer::DefaultMaximumPixels pixels; nothing is cached per page.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRCanvasImages : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRCanvasImages(PDFOCRDocumentState* state, QObject* parent);
    virtual ~PDFOCRCanvasImages() override;

    PDFOCRPartOutcome request(const PDFOCRCanvasImageRequest& request);
    void cancel();
    bool isRunning() const;

    /// The answer of the last finished request; outcome NotBuilt / an empty image before the first
    const PDFOCRCanvasImage& getImage() const { return m_image; }

Q_SIGNALS:
    void imageReady();

private:
    PDFOCRDocumentState* m_state = nullptr;
    PDFOCRCanvasImage m_image;
};

}   // namespace pdf

#endif // PDFOCRCANVASIMAGES_H
