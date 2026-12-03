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

#ifndef PDFAPPEDITCONTENTGRID_H
#define PDFAPPEDITCONTENTGRID_H

#include "pdfappeditcontenttools.h"
#include "pdfappglobal.h"
#include "pdfcontentsnap.h"

#include <QPointer>
#include <QRectF>
#include <QString>

#include <map>
#include <optional>
#include <set>
#include <vector>

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P32 (snapping, grid, guides). Plan: zadani_gui.md 4.15 ("Rulers, grid, guides":
// the scene draws the grid; a guide is made by a drag out of a ruler and goes by a drag back; the guides belong to
// the session), 4.16 ("Snapping"), 4.24, 4.26; the frames -snapping, -grid-rulers, -menus-view; the core:
// pdfcontentsnap.h. This file registers
//  - the service PDFAppEditContentServiceIds::SNAPPING: a PDFAppEditContentSnapService (pdfappeditcontenttools.h:
//    the one call of the tools, PDFAppEditContentTool::snapPoint / snapRectangle / endSnap), which builds the snap
//    index of the shown container once per version, answers the tools by PDFContentSnapEngine, keeps the lines of
//    the snap in progress for the overlay and keeps the guides of each page (until the tool closes: no undo, not
//    stored);
//  - the overlays of the layers Grid, Guides and SnapLines (PDFAppEditContentSceneLayer; permanent items, which read
//    the service and the options, when they paint; colors by the tokens of the theme);
//  - the rows of the menu View of this stage: VIEW_RULERS (Ctrl+R), VIEW_GRID (Ctrl+'), VIEW_GUIDES,
//    VIEW_SNAP_OBJECTS, VIEW_SNAP_GRID (checked when SNAP_TO_GRID and SNAP_TO_GUIDES are both on; sets both),
//    VIEW_GRID_AND_UNITS (requests the card Grid and units).
// The classes are private to the .cpp, except what the rulers and the tests of the package need (added here by the
// package).
//
// Package P32 (decisions, the report says them): the grid snaps only while it is shown (SHOW_GRID and SNAP_TO_GRID),
// the guides only while they are shown (SHOW_GUIDES and SNAP_TO_GUIDES) - an invisible line never moves an object.
// Nothing of the grid, the guides and the snap lines is drawn while Preview is on.

/// The service of snapping and of the guides (PDFAppEditContentServiceIds::SNAPPING; the contract of the service:
/// PDFAppEditContentSnapService in pdfappeditcontenttools.h).
///
/// - The index (PDFContentSnapIndex) of the edited container is built lazily at the first query after a change - a
///   new version of the container, another edited root or isolation path - never per move of the pointer; the nodes
///   hidden in the editor are excluded (their set is computed again after a change of the state of the editor).
/// - The guides belong to the shown page and live until the tool closes (not stored, no undo step; a new session of
///   PDFAppEditContentContext::reloadDocument keeps them - the pages are the same). A guide is a line of the default
///   space of the page: Qt::Vertical = a line x = position, Qt::Horizontal = a line y = position. At most
///   PDFContentSnapEngine::MAXIMUM_GUIDES of each direction per page.
/// - The overlays read the service when they paint; the service asks the scene to repaint the area of the old and of
///   the new lines (QGraphicsScene::update) - an overlay is no QObject and is never called by the service.
///
/// Threads and ownership: a child of the context (created by its service entry, deleted by the context). GUI thread.
/// It holds the context by QPointer and connects to the context, its options, its selection, its controller and its
/// session by PDFDeferredDeletion::connect. Emits guidesChanged last; a query emits nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentSnapping : public PDFAppEditContentSnapService
{
    Q_OBJECT

private:
    using BaseClass = PDFAppEditContentSnapService;

public:
    explicit PDFAppEditContentSnapping(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentSnapping() override;

    /// The service of the context, nullptr = not registered or no context
    static PDFAppEditContentSnapping* getInstance(const PDFAppEditContentContext* context);

    // PDFAppEditContentSnapService
    virtual QPointF snapPoint(const QPointF& pagePoint, const std::vector<PDFContentNodeReference>& excludedNodes) override;
    virtual QPointF snapRectangle(const QRectF& pageRectangle, PDFContentSnapEdges movingEdges, const std::vector<PDFContentNodeReference>& excludedNodes) override;
    virtual void endSnap() override;
    virtual QString getSnapText() const override;
    virtual QString getEmbeddedSnapText() const override;
    virtual QString getSnappedPointText() const override;

    /// The answer of the last query, while its lines are shown (isSnapShown); a result, which did not snap, is not
    /// shown
    const PDFContentSnapResult& getLastResult() const { return m_lastResult; }
    bool isSnapShown() const { return m_isSnapShown; }

    /// The last query was a point (snapPoint): the overlay marks a snapped point (the frame -pen: "Corner of Shading")
    bool isLastQueryPoint() const { return m_isLastQueryPoint; }

    /// The text of the label of a snapped point ("Corner of Shading", "Node of Path"); empty, when the last answer is
    /// no point
    QString getPointLabel() const;

    /// The text of a spacing label ("21 pt": the length in the units of the option UNITS)
    QString getSpacingLabel(const PDFContentSnapSpacing& spacing) const;

    /// The options of the engine for a query now (the stored options, the page, the grid, the guides, the
    /// tolerance of SNAP_TOLERANCE pixels of the view); excludedNodes empty (tests)
    PDFContentSnapOptions getOptions() const;

    // ---- the guides of the shown page ----

    /// The positions of the guides of a direction of the shown page (empty without a page)
    std::vector<PDFReal> getGuides(Qt::Orientation orientation) const;

    /// Adds a guide to the shown page. \returns its index, -1 = refused (no page, a position, which is not finite, or
    /// MAXIMUM_GUIDES guides of the direction). Emits guidesChanged last.
    int addGuide(Qt::Orientation orientation, PDFReal position);

    /// Moves / removes the guide of the index (nothing for an index out of range). Emit guidesChanged last.
    void moveGuide(Qt::Orientation orientation, int index, PDFReal position);
    void removeGuide(Qt::Orientation orientation, int index);

    /// Moves the guide of the index of the page \p pageIndex (the page of a drag, which the shown page may not be any
    /// more: a drag ended by a change of the page puts the guide of its own page back). Emits guidesChanged last.
    void moveGuide(PDFInteger pageIndex, Qt::Orientation orientation, int index, PDFReal position);

    /// The guide of the shown page nearest to the point within the tolerance (units of the page): its direction and
    /// index; no value = none. The guides are found only while they are shown (SHOW_GUIDES).
    std::optional<std::pair<Qt::Orientation, int>> findGuide(const QPointF& pagePoint, qreal tolerance) const;

    /// The guide being dragged out of a ruler (drawn by the overlay; not a guide yet): no value = none
    void setDraggedGuide(Qt::Orientation orientation, std::optional<PDFReal> position);
    std::optional<PDFReal> getDraggedGuide(Qt::Orientation* orientation) const;

    /// The text of the status bar for the grid and the rulers, while nothing is selected and the grid or the rulers
    /// are shown (the frame -grid-rulers: "Grid 36 pt · rulers in points · 2 guides · drag a guide out of a ruler");
    /// empty otherwise
    QString getGridStatusText() const;

    // ---- tests ----

    /// The index of the last query (nullptr before the first one) and how many times an index was built
    const PDFContentSnapIndex* getIndex() const { return m_index.get(); }
    int getIndexBuildCount() const { return m_indexBuildCount; }

Q_SIGNALS:
    /// A guide was added, moved or removed, or the shown page changed (the rulers and the status follow)
    void guidesChanged();

private:
    /// The guides of a page
    struct PageGuides
    {
        std::vector<PDFReal> vertical;
        std::vector<PDFReal> horizontal;
    };

    /// The index of the edited container (built when the container, its root or its matrix changed); \returns
    /// nullptr without a container
    const PDFContentSnapIndex* ensureIndex();

    /// The excluded leaves of the query (the given nodes with their subtrees and the hidden ones)
    void updateExcludedNodes(const std::vector<PDFContentNodeReference>& excludedNodes);

    /// The last answer of a query: the scene repaints the old and the new lines
    void setResult(const PDFContentSnapResult& result, bool isPoint);

    /// The rectangle of the scene, which the lines and the labels of the answer cover (with a margin for the labels)
    QRectF getResultRectangle(const PDFContentSnapResult& result, bool isShown) const;

    void updateScene(const QRectF& rectangle);
    void updateWholeScene();

    /// The kind title of a node of the edited container ("Path", "Shading"; "object" for an unknown one)
    QString getNodeTitle(PDFContentNodeId node) const;

    /// The text of one axis of the answer ("the left edge of the text"); empty for no snap
    QString getTargetText(const PDFContentSnapTarget& target, bool isVertical) const;

    /// The same for the middle of a sentence of a tool: an edge, a center or a baseline of an object or of the page as
    /// an alignment ("the left edge is aligned with the text"), the grid and a guide as a snap ("snapped to the grid")
    QString getEmbeddedTargetText(const PDFContentSnapTarget& target, bool isVertical) const;

    /// The parts of the answer joined by "and" (the axes, then the spacing labels); \p isEmbedded: the parts of a sentence
    QString getAnswerText(bool isEmbedded) const;

    void connectSession();
    void onSessionReplaced();
    void onPageChanged();
    void onContainerChanged();
    void onEditorStateChanged();
    void onOptionChanged(const QString& name);
    void onActiveToolChanged();
    void onPreviewActiveChanged();
    void onSelectionChanged();

    QPointer<PDFAppEditContentContext> m_context;
    PDFContentSnapIndexPointer m_index;
    PDFContentContainerKey m_indexKey;
    quint64 m_indexVersion = 0;
    PDFContentNodeId m_indexRoot;
    QTransform m_indexMatrix;
    int m_indexBuildCount = 0;
    std::set<PDFContentNodeId> m_hiddenLeaves;
    bool m_isHiddenDirty = true;
    std::vector<PDFContentNodeReference> m_excludedReferences;   ///< The key of the cache of m_options.excludedNodes
    bool m_isExcludedValid = false;
    PDFContentSnapOptions m_queryOptions;                        ///< The options of the last query (its excluded set is kept for the next one)
    PDFContentSnapResult m_lastResult;
    bool m_isSnapShown = false;
    bool m_isLastQueryPoint = false;
    std::map<PDFInteger, PageGuides> m_guides;
    Qt::Orientation m_draggedOrientation = Qt::Vertical;
    std::optional<PDFReal> m_draggedGuide;
};

/// The entries of this file for the registry (see above)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentGrid
{
public:
    PDFAppEditContentGrid() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTGRID_H
