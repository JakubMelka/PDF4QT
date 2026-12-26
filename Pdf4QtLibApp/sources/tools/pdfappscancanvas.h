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

#ifndef PDFAPPSCANCANVAS_H
#define PDFAPPSCANCANVAS_H

#include "pdfappglobal.h"
#include "pdfappscanedits.h"
#include "pdfappscanstage.h"
#include "pdfappscanstates.h"
#include "pdfappscanworkspace.h"

#include <QMenu>
#include <QPointer>
#include <QScrollArea>
#include <QToolButton>
#include <QWidget>

namespace pdf
{

/// THE CANVAS of Scan to PDF in the place of the document (package S5; every frame convert-scan*). It shows one view
/// (PDFAppScanCanvasFacts::getView decides which one, and what it says):
///  - a state without a page (PDFAppScanStateView): searching, no scanner, ready, scanning ...,
///  - the current page (PDFAppScanStage) with the bar above it: what the page is, the commands of PDFAppScanEdits, Fit
///    and 100 %,
///  - the preview of the glass with the frame of the area (PDFAppScanAreaFrame): the end of a drag is one setCustomArea,
/// and over it the message, that the last scan has ended early or that another tab scans (PDFAppScanMessageView). While
/// the message stands, the page below it cannot be changed here; the list, the panel and the toolbar can be used.
///
/// It reads PDFAppScanWorkspace: every signal of it leads to refresh, which writes only what has changed. The canvas
/// has no state of the scan of its own but what Try Again repeats and that the message of the other tab was read.
///
/// The shell makes the canvas ONCE (the list, the panel and the toolbar are made again after a change of the language):
/// it says its texts again itself at QEvent::LanguageChange.
///
/// ACCESSIBILITY: its accessible name and description are the shown state or page; a new view or message is announced.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanCanvas : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Geometry of convert-scan-page
    static constexpr int PADDING = 20;
    static constexpr int BAR_HEIGHT = 36;
    static constexpr int SEGMENT_WIDTH = 60;        ///< At least; a longer text of another language makes both wider
    static constexpr int SEGMENT_HEIGHT = 32;

    /// A narrower canvas has smaller margins (the window at its smallest size leaves about 190)
    static constexpr int NARROW_WIDTH = 260;
    static constexpr int NARROW_PADDING = 8;

    /// The title above the page is shown from this width, below it is the tooltip of the page
    static constexpr int MINIMUM_TITLE_WIDTH = 80;

    explicit PDFAppScanCanvas(PDFAppScanWorkspace* workspace, PDFAppScanEdits* edits, QWidget* parent);
    virtual ~PDFAppScanCanvas() override;

    /// "Page 1 / 3" and "151 %" of the status bar of the own tab, empty = the item is hidden
    QString getPageText() const;
    QString getZoomText() const;

    /// Esc on the canvas: a drag of the frame, the message, the preview. \returns something of the canvas has ended (the
    /// tool stays)
    bool handleEscape();

    /// What Esc does now ("Esc hides the preview"), empty = nothing
    QString getEscapeHint() const;

    /// The keys of the frame for the dialog Keyboard shortcuts
    std::vector<PDFAppToolKeyGroup> getKeyGroups() const;

    /// What the canvas shows
    PDFAppScanView getView() const { return m_view; }
    PDFAppScanStateView* getStateView() const { return m_stateView.data(); }
    PDFAppScanMessageView* getMessageView() const { return m_messageView.data(); }
    PDFAppScanStage* getStage() const { return m_stage.data(); }
    PDFAppScanAreaFrame* getAreaFrame() const { return m_areaFrame.data(); }
    PDFSegmentedControl* getZoomControl() const { return m_zoomControl.data(); }
    PDFLabel* getTitleLabel() const { return m_title.data(); }

    /// The button of a command of the page above the page, nullptr = the command has none there
    QToolButton* getCommandButton(PDFAppScanEdits::Command command) const;

    /// Does what a button of a state or of the message does; the last call of the caller
    void execute(PDFAppScanAction action);

    /// "297 × 210 mm": whole millimeters, as everywhere in the application
    static QString getSizeText(const QSizeF& size);

Q_SIGNALS:
    /// getPageText, getZoomText or getEscapeHint have changed
    void statusChanged();

protected:
    virtual void changeEvent(QEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    void createBar();
    QToolButton* createCommandButton(const QString& objectName, const QString& iconName);

    /// Reads the workspace again; the last call of a slot (statusChanged)
    void refresh();
    void updateTexts();
    void updateBar();

    /// What fits into the bar at the present width: the commands always, then Fit / 100 %, then the title
    void layoutBar();
    void updateStage();
    void updateCaption();

    /// The focus of a hidden or covered part (\p focused, before the change) goes to what stands there now
    void moveFocus(const QWidget* focused);
    void updateAccessibility();

    /// Emits statusChanged, when a text of the status has changed (the last call)
    void updateStatus();

    /// The size of the shown preview in millimeters
    QSizeF getPreviewSize() const;
    QString getPageTitle() const;
    bool isPictureShown() const { return m_view == PDFAppScanView::Page || m_view == PDFAppScanView::Preview; }

    void openScannerMenu();
    void onScannerChosen(QAction* action);
    void applyChosenScanner();
    void onTurnLeft();
    void onTurnRight();
    void onReplace();
    void onRemove();
    void onZoomChanged(int index);
    void onStageGeometryChanged();
    void onAreaChanging();
    void onAreaChosen(const QRectF& area);

    QPointer<PDFAppScanWorkspace> m_workspace;
    QPointer<PDFAppScanEdits> m_edits;

    QPointer<QWidget> m_bar;
    QPointer<PDFLabel> m_title;
    QPointer<QWidget> m_commands;               ///< The four buttons and the line behind them
    QPointer<QWidget> m_commandLine;            ///< The line between the commands and Fit / 100 %
    QPointer<QToolButton> m_turnLeftButton;
    QPointer<QToolButton> m_turnRightButton;
    QPointer<QToolButton> m_replaceButton;
    QPointer<QToolButton> m_removeButton;
    QPointer<PDFSegmentedControl> m_zoomControl;
    QPointer<QScrollArea> m_stageArea;
    QPointer<PDFAppScanStage> m_stage;
    QPointer<PDFAppScanAreaFrame> m_areaFrame;
    QPointer<QScrollArea> m_stateArea;
    QPointer<PDFAppScanStateView> m_stateView;
    QPointer<PDFAppScanMessageView> m_messageView;
    QPointer<QMenu> m_scannerMenu;              ///< Parented to the window, owned by the canvas
    QString m_chosenScannerId;

    PDFAppScanView m_view = PDFAppScanView::Unavailable;
    bool m_isUsedElsewhereRead = false;
    bool m_isLibraryAskedAgain = false;         ///< Try Again without the library has asked for it
    QString m_announcedText;
    QString m_statusTexts;                      ///< What statusChanged has said
};

}   // namespace pdf

#endif // PDFAPPSCANCANVAS_H
