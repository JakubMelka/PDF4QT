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

#ifndef APPSCROLLBARGUARD_H
#define APPSCROLLBARGUARD_H

#include <QStringList>

class QAbstractScrollArea;
class QRect;
class QScrollBar;
class QWidget;

namespace pdftest
{

/// The rule of the owner of 2026-12-24: a visible scroll bar never covers anything of the content - no row,
/// no frame of a row, no card, field, button, text, thumbnail or page. Only an empty padding of the content
/// may lie below it.
///
/// The guard looks at every visible scroll bar of a window and says what lies below it: the pixels of the
/// viewport drawn without the scroll bar must have one color there, the rows of an item view must not reach
/// there, and a scroll bar placed by hand must not cover a sibling.
class AppScrollBarGuard
{
public:
    AppScrollBarGuard() = delete;

    /// The descriptions of the scroll bars of \p window (its popups and dialogs are windows of their own), which
    /// cover content; empty = none. The number of the visible scroll bars seen is added to \p count.
    static QStringList getCovered(QWidget* window, int* count = nullptr);

    /// getCovered at the start, in the middle and at the end of every scroll area, the item views with a selected and
    /// focused row; the values of the scroll bars come back, the selections stay changed
    static QStringList getCoveredWhileScrolled(QWidget* window, int* count = nullptr);

    /// Fails the running test, when a scroll bar of the window covers content
    static void verify(QWidget* window);

private:
    /// Pixels of the scroll bar at its content side, which may lie over content (it draws nothing in its outer 3 px)
    static constexpr int TRANSPARENT_EDGE = 2;

    static QString describe(const QScrollBar* scrollBar);

    /// \param area The area
    /// \param barInArea The place of the scroll bar in the coordinates of the area
    /// \param orientation The orientation of the scroll bar
    static QString getCoveredInArea(QAbstractScrollArea* area, const QRect& barInArea, Qt::Orientation orientation);
    static QString getCoveredByFreeBar(const QScrollBar* scrollBar);

    /// True, when the picture of the widget has more than one color in the rectangle
    static bool hasContent(QWidget* widget, const QRect& rect, bool isWithChildren);
};

}   // namespace pdftest

#endif // APPSCROLLBARGUARD_H
