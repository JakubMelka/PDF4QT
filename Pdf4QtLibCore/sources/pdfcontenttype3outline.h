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

#ifndef PDFCONTENTTYPE3OUTLINE_H
#define PDFCONTENTTYPE3OUTLINE_H

#include "pdffont.h"
#include "pdfobject.h"

#include <QTransform>

#include <memory>
#include <optional>

namespace pdf
{
class PDFCMS;
class PDFDocument;
class PDFPage;
class PDFContentType3OutlineProcessor;

// Edit Content, stage E2, fix package FX11 (GUI_overhaul/phase2_briefs/pe2_fixes.md): the outline of a
// glyph of a Type 3 font of the document, collected from its glyph procedure (ISO 32000-2, 9.6.4), so
// the canvas of the tool draws the glyph instead of its advance cell. Internal to the library
// (PDFContentDisplay::getText and its boxes use it); nothing of it is exported.
//
// What a procedure gives:
//  - The procedure runs in the processor of the library (PDFPageContentProcessor; no second parser):
//    /CharProcs of the code (PDFType3Font::getContentStream), the resources of the font, else those of
//    the content, which shows the text (9.6.4 d with NOTES.txt 7.8.3; the display passes the resources
//    of the container), the CTM of the procedure starts as the identity - the outline is in the glyph
//    space of the font, before /FontMatrix. The display maps it by /FontMatrix x |Tfs|
//    (getGlyphToDisplay, the same function as for the fallback fonts of the session; the sign of
//    Tfs, Th and the rise are in PDFContentDisplayGlyph::matrix).
//  - Filled paths (f, F, f*, B, B*, b, b*) under the matrices of cm, q, Q and the /Matrix of a form,
//    with their fill rule; stroked paths (S, s and the stroke of B, B*, b, b*) by the outline of the
//    stroke - the line width, the cap, the join, the miter limit and the dash of the state of the
//    procedure (QPainterPathStroker, as the processor strokes a path with a pattern); an image mask
//    (/ImageMask true, an XObject or an inline image; the bitmap fonts of TeX) by the runs of its
//    painted samples - /Decode respected by the decoding of the processor (PDFImage::getImage) -, each
//    run a rectangle of the unit square under the CTM, equal runs of consecutive rows joined.
//  - One painted shape: the outline is the shape with its own fill rule (the even-odd rule is kept,
//    PDFGlyphOutline keeps the rule of its path). More shapes or a stroke: the union of all of them by
//    the path clipper of Qt (QPainterPath::united), which flattens the curves; the union is made in a
//    space scaled to 1024 units for the larger side of the glyph, so a curve has up to 64 segments
//    there. The result of the union is filled by the even-odd rule (the clipper gives contours, which
//    do not cross).
//  - Do of a form is followed under its /Matrix: one visited set of the form references for the whole
//    glyph (a form met a second time - also a form, which contains itself - gives the cell) and at most
//    MAXIMUM_FORM_DEPTH levels of forms.
//  - Clipping (W, W*, the /BBox of a form): a clip in effect, which contains the box of every shape
//    painted under it, changes nothing and is kept out of the outline (exact); a clip, which would cut
//    a shape, gives the cell (an intersection would be flattened and is not done).
//
// Uncolored only (9.6.4, Table 111): a glyph of d1 is a shape - its color operators are ignored (the
// processor runs the procedure under PDFUncoloredTilingPatternGuard), as the standard says, so is
// the transparency of gs; it is drawn in the fill color of the text. A glyph of d0 (or of a procedure
// without d0 and d1) is uncolored only without CS, cs, SC, SCN, sc, scn, G, g, RG, rg, K, k, gs (it can
// set the transparency), sh and an image, which is no mask; with one of them it is a colored glyph
// (Status::Colored): the cell. In both, a shading (sh) and an image, which is no mask, give the cell
// (d1 must not contain an image). The stroked parts of an uncolored glyph are drawn in the fill color
// of the text too (the canvas draws one outline per glyph; the renderer strokes them in the stroke
// color).
//
// The cell (Status::Refused) also for: a code without a procedure, /FontMatrix, which cannot be
// inverted or is not finite, a text shown inside of the procedure (also a procedure, which shows its
// own font: the processor ignores the text, ISO 32000-2 is not followed into a nested glyph), a Q
// without its q inside of the content it belongs to, a line width 0 of a stroke (the thinnest line of
// the device has no outline), a clip which cuts, a form met twice or too deep, an image mask above
// MAXIMUM_MASK_SAMPLES samples, more than MAXIMUM_SHAPES shapes or MAXIMUM_OUTLINE_ELEMENTS elements of
// the outline, a number of the outline, which is not finite, an exception of the processing, more
// than MAXIMUM_GLYPH_WORK units of work of the glyph. An operator, which fails, is skipped as the
// renderer skips it (the rest of the glyph is drawn).
//
// Work: one unit per operator (also those of the forms), one per element of a painted shape and of
// each union, one per MASK_SAMPLES_PER_WORK samples of a mask. A glyph has at most
// MAXIMUM_GLYPH_WORK; the caller gives the rest of the budget of its query (Status::OverBudget, when it
// is spent first: the cell, never cached).
//
// Cache (PDFContentType3OutlineCache): one outline per (font object, document, code), process-wide
// like the counts of PDFContentDisplay::getCounts, guarded by a mutex; immutable shared data
// (std::shared_ptr<const PDFGlyphOutline>, plain data, never a QPainterPath shared by threads). A
// result, which depends on the resources of the content (a font without /Resources, whose procedure
// names a resource) or on the budget, is not cached. The font object is the key: the containers of a
// session co-own its fonts (the font cache of the session never shrinks), a new document (a new
// session) has new font objects. An entry of a font, which no longer lives (its weak pointer), is
// dropped when the cache is full, then the oldest entries go (MAXIMUM_ENTRIES, MAXIMUM_ELEMENTS).
//
// Threads: a collector is a local object of one thread (one display query); the cache is read and
// written by any thread under its mutex, the work is done outside of it.

/// The glyph of one code of a Type 3 font, as its procedure paints it
struct PDFContentType3OutlineGlyph
{
    enum class Status
    {
        Outline,        ///< \p outline is the glyph (empty: the procedure paints nothing, as the glyph of a space)
        Colored,        ///< A colored glyph (d0 with a color, gs, a shading or an image, which is no mask): the cell
        Refused,        ///< The procedure cannot be drawn by an outline (the header): the cell
        OverBudget      ///< The rest of the budget of the query is spent: the cell; never cached
    };

    Status status = Status::Refused;
    std::shared_ptr<const PDFGlyphOutline> outline;     ///< Outline: in the glyph space of the font (before /FontMatrix); else nullptr
    size_t work = 0;                                    ///< The units of work spent
    size_t elementCount = 0;                            ///< The elements of \p outline
    bool isCacheable = true;                           ///< false: the result depends on the resources of the content or on the budget
};

/// Runs the glyph procedures of Type 3 fonts and collects their outlines (the header above). A local
/// object of one thread; one processor for all glyphs of one display query.
class PDFContentType3OutlineCollector
{
public:
    /// Most units of work of one glyph
    static constexpr size_t MAXIMUM_GLYPH_WORK = 65536;

    /// Most elements of the outline of one glyph (also of one painted path before it is added)
    static constexpr size_t MAXIMUM_OUTLINE_ELEMENTS = 65536;

    /// Most painted shapes of one glyph
    static constexpr size_t MAXIMUM_SHAPES = 256;

    /// Most samples of one image mask (1024 x 1024)
    static constexpr qint64 MAXIMUM_MASK_SAMPLES = qint64(1) << 20;

    /// The samples of a mask, which make one unit of work
    static constexpr qint64 MASK_SAMPLES_PER_WORK = 256;

    /// Most levels of forms inside of a glyph procedure
    static constexpr int MAXIMUM_FORM_DEPTH = 8;

    /// The larger side of the box of the shapes in the space, in which they are united
    static constexpr PDFReal UNION_SIZE = 1024.0;

    /// \param document The document (must outlive the collector)
    /// \param page A page of the document (the processor needs one: the resources a procedure without
    ///        resources of its own inherits at last)
    explicit PDFContentType3OutlineCollector(const PDFDocument* document, const PDFPage* page);
    ~PDFContentType3OutlineCollector();

    PDFContentType3OutlineCollector(const PDFContentType3OutlineCollector&) = delete;
    PDFContentType3OutlineCollector& operator=(const PDFContentType3OutlineCollector&) = delete;

    /// Runs the procedure of \p code of \p font.
    /// \param inheritedResources The resources of a procedure of a font without /Resources (those of
    ///        the content, which shows the text); null: the page of the collector. Must live during the call.
    /// \param workLimit The rest of the budget of the query (the glyph has at most MAXIMUM_GLYPH_WORK)
    PDFContentType3OutlineGlyph collect(const PDFType3Font& font, unsigned int code, const PDFObject& inheritedResources, size_t workLimit);

    /// The glyph space of a Type 3 font -> the glyph space of PDFContentDisplayGlyph (the text space
    /// scaled by |Tfs|): /FontMatrix x |Tfs| (ISO 32000-2, 9.6.4 and 9.4.4)
    static QTransform getGlyphToDisplay(const QTransform& fontMatrix, PDFReal fontSize);

private:
    std::unique_ptr<PDFCMS> m_cms;
    std::unique_ptr<PDFContentType3OutlineProcessor> m_processor;
};

/// The process-wide cache of the outlines of the glyphs of Type 3 fonts (the header above)
class PDFContentType3OutlineCache
{
public:
    PDFContentType3OutlineCache() = delete;

    /// Most entries
    static constexpr size_t MAXIMUM_ENTRIES = 16384;

    /// Most elements of the outlines of all entries
    static constexpr size_t MAXIMUM_ELEMENTS = size_t(1) << 22;

    /// The cached glyph of \p code of \p font (a font, which lives: the caller holds it)
    static std::optional<PDFContentType3OutlineGlyph> find(const PDFFontPointer& font, const PDFDocument* document, unsigned int code);

    /// Keeps a cacheable glyph (another one, which a thread has inserted meanwhile, stays)
    static void insert(const PDFFontPointer& font, const PDFDocument* document, unsigned int code, const PDFContentType3OutlineGlyph& glyph);
};

}   // namespace pdf

#endif // PDFCONTENTTYPE3OUTLINE_H
