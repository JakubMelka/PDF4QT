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

#ifndef PDFAPPEDITCONTENTRULERS_H
#define PDFAPPEDITCONTENTRULERS_H

#include "pdfappglobal.h"

#include <Qt>
#include <QtGlobal>

#include <optional>
#include <vector>

class QWidget;

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P32 (rulers). Plan: zadani_gui.md 4.15 ("Rulers, grid, guides": the rulers are
// widgets beside the view; the rulers show the page space, which is not rotated - on a rotated page they describe
// the axis of the page, which is horizontal / vertical on the screen), the frame -grid-rulers (strips of 18 px,
// ticks every 100 and 50 pt, labels). Three canvas widget entries (PDFAppEditContentCanvasWidgetEntry: TopRuler,
// LeftRuler, RulerCorner): the canvas places them as strips over the edges of the view (the view is not made
// smaller) and follows their Show / Hide events; each widget shows itself by the option
// PDFAppEditContentOptions::SHOW_RULERS, repaints on PDFAppEditContentView::viewChanged and on a change of the
// options UNITS and GRID_ORIGIN, and maps its pixels through the view (mapToScene / mapFromScene of the view of the
// context, checked for nullptr). A drag out of a ruler makes a guide of the service SNAPPING (the ruler keeps the
// mouse while the button is down and maps the pointer to the page), a guide dropped on a ruler is removed. The
// widget classes are private to the .cpp.

/// The entries of this file for the registry: the two rulers and their corner
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentRulers
{
public:
    PDFAppEditContentRulers() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);

    // ---- package P32: the scale of a ruler (the widgets and the tests of the package) ----

    /// The size of a ruler (the frame -grid-rulers: strips of 18 px)
    static constexpr int RULER_SIZE = 18;

    /// The major ticks are at least this far apart (pixels): the frame has 100 pt at 91 px
    static constexpr qreal MINIMUM_MAJOR_PIXELS = 50.0;

    /// A tick of a ruler: its pixel along the ruler, its value (in the units of the option UNITS, measured from the
    /// origin of the option GRID_ORIGIN into the page) and whether it is a major tick with a label (the minor ticks are
    /// at the halves)
    struct Tick
    {
        qreal pixel = 0.0;
        qreal value = 0.0;
        bool isMajor = false;
    };

    /// What a ruler shows along its length: the axis of the page space (Qt::Horizontal = x of the page, Qt::Vertical =
    /// y of the page; on a page rotated by 90 degrees the top ruler shows y) and the values at its two ends
    struct Scale
    {
        Qt::Orientation axis = Qt::Horizontal;
        qreal startValue = 0.0;     ///< At pixel 0 of the ruler
        qreal endValue = 0.0;       ///< At pixel length of the ruler
        qreal length = 0.0;         ///< Pixels
    };

    /// The scale of a ruler widget, which lies over the view of the context (\p isTop: the top ruler, else the leading
    /// one); no value without a view or a page
    static std::optional<Scale> getScale(const PDFAppEditContentContext* context, const QWidget* ruler, bool isTop);

    /// The ticks of a scale: the major step is 1, 2 or 5 times a power of ten, the smallest one at least
    /// MINIMUM_MAJOR_PIXELS apart; bounded by the length (at most length / (MINIMUM_MAJOR_PIXELS / 2) + 2 ticks)
    static std::vector<Tick> getTicks(const Scale& scale);

    /// The major step of a scale (in its units); 0 for a scale without a length or a range
    static qreal getMajorStep(const Scale& scale);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTRULERS_H
