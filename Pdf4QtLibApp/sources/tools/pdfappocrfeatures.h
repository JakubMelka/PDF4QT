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

#ifndef PDFAPPOCRFEATURES_H
#define PDFAPPOCRFEATURES_H

#include "pdfappglobal.h"

#include <vector>

class QWidget;

namespace pdf
{

/// What the page of Recognize Text shows and does, cut by the stage that builds it (the plan of
/// the OCR tool, stages O1 - O8). A control of the page belongs to exactly one feature.
enum class PDFAppOcrFeature
{
    // ---- stage O1 (the frame)
    Frame,              ///< The toolbar with the title and the confirm button, the panels, the status bar
    PageList,           ///< The list of the pages of the left panel (rows "Page n")
    PanelTabs,          ///< The tab row Settings · Review · Find of the right panel
    NoEngineNotice,     ///< The callout and the status of an installation without an engine

    // ---- stage O2 (scan -> PDF)
    Recognition,        ///< The start and the stop of a recognition, its progress
    PageSelection,      ///< "Pages" All · Current · Selected · Range, "Only", Check Pages, the chips
    PageDetails,        ///< The thumbnail, the detail line and the pills of a page row
    LanguagesMenu,      ///< The languages menu button of the toolbar
    ViewMenu,           ///< "View" of the toolbar and the caption chip of the canvas
    RecognitionCard,    ///< The card Recognition with its fields and "Advanced"
    ProfileMenu,        ///< The profile field with its menu
    CanvasImages,       ///< The page on the canvas
    ApplyToPdf,         ///< The writing of the text layer and its removal

    // ---- stage O3 (review)
    ReviewTab,
    FindTab,
    OnlyReviewedWords,  ///< "Write only reviewed words" of the section Output (nothing can be reviewed before O3)

    // ---- stage O4 (regions, outputs, project, export, compression)
    RegionsMenu,
    ProjectMenu,        ///< "Project" of the toolbar, "Open Project…" of the callouts, "Save Project…" of the leave question
    ExportMenu,
    ImageSection,       ///< The section Image of the second level of the Settings tab
    OutputSection,      ///< The section Output

    // ---- stage O5
    LanguageManager,    ///< "Manage Languages…"

    // ---- stage O7
    Tutorial
};

/// THE ONE RULE OF A CONTROL WHOSE STAGE IS NOT BUILT (owner 2026-12-16): the control is HIDDEN.
/// Every part of the page asks apply() for each of its controls and nothing else decides.
///
/// A feature is built when the part that builds it says so: each part of the page has a static
/// registerPart() in its own files (called by PDFAppToolGUIOcr::registerOcrTools in a fixed list),
/// where it calls setBuilt for the features its stage has finished - so a later stage edits only
/// the files of its own part. The features of stage O1 are built from the start.
///
/// The Review and the Find tab follow the rule too: hidden while their stage is not built; once it
/// is built, the design shows them DISABLED with the reason before the first result
/// (PDFAppOcrPanelPart). A control, which the part shows only in some states (the notice of the
/// missing engine, a tab row of more than one tab, a section with a block), passes that condition
/// to apply - the part never shows or hides it by itself.
///
/// Process wide, GUI thread. reset() gives the state of stage O1 back (tests).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrFeatures
{
public:
    PDFAppOcrFeatures() = delete;

    /// The stage that builds the feature (1 - 8)
    static int getStage(PDFAppOcrFeature feature);

    static bool isBuilt(PDFAppOcrFeature feature);
    static void setBuilt(PDFAppOcrFeature feature, bool isBuilt);
    static void reset();

    /// THE RULE (see the class): shows the control of a built feature, hides the other one.
    /// \returns the control is shown
    static bool apply(QWidget* control, PDFAppOcrFeature feature);

    /// The rule for a control of a state: shown when the feature is built AND \p isWanted (the
    /// condition of its part). \returns the control is shown
    static bool apply(QWidget* control, PDFAppOcrFeature feature, bool isWanted);

    /// Every feature, in the order of the enumeration
    static std::vector<PDFAppOcrFeature> getFeatures();

    /// The name of the feature in the documents of the stages ("LanguagesMenu")
    static const char* getName(PDFAppOcrFeature feature);
};

}   // namespace pdf

#endif // PDFAPPOCRFEATURES_H
