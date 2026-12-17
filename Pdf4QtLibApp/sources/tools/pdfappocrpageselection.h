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

#ifndef PDFAPPOCRPAGESELECTION_H
#define PDFAPPOCRPAGESELECTION_H

#include "pdfappglobal.h"
#include "pdfapptoolpanelpopup.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QPointer>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <set>
#include <vector>

class QAbstractButton;
class QButtonGroup;
class QCheckBox;
class QLabel;
class QPushButton;
class QToolButton;

namespace pdf
{

class PDFAppOcrPageListModel;
class PDFAppOcrWorkspace;
class PDFDocument;
class PDFTileRow;

/// What the page selection of one open tool remembers besides the checked pages. The checked pages
/// themselves live ONLY in PDFOCRDocumentState::getCheckedPages; this is the session data of the state
/// (PDFOCRDocumentState::getSessionData), so a panel built again (a change of the language) shows the
/// same mode, range, filters and chip.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageSelectionData
{
    /// "Pages" All · Current · Selected · Range (frame convert-ocr, left panel item 1)
    enum class Mode
    {
        All,
        Current,        ///< The current page of the workspace
        Selected,       ///< The rows selected in the page list
        Range           ///< The text of the range field
    };

    /// The filter chips of the list (item 3)
    enum class ListFilter
    {
        All,
        Skipped,        ///< "Will be skipped" (before the first result)
        Attention,      ///< "Attention" (after it): skipped, without text, failed, outdated
        ToReview        ///< "To review": pages with words to review
    };

    Mode mode = Mode::All;
    QString range;                              ///< The text of the range field (also in another mode)
    bool isEven = false;                        ///< "Only": Even pages
    bool isOdd = false;                         ///< "Only": Odd pages
    bool isPortrait = false;
    bool isLandscape = false;
    ListFilter listFilter = ListFilter::All;
    std::vector<PDFInteger> listSelection;      ///< The pages of the selected rows of the list, ascending (the mode Selected); kept by index across a new revision and across the filters of the list (a page without a row stays)
    std::vector<PDFInteger> shownPages;         ///< The pages the document view shows (Check Pages › Visible pages); empty = the current page
};

/// THE RULES OF THE PAGE SELECTION (inventory PG07 - PG09): the pages of a mode narrowed by the filters,
/// the text of a range. Pure functions of their input, linear in the pages of the document.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageSelectionRules
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPageSelectionRules)

public:
    PDFAppOcrPageSelectionRules() = delete;

    struct Result
    {
        std::set<PDFInteger> pages;     ///< Indices from 0
        QString error;                  ///< The error of the range (the pages are empty then)

        bool isValid() const { return error.isEmpty(); }
    };

    /// The pages of the mode of \p data narrowed by its filters. Even and Odd together (or neither) keep
    /// every page, Portrait and Landscape too; the two kinds narrow each other. The parity is of the page
    /// number (from 1); the orientation of the page as it is shown (its rotated crop box; a page wider than
    /// high is landscape). The range is read as PDFPageRange::parse reads it ("1–3, 5", the en dash too);
    /// a range whose pages the filters remove all is the error "Selected page range is empty." (the old
    /// dialog). \p document may be null (no orientation filter then passes a page).
    static Result computePages(const PDFAppOcrPageSelectionData& data, PDFInteger pageCount, PDFInteger currentPage, const PDFDocument* document);

    /// The text of a range of pages for the range field: "1–3, 5–48" (frames 8, 58; numbers from 1 in
    /// plain digits - the field reads them back), at most MAXIMUM_RANGE_LENGTH characters (a longer list
    /// ends with "…", which the field refuses when the user confirms it)
    static QString formatRange(const std::set<PDFInteger>& pages);

    /// The longest text of the range field (the limit of QLineEdit)
    static constexpr int MAXIMUM_RANGE_LENGTH = 32767;

    /// The page passes the filters of \p data (see computePages)
    static bool passesFilters(const PDFAppOcrPageSelectionData& data, PDFInteger pageIndex, const PDFDocument* document);
};

/// THE CONTROLS ABOVE THE PAGE LIST (frames 0 convert-ocr, 7 -menus-select, 8 -pages-manual, 9 -pages-filter,
/// 58 -done-errors-selected; feature PageSelection): "Pages" with All · Current · Selected · Range, the range
/// field with its error, "Only" Even / Odd / Portrait / Landscape, the status line ("48 checked · 45 done"),
/// the menu button "Check Pages" with its panel and the filter chips with their counts. It writes the
/// checked pages into the state and nowhere else.
///
/// THE ONE RULE OF THE CHECKS: whenever the checked pages change (a check box of a row, Space on the list,
/// a choice of Check Pages, the result card's "Select only the failed pages"), and the pages of the mode
/// differ from them, the mode becomes Range with the text of the checked pages (frame 7 note, 8, 58). A
/// change of the mode, of a filter or a confirmed range (Enter, or the field losing the focus) checks the
/// pages of the mode. A new revision: All, Current and Selected check the pages of their mode again; Range
/// keeps the checks of the state (by index; pages the revision does not have are dropped by the state) and
/// writes them as its text.
///
/// The panel of Check Pages (frame 7, without a nested event loop) has exactly the entries of the frame:
/// None, Invert, Visible pages, Pages without text, Pages with a text layer from PDF4QT, Pages with errors and
/// Pages with words to review (the last two available after the recognition). A choice checks only its pages.
/// The helper selections are the page pass's (PDFOCRPagePass::select). Check Pages is disabled while the
/// apply runs.
///
/// The text for the status bar (frames 8, 9, 58) is getStatusText (signal statusTextChanged): the tool shell
/// shows it. The pages the document view shows come from setShownPages.
///
/// Signals: statusTextChanged, emitted last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageSelection : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Width of the panel of Check Pages (frame 7, panel-select)
    static constexpr int PANEL_WIDTH = 320;

    /// The status text names at most this many pages ("Will be skipped: page 4 …, page 5 …, page 6 …")
    static constexpr int MAXIMUM_STATUS_PAGES = 3;

    /// The entries of Check Pages, in their order
    enum class Choice
    {
        None,
        Invert,
        VisiblePages,
        WithoutText,
        WithOwnLayer,
        WithErrors,
        ToReview
    };

    /// \param footer The footer label of the list (in the footer slot of the part; the selection writes its
    ///        text and shows it under a filter chip)
    explicit PDFAppOcrPageSelection(PDFAppOcrWorkspace* workspace, PDFAppOcrPageListModel* model, PDFLabel* footer, QWidget* parent);
    virtual ~PDFAppOcrPageSelection() override;

    /// The session data of the selection in the state of the workspace (nullptr without a workspace)
    static PDFAppOcrPageSelectionData* getData(PDFAppOcrWorkspace* workspace);

    PDFSegmentedControl* getModeControl() const { return m_modes.data(); }
    PDFLineEdit* getRangeField() const { return m_rangeField.data(); }
    PDFLabel* getRangeError() const { return m_rangeError.data(); }
    QCheckBox* getFilterBox(int index) const;
    PDFLabel* getStatusLabel() const { return m_status.data(); }
    QToolButton* getCheckPagesButton() const { return m_checkPagesButton.data(); }
    PDFAppToolPanelPopup* getCheckPagesPanel() const { return m_panel.data(); }
    QPushButton* getChip(PDFAppOcrPageSelectionData::ListFilter filter) const;

    /// The row of a choice of the open panel of Check Pages (nullptr = closed or none)
    PDFTileRow* getChoiceRow(Choice choice) const;

    /// The text for the status bar (empty = the tool's own text)
    const QString& getStatusText() const { return m_statusText; }

    /// The pages the document view shows (Check Pages › Visible pages); empty = the current page
    void setShownPages(const std::vector<PDFInteger>& pages);

    /// Opens the panel of Check Pages (as a click on the button)
    void openCheckPages();

    /// Applies a choice of Check Pages (as its row in the panel does)
    void applyChoice(Choice choice);

    /// The selection of the list has changed (the part writes PDFAppOcrPageSelectionData::listSelection)
    void updateListSelection();

    /// Pages checked or unchecked by hand (the check box of a row, Space): the status text says it
    void noteHandChange(PDFInteger firstPage, int count, bool isChecked);

    /// Commits a range the user has typed and not confirmed yet, as Enter in the field would (the GUI
    /// calls it before it starts a recognition by Ctrl+Enter while the field has the focus). Nothing
    /// when the text of the field is the range of the session. The checks of the state are the last
    /// thing changed (a slot may delete this).
    void commitPendingValues();

    /// "48 checked · 45 done"
    static QString getCountText(int checked, int done, bool hasResults);

Q_SIGNALS:
    void statusTextChanged();

private:
    void onModeChanged(int index);
    void onRangeEdited();
    void onFilterToggled();
    void onChipClicked(QAbstractButton* button);
    void onCheckPagesClicked();
    void onChoiceRowClicked();
    void onCheckedPagesChanged();
    void onRevisionChanged();
    void onCurrentPageChanged();
    void onCountsChanged();
    void onThemeChanged();

    /// Checks the pages of the mode (a change of the user; an invalid range checks nothing and shows its error)
    void checkPagesOfMode();

    /// The rule of the checks (see the class): \returns the mode was switched to Range
    bool followCheckedPages();

    /// Shows the controls of the session data
    void updateControls();

    /// The counts, the status line, the chips, the footer, Check Pages
    void updateCounts();

    void setStatusText(const QString& text);

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrPageListModel> m_model;
    QPointer<PDFLabel> m_footer;
    QPointer<PDFSegmentedControl> m_modes;
    QPointer<PDFLineEdit> m_rangeField;
    QPointer<PDFLabel> m_rangeError;
    QPointer<QCheckBox> m_filters[4];
    QPointer<PDFLabel> m_status;
    QPointer<QLabel> m_statusIcon;
    QPointer<QToolButton> m_checkPagesButton;
    QPointer<PDFAppToolPanelPopup> m_panel;
    QPointer<QButtonGroup> m_chipGroup;         ///< A child
    QPointer<QPushButton> m_chips[4];
    QString m_statusText;
    bool m_isUpdating = false;                  ///< The selection writes the state or its controls itself
    bool m_wasSwitched = false;                 ///< The last change of the checks switched the mode to Range
};

}   // namespace pdf

#endif // PDFAPPOCRPAGESELECTION_H
