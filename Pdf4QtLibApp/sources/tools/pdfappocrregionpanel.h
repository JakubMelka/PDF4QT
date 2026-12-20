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

#ifndef PDFAPPOCRREGIONPANEL_H
#define PDFAPPOCRREGIONPANEL_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrregions.h"
#include "pdfapptoolpanelpopup.h"

#include <QPointer>
#include <QToolButton>

#include <map>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE PANEL OF THE BUTTON "REGIONS" (feature RegionsMenu; frame convert-ocr-menus-regions 23, panel-regions w 320):
/// Add region · Add excluded region · Regions from blocks, a divider, Region properties… · Remove region. Each row has
/// the description of the frame while it can run; a row that cannot is disabled and its description, tooltip and
/// accessible description are the reason of its guard (PDFAppOcrCanvasRegions::getCommandGuard: "Available after the
/// recognition" for Regions from blocks, "Select a region first" without a selection, the refusal of the regions of
/// the page). The rows are read again when the panel shows and when the page, the state or the selection changes.
/// A click closes the panel and queues the command of the regions part of the canvas (the shown page, the selected
/// region).
///
/// The button is checked while the panel is open (the toolbar) and while a drawing of a region is the active mode of
/// the canvas (frame 26).
///
/// A part: a child of its button, opened by the toolbar of the tool (PDFAppToolToolbar::addPanel). The workspace, the
/// state, the arbiter and the regions part are outside of its subtree: held by QPointer, connected by
/// PDFDeferredDeletion::connect. Emits nothing of its own. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionsPanel : public PDFAppToolPanelPopup
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolPanelPopup;

public:
    static constexpr int PANEL_WIDTH = 320;

    explicit PDFAppOcrRegionsPanel(PDFAppOcrWorkspace* workspace, QToolButton* button, PDFAppDocumentView* view, QWidget* parent);
    virtual ~PDFAppOcrRegionsPanel() override;

    /// The row of a command (nullptr = none)
    PDFTileRow* getRow(PDFAppOcrCanvasRegions::Command command) const;

    /// The rows from the guards of now
    void updateRows();

protected:
    virtual void showEvent(QShowEvent* event) override;

private:
    void onRowClicked();
    void onStateChanged();
    void onActiveModeChanged();
    void onSelectionChanged();

    /// Connects the selection of the regions part of the canvas (made after the toolbar) once it exists
    void watchRegions();

    /// The button checked while a drawing of a region is active (and while the panel is open)
    void updateButton();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<QToolButton> m_button;
    QPointer<PDFAppOcrCanvasRegions> m_regions;     ///< Watched once it exists
    std::map<PDFAppOcrCanvasRegions::Command, QPointer<PDFTileRow>> m_rows;
};

/// The toolbar contribution of the button Regions (stage O4): attaches the panel to the button
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionsToolbarContribution : public PDFAppOcrToolbarContribution
{
public:
    PDFAppOcrRegionsToolbarContribution() = default;
    virtual ~PDFAppOcrRegionsToolbarContribution() override;

    virtual PDFAppOcrFeature getFeature() const override { return PDFAppOcrFeature::RegionsMenu; }
    virtual void attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const override;

    /// The panel the contribution attached to the button (nullptr = none)
    static PDFAppOcrRegionsPanel* getPanel(QToolButton* button);
};

}   // namespace pdf

#endif // PDFAPPOCRREGIONPANEL_H
