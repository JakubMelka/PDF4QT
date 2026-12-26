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

#include "pdfappocrkeys.h"

#include <QKeyEvent>

namespace pdf
{

PDFAppToolKeyGroup PDFAppOcrKeys::getKeyGroup(Part part)
{
    using Key = PDFAppToolKey;
    using Place = PDFAppToolKeyGroup::Place;

    const QList<QKeySequence> enter = { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) };
    const QString pageNote = tr("Click the page first");
    switch (part)
    {
        case Part::Page:
        {
            PDFAppToolKeyGroup group(tr("On the page"), pageNote, Place::Canvas);
            group.add(ZoomIn, tr("Zoom in"), { QKeySequence(Qt::Key_Plus) });
            group.add(ZoomOut, tr("Zoom out"), { QKeySequence(Qt::Key_Minus) });
            group.add(FitPage, tr("Fit the page"), { QKeySequence(Qt::Key_0) });
            group.add(OpenWord, tr("Open the field of the word"), enter + QList<QKeySequence>{ QKeySequence(Qt::Key_F2) });
            group.add(NextRegion, tr("Next region"), { QKeySequence(Qt::Key_R) });
            group.add(PreviousRegion, tr("Previous region"), { QKeySequence(Qt::SHIFT | Qt::Key_R) });
            group.add(RemoveRegion, tr("Remove the selected region"), { QKeySequence(Qt::Key_Delete) });
            return group;
        }

        case Part::RegionDraw:
        {
            PDFAppToolKeyGroup group(tr("Drawing a region"), pageNote, Place::Canvas);
            group.add(Move, tr("Move the corner by 1 pixel"), Key::getArrows());
            group.add(MoveMore, tr("Move the corner by 10 pixels"), Key::getArrows(Qt::ShiftModifier));
            group.add(MoveFar, tr("Move the corner by 100 pixels"), Key::getArrows(Qt::ControlModifier));
            group.add(SetCorner, tr("Set the corner"), enter + QList<QKeySequence>{ QKeySequence(Qt::Key_Space) });
            group.add(PreviousStep, tr("Return to the previous corner"), { QKeySequence(Qt::Key_Backspace) });
            return group;
        }

        case Part::EditBox:
        {
            PDFAppToolKeyGroup group(tr("Changing the box of a word"), pageNote, Place::Canvas);
            group.add(Move, tr("Move the box by 1 pixel"), Key::getArrows());
            group.add(MoveMore, tr("Move the box by 10 pixels"), Key::getArrows(Qt::ShiftModifier));
            group.add(Resize, tr("Change the size by 1 pixel"), Key::getArrows(Qt::ControlModifier));
            group.add(ResizeMore, tr("Change the size by 10 pixels"), Key::getArrows(Qt::ControlModifier | Qt::ShiftModifier));
            group.add(Finish, tr("Finish"), enter);
            return group;
        }

        case Part::Perspective:
        {
            PDFAppToolKeyGroup group(tr("Setting the corners"), pageNote, Place::Canvas);
            group.add(Move, tr("Move the corner by 1 pixel"), Key::getArrows());
            group.add(MoveMore, tr("Move the corner by 10 pixels"), Key::getArrows(Qt::ShiftModifier));
            group.add(NextCorner, tr("Next corner"), { QKeySequence(Qt::Key_Tab) });
            group.add(PreviousCorner, tr("Previous corner"), { QKeySequence(Qt::SHIFT | Qt::Key_Tab) });
            group.add(Finish, tr("Confirm the corners"), enter);
            return group;
        }

        case Part::Review:
        {
            PDFAppToolKeyGroup group(tr("In the tab Review"), tr("Click a word in the list first"), Place::Part);
            group.add(ConfirmWord, tr("Confirm and Next"), enter);
            group.add(PreviousWord, tr("Previous"), { QKeySequence(Qt::SHIFT | Qt::Key_Return), QKeySequence(Qt::SHIFT | Qt::Key_Enter) });
            group.add(SkipWord, tr("Skip"), { QKeySequence(Qt::CTRL | Qt::Key_Right) });
            group.add(NotText, tr("Not Text"), { QKeySequence(Qt::CTRL | Qt::Key_Delete) });
            group.add(FocusText, tr("Go to the field Text"), { QKeySequence(Qt::Key_F2) });
            group.add(OpenMore, tr("Open the menu More"), { QKeySequence(Qt::ALT | Qt::Key_M) });
            return group;
        }

        case Part::PageList:
        {
            PDFAppToolKeyGroup group(tr("In the list of the pages"), tr("Click a page in the list first"), Place::Part);
            group.add(CheckPages, tr("Check or uncheck the selected pages"), { QKeySequence(Qt::Key_Space) });
            group.add(SelectPages, tr("Select all the pages"), { QKeySequence(QKeySequence::SelectAll) });
            return group;
        }

        case Part::Languages:
        {
            PDFAppToolKeyGroup group(tr("In the list of the languages"), tr("Open the languages in the toolbar first"), Place::Part);
            group.add(MoveLanguage, tr("Move the checked language up or down"), Key::getVerticalArrows(Qt::AltModifier));
            return group;
        }

        case Part::PreparePage:
        {
            PDFAppToolKeyGroup group(tr("On the page"), pageNote, Place::Canvas);
            group.add(ZoomIn, tr("Zoom in"), { QKeySequence(Qt::Key_Plus) });
            group.add(ZoomOut, tr("Zoom out"), { QKeySequence(Qt::Key_Minus) });
            group.add(FitPage, tr("Fit the page"), { QKeySequence(Qt::Key_0) });
            group.add(Turn, tr("Turn the page by 0.05°"), { QKeySequence(Qt::Key_BracketLeft), QKeySequence(Qt::Key_BracketRight) });
            group.add(TurnMore, tr("Turn the page by 0.5°"), { QKeySequence(Qt::SHIFT | Qt::Key_BracketLeft), QKeySequence(Qt::SHIFT | Qt::Key_BracketRight) });
            group.add(Move, tr("Move the manual crop by 1 pt"), Key::getArrows());
            group.add(Resize, tr("Change the size of the manual crop"), Key::getArrows(Qt::ShiftModifier));
            return group;
        }

        case Part::PrepareTable:
        {
            PDFAppToolKeyGroup group(tr("In the table"), tr("Click a row first"), Place::Part);
            group.add(EditSkew, tr("Change the applied skew"), { QKeySequence(Qt::Key_F2) });
            group.add(SortColumn, tr("Sort by another column"), Key::getHorizontalArrows(Qt::ControlModifier));
            group.add(SortAscending, tr("Sort in ascending order"), { QKeySequence(Qt::CTRL | Qt::Key_Up) });
            group.add(SortDescending, tr("Sort in descending order"), { QKeySequence(Qt::CTRL | Qt::Key_Down) });
            return group;
        }

        case Part::PrepareList:
        {
            PDFAppToolKeyGroup group(tr("In the list of the pages"), tr("Click a page in the list first"), Place::Part);
            group.add(CheckPages, tr("Check or uncheck the page"), { QKeySequence(Qt::Key_Space) });
            return group;
        }
    }
    return PDFAppToolKeyGroup();
}

std::optional<PDFAppOcrKeys::KeyId> PDFAppOcrKeys::findKey(Part part, const QKeyEvent* event)
{
    if (!event)
    {
        return std::nullopt;
    }

    const PDFAppToolKeyGroup group = getKeyGroup(part);
    const PDFAppToolKey* key = group.findKey(event);
    return key ? std::make_optional(KeyId(key->id)) : std::nullopt;
}

}   // namespace pdf
