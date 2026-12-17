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

#ifndef PDFAPPOCRVIEWMENU_H
#define PDFAPPOCRVIEWMENU_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrwordmarks.h"
#include "pdfapptoolpanelpopup.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QWidget>

#include <map>
#include <vector>

class QToolButton;

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFTileRow;

/// What the canvas shows (frame convert-ocr-menus-view, the first group of the panel)
enum class PDFAppOcrPageView
{
    Original,       ///< "Original page": the page as it is in the PDF
    Working,        ///< "Working image": the image the engine recognizes, after the preprocessing
    SideBySide      ///< "Side by side": the original and the working image, the zoom synchronized
};

/// THE CHOICES OF THE VIEW MENU FOR ONE OPEN TOOL: the view of the page and the marks. They are no
/// stored value (the settings of the tool, pdfocrsettings.h, have none for them): they live as long
/// as the open tool, so a toolbar built again (a change of the language) and the canvas read the
/// same values. Defaults of the frame: Original page, Mark words to review and Show regions on.
///
/// One object per open tool: a child of the workspace, created by get() at the first need; the
/// canvas and the panels hold it by QPointer and connect changed() by
/// PDFDeferredDeletion::connect (it is outside of their subtrees). Signal changed(), emitted last
/// after a real change. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrViewOptions : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrViewOptions(QObject* parent);
    virtual ~PDFAppOcrViewOptions() override;

    /// The options of the open tool of the workspace (created as its child once); nullptr without a
    /// workspace or after its shutDown
    static PDFAppOcrViewOptions* get(PDFAppOcrWorkspace* workspace);

    PDFAppOcrPageView getView() const { return m_view; }
    void setView(PDFAppOcrPageView view);

    bool isMarkWordsToReview() const { return m_marks.markWordsToReview; }
    void setMarkWordsToReview(bool isOn);

    bool isOutlineAllWords() const { return m_marks.outlineAllWords; }
    void setOutlineAllWords(bool isOn);

    /// "Show regions": the regions of stage O4 follow it (its row is hidden until then)
    bool isShowRegions() const { return m_isShowRegions; }
    void setShowRegions(bool isOn);

    const PDFAppOcrWordMarkOptions& getWordMarkOptions() const { return m_marks; }

Q_SIGNALS:
    void changed();

private:
    PDFAppOcrPageView m_view = PDFAppOcrPageView::Original;
    PDFAppOcrWordMarkOptions m_marks;
    bool m_isShowRegions = true;
};

/// The legend of the View panel: a row per mark (swatch 30 x 16, the text Regular 13). A picture of
/// the marks, no control: the rows of a stage not built are left out (Selected word - the review of
/// O3; the regions - O4). The swatch is at the leading side.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrViewLegend : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int ROW_HEIGHT = 28;
    static constexpr int SWATCH_WIDTH = 30;
    static constexpr int SWATCH_HEIGHT = 16;
    static constexpr int SWATCH_GAP = 12;
    static constexpr int SIDE_PADDING = 10;

    explicit PDFAppOcrViewLegend(QWidget* parent);
    virtual ~PDFAppOcrViewLegend() override;

    /// The rows shown, in their order
    const std::vector<PDFAppOcrLegendItem>& getItems() const { return m_items; }

    static QString getItemText(PDFAppOcrLegendItem item);

    /// The rectangle of the swatch of the row (coordinates of the widget)
    QRectF getSwatchRect(int row) const;

    virtual QSize sizeHint() const override;
    virtual QSize minimumSizeHint() const override;

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void changeEvent(QEvent* event) override;

private:
    void updateTexts();

    std::vector<PDFAppOcrLegendItem> m_items;
};

/// THE PANEL OF "VIEW" (frame convert-ocr-menus-view, panel-view, width 320): Original page ·
/// Working image · Side by side (one of them, the check mark at the chosen one), a divider, Mark
/// words to review · Outline all words · Show regions (each on or off), a divider, the caption
/// LEGEND and the legend. A click changes the options of the open tool; the panel stays open and
/// follows the options (another panel of a toolbar built again changes them too).
///
/// A part: a child of its button, opened by the toolbar of the tool (PDFAppToolToolbar::addPanel:
/// a popup, no nested event loop; Up / Down, Space and Esc of the panel). The options are held by
/// QPointer, connected by PDFDeferredDeletion::connect. Emits nothing of its own.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrViewPanel : public PDFAppToolPanelPopup
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolPanelPopup;

public:
    /// Width of the panel (panel-view)
    static constexpr int PANEL_WIDTH = 320;

    explicit PDFAppOcrViewPanel(PDFAppOcrViewOptions* options, PDFAppDocumentView* view, QWidget* parent);
    virtual ~PDFAppOcrViewPanel() override;

    /// The row of a view; nullptr for an unknown one
    PDFTileRow* getViewRow(PDFAppOcrPageView view) const;

    PDFTileRow* getMarkWordsRow() const { return m_markWordsRow.data(); }
    PDFTileRow* getOutlineWordsRow() const { return m_outlineWordsRow.data(); }
    PDFTileRow* getShowRegionsRow() const { return m_showRegionsRow.data(); }
    PDFAppOcrViewLegend* getLegend() const { return m_legend.data(); }

private:
    void onViewRowClicked();
    void onMarkWordsClicked();
    void onOutlineWordsClicked();
    void onShowRegionsClicked();
    void onOptionsChanged();

    /// The checked states of the rows from the options
    void updateRows();

    QPointer<PDFAppOcrViewOptions> m_options;
    std::map<PDFAppOcrPageView, QPointer<PDFTileRow>> m_viewRows;
    QPointer<PDFTileRow> m_markWordsRow;
    QPointer<PDFTileRow> m_outlineWordsRow;
    QPointer<PDFTileRow> m_showRegionsRow;
    QPointer<PDFAppOcrViewLegend> m_legend;
};

/// THE VIEW MENU (feature ViewMenu, stage O2): the toolbar contribution of the button "View". For
/// every toolbar the tool builds it gives the button its panel (PDFAppOcrViewPanel, a child of the
/// button) and adds it to the toolbar of the tool. Registered once by PDFAppOcrCanvasPart::
/// registerPart. Nothing it creates keeps a pointer to the contribution.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrViewMenuContribution : public PDFAppOcrToolbarContribution
{
public:
    PDFAppOcrViewMenuContribution() = default;
    virtual ~PDFAppOcrViewMenuContribution() override;

    virtual PDFAppOcrFeature getFeature() const override;
    virtual void attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const override;

    /// The panel the contribution attached to the button (nullptr = none)
    static PDFAppOcrViewPanel* getPanel(QToolButton* button);
};

/// The texts of the view menu that other parts show
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrViewMenu
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrViewMenu)

public:
    PDFAppOcrViewMenu() = delete;

    /// The status text while the View panel is open (frame convert-ocr-menus-view)
    static QString getStatusHint();

    /// The title of the row of a view ("Original page")
    static QString getViewTitle(PDFAppOcrPageView view);
};

}   // namespace pdf

#endif // PDFAPPOCRVIEWMENU_H
