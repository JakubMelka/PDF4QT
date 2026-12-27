---
title: Window and tabs
category: getting-started
order: 20
summary: Tabs in the title bar, New tab, the menu and the list of the tabs, closing, reopening and reordering tabs, quitting and more windows.
keywords: tab, window, title bar, new tab, close, close document, close others, close all, reopen closed tab, tab menu, right button, middle button, list of tabs, open tabs, go to tab, reorder, instance, second window, two windows, documents side by side, new window, maximize, quit, exit, save all, drop files
related: /help/keyboard-shortcuts, /help/open-documents
---
The window of PDF4QT has no title bar of the system. Its top bar holds the tabs, the button of a new tab and the buttons of the window, as in a web browser.

## Tabs

- **Home** is the first tab. It has the sidebar with the pages of the application and it cannot be closed.
- Every document has its own tab with the name of the file. A lock shows a document that is locked against changes, a dot shows unsaved changes, and a document protected by a password has the icon of a password.
- The button **+** (or **Ctrl+T**) opens a tab **New tab** with the page Open. When you open a file in it, it becomes the tab of the document.
- Click a tab to switch to it. **Ctrl+Tab** and **Ctrl+Shift+Tab** switch to the next and to the previous tab.
- Hold the pointer over the tab of a document to read the full path of its file.
- Drag a tab to change the order of the tabs.
- The button **×** of the tab, a click with the middle mouse button on the tab, or **Ctrl+W** closes it. **Close document** in the **File** panel does the same.
- **Ctrl+Shift+T** opens the last closed tab again, see [Reopen a closed tab](#reopen-a-closed-tab).
- Some tools, for example Merge, open in a tab of their own, see [Find and use the tools](/help/tools#tools-with-their-own-tab).
- A window has at most 200 tabs. When there are more, a file is not opened and the message says *There are too many tabs*: close some of them.

### Many open tabs

The button **Open tabs** (the small arrow to the left of **Minimize**, on macOS at the right end of the top bar) lists all open tabs in their order. Choose one to switch to it, or type the beginning of its name and press **Enter**. The list marks the current tab and the unsaved changes; when two files have the same name, it shows their folders too.

### The menu of the tabs

Click a tab with the right mouse button (or press **Shift+F10** when the tabs have the keyboard focus). The menu works with the tab you have clicked and does not switch to it:

- **Close** closes this tab, **Close Others** all the other ones, **Close Tabs to the Right** the ones after it.
- **Close All Saved** closes the tabs without unsaved changes. It asks nothing: a tab with unsaved work or with a running operation stays open.
- **Reopen Closed Tab** and **Go to Tab** with the list of all tabs.
- **Show in Folder** and **Copy Path** work with the file of the document.
- **Save as Workspace…** saves the open documents as a [workspace](/help/workspaces).

A click with the right mouse button on the free area of the top bar offers **New Tab**, **Close All** and the commands for all tabs. **Home** always stays open.

### Reopen a closed tab

**Ctrl+Shift+T** opens the tab you have closed last again: a document at the page you have left, this manual at its topic, each at its former place. Press it again for the tab closed before it. PDF4QT remembers the last 20 closed tabs of the window until the window closes; it does not remember tools and documents that have not been saved to a file.

### The Help tab

**F1** opens this user manual in a tab of its own, at the topic of the page or the tool you are looking at. **User Manual** on the page Home opens it too. A window has at most one Help tab: the next topic opens in the same tab, and **Alt+Left** and **Alt+Right** move between the topics you have read there. Links from the manual to other pages open them in the Home tab.

## Drop files on the window

Drop PDF files from the file manager anywhere on the window: each of them opens in its own tab (at most 100 files at once). An assembly file of [Manage Pages](/help/tool-pages-manage) (`.pdfasm`) opens in Manage Pages, or switches to its tab when it is open already. A project of [Recognize Text](/help/tool-convert-ocr) (`.ocrproj`) opens its PDF with the tool. Only PDF files, assemblies and projects on this computer are opened; folders, other files and files of other computers are left out and a message lists them.

## Closing a tab and quitting

- A document with unsaved changes asks **Save the changes to …?** when you close its tab: **Save** saves the file and closes the tab, **Don’t Save** closes it without the changes, **Cancel** keeps it open.
- A tab in which a save, printing or another long operation runs asks whether to stop it: **Stop and Close** stops the operation and closes the tab, **Keep Running** keeps it. The document and the file stay unchanged.
- A tab with unfinished work in a tool asks about this work first, see [Leave a tool](/help/tools#leave-a-tool).
- When you close more tabs at once, one question **Save the changes before closing?** lists all their documents with unsaved changes: **Save All** saves them and closes the tabs, **Close Without Saving** closes them and the changes are lost, **Cancel** closes nothing. A canceled or failed save closes nothing either.
- To quit, close the window or press **Ctrl+Q**. A document that is being printed, or in which a tool runs, asks first whether to stop it: **Stop and Quit** stops it, **Keep Running** returns to the window. The documents with unsaved changes are listed in **Save the changes before quitting?**: **Save All** saves them one by one and quits (a canceled or failed save keeps the window open), **Quit Without Saving** quits at once and the changes are lost, **Cancel** returns to the window.
- The documents open in the window are remembered with their pages, also when PDF4QT ends unexpectedly: **Restore last session** on the page [Open](/open) opens them again, see [Workspaces and sessions](/help/workspaces).

> [!NOTE] Links from New tab
> A tab New tab shows only the page Open. Any other link in it (for example *View all*) switches to the Home tab and opens the page there.

## The buttons of the window

On Windows and Linux the buttons **Minimize**, **Maximize** and **Close** are at the right end of the top bar; on macOS the buttons of the system are at the left. Double-click the free area of the top bar to maximize the window or to restore it, and drag it to move the window. A click with the right mouse button opens the [menu of the tabs](#the-menu-of-the-tabs); on Windows, **Alt+Space** opens the menu of the window. On Windows, hold the pointer over **Maximize** to see the snap layouts of the system.

## More windows

Each window of PDF4QT is a separate instance of the application:

- To get a second window, for example to see two documents side by side, start PDF4QT once more from its icon or from the start menu.
- Opening files from the file manager or from the command line passes them to the window that is already running; they open there as new tabs and the window comes to the front.
- The option `--new-window` of the command line starts a separate window that does not receive the files of other starts.
- The option `--config` of the command line starts a window with [another folder of the data](/help/data-storage#another-folder-for-the-data). It shares nothing with the windows of other folders.

All windows of the same data folder share the settings and the history, see [Where PDF4QT keeps your data](/help/data-storage).
