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

#include "pdfappdocumentinitialview.h"

#include "pdfaction.h"
#include "pdfcatalog.h"
#include "pdfdocument.h"

#include <algorithm>
#include <cmath>

namespace pdf
{

PDFAppDocumentInitialView PDFAppDocumentInitialView::read(const PDFDocument* document)
{
    PDFAppDocumentInitialView view;
    if (document)
    {
        view.readPageLayout(document->getCatalog());
        view.readAction(document->getCatalog(), document->getCatalog()->getOpenAction());
    }
    return view;
}

void PDFAppDocumentInitialView::readPageLayout(const PDFCatalog* catalog)
{
    if (!catalog->hasPageLayout())
    {
        return;
    }

    switch (catalog->getPageLayout())
    {
        case PageLayout::SinglePage:
            layout = PDFAppViewLayout::SinglePage;
            break;
        case PageLayout::OneColumn:
            layout = PDFAppViewLayout::Continuous;
            break;
        case PageLayout::TwoColumnLeft:
        case PageLayout::TwoColumnRight:
            layout = PDFAppViewLayout::TwoColumns;
            firstPageRight = catalog->getPageLayout() == PageLayout::TwoColumnRight;
            break;
        case PageLayout::TwoPagesLeft:
        case PageLayout::TwoPagesRight:
            layout = PDFAppViewLayout::TwoPages;
            firstPageRight = catalog->getPageLayout() == PageLayout::TwoPagesRight;
            break;
        case PageLayout::Custom:
            break;
    }
}

void PDFAppDocumentInitialView::readAction(const PDFCatalog* catalog, const PDFAction* action)
{
    const PDFInteger pageCount = PDFInteger(catalog->getPageCount());
    if (!action || pageCount <= 0)
    {
        return;
    }

    if (action->getType() == ActionType::GoTo)
    {
        readDestination(catalog, static_cast<const PDFActionGoTo*>(action)->getDestination());
    }
    else if (action->getType() == ActionType::Named)
    {
        // The document is on its first page now: the previous page does not exist
        switch (static_cast<const PDFActionNamed*>(action)->getNamedActionType())
        {
            case PDFActionNamed::NamedActionType::NextPage:
                pageIndex = std::min<PDFInteger>(1, pageCount - 1);
                break;
            case PDFActionNamed::NamedActionType::FirstPage:
                pageIndex = 0;
                break;
            case PDFActionNamed::NamedActionType::LastPage:
                pageIndex = pageCount - 1;
                break;
            case PDFActionNamed::NamedActionType::PrevPage:
            case PDFActionNamed::NamedActionType::Custom:
                break;
        }
    }
}

PDFInteger PDFAppDocumentInitialView::getPageIndex(const PDFCatalog* catalog, const PDFDestination& destination)
{
    if (destination.getPageReference() != PDFObjectReference())
    {
        const size_t index = catalog->getPageIndexFromPageReference(destination.getPageReference());
        return index != PDFCatalog::INVALID_PAGE_INDEX ? PDFInteger(index) : -1;
    }

    // The page shall be a reference; a number of a page (from 0) is common in existing files
    const PDFInteger index = destination.getPageIndex();
    return index >= 0 && index < PDFInteger(catalog->getPageCount()) ? index : -1;
}

void PDFAppDocumentInitialView::readDestination(const PDFCatalog* catalog, const PDFDestination& destination)
{
    // The name is resolved once: a name, which leads to another name, is damaged (12.3.2.4)
    const PDFDestination* target = destination.isNamedDestination() ? catalog->getNamedDestination(destination.getName()) : &destination;
    if (!target || !target->isValid() || target->isNamedDestination())
    {
        return;
    }

    const PDFInteger index = getPageIndex(catalog, *target);
    const PDFPage* page = index >= 0 ? catalog->getPage(size_t(index)) : nullptr;
    if (!page)
    {
        return;
    }

    // A missing number is NaN, only an infinite one is damaged. A position on an edge of the page or outside of it is
    // left out: the page has its usual place, never out of the window.
    for (double number : { target->getLeft(), target->getTop(), target->getRight(), target->getBottom(), target->getZoom() })
    {
        if (std::isinf(number))
        {
            return;
        }
    }
    const QRectF box = page->getMediaBox().normalized();
    std::optional<double> leftEdge;
    std::optional<double> topEdge;
    if (target->hasLeft() && target->getLeft() > box.left() && target->getLeft() < box.right())
    {
        leftEdge = target->getLeft();
    }
    if (target->hasTop() && target->getTop() > box.top() && target->getTop() < box.bottom())
    {
        topEdge = target->getTop();
    }

    switch (target->getDestinationType())
    {
        case DestinationType::XYZ:
        {
            // Zero has the same meaning as a missing zoom (Table 149)
            if (target->hasZoom() && target->getZoom() != 0.0)
            {
                if (target->getZoom() < PDFAppViewState::MINIMUM_ZOOM || target->getZoom() > PDFAppViewState::MAXIMUM_ZOOM)
                {
                    return;
                }
                zoom = Zoom::Custom;
                zoomFactor = target->getZoom();
            }
            left = leftEdge;
            top = topEdge;
            break;
        }

        case DestinationType::Fit:
        case DestinationType::FitB:
            zoom = Zoom::FitPage;
            break;

        case DestinationType::FitH:
        case DestinationType::FitBH:
            zoom = Zoom::FitWidth;
            top = topEdge;
            break;

        case DestinationType::FitV:
        case DestinationType::FitBV:
            zoom = Zoom::FitHeight;
            left = leftEdge;
            break;

        case DestinationType::FitR:
        {
            if (!target->hasLeft() || !target->hasTop() || !target->hasRight() || !target->hasBottom())
            {
                return;
            }
            rectangle = QRectF(QPointF(target->getLeft(), target->getBottom()), QPointF(target->getRight(), target->getTop())).normalized().intersected(box);
            if (rectangle.isEmpty())
            {
                return;
            }
            zoom = Zoom::FitRectangle;
            break;
        }

        case DestinationType::Named:
        case DestinationType::Invalid:
            return;
    }
    pageIndex = index;
}

}   // namespace pdf
