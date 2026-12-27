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

#ifndef PDFAPPDOCUMENTCANVASKEYS_H
#define PDFAPPDOCUMENTCANVASKEYS_H

#include "pdfappglobal.h"
#include "pdfapptoolkeys.h"

#include <QCoreApplication>

#include <vector>

namespace pdf
{

class PDFAppDocumentView;
class PDFWidgetTool;

/// The fixed keys, which the page of a document takes now besides the shortcuts of the commands (the dialog Keyboard
/// shortcuts): with a selected annotation the arrows move it, Alt + Left / Right choose a point of a line; an active
/// pointer mode or a drawing tool has Enter and the keys of its cross; Esc ends what is in progress; the full screen
/// turns the pages by more keys. The handlers are PDFWidgetAnnotationManager::keyPressEvent, the tools of PDFToolManager
/// and PDFAppDocumentView::keyPressEvent.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentCanvasKeys
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppDocumentCanvasKeys)

public:
    PDFAppDocumentCanvasKeys() = delete;

    /// The groups of the current state of the view, empty = the page takes only the shortcuts of the commands (also
    /// while a tool of the application is open: the tool lists its keys itself). The place of the groups is Canvas:
    /// a command with the same key does not get it. No side effects. GUI thread.
    static std::vector<PDFAppToolKeyGroup> getKeyGroups(const PDFAppDocumentView* view);

    /// Ids of the keys: a key, which the page claims before the shortcuts, and a key, which a shortcut of the user
    /// takes away (it comes to the page only when no command has it); the keys of the presentation are such keys too
    enum KeyId
    {
        KeyClaimed,
        KeyFree,
        KeyNextPage,
        KeyPreviousPage,
        KeyFirstPage,
        KeyLastPage
    };

    /// The keys, which turn the pages in the full screen: the handler (PDFAppDocumentView::keyPressEvent) reads them
    /// and the list of getKeyGroups shows those, which nothing else has now
    static PDFAppToolKeyGroup getPresentationKeys();

private:
    static PDFAppToolKeyGroup getSelectionGroup(const PDFAppDocumentView* view, bool isToolActive);
    static PDFAppToolKeyGroup getActiveToolGroup(const PDFAppDocumentView* view, const PDFWidgetTool* tool);

    /// Removes the free keys, which a command of the window or of the page has now
    static void removeTakenKeys(const PDFAppDocumentView* view, std::vector<PDFAppToolKeyGroup>& groups);
    static bool isWithoutSequence(const PDFAppToolKey& key);
};

}   // namespace pdf

#endif // PDFAPPDOCUMENTCANVASKEYS_H
