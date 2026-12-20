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

#ifndef PDFAPPOCRCONTRIBUTIONS_H
#define PDFAPPOCRCONTRIBUTIONS_H

#include "pdfappglobal.h"
#include "pdfappocrfeatures.h"
#include "pdfglobal.h"

#include <QString>

#include <memory>
#include <vector>

class QMenu;
class QToolButton;
class QWidget;

namespace pdf
{

class PDFAppOcrCanvasArbiter;
class PDFAppOcrWorkspace;
class PDFDocumentToolGUI;

/// The menus of the page that more than one stage fills
enum class PDFAppOcrMenuPoint
{
    PageRow,    ///< The context menu of a page row of the left panel (and of the page on the canvas)
    More,       ///< "More" of the Review tree and of the word popup (stage O3 opens it)
    Region,     ///< The context menu of a region (stage O4 opens it)
    Project,    ///< The menu of "Project" of the toolbar (the toolbar part opens it; stage O4 fills it)
    Export      ///< The menu of "Export" of the toolbar (the toolbar part opens it; stage O4 fills it)
};

/// The sections of the second level of the Settings tab ("Recognition · Image · Output"). A
/// section without a contribution has no segment; the second level is shown from two sections.
enum class PDFAppOcrSectionSlot
{
    Recognition,    ///< The card Recognition with "Advanced" (O2)
    Image,          ///< Resolution and preprocessing (O4), page exceptions (O4), perspective (O4)
    Output          ///< Compression (O4), "Only reviewed words" and "Keep review data" (O2 / O3)
};

/// The groups of the menu "More" (frames convert-ocr-review-more and -review-context), in their
/// order. Each has a caption (PDFAppOcrContributions::getMoreGroupText).
enum class PDFAppOcrMoreGroup
{
    Word,   ///< "WORD": the items of a word (only on a word)
    Line,   ///< "LINE"
    Copy,   ///< "COPY"
    Page    ///< "DICTIONARY AND PAGE" on a word, "PAGE" on a line
};

/// What a menu was opened on
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrMenuTarget
{
    PDFInteger pageIndex = -1;  ///< The page of the row, of the word or of the region; -1 = none
    int wordId = 0;             ///< PDFAppOcrMenuPoint::More on a word
    int lineId = 0;             ///< PDFAppOcrMenuPoint::More on a line
    int regionId = 0;           ///< PDFAppOcrMenuPoint::Region
};

/// One group of items of a menu point. A stage adds its items by an object of its own class in
/// its own file - nobody edits the menu of another stage.
///
/// populate() adds actions to the menu, each connected to a member slot of an object of the
/// contribution's part (no lambda), with the menu as the parent of the action. It is called every
/// time the menu is built; it may add nothing (the items do not apply to the target). A slot of an
/// action queues work that may delete the menu (the rule of QMenu::triggered).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrMenuContribution
{
public:
    PDFAppOcrMenuContribution() = default;
    virtual ~PDFAppOcrMenuContribution();

    PDFAppOcrMenuContribution(const PDFAppOcrMenuContribution&) = delete;
    PDFAppOcrMenuContribution& operator=(const PDFAppOcrMenuContribution&) = delete;

    /// The place of the group in the menu: ascending; groups are divided by a separator.
    /// 100 - 199 pages (O2), 200 - 299 review (O3), 300 - 399 regions and image (O4), 400 - 499
    /// project and export (O4), 500 - 599 languages (O5). Below 100: the page settings of a page
    /// row (50, O4: "Page settings…" before the items of O2). The Project menu: 400 Open / Save
    /// project, 450 the removal of the text layer (its own group, so a separator divides them).
    virtual int getOrder() const = 0;

    /// \returns the number of the actions added
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const = 0;
};

/// One block of a section slot: a widget of a stage with its controls
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrSectionContribution
{
public:
    PDFAppOcrSectionContribution() = default;
    virtual ~PDFAppOcrSectionContribution();

    PDFAppOcrSectionContribution(const PDFAppOcrSectionContribution&) = delete;
    PDFAppOcrSectionContribution& operator=(const PDFAppOcrSectionContribution&) = delete;

    /// The place of the block in its section, ascending
    virtual int getOrder() const = 0;

    /// The block for one open tool; a child of \p parent, which the section owns. The block reads
    /// and writes through the workspace and is a part: it is closed with the panel, never deleted
    /// by its creator. nullptr = nothing for this tool.
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const = 0;
};

/// What a stage gives to a button of the toolbar it builds (the languages menu button, "Regions",
/// "View", "Export"): the toolbar part creates the button hidden (PDFAppOcrFeatures::apply), the
/// stage that builds the feature attaches its panel and its slots to it, in its own file. The
/// buttons Project and Export are QMenus of their menu points (PDFAppOcrMenuPoint::Project /
/// Export); a contribution of ExportMenu only keeps the enabled state and the tooltip of the button
/// (the reason of a refusal, frame convert-ocr-export-not-permitted 103).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrToolbarContribution
{
public:
    PDFAppOcrToolbarContribution() = default;
    virtual ~PDFAppOcrToolbarContribution();

    PDFAppOcrToolbarContribution(const PDFAppOcrToolbarContribution&) = delete;
    PDFAppOcrToolbarContribution& operator=(const PDFAppOcrToolbarContribution&) = delete;

    /// The feature, whose button it serves (LanguagesMenu, RegionsMenu, ViewMenu, ExportMenu)
    virtual PDFAppOcrFeature getFeature() const = 0;

    /// Called once for every toolbar the tool builds (the shell builds it again after a change of
    /// the language). What it creates is a child of the button or of the toolbar (a part).
    virtual void attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const = 0;
};

/// The objects of ONE open tool, which a tool contribution attaches to (PDFAppOcrToolContribution)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrToolParts
{
    PDFDocumentToolGUI* gui = nullptr;
    PDFAppOcrWorkspace* workspace = nullptr;
    PDFAppOcrCanvasArbiter* arbiter = nullptr;  ///< The arbiter of the canvas (a child of the workspace)
    QWidget* canvas = nullptr;                  ///< The canvas of the tool (PDFAppOcrCanvasPart); nullptr while the feature CanvasImages is not built (the view of the tab shows the page)
    QWidget* reviewPage = nullptr;              ///< The page of the tab Review (PDFAppOcrPanelPart::getTabPage; an empty vertical layout); nullptr without a right panel
    QWidget* findPage = nullptr;                ///< The page of the tab Find
};

/// What a stage creates for EACH OPEN TOOL, in its own file - nobody edits the canvas, the panel or
/// the GUI of another stage for it: the canvas modes, the hit providers and the accessible sources
/// of the canvas (stages O3, O4, O8), the content of the pages Review and Find (stage O3).
///
/// attach(parts) is called ONCE per open tool, when its canvas and its right panel exist (the end
/// of PDFAppToolGUIOcr::createCanvasPage, the last part the shell creates). attachPanel(parts) is
/// called every time the shell builds the right panel AGAIN (a change of the language): the pages
/// in \p parts are the new ones, the old pages and their children are closed with the old panel.
/// A contribution, which fills the pages of the panel, fills them in both.
///
/// What a contribution creates is a child of the canvas or of a page (a part: closed with its
/// parent, never deleted by its creator) or owned by such a child. A mode or a hit provider
/// registers itself with the arbiter and removes itself again by the rule of pdfappocrcanvas.h
/// (it holds the arbiter by QPointer). Nothing it creates keeps a pointer to the contribution
/// object (the objects of the registry are not part of a tool). Neither call may close the tool.
///
/// The canvas (stage O4): only the active mode paints its marks; the arbiter has ONE hit provider
/// per kind - the handles are held by the words (O3), so the regions register only the Region
/// provider and hit-test their handles inside their own mode. A job of a part (export, project,
/// compression preview) is a child of the part that started it, made over the state of the
/// workspace; it cancels itself on a new revision and in its destructor.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrToolContribution
{
public:
    PDFAppOcrToolContribution() = default;
    virtual ~PDFAppOcrToolContribution();

    PDFAppOcrToolContribution(const PDFAppOcrToolContribution&) = delete;
    PDFAppOcrToolContribution& operator=(const PDFAppOcrToolContribution&) = delete;

    virtual void attach(const PDFAppOcrToolParts& parts) const = 0;

    /// The right panel was built again; the default does nothing
    virtual void attachPanel(const PDFAppOcrToolParts& parts) const;
};

/// THE CONTRIBUTION POINTS OF THE PAGE: who may add what to the shared menus, sections, buttons of
/// the toolbar and to each open tool. The registry is process wide and filled ONCE PER PROCESS by
/// the registerPart() of each part (PDFAppToolGUIOcr::registerOcrTools; switching the developer
/// setting off and on again registers the tool, not the parts: the contribution objects stay the
/// same, and nothing a contribution created keeps a pointer to it anyway); a page reads it when it
/// builds a menu, a section, the toolbar or the tool.
///
/// Owners (the stage and its package add contributions, they never edit the code that opens the
/// menu): the page row menu is opened by the page list (O1), "More" by the review (O3), the region
/// menu by the canvas modes of the regions (O4), the Project and the Export menu by the toolbar
/// part (O1 opens, O4 fills); the tool contributions are called by the GUI of the tool (O1).
///
/// GUI thread. clear() empties it and starts a new generation (tests: the next registration fills
/// it again).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrContributions
{
public:
    PDFAppOcrContributions() = delete;

    static void addMenu(PDFAppOcrMenuPoint point, std::shared_ptr<const PDFAppOcrMenuContribution> contribution);

    /// THE ITEMS OF "MORE" (stage O3). The menu of the frame has four captioned groups, and the
    /// items of one group come from several packages (the panel of the review, the canvas, the
    /// rerun), so a package registers each of its items (or a run of neighboring items of its
    /// own) by itself: \p group is its group and PDFAppOcrMenuContribution::getOrder its place
    /// INSIDE of the group, ascending - no separator divides the items of a group. populate() of
    /// PDFAppOcrMenuPoint::More builds the plain contributions of the point first (addMenu, none
    /// today) and then the groups in their order, each under its caption (QMenu::addSection); a
    /// group none of whose items applies to the target has no caption.
    ///
    /// The places of the frame (convert-ocr-review-more): WORD - 10 Edit box, 20 Recognize again…,
    /// 30 Merge with next, 40 Split at cursor, 50 Insert word after…, 60 Restore original, 70
    /// Delete word. LINE - 10 Add text line…, 20 Merge with next line, 30 Split line after word,
    /// 40 Move line to block…, 50 Move up, 60 Move down, 70 Recognize the region again (stage O4).
    /// COPY - 10 Copy text of the item, 20 Copy text of the page. PAGE - 10 Add to user words, 20
    /// Confirm all on page….
    static void addMoreItem(PDFAppOcrMoreGroup group, std::shared_ptr<const PDFAppOcrMenuContribution> contribution);

    /// The items of the group, ascending by their order (equal orders in the order of their registration)
    static std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>> getMoreItems(PDFAppOcrMoreGroup group);

    /// The caption of a group of "More" for the target: "WORD", "LINE", "COPY", and "DICTIONARY AND
    /// PAGE" on a word or "PAGE" on anything else
    static QString getMoreGroupText(PDFAppOcrMoreGroup group, const PDFAppOcrMenuTarget& target);

    /// THE SLOT OF THE REVIEW PAGE (stage O3): the place above the content of the tab Review for
    /// ONE card or callout at a time of whichever package has something to say (frames
    /// convert-ocr-running-review, -review-nothing-found, -review-complete, -reopened). The first
    /// call creates it as the first item of the vertical layout of \p reviewPage
    /// (PDFAppOcrToolParts::reviewPage; object name REVIEW_SLOT_NAME, an empty widget with a
    /// vertical layout without margins, hidden while it is empty), every later call returns the same
    /// one - so the packages need no order of their attach. A package puts its card into the
    /// layout of the slot and closes its own card by PDFDeferredDeletion; it never touches the card
    /// of another package. nullptr without a page.
    static QWidget* getReviewSlot(QWidget* reviewPage);
    static constexpr const char* REVIEW_SLOT_NAME = "ocrReviewSlot";

    static void addSection(PDFAppOcrSectionSlot slot, std::shared_ptr<const PDFAppOcrSectionContribution> contribution);
    static void addToolbar(std::shared_ptr<const PDFAppOcrToolbarContribution> contribution);
    static void addTool(std::shared_ptr<const PDFAppOcrToolContribution> contribution);

    /// The tool contributions in the order of their registration
    static std::vector<std::shared_ptr<const PDFAppOcrToolContribution>> getTools();

    /// Calls attach / attachPanel of every tool contribution with the parts (bounded by the
    /// registered contributions)
    static void attachTool(const PDFAppOcrToolParts& parts);
    static void attachPanel(const PDFAppOcrToolParts& parts);

    /// Grows with every clear() (the registration fills the registry once per generation)
    static quint64 getGeneration();

    /// The contributions of the point, ascending by their order (equal orders in the order of
    /// their registration)
    static std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>> getMenu(PDFAppOcrMenuPoint point);
    static std::vector<std::shared_ptr<const PDFAppOcrSectionContribution>> getSection(PDFAppOcrSectionSlot slot);

    /// The contributions of the button of a feature, in the order of their registration
    static std::vector<std::shared_ptr<const PDFAppOcrToolbarContribution>> getToolbar(PDFAppOcrFeature feature);

    /// Fills the menu from the contributions of the point, a separator between two groups that
    /// added something. \returns the number of the actions added (0 = the caller shows no menu)
    static int populate(QMenu* menu, PDFAppOcrMenuPoint point, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target);

    static void clear();
};

}   // namespace pdf

#endif // PDFAPPOCRCONTRIBUTIONS_H
