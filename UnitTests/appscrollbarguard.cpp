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

#include "appscrollbarguard.h"

#include "pdfwidgetstyleproperties.h"

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>
#include <QStyle>
#include <QtTest>

#include <algorithm>

namespace pdftest
{

QStringList AppScrollBarGuard::getCovered(QWidget* window, int* count)
{
    QStringList result;
    if (!window)
    {
        return result;
    }

    const QList<QScrollBar*> scrollBars = window->findChildren<QScrollBar*>();
    for (QScrollBar* scrollBar : scrollBars)
    {
        if (!scrollBar->isVisible() || scrollBar->size().isEmpty())
        {
            continue;
        }
        if (count)
        {
            ++*count;
        }

        // QAbstractScrollArea keeps its scroll bars in containers, which are its children
        QWidget* container = scrollBar->parentWidget();
        QAbstractScrollArea* area = container ? qobject_cast<QAbstractScrollArea*>(container->parentWidget()) : nullptr;
        const bool isOfArea = area && (area->verticalScrollBar() == scrollBar || area->horizontalScrollBar() == scrollBar);
        const QString covered = isOfArea ? getCoveredInArea(area, QRect(scrollBar->mapTo(area, QPoint(0, 0)), scrollBar->size()), scrollBar->orientation())
                                         : getCoveredByFreeBar(scrollBar);
        if (!covered.isEmpty())
        {
            result << QStringLiteral("%1: %2").arg(describe(scrollBar), covered);
        }
    }

    // A list whose rows do not fill it yet: its scroll bar would come over the edge of the rows, too
    for (QAbstractItemView* view : window->findChildren<QAbstractItemView*>())
    {
        const QScrollBar* scrollBar = view->verticalScrollBar();
        if (view->isVisible() && !scrollBar->isVisible() && view->verticalScrollBarPolicy() == Qt::ScrollBarAsNeeded &&
            pdf::PDFWidgetStyleProperties::isSet(view, pdf::PDFWidgetStyleProperties::OVERLAY_SCROLL_BARS))
        {
            const int extent = view->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, scrollBar);
            const QRect bar(view->isRightToLeft() ? 0 : view->width() - extent, 0, extent, view->height());
            const QString covered = getCoveredInArea(view, bar, Qt::Vertical);
            if (!covered.isEmpty())
            {
                result << QStringLiteral("(not shown yet) %1: %2").arg(describe(scrollBar), covered);
            }
        }
    }
    return result;
}

QStringList AppScrollBarGuard::getCoveredWhileScrolled(QWidget* window, int* count)
{
    QStringList result = getCovered(window, count);
    if (!window)
    {
        return result;
    }

    QList<QPointer<QAbstractScrollArea>> areas;
    for (QAbstractScrollArea* area : window->findChildren<QAbstractScrollArea*>())
    {
        if (area->isVisible() && area->verticalScrollBar()->isVisible())
        {
            areas << area;
        }
    }

    for (const QPointer<QAbstractScrollArea>& area : std::as_const(areas))
    {
        const int value = area ? area->verticalScrollBar()->value() : 0;
        for (const qreal position : { 0.0, 0.5, 1.0 })
        {
            if (!area)
            {
                break;
            }
            area->verticalScrollBar()->setValue(qRound(position * area->verticalScrollBar()->maximum()));

            // A selected and focused row draws its background and its frame to its edges
            if (QAbstractItemView* view = qobject_cast<QAbstractItemView*>(area.data()); view && view->selectionModel())
            {
                const QModelIndex index = view->indexAt(view->viewport()->rect().center());
                if (index.isValid())
                {
                    view->setFocus(Qt::TabFocusReason);
                    view->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                }
            }
            QCoreApplication::processEvents();
            result << getCovered(window);
        }
        if (area)
        {
            area->verticalScrollBar()->setValue(value);
        }
    }
    QCoreApplication::processEvents();
    result.removeDuplicates();
    return result;
}

void AppScrollBarGuard::verify(QWidget* window)
{
    const QStringList covered = getCovered(window);
    if (!covered.isEmpty())
    {
        QTest::qFail(qPrintable(QStringLiteral("A scroll bar covers content: ") + covered.join(QStringLiteral("; "))), __FILE__, __LINE__);
    }
}

QString AppScrollBarGuard::describe(const QScrollBar* scrollBar)
{
    if (!scrollBar)
    {
        return QStringLiteral("Missing scroll bar");
    }
    QStringList path;
    for (const QWidget* widget = scrollBar; widget && path.size() < 7; widget = widget->parentWidget())
    {
        const QString className = QString::fromLatin1(widget->metaObject()->className());
        if (className != QLatin1String("QAbstractScrollAreaScrollBarContainer") && widget->objectName() != QLatin1String("qt_scrollarea_viewport"))
        {
            path << (widget->objectName().isEmpty() ? className : widget->objectName());
        }
    }
    return (scrollBar->orientation() == Qt::Vertical ? QStringLiteral("vertical ") : QStringLiteral("horizontal ")) + path.join(QStringLiteral(" < "));
}

QString AppScrollBarGuard::getCoveredInArea(QAbstractScrollArea* area, const QRect& barInArea, Qt::Orientation orientation)
{
    QWidget* viewport = area->viewport();
    if (!viewport || !viewport->isVisible())
    {
        return QString();
    }

    // The bar draws nothing in its outer 3 px: a padding 10 px wide (the left panels of the tools) is enough for it
    const int left = orientation == Qt::Vertical && !area->isRightToLeft() ? TRANSPARENT_EDGE : 0;
    const int right = orientation == Qt::Vertical && area->isRightToLeft() ? TRANSPARENT_EDGE : 0;
    const int top = orientation == Qt::Horizontal ? TRANSPARENT_EDGE : 0;
    const QRect covered = barInArea.adjusted(left, top, -right, 0).translated(-viewport->mapTo(area, QPoint(0, 0))).intersected(viewport->rect());
    if (covered.isEmpty())
    {
        return QString();
    }

    if (const QAbstractItemView* view = qobject_cast<const QAbstractItemView*>(area); view && view->model())
    {
        // The rows visible beside the scroll bar; the row of a list or a tree ends before it
        for (int y = 0; y < viewport->height(); y += 4)
        {
            for (const int x : { 1, viewport->width() / 2, viewport->width() - 2 })
            {
                const QModelIndex index = view->indexAt(QPoint(x, y));
                if (index.isValid() && view->visualRect(index).intersects(covered))
                {
                    return QStringLiteral("the row %1 of %2 px reaches below it").arg(index.row()).arg(view->visualRect(index).width());
                }
            }
        }
    }

    if (hasContent(viewport, covered, true))
    {
        return QStringLiteral("something is drawn below it (viewport %1 x %2)").arg(viewport->width()).arg(viewport->height());
    }
    return QString();
}

QString AppScrollBarGuard::getCoveredByFreeBar(const QScrollBar* scrollBar)
{
    QWidget* parent = scrollBar->parentWidget();
    if (!parent)
    {
        return QString();
    }

    for (const QWidget* sibling : parent->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
    {
        if (sibling != scrollBar && sibling->isVisible() && !sibling->isWindow() && sibling->geometry().intersects(scrollBar->geometry()))
        {
            return QStringLiteral("the sibling %1 reaches below it").arg(sibling->objectName().isEmpty() ? QString::fromLatin1(sibling->metaObject()->className()) : sibling->objectName());
        }
    }

    // What the parent itself draws (a canvas with a scroll bar of its own)
    return hasContent(parent, scrollBar->geometry(), false) ? QStringLiteral("something is drawn below it") : QString();
}

bool AppScrollBarGuard::hasContent(QWidget* widget, const QRect& rect, bool isWithChildren)
{
    if (rect.isEmpty())
    {
        return false;
    }

    QImage image(rect.size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    widget->render(&painter, QPoint(0, 0), QRegion(rect), isWithChildren ? QWidget::DrawChildren : QWidget::RenderFlags());
    painter.end();

    const QRgb background = image.pixel(0, 0);
    for (int y = 0; y < image.height(); ++y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        if (std::any_of(line, line + image.width(), [background](QRgb pixel) { return pixel != background; }))
        {
            return true;
        }
    }
    return false;
}

}   // namespace pdftest
