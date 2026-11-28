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

#ifndef PDFAPPEDITCONTENTCARDS_TEXT_H
#define PDFAPPEDITCONTENTCARDS_TEXT_H

#include "pdfappglobal.h"
#include "pdffont.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QString>

#include <optional>
#include <utility>

namespace pdf
{

class PDFAppEditContentRegistry;
class PDFContentTextModel;

// Edit Content, stage E2, package P22 (text on the canvas). Plan: zadani_gui.md 4.19, the rows
// Text and Glyph (PDFAppEditContentCardIds::TEXT, GLYPH; their places in the stack are fixed by
// PDFAppEditContentCardIds::getOrder), 4.17 (the cards act on the selected characters, without a
// selection on the next typed character); pe2_packages.md, the note P22. The card classes are
// private to the .cpp (as the cards of stage E1) or declared here by the package.

/// The entries of this file for the registry
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTextCards
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextCards)

public:
    PDFAppEditContentTextCards() = delete;

    /// Adds the entries of this file (PDFAppEditContentBuiltins::registerAll calls it): the cards
    /// Text and Glyph
    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The rendering mode of the row Rendering (0 Fill, 1 Stroke, 2 Fill and stroke, 3 Invisible; the
    /// frame -text-properties) and the check Add to the clipping path (ISO 32000-2, 9.3.6, Table 104:
    /// the modes 4 - 7 add the glyphs to the clipping path; Invisible with it is 7)
    static TextRenderingMode getRenderingMode(int paintIndex, bool isClipping);

    /// The row and the check of a rendering mode (the inverse of getRenderingMode)
    static std::pair<int, bool> getRenderingRow(TextRenderingMode mode);

    /// The note under the font of the card (the frames -text-caret, -text-fallback,
    /// -text-missing-glyph, -text-new-box, -text-invisible)
    static QString getFontNote(const PDFContentTextModel& model);

    /// The distance of the base lines of the first two lines in the default space of the container
    /// (points); no value for a text of one line
    static std::optional<PDFReal> getLineSpacing(const PDFContentTextModel& model);

    /// The row Line spacing of the card Text: the distance of the base lines of the first two lines in the
    /// line space of the first one (unscaled text space units, the unit of TL, which SetTextProperties
    /// sets - PDFContentTextProperties::leading); for a text of one line TL of its first run, else 1.2 x
    /// its font size (what Enter uses); no value for a text without a line
    static std::optional<PDFReal> getLinePitch(const PDFContentTextModel& model);

    /// The width of the widest line along its base line in the default space of the container
    /// (points): the width a wrap starts with
    static PDFReal getLineWidth(const PDFContentTextModel& model);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_TEXT_H
