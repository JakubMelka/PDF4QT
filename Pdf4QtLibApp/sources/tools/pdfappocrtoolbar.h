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

#ifndef PDFAPPOCRTOOLBAR_H
#define PDFAPPOCRTOOLBAR_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"

#include <QPointer>
#include <QToolButton>
#include <QWidget>

#include <map>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFDocumentToolGUI;

/// THE ACTIONS OF THE TOOLBAR OF RECOGNIZE TEXT (a part of the page; frame convert-ocr, toolbar,
/// controls 5 - 9): the languages menu button, "Regions", "View", "Project", "Export" - menu
/// buttons of the toolbar of a tool, with a divider before "Regions", "View" and "Project"
/// ("Project" and "Export" share a group).
///
/// O1 creates every button, each HIDDEN by the rule of the hidden controls
/// (PDFAppOcrFeatures::apply with the feature of the button: LanguagesMenu and ViewMenu stage O2,
/// RegionsMenu, ProjectMenu and ExportMenu stage O4); a divider is shown when its button and a
/// button before it are. While no button is built the page gives the shell no actions at all
/// (hasBuiltButton). registerPart builds LanguagesMenu (stage O2: PDFAppOcrLanguagesContribution,
/// pdfappocrlanguagesmenu.h); ViewMenu is built by the canvas part.
///
/// Who gives a button its behavior:
///  - the languages button, "Regions", "View": the stage that builds the feature registers a
///    PDFAppOcrToolbarContribution; the part calls its attach() with the button (the panel of the
///    button, its text - "Czech + English" -, its checked and enabled states are the
///    contribution's);
///  - "Project", "Export": the part opens the menu of the contribution point of the same name
///    under the button (PDFAppOcrWorkspace::openMenu); stage O4 registers the items.
///
/// Signals: none. The buttons are children: plain connections.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrToolbarPart : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppOcrToolbarPart(PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrToolbarPart() override;

    /// Declares the features this part builds (LanguagesMenu) and registers their contributions
    static void registerPart();

    /// The features of the buttons, in the order of the toolbar
    static const std::vector<PDFAppOcrFeature>& getButtonFeatures();

    /// A button of the toolbar is built (the page has actions to show)
    static bool hasBuiltButton();

    /// "Regions", "View", "Project", "Export"; empty for the languages button (its text are the
    /// chosen languages, set by its stage)
    static QString getButtonText(PDFAppOcrFeature feature);
    static QString getButtonIconName(PDFAppOcrFeature feature);

    QToolButton* getButton(PDFAppOcrFeature feature) const;

    /// The divider before the button; nullptr for a button without one
    QWidget* getDivider(PDFAppOcrFeature feature) const;

private:
    void onProjectClicked();
    void onExportClicked();
    void openButtonMenu(PDFAppOcrMenuPoint point, PDFAppOcrFeature feature);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    std::map<PDFAppOcrFeature, QPointer<QToolButton>> m_buttons;
    std::map<PDFAppOcrFeature, QPointer<QWidget>> m_dividers;
};

}   // namespace pdf

#endif // PDFAPPOCRTOOLBAR_H
