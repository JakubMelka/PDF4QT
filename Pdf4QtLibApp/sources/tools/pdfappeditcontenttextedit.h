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

#ifndef PDFAPPEDITCONTENTTEXTEDIT_H
#define PDFAPPEDITCONTENTTEXTEDIT_H

#include "pdfappeditcontentitems.h"
#include "pdfappglobal.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontentdisplay.h"
#include "pdfcontenttext.h"
#include "pdfdeferreddeletion.h"

#include <QCoreApplication>
#include <QKeySequence>
#include <QLineF>
#include <QObject>
#include <QPainterPath>
#include <QPointer>
#include <QPolygonF>
#include <QString>
#include <QTimer>
#include <QTransform>

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class QInputMethodEvent;
class QKeyEvent;
class QMenu;
class QAction;

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentNoticeRequest;
class PDFAppEditContentRegistry;
class PDFAppEditContentScene;
class PDFContentEditSession;
enum class PDFAppToolCommandState;  // pdfdocumenttoolgui.h

// Edit Content, stage E2, package P22 (text on the canvas). Plan: zadani_gui.md 4.17 (the
// controller of typing over the text model of the core, the one permanent typing item, the keys,
// the input method, the caret and the selection by glyphs), 4.14 (ownership); pe2_packages.md,
// the note P22. The state of typing lives as long as the tool: the object of a service entry
// (PDFAppEditContentServiceEntry, PDFAppEditContentServiceIds::TEXT_EDITOR), a child of the
// context, which a rebuild of the parts (a change of the language) keeps.

/// The controller of typing in a text object (zadani_gui.md 4.17: PDFAppEditContentTextEditor).
/// Typing is a state of this object, not the keyboard focus: the card Text and its fields stay
/// usable while typing lasts, the focus may go there and back.
///
/// - **The text, the caret, the selected characters.** The edited text object (a TextObject of
///   the shown page container, kept selected in PDFAppEditContentSelection), its model
///   (PDFContentTextModel, read again after every change of the model of the session), the caret
///   and the anchor as positions of the model (0 ... item count; a spacer is an item), the text
///   of the input method, which is not committed yet (drawn underlined by the typing item, never
///   in the model).
/// - **Commands.** Every edit is one command of the core (PDFContentTextCommands::
///   createReplaceText: insertion, deletion, a line break; undo by words is the merge rule of the
///   core), executed by PDFAppEditContentContext::execute at the moment the user acts, only while
///   the text passes PDFAppEditContentContext::isNodeChangeable (the lock). The wrap of each
///   edited text is kept here (off for an existing text, on for a new block) and given to every
///   command of that text. R10-5: the wrap is kept with the undo step, which set it - the copy is
///   written only when the command was applied, and an undo / redo of that step (the step is known
///   by its first command, PDFContentUndoStack::getUndoStep / getRedoStep) gives the text the wrap
///   it had before / after the step.
/// - **The selection of objects** (R10-3): typing lasts only while the selection is exactly the
///   typed text; any other selection ends typing from the event loop (never inside of the
///   emission of PDFAppEditContentSelection::changed). A pending new text ends when an object is
///   selected.
/// - **After a change of somebody else** (an undo / redo, Find's Replace, a card - R10-7): the
///   caret stands at the end of the changed range of the items (the common prefix and suffix of
///   the models before and after, one linear pass) and the selected characters are dropped.
/// - **The assistive technologies** (R10-8): the start and the end of typing announce the mode,
///   a move of the caret the character at it, a selection of characters their count - one
///   announcement per turn of the event loop (PDFAppEditContentView::announce).
/// - **The caret blinks** by QStyleHints::cursorFlashTime (0: it does not blink); it is solid for
///   one period after a key or a move; the timer (a member, a child of this object) runs only
///   while typing.
/// - **The end of typing.** Esc, a press outside of the text (the view ends typing), another page,
///   Preview, a command, which removes the text or touches only other nodes (an undo of another
///   object: zadani_gui.md 4.17), the text locked or hidden (PDFContentEditSession::
///   editorStateChanged; an invalid node id of that signal means every node of its container), a
///   new session. Changes stay. The scene ends typing by PDFAppEditContentScene::endTyping (its
///   signal typingEnded reaches onTypingEnded here); the tool of typing returns to Select there.
/// - **Typing disabled** (PDFContentTextModel::isEditable false: a font without widths, vertical,
///   right-to-left text, ...): beginTyping refuses, the text stays selected and a notice says why.
/// - **A new text** (the tool Text): startNewText keeps the place of the first base line; the
///   first committed character creates the text object (PDFContentTextCommands::createAddText)
///   and typing goes on in it. Until then the keys of the view are taken by an event filter of
///   this object (no text object exists, so the scene has no typing yet).
///
/// Threads and ownership: GUI thread. The object of the service entry of this file, a child of the
/// context (created after the tab states, before the tools; deleted before the tab states). It
/// holds the context, the scene and the view by QPointer and connects to them by
/// PDFDeferredDeletion::connect (the scene and the view are parts: the end of the scene ends
/// typing without a signal, aboutToBeDeleted of its notifier is followed). The menu of a right
/// click inside of the text has this object as its owner (PDFDeferredDeletion::setOwner). Every
/// signal is emitted last; a call of the context may close the tool (the functions guard
/// themselves by QPointer).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTextEditor : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// The moves of the caret (zadani_gui.md 4.17: by glyphs, Ctrl by words, Home / End, Ctrl+Home /
    /// End, the lines)
    enum class Move
    {
        Left,
        Right,
        WordLeft,
        WordRight,
        LineStart,
        LineEnd,
        TextStart,
        TextEnd,
        LineUp,
        LineDown
    };

    /// The identifiers of the notices of typing (PDFAppEditContentNoticeRequest::id)
    static constexpr const char* NOTICE_NOT_EDITABLE = "text-not-editable";     ///< Typing disabled (State while the text is selected)
    static constexpr const char* NOTICE_FALLBACK_FONT = "text-fallback-font";   ///< A typed character went to a fallback font (event, frame -text-fallback)
    static constexpr const char* NOTICE_NO_FONT = "text-no-font";               ///< A typed character has no font (event, red, frame -text-missing-glyph)
    static constexpr const char* NOTICE_NO_UNICODE = "text-no-unicode";         ///< A selected glyph without a Unicode value (event, frame -text-no-unicode)
    static constexpr const char* NOTICE_ACTUAL_TEXT = "text-actual-text";       ///< An edit inside of a range with /ActualText (event)
    static constexpr const char* NOTICE_CLIPBOARD = "text-clipboard";           ///< The text of the clipboard cannot be pasted (event)

    /// Bound of the glyph and spacer children of the typing item (KE.1: items only for the line
    /// of the caret): at most this many around the caret
    static constexpr size_t MAXIMUM_GLYPH_ITEMS = 2000;

    /// The default size of a new text (points; PDFContentNewTextOptions)
    static constexpr PDFReal NEW_TEXT_FONT_SIZE = 12.0;

    explicit PDFAppEditContentTextEditor(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentTextEditor() override;

    /// The service of the context (nullptr: none registered, or the context is gone)
    static PDFAppEditContentTextEditor* get(const PDFAppEditContentContext* context);

    /// Out of line: QPointer<T>::data needs the whole type, which this header does not include (R32-9)
    PDFAppEditContentContext* getContext() const;

    // ------------------------------------------------------------- typing

    /// Typing in the text object begins (the tool of typing calls it from its activate): the text
    /// is selected, the scene shows the typing item; the caret is at the text position nearest to
    /// \p scenePoint, or at the end of the text without a point. \returns false - nothing begins -
    /// for a node, which is no text object of the shown page container, a text, which may not be
    /// changed (the lock), and a text, which cannot be edited (the notice NOTICE_NOT_EDITABLE says
    /// why).
    bool beginTyping(const PDFContentNodeReference& text, std::optional<QPointF> scenePoint = std::nullopt);

    /// Typing ends (changes stay); the scene ends it and tells onTypingEnded. Also the pending new
    /// text is canceled. Nothing, when nothing is typed.
    void endTyping();

    /// The tool of typing returns to Select from the event loop (its activate found nothing to type in: a text, which
    /// cannot be edited - the tool must not switch inside of its own activation)
    void requestSelectTool();

    bool isTyping() const { return m_node.isValid(); }
    const PDFContentNodeReference& getTextNode() const { return m_node; }
    const PDFContentTextModel& getModel() const { return m_model; }

    /// The caret and the anchor (positions of the model); the selected characters are the items
    /// between them
    size_t getCaret() const { return m_caret; }
    size_t getAnchor() const { return m_anchor; }
    bool hasSelection() const { return m_caret != m_anchor; }

    /// The selected items as (first, count); (caret, 0) without a selection
    std::pair<size_t, size_t> getSelection() const;

    /// The caret is drawn at the start of the next line (a position, which ends one line and
    /// starts the next one: Home, a click at the start of a line)
    bool isCaretAtLineStart() const { return m_isCaretAtLineStart; }

    /// The text of the selected items (PDFContentTextModel::getText of the range)
    QString getSelectedText() const;

    /// The object space of the text -> the default space of the page (= the scene)
    QTransform getTextMatrix() const;

    /// The caret in the coordinates of the scene (a null line without typing)
    QLineF getCaretLine() const;

    /// The single selected glyph without a Unicode value (the card Glyph); no value otherwise
    std::optional<size_t> getSelectedGlyphWithoutUnicode() const;

    /// The text of the input method, which is not committed yet, and its cursor in it
    const QString& getPreedit() const { return m_preedit; }
    int getPreeditCursor() const { return m_preeditCursor; }

    /// The items, which the last typed text wrote in a fallback font / without a font (the
    /// underline of frame -text-fallback, the empty box of frame -text-missing-glyph): the
    /// positions of the model, kept until the next command of another kind. A glyph of the model
    /// without a font is always marked. One binary search (R10-4).
    bool isFallbackItem(size_t item) const;
    bool isWithoutFontItem(size_t item) const;

    /// The marked items as sorted positions of the model (each once): the fallback glyphs of the
    /// last typed text; every glyph of the model without a font and those the last typed text
    /// wrote without a font (R10-4: the paint and the status text read the marks, not the items)
    const std::vector<size_t>& getFallbackItems() const { return m_fallbackItems; }
    const std::vector<size_t>& getWithoutFontItems() const { return m_withoutFontMarks; }

    /// The caret is drawn now (the blink, R10 item 18); the blink timer runs (only while typing
    /// with QStyleHints::cursorFlashTime > 0)
    bool isCaretVisible() const { return m_isCaretVisible; }
    bool isCaretBlinking() const { return m_caretTimer.isActive(); }

    // ------------------------------------------------------------- editing (one command each)

    /// Types \p text at the caret, replacing the selected characters (U+000A: a line break);
    /// the pending properties of the next character are given to the typed characters (one undo
    /// step with them). \returns the command was applied.
    bool insertText(const QString& text);

    /// Backspace / Delete; \p isWord: Ctrl (to the start of the word in front of the caret / to the
    /// end of the word behind it). A selection is deleted as a whole.
    bool deleteBackward(bool isWord);
    bool deleteForward(bool isWord);

    /// Moves the caret; \p isExtending (Shift) keeps the anchor
    void moveCaret(Move move, bool isExtending);

    /// The caret at a position (clamped); \p isExtending keeps the anchor
    void setCaret(size_t position, bool isExtending, bool isLineStart = false);

    /// The caret at the position nearest to a point of the scene (a click, a drag)
    void setCaretAt(const QPointF& scenePoint, bool isExtending);

    /// A double click: the word at the point; a triple click: its line; Ctrl+A: the whole text
    void selectWordAt(const QPointF& scenePoint);
    void selectLineAt(const QPointF& scenePoint);
    void selectAll();

    /// A key of the typing item (zadani_gui.md 4.17). \returns true = used.
    bool keyPress(QKeyEvent* event);

    /// The input method of the typing item: the preedit text is kept (drawn underlined), the
    /// committed text is typed
    void inputMethod(QInputMethodEvent* event);

    // ------------------------------------------------------------- the routed commands of the application

    /// Select All, Copy, Cut, Paste, Delete while typing (PDFAppEditContentTool::
    /// getApplicationCommandState of the tools of this package): Enabled while typing (Copy and Cut
    /// with a selection only), NotHandled otherwise. Never reads the clipboard.
    PDFAppToolCommandState getCommandState(const QString& commandId) const;

    /// Runs the command (from the event loop, by the context)
    void handleCommand(const QString& commandId);

    /// The plain text of the clipboard inside of a text (the own format of the clipboard is P23's)
    bool copy();
    bool cut();
    bool paste();

    /// The plain text of the clipboard as it can be typed: CR LF and CR are line breaks, a tab is a
    /// space; empty (nothing is pasted) for a text longer than PDFContentTextModel::
    /// MAXIMUM_TEXT_LENGTH or with a refused character (hostile input, zadani_overeni.md 6.2)
    static QString getPastedText(const QString& clipboardText);

    // ------------------------------------------------------------- properties (the card Text)

    /// The properties set by the card Text: while typing with a selection - the selected
    /// characters (SetTextProperties of the range); while typing without one - the next typed
    /// character (kept until the caret moves); otherwise every text object of the changeable
    /// selection as a whole (one macro). The line spacing (leading) is a property of the lines of
    /// the whole text, as the card shows it: while typing it is set for the whole typed text. While
    /// a new text is pending: the properties of its first character (R10 item 14). A font or a
    /// size set here is remembered for the next new text of the tool.
    /// \returns a command was applied (or the properties kept).
    bool setProperties(const PDFContentTextProperties& properties);

    /// The properties of the next typed character (empty = none)
    const PDFContentTextProperties& getPendingProperties() const { return m_pendingProperties; }

    /// The wrap of a text: the one set here (a new block, Wrap text of the card), else off
    PDFContentTextWrapOptions getWrap(const PDFContentNodeReference& text) const;

    /// The wrap of the texts of the changeable selection (the card): the text is laid out again.
    /// R10-6: a wrap without a width (wrap.width <= 0) takes the width of each text - its own
    /// wrap width, else its widest line (PDFAppEditContentTextCards::getLineWidth). Of a pending
    /// new text: the wrap of its block (off; on only with the width of its block). One undo step
    /// ("Wrap text"); the selection of the user is given back after it.
    bool setWrap(const PDFContentTextWrapOptions& wrap);

    /// The width of the wrapped typed text from its width handles (R10 item 16): \p width along its
    /// base line (points of the default space of the container); \p leadingShift moves the text along
    /// its base line by so many points first (the leading handle: the trailing edge stays). One undo
    /// step ("Wrap text"). \returns applied.
    bool setBlockWidth(PDFReal width, PDFReal leadingShift);

    // ------------------------------------------------------------- a new text (the tool Text)

    /// A new text begins at a point of the scene (the start of its first base line); \p width: a
    /// block of the width (the drag of the tool), its lines wrap. The first committed character
    /// creates the text object. \returns false while the editing is not allowed.
    bool startNewText(const QPointF& scenePoint, std::optional<PDFReal> width);

    /// The pending new text ends without a text object
    void cancelNewText();

    bool isNewTextPending() const { return m_isNewTextPending; }
    const QPointF& getNewTextOrigin() const { return m_newTextOrigin; }
    const std::optional<PDFReal>& getNewTextWidth() const { return m_newTextWidth; }

    /// The font family and the size the first character of a new text gets (R10 item 14): the
    /// pending properties of the card, else the last font / size the user set by the card in this
    /// tool, else the font of the user interface (frame -text-new-box: Inter) at NEW_TEXT_FONT_SIZE
    QString getNewTextFamily() const;
    PDFReal getNewTextFontSize() const;

    /// The wrap of a pending new text (on with the width of the block of the drag)
    PDFContentTextWrapOptions getNewTextWrap() const;

    /// The text object of the last new text, which this object created (the tests; not valid = none)
    const PDFContentNodeReference& getLastNewText() const { return m_lastNewText; }

    // ------------------------------------------------------------- the menu inside of the text

    /// The menu of a right click inside of the typed text (owner 2026-11-28, item 7 of the frames:
    /// Cut, Copy, Paste, Select All with their keys; by popup(), the rows call the routed commands
    /// of the application from the event loop)
    void openMenu(const QPoint& globalPosition);
    QMenu* getMenu() const { return m_menu.data(); }

    /// Key text of a command for the menu (the shortcut of the application, else the standard key)
    static QKeySequence getCommandKey(const PDFAppEditContentContext* context, const QString& commandId);

    // ------------------------------------------------------------- shared with Find and Replace

    /// The notice of a character, which a typed text or a replacement of Find writes in a fallback
    /// font (PDFContentTextEncoding::Fallback: frame -text-fallback, a warning, NOTICE_FALLBACK_FONT)
    /// or which no font has (WithoutFont: frame -text-missing-glyph, an error, NOTICE_NO_FONT) - one
    /// text for both callers. \p fontName is the font at the place of the character (the core does
    /// not tell which family of the system the fallback font is made from, so it names that one
    /// too). An event notice; for another encoding the request has an empty id (nothing to show).
    static PDFAppEditContentNoticeRequest createEncodingNotice(PDFContentTextEncoding encoding, char32_t character, const QString& fontName);

    /// The number of the characters of the items [first, first + count) as the card Selection, the
    /// status bar and the announcement of typing count them (frames -text-caret, -text-selection:
    /// spaces included): the code points of PDFContentTextModel::getText of the range without the
    /// line breaks (a spacer, which reads as a space, is one), and one for each glyph without a
    /// Unicode value (it is a character of the text, though getText leaves it out). One pass.
    static int getCharacterCount(const PDFContentTextModel& model, size_t first, size_t count);

Q_SIGNALS:
    /// The caret, the selected characters, the preedit text, the model of the text or typing changed
    void stateChanged();

protected:
    virtual void retire() override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /// The scene of the context, connected (typingEnded, its end); nullptr = none
    PDFAppEditContentScene* getScene();

    /// The model of the text read again from the session (after a change); the caret clamped
    void reloadModel();

    /// The typing item is told to update; stateChanged is emitted (last)
    void notifyChanged();

    /// The command of the text is executed (the lock checked); \returns applied
    bool executeTextCommand(const PDFContentCommandPointer& command);

    /// Replaces the items [first, first + count) by the text (typing, paste, delete)
    bool replace(size_t first, size_t count, const QString& text);

    /// The line, which begins at \p position, joined to the line before it (JoinLines of the core: Backspace at the
    /// start of a line, Delete at the end of a line); the caret at the place of the removed line break
    bool joinLines(size_t position);

    /// The first new text character: the text object is created, typing begins in it
    bool createNewText(const QString& text);

    /// Notices after a typed text: a fallback font, a character without a font, /ActualText
    void showTypingNotices(const std::vector<PDFContentTextEncoding>& encodings, const QString& text, size_t position, bool isInActualText);

    /// The card Glyph is requested exactly while one glyph without a Unicode value is selected
    void updateGlyphCard();

    /// The selection of the user given back after a macro over more texts (a command of the core asks to select the
    /// text it changed: PDFContentEditSession::selectionChangeRequested); the nodes, which do not exist, are left out
    void restoreSelection(const std::vector<PDFContentNodeReference>& nodes);

    /// The positions of the line above / below the caret at its x
    size_t getVerticalPosition(bool isUp) const;

    /// Typing ends from the event loop (a change of another node, the text locked or hidden: never inside of the
    /// emission of the session)
    void queueEnd();
    void onQueuedEnd();
    void onQueuedSelectTool();

    void onTypingEnded(const pdf::PDFContentNodeReference& textObject);
    void onSceneAboutToBeDeleted(QObject* object);
    void onViewAboutToBeDeleted(QObject* object);
    void onModelChanged(const pdf::PDFContentChange& change);
    void onEditorStateChanged(const pdf::PDFContentNodeReference& node);
    void onSessionReplaced();
    void onPageChanged();
    void onMenuTriggered(QAction* action);
    void connectSession();
    void clearState();

    /// The typed text has no glyph left at the end of typing: it is deleted by a command from the event loop
    void deleteIfEmpty();
    void installViewFilter();
    void removeViewFilter();

    /// The tool of typing (or the tool Text) returns to Select / ends its gesture (the end of typing)
    void leaveTypingTool();

    /// Typing ends as by Esc, from the event loop (a queued end: another node changed, the lock, the selection)
    void endTypingFromEventLoop();

    /// R10-3: the selection of objects changed - typing is checked from the event loop
    void onSelectionChanged();
    void onQueuedSelectionCheck();

    /// The editing is about to stop (Preview, a run: PDFAppEditContentContext::editingAboutToStop): a typed text left empty
    /// is deleted now, while the editing is still allowed (its own undo step). Undo, a switch of the tool or of the page
    /// and a change of the language do not stop the editing: they keep the empty text, typing goes on or ends normally.
    void onEditingAboutToStop();

    /// R10-14: the menu inside of the text is closed (typing ended: its rows would act on the objects)
    void closeMenu();

    /// R10-8: the state of typing told to the assistive technologies (one announcement per turn, by the view)
    void announceState();

    /// R10 item 18: the blink of the caret
    void restartCaretBlink();
    void onCaretTimer();

    /// R10-5: the wrap kept with the undo steps
    struct WrapChange
    {
        PDFContentNodeReference text;
        PDFContentTextWrapOptions before;
        PDFContentTextWrapOptions after;
    };

    struct WrapStep
    {
        std::weak_ptr<PDFContentCommand> command;   ///< The first command of the step (its identity)
        std::vector<WrapChange> changes;
    };

    /// The step on the top of the undo stack (just applied by this object) set these wraps
    void recordWrapStep(std::vector<WrapChange> changes);

    /// An undo / redo of a step with wraps gives its texts the wraps before / after it (called at every change of the
    /// model, before anything reads a wrap)
    void followUndoStack();

    /// The wraps of the texts of a new text (the tool Text) and a remembered font of the card
    void rememberFont(const PDFContentTextProperties& properties);

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentScene> m_scene;               ///< The scene connected
    QMetaObject::Connection m_sceneNotifierConnection;
    QPointer<QObject> m_filteredView;                       ///< The view filtered while a new text is pending
    QMetaObject::Connection m_viewNotifierConnection;
    QPointer<QMenu> m_menu;

    PDFContentNodeReference m_node;                         ///< The text typed in (not valid = none)
    PDFContentTextModel m_model;
    size_t m_caret = 0;
    size_t m_anchor = 0;
    bool m_isCaretAtLineStart = false;
    QString m_preedit;
    int m_preeditCursor = 0;
    PDFContentTextProperties m_pendingProperties;
    std::vector<size_t> m_fallbackItems;                    ///< Sorted (the typed positions ascend)
    std::vector<size_t> m_withoutFontItems;                 ///< Sorted: typed without a font
    std::vector<size_t> m_withoutFontMarks;                 ///< Sorted union of m_withoutFontItems and the glyphs of the model without a font
    std::map<PDFContentNodeReference, PDFContentTextWrapOptions> m_wraps;
    std::vector<WrapStep> m_wrapSteps;                      ///< Bounded by the steps of the undo stack (expired ones are dropped)
    std::weak_ptr<PDFContentCommand> m_knownUndoCommand;    ///< The first command of the undo / redo step at the last change
    std::weak_ptr<PDFContentCommand> m_knownRedoCommand;
    bool m_isSelectionCheckQueued = false;
    bool m_isSelectionChangedByUser = false;                ///< A change of the selection since the check was queued came from outside of a command
    bool m_isModelChangeTurn = false;                       ///< The model changed in this turn (the selection request of the session follows)
    bool m_isRestoringSelection = false;                    ///< The selection check gives the selection back to the typed text
    std::optional<QString> m_lastFontFamily;                ///< The last font the user set by the card (a new text takes it)
    std::optional<PDFReal> m_lastFontSize;
    QTimer m_caretTimer;                                    ///< A child of this object (setParent in the constructor)
    bool m_isCaretVisible = true;
    bool m_wasAnnouncedTyping = false;                      ///< The last announcement told typing
    size_t m_announcedCaret = size_t(-1);
    size_t m_announcedAnchor = size_t(-1);
    bool m_isExecuting = false;                             ///< A command of this object runs (its change is its own)
    bool m_isEnding = false;                                ///< endTyping runs
    bool m_isEndQueued = false;                             ///< onQueuedEnd is posted
    PDFContentNodeReference m_queuedEndNode;                ///< The text, whose typing onQueuedEnd ends
    PDFContentNodeReference m_removedNode;                  ///< The typed text was removed by a change (its state is forgotten); the queued typingEnded of the scene leaves the tool without deleting it

    bool m_isNewTextPending = false;
    QPointF m_newTextOrigin;
    std::optional<PDFReal> m_newTextWidth;
    PDFContentTextAlignment m_newTextAlignment = PDFContentTextAlignment::Left;
    PDFContentNodeReference m_lastNewText;
};

/// The one permanent typing item (zadani_gui.md 4.17, the contract of PDFAppEditContentTypingItem):
/// it draws the typed text (the scene hides the item of the text object), the frame of the object,
/// a box for each other line, the caret, the selected characters, the preedit text underlined,
/// the underline of the fallback glyphs and the empty box of a glyph without a font with their
/// labels; the glyphs and spacers of the line of the caret are its children (KE.1), which accept
/// no events and are given to PDFAppEditContentScene::retireTypingChild when they go. It forwards
/// the keys, the input method and the mouse to the controller (PDFAppEditContentTextEditor), which
/// it finds by the context at every event.
///
/// Threads and ownership: not a QObject; owned by the scene (an overlay), GUI thread. It holds the
/// context by QPointer and node identifiers only.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTextEditItem : public PDFAppEditContentTypingItem
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentTextEditItem)

public:
    explicit PDFAppEditContentTextEditItem(PDFAppEditContentContext* context);
    virtual ~PDFAppEditContentTextEditItem() override;

    virtual QRectF boundingRect() const override;
    virtual void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;
    virtual QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    virtual bool isTypingHit(const QPointF& scenePoint) const override;

    virtual void typingMousePress(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void typingMouseMove(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void typingMouseRelease(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void typingMouseDoubleClick(QMouseEvent* event, const QPointF& scenePoint) override;
    virtual void typingStarted(const PDFContentNodeReference& textObject) override;
    virtual void typingStopped() override;
    virtual void typingContentChanged(const PDFContentChange& change) override;

    /// The state of the controller changed: the geometry and the children are read again. R10-12:
    /// the display text, its glyph paths and the boxes of the lines are read again only for a new
    /// version of the container (or another text); a move of the caret updates the caret only.
    void refresh();

    /// The display text was read again (a new version of the container) so many times (the tests
    /// of R10-12)
    int getTextReadCount() const { return m_textReadCount; }

    /// The glyph and spacer children of the line of the caret (tests)
    int getGlyphItemCount() const { return int(m_glyphItems.size()); }

    /// The paints of the item and the glyphs they have drawn (filled, stroked or as a cell) so far (the tests of the
    /// cost of the blink: the blink of the caret repaints the rectangle of the caret only)
    int getPaintCount() const { return m_paintCount; }
    int getGlyphFillCount() const { return m_glyphFillCount; }

    /// The rectangle of the caret for the input method (the coordinates of the item)
    QRectF getCaretRectangle() const;

    /// The center of the side handle of the width of a wrapped text (frames -text-new-box, -text-wrap), in the scene; no
    /// value while the text does not wrap. Both handles drag (R10 item 16): the trailing one changes the width, the
    /// leading one moves the start of the lines and keeps the trailing edge. The handles stand on the base line
    /// direction of the text (a rotated or skewed text: in its own space), at the middle of its lines.
    std::optional<QPointF> getWidthHandle() const;
    std::optional<QPointF> getLeadingWidthHandle() const;

    /// The width dragged by the handle (points), no value while no drag runs
    const std::optional<PDFReal>& getDraggedWidth() const { return m_draggedWidth; }

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void keyReleaseEvent(QKeyEvent* event) override;
    virtual void inputMethodEvent(QInputMethodEvent* event) override;

private:
    PDFAppEditContentTextEditor* getEditor() const;
    void retireChildren();

    /// The block space of the typed text: the line space of its first line in the scene (origin = the start of the
    /// first line, x along its base line), the scale of a unit along x in points; false without lines
    bool getBlockSpace(QTransform* blockToScene, qreal* xScale, qreal* middleY) const;

    /// The x of a point of the scene in the block space, in points along the base line
    std::optional<qreal> getBlockX(const QPointF& scenePoint) const;

    QPointer<PDFAppEditContentContext> m_context;
    PDFContentDisplayTextPointer m_text;            ///< The display text of the typed text object
    std::vector<QPainterPath> m_glyphPaths;         ///< The paths of the glyphs of m_text (R10-12: once per version)
    std::vector<QRectF> m_glyphBoxes;               ///< The box of each glyph of m_text in the scene (its path, else its cell); the paint skips the glyphs outside of the exposed rectangle
    int m_paintCount = 0;
    int m_glyphFillCount = 0;
    PDFContentNodeReference m_textNode;             ///< The text and the version m_text, the paths and the boxes belong to
    quint64 m_textVersion = 0;
    int m_textReadCount = 0;
    QRectF m_linesBox;                              ///< The box of the lines of that version (scene)
    qreal m_blockMiddleY = 0.0;                     ///< The middle of the lines in the line space of the first line
    bool m_isLeadingDrag = false;                   ///< The leading handle is dragged
    QRectF m_boundingRect;
    QRectF m_objectBox;                             ///< The box of the lines (scene)
    std::vector<QPolygonF> m_lineBoxes;             ///< Each line (scene)
    std::vector<QGraphicsItem*> m_glyphItems;       ///< The children of the line of the caret
    size_t m_glyphLine = size_t(-1);                ///< The line of the children
    quint64 m_glyphVersion = 0;                     ///< The version of the container of the children
    int m_clickCount = 0;                           ///< A triple click: the press after a double click
    qint64 m_lastDoubleClick = 0;
    bool m_isDragging = false;
    bool m_isWidthDragging = false;                 ///< The handle of the width is dragged
    qreal m_widthDragStart = 0.0;                   ///< The x of the press (the block space, points along the base line)
    PDFReal m_widthDragStartWidth = 0.0;            ///< The width of the wrap at the press
    std::optional<PDFReal> m_draggedWidth;
};

/// The entries of this file for the registry
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTextEdit
{
public:
    PDFAppEditContentTextEdit() = delete;

    /// Adds the entries of this file (PDFAppEditContentBuiltins::registerAll calls it): the
    /// service TEXT_EDITOR and the overlay of the typing item
    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTEXTEDIT_H
