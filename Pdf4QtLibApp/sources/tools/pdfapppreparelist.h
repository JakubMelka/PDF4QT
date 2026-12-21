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

#ifndef PDFAPPPREPARELIST_H
#define PDFAPPPREPARELIST_H

#include "pdfappglobal.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfapptoolpanelparts.h"
#include "pdfcomponentdelegates.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfscanpreparationsession.h"

#include <QAbstractListModel>
#include <QCoreApplication>
#include <QMetaType>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppToolGUIPrepareScans;

/// What one row of the page list of Prepare Scanned Pages shows (frame convert-prepare-scans, left panel): the check
/// box, "Page n", the tags straightened with the angle / split / cropped / warning. Plain data made from
/// PDFScanPreparationPageFacts and the settings of the page (PDFAppPreparePageListModel::getRow).
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppPreparePageRow
{
    PDFInteger pageIndex = -1;
    QString title;                  ///< "Page 3"
    bool isChecked = false;
    bool isCurrent = false;         ///< The page the canvas shows (the selection fill, the title in the accent color)
    bool isStraightened = false;
    QString angleText;              ///< "1.8°" of the tag "straightened"
    bool isSplit = false;
    bool isCropped = false;
    bool hasWarning = false;
    QString toolTip;                ///< The warnings of the page, one per line (plain text)
    QString accessibleText;         ///< The page, its tags and its check
};

/// The texts of the left panel (frame convert-prepare-scans): the row tags, the header, the legend, the warnings
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareListTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppPrepareListTexts)

public:
    PDFAppPrepareListTexts() = delete;

    /// "48 pages · 48 checked · 24 changed" / "48 pages · 48 checked · detecting"
    static QString getHeaderText(int pages, int checkedPages, int changedPages, bool isDetecting);

    /// The legend under the list ("⟲ straightened · ▯▯ split · ✂ cropped · ⚠ warning · keys [ and ] rotate by 0.05°, with
    /// Shift by 0.5°") - the glyphs of the frame are the icons of the tags in the rows
    static QString getLegendText();

    /// "Page 3"
    static QString getPageTitle(PDFInteger pageIndex);

    /// The sentence of a warning of a page (PDFScanPreparationWarning); empty for an unknown value
    static QString getWarningText(PDFScanPreparationWarning warning);

    /// The sentences of the warnings of a page (one per set bit, in the order of the enumeration)
    static QStringList getWarningTexts(quint32 warnings);

    /// The warnings of the page and, last, the sentence of its detection (PDFScanPreparationPageFacts::detectionNote,
    /// R13a-14) - the tooltip of its row
    static QStringList getPageWarningTexts(const PDFScanPreparationPageFacts& facts);

    /// An angle in degrees by PDFAppLocale ("1.84°"), \p decimals digits
    static QString getAngleText(double angle, int decimals);

    /// The item of the page filter "Skew above 0.5°" (frame r1.6) with the threshold of its field (R13c-9): at most
    /// the two decimals of the field, no trailing zeros ("1.2°", "1°", "0.25°"), by PDFAppLocale
    static QString getSkewFilterText(double threshold);
};

/// THE PAGES OF THE SESSION AS A LIST MODEL (frame convert-prepare-scans, left panel): one row per page, never a widget
/// per page. data() asks the session for the one page of its row (getPageFacts, getPageSettings, isPageChecked) - a
/// viewport reads the rows it shows (getRowReadCount). A change of a page (pageChanged) is a dataChanged of its row; a
/// change of many (pagesChanged) one dataChanged of all rows; a new revision resets the model.
///
/// THE FILTER (the list of frame -menus: All pages, Pages with changes, Skew above the threshold, Pages with warnings):
/// under a filter other than All the rows are the pages of the filter, made again at most once per turn of the event
/// loop after a change (linear in the pages); a page whose membership changed queues that. The check boxes write
/// PDFScanPreparationSession::setCheckedPages.
///
/// The session and the GUI are outside of the subtree of the model: connected by PDFDeferredDeletion::connect.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPreparePageListModel : public QAbstractListModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractListModel;

public:
    enum Role
    {
        PageIndexRole = Qt::UserRole + 1,   ///< qlonglong
        RowRole = Qt::UserRole + 2          ///< PDFAppPreparePageRow
    };

    enum class Filter
    {
        All,
        Changed,
        Skew,
        Warnings
    };

    explicit PDFAppPreparePageListModel(PDFAppToolGUIPrepareScans* gui, QObject* parent);
    virtual ~PDFAppPreparePageListModel() override;

    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;

    QModelIndex getIndex(PDFInteger pageIndex) const;
    PDFInteger getPageIndex(const QModelIndex& index) const;

    /// The row of a page, made from the session now
    PDFAppPreparePageRow getRow(PDFInteger pageIndex) const;

    Filter getFilter() const { return m_filter; }
    double getSkewThreshold() const { return m_skewThreshold; }

    /// The filter of the rows; the threshold of Skew in degrees (finite, 0 - MaximumDeskewAngle)
    void setFilter(Filter filter, double skewThreshold);

    /// The page belongs to the filter (one page of the session)
    bool isPageInFilter(PDFInteger pageIndex) const;

    /// Checks or unchecks the pages (one change of the checked pages of the session). \returns the outcome
    PDFOCRPartOutcome setPagesChecked(const std::vector<PDFInteger>& pages, bool isChecked);

    /// The rows of the filter again now (normally once per turn of the event loop)
    void updateRows();

    /// The rows built since the model was made (the bound of a list of 2 000 pages)
    quint64 getRowReadCount() const { return m_rowReadCount; }

private:
    void onRevisionChanged();
    void onPageChanged(qint64 pageIndex);
    void onPagesChanged();
    void onCurrentPageChanged();
    void onRowsQueued();

    PDFScanPreparationSession* getSession() const;
    void queueRows();
    void emitRowChanged(PDFInteger pageIndex);

    QPointer<PDFAppToolGUIPrepareScans> m_gui;
    QPointer<PDFScanPreparationSession> m_session;
    PDFInteger m_pageCount = 0;
    Filter m_filter = Filter::All;
    double m_skewThreshold = 0.5;
    std::vector<PDFInteger> m_rows;                 ///< The pages of the rows under a filter, ascending
    PDFInteger m_currentPage = -1;
    bool m_isRowsQueued = false;
    mutable quint64 m_rowReadCount = 0;
};

/// A row of the page list (frame convert-prepare-scans): the check box, the title (the accent color on the current
/// page) and the tags at the trailing end (straightened with the angle, split, cropped, warning - the icons deskew,
/// split-spread, crop, alert-triangle). The check box is an action of the delegate (a click on it neither selects nor
/// makes the row current; it writes Qt::CheckStateRole). One height for all rows. Right-to-left by visualRect.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPreparePageDelegate : public PDFRowDelegate
{
    Q_OBJECT

private:
    using BaseClass = PDFRowDelegate;

public:
    enum ActionId
    {
        CheckAction = 0
    };

    static constexpr int ROW_HEIGHT = 35;

    explicit PDFAppPreparePageDelegate(QObject* parent);
    virtual ~PDFAppPreparePageDelegate() override;

    static PDFAppPreparePageRow getRow(const QModelIndex& index);
    static QRectF getCheckBoxRect(const QRectF& rowRect, Qt::LayoutDirection direction);

    virtual QList<PDFRowDelegate::Action> getActions(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    virtual bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index) override;

protected:
    virtual void paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const override;
    virtual QSize getItemSize(const QStyleOptionViewItem& option, const QModelIndex& index, int width) const override;
    virtual void performAction(QAbstractItemView* view, const QModelIndex& index, int action) override;
    virtual bool hasActions() const override { return true; }
};

/// THE LEFT PANEL "PAGES" OF PREPARE SCANNED PAGES (the zone PDFAppToolGUIPrepareScans::ZONE_PAGES; frame
/// convert-prepare-scans): the header "Pages" with "48 pages · 48 checked · 24 changed" (from getForecast; "detecting"
/// while the detection runs), the buttons All / None / Invert, the filter list with its threshold spin, the list of
/// the pages (PDFAppPreparePageListModel in the view of the page list of Recognize Text: Space checks the selected
/// rows), the legend. The current row is the current page of the tool both ways; the slots of the view react from the
/// event loop (PDFAppItemViewSignalRelay).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPreparePagesPanel : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPreparePagesPanel(PDFAppToolGUIPrepareScans* gui, QWidget* parent);
    virtual ~PDFAppPreparePagesPanel() override;

    PDFAppPreparePageListModel* getModel() const { return m_model; }
    PDFAppOcrPageListView* getView() const { return m_view.data(); }
    PDFAppToolPanelHeader* getHeader() const { return m_header.data(); }
    PDFAppOcrChoiceBox* getFilterBox() const { return m_filter.data(); }
    PDFDoubleSpinBox* getThresholdSpin() const { return m_threshold.data(); }
    QPushButton* getAllButton() const { return m_allButton.data(); }
    QPushButton* getNoneButton() const { return m_noneButton.data(); }
    QPushButton* getInvertButton() const { return m_invertButton.data(); }
    PDFLabel* getLegend() const { return m_legend.data(); }

    /// The choices of the filter list (frame -menus)
    static std::vector<PDFAppPreparePageListModel::Filter> getFilters();

private:
    void onAllClicked();
    void onNoneClicked();
    void onInvertClicked();
    void onFilterChosen(int value);
    void onThresholdEntered(double value);
    void onCurrentRowChanged();
    void onCheckToggleRequested();
    void onStateChanged();
    void onCurrentPageChanged();

    void updateHeader();
    void selectCurrentPage();
    void showOutcome(const PDFOCRPartOutcome& outcome);

    QPointer<PDFAppToolGUIPrepareScans> m_gui;
    PDFAppPreparePageListModel* m_model = nullptr;  ///< A child
    QPointer<PDFAppToolPanelHeader> m_header;
    QPointer<QPushButton> m_allButton;
    QPointer<QPushButton> m_noneButton;
    QPointer<QPushButton> m_invertButton;
    QPointer<PDFAppOcrChoiceBox> m_filter;
    QPointer<PDFDoubleSpinBox> m_threshold;
    QPointer<PDFAppOcrPageListView> m_view;
    QPointer<PDFLabel> m_legend;
};

}   // namespace pdf

Q_DECLARE_METATYPE(pdf::PDFAppPreparePageRow)

#endif // PDFAPPPREPARELIST_H
