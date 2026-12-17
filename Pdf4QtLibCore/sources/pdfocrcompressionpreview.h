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

namespace pdf
{

class PDFOCRDocumentState;

/// The estimate of a compression over the pages a writing would write
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCompressionEstimate
{
    PDFOCRPartOutcome outcome;      ///< NotBuilt until stage O4; Canceled = superseded by newer settings
    quint64 revision = 0;
    qint64 bytesBefore = 0;
    qint64 bytesAfter = 0;
    int images = 0;
    int lossyImages = 0;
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

/// THE ESTIMATE, THE PREVIEW AND THE CONFIRMATION OF THE COMPRESSION (requirement W14). BUILT BY
/// STAGE O4 (package of the compression); until then every request answers NotBuilt.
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

Q_SIGNALS:
    void estimateReady();
    void previewReady();

private:
    PDFOCRDocumentState* m_state = nullptr;
};

}   // namespace pdf

#endif // PDFOCRCOMPRESSIONPREVIEW_H
