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

#ifndef PDFAPPOCRPERSPECTIVE_H
#define PDFAPPOCRPERSPECTIVE_H

#include "pdfappglobal.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrviewmenu.h"
#include "pdfdeferreddeletion.h"
#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"
#include "pdfocrregionedits.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QPushButton>
#include <QRectF>
#include <QString>
#include <QToolButton>
#include <QTransform>
#include <QWidget>

#include <memory>
#include <optional>

class QTimer;

namespace pdf
{

class PDFAppOcrPerspectiveCorners;
class PDFAppOcrWorkspace;
class PDFLabel;
class PDFOCRDocumentState;

/// The texts of the perspective correction (frames convert-ocr-section-image collapsed, -perspective)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPerspectiveTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPerspectiveTexts)

public:
    PDFAppOcrPerspectiveTexts() = delete;

    static QString getSectionTitle();               ///< "Perspective correction"
    static QString getCollapsedHint();              ///< "Photographed pages: drag the corners of the document"
    static QString getExpandedHint();               ///< "Photographed pages"
    static QString getCorrectText();                ///< "Correct the perspective of this page"
    static QString getSetCornersText();             ///< "Set Corners"
    static QString getResetCornersText();           ///< "Reset Corners"
    static QString getApplyToCheckedText();         ///< "Apply to Checked Pages"
    static QString getShowCorrectedText();          ///< "Show the corrected image"
    static QString getDeskewText();                 ///< "Deskew is not applied to corrected pages."

    /// The sentence of "Apply to Checked Pages" from its three counts (frame 31): "Used for 12 pages, 2
    /// of a different size skipped." with the part of the pages in the running recognition; a refused
    /// copy gives its reason
    static QString getCopyText(const PDFOCRPerspectiveCopy& copy);

    /// The status of the mode (frame 31; WIRE shows the hint of the active mode in the status bar):
    /// "Perspective: drag the four corners of the document in the original view · Enter confirms · Esc cancels"
    static QString getModeHint();

    /// The help chip of the mode: "Drag the corners of the document. Enter confirms, Escape cancels."
    static QString getHelpText();

    /// The keys of the mode for a screen reader (stage O7; no frame, never shown)
    static QString getKeysText();

    /// "Top left corner: 12 % from the left, 5 % from the top" (as the page is seen; for a screen reader)
    static QString getCornerText(bool isTop, bool isLeft, int percentFromLeft, int percentFromTop);

    /// The tag of a page row with corners (WIRE): "Perspective corrected"
    static QString getTagText();

    /// Enter on corners the rule refuses: "The corners are not used: <reason>"
    static QString getNotUsedText(const QString& reason);

    /// The reason of a disabled Set Corners without the canvas of the tool
    static QString getNoCanvasText();

    /// The tooltips of the buttons (what they do)
    static QString getSetCornersToolTip();
    static QString getResetCornersToolTip();
    static QString getApplyToCheckedToolTip();
};

/// THE MODE OF THE FOUR CORNERS (frame convert-ocr-perspective): on the Original pane of the canvas an
/// orange quadrilateral with four round handles at the corners of the document.
///
///  - A press on a handle of the Original pane (HANDLE_RADIUS pixels + the tolerance of the pointer)
///    takes the drag of that corner; the corner follows the pointer, held inside of the crop box of the
///    page. PDFOCRRegionEdits::validatePerspective is asked at every move: a shape the rule refuses is
///    drawn red and dashed and cannot be confirmed. A press elsewhere on the page is taken too (it
///    does nothing: no word of the page is chosen while the corners are set).
///  - The loupe (LOUPE_SIZE pixels, round, with a cross) shows the pixels of the image of the Original
///    pane (PDFAppOcrCanvasPart::getImages(Original)->getImage(), when it is the image of the page and
///    of the held revision) around the dragged corner, LOUPE_MAGNIFICATION times larger; after an
///    arrow key it shows the focused corner. Bounded: the source is at most LOUPE_SIZE /
///    LOUPE_MAGNIFICATION pixels of the view.
///  - Keys: Enter confirms (the rule, then ONE write, PDFOCRRegionEdits::setPerspective; the mode ends;
///    a refusal is shown and the mode stays), Escape cancels without a write (the arbiter), the arrows
///    move the focused corner by a pixel of the view (Shift: ten), Tab / Shift+Tab go to the next /
///    previous handle (the corners part routes them: QWidget takes Tab before keyPressEvent).
///  - The geometry is the canvas's: page points and view pixels through the transform of the Original
///    pane (PDFAppOcrCanvasPart::getPageToView(Original); the rotation, the crop box and the bounded user
///    unit); the corners are in the canonical page space, the space of PDFOCRRegionEdits.
///  - The mode never leaves a half write: a drag is no write; Escape, deactivate (another mode, a page
///    change, a new revision, a start of work, the retire of the canvas) and cancelPointer write nothing.
///
/// A member of the corners part (its owner, which outlives it); it leaves the arbiter in its destructor
/// (the rule of the two sides). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPerspectiveMode : public PDFAppOcrCanvasMode
{
public:
    static constexpr const char* MODE_ID = "ocr.perspective";

    /// The radius of a handle and the size of the loupe (pixels of the view)
    static constexpr qreal HANDLE_RADIUS = 7.0;
    static constexpr qreal LOUPE_SIZE = 120.0;
    static constexpr qreal LOUPE_MAGNIFICATION = 3.0;
    static constexpr qreal LOUPE_DISTANCE = 90.0;   ///< From the corner to the center of the loupe

    explicit PDFAppOcrPerspectiveMode(PDFAppOcrPerspectiveCorners* corners);
    virtual ~PDFAppOcrPerspectiveMode() override;

    /// The page of the next activation (the corners part sets it before it activates the mode)
    void setPage(PDFInteger pageIndex) { m_pageIndex = pageIndex; }
    PDFInteger getPageIndex() const { return m_pageIndex; }

    /// The corners shown now (canonical page space, the order of PDFOCRQuad)
    const PDFOCRQuad& getCorners() const { return m_corners; }

    /// The answer of the rule for the corners shown now
    const PDFOCRPartOutcome& getValidation() const { return m_validation; }

    int getFocusedCorner() const { return m_focusedCorner; }
    void setFocusedCorner(int corner);

    /// Tab (forward) / Shift+Tab: the next / previous handle
    void focusNextCorner(bool isForward);

    /// The focused corner with its place on the page as it is seen (a screen reader; empty without the Original pane)
    QString getFocusedCornerText() const;

    int getDraggedCorner() const { return m_draggedCorner; }

    /// "Reset Corners" while the mode runs: the corners of the whole page (nothing written)
    void resetToPage();

    /// Enter (see the class). \returns the corners were written and the mode ended
    bool confirm();

    /// The loupe as the mode draws it now: its rectangle in the view and the rectangle of the image of
    /// the Original pane it shows (in the pixels of the image); isShown = false without one
    struct Loupe
    {
        bool isShown = false;
        QRectF viewRect;
        QRectF sourceRect;
        QPointF viewCorner;     ///< The corner in the view
    };
    Loupe getLoupe() const;

    virtual QString getId() const override;
    virtual QString getHint() const override;
    virtual QString getHelpText() const override;
    virtual void activate() override;
    virtual void deactivate() override;
    virtual bool mousePress(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseMove(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseRelease(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void cancelPointer() override;
    virtual bool keyPress(QKeyEvent* event) override;
    virtual bool isKeyWanted(const QKeyEvent* event) const override;
    virtual void paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const override;
    virtual Qt::CursorShape getCursorShape() const override;

    /// The transforms are of the same pane (the mode draws and takes the pointer only on the Original pane)
    static bool isSameTransform(const QTransform& first, const QTransform& second);

private:
    /// The transform of the Original pane of the shown page (nullopt = the pane is not shown)
    std::optional<QTransform> getOriginalPageToView() const;

    /// The corner at the point, held inside of the crop box; the rule is asked again
    void setCorner(int corner, const QPointF& pagePoint);
    void validate();
    void updateView() const;

    PDFAppOcrPerspectiveCorners* m_owner = nullptr;     ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    PDFInteger m_pageIndex = -1;
    QRectF m_cropBox;
    PDFOCRQuad m_corners;
    PDFOCRPartOutcome m_validation;
    int m_focusedCorner = 0;
    int m_draggedCorner = -1;
    QPointF m_dragStartCorner;                          ///< The corner before the drag (cancelPointer puts it back)
    bool m_isKeyLoupe = false;                          ///< The loupe shows the focused corner after an arrow key
};

/// THE CORNERS ON THE CANVAS (stage O4, package PAGESET): the part of the canvas for one open tool, a
/// child of the canvas part, made by the tool contribution (registerContributions). It owns the mode of
/// the corners and is the one way to start, end and confirm it.
///
///  - startCorners(page): the guard of the page settings (a refusal is shown and nothing starts), the
///    page becomes the current page of the workspace, a view without the Original pane (Working) is
///    switched to Side by side (the corners are dragged on the original), the mode starts with the
///    corners of the page (or of the whole page).
///  - The mode ends without a write on a page change, a new revision, a refused guard of its page (a start
///    of work, the writing, a stop) and the retire of the canvas.
///  - Tab / Shift+Tab of the canvas view go to the mode while it is active (an event filter on the view,
///    PDFDeferredDeletion::installEventFilter: QWidget::event takes Tab before keyPressEvent).
///
/// Ownership: a QObject child of the canvas part; the mode is its member (it leaves the arbiter in its
/// destructor). The workspace, the arbiter, the state and the images are held by QPointer and connected
/// by PDFDeferredDeletion::connect. The hook retire() ends the mode (nothing written) and emits nothing.
/// Emits nothing. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPerspectiveCorners : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrPerspectiveCorners(PDFAppOcrCanvasPart* canvas, PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrPerspectiveCorners() override;

    static constexpr const char* OBJECT_NAME = "ocrPerspectiveCorners";

    /// The section "Perspective correction" of the segment Image and the tool contribution of the corners
    /// (called by PDFAppOcrPageSettingsPart::registerPart)
    static void registerContributions();

    /// The corners part of the open tool of the workspace (nullptr = none, no canvas)
    static PDFAppOcrPerspectiveCorners* get(PDFAppOcrWorkspace* workspace);

    PDFAppOcrCanvasPart* getCanvas() const;
    PDFAppOcrWorkspace* getWorkspace() const;
    PDFAppOcrCanvasArbiter* getArbiter() const;
    PDFOCRDocumentState* getState() const;
    PDFAppOcrPerspectiveMode* getMode() const { return m_mode.get(); }

    /// The mode is the active mode of the canvas (on the page, when it is given)
    bool isActive() const;
    bool isActive(PDFInteger pageIndex) const;

    /// Starts the mode on the page (see the class); Refused with the reason (shown)
    PDFOCRPartOutcome startCorners(PDFInteger pageIndex);

    /// Ends the mode, when it is active (nothing written)
    void endCorners();

    /// The write of the mode: ONE PDFOCRRegionEdits::setPerspective (a refusal is shown)
    PDFOCRPartOutcome writeCorners(PDFInteger pageIndex, const PDFOCRQuad& corners);

    /// The crop box of the page in the canonical page space (empty without the page)
    QRectF getCropBox(PDFInteger pageIndex) const;

    /// Shows a refusal: the transient message of the host of the tool and getLastMessage
    void showRefusal(const QString& reason);
    const QString& getLastMessage() const { return m_lastMessage; }

    /// The focused corner and its place are told to a screen reader (stage O7): at once after another corner got the
    /// focus, CORNER_ANNOUNCE_DELAY after the last arrow key - never one per key repeat; nothing without a client
    void announceCorner();
    void queueCornerAnnouncement();
    void cancelCornerAnnouncement();

    /// Tells a plain text politely (PDFAppOcrAnnouncer of the view of the canvas)
    void announce(const QString& text);

    static constexpr int CORNER_ANNOUNCE_DELAY = 400;   ///< Milliseconds (as PDFAppOcrRegionDrawMode)

protected:
    virtual void retire() override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onCurrentPageChanged();
    void onRevisionChanged();
    void onWorkChanged();
    void onImageReady();

    QPointer<PDFAppOcrCanvasPart> m_canvas;
    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    QPointer<PDFOCRDocumentState> m_state;
    std::unique_ptr<PDFAppOcrPerspectiveMode> m_mode;
    QTimer* m_cornerTimer = nullptr;                    ///< A child
    QString m_lastMessage;
};

/// THE PERSPECTIVE OF ONE OPEN TOOL WITHOUT ITS WIDGETS: a child of the workspace, created by get() at the
/// first need and found again by its object name. The link between the section of the right panel and
/// the corners on the canvas (each is made by its own contribution, either may be built again), and what
/// the section shows across a panel built again: the last result of "Apply to Checked Pages", the
/// expanded section, the view before "Show the corrected image".
///
///  - copyToCheckedPages(page): ONE call of PDFOCRRegionEdits::copyPerspectiveToCheckedPages; its counts
///    are kept for the page and the revision (getCopyText) - nothing walks the pages here.
///  - setShowCorrectedImage(on): the working image is the corrected one (the corners are a value of the
///    effective configuration of the page, PDFOCRSession::getEffectiveConfiguration, which the canvas
///    renders), so "Show the corrected image" shows the view Working of the View menu (the corrected
///    working image only, as the old dialog - inventory PS05) and its end gives the view before back.
///    It ends the mode of the corners first (the mode needs the Original pane).
///
/// Signal changed() after a change of what it keeps (emitted last). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPerspectiveTool : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrPerspectiveTool(PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrPerspectiveTool() override;

    static constexpr const char* OBJECT_NAME = "ocrPerspectiveTool";

    /// The object of the workspace (created as its child at the first call); nullptr without a
    /// workspace or after its end
    static PDFAppOcrPerspectiveTool* get(PDFAppOcrWorkspace* workspace);

    /// The corners part of the canvas (it registers itself)
    PDFAppOcrPerspectiveCorners* getCorners() const;
    void setCorners(PDFAppOcrPerspectiveCorners* corners);

    /// "Apply to Checked Pages" of the page (see the class); the result is kept and returned
    PDFOCRPerspectiveCopy copyToCheckedPages(PDFInteger pageIndex);

    /// The sentence of the last copy of the page of the held revision (empty = none)
    QString getCopyText(PDFInteger pageIndex) const;

    bool isExpanded() const { return m_isExpanded; }
    void setExpanded(bool isExpanded);

    /// "Show the corrected image" (see the class)
    bool isShowCorrectedImage() const;
    void setShowCorrectedImage(bool isShown);

    /// The view the box goes back to when it is unchecked (nullopt = Side by side; R12b-11: forgotten on any change
    /// of the view the box did not make)
    const std::optional<PDFAppOcrPageView>& getViewBeforeCorrected() const { return m_viewBeforeCorrected; }

Q_SIGNALS:
    void changed();

private:
    void onViewOptionsChanged();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrPerspectiveCorners> m_corners;
    PDFInteger m_copyPage = -1;
    quint64 m_copyRevision = 0;
    PDFOCRPerspectiveCopy m_copy;
    bool m_isExpanded = false;
    bool m_isSettingView = false;           ///< The box itself changes the view now
    std::optional<PDFAppOcrPageView> m_viewBeforeCorrected;
};

/// THE SECTION "PERSPECTIVE CORRECTION" of the segment Image (frames convert-ocr-section-image collapsed,
/// -perspective expanded): the header with its chevron and its hint ("Photographed pages: drag the corners
/// of the document" collapsed, "Photographed pages" expanded) and the card: the check box "Correct the
/// perspective of this page" (on = the page has corners or its corners are being set; off -> the mode
/// ends and PDFOCRRegionEdits::clearPerspective; on without corners starts Set Corners), "Set Corners"
/// (perspective) and "Reset Corners" (the corners of the whole page: in the mode they go back to the page,
/// else the page has no correction - clearPerspective), "Apply to Checked Pages" (files; the one call of
/// PDFAppOcrPerspectiveTool::copyToCheckedPages), the sentence of the last copy and "Deskew is not applied
/// to corrected pages.", the check box "Show the corrected image".
///
/// Everything follows the CURRENT page of the workspace and is disabled with the reason of
/// PDFOCRRegionEdits::getPageSettingsGuard (the tooltip and the accessible description); Reset Corners,
/// Apply to Checked Pages and Show the corrected image also without corners, with that reason. One page is
/// read per change (nothing walks the pages). The corners are no undo steps: the section says nothing of
/// Undo; the check box and Reset Corners are the way back.
///
/// Follows the workspace, the state, the session, the arbiter, the view options and the perspective of the
/// tool (foreign senders: PDFDeferredDeletion::connect). Emits nothing. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPerspectiveBlock : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppOcrPerspectiveBlock(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrPerspectiveBlock() override;

    QToolButton* getExpandButton() const { return m_expandButton.data(); }
    PDFLabel* getHintLabel() const { return m_hint.data(); }
    QWidget* getContent() const { return m_content.data(); }
    QCheckBox* getCorrectCheckBox() const { return m_correct.data(); }
    QPushButton* getSetCornersButton() const { return m_setCorners.data(); }
    QPushButton* getResetCornersButton() const { return m_resetCorners.data(); }
    QPushButton* getApplyButton() const { return m_apply.data(); }
    PDFLabel* getResultLabel() const { return m_result.data(); }
    QCheckBox* getShowCorrectedCheckBox() const { return m_showCorrected.data(); }

private:
    void onExpandToggled(bool isExpanded);
    void onCorrectClicked(bool isChecked);
    void onSetCornersClicked();
    void onResetCornersClicked();
    void onApplyClicked();
    void onShowCorrectedClicked(bool isChecked);
    void onChanged();
    void onSessionPageChanged(qint64 pageIndex);

    /// The states of the controls for the current page
    void updateControls();

    /// Enables the control; a disabled one gets the reason as its tooltip and accessible description
    static void setAvailable(QWidget* control, bool isAvailable, const QString& toolTip, const QString& reason);

    PDFOCRDocumentState* getState() const;
    PDFInteger getCurrentPage() const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrPerspectiveTool> m_tool;
    QPointer<QToolButton> m_expandButton;
    QPointer<PDFLabel> m_hint;
    QPointer<QWidget> m_content;
    QPointer<QCheckBox> m_correct;
    QPointer<QPushButton> m_setCorners;
    QPointer<QPushButton> m_resetCorners;
    QPointer<QPushButton> m_apply;
    QPointer<PDFLabel> m_result;
    QPointer<QCheckBox> m_showCorrected;
};

/// The block of the section slot Image (after the block of O2)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPerspectiveSection : public PDFAppOcrSectionContribution
{
public:
    static constexpr int ORDER = 200;

    PDFAppOcrPerspectiveSection() = default;
    virtual ~PDFAppOcrPerspectiveSection() override;

    virtual int getOrder() const override { return ORDER; }
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const override;
};

/// The tool contribution: a corners part for the canvas of each open tool (none without a canvas)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPerspectiveContribution : public PDFAppOcrToolContribution
{
public:
    PDFAppOcrPerspectiveContribution() = default;
    virtual ~PDFAppOcrPerspectiveContribution() override;

    virtual void attach(const PDFAppOcrToolParts& parts) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRPERSPECTIVE_H
