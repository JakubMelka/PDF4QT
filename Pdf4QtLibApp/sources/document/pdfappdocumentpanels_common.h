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

#ifndef PDFAPPDOCUMENTPANELS_COMMON_H
#define PDFAPPDOCUMENTPANELS_COMMON_H

#include "pdfappglobal.h"
#include "pdfappfiledrop.h"

#include "pdfglobal.h"
#include "pdffluentwidgets.h"

#include <QPersistentModelIndex>
#include <QPointer>
#include <QString>

#include <functional>
#include <vector>

class QAbstractItemView;
class QListView;
class QToolButton;
class QWidget;

namespace pdf
{

class PDFAppDocumentTab;
class PDFAppMainWindow;
class PDFAppRoute;
class PDFAction;
class PDFCatalog;
class PDFDestination;
class PDFLineEdit;
class PDFMessageBox;

/// Native file dialogs of the navigation panels (attachments, export / import of
/// the bookmarks) for any type of file. Tests replace them by handlers.
///
/// A0 (no nested event loop): the dialogs are shown without an event loop of their own (PDFAppFileDialogRequest: the
/// dialog belongs to the window, the request to the receiver; the answer comes to the member slot of the receiver,
/// never inside the call; a test handler is never called inside the call either: the request calls it from the event
/// loop, as the user of the dialog would answer, and delivers its answer right after it).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPanelFileDialogs
{
public:
    PDFAppPanelFileDialogs() = delete;

    /// (parent, title, proposed file or folder, filter) -> chosen file, empty = canceled
    using FileHandler = PDFAppFileDialogRequest::PanelFileHandler;

    /// Save dialog (the file to the slot, empty = canceled): \p filePath is the proposed file
    template<typename Receiver>
    static PDFAppFileDialogRequest* requestSaveFileName(QWidget* parent, const QString& title, const QString& filePath, const QString& filter,
                                                        Receiver* receiver, void (Receiver::*slot)(const QString&))
    {
        PDFAppFileDialogRequest* request = begin(receiver, parent, PDFAppFileDialogRequest::Mode::SaveFile, title, filePath, filter);
        if (request)
        {
            request->connectTo(receiver, slot);
        }
        return request;
    }

    /// Open dialog of one file in the folder (the file to the slot, empty = canceled)
    template<typename Receiver>
    static PDFAppFileDialogRequest* requestOpenFileName(QWidget* parent, const QString& title, const QString& folder, const QString& filter,
                                                        Receiver* receiver, void (Receiver::*slot)(const QString&))
    {
        PDFAppFileDialogRequest* request = begin(receiver, parent, PDFAppFileDialogRequest::Mode::OpenFile, title, folder, filter);
        if (request)
        {
            request->connectTo(receiver, slot);
        }
        return request;
    }

    /// Handlers replacing the dialogs (tests); an empty handler restores them
    static void setSaveHandler(FileHandler handler);
    static void setOpenHandler(FileHandler handler);

private:
    /// Creates the request (SaveFile or OpenFile): the handler of the tests (called from the event loop), or the dialog
    static PDFAppFileDialogRequest* begin(QObject* requester, QWidget* parent, PDFAppFileDialogRequest::Mode mode, const QString& title, const QString& path, const QString& filter);

    static FileHandler& getSaveHandler();
    static FileHandler& getOpenHandler();
};

/// List of a navigation panel: PDFListView, whose paddings of the content are
/// set by the panel (the viewport margins are protected in Qt)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPanelListView : public PDFListView
{
    Q_OBJECT

private:
    using BaseClass = PDFListView;

public:
    explicit PDFAppPanelListView(QWidget* parent);
    virtual ~PDFAppPanelListView() override;

    /// Paddings of the content around the rows (the spacing of the view is set before). The scroll bar lies in the
    /// padding, when the padding with the spacing is at least as wide as the bar, else it has its own strip beside
    /// the rows: it never covers a row.
    void setContentPaddings(const QMargins& margins);
};

/// The signals of an item view from the event loop. Qt reads the view and its selection model after their own signals
/// (QAbstractItemView::clicked / activated, QItemSelectionModel::currentChanged / selectionChanged); a slot, which runs
/// code of the application (a page of the view, a navigation, a new tab, a dialog, a signal of the application), may
/// delete the owner of the view inside of them. The relay takes the signals of the view and emits its own ones from
/// the event loop in their order: each clicked / activated with its item (a persistent index - the signal is not
/// emitted, when its item went meanwhile), currentChanged / selectionChanged once for more of them and without
/// arguments (the slot reads the state of the view of then). Ownership: the relay is a child of the receiver; the view
/// is held by QPointer (no signal after it went).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppItemViewSignalRelay : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// \param view The view (its model and its selection model are set already)
    /// \param parent The receiver of the signals of the relay
    explicit PDFAppItemViewSignalRelay(QAbstractItemView* view, QObject* parent);
    virtual ~PDFAppItemViewSignalRelay() override;

Q_SIGNALS:
    void clicked(const QModelIndex& index);
    void activated(const QModelIndex& index);
    void currentChanged();
    void selectionChanged();

private:
    enum class Kind
    {
        Clicked,
        Activated,
        CurrentChanged,
        SelectionChanged
    };

    struct Pending
    {
        Kind kind = Kind::Clicked;
        QPersistentModelIndex index;
    };

    void onClicked(const QModelIndex& index);
    void onActivated(const QModelIndex& index);
    void onCurrentChanged();
    void onSelectionChanged();
    void add(Kind kind, const QModelIndex& index);
    void onQueued();

    QPointer<QAbstractItemView> m_view;
    std::vector<Pending> m_pending;
};

/// Common parts of the navigation panels (package C)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPanelWidgets
{
public:
    PDFAppPanelWidgets() = delete;

    /// Paddings of the content of the sidebar (sidebar-content 195:1489: 2 / 12 / 16)
    static constexpr int CONTENT_PADDING_TOP = 2;
    static constexpr int CONTENT_PADDING_SIDE = 12;
    static constexpr int CONTENT_PADDING_BOTTOM = 16;

    /// Gap of the rows of the lists of the sidebar (195:2470: 2)
    static constexpr int LIST_SPACING = 2;

    /// Height of the search fields of the panels (outline-search 195:1490: 36)
    static constexpr int SEARCH_FIELD_HEIGHT = 36;

    /// Width of the scroll bars of the style (PM_ScrollBarExtent). A scroll bar lies over the edge of a view (the
    /// property overlayScrollBars) only when the content keeps this width free there: it never covers content
    /// (owner 2026-12-24).
    static constexpr int SCROLL_BAR_EXTENT = 12;

    /// Prepares a list or tree of the sidebar: no frame, the scroll bar in its own
    /// strip beside the rows (as long as it is shown), scrolled per pixel, the
    /// background of the sidebar
    static void prepareView(QAbstractItemView* view);

    /// Prepares a list of the sidebar (prepareView) with the paddings of the
    /// content of the sidebar and the gap 2 of its rows (QListView::setSpacing
    /// puts the spacing on every side of each row, so two neighbors are 2 x the
    /// spacing apart: the spacing is half of the gap and the margins are smaller
    /// by it; a PDFTreeView keeps its own margins of 6)
    static void prepareList(PDFAppPanelListView* view);

    /// Search field of a panel (component Search field 49:143, pill, 36 px)
    static PDFLineEdit* createSearchField(QWidget* parent, const QString& placeholder, const QString& objectName);

    /// Icon button of the header of a panel (32 x 32, the look of a Sidebar tab
    /// without the selection: bookmark-add 195:3845, bookmark-more 195:3849)
    static QToolButton* createHeaderButton(QWidget* parent, const QString& iconName, const QString& toolTip, const QString& objectName);

    /// Document tab of the widget (nullptr outside of a document tab)
    static PDFAppDocumentTab* findDocumentTab(const QWidget* widget);

    /// Main window of the widget (nullptr outside of a main window)
    static PDFAppMainWindow* findMainWindow(const QWidget* widget);

    /// Navigates to the route in the tab of the widget (nothing outside of a window)
    static void navigate(const QWidget* widget, const PDFAppRoute& route);

    /// "Page 12" by the page label (or the number of the page)
    static QString getPageTitle(const PDFCatalog* catalog, PDFInteger pageIndex);

    /// Label of the page ("xii", "12"); the number of the page without a label
    static QString getPageLabel(const PDFCatalog* catalog, PDFInteger pageIndex);

    /// Page of the destination (a named destination is looked up once), -1 for a
    /// destination outside of the document or an invalid one
    static PDFInteger getDestinationPage(const PDFCatalog* catalog, const PDFDestination& destination);

    /// Page of the first GoTo action of the action and of its next actions, -1 if none
    static PDFInteger getActionPage(const PDFCatalog* catalog, const PDFAction* action);

    /// Prepares a message box of a panel: deleted on close, the scrim over the
    /// body of the window
    static void prepareMessageBox(PDFMessageBox* box, const QWidget* widget, const QString& objectName);
};

}   // namespace pdf

#endif // PDFAPPDOCUMENTPANELS_COMMON_H
