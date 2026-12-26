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

#ifndef PDFOCRENVIRONMENT_H
#define PDFOCRENVIRONMENT_H

#include "pdfglobal.h"
#include "pdfcms.h"
#include "pdfdocument.h"
#include "pdfmeshqualitysettings.h"
#include "pdfocrpagepreparer.h"
#include "pdfoptionalcontent.h"

#include <map>
#include <memory>

namespace pdf
{

class PDFFontCache;
class PDFICCProfileCache;
class PDFOCRJobController;

/// What the environment of a held revision is made of (plain values of the tab at the moment
/// the tool takes the revision)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRRevisionSettings
{
    /// The revision. The pointer shares the ownership: the document lives as long as the environment.
    PDFDocumentPointer document;

    /// The states of the layers of the view of the tab at the start (a copy, IMAGE-03); a group
    /// the map does not name keeps the state of the default configuration of the document
    std::map<PDFObjectReference, OCState> optionalContentStates;

    /// The color management: the immutable object the tab renders with now (shared ownership -
    /// the copy of the tool; a change of the settings of the tab makes a new object for the tab
    /// and leaves this one as it is). Null = the generic conversion (PDFCMSGeneric).
    PDFCMSPointer cms;

    PDFMeshQualitySettings meshQualitySettings;
    RendererEngine rendererEngine = RendererEngine::QPainter;
};

/// THE HELD REVISION OF A DOCUMENT WITH ITS OWN RENDERING ENVIRONMENT (requirement W11, finding
/// T1 / T2 of the inventory): the document of the tab at one moment and everything the analysis,
/// the rasterization and the recognition of its pages read - a font cache, an ICC profile cache
/// and the optional content activity of this environment alone, the mesh settings and the color
/// management. NEVER the caches of the tab: the tab binds its caches to every new revision
/// (PDFFontCache::setDocument), which would change them under the workers of an older one.
///
/// Ownership: std::shared_ptr<const PDFOCRRevisionEnvironment>. Everybody, who works on the
/// revision, holds one: the state of the document (PDFOCRDocumentState), every work of a
/// PDFOCRTaskRunner (captured by value), every job of the runtime (PDFOCRRuntime keeps it until
/// the last worker of the job has ended). So the environment outlives the tab, the page of the
/// tool and a new revision of the tab for as long as a worker uses it, and nobody waits for that.
///
/// Immutable after create(): the getters return the same objects for its whole life; the caches
/// fill themselves under their own locks (they are made for the workers of the renderer). The
/// font cache keeps its fonts while a WORK reads it: every work over the caches (a job of the
/// runtime for its whole run, a page of the page pass, an image of the canvas) holds a
/// PDFOCRFontCacheGuard of its own; when the last guard goes, the cache shrinks to its limits. A
/// new revision of the tab gets a NEW environment - nothing of an old one is rebound.
///
/// Threads: create() in the thread of the caller (the GUI thread: it reads the document once to
/// build the optional content activity); the getters and createPreparer from any thread. THE LAST
/// REFERENCE MAY BE DROPPED IN ANY THREAD - a work of a PDFOCRTaskRunner destroys its captured
/// data in the worker - and nothing is handed back: what dies then is plain data or guarded by
/// its own lock (the document, the CMS, the caches) and the optional content activity, a QObject
/// of the creating thread without a parent, a connection, a timer or a posted event (nothing ever
/// sends it one: it is const for everybody but create()), so its destruction in the worker runs
/// no code of another thread. A part, which connects to it or posts to it, breaks this rule.
///
/// Budget: create() costs the optional content properties of the document (bounded by the
/// catalog, as every open of the document), no page is read. Without a guard the font cache holds
/// at most DEFAULT_FONT_CACHE_LIMIT fonts and DEFAULT_REALIZED_FONT_CACHE_LIMIT realized fonts;
/// while guards live, also what their works have used since the first of them came.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRevisionEnvironment
{
public:
    ~PDFOCRRevisionEnvironment();

    PDFOCRRevisionEnvironment(const PDFOCRRevisionEnvironment&) = delete;
    PDFOCRRevisionEnvironment& operator=(const PDFOCRRevisionEnvironment&) = delete;

    /// Creates the environment of the revision. \returns nullptr, when the settings have no document.
    static std::shared_ptr<const PDFOCRRevisionEnvironment> create(const PDFOCRRevisionSettings& settings);

    /// The revision (never null)
    const PDFDocumentPointer& getDocumentPointer() const { return m_document; }
    const PDFDocument* getDocument() const { return m_document.data(); }

    /// The number of the pages of the revision
    PDFInteger getPageCount() const;

    const PDFFontCache* getFontCache() const { return m_fontCache.get(); }
    const PDFICCProfileCache* getICCProfileCache() const { return m_iccProfileCache.get(); }
    const PDFCMS* getCMS() const { return m_cms.data(); }
    const PDFOptionalContentActivity* getOptionalContentActivity() const { return m_optionalContentActivity.get(); }
    const PDFMeshQualitySettings* getMeshQualitySettings() const { return &m_meshQualitySettings; }
    RendererEngine getRendererEngine() const { return m_rendererEngine; }

    /// A preparer of the pages of the revision over this environment; valid while the caller
    /// holds the environment
    PDFOCRPagePreparer createPreparer() const;

    /// Gives the environment to a job controller, which is not running (PDFOCRJobController::
    /// setEnvironment). The caller keeps the environment alive until the job has ended (the
    /// runtime does).
    void applyTo(PDFOCRJobController* controller) const;

private:
    friend class PDFOCRFontCacheGuard;

    PDFOCRRevisionEnvironment();

    PDFDocumentPointer m_document;
    PDFCMSPointer m_cms;
    PDFMeshQualitySettings m_meshQualitySettings;
    RendererEngine m_rendererEngine = RendererEngine::QPainter;
    std::unique_ptr<PDFOptionalContentActivity> m_optionalContentActivity;
    std::unique_ptr<PDFFontCache> m_fontCache;
    std::unique_ptr<PDFICCProfileCache> m_iccProfileCache;
};

using PDFOCRRevisionEnvironmentPointer = std::shared_ptr<const PDFOCRRevisionEnvironment>;

/// THE GUARD OF ONE WORK over the caches of an environment: while it lives, the font cache keeps
/// every font (a font in use is never dropped under a worker); its destruction lets the cache
/// shrink to its limits when no other guard lives. Each work makes its own guard (the guard is its
/// own source of PDFFontCache::setCacheShrinkEnabled, two guards never cancel each other) and
/// keeps the environment alive longer than the guard. Any thread; not copyable.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRFontCacheGuard
{
public:
    explicit PDFOCRFontCacheGuard(const PDFOCRRevisionEnvironment* environment);
    ~PDFOCRFontCacheGuard();

    PDFOCRFontCacheGuard(const PDFOCRFontCacheGuard&) = delete;
    PDFOCRFontCacheGuard& operator=(const PDFOCRFontCacheGuard&) = delete;

private:
    PDFFontCache* m_fontCache = nullptr;
};

}   // namespace pdf

#endif // PDFOCRENVIRONMENT_H
