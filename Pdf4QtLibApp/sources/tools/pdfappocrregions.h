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

#ifndef PDFAPPOCRREGIONS_H
#define PDFAPPOCRREGIONS_H

#include "pdfappglobal.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrregiondialog.h"
#include "pdfdeferreddeletion.h"
#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"
#include "pdfocrregionedits.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QTransform>

#include <map>
#include <memory>
#include <optional>
#include <vector>

class QDialog;
class QFontMetricsF;
class QKeyEvent;
class QMenu;
class QPainter;
class QTimer;

namespace pdf
{

class PDFAppOcrRegionDrawMode;
class PDFAppOcrRegionSelectMode;
class PDFAppOcrViewOptions;
class PDFAppOcrWorkspace;
class PDFOCRDocumentState;

/// The selected region: its page and its id (invalid = none)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionSelection
{
    PDFInteger pageIndex = -1;
    int regionId = 0;

    bool isValid() const { return pageIndex >= 0 && regionId > 0; }

    bool operator==(const PDFAppOcrRegionSelection&) const = default;
};

/// The texts of the regions (frames convert-ocr-menus-regions, -regions, -region-context, -region-drawing,
/// -region-dialog, -region-dialog-menus, -regions-overlap)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrRegionTexts)

public:
    PDFAppOcrRegionTexts() = delete;

    /// The items of the panel of the button Regions and of the menu of a region, with their descriptions
    static QString getAddRegionText();                  ///< "Add region"
    static QString getAddRegionDescription();           ///< "Drag a rectangle of the area to recognize"
    static QString getAddExcludedText();                ///< "Add excluded region"
    static QString getAddExcludedDescription();         ///< "Drag a rectangle of an area that is not recognized"
    static QString getFromBlocksText();                 ///< "Regions from blocks"
    static QString getFromBlocksDescription();          ///< "A region for every block of the recognized text" (no frame)
    static QString getPropertiesText();                 ///< "Region properties…"
    static QString getPropertiesDescription();          ///< "Name, type, reading order, languages and layout"
    static QString getRemoveText();                     ///< "Remove region"
    static QString getRemoveDescription();              ///< "The Delete key removes it too"
    static QString getSelectFirstText();                ///< "Select a region first"

    /// The status of a selected region (frame 24): "Region “Text block” selected · drag to move, drag a corner to
    /// resize · Delete removes it"
    static QString getSelectedStatus(const QString& name);

    /// The status and the help chip of drawing (frame 26: "Add region: drag the rectangle of the area to recognize ·
    /// Esc cancels"; the excluded region and the chip without a frame)
    static QString getDrawHint(PDFOCRRegionType type);
    static QString getDrawHelp(PDFOCRRegionType type);

    /// The help chip and the announcements of a region drawn by the keyboard (stage O7, PDFAppOcrRegionDrawMode
    /// K1 - K6; no frame): what the keys do in the two phases, the first corner set, a band too small to be meant, the
    /// place of the corner in percent of the shown page, the region written
    static QString getKeyboardFirstCornerHelp();
    static QString getKeyboardOppositeCornerHelp();
    static QString getFirstCornerSetText();
    static QString getBandTooSmallText();
    static QString getCornerPlaceText(int percentFromLeft, int percentFromTop);
    static QString getRegionAddedText();

    /// The name of a new region of the page ("Region 3": the number after the regions of the page; no frame)
    static QString getNewRegionName(int number);

    /// The name a region shows: its own name, else "Region" / "Excluded region" (no frame)
    static QString getDisplayName(const PDFOCRRegion& region);

    /// THE CAPTION OF A REGION ON THE CANVAS (frames 23 - 28, 45): the name; an excluded region "Excluded · Chart";
    /// with own languages "Paragraph · German" (their names, \p languageNames). Never the mark of the selection.
    static QString getCaption(const PDFOCRRegion& region, const QStringList& languageNames);

    /// The caption of the SELECTED region (frames 24 - 28): "Text block *" - painted only, never in the accessible
    /// name or the description (C-2)
    static QString getSelectedCaption(const QString& caption);

    /// The transient message of a region dialog closed by a new revision or by its region gone (R12b-9; no frame)
    static QString getDialogClosedText(const QString& reason);

    /// The description of a region for a screen reader: its type and its own settings ("Recognize text, German +
    /// English, Single block of text", "Recognize text, common settings", "Leave out")
    static QString getDescription(const PDFOCRRegion& region, const QStringList& languageNames);

    /// The names of languages joined as in the toolbar ("German + English")
    static QString joinLanguageNames(const QStringList& names);

    /// The title of a layout in the lists of the region (frames 16, 28)
    static QString getLayoutTitle(PDFOCRLayout layout);
};

/// THE REGIONS ON THE CANVAS (stage O4, package REGIONS; frames convert-ocr-menus-regions 23, -regions 24,
/// -region-context 25, -region-drawing 26, -region-dialog 27, -region-dialog-menus 28, -regions-overlap 45): the
/// part of the canvas for one open tool, a QObject child of the canvas part (PDFAppOcrCanvasPart), made by the tool
/// contribution of registerPart.
///
///  - THE DRAWING: the regions of the shown page (the record of the page while it matches the held revision; the
///    View menu shows them - "Show regions") are drawn by the canvas over the image of each pane (paintRegions; both
///    panes of Side by side, the transform of the pane: the rotation, the crop box, the user unit): a region to
///    recognize blue with its blue caption chip above it, an excluded one red and dashed ("Excluded · Chart"), the
///    selected one with four corner handles, the overlaps of frame 45 as red dashed boxes. Colors are theme tokens.
///    Nothing is copied per paint: the regions are read from the record; the overlaps are computed once per change
///    of the page (PDFOCRRegionEdits::getRegionOverlaps, at most PDFOCRRegionEdits::MaximumOverlaps).
///  - THE HIT PROVIDER Region (the arbiter's order: handle, word, region, page - a click on a word inside of a region
///    is the word's): the regions of the shown page in the page space, the point inside of a rectangle grown by the
///    tolerance of the pointer; of more regions the smallest one (an inner region of an outer one). The handles of
///    the selected region are tested inside of the mode of the selection (the kind Handle is the words').
///  - THE SELECTION: ONE selected region, held here. A click on a region selects it (and the press drags it: a
///    move), the selection is the canvas mode PDFAppOcrRegionSelectMode (its hint is the status of frame 24, its Esc
///    deselects); a press on nothing deselects. It is forgotten on a page change, a new revision, when the region
///    is gone (Undo, a removal), when the regions are hidden and when another mode starts. Delete removes the
///    selected region (removeRegion); a double click opens its dialog. Signal selectedRegionChanged.
///  - THE MODES (the arbiter: one active, Esc ends it without a change): Add region / Add excluded region -
///    PDFOCRRegionEdits::getRegionEditGuard BEFORE the mode starts (a refusal is shown, nothing starts), the rubber
///    band checked by checkRegion while it is dragged (a band, which would be refused, is drawn so and its reason is
///    the help chip), addRegion on the release = ONE undo step, the new region selected (from the event loop: a
///    mode never starts another one); the move and the resize by a corner of the selected region - changeRegion
///    ONCE per finished drag, nothing for a drag that ends where it began. A drag ended by Esc, a new revision, a
///    page change, a change of the page (Undo) or the retire writes nothing.
///  - THE DIALOG of a region (PDFAppOcrRegionDialog): opened by open() (PDFAppDialogAnswer::show), parented to the
///    window and owned by this part; Save Region asks checkRegion and shows a refusal in the dialog; the answer
///    writes changeRegion after the guard. A new revision or the region gone closes it without a write.
///  - THE COMMANDS of the panel of the button Regions (PDFAppOcrRegionsPanel) and of the menu of a region (the menu
///    point Region, order 300): each disabled with the reason of its guard (getCommandGuard: "Available after the
///    recognition" of PDFOCRRegionEdits::getRegionsFromBlocksGuard, "Select a region first" of the selection); a
///    chosen item is queued (the menu is read by Qt after its signal). "Recognize the region again" of frame 25 is
///    WIRE's: getSelectedRegion and selectedRegionChanged.
///  - A REFUSAL is shown with its reason: the transient message of the host of the tool and getLastRefusal.
///
/// Ownership: a QObject child of the canvas part (closed with it); the hit provider and the modes are members (they
/// leave the arbiter in their destructors, the rule of the two sides); a dialog is parented to the window and owned
/// by this part (PDFDeferredDeletion::setOwner). The workspace, the arbiter, the state and the options are held by
/// QPointer and connected by PDFDeferredDeletion::connect. The hook retire() leaves the arbiter (the provider
/// removed, an active mode of this part removed and dropped, a drag dropped), emits nothing.
///
/// Bounds: everything is linear in the regions of the shown page (PDFOCRValidator::MaximumRegionsPerPage); the
/// names of the languages are one table made from the language list (PDFOCRLanguageList, linear in the catalog)
/// once per change of the models. Nothing is linear in the pages or the words of the document. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasRegions : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrCanvasRegions(PDFAppOcrCanvasPart* canvas, PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrCanvasRegions() override;

    /// THE ENTRY OF THE PACKAGE for WIRE: the tool contribution (a regions part for each canvas), the toolbar
    /// contribution of the button Regions (feature RegionsMenu) and the items of the menu point Region. The feature
    /// RegionsMenu itself is set built by WIRE.
    static void registerPart();

    /// The regions part of the canvas of the workspace (nullptr = none)
    static PDFAppOcrCanvasRegions* get(PDFAppOcrWorkspace* workspace);

    /// The size of a corner handle of the selected region (pixels)
    static constexpr qreal HANDLE_SIZE = 8.0;

    /// The height of the caption chip of a region and the gap of its text (pixels)
    static constexpr qreal CAPTION_HEIGHT = 16.0;
    static constexpr qreal CAPTION_PADDING = 5.0;

    /// A region smaller on the screen than this (width or height, pixels) is drawn without its caption (R12b-13)
    static constexpr qreal CAPTION_MINIMUM_REGION_SIZE = 12.0;

    /// The caption as painted over a region \p regionWidth pixels wide: elided to the width of the region with the
    /// padding of the chip (at least "…"), the mark " *" of the selected one after the name (C-2, R12b-13)
    static QString elideCaption(const QFontMetricsF& metrics, const QString& caption, bool isSelected, qreal regionWidth);

    /// The captions of the last call of paintRegions and the caption of the selected region in it (tests)
    int getPaintedCaptionCount() const { return m_paintedCaptionCount; }
    const QString& getPaintedSelectedCaption() const { return m_paintedSelectedCaption; }

    /// The rectangle of the view the last move of a drag asked to paint again (tests)
    QRect getLastDragUpdate() const { return m_lastDragUpdate; }

    PDFAppOcrCanvasPart* getCanvas() const;
    PDFAppOcrWorkspace* getWorkspace() const;
    PDFAppOcrCanvasArbiter* getArbiter() const;
    PDFOCRDocumentState* getState() const;

    /// The View menu shows the regions ("Show regions")
    bool isShown() const;

    /// The record of the page whose regions are shown (the shown page of the canvas, while the regions are shown and
    /// the record matches the held revision); nullptr = none
    const PDFOCRPageResult* getShownRecord() const;

    /// The region of the shown record by its id (nullptr = none)
    const PDFOCRRegion* getShownRegion(int regionId) const;

    // ------------------------------------------------------------------ the hit test

    /// The region of the shown page at the point (kind Region) or nothing (see the class)
    PDFAppOcrCanvasHit hitRegion(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const;

    /// The corner handle of the selected region under the pointer (0 - 3, the corners of its rectangle: bottom-left,
    /// bottom-right, top-right, top-left of the page space), -1 = none
    int hitHandle(const PDFAppOcrCanvasPointer& pointer) const;

    // ------------------------------------------------------------------ the selection

    const PDFAppOcrRegionSelection& getSelectedRegion() const { return m_selection; }

    /// Selects the region of the shown page (the mode of the selection becomes the active mode). \returns it is
    /// selected
    bool selectRegion(PDFInteger pageIndex, int regionId);

    /// Forgets the selection (the mode of the selection ends)
    void clearSelection();

    /// The status text of the selection (frame 24); empty without one
    QString getStatusText() const;

    /// THE KEYBOARD PATH TO A REGION (R12b-5): with the canvas focused and no mode active but the selection of a
    /// region, R selects the next region of the shown page in the reading order of the canvas (the order of its
    /// accessible regions; after the last one the first), Shift+R the previous one; without a selection R takes the
    /// first one, Shift+R the last one. The selection is made from the event loop (a key of the arbiter never starts
    /// a mode). No other key of the canvas, the words, the shell or the modes is taken.
    static int getWalkStep(const QKeyEvent* event);

    /// The regions of the shown page can be walked now (shown, at least one, no other mode active)
    bool canWalkRegions() const;

    /// Queues the selection of the region \p step places from the selected one (see getWalkStep)
    void walkRegions(int step);

    /// Queues the selection of the region (the accessible action Select of a region, the walk)
    void requestSelection(PDFInteger pageIndex, int regionId);

    // ------------------------------------------------------------------ the modes

    /// Add region / Add excluded region on the shown page: the guard first (a refusal is shown, nothing starts)
    PDFOCRPartOutcome startDrawing(PDFOCRRegionType type);

    /// The band of the draw mode is checked (checkRegion; the guard is not asked): Done or Refused with the reason
    PDFOCRPartOutcome checkDrawnRect(PDFInteger pageIndex, const QRectF& pageRect) const;

    /// The region of the dialog can be written (Save Region): the guard of the regions, the region still on its page,
    /// PDFOCRRegionEdits::checkRegion - Done, or Refused with the reason the dialog shows
    PDFOCRPartOutcome checkEditedRegion(PDFInteger pageIndex, const PDFOCRRegion& region) const;

    /// The band is drawn (the release of the draw mode): addRegion (one undo step); the new region is selected from
    /// the event loop. A refusal is shown and the drawing goes on.
    PDFOCRPartOutcome finishDrawing(PDFInteger pageIndex, PDFOCRRegionType type, const QRectF& pageRect);

    /// A drag of the selected region: a move (\p corner -1) or a resize by its corner. \returns it started
    bool beginDrag(const PDFAppOcrCanvasPointer& pointer, int corner);
    void dragTo(const PDFAppOcrCanvasPointer& pointer);

    /// The release of the drag: changeRegion once, nothing when it ends where it began or it is refused (the reason shown)
    void finishDrag(const PDFAppOcrCanvasPointer& pointer);

    /// The drag ends without a write
    void cancelDrag();

    bool isDragging() const { return m_drag.has_value(); }

    /// The rectangle of the region of the running drag (the page space; nullopt = no drag)
    std::optional<QRectF> getDragRect() const;

    /// The number of the writes of drags since the part was made (tests)
    int getDragWriteCount() const { return m_dragWriteCount; }

    /// The crop box of the page in the page space (empty without the page)
    QRectF getPageBounds(PDFInteger pageIndex) const;

    /// Says the text to a screen reader (polite, from the event loop; the canvas view)
    void announce(const QString& text) const;

    /// The place of the corner drawn by the keyboard is told PDFAppOcrRegionDrawMode::KEYBOARD_ANNOUNCE_DELAY after the
    /// last call (never one per key repeat); the second function drops a waiting one
    void queueCornerAnnouncement();
    void cancelCornerAnnouncement();

    PDFAppOcrRegionDrawMode* getDrawMode() const { return m_drawMode.get(); }
    PDFAppOcrRegionSelectMode* getSelectMode() const { return m_selectMode.get(); }

    /// Ends the active mode when it is one of this part
    void endMode();

    // ------------------------------------------------------------------ the commands

    enum class Command
    {
        None,
        AddRegion,
        AddExcluded,
        FromBlocks,
        Properties,
        Remove
    };

    /// The guard of the command for the target (the page; the region of Properties / Remove - the selected one when
    /// the target has none): Done, or Refused with the reason shown by the disabled item
    PDFOCRPartOutcome getCommandGuard(Command command, const PDFAppOcrMenuTarget& target) const;

    /// Runs the command now (the panel and the menu queue it): a refusal is shown with its reason
    PDFOCRPartOutcome executeCommand(Command command, const PDFAppOcrMenuTarget& target);

    /// Queues the command (the slot of a menu or a row; the work runs from the event loop)
    void queueCommand(Command command, const PDFAppOcrMenuTarget& target);

    /// The target of a command of the panel: the shown page and the selected region
    PDFAppOcrMenuTarget getPanelTarget() const;

    /// Adds the items of the menu of a region (Region properties…, Remove region), each disabled with the reason of its
    /// guard. \returns the number of the actions added
    int populateMenu(QMenu* menu, const PDFAppOcrMenuTarget& target);

    /// The dialog of the region while it is open
    QDialog* getDialog() const;

    /// The reason of the last refusal (shown in the status of the tool)
    const QString& getLastRefusal() const { return m_lastRefusal; }

    /// Shows a refusal: the transient message of the host and getLastRefusal
    void showRefusal(const QString& reason);

    // ------------------------------------------------------------------ the drawing and the texts

    /// Paints the regions of the page over a pane (see the class); \p clip is the painted rectangle of the view
    void paintRegions(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView, const QRectF& clip) const;

    /// The overlaps of the shown page (frame 45), computed once per change of the page
    const std::vector<PDFOCRRegionOverlap>& getOverlaps() const;

    /// The caption and the description of a region of the shown page (the names of its own languages)
    QString getCaption(const PDFOCRRegion& region) const;
    QString getDescription(const PDFOCRRegion& region) const;

    /// The names of the languages of the codes (the model list; a code it does not know stays the code)
    QStringList getLanguageNames(const QStringList& codes) const;

Q_SIGNALS:
    /// getSelectedRegion has changed (emitted last)
    void selectedRegionChanged();

protected:
    virtual void retire() override;

private:
    void onCurrentPageChanged();
    void onRevisionChanged();
    void onStatePageChanged(qint64 pageIndex);
    void onStatePagesChanged();
    void onOptionsChanged();
    void onActiveModeChanged();
    void onModelsRefreshed();
    void onMenuActionTriggered();
    void onCommandQueued();
    void onSelectionQueued();
    void onDialogAnswered(int code);
    void onCornerTimer();

    /// The selection and the dialog follow the state (the region gone, the regions hidden); the overlaps are computed again
    void followState();

    /// Opens the dialog of the region (one at a time)
    PDFOCRPartOutcome openDialog(PDFInteger pageIndex, int regionId);

    /// Closes the open dialog without a write; a non-empty \p reason is told by a transient message (R12b-9)
    void closeDialog(const QString& reason);

    /// Asks the view to paint again the part a move of a drag changed (both rectangles in every shown pane)
    void updateDragArea(const QRectF& oldRect, const QRectF& newRect);

    /// The page shown is \p pageIndex
    bool isShownPage(PDFInteger pageIndex) const;

    /// The table of the names of the languages (made once per change of the models)
    const std::map<QString, QString>& getLanguageNameTable() const;

    /// Sets the selection and emits (last)
    void setSelection(const PDFAppOcrRegionSelection& selection);

    QPointer<PDFAppOcrCanvasPart> m_canvas;
    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    QPointer<PDFOCRDocumentState> m_state;
    QPointer<PDFAppOcrViewOptions> m_options;
    QPointer<QDialog> m_dialog;                     ///< Parented to the window, owned by this part
    QPointer<QObject> m_answer;                     ///< The answer of the open dialog (a replaced or closed one answers nobody)

    PDFAppOcrRegionSelection m_selection;

    // The drag of the selected region
    struct Drag
    {
        PDFAppOcrRegionSelection region;
        QRectF startRect;           ///< The rectangle of the region at the press (the page space)
        QRectF rect;                ///< The rectangle now
        QPointF pressPoint;         ///< The page space
        QPointF pressViewPoint;
        int corner = -1;            ///< -1 = a move
    };
    std::optional<Drag> m_drag;
    int m_dragWriteCount = 0;

    // The dialog: its region and the revision it was opened for
    PDFAppOcrRegionSelection m_dialogRegion;
    quint64 m_dialogRevision = 0;

    // A command of a menu or a row, whose start waits for the event loop
    Command m_pendingCommand = Command::None;
    PDFAppOcrMenuTarget m_pendingTarget;
    bool m_isCommandQueued = false;

    // A new region selected from the event loop
    PDFAppOcrRegionSelection m_pendingSelection;
    bool m_isSelectionQueued = false;

    QString m_lastRefusal;
    QTimer* m_cornerTimer = nullptr;                ///< A child: the wait after the last move of a corner by the keyboard

    // What the last paint and the last move of a drag did (tests)
    mutable int m_paintedCaptionCount = 0;
    mutable QString m_paintedSelectedCaption;
    QRect m_lastDragUpdate;

    // The overlaps of the shown page (computed once per change)
    mutable std::vector<PDFOCRRegionOverlap> m_overlaps;
    mutable PDFInteger m_overlapsPage = -1;
    mutable bool m_areOverlapsValid = false;

    // The names of the languages by their code (the model list)
    mutable std::map<QString, QString> m_languageNames;
    mutable bool m_areLanguageNamesValid = false;

    // The provider and the modes (members: they leave the arbiter in their destructors)
    std::unique_ptr<PDFAppOcrCanvasHitProvider> m_regionProvider;
    std::unique_ptr<PDFAppOcrRegionDrawMode> m_drawMode;
    std::unique_ptr<PDFAppOcrRegionSelectMode> m_selectMode;
};

/// The hit provider of the regions (kind Region): the regions part answers (see PDFAppOcrCanvasRegions)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionHitProvider : public PDFAppOcrCanvasHitProvider
{
public:
    explicit PDFAppOcrRegionHitProvider(PDFAppOcrCanvasRegions* regions);
    virtual ~PDFAppOcrRegionHitProvider() override;

    PDFAppOcrCanvasRegions* getRegions() const { return m_regions; }

    virtual PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const override;
    virtual PDFAppOcrCanvasHit hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const override;
    virtual void pointerPressed(const PDFAppOcrCanvasHit& hit) override;
    virtual bool pressObject(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer) override;
    virtual void moveObject(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void releaseObject(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void cancelPointer() override;

    /// R / Shift+R walk the regions of the shown page (PDFAppOcrCanvasRegions::walkRegions)
    virtual bool keyPress(QKeyEvent* event) override;
    virtual bool isKeyWanted(const QKeyEvent* event) const override;

private:
    PDFAppOcrCanvasRegions* m_regions = nullptr;    ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
};

/// The tool contribution of the package: a regions part for the canvas of each open tool
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionsContribution : public PDFAppOcrToolContribution
{
public:
    PDFAppOcrRegionsContribution() = default;
    virtual ~PDFAppOcrRegionsContribution() override;

    virtual void attach(const PDFAppOcrToolParts& parts) const override;
};

/// The items of the menu of a region (frame 25: Region properties…, Remove region; order 300)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionMenuItems : public PDFAppOcrMenuContribution
{
public:
    PDFAppOcrRegionMenuItems() = default;
    virtual ~PDFAppOcrRegionMenuItems() override;

    static constexpr int ORDER = 300;

    virtual int getOrder() const override { return ORDER; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRREGIONS_H
