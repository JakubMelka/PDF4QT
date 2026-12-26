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

#ifndef PDFAPPSCANEDITS_H
#define PDFAPPSCANEDITS_H

#include "pdfappglobal.h"
#include "pdfapptoolkeys.h"
#include "pdfappscanworkspace.h"

#include <QObject>
#include <QPointer>

#include <set>
#include <vector>

namespace pdf
{

/// THE COMMANDS OF THE PAGES of Scan to PDF (package S4): the bar above the page (the canvas of package S5), the menu and
/// the keys of the list call them here, none of them changes the pages itself. A child of the GUI of the tool; the
/// parts hold it by QPointer.
///
/// A command makes a new list of PDFAppScanWorkspace::getPages and gives it to commitPages with the text of its step of
/// Undo; it acts on the selected pages. It has no signal: what is enabled changes with stateChanged, pagesChanged and
/// selectionChanged of the workspace.
///
/// While the tool scans, while the PDF is made and while its result is decided no command changes a page; the selection
/// (SelectAll) works.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanEdits : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    enum class Command
    {
        TurnLeft,
        TurnRight,
        Replace,            ///< The current page by a new scan (PDFAppScanWorkspace::startReplacement)
        Remove,
        RemoveBlankPages,   ///< Every page of PDFScannedPage::isBlank (QS.6)
        MoveBackward,       ///< The selected pages one place to the beginning
        MoveForward,
        SelectAll
    };

    explicit PDFAppScanEdits(PDFAppScanWorkspace* workspace, QObject* parent);
    virtual ~PDFAppScanEdits() override;

    bool isEnabled(Command command) const { return getRefusalReason(command).isEmpty(); }

    /// Why the command does nothing now, translated ("Scan a page first"); empty = it is enabled
    QString getRefusalReason(Command command) const;

    /// Executes the command (the last call of the caller: slots of the workspace run). \returns it was executed
    bool execute(Command command);

    /// Moves the pages before the page of the index \p targetIndex of the present list (the count = the end): a drag of
    /// the list. The moved pages keep their order. \returns the order has changed
    bool movePages(const std::set<quint64>& pageIds, int targetIndex);

    /// Number of the blank pages ("Remove Blank Pages (3)")
    int getBlankPageCount() const;

    /// The page the scanner is replacing now (Command::Replace), 0 = none
    quint64 getReplacedPageId() const { return m_workspace ? m_workspace->getReplacedPageId() : 0; }

    /// The keys of the list for the dialog Keyboard shortcuts (PDFDocumentToolGUI::getKeyGroups); the list reads the
    /// same group in its key handler (its ids are the values of Command, -1 = a key of the list view of Qt)
    std::vector<PDFAppToolKeyGroup> getKeyGroups() const;

private:
    bool removePages(const std::set<quint64>& pageIds, const QString& stepText);
    bool turnPages(bool isRight);
    bool replacePage();

    /// The present pages with the selected ones moved by one place; a page at the edge stays, the gaps between the
    /// selected pages are kept
    std::vector<PDFAppScanPageItem> getMovedPages(bool isForward) const;

    QPointer<PDFAppScanWorkspace> m_workspace;
};

}   // namespace pdf

#endif // PDFAPPSCANEDITS_H
