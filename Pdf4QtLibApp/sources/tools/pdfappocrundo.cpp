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

#include "pdfappocrundo.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolhost.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"

namespace pdf
{

PDFAppOcrUndoTarget::PDFAppOcrUndoTarget(PDFAppToolGUIOcr* gui) :
    BaseClass(gui),
    m_gui(gui)
{
    setObjectName(QStringLiteral("ocrUndoTarget"));
}

PDFAppOcrUndoTarget::~PDFAppOcrUndoTarget()
{

}

void PDFAppOcrUndoTarget::setWorkspace(PDFAppOcrWorkspace* workspace)
{
    if (m_workspace.data() == workspace || !workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The workspace and the session are not in the subtree of the target (the workspace is its sibling)
    m_workspace = workspace;
    PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrUndoTarget::onStateChanged);
    if (PDFOCRDocumentState* state = workspace->getState())
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::undoRedoChanged, this, &PDFAppOcrUndoTarget::onStateChanged);
        PDFDeferredDeletion::connect(state->getSession(), &PDFOCRSession::undoRedoChanged, this, &PDFAppOcrUndoTarget::onStateChanged);
    }
    onStateChanged();
}

PDFOCRDocumentState* PDFAppOcrUndoTarget::getState() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() && !PDFDeferredDeletion::isRetired(this) ? workspace->getState() : nullptr;
}

bool PDFAppOcrUndoTarget::canUndo() const
{
    // Enabled for an outdated step too: its press drops it and says so (pdfocrreviewedits.h)
    PDFOCRDocumentState* state = getState();
    if (!state)
    {
        return false;
    }
    const PDFOCRReviewEdits edits(state);
    return edits.getUndoGuard().isDone() || edits.isStepOutdated(true);
}

bool PDFAppOcrUndoTarget::canRedo() const
{
    PDFOCRDocumentState* state = getState();
    if (!state)
    {
        return false;
    }
    const PDFOCRReviewEdits edits(state);
    return edits.getRedoGuard().isDone() || edits.isStepOutdated(false);
}

void PDFAppOcrUndoTarget::undo()
{
    apply(true);
}

void PDFAppOcrUndoTarget::redo()
{
    apply(false);
}

QString PDFAppOcrUndoTarget::getUndoText() const
{
    const PDFOCRDocumentState* state = getState();
    return state ? state->getSession()->getUndoText() : QString();
}

QString PDFAppOcrUndoTarget::getRedoText() const
{
    const PDFOCRDocumentState* state = getState();
    return state ? state->getSession()->getRedoText() : QString();
}

void PDFAppOcrUndoTarget::apply(bool isUndo)
{
    PDFOCRDocumentState* state = getState();
    if (!state)
    {
        return;
    }

    // The one way of the edits (its slots run: the cursor, the panel, the canvas follow the state)
    QPointer<PDFAppOcrUndoTarget> self(this);
    PDFOCRReviewEdits edits(state);
    const PDFOCRPartOutcome outcome = isUndo ? edits.undo() : edits.redo();
    if (!self || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (outcome.isDone())
    {
        m_lastRefusal.clear();
        return;
    }

    // A refusal is shown with its reason (a dropped outdated step says so); the last call
    m_lastRefusal = outcome.reason;
    PDFAppToolGUIOcr* gui = m_gui.data();
    PDFAppToolHost* host = gui && !PDFDeferredDeletion::isRetired(gui) ? gui->getHost() : nullptr;
    if (host && !m_lastRefusal.isEmpty())
    {
        host->showTransientMessage(m_lastRefusal);
    }
}

void PDFAppOcrUndoTarget::onStateChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT undoStateChanged();
    }
}

}   // namespace pdf

#include "moc_pdfappocrundo.cpp"
