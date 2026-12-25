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

#ifndef PDFAPPTOOLOWNTABQUESTION_H
#define PDFAPPTOOLOWNTABQUESTION_H

#include "pdfappglobal.h"
#include "pdfdocumenttoolgui.h"

namespace pdf
{

/// The question of the own tab of a tool before its tool closes with work of the user (K16; owner 2026-11-20,
/// decision 5 of P2ESCFIX): the pattern of the questions of a tool in the tab of a document (435:10500: Keep as the
/// Primary button, Discard with the icon trash), "Discard the list of 4 files?" with "Keep Merging" and "Discard
/// List". A GUI of a tool with its own tab implements it beside PDFDocumentToolGUI; PDFAppToolTabPage asks it,
/// while PDFAppToolTab::getLossText is not empty (the close of the tab, the quit, another route of the tab).
/// The texts are made by PDFAppToolTabPage::createListCloseQuestion / createChoiceCloseQuestion.
///
/// A question with a third choice (PDFAppToolCloseQuestion::actionText, Scan to PDF "Save as PDF…"): the choice is the
/// Primary button, Keep stands leading. The contract is the one of a tool in the tab of a document:
///  - PDFDocumentToolGUI::applyCloseQuestionAction starts it. true = the work is kept already, the tab closes; false =
///    it is not (yet), then askIncompleteClose is asked;
///  - askIncompleteClose returns the open dialog, which stands while the work is saved (Recognize Text "Saving…"), or
///    nullptr = nothing is saved, the tool stays (the GUI has said why). The leave waits for the dialog;
///  - saved: the GUI has no loss any more (PDFDocumentToolGUI::getOwnTabLossText is empty), closes the dialog and calls
///    PDFDocumentToolShell::closeAfterQuestion as its last call: the leave goes on. Without a leave, which waits (it
///    was canceled meanwhile), the same call closes the tab.
///  - failed or canceled: the dialog is closed without that call: the leave is refused, the tool stays with its work.
/// The choice is applied at once, not at the end of the leave: the tab goes with it. A quit canceled by a later
/// question of another tab closes this tab all the same, as every closing answer (owner 2026-11-24) - its work is saved.
class IPDFAppToolOwnTabQuestion
{
public:
    virtual ~IPDFAppToolOwnTabQuestion() = default;

    /// \param isTabClosing true = the tab closes (the close of the tab, of the window); false = only the tool
    ///        closes, the tab shows another page (another route: "Closing the tool removes …", no wording of the tab)
    virtual PDFAppToolCloseQuestion getOwnTabCloseQuestion(bool isTabClosing) const = 0;
};

}   // namespace pdf

#endif // PDFAPPTOOLOWNTABQUESTION_H
