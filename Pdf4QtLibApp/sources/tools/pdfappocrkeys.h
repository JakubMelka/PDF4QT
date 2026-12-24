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

#ifndef PDFAPPOCRKEYS_H
#define PDFAPPOCRKEYS_H

#include "pdfappglobal.h"
#include "pdfapptoolkeys.h"

#include <QCoreApplication>

#include <optional>

class QKeyEvent;

namespace pdf
{

/// THE FIXED KEYS OF RECOGNIZE TEXT AND PREPARE SCANNED PAGES: one table for the handlers of the
/// parts (findKey) and for the dialog Keyboard shortcuts (getKeyGroup; the GUI of the tool adds the
/// state of its keys, PDFDocumentToolGUI::getKeyGroups). A key of a part is changed here only.
///
/// Not here are the keys of a dialog of its own (the preview of the compression, the language
/// manager) and the keys of every field and list (Enter, the arrows) - the gate
/// UnitTests/tool_keys.py says why for each of them.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrKeys
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrKeys)

public:
    PDFAppOcrKeys() = delete;

    /// The part which has the keyboard focus, or the mode of the canvas which takes the keys first
    enum class Part
    {
        Page,           ///< The page of Recognize Text (PDFAppOcrCanvasPart with the words and the regions)
        RegionDraw,     ///< The mode Add region of the page, drawn by the keyboard
        EditBox,        ///< The mode Edit box of the page
        Perspective,    ///< The mode of the four corners of the page
        Review,         ///< The tab Review: the list of the words and the field Text
        PageList,       ///< The list of the pages of Recognize Text
        Languages,      ///< The list of the languages (a panel of the toolbar)
        PreparePage,    ///< The page of Prepare Scanned Pages
        PrepareTable,   ///< The table of Prepare Scanned Pages
        PrepareList     ///< The list of the pages of Prepare Scanned Pages
    };

    enum KeyId
    {
        ZoomIn,
        ZoomOut,
        FitPage,
        OpenWord,
        NextRegion,
        PreviousRegion,
        RemoveRegion,

        // An object or a corner moved by the arrows: by a step, a larger one, the largest one
        Move,
        MoveMore,
        MoveFar,
        Resize,
        ResizeMore,

        SetCorner,
        PreviousStep,
        NextCorner,
        PreviousCorner,
        Finish,

        ConfirmWord,
        PreviousWord,
        SkipWord,
        NotText,
        FocusText,
        OpenMore,

        CheckPages,
        SelectPages,
        MoveLanguage,

        Turn,
        TurnMore,
        EditSkew,
        SortColumn,
        SortAscending,
        SortDescending
    };

    static PDFAppToolKeyGroup getKeyGroup(Part part);

    /// The key of the part pressed by the event (the keypad is no other key); std::nullopt = none of them
    static std::optional<KeyId> findKey(Part part, const QKeyEvent* event);
};

}   // namespace pdf

#endif // PDFAPPOCRKEYS_H
