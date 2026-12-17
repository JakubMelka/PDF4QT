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

#include "pdfappocrcanvas.h"
#include "pdfappocrworkspace.h"

#include <QContextMenuEvent>

#include <iterator>

namespace pdf
{

PDFAppOcrCanvasHitProvider::~PDFAppOcrCanvasHitProvider() = default;

PDFAppOcrCanvasMode::~PDFAppOcrCanvasMode() = default;

PDFAppOcrAccessibleSource::~PDFAppOcrAccessibleSource() = default;

// -------------------------------------------------------------------------
// PDFAppOcrCanvasArbiter
// -------------------------------------------------------------------------

PDFAppOcrCanvasArbiter::PDFAppOcrCanvasArbiter(QObject* parent) :
    QObject(parent)
{

}

PDFAppOcrCanvasArbiter::~PDFAppOcrCanvasArbiter()
{
    // The modes and the providers may be gone already: nothing of them is called (the rule of the
    // two sides; they find the arbiter gone by their QPointer)
    m_activeMode = nullptr;
    m_hitProviders.clear();
}

bool PDFAppOcrCanvasArbiter::setActiveMode(PDFAppOcrCanvasMode* mode)
{
    if (m_activeMode == mode)
    {
        return true;
    }

    // One active mode: the old one ends before the new one starts
    if (PDFAppOcrCanvasMode* oldMode = m_activeMode)
    {
        m_activeMode = nullptr;
        oldMode->deactivate();
    }

    m_activeMode = mode;
    if (mode)
    {
        mode->activate();
    }

    Q_EMIT activeModeChanged();
    return true;
}

void PDFAppOcrCanvasArbiter::removeMode(PDFAppOcrCanvasMode* mode)
{
    if (mode && m_activeMode == mode)
    {
        m_activeMode = nullptr;
        Q_EMIT activeModeChanged();
    }
}

void PDFAppOcrCanvasArbiter::setHitProvider(PDFAppOcrHitKind kind, PDFAppOcrCanvasHitProvider* provider)
{
    if (kind == PDFAppOcrHitKind::None)
    {
        return;
    }

    if (provider)
    {
        m_hitProviders[kind] = provider;
    }
    else
    {
        m_hitProviders.erase(kind);
    }
}

void PDFAppOcrCanvasArbiter::removeHitProvider(PDFAppOcrCanvasHitProvider* provider)
{
    // Bounded by the kinds
    for (auto it = m_hitProviders.begin(); it != m_hitProviders.end();)
    {
        it = it->second == provider ? m_hitProviders.erase(it) : std::next(it);
    }
}

PDFAppOcrCanvasHit PDFAppOcrCanvasArbiter::hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    // THE order of the canvas: a handle, then a word, then a region, then the page
    for (const PDFAppOcrHitKind kind : { PDFAppOcrHitKind::Handle, PDFAppOcrHitKind::Word, PDFAppOcrHitKind::Region })
    {
        auto it = m_hitProviders.find(kind);
        if (it == m_hitProviders.end())
        {
            continue;
        }

        const PDFAppOcrCanvasHit hit = it->second->hitTest(pageIndex, pagePoint);
        if (hit.kind == kind)
        {
            return hit;
        }
    }

    PDFAppOcrCanvasHit page;
    page.pageIndex = pageIndex;
    return page;
}

bool PDFAppOcrCanvasArbiter::handleEscape()
{
    if (!m_activeMode)
    {
        return false;
    }

    setActiveMode(nullptr);
    return true;
}

QString PDFAppOcrCanvasArbiter::getEscapeHint() const
{
    return m_activeMode ? m_activeMode->getHint() : QString();
}

PDFAppOcrMenuPoint PDFAppOcrCanvasArbiter::getMenuPoint(const PDFAppOcrCanvasHit& hit)
{
    switch (hit.kind)
    {
        case PDFAppOcrHitKind::Region:
            return PDFAppOcrMenuPoint::Region;

        case PDFAppOcrHitKind::Word:
            return PDFAppOcrMenuPoint::More;

        case PDFAppOcrHitKind::Handle:
        case PDFAppOcrHitKind::None:
            break;
    }

    // A handle has no menu of its own: the page under it
    return PDFAppOcrMenuPoint::PageRow;
}

PDFAppOcrMenuTarget PDFAppOcrCanvasArbiter::createMenuTarget(const PDFAppOcrCanvasHit& hit)
{
    PDFAppOcrMenuTarget target;
    target.pageIndex = hit.pageIndex;
    if (hit.kind == PDFAppOcrHitKind::Word)
    {
        target.wordId = hit.id;
    }
    else if (hit.kind == PDFAppOcrHitKind::Region)
    {
        target.regionId = hit.id;
    }
    return target;
}

// -------------------------------------------------------------------------
// PDFAppOcrCanvasPart
// -------------------------------------------------------------------------

PDFAppOcrCanvasPart::PDFAppOcrCanvasPart(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrCanvas"));
    setAccessibleName(tr("Page"));

    // Stage O1: the zone is empty. Stage O2 (the canvas package) draws the page here (PDFOCRCanvasImages) and
    // follows PDFAppOcrWorkspace::currentPageChanged (by PDFDeferredDeletion::connect: the workspace is a child
    // of the GUI of the tool, not of this part).
}

PDFAppOcrCanvasPart::~PDFAppOcrCanvasPart()
{

}

void PDFAppOcrCanvasPart::registerPart()
{
    // Stage O2 (the canvas package): PDFAppOcrFeatures::setBuilt(CanvasImages / ViewMenu)
}

void PDFAppOcrCanvasPart::contextMenuEvent(QContextMenuEvent* event)
{
    if (m_workspace)
    {
        // Stage O2 maps the position to the page; until then the menu is the one of the shown page
        PDFAppOcrCanvasHit hit;
        hit.pageIndex = m_workspace->getCurrentPage();
        m_workspace->openMenu(PDFAppOcrCanvasArbiter::getMenuPoint(hit), PDFAppOcrCanvasArbiter::createMenuTarget(hit), event->globalPos(), this);
    }
    event->accept();
}

}   // namespace pdf

#include "moc_pdfappocrcanvas.cpp"
