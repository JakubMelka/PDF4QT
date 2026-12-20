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

#ifndef PDFAPPOCRWORDS_H
#define PDFAPPOCRWORDS_H

#include "pdfappglobal.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfcomponentbuttons.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"
#include "pdfocrreviewcursor.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QPushButton>
#include <QRectF>
#include <QString>
#include <QWidget>

#include <memory>

class QAbstractButton;
class QAction;
class QDialog;
class QMenu;

namespace pdf
{

class PDFAppOcrCanvasWords;
class PDFAppOcrEditBoxMode;
class PDFAppOcrTextLineMode;
class PDFAppOcrWordPopup;
class PDFAppOcrWorkspace;
class PDFOCRDocumentState;

/// The texts of the words on the canvas (the popup at the word, the modes, the menu items; frames
/// convert-ocr-review-popup*, -review-edit-box, -review-insert-word, -text-line*)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrWordTexts)

public:
    PDFAppOcrWordTexts() = delete;

    /// The confidence line of the popup: "61/100 · engine score · not in dictionary", "84/100 · score
    /// of the whole line", "Confidence is not available", "Manually corrected · original confidence 61/100"
    static QString getConfidenceText(const PDFOCRWord& word);

    /// The state of the word as the tree shows it: "To review", "Not reviewed", "Corrected",
    /// "Confirmed", "Not text"
    static QString getStateText(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria);

    /// "· recognized as “rnarket”" after the state of a corrected word (empty without another recognized text)
    static QString getRecognizedAsText(const QString& recognizedText);

    /// "Enter saves “developed” as Corrected and goes to the next word to review."
    static QString getSaveHint(const QString& typedText);

    /// "Restore Original – not available: the word is not corrected" (the reason without its final period, its
    /// first letter small)
    static QString getUnavailableText(const QString& name, const QString& reason);

    /// The names of the controls and of the menu items
    static QString getConfirmText();                ///< "Confirm"
    static QString getConfirmToolTip();             ///< "Confirm (Enter)"
    static QString getNotTextText();                ///< "Not Text"
    static QString getNotTextToolTip();             ///< "Not Text (Ctrl+Delete)"
    static QString getRestoreText();                ///< "Restore Original"
    static QString getMoreInPanelText();            ///< "More in Panel"
    static QString getMoreInPanelToolTip();         ///< "More in Panel – the word in the Review panel: line, box, merge, split, delete"
    static QString getEditBoxText();                ///< "Edit box"
    static QString getInsertWordText();             ///< "Insert word after…"
    static QString getAddTextLineText();            ///< "Add text line…"

    /// The status text and the help chip of the modes
    static QString getEditBoxHint(const QString& wordText);
    static QString getEditBoxHelp();
    static QString getTextLineHint();
    static QString getTextLineHelp();

    /// A refusal of a word, which is not on the shown page any more
    static QString getWordGoneText();

    /// A refusal of a box or of a drawn rectangle with no part on the page (R11b-9)
    static QString getOutsideOfPageText();
};

/// THE FIELD OF THE TEXT OF THE WORD in the popup: a field of the design (PDFLineEdit) that gives
/// no text away while copying is not allowed (decision D of the owner, PDFOCRReviewEdits::
/// getCopyTextGuard): Copy and Cut by the keys do nothing, the context menu has them disabled, the
/// selection is never dragged out, and the selection clipboard of X11 / Wayland is taken back. The
/// typed text stays editable either way.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordField : public PDFLineEdit
{
    Q_OBJECT

private:
    using BaseClass = PDFLineEdit;

public:
    explicit PDFAppOcrWordField(QWidget* parent);
    virtual ~PDFAppOcrWordField() override;

    bool isCopyAllowed() const { return m_isCopyAllowed; }
    void setCopyAllowed(bool isAllowed);

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void contextMenuEvent(QContextMenuEvent* event) override;

private:
    /// The selection clipboard of X11 / Wayland gets nothing of the field while copying is not allowed
    void releaseSelectionClipboard();

    bool m_isCopyAllowed = true;
};

/// THE QUICK CORRECTION AT THE WORD (frames convert-ocr-review-popup, -popup-edited, -popup-corrected,
/// -popup-word): a panel of the canvas (a child of the view, w 400) under the line of the current word
/// of the review cursor (above it without room below): the field with the text (focused, all of it
/// selected), the confidence line, the row "State" with the state of the word, the hint of a typed
/// text or the reason of a refusal, the buttons Confirm (Enter), Not Text (Ctrl+Delete), Restore
/// Original (disabled with the reason of PDFOCRReviewCursor::getCommandGuard) and the link More in
/// Panel. Shift+Enter and Ctrl+Right go to the previous and the next word to review; Esc closes it
/// without a change.
///
/// It keeps no word of its own: it shows the current word of the cursor (showWord) and every command
/// goes through PDFAppOcrCanvasWords::executeCommand (PDFOCRReviewCursor::execute). No nested event
/// loop. Owned by the view (its parent); closed only by PDFDeferredDeletion (the words part closes it
/// by retireLater). Emits nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordPopup : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int POPUP_WIDTH = 400;
    static constexpr int PADDING = 12;
    static constexpr int GAP = 8;
    static constexpr int RADIUS = 8;

    /// Between the line of the word and the popup; the least distance from the edges of the visible area
    static constexpr int ANCHOR_GAP = 8;
    static constexpr int EDGE_MARGIN = 8;

    explicit PDFAppOcrWordPopup(PDFAppOcrCanvasWords* words, QWidget* view);
    virtual ~PDFAppOcrWordPopup() override;

    /// Shows the current word of the cursor: a new word resets the field, the same word keeps what is
    /// typed. \returns false without a current word on the shown page (the caller closes the popup)
    bool showWord();

    /// The states, the guards and the place again (the review changed, the view moved); the field stays
    void refresh();

    /// The word the popup shows (invalid = none)
    const PDFOCRReviewWord& getWord() const { return m_word; }

    /// Shows the reason of a refused command (the hint line)
    void showRefusal(const QString& reason);

    /// The notice of a text typed in the field and not saved (the text of the panel, PDFAppOcrReviewPart::
    /// getNotSavedText); empty when the field holds no typed text (R11b-3)
    QString getDroppedText() const;

    /// The typed text is dropped on purpose (Esc): no notice
    void dropTypedText();

    PDFAppOcrWordField* getField() const { return m_field.data(); }
    PDFLabel* getConfidenceLabel() const { return m_confidenceLabel.data(); }
    PDFLabel* getStateLabel() const { return m_stateLabel.data(); }
    PDFLabel* getHintLabel() const { return m_hintLabel.data(); }
    QPushButton* getConfirmButton() const { return m_confirmButton.data(); }
    QPushButton* getNotTextButton() const { return m_notTextButton.data(); }
    QPushButton* getRestoreButton() const { return m_restoreButton.data(); }
    PDFTextLink* getMoreInPanelLink() const { return m_moreInPanelLink.data(); }

    /// The rectangle of the line of the word in the view, which the popup was placed at (tests)
    QRectF getAnchorRect() const { return m_anchorRect; }

    /// The popup lies above the line (no room below)
    bool isAbove() const { return m_isAbove; }

protected:
    virtual bool event(QEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void changeEvent(QEvent* event) override;

private:
    void onConfirmClicked();
    void onNotTextClicked();
    void onRestoreClicked();
    void onMoreInPanelClicked();
    void onTextEdited();

    /// A key of the popup (\p isOverride: the ShortcutOverride before it). \returns it is the popup's
    bool handleKey(QKeyEvent* event, bool isOverride);

    void updateTexts();
    void updatePlacement();

    /// The button of the popup with the keyboard focus (nullptr = none)
    QAbstractButton* getFocusedButton() const;

    QPointer<PDFAppOcrCanvasWords> m_words;
    QPointer<PDFAppOcrWordField> m_field;
    QString m_shownText;                            ///< The text of the word when the field was filled
    QPointer<PDFLabel> m_confidenceLabel;
    QPointer<PDFLabel> m_stateCaption;
    QPointer<PDFLabel> m_stateLabel;
    QPointer<PDFLabel> m_hintLabel;
    QPointer<QPushButton> m_confirmButton;
    QPointer<QPushButton> m_notTextButton;
    QPointer<QPushButton> m_restoreButton;
    QPointer<PDFTextLink> m_moreInPanelLink;
    PDFOCRReviewWord m_word;
    QString m_refusal;
    QRectF m_anchorRect;
    bool m_isAbove = false;
};

/// THE WORDS ON THE CANVAS (stage O3, package WORDS): the part of the canvas for one open tool, a child
/// of the canvas part (PDFAppOcrCanvasPart), made by the tool contribution of registerPart.
///
///  - THE HIT PROVIDERS Word and Handle (the arbiter's hit order): the words of the ONE shown page,
///    from its result when it matches the held revision (PDFAppOcrCanvasPart::getShownResult), in
///    the page space with the tolerance of the pointer; the point is tested against the quad of the
///    word (a rotated quad too), nothing is copied. Words answer only while the feature ReviewTab is
///    built (rule B); handles only while Edit box is active, on the corners of its box.
///  - A CLICK ON ANY WORD (owner 2026-11-29) - a press and a release within the drag distance -
///    makes it the current word of the cursor (setCurrentWord) and opens the popup at it. A drag
///    that starts on a word is no click: nothing is chosen. A press elsewhere closes the popup.
///    With the canvas focused, Enter or F2 opens the popup at the current word of the shown page.
///  - THE POPUP follows the cursor: currentWordChanged moves it to the new current word (also on
///    another page - the workspace shows that page) or closes it without one; a command that ends
///    the review closes it. "More in Panel" closes it and emits panelRequested (WIRE switches to the
///    tab Review; the cursor holds the word already).
///  - THE MODES (one active, the arbiter's rule; Esc ends it): Edit box (startEditBox) and Add text
///    line (startTextLine); Insert word after… is the dialog of its frame (startInsertWord). Every
///    edit asks PDFOCRReviewEdits::getPageEditGuard (the text line getTextLineGuard, before the
///    rectangle is drawn) and makes ONE call of PDFOCRSession (one undo step); a refusal is shown
///    with its reason (the status of the tool: a transient message, getLastRefusal) and the mode
///    does not start. A page change, a new revision, another current word (Edit box) and the retire
///    end the mode; a drag in progress writes nothing.
///  - THE MENU ITEMS (registerPart): More › WORD 10 Edit box, 50 Insert word after…, LINE 10 Add
///    text line…, and Add text line… of the page menu (order 210, a page without a result too) -
///    each disabled with the reason of its guard; a triggered item queues its start.
///
/// Ownership: a QObject child of the canvas part (closed with it); the hit providers and the modes
/// are its members (they leave the arbiter in their destructors, by the rule of the two sides); the
/// popup is a child of the view; a dialog is parented to the window and owned by this part
/// (PDFDeferredDeletion::setOwner). The workspace, the arbiter, the state and the cursor are held by
/// QPointer and connected by PDFDeferredDeletion::connect. The hook retire() leaves the arbiter (the
/// providers removed, an active mode of this part removed and dropped) and emits nothing. Signal
/// panelRequested, emitted last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasWords : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrCanvasWords(PDFAppOcrCanvasPart* canvas, PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrCanvasWords() override;

    /// The contributions of the package: the tool contribution (a words part for each canvas) and
    /// the menu items. The features are WIRE's (ReviewTab).
    static void registerPart();

    /// The words part of the canvas of the workspace (nullptr = none)
    static PDFAppOcrCanvasWords* get(PDFAppOcrWorkspace* workspace);

    /// The size of a handle of Edit box (pixels)
    static constexpr qreal HANDLE_SIZE = 8.0;

    /// The least size of a drawn text line or a box (pixels of the view)
    static constexpr qreal MINIMUM_DRAG_SIZE = 4.0;

    PDFAppOcrCanvasPart* getCanvas() const;
    PDFAppOcrWorkspace* getWorkspace() const;
    PDFAppOcrCanvasArbiter* getArbiter() const;
    PDFOCRDocumentState* getState() const;
    PDFOCRReviewCursor* getCursor() const;

    // ------------------------------------------------------------------ the hit test

    /// The word of the shown page at the point (kind Word) or nothing; a word that contains the point
    /// wins, else the nearest one within \p tolerance (the first in the reading order of equal ones)
    PDFAppOcrCanvasHit hitWord(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const;

    /// A corner handle of the box of Edit box at the point (kind Handle, id = the corner 0 - 3 of
    /// PDFOCRQuad, ownerId = the word) or nothing
    PDFAppOcrCanvasHit hitHandle(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const;

    /// The distance of the point from the quad (0 inside of it)
    static qreal getDistance(const PDFOCRQuad& quad, const QPointF& point);

    /// The crop box of the page in the canonical page space (the space of the words); empty without the page. A box
    /// and a drawn rectangle stay inside of it (R11b-9).
    QRectF getPageBounds(PDFInteger pageIndex) const;

    // ------------------------------------------------------------------ the popup

    /// Opens the popup at the current word of the cursor (on the shown page). \returns it is open
    bool openPopup();
    void closePopup();
    PDFAppOcrWordPopup* getPopup() const { return m_popup.data(); }
    bool isPopupOpen() const;

    /// A command of the popup on the current word (PDFOCRReviewCursor::execute); the popup follows
    /// the cursor or closes; a refusal is shown in the popup
    PDFOCRReviewCommandResult executeCommand(PDFOCRReviewCommand command, const QString& typedText);

    /// "More in Panel": the popup closes, panelRequested is emitted (last)
    void requestPanel();

    /// Confirm of the popup saves its typed text now (no notice of a dropped text)
    bool isConsumingText() const { return m_isConsumingText; }

    /// A typed text of the popup was dropped (another word, a press elsewhere, the cursor moved): the notice of the
    /// panel is told as a transient message of the host from the event loop (R11b-3)
    void noteDroppedText(const QString& notice);

    /// The notice told last (tests)
    const QString& getLastNotice() const { return m_lastNotice; }

    // ------------------------------------------------------------------ the modes

    /// Edit box of the word (frame convert-ocr-review-edit-box): the word becomes the current one and
    /// the mode starts; Refused with the reason of the guard (nothing starts)
    PDFOCRPartOutcome startEditBox(PDFInteger pageIndex, int wordId);

    /// Insert word after… the word (frame convert-ocr-review-insert-word): the dialog opens; Refused
    /// with the reason of the guard
    PDFOCRPartOutcome startInsertWord(PDFInteger pageIndex, int wordId);

    /// Add text line… on the page (frames convert-ocr-text-line-drawing, -text-line): the drawing
    /// starts after PDFOCRReviewEdits::getTextLineGuard; FingerprintUnknown asks the page pass to
    /// serve the page (nothing waits) and is Refused with its reason
    PDFOCRPartOutcome startTextLine(PDFInteger pageIndex);

    /// The rectangle of the text line is drawn: the dialog of its text opens (the mode calls it)
    void requestTextLine(PDFInteger pageIndex, const PDFOCRQuad& quad);

    /// Ends the active mode when it is one of this part
    void endMode();

    PDFAppOcrEditBoxMode* getEditBoxMode() const { return m_editBoxMode.get(); }
    PDFAppOcrTextLineMode* getTextLineMode() const { return m_textLineMode.get(); }

    /// The dialog of Insert word after… or of Add text line… while it is open
    QDialog* getDialog() const;

    /// The snippet of the drawn rectangle of the dialog Add text line (B7; cut from the image of the canvas)
    PDFOCRCanvasSnippets* getTextLineSnippets() const { return m_textLineSnippets; }

    /// The reason of the last refusal (shown in the status of the tool)
    const QString& getLastRefusal() const { return m_lastRefusal; }

    /// Shows a refusal: the status of the tool (a transient message) and getLastRefusal
    void showRefusal(const QString& reason);

    // ------------------------------------------------------------------ the pointer (the word provider)

    void onPointerPressed(const PDFAppOcrCanvasHit& hit);
    bool pressWord(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer);
    void moveWord(const PDFAppOcrCanvasPointer& pointer);
    void releaseWord(const PDFAppOcrCanvasPointer& pointer);
    void cancelWordPress();
    bool handleKey(QKeyEvent* event);
    bool isKeyWanted(const QKeyEvent* event) const;

    // ------------------------------------------------------------------ the menu items

    enum class Command
    {
        None,
        EditBox,
        InsertWord,
        AddTextLine
    };

    /// Adds the item of the command to the menu for the target (PDFAppOcrMenuContribution::populate).
    /// \returns the number of the actions added
    int populateMenu(QMenu* menu, Command command, const PDFAppOcrMenuTarget& target);

Q_SIGNALS:
    /// "More in Panel": the tab Review should be shown (WIRE connects it)
    void panelRequested();

    /// isPopupOpen has changed (the status of frame 65): queued, at most once per turn of the event
    /// loop, emitted only when the state differs from the last one told
    void popupChanged();

protected:
    virtual void retire() override;

private:
    void onCurrentWordChanged();
    void onReviewChanged();
    void onCurrentPageChanged();
    void onRevisionChanged();
    void onCanvasZoomChanged();
    void onMenuActionTriggered();
    void onCommandQueued();
    void onInsertWordAnswered(int code);
    void onTextLineAnswered(int code);
    void onPopupChangeQueued();
    void onCanvasImageReady();
    void onTextLineSnippetReady();
    void onNoticeQueued();

    /// Queues ONE check of isPopupOpen (popupChanged)
    void notifyPopupChanged();

    /// The guard of the command for the target (Done or Refused with the reason)
    PDFOCRPartOutcome getCommandGuard(Command command, const PDFAppOcrMenuTarget& target) const;

    /// The page shown is \p pageIndex (the canvas follows the current page of the workspace)
    bool showPage(PDFInteger pageIndex);

    /// Asks the page pass to serve the page (FingerprintUnknown): nothing waits
    void requestPageFingerprint(PDFInteger pageIndex);

    QPointer<PDFAppOcrCanvasPart> m_canvas;
    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    QPointer<PDFOCRDocumentState> m_state;
    QPointer<PDFOCRReviewCursor> m_cursor;
    QPointer<PDFAppOcrWordPopup> m_popup;           ///< A child of the view
    QPointer<QDialog> m_dialog;                     ///< Parented to the window, owned by this part
    QPointer<QObject> m_answer;                     ///< The answer of the open dialog (a replaced one answers nobody)

    // The click on a word
    PDFAppOcrCanvasHit m_pressHit;
    QPointF m_pressViewPoint;
    bool m_isPressMoved = false;

    // The item of a menu, whose start waits for the event loop
    Command m_pendingCommand = Command::None;
    PDFAppOcrMenuTarget m_pendingTarget;
    bool m_isCommandQueued = false;

    // The dialog of a text line: its page and its rectangle; of a word: the word after which
    PDFInteger m_dialogPage = -1;
    PDFOCRQuad m_dialogQuad;
    int m_dialogLineId = 0;
    int m_dialogWordId = 0;

    QString m_lastRefusal;

    // A typed text of the popup that was not saved (R11b-3): the notice waits for the event loop
    QString m_pendingNotice;
    QString m_lastNotice;
    bool m_isNoticeQueued = false;
    bool m_isConsumingText = false;

    // The snippet of the dialog Add text line (a child; B7)
    PDFOCRCanvasSnippets* m_textLineSnippets = nullptr;
    quint64 m_textLineSnippetKey = 0;

    // popupChanged: the check is queued, the state last told
    bool m_isPopupChangeQueued = false;
    bool m_wasPopupOpen = false;

    // The providers and the modes (members: they leave the arbiter in their destructors)
    std::unique_ptr<PDFAppOcrCanvasHitProvider> m_wordProvider;
    std::unique_ptr<PDFAppOcrCanvasHitProvider> m_handleProvider;
    std::unique_ptr<PDFAppOcrEditBoxMode> m_editBoxMode;
    std::unique_ptr<PDFAppOcrTextLineMode> m_textLineMode;
};

/// The hit provider of the words (kind Word): the words part answers (see PDFAppOcrCanvasWords)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordHitProvider : public PDFAppOcrCanvasHitProvider
{
public:
    explicit PDFAppOcrWordHitProvider(PDFAppOcrCanvasWords* words);
    virtual ~PDFAppOcrWordHitProvider() override;

    PDFAppOcrCanvasWords* getWords() const { return m_words; }

    virtual PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const override;
    virtual PDFAppOcrCanvasHit hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const override;
    virtual void pointerPressed(const PDFAppOcrCanvasHit& hit) override;
    virtual bool pressObject(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer) override;
    virtual void moveObject(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void releaseObject(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void cancelPointer() override;
    virtual bool keyPress(QKeyEvent* event) override;
    virtual bool isKeyWanted(const QKeyEvent* event) const override;

private:
    PDFAppOcrCanvasWords* m_words = nullptr;        ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
};

/// The hit provider of the handles of Edit box (kind Handle)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrHandleHitProvider : public PDFAppOcrCanvasHitProvider
{
public:
    explicit PDFAppOcrHandleHitProvider(PDFAppOcrCanvasWords* words);
    virtual ~PDFAppOcrHandleHitProvider() override;

    virtual PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const override;
    virtual PDFAppOcrCanvasHit hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const override;

private:
    PDFAppOcrCanvasWords* m_words = nullptr;        ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
};

/// The tool contribution of the package: a words part for the canvas of each open tool
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordsContribution : public PDFAppOcrToolContribution
{
public:
    PDFAppOcrWordsContribution() = default;
    virtual ~PDFAppOcrWordsContribution() override;

    virtual void attach(const PDFAppOcrToolParts& parts) const override;
};

/// One item of a menu (More, the page menu) of the package; the words part of the workspace adds it
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordsMenuItem : public PDFAppOcrMenuContribution
{
public:
    explicit PDFAppOcrWordsMenuItem(PDFAppOcrCanvasWords::Command command, int order);
    virtual ~PDFAppOcrWordsMenuItem() override;

    virtual int getOrder() const override { return m_order; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;

private:
    PDFAppOcrCanvasWords::Command m_command;
    int m_order = 0;
};

}   // namespace pdf

#endif // PDFAPPOCRWORDS_H
