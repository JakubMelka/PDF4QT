---
title: Manage Pages
category: tools
order: 18
summary: Change the order of pages, or build new documents from the pages of more files.
keywords: manage pages, move a page, change the order of pages, arrange, reorder, rearrange, page order, duplicate a page, copy a page, group, regroup, assembly, pagemaster, clone, sort, reverse order, checkpoint, removed pages, pdfasm
related: /tools/pages.manage, /tools/pages.merge, /tools/pages.interleave, /help/tools
---
Manage Pages puts pages in the order you want. It works in two ways:

- **In the tab of an open document** it changes this document: you move, copy, turn, add and remove its pages.
- **In a tab of its own** it builds new documents from the pages of one or more files. The arrangement is called an *assembly*; you can save it and continue later. The files are not changed. This way replaces PageMaster.

To join whole files once, [Merge](/help/tool-pages-merge) is simpler.

### Change the order of pages in a document

1. Open the document, click **Tools** in its toolbar and choose **Manage Pages**. You can also right-click the pages in **Thumbnails** of the sidebar and choose **Move to…**.
2. The middle shows all pages. The text below a page says its new place and its page in the document, for example *3 · p. 7*. Click a page to select it; hold **Ctrl** or **Shift** to select more.
3. Drag the selected pages to their new place. When it is far away, right-click them, choose **Move to…** and type before which page they go.
4. Do other changes if you want: turn or remove pages by the buttons of the toolbar, copy them by **More › Clone** (the button with three dots), add pages of other files by **Add**.
5. Check **Result** on the right: how many pages are added, moved and removed. Click **Rearrange Pages** (or press **Ctrl+Enter**). The document has not changed until now.
6. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**; **Undo** takes the whole change back.

### Make a new document from pages of more files

1. Open [Tools](/tools) in the sidebar of the Home tab and click **Manage Pages**. Or press **Ctrl+K** and type *manage pages*.
2. Under **Choose documents**, click the open documents you want, or add files by **Add files…**. Then click **Open Manage Pages with … Documents**. The tool opens in the tab **New assembly** with all pages of these files. (When you chose one open document only, the link **Edit … in its tab** below the list opens the tool in the tab of this document instead.)
3. Arrange the pages: drag them, remove those you do not need, make groups. A colored dot and a letter say from which file a page comes, for example *B · 7*: file B, page 7 of the result. **Sources** on the left lists the files; click a file to select its pages.
4. Choose in **Output** of the toolbar what you want to get: **One PDF**, **One PDF per group or item** or **One PDF per page**, see [The outputs](#the-outputs).
5. Click **Create PDF** (or press **Ctrl+Enter**). With **One PDF**, choose **Open in a new tab** or **Save as a file**; more files are written into the folder at once.
6. The tab stays open, so you can make another output. Save the arrangement by **Ctrl+S**, if you want to continue another day, see [Save the assembly](#save-the-assembly). **Close** closes the tab.

### The toolbar

| Button | What it does |
| --- | --- |
| Diskette | **Open Assembly…**, **Save Assembly**, **Save Assembly As…** and **Recent Assemblies** (only in a tab of its own) |
| **Add** | **Files…** adds PDF files and pictures, **Pages of a PDF…** only some pages of a file, **Blank page** an empty page as large as the page before it, **Paste image** the picture you copied, **Open documents** the documents in other tabs. The new pages go after the selected pages, otherwise to the end |
| **Select** | **All**, **None**, **Invert**, **Page range…**, **Odd pages**, **Even pages**, **Portrait**, **Landscape** or **Search results**. Odd and even count the places in the result; **Page range…** counts them too, or the original pages of the file of the selected page |
| **Group** | Makes groups, see [Groups](#groups) (only in a tab of its own) |
| **Sort** | Orders the selected pages by **File name**, **Source**, **Page number** or **Type**, or **Reverse order**. When fewer than two are selected, it orders all |
| Round arrows, trash | Turn the selected pages to the left or to the right, remove them |
| **More** (three dots) | **Clone** puts a copy after the selected pages. **Cut**, **Copy** and **Paste** move and repeat pages. **Replace selection…** puts pages of another PDF in their place. **Reset rotation**, **Crop…** and **Properties…**. **Show document titles** shows the titles of the documents instead of the names of the files |
| **Output** | What is created, the bookmarks and the pictures (only in a tab of its own) |
| **Open as an Assembly** | Opens a new assembly with the pages of this document; the document is not changed (only in the tab of a document) |

The most important commands are also in the menu of a page (right click). Files dropped from the file manager on the pages go where you drop them; a line shows the place. Dropped anywhere else on the tool, they go to the end. **Undo** and **Redo** go through all your steps.

Above the pages:

- **Search pages** shows only the pages that match: type a name, a size as **Details** shows it (*210 × 297 mm*, or *A4*) or one of the words *grouped*, *portrait*, *landscape*, *image*, *blank*. **Select › Search results** selects all of them, **Esc** in the field clears the search.
- **Size** makes the thumbnails **Small**, **Medium** or **Large**.
- **Details** shows a table instead of the thumbnails. A click on the heading of a column sorts only this view, not the pages.

### Removed pages and checkpoints

- **Remove** moves pages to **Removed pages** on the left. Click the row to see them; **Restore** puts one back to its place, **Restore all** all of them. They are kept until you close the tool; a saved assembly does not contain them.
- **Save checkpoint** on the left keeps the order you have now under a name. **Restore** returns to it, and **Undo** takes that back. Use it before a larger change you are not sure about.

### Groups

A group holds pages together: you move, turn or remove it as one item, it can become a file of its own, and its name becomes a bookmark.

- Select the pages and choose **Group › Group** (Ctrl+G). **Ungroup** (Ctrl+Shift+G) makes single pages of it again.
- **Rename** on the right (F2) gives the group a name.

The other commands of the menu **Group** make new groups at once. The line above them says of which pages: **Regroup the selected items**, **Regroup the selected group** – when you have selected one group, the other pages do not change –, or **Regroup all pages**, when nothing or only one page is selected.

| Command | Groups |
| --- | --- |
| **Odd and even pages** | Two groups |
| **Page pairs** | Groups of two pages |
| **Every N pages…** | Groups of the number of pages you type; 17 pages by 6 make groups of 6, 6 and 5 pages |
| **At page numbers…** | A group starts at each number you type; `7, 13` makes the groups 1–6, 7–12 and 13–17. The numbers count within the selection |
| **By bookmarks…** | A group starts at each bookmark of the document (an item of its outline) you check, and has its name. The pages have to be of one PDF file |
| **Alternate two files** | One group that alternates the pages of two files: front and back sides of a scan |
| **Alternate, second file reversed** | The same, the second file from its last page |
| **Reverse order** | One group, the last page first |

### The outputs

| **Create** | Result |
| --- | --- |
| **One PDF** (default) | One new document |
| **One PDF per group or item** | A file for every group and for every page outside of a group |
| **One PDF per page** | A file for every page |

For more files, the panel **Output files** on the right sets the folder, the names and what happens with existing files. The default name `##_{group_name}` makes `01_Introduction.pdf`, `02_Appendix.pdf` and so on; see [Tools that write more files](/help/tools#tools-that-write-more-files).

| **Outline** | Bookmarks of the result |
| --- | --- |
| **Document parts** (default) | One for each group, with its name, and one for each run of pages of one file |
| **Join outlines** | The same, and the bookmarks of the files are nested under them |
| **No outline** | None |

**Images**: **Off** copies the pictures as they are, **Prefer quality** and **Minimum size** compress them to make the file smaller.

### Save the assembly

**Save Assembly** (Ctrl+S) saves the arrangement – the files, the order, the groups, the checkpoints and the output – to a file with the extension `.pdfasm`. It is not a PDF, nobody can read it as a document; use **Create PDF** for that. It remembers only where the PDF files are, so keep them. Pictures are stored in it. When you move the assembly together with its files in one folder, it still finds them.

To continue, choose **Open Assembly…** (Ctrl+Shift+O) in the menu of the diskette, choose it in **Recent Assemblies** of the page [Open](/open), double-click the file or drop it on the window. A PageMaster file (`.pagemaster`) cannot be opened.

When a file of the assembly has changed or is not found, a dialog lists it:

| Button | What it does |
| --- | --- |
| **Use Changed File** | Takes the file as it is now. When it has fewer pages, the missing ones go to **Removed pages** |
| **Locate…** | You show where the file is now |
| **Open From There** | Reads a file on another computer. PDF4QT never does it by itself, because an assembly from somebody else could name any computer |
| **Open Without Them** | Opens the assembly, the pages of the missing files are listed under **Removed pages** |

### Keyboard

| Key | What it does |
| --- | --- |
| Arrow keys, Page Up, Page Down, Home, End | Select the next page in this direction, a page a screen up or down, the first or the last one; with Shift they select more |
| Ctrl+arrow keys, Ctrl+Space | Move the focus only, select the page with the focus or take it out of the selection |
| Alt+arrow keys | Move the selected pages by one place |
| Ctrl+A, Ctrl+Shift+A | Select all, select none |
| F4, Shift+F4 | Turn right, turn left |
| Delete, Backspace | Remove |
| Ctrl+Shift+R | Restore all removed pages |
| Ctrl+L | Clone |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste; Ctrl+V also pastes a picture |
| Ctrl+Alt+R | Replace selection… |
| Ctrl+I, Ctrl+Shift+I | Add files, add a blank page |
| Ctrl+G, Ctrl+Shift+G, F2 | Group, ungroup, rename the page or the group (only in a tab of its own) |
| Ctrl++, Ctrl+- | Larger, smaller thumbnails |
| Alt+M | Open **More** |
| F6, Shift+F6 | Move between the toolbar, the panels and the pages |
| Ctrl+S, Ctrl+Shift+S, Ctrl+Shift+O | Save the assembly, save it under another name, open an assembly |

In the tab of a document, Ctrl+S saves the document, not the arrangement.

### What happens to the document or to the files

When you change an open document:

| Part | What happens |
| --- | --- |
| Bookmarks, links, form fields, page labels | They stay with their pages |
| Signatures | A signed document stays signed: the change is added after the signed part of the file. A cloned page gets no signature field |
| Certified document | It can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved) |
| Password | The document stays protected |
| Tags for accessibility | The reading order in the tags does not change, and cloned pages have no tags. When you remove a page, the tags are removed from the whole document |

A new document made from an assembly is handled as in [Merge](/help/tool-pages-merge#what-happens-to-the-files): signatures are not kept, and it is not protected by a password.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Document is locked* | Unlock it, or click **Open as an Assembly** and create a new PDF |
| *Owner password required* | The author does not allow this change. You can arrange the pages, but **Rearrange Pages** is gray. Click **Enter owner password…** |
| *Enter password…* or *Enter owner password…* at a file in **Sources** | The file is protected. Enter the password, or remove the file |
| *By bookmarks needs the pages of one PDF file*, *Alternate needs pages of two files* | Select only pages of one file, or of two files |
| *Pages can be pasted only into the assembly they come from* | Pages are not copied between two tabs. Add their file by **Add** instead |
| *Save … as a file first* when you save the assembly | One source is a document that was never saved. Save it in its tab, then add it again |
| *Discard the changes to the pages?* or *Save the assembly …?* when you leave the tool | Your arrangement would be forgotten. **Keep Arranging** or **Cancel** returns to the tool |

An assembly has at most 65,536 pages, the removed ones included, and 100 checkpoints. For larger documents use [Merge](/help/tool-pages-merge) or [Insert Pages](/help/tool-pages-insert).

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools). An assistant rearranges the pages of an open document, or creates new documents from a saved assembly.
