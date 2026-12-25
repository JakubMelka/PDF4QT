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

#ifndef APPTOOLPAGESLIFETIME_H
#define APPTOOLPAGESLIFETIME_H

// The part of UnitTestsAppToolPagesLifetime shared with the files of the packages of step 3a of
// phase 2 (plan 8, 9.1): each package registers the scenarios of its tools in its own file
// (apptoolpageslifetime_<package>.cpp) by its registration function; the test runs every
// registered scenario over all sites as its own ones (deleteFromEverySignal, rows
// "<scenario>-<victim>-<part>"; PDF4QT_LIFETIME_SITE=<first>-<last>) and keeps its result
// dialog and its first panel open over a change of the language, the document and the theme
// (openPopupsSurviveChanges, rows "dialog-<scenario>-..." and "panel-<scenario>-...").

#include "apptoolowntabfixture.h"
#include "apptoolshellfixture.h"

#include "pdfappdocumenttab.h"
#include "pdfappmainwindow.h"
#include "pdfapptooltab.h"

#include <QPointer>
#include <QString>
#include <QToolButton>

#include <functional>

class QTimer;
#include <memory>
#include <vector>

namespace pdf
{
class PDFAppEditContentContext;
class PDFAppToolGUIContent;
class PDFAppToolResultDialog;
class PDFAppToolToolbar;
class PDFDocumentToolShell;
}

/// State of one run of a scenario
struct ToolPagesLifetimeRun
{
    pdftest::AppToolOwnTabFixture* fixture = nullptr;
    std::shared_ptr<pdftest::ShellTestTool> tool;
    QPointer<pdf::PDFAppMainWindow> window;
    QPointer<pdf::PDFAppDocumentTab> tab;
    QString scenario;       ///< The name of the scenario (its prepareRun: more scenarios share a tool id)
    QString toolId;
    QPointer<pdf::PDFAppToolTab> toolTab;               ///< The own tab of a tool (the scenarios "owntab*", step 2 of phase 2)
    std::shared_ptr<pdftest::OwnTabTestTool> ownTabTool;
};

/// A step of a scenario: false = the step failed (the discovery run fails); the victim may be
/// deleted inside of any event of the step
using ToolPagesLifetimeStep = std::function<bool(ToolPagesLifetimeRun&)>;

/// A scenario of a real tool registered by the file of its package
class ToolPagesLifetimeScenario
{
public:
    QString name;           ///< Name of the rows ("split"); unique, no '-'
    QString toolId;         ///< The tool of the catalog ("pages.split")
    bool isOwnTab = false;  ///< The tool has its own tab (its steps open it and set ToolPagesLifetimeRun::toolTab)

    /// The document of the scenario; empty = three plain pages
    std::function<pdf::PDFAppDocumentTab*(pdftest::AppToolShellFixture&)> openDocument;

    /// The steps of the scenario (the first opens the tool, ToolPagesLifetimeSteps::openTool)
    std::function<void(std::vector<ToolPagesLifetimeStep>*)> addSteps;

    /// Brings the tool to a state, where its Primary button runs it (openPopupsSurviveChanges);
    /// empty = nothing to prepare
    std::function<bool(ToolPagesLifetimeRun&)> prepareRun;

    /// Answers the question of the tool at its Cancel, which prepareRun made necessary (Sign by Hand:
    /// "Discard the drawing?", 435:10500) so that the tool ends (openPopupsSurviveChanges). \returns
    /// false, when the question the tool must ask is not there. Empty = the tool asks nothing.
    std::function<bool(ToolPagesLifetimeRun&)> answerCloseQuestion;

    bool hasResultDialog = false;   ///< Rows "dialog-<name>" of openPopupsSurviveChanges
    bool hasPanel = false;          ///< Rows "panel-<name>" (the first panel button of the toolbar)

    /// Opens the result dialog of the rows "dialog-<name>" after prepareRun (an analysis: the export of its kept
    /// result, Statistics and Ink Coverage by their Export menu). \returns the dialog, nullptr = not open. Empty =
    /// the Primary button (ToolPagesLifetimeSteps::confirmToDialog).
    std::function<pdf::PDFAppToolResultDialog*(ToolPagesLifetimeRun&)> openResultDialog;

    /// The tool keeps its result (PDFDocumentToolGUI::isResultKeptInTool; plan of step 7 of phase 2, R7-2, R7-13):
    /// Discard of the dialog of its export returns to the tool, which stays open with its result (the rows
    /// "dialog-<name>" check it and close the tool afterwards); false = Discard ends the tool
    bool isResultKept = false;
};

/// The scenarios of the packages of step 3a: each registration function is defined in the file of
/// its package and appends its scenarios
class ToolPagesLifetimePackages
{
public:
    ToolPagesLifetimePackages() = delete;

    /// Every registered scenario in the order of the packages A, B, C, D
    static const std::vector<ToolPagesLifetimeScenario>& getScenarios();

    /// The scenario of the name, nullptr = none (a scenario of the test itself)
    static const ToolPagesLifetimeScenario* findScenario(const QString& name);

    /// Package A (Split, Extract Pages): apptoolpageslifetime_split.cpp
    static void registerSplitScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Package B (Crop, Resize, Set Page Boxes): apptoolpageslifetime_geometry.cpp
    static void registerGeometryScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Package C (Insert Pages, Add Image as Page): apptoolpageslifetime_insert.cpp
    static void registerInsertScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Package D (Images to PDF, Interleave Pages): apptoolpageslifetime_images.cpp
    static void registerImageScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 3b, package M3 (Manage Pages in its own tab and in the tab of a document; plan of
    /// step 3b, 8: managegui, managedocgui, managedialogs, managemissing, manageclose,
    /// manageconflict, manageclipboard, managecheckpoint, managedocchange, manageopenpopups):
    /// apptoolpageslifetime_manage.cpp
    static void registerManageScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 4 (plan 8), package P1: PDF to Images and the written files of the result dialog
    /// (Rendering issues, Retry N Files): apptoolpageslifetime_export.cpp
    static void registerExportScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 4, package P2: Optimize Images, Grayscale, Extract Images, the list of the images and
    /// the comparison: apptoolpageslifetime_optimizeimages.cpp (apptoolpageslifetime_images.cpp is
    /// Images to PDF of step 3a)
    static void registerOptimizeImagesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 4, package P3: Convert to Black & White: apptoolpageslifetime_bitonal.cpp
    static void registerBitonalScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 4, package P4: Create Audio Book and its overlay: apptoolpageslifetime_audiobook.cpp
    static void registerAudioBookScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 5 (plan 9), package P2: Protect with Password, Restrict Permissions, Remove Password
    /// (protectpassword, protectpermissions, protectunlock): apptoolpageslifetime_encryption.cpp
    static void registerEncryptionScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 5, package P3: Encrypt with Certificate and the dialogs of the certificates
    /// (protectcertificate, certificatecreate, certificateimport): apptoolpageslifetime_certificate.cpp
    static void registerCertificateScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 6 (plan 9 with R6-23), package P4: Sign with Certificate, Add Timestamp, Sign by Hand and
    /// the drawing (protectsign, protecttimestamp, protectsignbyhand): apptoolpageslifetime_signature.cpp
    static void registerSignatureScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 6, package P5: Redact Content, Manage Certificates and the job of the creation of a key
    /// (protectredact, protectcertificates, certificatecreatejob): apptoolpageslifetime_redact.cpp
    static void registerRedactScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 7a (plan 8, 9.2 with R7-17, R7-21), package P2: Document Statistics, Object Inspector, Document
    /// Report (reviewstatistics, reviewinspector, reviewreport): apptoolpageslifetime_review_a.cpp
    static void registerReviewAScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 7b, package P4: Ink Coverage, Output Preview, Soft Proofing (reviewinkcoverage,
    /// reviewoutputpreview, reviewsoftproof): apptoolpageslifetime_review_b.cpp
    static void registerReviewBScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 7c (plan 8, 9.2, R7-21), package P6: Compare in its own tab (reviewcompare):
    /// apptoolpageslifetime_review_c_compare.cpp
    static void registerReviewCompareScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Step 7c, package P7: Measure and its dialogs (reviewmeasure, measurepresetsdialog):
    /// apptoolpageslifetime_review_c_measure.cpp
    static void registerReviewMeasureScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Edit Content, stage E1 (zadani.md 11.3): P14, the GUI of the tool and its three orders of destruction
    /// (content): apptoolpageslifetime_content.cpp; P11 the canvas: apptoolpageslifetime_content_canvas.cpp; P12 the
    /// tabs and the menus: apptoolpageslifetime_content_panels.cpp; P13 the cards: apptoolpageslifetime_content_cards.cpp
    static void registerContentScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentCanvasScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentPanelsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentCardsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Edit Content, stage E2 (zadani.md 11.3): P22, text on the canvas (typing, the cards Text and Glyph):
    /// apptoolpageslifetime_content_text.cpp; P23, Find and Replace and the clipboard:
    /// apptoolpageslifetime_content_find.cpp
    static void registerContentTextScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentFindScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Edit Content, stage E3 (zadani.md 11.3): P31, the shape tools, the node editing and the clipping:
    /// apptoolpageslifetime_content_shapes.cpp; P32, the grid, the guides, the rulers and the snapping:
    /// apptoolpageslifetime_content_grid.cpp; P33, the images: apptoolpageslifetime_content_images.cpp; P34, the
    /// eyedropper and the operations with paths: apptoolpageslifetime_content_paths.cpp
    static void registerContentShapesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentGridScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentImagesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentPathsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Edit Content, stage E4 (zadani.md 11.3): P41, the colors and the print production:
    /// apptoolpageslifetime_content_color.cpp; P42, the layers: apptoolpageslifetime_content_layers.cpp; P43, the
    /// isolation, the forms, the groups, the patterns and the shadings: apptoolpageslifetime_content_groups.cpp
    static void registerContentColorScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentLayersScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentGroupsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Edit Content, stage E4: the card and the tool of the shadings: apptoolpageslifetime_content_shading.cpp
    static void registerContentShadingScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Edit Content, stage E5 (zadani.md 11.3): P52a, the tab Structure: apptoolpageslifetime_content_structure.cpp
    /// (the names begin with "contentstructure"); P52b, the cards of the tags and the reading order on the canvas:
    /// apptoolpageslifetime_content_tag.cpp (the names begin with "contenttag" and "contentreadingorder")
    static void registerContentStructureScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentTagScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Edit Content, stage E6: P62c, the accessibility pass: apptoolpageslifetime_content_accessibility.cpp (the names
    /// begin with "contentaccessibility"); P62b, the performance pass: apptoolpageslifetime_content_performance.cpp
    /// (the names begin with "contentperformance")
    static void registerContentAccessibilityScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerContentPerformanceScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Add Page Numbers (GUI_overhaul/page_numbers/plan.md): the panel of the position, the drag and the keys of the box,
    /// a drawing in progress, the run (pagenumbers, pagenumbersdrawing): apptoolpageslifetime_pagenumbers.cpp
    static void registerPageNumbersScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Recognize Text, stage O1 (GUI_overhaul/ocr_tool/plan.md): the page of the tool behind the developer setting - a
    /// row of the page list, the tabs of the right panel, the menu of a page row, the setting switched off and on while
    /// the tool is open, a job of the test engine running (ocr, ocrjob): apptoolpageslifetime_ocr.cpp
    static void registerOcrScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Joint stage O5 + O6 + O8 (GUI_overhaul/ocr_tool/o5_o6_o8_plan.md), the skeletons: the tab of Batch Recognize Text
    /// behind the developer setting (ocrbatch): apptoolpageslifetime_ocrbatch.cpp; the page of Prepare Scanned Pages
    /// behind it (preparescans): apptoolpageslifetime_preparescans.cpp. The packages of the stage add their scenarios
    /// to these two files.
    static void registerOcrBatchScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
    static void registerPrepareScansScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Package PREPVIEWS: the table view, the result view and the question of the text layer of Prepare Scanned Pages
    /// in a host of the canvas zone (prepareviews): apptoolpageslifetime_prepareviews.cpp
    static void registerPrepareViewsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Package LANG: the language manager of the window over Recognize Text - opened, a download through the network
    /// of the test, the question of the close during the download, the tool closed under the open dialog, the dialog
    /// closed with its downloads (ocrlanguages): apptoolpageslifetime_ocrlanguages.cpp
    static void registerOcrLanguagesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// Scan to PDF over the fake scanner (scan): apptoolpageslifetime_scan.cpp
    static void registerScanScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);

    /// The dialog Keyboard shortcuts over a tool - searched, a shortcut changed under it, the tool closed under it
    /// (shortcuts): apptoolpageslifetime_shortcuts.cpp
    static void registerShortcutsScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios);
};

/// The steps and the inputs of the test for the scenarios of the packages: every input is sent
/// through guards, the victim may be deleted inside of any of them (defined by the test by its
/// helpers; a GUI of a tool is reached by qobject_cast of shell(run)->getGUI())
class ToolPagesLifetimeSteps
{
public:
    ToolPagesLifetimeSteps() = delete;

    /// Processes the pending events
    static void settle();

    /// The shell of the tool (of its own tab or of the document tab), nullptr = none
    static pdf::PDFDocumentToolShell* shell(const ToolPagesLifetimeRun& run);

    /// The toolbar of the tool, nullptr = none
    static pdf::PDFAppToolToolbar* toolbar(const ToolPagesLifetimeRun& run);

    /// Opens the tool of the run in the document tab
    static bool openTool(ToolPagesLifetimeRun& run);

    /// A click, a key on a widget (false for nullptr)
    static bool click(QWidget* widget);
    static bool key(QWidget* widget, int keyCode, Qt::KeyboardModifiers modifiers = Qt::NoModifier);

    /// Waits for a condition, while the run has its window and its tab (the time limit of the
    /// fixture); false, when the window or the tab is gone
    static bool wait(const ToolPagesLifetimeRun& run, const std::function<bool()>& condition);

    /// Answers the dialog of the leaving (PDFAppDocumentChoiceDialog) by its button (the object
    /// name) from the event loop
    static void answerLater(const ToolPagesLifetimeRun& run, const QString& buttonName);

    /// Answers the question of the unsaved work of the tool (PDFDocumentToolShell::getCloseQuestion) by its button
    /// (the object name), when a leave shows it. \returns the polling timer (a child of the shell, nullptr without
    /// a shell): the step deletes it after the leave, so it never answers a later question.
    static QTimer* answerToolQuestionLater(const ToolPagesLifetimeRun& run, const QString& buttonName);

    /// Presses the Primary button by the mouse and waits for the result dialog, nullptr = none
    static pdf::PDFAppToolResultDialog* confirmToDialog(ToolPagesLifetimeRun& run);

    /// The confirmation button of the result dialog by the mouse, then the end of the shell
    static bool confirmDialog(ToolPagesLifetimeRun& run, pdf::PDFAppToolResultDialog* dialog);

    /// A click on the tile of the page in the grid of a page marking tool (PDFAppPageMarkingToolGUI)
    static bool clickTile(const ToolPagesLifetimeRun& run, int page, Qt::KeyboardModifiers modifiers = Qt::NoModifier);

    /// The first panel button of the toolbar of the tool, nullptr = none
    static QToolButton* firstPanelButton(const ToolPagesLifetimeRun& run);
};

/// The steps shared by the scenarios of Edit Content (the files apptoolpageslifetime_content*.cpp; defined in
/// apptoolpageslifetime_content.cpp): the helper class of each file derives from it and adds its own steps
class ToolPagesLifetimeContentSteps
{
public:
    ToolPagesLifetimeContentSteps() = delete;

    /// The GUI of the tool and its context, nullptr = none
    static pdf::PDFAppToolGUIContent* gui(const ToolPagesLifetimeRun& run);
    static pdf::PDFAppEditContentContext* context(const ToolPagesLifetimeRun& run);

    /// The developer switch on and the tool registered (the tool is registered only then, zadani.md 11.2); false =
    /// the switch could not be set or the tool did not come
    static bool enableTool(pdftest::AppToolShellFixture& fixture);

    /// The document of the scenario with the developer switch on (three plain pages), nullptr = none
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture);

    /// The container of the shown page is loaded
    static bool waitForContainer(ToolPagesLifetimeRun& run);

    /// Order (1) of zadani_gui.md 4.14: Cancel - the shell ends the parts, then the GUI with its context; then the tool
    /// opens again. The work of the steps (commands, replacements, a drop, a delete) asks the question of the tool: its
    /// action (discard the changes)
    static bool cancelAndReopen(ToolPagesLifetimeRun& run);

    /// A change of the language: a translator, which is never empty, installed and removed (its installation and its
    /// removal send the change of the language), the events processed after each
    static void switchLanguage();
};

#endif // APPTOOLPAGESLIFETIME_H
