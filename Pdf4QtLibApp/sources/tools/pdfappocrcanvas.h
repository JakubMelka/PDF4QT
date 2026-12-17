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

#ifndef PDFAPPOCRCANVAS_H
#define PDFAPPOCRCANVAS_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfglobal.h"

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QWidget>

#include <map>

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFLabel;

/// What lies under a point of the page
enum class PDFAppOcrHitKind
{
    None,       ///< The page itself
    Region,     ///< A region (stage O4)
    Word,       ///< A recognized word (stage O3)
    Handle      ///< A handle of the selected word box, region or perspective corner (stages O3, O4)
};

struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasHit
{
    PDFAppOcrHitKind kind = PDFAppOcrHitKind::None;
    PDFInteger pageIndex = -1;
    int id = 0;                 ///< The word, the region, or the index of the handle
    int ownerId = 0;            ///< Handle: the word or the region it belongs to

    bool operator==(const PDFAppOcrCanvasHit&) const = default;
};

/// Answers the hit test of ONE kind (the review answers words, the regions answer regions, each
/// mode with handles answers its handles). Owned by its part (a tool contribution creates it per
/// open tool). THE RULE OF THE TWO SIDES (the same for a mode): the provider holds the arbiter by
/// QPointer and in its destructor calls PDFAppOcrCanvasArbiter::removeHitProvider only while the
/// arbiter is still there; the arbiter never calls a provider or a mode from its destructor. So
/// either may go first - at the synchronous end of the application, or in a retire whose deletion
/// order follows the posted deletions.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasHitProvider
{
public:
    PDFAppOcrCanvasHitProvider() = default;
    virtual ~PDFAppOcrCanvasHitProvider();

    PDFAppOcrCanvasHitProvider(const PDFAppOcrCanvasHitProvider&) = delete;
    PDFAppOcrCanvasHitProvider& operator=(const PDFAppOcrCanvasHitProvider&) = delete;

    /// The object of the provider's kind at the point of the page (points of the page space);
    /// kind None = nothing of it there. Bounded by the objects of one page.
    virtual PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const = 0;
};

/// A mode of the canvas: drawing a region, moving a word box, the perspective corners, the text
/// line (stages O3, O4). At most ONE mode is active; the arbiter owns that rule. A mode holds the
/// arbiter by QPointer and calls removeMode in its destructor only while the arbiter is still
/// there (the rule of the two sides of PDFAppOcrCanvasHitProvider).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasMode
{
public:
    PDFAppOcrCanvasMode() = default;
    virtual ~PDFAppOcrCanvasMode();

    PDFAppOcrCanvasMode(const PDFAppOcrCanvasMode&) = delete;
    PDFAppOcrCanvasMode& operator=(const PDFAppOcrCanvasMode&) = delete;

    virtual QString getId() const = 0;

    /// The status text of the mode ("Add region: drag the rectangle of the area to recognize · Esc cancels")
    virtual QString getHint() const = 0;

    /// The mode starts / ends (the end also when another mode takes over and when Esc leaves it):
    /// it drops what it had in progress. Neither may start another mode.
    virtual void activate() = 0;
    virtual void deactivate() = 0;
};

/// THE ARBITER OF THE CANVAS: one object per open tool that decides who gets the pointer and the
/// keys, so the modes of the stages O3 and O4 never negotiate with each other.
///
///  - ONE ACTIVE MODE: setActiveMode ends the active mode first (deactivate), then starts the new
///    one; nullptr = the plain view. A mode that goes calls removeMode.
///  - THE ORDER OF THE HIT TEST is fixed here and nowhere else: a Handle wins over a Word, a Word
///    over a Region, a Region over the page (a handle belongs to the selected object and lies on
///    top; a word lies inside of its region). hitTest asks the providers in that order and returns
///    the first answer.
///  - ESC: handleEscape leaves the active mode (true), or does nothing (false: the shell goes on
///    with its own rule); getEscapeHint is the hint of the active mode for the status bar.
///  - THE CONTEXT MENU: getMenuPoint says which contribution point a hit opens (a region its own
///    menu, a word "More", the page the menu of its page row) and createMenuTarget fills the
///    target; the canvas builds the menu by PDFAppOcrContributions::populate.
///
/// Signals: activeModeChanged, emitted last (the GUI of the tool updates the status bar from it:
/// the Esc hint of the mode). GUI thread; a child of the workspace, deleted by the workspace's
/// destructor before the state. The destructor forgets the modes and the providers without
/// calling them (the rule of the two sides).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasArbiter : public QObject
{
    Q_OBJECT

public:
    explicit PDFAppOcrCanvasArbiter(QObject* parent);
    virtual ~PDFAppOcrCanvasArbiter() override;

    /// \returns the mode is the active one now
    bool setActiveMode(PDFAppOcrCanvasMode* mode);
    PDFAppOcrCanvasMode* getActiveMode() const { return m_activeMode; }

    /// The mode is going: when it is the active one, the canvas is back in the plain view
    /// (deactivate is NOT called - the mode is in its destructor)
    void removeMode(PDFAppOcrCanvasMode* mode);

    /// One provider per kind (a second one replaces the first); nullptr or removeHitProvider removes
    void setHitProvider(PDFAppOcrHitKind kind, PDFAppOcrCanvasHitProvider* provider);
    void removeHitProvider(PDFAppOcrCanvasHitProvider* provider);

    PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const;

    bool handleEscape();
    QString getEscapeHint() const;

    static PDFAppOcrMenuPoint getMenuPoint(const PDFAppOcrCanvasHit& hit);
    static PDFAppOcrMenuTarget createMenuTarget(const PDFAppOcrCanvasHit& hit);

Q_SIGNALS:
    void activeModeChanged();

private:
    PDFAppOcrCanvasMode* m_activeMode = nullptr;
    std::map<PDFAppOcrHitKind, PDFAppOcrCanvasHitProvider*> m_hitProviders;
};

/// THE ACCESSIBLE OBJECTS OF THE CANVAS - the contract for the stages O3 (words) and O4 (regions),
/// following the canvas of Edit Content (stage E6.5): a word and a region of the shown page are
/// objects a screen reader can reach, not pixels.
///
///  - A word: the role StaticText, the name = its text, the description = its confidence and its
///    state in words ("61 of 100, to review", "corrected", "confirmed"), the rectangle = its box
///    on the screen, the state Selected / Focused of the review cursor; the actions "Confirm" and
///    "Edit" where the page is editable.
///  - A region: the role Grouping, the name = its label ("Text block"), the description = its type
///    and its own settings ("Recognize text, German + English"), the rectangle, Selected.
///  - The objects are children of the canvas widget in the reading order of the page (regions
///    first, then the words of the blocks and lines); at most MAXIMUM_OBJECTS of a page are
///    exposed (the first ones in the reading order) and the canvas says in its description that the
///    list is cut.
///  - An object is identified by its kind and its id; a change of the page, of the result or of
///    the regions tells the screen reader that the children have changed (one event, not one per
///    word).
///
/// The source below is what a stage implements; the interface of the canvas that reads it is built
/// with the first source (stage O3).
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrAccessibleObject
{
    PDFAppOcrHitKind kind = PDFAppOcrHitKind::None;     ///< Word or Region
    int id = 0;
    QString name;
    QString description;
    QRectF pageRect;            ///< In the page space; the canvas maps it to the screen
    bool isSelected = false;
    bool isEditable = false;
};

class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrAccessibleSource
{
public:
    PDFAppOcrAccessibleSource() = default;
    virtual ~PDFAppOcrAccessibleSource();

    PDFAppOcrAccessibleSource(const PDFAppOcrAccessibleSource&) = delete;
    PDFAppOcrAccessibleSource& operator=(const PDFAppOcrAccessibleSource&) = delete;

    /// Objects of the canvas exposed per page
    static constexpr int MAXIMUM_OBJECTS = 2000;

    /// The objects of the source on the page, in the reading order; at most MAXIMUM_OBJECTS
    virtual int getObjectCount(PDFInteger pageIndex) const = 0;
    virtual PDFAppOcrAccessibleObject getObject(PDFInteger pageIndex, int index) const = 0;
};

/// THE CANVAS OF THE TOOL (the part of the zone "canvas"). Stage O1 builds the zone: the widget
/// with its arbiter and its context menu; the page itself (the original and the working image, the
/// caption chip "Original", the zoom) is drawn by stage O2 (package of the canvas, which owns these
/// files from then on), the words by O3, the regions by O4.
///
/// Stage O1: an empty widget (the tool opens only behind the developer switch until its release).
///
/// A part: created by PDFAppToolGUIOcr::createCanvasPage, owned by the shell, closed with it.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasPart : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppOcrCanvasPart(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrCanvasPart() override;

    /// The features this part builds (none after O1 yet) and its contributions
    static void registerPart();

protected:
    virtual void contextMenuEvent(QContextMenuEvent* event) override;

private:
    QPointer<PDFAppOcrWorkspace> m_workspace;
};

}   // namespace pdf

#endif // PDFAPPOCRCANVAS_H
