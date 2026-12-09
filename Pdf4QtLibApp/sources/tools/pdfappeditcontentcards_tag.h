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

#ifndef PDFAPPEDITCONTENTCARDS_TAG_H
#define PDFAPPEDITCONTENTCARDS_TAG_H

#include "pdfappeditcontentregistry.h"
#include "pdfappglobal.h"
#include "pdfcontentcommands.h"
#include "pdfcontentnode.h"
#include "pdfcontentstructure.h"
#include "pdfdeferreddeletion.h"

#include <QMenu>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRectF>
#include <QSize>
#include <QString>

#include <optional>
#include <utility>
#include <vector>

class QAction;
class QWidget;

namespace pdf
{
class PDFAppEditContentContext;
class PDFAppEditContentRegistry;
class PDFAppEditContentStructureService;

// Edit Content, stage E5, package P52b (the cards of the tags). Plan: zadani_gui.md 4.19; zadani.md 2.9, 12.8
// ("GUI"); the frames -structure, -structure-move (the right panel), -structure-tag-selection, -structure-artifact,
// and the card Layer and tag of edit-content-v2 - texts and measures in pe5_figma_texts.md, the decisions of the
// coordinator of 2026-12-07 in pe5_packages.md. Core: pdfcontentcommands_structure.h (contracts 2 - 5),
// pdfcontenttagging.h (contract 7), pdfcontentstructuretypes.h. THE SKELETON K5 wrote this text and a registration,
// which registers nothing; P52b writes the classes into this header and its .cpp (a header with Q_OBJECT ends its
// .cpp with #include "moc_pdfappeditcontentcards_tag.cpp").
//
// =====================================================================================================================
// CONTRACT 9 - THE CARDS OF THE TAGS
// =====================================================================================================================
//
// What every card reads: PDFAppEditContentContext::getStructureSelection (the one place of the selected tag), the
// structure model of the session (PDFContentEditSession::getStructure; nullptr: the card shows nothing to edit) and
// PDFAppEditContentStructureService::getPageContentOf(context) for what is on the shown page. A card follows
// structureSelectionChanged, modelChanged (isStructureChanged) and structureLoaded of the session, sessionReplaced
// and - for the content lists - pageContentChanged of the service, by PDFDeferredDeletion::connect; it changes the
// model only by commands through PDFAppEditContentContext::execute / requestExecute, ONE command = one Undo step
// per edit.
//
// What this file registers (PDFAppEditContentTagCards::registerParts):
//  (1) THE CARD ENTRY PDFAppEditContentCardIds::TAG - isShown while the structure selection has elements; isExclusive
//      true (the stack then starts with it: the frame -structure has no card Selection). Its widget holds three
//      cards, as the card Layer of E4 holds three:
//      - Tag: Type (a combo of ALL the offered types, PDFContentStructureTypes::getOfferedTypes, with BARE names;
//        when the element has a type, which is not offered - a dropped type of PDF 1.7 or a type of the document -
//        the combo has that one too, shown by PDFContentStructureTypes::getElementText, e. g. "Heading1 (H1)", and
//        chooses it), Alternate text, Actual text, Title, Language (an EDITABLE combo: the languages the frame lists,
//        any text can be typed; the text is /Lang as typed, the core does not check it). More elements selected: a
//        field with different values shows Mixed (the placeholder) and an edit sets all of them (ONE SetTagProperties
//        of the list).
//      - A text field is committed by Enter and by the loss of the focus (one SetTagProperties with that one
//        member; the same text as before: no command), Esc restores it. A PENDING text (typed, not committed) is
//        committed by PDFAppEditContentContext::pendingEditsCommitRequested (before Undo, Apply, a switch of the
//        page or of the tool) and by editingAboutToStop, and BEFORE the card shows another element: the card keeps
//        the elements its fields belong to and, at structureSelectionChanged, first commits the pending text to
//        THOSE elements (when the model still has them), then shows the new ones. pendingEditsDiscardRequested
//        drops it. A field never writes into an element it was not showing.
//      - Content of the tag: the objects of the element on the shown page (PDFContentTaggedPage::getItem(element)
//        ->objects; without descendants - the descendants have their own rows in the tree), read-only rows bounded
//        like the rows of the tab (1000, then "... and N more"); the count line of the frame. Content on other
//        pages is told by one line ("Content on other pages"), when the element has content items of other pages
//        (the children of the element in the model, no page is loaded for it).
//      - Actions: Select on Page (TAG_SELECT_ON_PAGE: the objects of the selected elements AND of their descendants
//        on the shown page - PDFContentTagging::getNodesOfElement(..., true) - become the selection of content
//        objects, the changeable ones; the structure selection is then cleared by the context; disabled, when there
//        is none), Remove Tag (TAG_REMOVE: DeleteTag of the selected elements with
//        PDFContentStructureChange::Removal::DetachContent, no question; afterwards the structure selection is the
//        parent of the first removed element, when it is no root, else empty).
//      - The group Table (zadani.md 12.8; no frame - built from the rows the card has): shown, when EVERY selected
//        element is a cell (PDFContentStructureModel::getTableAttributes(element).isCell). Scope (a combo None,
//        Row, Column, Both; shown only when every selected element is a TH), Headers (a multi choice of
//        PDFContentStructureModel::getTableHeaderCells(table) of the same table - each row shows the text of the
//        header cell: its /ActualText, else its /Alt, else its /T, else its type with its number among the header
//        cells ("TH 3"); a header of /Headers, which names no element (PDFContentTableHeader::element == -1), is
//        shown as "Missing header (<identifier>)", checked, and leaves the list when the user unchecks it; shown
//        only when the selected cells are of ONE table), Row span, Column span (spin boxes 1 ...
//        PDFContentStructureModel::MAXIMUM_SPAN). A value from a class (PDFContentTableAttributes::Source::Class) is
//        shown as any value; Mixed for different values. Each edit is ONE SetTagProperties with that one member.
//  (2) THE CARD ENTRY PDFAppEditContentCardIds::ARTIFACT - isShown while the structure selection is the artifacts;
//      isExclusive true. Its widget: its own head card in the form of the card Selection ("Artifacts · N objects"
//      and the names of the frame), Artifact (Type: a combo None + PDFContentStructureTypes::getArtifactTypes;
//      Subtype: a combo None + getArtifactSubtypes(type), enabled only for Pagination; both show Mixed, when the
//      artifacts of the page differ; a choice is ONE MarkArtifact of the objects of all the artifacts of the page
//      with the chosen type and subtype - a mixed other value becomes None), Actions (Tag as... - the menu of the
//      types as TAG_AS, for the objects of the artifacts -, Select on Page: ARTIFACT_SELECT_ON_PAGE). The note of
//      the frame, which names Add Page Numbers, is a text only.
//  (3) THE CARD ENTRY PDFAppEditContentCardIds::TAG_ACTIONS - the card Actions of a selection of content objects:
//      isShown while the selection of content objects is not empty, Preview is off and
//      PDFAppEditContentOptions::LEFT_TAB is TAB_STRUCTURE (the decision of the coordinator: the buttons belong to
//      the tab Structure; the full set of the other cards stays). Buttons Tag as... (opens the menu of TAG_AS by
//      popup() - no nested event loop -, the choice goes through PDFAppEditContentContext::triggerAction) and Mark
//      as Artifact (MARK_ARTIFACT). The amber event notice "Not tagged" of the frame (PDFAppEditContentContext::
//      showNotice) is shown, when the tab Structure is current and the selection holds an object, which is not
//      tagged; it is hidden with the selection.
//  (4) THE CARD ROW ENTRY of the card PDFAppEditContentCardIds::LAYER_AND_TAG (PDFAppEditContentCardRowEntry; the
//      card of P42 creates the row of every entry - checked by K5: pdfappeditcontentcards_layer.cpp asks
//      PDFAppEditContentRegistry::getCardRows and a row may hold any widget): the row Tag - in EVERY tab - is a
//      combo: None, the short list of the menu (PDFContentStructureTypes::getMenuTypes with getMenuText), and,
//      when the selection has one tag, which is not in the list, that tag (getElementText); Mixed, when the
//      objects differ (PDFContentTagging::getTagOfNode of each selected object; an artifact shows "Artifact").
//      Choosing None is UNTAG, choosing a type is TagContent into a NEW element of the type (TAG_AS with the choice
//      of the type), choosing the value it has does nothing. The combo never targets an existing element (that is
//      the drop onto a row of the tab).
//  (5) THE ACTIONS TAG_AS (the context menu row "Tag as" with the submenu, GROUP_ASSIGN after Move to Layer; its
//      choices, in the order of the frame: CHOICE_TYPE_PREFIX + each of getMenuTypes with getMenuText; CHOICE_ARTIFACT
//      "Artifact" with isSeparatorBefore; CHOICE_MORE "More Types..." (U+2026) with isSeparatorBefore), MARK_ARTIFACT,
//      UNTAG, TAG_REMOVE, TAG_SELECT_ON_PAGE, ARTIFACT_SELECT_ON_PAGE. triggerChoice: a type -> ONE
//      createTagContent(changeable selection, type); CHOICE_ARTIFACT -> createMarkArtifact (generic); CHOICE_MORE ->
//      the list of ALL offered types (getOfferedTypes; "P · paragraph" texts) in a popup menu of the tool (built as
//      the menu Tag as itself, grouped by PDFContentStructureTypeInfo::Category with separators; opened by popup(),
//      never by exec, no dialog), whose choice triggers TAG_AS with the type. After TagContent into a new element the structure selection is NOT changed (the objects stay
//      selected; the tab marks the row of the new tag as current by its own rule).
//      Enabled: the editing is allowed, the changeable selection is not empty and the edited container is a PAGE
//      (not a form or a pattern cell of an isolation level: the core refuses there, the action is disabled).
//  A refused command: its text is shown as every refusal of the tool (commandRefused).
//  Status texts: the frames -structure-tag-selection and -structure-artifact (setPartStatusText of this file's part
//  id "tag-cards"; the tab has its own).
//  Lifetime: cards are parts (built again by the shell, retired by the stack); no lambda, member slots; a button
//  runs its action through triggerAction (from the event loop); emit last; no nested event loop.
//  Bounds: 1000 rows per list; the header cells by MAXIMUM_TABLE_CELLS (the core); no walk of a container here.
//  Test rows (UnitTestsAppToolContentTag): tagCardShownAlone (structure selection of one element: the stack is
//  [tag], no selection card), tagCardFields (the five values of a model element), tagCardTypeNotOffered ("Sect" and a
//  role-mapped "Heading1 (H1)" are in the combo and chosen), tagCardEditTitle (Enter: one SetTagProperties, one undo
//  step, the model has /T), tagCardSameTextNoCommand, tagCardPendingBeforeUndo, tagCardPendingBeforeOtherElement
//  (the typed text lands in the element the field showed, not in the new one), tagCardPendingElementGone (the
//  element was removed meanwhile: no command, no crash), tagCardMixed, tagCardContentRows, tagCardSelectOnPage (the
//  element and its child: the objects of both), tagCardRemoveTag (DetachContent; the parent selected), tableGroupShown
//  (TD: no Scope; TH: Scope), tableHeadersChoice (two TH of the same table offered, the one of a nested table not),
//  tableHeaderMissing, tableSpanEdit, tableMixed, artifactCardShownAlone, artifactCardMixed (two artifacts of
//  different types: Mixed, Mixed), artifactCardSetType (one MarkArtifact over the objects of both), artifactSubtypeOnly
//  ForPagination, actionsCardOnlyInStructureTab, tagRowCombo (None / P / Mixed / a type not in the list), tagRowNone
//  Untags, tagRowTypeTags, tagAsChoices (the ids and texts in the order of the frame, the two separators),
//  tagAsDisabledInForm, moreTypesList. Lifetime scenarios (apptoolpageslifetime_content_tag.cpp): contenttagcardretire,
//  contenttagcardpendingretire, contenttagmenuretire, contenttagreloaddocument.
//
//  After the reviews of the stage (R26, R27; the decisions of the coordinator in pe5_fix.md):
//  - getElementNodes classifies no page per selected element: it takes the items of the content the service of the
//    structure keeps (a climb by the parents per item, no walk), else ONE walk for all the elements
//    (PDFContentTagging::getNodesOfElements) within the bound of contract 8; above the bound before the job delivers
//    it knows no node (Select on Page disabled, no outline) - row tagNodesOneWalkForManyTags (R26-1).
//  - Esc in the editable combo Language restores it as in the other fields: the combo is watched too (its line edit
//    gets the keys by direct calls) - row tagCardEscRestoresFields (R26-3).
//  - A click in Headers changes ONLY the clicked header in every selected cell (added when unchecked or partly
//    checked, removed when checked); every other header stays; the cells with the same new list share one
//    SetTagProperties, more lists are one step of undo (a macro) - row tableHeadersPerCell (R26-4).
//  - The text of a header cell: the glyphs of its own sequences on the shown page, else the text of a text object of its
//    content, which no other header cell has, then /ActualText, /Alt, /T, then "TH 3"; one line of at most 48
//    characters, then "…" (never inside of a surrogate pair); a space between the glyphs only at a move of the text
//    position, which is not the advance of the previous glyph (a new line - any text matrix, the vertical writing mode
//    too), or at a large number of TJ; the items found by one pass over the items of the page per update
//    (getHeaderItemPassCount), the texts kept per content of the page and model (getHeaderTextCount) - rows
//    tableHeadersChoice, tableHeadersOwnSequenceText, tableHeadersTextLines, tableHeadersTextCost,
//    tableHeadersOtherNote ("The table has no other header cell." when the selected cells are the only header cells)
//    (R27-4, R27-6, R30-2, R31-4, R31-5).
//  - The row Tag: no value inside of a level of a form or of a pattern cell; the notes of the frames under it -
//    "This content is not tagged. ..." (the frame says "New content is"; R30-3) for objects, which a tagged document
//    has not tagged, "A figure needs an alternate
//    text. ..." for the objects of one Figure without /Alt - outside of the tabs Structure and Layers - rows
//    tagRowNotes, tagAsDisabledInForm (R27-2, R27-6).
//  - The names of the card Artifact as one sentence-case list with counts ("Path ×2, page number"); Tag as... opens
//    at the leading edge of its button also right to left (getMenuPosition) - rows artifactCardNames,
//    tagAsMenuPosition (R27-6, R27-8).

/// The registration of the cards of the tags (contract 9 in the head of this file)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTagCards
{
public:
    PDFAppEditContentTagCards() = delete;

    // The choices of the actions TAG_AS and TAG_NEW (PDFAppEditContentActionChoice::id)
    static constexpr const char* CHOICE_TYPE_PREFIX = "type:";      ///< "type:P": a new tag of the type (the name of the type follows the prefix)
    static constexpr const char* CHOICE_ARTIFACT = "artifact";      ///< TAG_AS only: Mark as Artifact (a generic artifact)
    static constexpr const char* CHOICE_MORE = "more";              ///< More Types...: the list of all the offered types

    /// The service of this file (PDFAppEditContentTagService), the part of its status texts and the id of the notice
    /// "Not tagged"
    static constexpr const char* SERVICE_ID = "tag-cards";
    static constexpr const char* STATUS_PART = "tag-cards";
    static constexpr const char* NOT_TAGGED_NOTICE = "not-tagged";

    /// Bounds: the rows of the objects of the card Content of the tag (then "... and N more"), the objects outlined on
    /// the canvas for a selected tag or the artifacts, the header cells offered by the group Table
    static constexpr int MAXIMUM_CONTENT_ROWS = 1000;
    static constexpr size_t MAXIMUM_OUTLINES = 5000;
    static constexpr int MAXIMUM_HEADER_ROWS = 1000;

    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The choices of the action TAG_AS (the menu Tag as of the frame -structure-tag-selection): the short list of the
    /// types ("type:P" ...), "Artifact" (not offered, when the targets are the artifacts already), "More Types...";
    /// the separators of the frame
    static std::vector<PDFAppEditContentActionChoice> getTagAsChoices(const PDFAppEditContentContext* context);

    /// The nodes Tag as and Mark as Artifact act on: the objects of the artifacts of the shown page, which may be
    /// changed, while the row Artifacts is the structure selection; else the changeable selection of the context
    /// (PDFAppEditContentContext::getChangeableSelection)
    static std::vector<PDFContentNodeReference> getTagTargets(const PDFAppEditContentContext* context);

    /// The objects of the selected elements AND of their descendants in the shown container, which may be changed
    /// (Select on Page of the card Tag; PDFContentTagging::getNodesOfElement), each once, at most \p maximum
    static std::vector<PDFContentNodeReference> getElementNodes(const PDFAppEditContentContext* context, size_t maximum);

    /// The selected elements and their descendants have content in the shown page container (also content, which may
    /// not be changed); no value, when it is not known (no structure selection, a level of a form or a pattern cell,
    /// a container above the bound of contract 8 before the job of the service delivered)
    static std::optional<bool> isElementContentOnPage(const PDFAppEditContentContext* context);

    /// The languages of the combo Language: the text of the row ("English (en-US)") and the value of /Lang ("en-US")
    static std::vector<std::pair<QString, QString>> getLanguages();

    /// The gap between a button and the menu it opens (frame -structure-tag-selection: 4 px below the button)
    static constexpr int MENU_GAP = 4;

    /// The global top left corner of a menu of the size \p menuSize opened by the button \p anchor: MENU_GAP below the
    /// button, its leading edge at the leading edge of the button (the right edges in a right-to-left layout)
    static QPoint getMenuPosition(const QWidget* anchor, const QSize& menuSize);

    /// The number of the texts of header cells of the choice Headers made so far in this process (a test seam: the
    /// card keeps them per content of the page and model, so an update with the same ones makes none)
    static quint64 getHeaderTextCount();

    /// The number of the passes over the items of the content of a page, which look for the items of the header cells of
    /// the choice Headers, made so far in this process (a test seam: one pass per update, which makes a text; none for
    /// an update served by the kept texts)
    static quint64 getHeaderItemPassCount();

private:
    /// The objects of the selected elements and their descendants in the shown container (getElementNodes without the
    /// filter of the changeable objects and without a bound); no value, when they are not known
    static std::optional<std::vector<PDFContentNodeId>> getElementNodeIds(const PDFAppEditContentContext* context);
};

/// The service of the cards of the tags (SERVICE_ID): what lives as long as the tool and belongs to no card - the
/// popup menus Tag as... and More Types... (opened by popup(), never by exec; one at a time; owned by the service),
/// the outline of the content of a selected tag or of the artifacts on the canvas (an overlay of the layer Markers
/// reads it), the event notice "Not tagged" and the status texts of the frames -structure-tag-selection and
/// -structure-artifact (the part STATUS_PART).
///
/// Threads and ownership: a QObject of the GUI thread, a child of the context (PDFAppEditContentServiceEntry); a part
/// finds it at the moment of use (find). The menus are parented to the window and owned by the service
/// (PDFDeferredDeletion::setOwner): the end of the tool retires them. The work after a change (the outlines, the
/// notice, the status text) runs from the event loop, once per turn. Its hook retire() drops the queued work and
/// takes its status text away; it emits nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTagService : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppEditContentTagService(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentTagService() override;

    /// The service of the context; nullptr without one
    static PDFAppEditContentTagService* find(const PDFAppEditContentContext* context);

    /// Opens the menu of the choices of TAG_AS (Tag as... of a card) / the list of all the offered types (More
    /// Types...) at the global position; the open menu of the service is closed first. A choice runs TAG_AS by
    /// PDFAppEditContentContext::triggerAction (from the event loop). \returns the menu (nullptr: no choice)
    QMenu* openTagAsMenu(const QPoint& globalPosition);
    QMenu* openMoreTypesMenu(const QPoint& globalPosition);

    /// openTagAsMenu at the button \p anchor (PDFAppEditContentTagCards::getMenuPosition)
    QMenu* openTagAsMenu(const QWidget* anchor);

    /// The menu open now (tests); nullptr = none
    QMenu* getMenu() const { return m_menu.data(); }

    /// The boxes the canvas outlines for the structure selection, in the default space of the page: the objects of the
    /// selected elements and of their descendants, or of the artifacts (at most PDFAppEditContentTagCards::
    /// MAXIMUM_OUTLINES); empty in Preview, inside of a level of the isolation and without a structure selection
    const std::vector<QRectF>& getOutlines() const { return m_outlines; }

Q_SIGNALS:
    /// getOutlines changed
    void outlinesChanged();

protected:
    virtual void retire() override;

private:
    QMenu* createMenu(const QString& objectName);
    QMenu* createTagAsMenu();
    QMenu* showMenu(QMenu* menu, const QPoint& globalPosition);
    void closeMenu();
    void onMenuTriggered(QAction* action);
    void onSessionReplaced();
    void connectSession();
    void onStateChanged();
    void onSelectionChanged();
    void onOptionChanged(const QString& name);
    void scheduleUpdate(bool isSelectionChanged);
    void onQueuedUpdate();
    void updateOutlines();
    void updateNotice(bool isSelectionChanged);
    void updateStatusText();

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<QMenu> m_menu;
    std::vector<QRectF> m_outlines;
    QString m_statusText;
    bool m_isUpdateQueued = false;
    bool m_isSelectionChangeQueued = false;     ///< The queued update follows a change of the selection of objects
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_TAG_H
