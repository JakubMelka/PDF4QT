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

#ifndef PDFAPPSHORTCUTSDIALOG_H
#define PDFAPPSHORTCUTSDIALOG_H

#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappshortcutlist.h"
#include "pdffluentwidgets.h"

#include <QList>
#include <QPointer>
#include <QPushButton>
#include <QRect>
#include <QString>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppParagraph;
class PDFAppScrollArea;
class PDFAppShortcutListView;
class PDFAppTab;
class PDFIconBadge;
class PDFTextLink;

/// A row of the dialog Keyboard shortcuts (frames shortcuts-dialog-*): the action at the leading side, why it cannot run
/// now next to it, the key caps at the trailing side, a dot before the caps of a shortcut the user has changed. The key
/// caps keep the order of the keys in a right-to-left interface too. The row takes the focus by the arrows of its list;
/// assistive technologies read it as an item of a list (PDFAppShortcutItem::getAccessibleName). Its tooltip is the
/// default of a changed shortcut and what did not fit into the row.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutRow : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// The row of the design, and the space for the focus ring at both sides of it
    static constexpr int HEIGHT = 26;
    static constexpr int INSET = 4;

    explicit PDFAppShortcutRow(PDFAppShortcutListView* list);
    virtual ~PDFAppShortcutRow() override;

    const PDFAppShortcutItem& getItem() const { return m_item; }

    /// \param item The action
    /// \param groupText Title and note of its group (the accessible description)
    /// \param matcher The search: the caps it has found are highlighted
    void setItem(const PDFAppShortcutItem& item, const QString& groupText, const PDFAppShortcutMatcher& matcher);

    /// The texts of the row as they are painted (elided to the width)
    QString getShownTitle() const { return m_shownTitle; }
    QString getShownReason() const { return m_shownReason; }

    /// The rectangles of the key caps in the row, from the left
    QList<QRect> getCapRects() const;

    /// The cap is highlighted by the search (in the order of getCapRects)
    bool isCapHighlighted(int index) const;

    /// The rectangle of the dot of a changed shortcut, empty = none
    QRect getDotRect() const { return m_dotRect; }

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void changeEvent(QEvent* event) override;
    virtual void focusInEvent(QFocusEvent* event) override;
    virtual void focusOutEvent(QFocusEvent* event) override;

private:
    struct Part
    {
        QRect rect;
        QString text;
        bool isCap = false;         ///< A key cap, otherwise "or" or the comma between two combinations
        bool isHighlighted = false;
    };

    void updateLayout();

    PDFAppShortcutItem m_item;
    PDFAppShortcutMatcher m_matcher;
    std::vector<Part> m_parts;
    QRect m_titleRect;
    QRect m_reasonRect;
    QRect m_dotRect;
    QString m_shownTitle;
    QString m_shownReason;
};

/// The list of the dialog: the card of the open tool with its fixed keys, below it the shortcuts of the commands, in
/// one or two columns - every group goes to the shorter column, a tie to the left one. The rows are widgets of a pool,
/// which are filled again, never deleted, when the search or a state changes them. One stop of Tab: the arrows, Home, End,
/// PgUp and PgDn move the focus between the rows in the order of the columns.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutListView : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Two columns from this width of the list
    static constexpr int TWO_COLUMNS_WIDTH = 632;

    explicit PDFAppShortcutListView(QWidget* parent = nullptr);
    virtual ~PDFAppShortcutListView() override;

    /// The widget before the list for Tab (set before the first list)
    void setTabPredecessor(QWidget* widget) { m_tabPredecessor = widget; }

    /// Shows the rows of the list, which the search finds, in the width (without the insets of the rows)
    void setList(const PDFAppShortcutList& list, const PDFAppShortcutMatcher& matcher, int listWidth);

    /// The shown rows in the order of the keyboard
    QList<PDFAppShortcutRow*> getRows() const;

    /// The row of the action (its title), nullptr = it is not shown
    PDFAppShortcutRow* findRow(const QString& title) const;

    /// The columns of the current width
    int getColumnCount() const { return m_columnCount; }

    /// The card of the tool, empty = no key of a tool is shown
    QRect getToolCardRect() const;

    /// Moves the focus into the list: its current row. \returns false without a row
    bool focusCurrentRow(Qt::FocusReason reason);

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void changeEvent(QEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;

private:
    /// A painted part between the rows
    struct Decoration
    {
        enum class Kind
        {
            ToolCard,       ///< The border of the card
            ToolHead,       ///< The badge, the title and the note of the tool
            GeneralHead,    ///< "General shortcuts" of a tool
            GroupHead       ///< The title, the note and the line of a group
        };

        Kind kind = Kind::GroupHead;
        QRect rect;
        QString title;
        QString note;
    };

    /// Lays the groups out below \p top. \returns the bottom of the longer column
    int layoutGroups(const std::vector<PDFAppShortcutGroup>& groups, const PDFAppShortcutMatcher& matcher, const std::vector<QRect>& columns, int top);

    void placeRows();
    void setCurrentRow(int index);
    void moveCurrentRow(int index);
    int getFocusedIndex() const;

    /// The rectangle of the left-to-right layout in the direction of the widget
    QRect getVisualRect(const QRect& rect) const;

    PDFAppShortcutList m_list;
    int m_listWidth = 0;
    int m_columnCount = 1;
    int m_currentRow = 0;
    QPointer<QWidget> m_tabPredecessor;
    std::vector<Decoration> m_decorations;
    std::vector<QPointer<PDFAppShortcutRow>> m_rows;    ///< The pool; the first m_rowRects.size() are shown
    std::vector<QRect> m_rowRects;
};

/// The dialog Keyboard shortcuts (frames shortcuts-dialog-document, -search, -search-unavailable, -search-empty, -tool,
/// -tool-many): the shortcuts, which work in the current content of a tab - its document, or its open tool with the fixed
/// keys of the tool first - with the keys of the user and with what can run at this moment (PDFAppShortcutList).
///
/// Opened by the keyboard button of the toolbars and by the command help.shortcuts (Ctrl+/); modal to its window only,
/// shown without a nested event loop, one per window. It goes with its tab (PDFDeferredDeletion::setOwner). A change of
/// the shortcuts in Settings (also of another window or process) and of the state of the tab is shown at once.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppShortcutsDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    /// The card of the design, and the free space around it in a smaller window
    static constexpr int WIDTH = 880;
    static constexpr int HEIGHT = 820;
    static constexpr int MARGIN_HORIZONTAL = 24;
    static constexpr int MARGIN_VERTICAL = 48;

    /// The space kept for the scroll bar at the trailing side of the list
    static constexpr int SCROLL_BAR_SPACE = 22;

    /// Longest text of the search
    static constexpr int MAXIMUM_SEARCH_LENGTH = 256;

    explicit PDFAppShortcutsDialog(PDFAppTab* tab, QWidget* parent);
    virtual ~PDFAppShortcutsDialog() override;

    /// Opens the dialog about the content of the tab over its window, or raises the one, which the window has already.
    /// \returns the dialog, nullptr without a live tab
    static PDFAppShortcutsDialog* open(PDFAppTab* tab);

    PDFAppTab* getTab() const { return m_tab.data(); }

    /// The whole list (without the search)
    const PDFAppShortcutList& getList() const { return m_list; }

    PDFLineEdit* getSearchField() const { return m_searchField.data(); }
    PDFAppShortcutListView* getListView() const { return m_listView.data(); }
    PDFAppScrollArea* getScrollArea() const { return m_scrollArea.data(); }
    QWidget* getEmptyState() const { return m_emptyState.data(); }
    QWidget* getLegend() const { return m_legend.data(); }
    PDFTextLink* getChangeLink() const { return m_changeLink.data(); }
    QPushButton* getCloseButton() const { return m_closeButton.data(); }

    /// "59 shortcuts", "2 of 59 shortcuts"
    QString getCountText() const;

    /// The size of the card in the window
    static QSize getCardSize(const QWidget* window);

protected:
    virtual void showEvent(QShowEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void changeEvent(QEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QWidget* createSearchRow();
    QWidget* createEmptyState();
    void retranslate();

    /// Reads the list again and shows it, when it has changed
    void refresh();

    /// refresh from the event loop: more signals of one change read the list once
    void queueRefresh();

    /// Shows the list by the search
    void updateView();

    /// The height of the list, by which the card has the size of the design
    void updateListHeight();

    void onSearchTextChanged();
    void onDatabaseChanged(const QString& topic);
    void onChangeShortcutsClicked();

    QPointer<PDFAppTab> m_tab;
    PDFAppShortcutList m_list;
    QSize m_cardSize;
    QPointer<PDFLineEdit> m_searchField;
    QPointer<PDFLabel> m_countLabel;
    QPointer<QWidget> m_listPlace;                  ///< The place of the list in the card; the scroll area lies over it
    QPointer<PDFAppScrollArea> m_scrollArea;        ///< A child of the dialog, wider by the inset of the rows
    QPointer<PDFAppShortcutListView> m_listView;
    QPointer<QWidget> m_emptyState;
    QPointer<PDFLabel> m_emptyTitle;
    QPointer<PDFAppParagraph> m_emptyText;
    QPointer<QWidget> m_legend;
    QPointer<PDFLabel> m_legendText;
    QPointer<PDFTextLink> m_changeLink;
    QPointer<QPushButton> m_closeButton;
    bool m_isRefreshQueued = false;
};

}   // namespace pdf

#endif // PDFAPPSHORTCUTSDIALOG_H
