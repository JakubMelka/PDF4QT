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

#ifndef PDFAPPTAB_H
#define PDFAPPTAB_H

#include "pdfappglobal.h"
#include "pdfapphistory.h"
#include "pdfappleaveflow.h"
#include "pdfapppage.h"
#include "pdfapproutetable.h"
#include "pdfapptoolkeys.h"
#include "pdfappworkspace.h"

#include <QKeySequence>
#include <QPointer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFDocumentToolShell;

/// Content of a tab of the main window: its kind, its history and its current
/// page. The navigator creates the pages and gives them to the tab (setPage);
/// the tab owns the page and retires the previous one (PDFDeferredDeletion::retire,
/// step A) from the event loop: the page is usually the sender of the navigation,
/// and retire would cut the rest of its emission.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppTab : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppTab(PDFAppTabKind kind, PDFAppContext* context, QWidget* parent = nullptr);
    virtual ~PDFAppTab() override;

    PDFAppTabKind getKind() const { return m_kind; }

    /// Identifier of the tab in its window (never reused)
    quint64 getId() const { return m_id; }

    PDFAppHistory& getHistory() { return m_history; }
    const PDFAppHistory& getHistory() const { return m_history; }

    /// Current page (nullptr before the first navigation)
    PDFAppPage* getPage() const { return m_page; }

    /// Shows the page (the tab takes it over); the previous page leaves the layout
    /// and is hidden at once, it is retired from the event loop (step A)
    void setPage(PDFAppPage* page);

    /// \p page was replaced by setPage and waits for its retire from the event loop (it is hidden and out of the
    /// layout, the rest of the emission, which replaced it, may still run its slots)
    bool isPageReplaced(const PDFAppPage* page) const;

    /// Highlighted item of the navigation (only the Home tab has the navigation)
    virtual void setNavItem(PDFAppNavItem item);
    virtual PDFAppNavItem getNavItem() const;

    /// Title and icon of the tab in the tab bar
    virtual QString getTabTitle() const = 0;
    virtual QString getTabIconName() const = 0;

    /// The tab can be closed (the Home tab cannot)
    virtual bool isClosable() const;

    /// Field of the global search of the tab (nullptr, if the tab has none or the
    /// page hides the header)
    virtual PDFLineEdit* getSearchField() const;

    PDFAppContext* getContext() const { return m_context; }

    /// Asked before the tab is closed by the window (PDFAppMainWindow::requestCloseTab; A0: without a nested event
    /// loop). Done = the tab may close now; Refused = the tab stays open (a question answered by Cancel, a flow of the
    /// tab runs already); Pending = the tab asks (unsaved changes, a running operation, the work of a tool - the flow
    /// of the tab, getLeaveFlow): the tab closes itself by its window, when its flow ends Done, and stays otherwise.
    /// The tab may run code of the application: it may be deleted meanwhile (the caller guards it). Default: Done.
    virtual PDFAppLeaveResult requestTabClose();

    /// The leave flow of the tab (A0, RR3-H2: one per tab, its child, created at the first use): the close of the
    /// tab, a navigation in it, the lock of its document
    PDFAppLeaveFlow* getLeaveFlow();

    /// The leave flow of the tab, nullptr before its first use
    PDFAppLeaveFlow* findLeaveFlow() const { return m_leaveFlow.data(); }

    /// A flow of the tab runs (its close, a navigation, a lock: a question is open or a save of the close runs)
    bool isLeaving() const;

    /// Runs a command of the registry with the scope Document or Canvas, which the
    /// window dispatches to its current tab. \returns false, if the tab does not
    /// handle the command or it is disabled. The command may delete the tab.
    virtual bool executeCommand(const QString& commandId);

    /// State of a command of the tab for the actions of the window (default: false)
    virtual bool isCommandEnabled(const QString& commandId) const;
    virtual bool isCommandChecked(const QString& commandId) const;

    /// isCommandEnabled with the reason of a disabled command and with the commands, which never work in the content
    /// of the tab (the dialog Keyboard shortcuts). The two never disagree. Default: NeverHere for a disabled command.
    virtual PDFAppCommandAvailability getCommandAvailability(const QString& commandId) const;

    /// The fixed keys of an open tool, which work everywhere in the tab (PDFDocumentToolShell::getFixedShortcuts):
    /// the actions of the window give the same shortcuts up while the tab is the current one. Default: none.
    virtual QList<QKeySequence> getToolShortcuts() const;

    /// The shell of the tool shown in the tab (a tool of the document, the tool of an own tab), nullptr = none is
    /// open. Default: none.
    virtual PDFDocumentToolShell* getToolShell() const;

    /// The fixed keys, which the page of the tab takes now without an open tool (a selected annotation, an active
    /// pointer mode): the dialog Keyboard shortcuts lists them after the shortcuts of the page. Default: none.
    virtual std::vector<PDFAppToolKeyGroup> getCanvasKeyGroups() const;

Q_SIGNALS:
    /// A part of the tab, which is not a page (sidebar, search, banner, footer), asks for a route
    void navigationRequested(const pdf::PDFAppRoute& route, pdf::PDFAppNavigationMode mode);

    /// A part of the tab asks to open an external address
    void externalUrlRequested(const QUrl& url);

    /// The title of the page has changed
    void pageTitleChanged();

    /// The enabled / checked state of the commands of the tab may have changed
    /// (the window updates its actions)
    void commandStatesChanged();

protected:
    /// Widget, which holds the page, and its layout
    virtual QWidget* getPageArea() const = 0;
    virtual QVBoxLayout* getPageLayout() const = 0;

    /// The page has been changed (header texts)
    virtual void onPageChanged();

private:
    void onPageTitleChanged();

    /// The pages replaced by setPage are retired (queued: a page may be inside its own emission)
    void retireReplacedPages();

    static quint64 s_nextId;

    PDFAppTabKind m_kind;
    quint64 m_id = 0;
    QPointer<PDFAppContext> m_context;
    PDFAppHistory m_history;
    QPointer<PDFAppPage> m_page;
    QPointer<PDFAppLeaveFlow> m_leaveFlow;  ///< Owned (a child of the tab)

    /// Replaced pages (children of the tab, hidden), which wait for retireReplacedPages
    std::vector<QPointer<PDFAppPage>> m_replacedPages;
};

/// Tab Home (pdf4qt-home 28:4: the sidebar, the workspace with the header, the
/// banner of the storage, the page and the footer), tab New tab (pdf4qt-new-tab
/// 955:152339: the workspace with the header and the page only) and the Help tab
/// (the manual /help/{topic}, owner decision O13: the structure of New tab)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppWorkspaceTab : public PDFAppTab
{
    Q_OBJECT

private:
    using BaseClass = PDFAppTab;

public:
    /// Widest header and page of the Help tab (centered in a wider window)
    static constexpr int HELP_CONTENT_WIDTH = 1166;

    /// Padding of the workspace (workspace-pane: 32 at every side, 16 at the
    /// bottom of the Home tab, owner decision O11)
    static constexpr int PADDING = 32;

    /// \p kind is Home, NewTab or Help (anything else is NewTab)
    explicit PDFAppWorkspaceTab(PDFAppTabKind kind, PDFAppContext* context, QWidget* parent = nullptr);
    virtual ~PDFAppWorkspaceTab() override;

    virtual void setNavItem(PDFAppNavItem item) override;
    virtual PDFAppNavItem getNavItem() const override;
    virtual QString getTabTitle() const override;
    virtual QString getTabIconName() const override;
    virtual bool isClosable() const override;
    virtual PDFLineEdit* getSearchField() const override;

    /// Parts of the tab (nullptr, if the tab has no such part)
    PDFAppSidebar* getSidebar() const { return m_sidebar; }
    PDFAppWorkspaceHeader* getHeader() const { return m_header; }
    PDFAppStorageBanner* getBanner() const { return m_banner; }
    PDFAppFooter* getFooter() const { return m_footer; }
    PDFAppScrollArea* getPageScrollArea() const { return m_pageScrollArea; }

    /// Adds a widget above the header of the workspace with the paddings of the
    /// workspace (the waiting banner of an assistant 967:12873 - the header moves
    /// below it); the widget keeps its own visibility (a hidden one takes no space)
    void insertTopWidget(QWidget* widget);

    /// Part of the horizontal paddings of the workspace, which lies inside of the
    /// page scroll area: the width of the overlay scroll bar (it lies over the
    /// right padding, the page keeps the width of the frames), 0 without it
    int getPageInset() const { return m_pageInset; }

protected:
    virtual QWidget* getPageArea() const override;
    virtual QVBoxLayout* getPageLayout() const override;
    virtual void onPageChanged() override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void changeEvent(QEvent* event) override;

private:
    void updateHelpMargins();

    /// The paddings of the workspace around and inside of the page scroll area
    /// (the overlay scroll bar of the style lies in the right padding)
    void updatePageInsets();

    /// The storage banner at the top of the layout of the page (PDFAppPage::getBannerLayout)
    /// or above the page; its own visibility is kept
    void placeBanner();

    /// The page is going away: the banner is taken back above the page
    void onPageAboutToBeDestroyed();
    void moveBanner(QBoxLayout* layout);

    void onStorageStateChanged();
    void onSearchRequested(const QString& text);
    void onBreadcrumbActivated(const pdf::PDFAppRoute& route);
    void onTryAgainRequested();
    void onShowInFolderRequested();
    void onCheckForUpdatesRequested();

    QPointer<PDFAppSidebar> m_sidebar;
    QPointer<PDFAppWorkspaceHeader> m_header;
    QPointer<PDFAppStorageBanner> m_banner;
    QPointer<QBoxLayout> m_bannerLayout;
    QPointer<PDFAppFooter> m_footer;
    QPointer<QWidget> m_pageArea;
    QPointer<QVBoxLayout> m_pageLayout;
    QPointer<QVBoxLayout> m_workspaceLayout;
    QPointer<PDFAppScrollArea> m_pageScrollArea;
    QPointer<QBoxLayout> m_pageScrollRow;
    QPointer<PDFAppPage> m_scrolledPage;
    int m_pageInset = -1;
};

}   // namespace pdf

#endif // PDFAPPTAB_H
