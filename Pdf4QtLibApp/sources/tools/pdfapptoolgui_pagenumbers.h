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

#ifndef PDFAPPTOOLGUI_PAGENUMBERS_H
#define PDFAPPTOOLGUI_PAGENUMBERS_H

#include "pdfappglobal.h"
#include "pdfappdeclarativetoolgui.h"
#include "pdfapppagenumberoverlay.h"
#include "pdfapptoolpagestage.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfdocumenttoolshell.h"

#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfdocument.h"
#include "pdfdocumenttool_pagenumbers.h"
#include "pdffluentwidgets.h"

#include <QPointer>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QWidget>

#include <map>
#include <vector>

class QAbstractButton;
class QButtonGroup;
class QCheckBox;

namespace pdf
{

class PDFAppPageNumberOverlay;
class PDFAppParagraph;
class PDFAppSettingControl;
class PDFAppToolCallout;
class PDFAppToolPageCanvas;
class PDFAppToolPageSelectionBinder;
class PDFColorSwatchRow;
class PDFComboBox;
class PDFDoubleSpinBox;
class PDFKeyValueList;
class PDFLabel;
class PDFLineEdit;
class PDFPageSelection;
class PDFSpinBox;
class PDFTileRow;

/// The tool edit.page-numbers (Add Page Numbers, GUI_overhaul/page_numbers/plan.md)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolGUIPageNumbers
{
public:
    PDFAppToolGUIPageNumbers() = delete;

    /// Registers what is not registered yet: the tool in PDFDocumentToolRegistry and its GUI in
    /// PDFDocumentToolGUIRegistry (PDFAppBuiltinTools::registerAll)
    static void registerPageNumbersTools();
};

/// The grid of the position of the panel Position (edit-page-numbers-menus-position): three columns
/// and three rows of cells in the shape of a page; the top and the bottom row are the six preset
/// positions, the middle row is drawn empty and is not offered. The chosen cell is filled bg/accent
/// with the icon of the tool. A click or Space / Enter on the focus cell chooses (positionChosen);
/// the arrows move the focus cell over the six cells (the picture is never mirrored).
///
/// Ownership: a child of its panel. No children.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPageNumberPositionGrid : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// The cells 24 x 24, 6 apart in a row, the page 10 around them, 136 high
    static constexpr int CELL_SIZE = 24;
    static constexpr int COLUMN_GAP = 6;
    static constexpr int PAGE_PADDING = 10;
    static constexpr int PAGE_HEIGHT = 136;
    static constexpr int CELL_RADIUS = 4;
    static constexpr int DOT_SIZE = 6;

    explicit PDFAppPageNumberPositionGrid(QWidget* parent);
    virtual ~PDFAppPageNumberPositionGrid() override;

    /// The position of a cell (0 - 8, row * 3 + column from the top left; the middle row has none)
    static QString getCellPosition(int index);
    static int getPositionCell(const QString& position);

    /// The chosen position (no signal); an empty or a custom position chooses no cell
    void setPosition(const QString& position);
    const QString& getPosition() const { return m_position; }

    /// The cell of the keyboard and the cell under the pointer (-1 = none)
    int getFocusIndex() const { return m_focusIndex; }

    /// The rectangle of the page and of a cell in the coordinates of the widget; the cell at a position
    /// (-1 = none, also for the middle row)
    QRect getPageRect() const;
    QRect getCellRect(int index) const;
    int getCellAt(const QPoint& position) const;

    virtual QSize sizeHint() const override;
    virtual QSize minimumSizeHint() const override;

Q_SIGNALS:
    /// The user has chosen the cell of the position
    void positionChosen(const QString& position);

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual bool event(QEvent* event) override;

private:
    /// Chooses the cell (the last call: emits)
    void choose(int index);
    void setHoveredIndex(int index);

    /// The accessible description: the title of the cell of the keyboard, ", chosen" for the chosen one
    void updateDescription();

    QString m_position;
    int m_focusIndex = 7;
    int m_hoveredIndex = -1;
};

/// The panel Position of the toolbar (edit-page-numbers-menus-position): the caption, the grid of the
/// position, the title of the chosen position with its explanation, the check box Mirror on even
/// pages with its sentence, Distance from the edge in millimeters (disabled for a custom box), and
/// the row Draw on the page. A cell closes the panel and is announced (positionChosen), the row too
/// (drawRequested); the check box and the field write their parameters through the binder.
///
/// Ownership: the panel belongs to its toolbar button; its parts are its children, the binders too.
/// It holds the model by a QPointer.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPageNumberPositionPanel : public PDFAppToolPanelPopup
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolPanelPopup;

public:
    /// The width of the panel (edit-page-numbers-menus-position: 340)
    static constexpr int PANEL_WIDTH = 340;
    static constexpr int FIELD_WIDTH = 84;

    explicit PDFAppPageNumberPositionPanel(PDFDocumentToolGUI* gui, QWidget* parent);
    virtual ~PDFAppPageNumberPositionPanel() override;

    PDFAppPageNumberPositionGrid* getGrid() const { return m_grid; }
    PDFLabel* getTitleLabel() const { return m_title; }
    QCheckBox* getMirrorCheckBox() const;
    PDFDoubleSpinBox* getDistanceSpinBox() const;
    PDFTileRow* getDrawRow() const { return m_drawRow; }

    /// The panel shows the position: its title, the cell, the distance enabled only for a preset
    void setPosition(const QString& position, const QString& title, bool isPlaced);

Q_SIGNALS:
    /// A cell has been chosen (the panel is closed)
    void positionChosen(const QString& position);

    /// Draw on the page has been chosen (the panel is closed)
    void drawRequested();

private:
    void onCellChosen(const QString& position);
    void onDrawClicked();

    QPointer<PDFAppPageNumberPositionGrid> m_grid;
    QPointer<PDFLabel> m_title;
    QPointer<PDFAppSettingControl> m_mirror;
    QPointer<PDFAppSettingControl> m_distance;
    QPointer<QWidget> m_distanceLabel;
    QPointer<PDFTileRow> m_drawRow;
};

/// Add Page Numbers (edit.page-numbers, the frames edit-page-numbers*): the toolbar has the menus of
/// the style and of the format, the panel of the position and three toggles of the alignment; the
/// left panel the pages to number and the first number; the right panel Appearance (the font, the
/// size, the color, the custom format), Preview and Summary. The canvas shows the first selected page
/// with the box of the number (PDFAppPageNumberOverlay) and its number drawn by the placement of the
/// core (PDFDocumentToolPageNumbers::getPlacement - the same function the run uses).
///
/// The GUI starts without a position (the state empty: the callout Place the number box, the
/// confirmation disabled); a cell of the panel, a drawing, a drag or a key on the box places it. A
/// drag or a drawing makes the position custom with the first selected page as its reference page.
///
/// Ownership: the shell owns this GUI and the parts (the toolbar, the panels, the canvas page); the
/// overlay is a child of the stage; every part is held by a QPointer.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPageNumbersToolGUI : public PDFAppDeclarativeToolGUI
{
    Q_OBJECT

private:
    using BaseClass = PDFAppDeclarativeToolGUI;

public:
    /// The format presets of the menu Format (Number only, Number / total, Page number, Page number of
    /// total) and the index of Custom...
    static constexpr int FORMAT_PRESET_COUNT = 4;
    static constexpr int FORMAT_CUSTOM_INDEX = 4;

    explicit PDFAppPageNumbersToolGUI(QObject* parent = nullptr);
    virtual ~PDFAppPageNumbersToolGUI() override;

    /// The format strings of the presets (what is written: "@", "@ / #", "Page @", "Page @ of #")
    static QStringList getFormatPresets();

    /// The index of the preset of a format, -1 = none (a custom format)
    static int getFormatPresetIndex(const QString& format);

    virtual QWidget* createCanvasPage(QWidget* parent) override;
    virtual void onParametersChanged(const QString& name) override;
    virtual void onDocumentChanged() override;
    virtual void onRunStateChanged(bool isRunning) override;
    virtual bool isConfirmEnabled() const override;
    virtual QString getConfirmRefusalReason() const override;
    virtual std::vector<PDFAppToolKeyGroup> getKeyGroups() const override;
    virtual QVariantMap getRunParameters() const override;
    virtual QString getConfirmText() const override;
    virtual QString getStatusText() const override;
    virtual void fillResultInput(PDFAppToolResultInput* input) const override;
    virtual bool handleEscape() override;
    virtual QString getEscapeModeName() const override;

    /// The box is placed (a cell, a drawing, a drag or a key); false in the state empty
    bool isPlaced() const { return m_isPlaced; }

    /// A drawing of the box is in progress
    bool isDrawing() const;

    /// The range of the page selection has an error (it is not in the model then)
    bool hasRangeError() const;

    /// The values of the model with the default family of the system for an empty family
    QVariantMap getValues() const;

    /// The pages of the selection (indices from 0), as the core decides them
    std::vector<PDFInteger> getTargetPages() const;

    /// The page of the preview: the first selected page (index from 0, -1 = none)
    PDFInteger getPreviewPage() const { return m_previewPage; }

    /// The placement of the number of the page of the preview (the core)
    PDFDocumentToolPageNumberPlacement getPreviewPlacement() const;

    /// The error of a parameter of the validation of the core (empty = none)
    QString getError(const QString& parameter) const;

    /// The family of the numbers: the parameter, or the default font of the system for an empty one
    QString getFamily() const;

    /// The toolbar and the panel (the actions of the user; each the last call)
    void chooseStyle(const QString& styleId);
    void chooseFormatPreset(int index);
    void choosePosition(const QString& position);
    void chooseAlignment(const QString& alignment);
    void startDrawing();

    /// Parts (nullptr = none)
    QToolButton* getStyleButton() const;
    PDFTileRow* getStyleRow(const QString& styleId) const;
    QToolButton* getFormatButton() const;
    PDFTileRow* getFormatRow(int index) const;
    QToolButton* getPositionButton() const { return m_positionButton; }
    PDFAppPageNumberPositionPanel* getPositionPanel() const { return m_positionPanel; }
    QToolButton* getAlignmentButton(const QString& alignment) const;
    PDFPageSelection* getPageSelection() const { return m_pageSelection; }
    PDFSpinBox* getFirstNumberSpinBox() const;
    PDFLabel* getFirstNumberError() const { return m_firstNumberError; }
    PDFComboBox* getFontComboBox() const { return m_fontCombo; }
    PDFLabel* getFontNote() const { return m_fontNote; }
    PDFDoubleSpinBox* getFontSizeSpinBox() const;
    PDFColorSwatchRow* getColorRow() const { return m_colorRow; }
    QWidget* getCustomFormatPart() const { return m_customFormatPart; }
    PDFLineEdit* getCustomFormatField() const;
    PDFLabel* getCustomFormatError() const { return m_customFormatError; }
    PDFLabel* getPreviewLabel() const { return m_previewText; }
    PDFLabel* getPreviewCaption() const { return m_previewCaption; }
    PDFKeyValueList* getSummary() const { return m_summary; }
    PDFAppToolCallout* getErrorCallout() const { return m_errorCallout; }
    PDFAppToolPageCanvas* getCanvas() const { return m_canvas; }
    PDFAppPageNumberOverlay* getOverlay() const { return m_overlay; }
    PDFAppToolCallout* getEmptyCallout() const { return m_emptyCallout; }

protected:
    virtual void describeToolbar(PDFAppToolPanelBuilder& builder) override;
    virtual void describeRightPanel(PDFAppToolPanelBuilder& builder) override;
    virtual void describeLeftPanel(PDFAppToolPanelBuilder& builder) override;

private:
    /// Everything after a change: the validation of the core, the parts, the Primary button, the
    /// status bar (the last calls: they may delete this GUI)
    void updateAll();

    /// Once, with the model: the English default format of the core becomes the translated preset
    /// "Page @ of #" (no undo step); known limit: a stored last value equal to it is translated too
    /// (the model does not tell a restored value from the default)
    void translateDefaultFormat();

    /// The parts show the values
    void updateTool();
    void updateToolbar(const PDFDocumentToolPageNumberSettings& settings);
    void updateRightPanel(const PDFDocumentToolPageNumberSettings& settings, const PDFDocumentToolPageNumberPlacement& placement, const std::vector<PDFInteger>& targets);
    void updateCanvas(const PDFDocumentToolPageNumberSettings& settings, const PDFDocumentToolPageNumberPlacement& placement);
    void updateFamilies();

    /// The document shown in the tab and its page (nullptr = none)
    PDFDocumentPointer getShownDocument() const;
    const PDFPage* getPage(PDFInteger page) const;
    PDFInteger getPageCount() const;

    /// The text of the first numbered page ("–" when it cannot be written)
    QString getPreviewText(const PDFDocumentToolPageNumberSettings& settings, const PDFDocumentToolPageNumberPlacement& placement) const;

    /// The numbers of the selected pages in the style ("1 – 1,592"; "–" when they cannot be written)
    QString getNumbersText(const PDFDocumentToolPageNumberSettings& settings, PDFInteger count) const;

    /// The title of an option of an Enum parameter of the core
    QString getOptionTitle(const char* parameter, const QString& optionId) const;

    /// The short title of a style ("Arabic 1, 2, 3") and its row title / description
    static QString getStyleTitle(const QString& styleId);

    /// The page of the preview is mirrored by Mirror on even pages (an even page number of the document)
    bool isPreviewMirrored() const;

    /// The box of the overlay (units of the page) as a custom box in millimeters of the reference page
    QRectF getCustomBoxMM(const QRectF& rect) const;

    void onShellStateChanged(pdf::PDFDocumentToolShell::State state);
    void onPageSelectionChanged();
    void onStyleRowClicked();
    void onFormatRowClicked();
    void onAlignmentClicked(QAbstractButton* button);
    void onPositionChosen(const QString& position);
    void onDrawRequested();
    void onFontActivated(int index);
    void applyFontFamily(const QString& family);
    void onFontDatabaseChanged();
    void onColorSelected(const QColor& color);
    void onOverlayRectChanged(const QRectF& rect);
    void onOverlayRectChosen(const QRectF& rect);
    void onOverlayDrawingChanged();
    void onOverlayDragFinished();
    void followPages();
    void showPreviewPageInView();

    // Toolbar
    QPointer<PDFAppToolPanelPopup> m_stylePanel;
    std::map<QString, QPointer<PDFTileRow>> m_styleRows;
    QPointer<PDFAppToolPanelPopup> m_formatPanel;
    std::vector<QPointer<PDFTileRow>> m_formatRows;
    QPointer<QToolButton> m_positionButton;
    QPointer<PDFAppPageNumberPositionPanel> m_positionPanel;
    QPointer<QButtonGroup> m_alignmentGroup;
    std::map<QString, QPointer<QToolButton>> m_alignmentButtons;

    // Left panel
    QPointer<PDFPageSelection> m_pageSelection;
    QPointer<PDFAppToolPageSelectionBinder> m_binder;
    QPointer<PDFAppSettingControl> m_firstNumber;
    QPointer<PDFLabel> m_firstNumberError;

    // Right panel
    QPointer<PDFAppToolCallout> m_errorCallout;
    QPointer<PDFComboBox> m_fontCombo;
    QPointer<PDFLabel> m_fontNote;
    QPointer<PDFAppSettingControl> m_fontSize;
    QPointer<PDFColorSwatchRow> m_colorRow;
    QPointer<QWidget> m_customFormatPart;
    QPointer<PDFAppSettingControl> m_customFormat;
    QPointer<PDFLabel> m_customFormatError;
    QPointer<PDFLabel> m_previewText;
    QPointer<PDFLabel> m_previewCaption;
    QPointer<PDFKeyValueList> m_summary;

    // Canvas
    QPointer<PDFAppToolPageCanvas> m_canvas;
    QPointer<PDFAppPageNumberOverlay> m_overlay;
    QPointer<PDFAppToolCallout> m_emptyCallout;

    PDFDocumentPointer m_pageDocument;      ///< The version, whose pages the values name
    PDFInteger m_previewPage = -1;
    std::map<QString, QString> m_errors;    ///< The errors of the validation by parameter
    QStringList m_families;
    bool m_isFamiliesStale = true;
    bool m_isDefaultFormatChecked = false;
    bool m_isPlaced = false;
    bool m_isCustomFormatShown = false;
    bool m_isDeciding = false;
    bool m_isRunning = false;
    bool m_isShellConnected = false;
};

}   // namespace pdf

#endif // PDFAPPTOOLGUI_PAGENUMBERS_H
