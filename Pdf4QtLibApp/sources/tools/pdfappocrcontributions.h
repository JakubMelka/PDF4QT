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
    /// project and export (O4), 500 - 599 languages (O5).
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
/// "View"): the toolbar part creates the button hidden (PDFAppOcrFeatures::apply), the stage that
/// builds the feature attaches its panel and its slots to it, in its own file.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrToolbarContribution
{
public:
    PDFAppOcrToolbarContribution() = default;
    virtual ~PDFAppOcrToolbarContribution();

    PDFAppOcrToolbarContribution(const PDFAppOcrToolbarContribution&) = delete;
    PDFAppOcrToolbarContribution& operator=(const PDFAppOcrToolbarContribution&) = delete;

    /// The feature, whose button it serves (LanguagesMenu, RegionsMenu, ViewMenu)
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
