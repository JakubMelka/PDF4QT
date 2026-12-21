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

#ifndef PDFSCANPREPWORKS_H
#define PDFSCANPREPWORKS_H

#include "pdfglobal.h"
#include "pdfocrenvironment.h"
#include "pdfocrtask.h"
#include "pdfoperationcontrol.h"
#include "pdfscanpreparation.h"
#include "pdfscanpreparationsession.h"

#include <QSize>
#include <QString>

#include <atomic>
#include <memory>
#include <vector>

namespace pdf
{

class PDFPage;

/// What "Detect on checked" shares with its work off the thread: Stop and the count of the pages
/// that failed. Atomics only - no lock, no foreign code; held by the session and by the work.
class PDFScanPreparationDetectionShared
{
public:
    std::atomic<bool> isStopped = { false };
    std::atomic<int> failedPages = { 0 };
};

/// One page the detection has finished (plain data)
struct PDFScanPreparationDetectedPage
{
    PDFInteger pageIndex = -1;

    /// The page could not be rendered or analyzed (too large, an invalid box, a render error):
    /// the analysis holds what is known without the raster (the class of the content)
    bool isFailed = false;

    /// In the visible points of the page (PDFScanPreparation); the ink mask is null when it is not
    /// kept (above PDFScanPreparationSession::MAXIMUM_MASK_BYTES, or a page with a /UserUnit other
    /// than 1, whose raster has another scale than the visible points)
    PDFScanPreparation::PageAnalysis analysis;

    /// R13a-14: why the detection knows less than it could, one sentence (empty = nothing to say) -
    /// a page larger than the bound of its mask is not analyzed at all; on a page with a /UserUnit
    /// above 1 the content is not known (Automatic and Same size crop nothing)
    QString note;
};

/// What one work of the detection returns: the pages finished, in the order of the request. A
/// page interrupted by Stop or by a cancel is not in it.
struct PDFScanPreparationDetectionBatch
{
    quint64 revision = 0;
    std::vector<PDFScanPreparationDetectedPage> pages;
};

/// What the preview work needs: copies, never a pointer into the session
struct PDFScanPreparationPreviewRequest
{
    quint64 revision = 0;
    quint64 generation = 0;
    PDFInteger pageIndex = -1;
    PDFInteger firstOutputPage = -1;    ///< The index of the first output page in the prepared document (the caption)
    std::vector<PDFScanPreparation::OutputPage> outputs;    ///< The output pages of the page (one or two); the work makes the plan, the identity for every other page
    PDFScanPreparation::LayerAction layerAction = PDFScanPreparation::LayerAction::RemoveLayer;     ///< The page with a text layer from PDF4QT is shown as prepared
    QSize maximumSize;                  ///< Device pixels of one picture (positive)
};

/// The works of PDFScanPreparationSession off the GUI thread (run by its PDFOCRTaskRunners). Each
/// function holds only its arguments; the environment is captured by the work and outlives it.
class PDFScanPreparationWorks
{
public:
    PDFScanPreparationWorks() = delete;

    /// The cells of the ink mask the old analysis makes of the page (PDFScanPreparation::analyzeImage:
    /// the physical size of the page at MaskDpi, four bytes per cell while it counts them); -1 for
    /// a page whose size is not a finite positive number
    static qint64 getMaskCells(const PDFPage* page);

    /// The largest mask the detection analyzes: the cells of MAXIMUM_MASK_BYTES of a 1-bit mask. A
    /// larger page (more than about 116 x 116 inches) is not analyzed - its count of cells would
    /// cost the old analysis four bytes each before the mask could be dropped.
    static constexpr qint64 MAXIMUM_MASK_CELLS = PDFScanPreparationSession::MAXIMUM_MASK_BYTES * 8;

    /// The detection of \p pages (at most MAXIMUM_DETECTION_PAGES, checked by the caller): pages in
    /// parallel by PDFExecutionPolicy, each analyzed by PDFScanPreparation::analyzePage (one raster
    /// of at most PDFOCRPagePreparer::DefaultMaximumPixels per page in work), the progress in
    /// \p control (one step per finished page), Stop by \p shared
    static PDFScanPreparationDetectionBatch detect(const PDFOCRRevisionEnvironmentPointer& environment,
                                                   const std::vector<PDFInteger>& pages,
                                                   quint64 revision,
                                                   const std::shared_ptr<PDFScanPreparationDetectionShared>& shared,
                                                   PDFOCRTaskControl* control);

    /// The output pages of one source page rendered from the prepared document (PDFScanPreparation::
    /// apply of the plan of the request, then the render of its one or two output pages, each at
    /// most PDFScanPreparationSession::MAXIMUM_PREVIEW_PIXELS and within the size of the request)
    static PDFScanPreparationPreview renderPreview(const PDFOCRRevisionEnvironmentPointer& environment,
                                                   const PDFScanPreparationPreviewRequest& request,
                                                   const PDFOperationControl* control);
};

}   // namespace pdf

#endif // PDFSCANPREPWORKS_H
