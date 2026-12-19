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

#ifndef PDFAPPOCRUNDO_H
#define PDFAPPOCRUNDO_H

#include "pdfappglobal.h"
#include "pdfapptoolundotarget.h"

#include <QPointer>
#include <QString>

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFAppToolGUIOcr;
class PDFOCRDocumentState;

/// UNDO AND REDO OF RECOGNIZE TEXT (stage O3): the commands Undo and Redo of the application, their keys
/// and the buttons of the toolbar act on the history of the session of the tool (the corrections of the
/// review, the regions) - never on the document (PDFDocumentToolGUI::getOwnUndoTarget).
///
/// The one way is PDFOCRReviewEdits::undo / redo (pdfocrreviewedits.h): a command is ENABLED when its
/// guard is done or when the step is outdated (isStepOutdated - the press drops the step and says so);
/// every other refusal disables it. A press, which is refused, shows the reason as a transient message
/// of the host (getLastRefusal) - nothing is refused silently.
///
/// A child of the GUI of the tool, made when the shell asks for it (before the workspace exists): it
/// reads the workspace of the GUI at every call. The workspace, its state and its session are foreign
/// senders (PDFDeferredDeletion::connect). undoStateChanged follows changed() of the workspace (the
/// phase, the pages in work, a change of a page) and undoRedoChanged of the session. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrUndoTarget : public PDFAppToolUndoTarget
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolUndoTarget;

public:
    explicit PDFAppOcrUndoTarget(PDFAppToolGUIOcr* gui);
    virtual ~PDFAppOcrUndoTarget() override;

    virtual bool canUndo() const override;
    virtual bool canRedo() const override;
    virtual void undo() override;
    virtual void redo() override;
    virtual QString getUndoText() const override;
    virtual QString getRedoText() const override;

    /// Follows the workspace of the GUI (called by the GUI once it exists)
    void setWorkspace(PDFAppOcrWorkspace* workspace);

    /// The reason of the last refused press (shown as a transient message)
    const QString& getLastRefusal() const { return m_lastRefusal; }

private:
    void onStateChanged();

    /// The state of the workspace while it lives (nullptr after its end)
    PDFOCRDocumentState* getState() const;

    /// Undo (\p isUndo) or Redo; a refusal is shown
    void apply(bool isUndo);

    QPointer<PDFAppToolGUIOcr> m_gui;
    QPointer<PDFAppOcrWorkspace> m_workspace;
    QString m_lastRefusal;
};

}   // namespace pdf

#endif // PDFAPPOCRUNDO_H
