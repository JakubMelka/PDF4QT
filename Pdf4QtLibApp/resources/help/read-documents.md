---
title: Read a document
category: open-and-view
order: 40
summary: The document tab, turning pages and zooming, presenting in the full screen, copying text, tables and pictures, the toolbar, the sidebar and the status bar.
keywords: document, read, view, zoom, hand, pan, scroll, page, page label, go to page, turn pages, sidebar, thumbnails, outline, bookmarks, status bar, full screen, presentation, slides, projector, magnifier, layout, two pages, book, color mode, inverted, side by side, select text, copy text, copy table, table to excel, spreadsheet, copy image, take a screenshot, properties, lock, save, print, mouse wheel
related: /help/annotations, /help/bookmarks, /help/keyboard-shortcuts, /help/settings-viewing, /help/color-modes
---
A document opens in its own tab with a toolbar at the top, a sidebar at the left, the pages in the middle and a status bar at the bottom.

## Turn pages and zoom

| To | Do this |
| --- | --- |
| Scroll | Turn the mouse wheel. **Shift** and the wheel scrolls to the sides |
| Move the page with the mouse | Drag it with the left button (in the mode **Hand**, which is on in a new tab) |
| Scroll automatically | Click the middle button and move the pointer away from that place; the farther, the faster. Any click or **Esc** ends it |
| Go to the next or previous page | The arrows **‹** **›** in the toolbar, or **Page Down** and **Page Up** |
| Go to the first or last page | **Home** and **End** |
| Go to a certain page | Type its number into the page field of the toolbar and press **Enter**. **Ctrl+G** opens the panel **Go to** for the same |
| Zoom | Hold **Ctrl** and turn the wheel – the place under the pointer stays. Or click **−** and **+** in the toolbar, press **Ctrl++** and **Ctrl+-**, or type a zoom in percent and press **Enter** |
| See the whole page | **P** fits the page into the window, **W** fits its width, **H** its height; with two pages side by side the whole pair |
| See the actual size | **Ctrl+0** (100 %) |

The keys without **Ctrl** work when the pages have the keyboard focus: click the page first. The zoom goes from 8 % to 6400 %.

In a document with its own page labels, for example *iii* for a page of the preface, the page field shows the label and accepts a label or a number.

## Copy text

1. Click the button with the hand at the right of the toolbar (**Select**) and choose **Select text**.
2. Drag over the text. A selection stays within one page; **Ctrl+A** selects the text of the whole document.
3. Press **Ctrl+C**, or click **Copy** in the small bar above the selection. The bar can also highlight the text, see [Annotate a document](/help/annotations).
4. **Esc** clears the selection. To drag the pages again, choose **Hand** in the same menu, or press **Ctrl+H**.

When the text cannot be selected, the page is probably a scan – a picture without text. [Recognize Text](/help/tool-convert-ocr) adds the text to it. To get the text of the whole document into a file, use [Extract Text](/help/tool-convert-extract-text).

## Copy a table, a part of a page or a picture

The same menu **Select** has three more tools. They copy to the clipboard, so you can paste the result into another program.

**Select table** copies a table as rows and columns:

1. Choose **Select table**. Click one corner of the table, then the opposite corner. PDF4QT finds the rows and the columns and draws lines between them.
2. Correct the lines when they are not right: a left click adds a line between two columns, a right click a line between two rows. The same click on a line removes it.
3. Press **Enter** or **Ctrl+C**. The text of the table is copied, the cells separated by semicolons and each row on its own line. In a spreadsheet choose the semicolon as the separator when you paste it.

**Screenshot** copies a rectangle of the page as a picture: click one corner, then the opposite corner. The picture has the size you see on the screen, so zoom in first for a finer picture.

**Extract image** copies a picture of the page: move the pointer over the picture until it is highlighted, then click it. To save all pictures of a document as files, use [Extract Images](/help/tool-convert-extract-images).

**Screenshot** and **Extract image** stay on, so you can copy more; **Esc** ends them and returns to **Hand** or **Select text**. A right click discards the first corner. The status bar says what was copied.

When the author does not allow copying, **Select table**, **Screenshot** and **Extract image** ask for the owner password.

## The toolbar

| Part | What it does |
| --- | --- |
| Buttons at the left | Show or hide the sidebar (F4), save the document (Ctrl+S), undo (Ctrl+Z) and redo (Ctrl+Y) a change |
| File | Save, Save as, Print and E-mail; **Properties…**, **Automatic refresh**, **Lock document**, **Settings…** and **Close document**, see [Save, print and send](/help/save-and-print) |
| View, Go to | Panels with the display of the pages and with the navigation in the document |
| Annotate, Insert | Annotations, notes, shapes, stamps, links and outline items, see [Annotate a document](/help/annotations) |
| Tools | The tools you use with the document, see [Find and use the tools](/help/tools) |
| Page | The current page and the arrows to the previous and the next page |
| Zoom | The zoom of the pages with the buttons **−** and **+** |
| Keyboard | The list of the shortcuts that work now (Ctrl+/), see [Keyboard shortcuts](/help/keyboard-shortcuts#the-shortcuts-that-work-now) |
| Select (the hand) | What the mouse does on the pages: **Hand** (Ctrl+H, on macOS Control+H), **Select text**, **Select table**, **Screenshot** or **Extract image** |
| Search in document… | Searching the text of the document (Ctrl+F), see [Search in a document](/help/search#search-in-a-document) |

Hold the pointer over a button to read its name and its shortcut. Links and form fields work by a click in the modes **Hand** and **Select text**, and annotations are selected and moved there.

While a panel of the toolbar is open, moving the pointer over another menu button opens its panel at once, as in a menu bar; **Left** and **Right** switch to the neighboring panel. A click on the button of the open panel, or **Esc**, closes it.

In a narrow window the menu buttons show only their icons, and the zoom with the button of the keyboard, **Annotate** and **Insert** and the page arrows are hidden one after another. Their keyboard shortcuts keep working; make the window wider to see the buttons again.

## The View panel

**View** sets how the pages are shown:

- **Page layout** – **Single page** shows one page at a time, **Continuous** one long column (this is how a new document opens, unless its author chose another layout), **Two pages** two pages side by side, **Two columns** a long column of such pairs (Ctrl+1 … Ctrl+4). **First page on the right side** (Ctrl+5) shows the pairs as in a book, with the cover alone.
- **Page colors** – **Normal**, **Inverted**, **Grayscale**, **High contrast**, **Bitonal** (black and white) or **Custom colors**. The colors apply to every document; see [Color modes](/help/color-modes).
- **Zoom and rotation** – **Fit page** (P), **Fit width** (W) or **Fit height** (H), and **Rotate left** or **Rotate right**. They turn only the view, for example to read a page that lies on its side; to turn the pages in the file, use [Rotate Pages](/help/tool-pages-rotate).
- **Magnifier** – a magnifying glass under the pointer. Click **Magnifier** again or press **Esc** to put it away. Its size and zoom are in [Settings › Viewing](/settings/viewing#magnifier-size).
- **Full screen** (F11) – presents the document one page at a time on a black screen, see [Present a document](#present-a-document). Press **Esc** or **F11** to leave it.
- **Show annotations** – shows or hides the comments, highlights and form fields in every document. It is the same setting as **Display annotations** in [Settings › Viewing](/settings/viewing#display-annotations).
- **Rendering settings** at the bottom of the panel opens [Settings › Viewing](/settings/viewing).

## Present a document

**Full screen** (F11) covers the whole screen without the tabs, the toolbar, the sidebar and the status bar. Each page is shown alone, fitted to the screen, on black.

| To | Do this |
| --- | --- |
| Go to the next page | **Right**, **Down**, **Enter**, **Space** or **Page Down**, or turn the mouse wheel |
| Go to the previous page | **Left**, **Up**, **Shift+Enter**, **Shift+Space**, **Backspace** or **Page Up**, or turn the mouse wheel back |
| Go to the first or last page | **Home** and **End** |
| End the presentation | **Esc** or **F11** |

A key you have given to another command runs that command, and a selected annotation or a tool you use on the page keeps its keys. You can change the zoom or the layout during the presentation, for example by **Ctrl** and the wheel; **P** fits the page again.

At the end the layout, the zoom and the colors around the pages come back, and the document stays on the page you have presented. PDF4QT does not remember the view of the presentation.

## Go to

**Go to** moves to the **First**, **Previous**, **Next** or **Last** page, by one line, and to your bookmarks. Type a page number or a page label into **Go to page** and click **Go** (Ctrl+G opens it). A page that the document does not have is refused with *The document has no page “…”*.

## The sidebar

The icons at the top of the sidebar switch its panels: the outline, the thumbnails of the pages, layers, attachments, **Speech** ([read aloud](/help/read-aloud)), the signatures, your bookmarks, the notes and the search results. An icon is shown only when the document has something for it, see [Bookmarks and the sidebar](/help/bookmarks). Drag the edge of the sidebar to change its width. A document opened for the first time shows the panel its author has chosen, for example the outline, otherwise **Thumbnails**; you can turn this off in [Settings › Viewing](/settings/viewing#open-a-document-the-way-its-author-chose). Whether a new document opens with the sidebar, and the size of its icons, are set in [Settings › General](/settings/general#show-sidebar-when-opening-documents).

## The status bar

The status bar shows the state of the document and hints of the active tool. When the document has [signatures](/help/signatures) or when some content could not be rendered ([rendering issues](/help/document-properties#rendering-issues)), the status bar says so and a click shows the details. A document with page labels shows the page number and its label, for example *Page 3 (iii) of 10*; a click on it opens **Go to**.

## Locked documents

When **Annotate**, **Insert** or **Undo** is gray, look for a lock in the tab: the document is locked and nothing in it can be changed. Click the lock and choose **Unlock**, or **Edit a Copy** to work on a copy. To lock a document that you only read, choose **Lock document** in the panel **File**. See [Locked documents](/help/open-documents#locked-documents).

## Your reading position

PDF4QT remembers the last page and the view (the layout, the zoom, the sidebar) of the documents in the list of Recent files. The next time you open the document, it continues there. A document opened for the first time opens the way its author chose, for example on another page than the first one, see [Viewing settings](/help/settings-viewing#documents). The list keeps the last 10 files by default; pin a file with its star, or raise the number in [Settings › General](/settings/general#recent-files), to keep its position longer. See [Recent files and pins](/help/recent-files).
