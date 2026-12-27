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

#ifndef PDFAPPDOCUMENTINITIALVIEW_H
#define PDFAPPDOCUMENTINITIALVIEW_H

#include "pdfappglobal.h"
#include "pdfappviewstate.h"

#include "pdfglobal.h"

#include <QPointF>
#include <QRectF>

#include <optional>

namespace pdf
{

class PDFAction;
class PDFCatalog;
class PDFDestination;
class PDFDocument;

/// The first view of a document, as its author stored it in the catalog (ISO 32000-2, Table 29): the page layout of
/// /PageLayout and the page with its zoom of /OpenAction. The document is untrusted: every value is checked and
/// bounded here, a damaged one leaves the usual first view. Nothing else than a movement in the document is read - no
/// action, which opens, runs, sends or asks something, and no /Next of an action. A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentInitialView
{
public:
    /// How the page is zoomed (12.3.2, Table 149)
    enum class Zoom
    {
        Keep,           ///< The usual first zoom
        Custom,         ///< The zoom factor
        FitPage,        ///< /Fit, /FitB
        FitWidth,       ///< /FitH, /FitBH
        FitHeight,      ///< /FitV, /FitBV
        FitRectangle    ///< /FitR
    };

    /// Page layout, empty when the document does not contain a valid /PageLayout: its default value of the
    /// specification (SinglePage) is not a wish of the author
    std::optional<PDFAppViewLayout> layout;
    std::optional<bool> firstPageRight;

    /// Page index of the destination (-1 = no valid destination)
    PDFInteger pageIndex = -1;

    Zoom zoom = Zoom::Keep;

    /// Factor of Zoom::Custom (1.0 = 100 %), always in the bounds of PDFAppViewState
    double zoomFactor = 1.0;

    /// Coordinates of the page to be placed at the left and at the top edge of the window, always inside of the page;
    /// empty = the edge of the page, as at every movement to a page
    std::optional<double> left;
    std::optional<double> top;

    /// Rectangle of Zoom::FitRectangle in the coordinates of the page, inside of the page and not empty
    QRectF rectangle;

    /// The document asks for nothing
    bool isEmpty() const { return !layout && pageIndex < 0; }

    /// Reads the wishes of the document from its catalog
    static PDFAppDocumentInitialView read(const PDFDocument* document);

private:
    void readPageLayout(const PDFCatalog* catalog);
    void readAction(const PDFCatalog* catalog, const PDFAction* action);
    void readDestination(const PDFCatalog* catalog, const PDFDestination& destination);

    /// Page index of the destination, -1 = the document has no such page
    static PDFInteger getPageIndex(const PDFCatalog* catalog, const PDFDestination& destination);
};

}   // namespace pdf

#endif // PDFAPPDOCUMENTINITIALVIEW_H
