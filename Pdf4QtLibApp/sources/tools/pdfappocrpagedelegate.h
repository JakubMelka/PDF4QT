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

#ifndef PDFAPPOCRPAGEDELEGATE_H
#define PDFAPPOCRPAGEDELEGATE_H

#include "pdfappglobal.h"
#include "pdfaccenthue.h"
#include "pdfcomponentdelegates.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepass.h"
#include "pdfocrrunplanner.h"

#include <QCoreApplication>
#include <QImage>
#include <QMetaType>
#include <QString>

#include <optional>

namespace pdf
{

/// What one row of the page list shows (frame convert-ocr, left panel item 4; frames 10, 50 - 58, 117).
/// Plain data, built by PDFAppOcrPageTexts::createRow from the facts of the page; the delegate draws it,
/// the model answers its roles (the tooltip, the accessible text, the check state) from it. The
/// thumbnail is a role of its own (PDFComponentRoles::PixmapRole), read only for a painted row.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageRow
{
    PDFInteger pageIndex = -1;
    QString title;                  ///< "Page 3" or "Page 3 · iii" (a label only when it differs from the number)
    QString detail;                 ///< The detail line (11), empty = none
    bool hasState = false;          ///< The state pill is shown (after the first result, or while a run works)
    QString stateText;              ///< "Done", "Skipped", "Recognizing", ...
    QString stateIconName;
    PDFAccentHue stateHue = PDFAccentHue::Neutral;
    bool isError = false;           ///< The detail is the text of an error (text/danger)
    bool isChecked = false;
    bool isCheckable = true;        ///< False for a page in work and while the apply runs (its check box is disabled)
    bool isCurrent = false;         ///< The page the canvas shows: the title in the accent color
    QString toolTip;               ///< Rich text (frame 10)
    QString accessibleText;         ///< The page, its state and whether it is checked

    /// Stage O4: the tags of the page at the end of the detail line (frames 11, 31: "German + English · 90°",
    /// "Perspective corrected"); empty = none
    QStringList tags;
};

/// What the texts of a row are made of: the facts of the page (PDFOCRPagePass::getPageFacts), its
/// result in the session (the report of the recognition, for the tooltip), its forecast in the plan of a
/// run and the state of the list. Plain data, no pointer survives the call of createRow.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageRowInput
{
    PDFOCRPageFacts facts;
    const PDFOCRPageResult* result = nullptr;       ///< The result of the page in the session, nullptr = none
    std::optional<PDFOCRRunPagePlan> forecast;      ///< The page in the plan of all pages (skip reason, reduced resolution)
    PDFOCRActivity activity = PDFOCRActivity::None;
    bool hasResults = false;                        ///< The state has a result (the pills are shown from then on)
    bool isInWork = false;                          ///< PDFOCRDocumentState::isPageInWork
    bool isChecked = false;
    bool isCurrent = false;
    int recognitionPercent = -1;                    ///< A page in work of a run: its percent at the last poll (frame 50 "Recognition 12 %"), -1 = unknown

    // Stage O4 (the page list fills them for a shown row only)
    QString exceptionTag;                           ///< The tag of the own settings of the page (PDFAppOcrPageSettingsTexts::getTagText); empty = none
    bool isPerspectiveCorrected = false;            ///< The page has the corners of a perspective (PDFOCRRegionEdits::getPerspective)
    int recognizedRegions = 0;                      ///< The regions to recognize of the page (frames 23, 45, 62)
    int excludedRegions = 0;                        ///< Its excluded regions
    bool hasRegionConflict = false;                 ///< The plan names the page with overlapping regions (frame 45)
};

/// THE TEXTS OF A PAGE ROW (frames 0, 10, 50 - 58, 117; navrh.md 1.3 item 4): the title, the detail line,
/// the state pill with its icon and tone, the tooltip and the accessible text. One function of the
/// facts (createRow), so the delegate, the tooltip and a screen reader say the same.
///
/// The names of the states and the classes are texts of the GUI (inventory PG06); the core gives enums.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPageTexts)

public:
    PDFAppOcrPageTexts() = delete;

    /// The smallest skew a row names ("Skewed 1.8°"; the advice of the old dialog from 0.5°, inventory 5.2)
    static constexpr double MINIMUM_SKEW_DEGREES = 0.5;

    /// The longest text of an error or a label a row takes (a hostile document): longer texts are cut
    static constexpr int MAXIMUM_TEXT_LENGTH = 512;

    static PDFAppOcrPageRow createRow(const PDFAppOcrPageRowInput& input);

    /// "Page 3" / "Page 3 · iii"
    static QString getTitle(PDFInteger pageIndex, const QString& label);

    /// The text of the content class before a recognition ("Empty page", "Visible text", ...); empty for
    /// a scan, whose row needs no detail (frame 0: pages 1 - 3)
    static QString getClassText(const PDFOCRPageFacts& facts);

    /// The text of a page the plan skips ("Skipped · visible text")
    static QString getSkipText(PDFOCRRunPagePlan::SkipReason reason, const PDFOCRRunPagePlan& plan);

    /// "196 words · 11 to review · 1 corrected"
    static QString getWordsText(const PDFOCRPageFacts& facts);

    /// "Skewed 1.8°", empty below MINIMUM_SKEW_DEGREES
    static QString getSkewText(const PDFOCRPageFacts& facts);

    /// The text of the state pill: "Waiting", "Recognizing", "Done", "No text", "Skipped", "Error",
    /// "Not recognized", "Outdated"
    static QString getStateText(PDFOCRPageState state);

    /// Stage O4, frames 23 / 45 / 62: "2 regions · 1 excluded · rest of the page left out" (the rest of the page is
    /// left out when a region to recognize is there); empty without a region
    static QString getRegionsText(int recognizedRegions, int excludedRegions);

    /// Frame 45: the pill "Overlapping regions"
    static QString getOverlappingRegionsText();

    /// Frame 19: "Region over the text · export only"; frame 108: "review/export only"
    static QString getRegionOverTextText();
    static QString getReviewOnlyText();

    /// Frame 19: the note of a page whose region covers its existing text ("Page 4: its region covers the existing
    /// text, so it is recognized for export only.")
    static QString getRegionOverTextNote(PDFInteger pageIndex);
};

/// A row of the page list (frame convert-ocr, sidebar-left item 4): the check box, the thumbnail
/// 32 x 44, the title (Semi Bold 13, the accent color on the current page), after the first result the
/// state pill, the detail line (11) and, under the pointer, the "…" button at the trailing end (frame 11).
/// All rows have one height (the view has uniform item sizes: a list of 2 000 pages asks the size once).
///
/// Roles: PDFAppOcrPageListModel::RowRole (PDFAppOcrPageRow). The check box and the "…" button are
/// actions of the delegate (PDFRowDelegate): a click on them neither selects the row nor makes it
/// current; the check box writes Qt::CheckStateRole into the model, the "…" button emits
/// actionTriggered (the part opens the row menu at it). The context menu of the delegate is off: the
/// row menu is the workspace's (PDFAppOcrMenuPoint::PageRow).
///
/// Right-to-left: every rectangle is placed by PDFComponentPainter::State::visualRect.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageDelegate : public PDFRowDelegate
{
    Q_OBJECT

private:
    using BaseClass = PDFRowDelegate;

public:
    enum ActionId
    {
        CheckAction = 0,
        MoreAction = 1
    };

    /// Height of a row and the size of the thumbnail (frame convert-ocr; figma_stav Opravy 2 decision 5)
    static constexpr int ROW_HEIGHT = 58;
    static constexpr int THUMBNAIL_WIDTH = 32;
    static constexpr int THUMBNAIL_HEIGHT = 44;

    explicit PDFAppOcrPageDelegate(QObject* parent);
    virtual ~PDFAppOcrPageDelegate() override;

    /// The row of the index (an invalid one for another index)
    static PDFAppOcrPageRow getRow(const QModelIndex& index);

    /// The rectangles of the parts of a row in the rectangle of the row (placed by the direction)
    static QRectF getCheckBoxRect(const QRectF& rowRect, Qt::LayoutDirection direction);
    static QRectF getThumbnailRect(const QRectF& rowRect, Qt::LayoutDirection direction);
    static QRectF getMoreButtonRect(const QRectF& rowRect, Qt::LayoutDirection direction);

    virtual QList<PDFRowDelegate::Action> getActions(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    /// The generic check box of Qt (a click into the indicator rectangle of the style, Space) is off: the
    /// check box is the action of the row, Space belongs to the view
    virtual bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index) override;

protected:
    virtual void paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, const PDFComponentPainter::State& state) const override;
    virtual QSize getItemSize(const QStyleOptionViewItem& option, const QModelIndex& index, int width) const override;
    virtual void performAction(QAbstractItemView* view, const QModelIndex& index, int action) override;
    virtual bool hasActions() const override { return true; }
};

/// The view of the page list: a PDFListView, whose keyboard does what the mouse does - Space toggles the
/// check of the selected rows (the new state is the opposite of the current row's, for all selected
/// rows that can be checked, one change of the state), the context menu key (Shift+F10) opens the row
/// menu of the current row at the row (the view has Qt::CustomContextMenu: a keyboard request gives the
/// point of the current row, a mouse request its own point).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageListView : public PDFListView
{
    Q_OBJECT

private:
    using BaseClass = PDFListView;

public:
    explicit PDFAppOcrPageListView(QWidget* parent);
    virtual ~PDFAppOcrPageListView() override;

Q_SIGNALS:
    /// Space on the view: the check of the selected rows is to be toggled (the part writes it)
    void checkToggleRequested();

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual bool event(QEvent* event) override;
};

}   // namespace pdf

Q_DECLARE_METATYPE(pdf::PDFAppOcrPageRow)

#endif // PDFAPPOCRPAGEDELEGATE_H
