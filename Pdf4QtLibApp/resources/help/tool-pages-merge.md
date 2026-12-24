---
title: Merge
category: tools
order: 12
summary: Join PDF files and pictures into one new document.
keywords: merge, merge pdf, combine, combine pdfs, join, join two pdfs, unite, append, concatenate, put together, one file from more files, several files, images, order, bookmarks, outline
related: /tools/pages.merge, /tools/pages.manage, /tools/pages.insert, /help/tools
---
Merge joins two or more PDF files and pictures into one new document. The files you merge are not changed. To add pages to a document that should stay the same file, with its signatures and password, use [Insert Pages](/help/tool-pages-insert); to mix the front and back sides of a scan, use [Interleave Pages](/help/tool-pages-interleave); to arrange the same files again later, use [Manage Pages](/help/tool-pages-manage).

### Step by step

1. Open [Tools](/tools) in the sidebar of the Home tab and click **Merge**. Or press **Ctrl+K** and type *merge*.
2. Under **Choose documents**, click the open documents you want to join. Add files from the disk by **Add files…**, or drop them on the page. The text at each row says its place, for example *2nd in the result*; drag the handle at the end of a row to change the order.
3. Click **Open Merge with … Documents**. The tool opens in its own tab: the files are on the left, the pages of the new document in the middle.
4. Check the order. Drag a file on the left to move it with all its pages, or drag single pages in the middle.
5. Turn or remove pages you do not want as they are: click a page and use the buttons of the toolbar.
6. Click **Create PDF** (or press **Ctrl+Enter**).
7. Choose **Open in a new tab** – the new document is not saved yet, save it by **Ctrl+S** – or **Save as a file**, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result).

You can also start in an open document: choose **Merge** in its panel **Tools**; the document is in the list already.

### The toolbar

| Button | What it does |
| --- | --- |
| **Add Files** | **Files…** (Ctrl+I) adds PDF files and pictures, **Paste image** (Ctrl+V) the picture you copied, **Open documents** the documents in other tabs. You can also drop files anywhere on the tool |
| **Rotate Left**, **Rotate Right** | Turn the selected pages by 90° |
| **Clone** | Puts a copy of the selected pages after them |
| **Remove** | Leaves the selected pages out of the result |
| **Sort** | **File name**: the files from A to Z, *file2* before *file10*. **File type**: PDF files first, then pictures. **Page number**: the first pages of all files, then the second ones and so on. **Reverse order** turns the current order around |
| **Outline** | The bookmarks of the result, see [below](#the-bookmarks-of-the-result) |
| **Optimize** | **Off** copies the pictures as they are. **Prefer quality** reduces large pictures to 200 dpi, **Minimum size** to 110 dpi with a stronger compression |

Above the pages, **Size** makes the thumbnails **Small**, **Medium** or **Large**, and **Details** shows the pages as a table with their source, size and rotation. **Undo** and **Redo** go through your steps in the tool.

### The bookmarks of the result

The bookmarks stored in a PDF file are its *outline*, the table of contents in the panel **Outline** of the sidebar. The bookmarks you add yourself in the panel **Bookmarks** are kept on your computer only and are not merged.

| **Outline** | Result |
| --- | --- |
| **Document parts** (default) | One bookmark with the name of each file. A file whose pages are in more places gets a bookmark for each place |
| **Join outlines** | The same, and the bookmarks of each file are nested under its bookmark |
| **No outline** | No bookmarks |

### Keyboard and mouse

| Input | What it does |
| --- | --- |
| Click, Ctrl+click, Shift+click a page | Selects the page, more pages, a row of pages |
| Arrow keys, Page Up, Page Down, Home, End | Select the next page in this direction, a page a screen up or down, the first or the last page; with Shift they select more |
| Ctrl+arrow keys, Ctrl+Space | Move the focus only, select the page with the focus or take it out of the selection |
| Ctrl+A | Selects all pages |
| Alt+arrow keys on pages | Move the selected pages by one place |
| Alt+Up, Alt+Down on a file on the left | Move the file |
| Delete, Backspace | Takes the selected pages, or the selected file, out |
| Ctrl+I, Ctrl+V | Add files, paste a picture |
| Esc during a drag | The pages stay where they were |

The keys belong to the part you clicked last: click a page, a row of **Details** or a file first.

### What happens to the files

- Pages are copied as they are, with their comments, links and form fields.
- An open document is used as it was when you added it, with its unsaved changes. A locked document can be merged too.
- A picture becomes a page of the size given by its resolution, so a scan of 300 dpi keeps its paper size. Every page of a TIFF file becomes a page.
- When two files have a form field of the same name, one is renamed, for example to *Name_2*. The result says how many.
- **Digital signatures are not kept**, because they would not be valid in a new file. The signature fields stay empty, so the new document can be signed again.
- The result is **not protected by a password**. Use [Protect with Password](/help/tool-protect-password) on it if you need it.
- Tags for accessibility are kept only when every PDF file has them and is taken whole. Attachments and layers are kept; scripts that run when a document opens are removed.
- The result is not declared as PDF/A or PDF/UA, also when the files were.

### When something does not work

**Create PDF** is gray until every file in the list can be used and the result has pages of two files at least. The files that need you are red on the left:

| What you see | What to do |
| --- | --- |
| *Protected by a password* | Click **Enter password…** and type the password for opening the file |
| *Restricted – enter the owner password*, *Owner password required* | The author does not allow printing, copying or changing the file, and the merged file would not keep this. Click **Enter owner password…**, or remove the file |
| *Damaged – the file cannot be read*, *Unsupported* | Click **Remove file** |
| *No pages – nothing is added from this file* | The file is empty. It may stay in the list, but it does not count as one of the two files |
| *add one more file*, *the result needs pages of two or more files* in the status bar | Merge needs two files at least, with a page of each. A file you added already is not added again; use **Clone** to repeat pages |
| *Merged without … file* | A file could not be copied. The dialog says why; **Discard result** returns to the list |
| *Discard the list of … files?* when you leave the tool | Your list and your changes would be forgotten. **Keep Merging** returns to the tool; the files on the disk are safe either way |

### Command line

The same operation is available in PdfTool for scripts and batch jobs:

```
pdftool unite Contract.pdf Appendix_A.pdf Appendix_B.pdf Contract_full.pdf
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools). An assistant merges open documents into a new tab or a new file.
