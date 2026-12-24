---
title: Split
category: tools
order: 13
summary: Divide a document into more files, for example by pages, chapters or size.
keywords: split, split pdf, separate, divide, cut into parts, every page, single pages, every n pages, chapters, bookmarks, file size, too large for e-mail, odd, even, file names
related: /tools/pages.split, /tools/pages.extract, /help/tools
---
Split divides a document into several PDF files: a file of every page or of every few pages, a file per chapter, or files small enough for an e-mail. The open document is not changed, so the tool works with a locked document too. To take only some pages out, use [Extract Pages](/help/tool-pages-extract).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Split**. Or press **Ctrl+K**, type *split* and choose the document on the page of the tool. The middle shows a card for each file that will be created, with its pages; **Files to create** on the left lists the same files.
2. Choose the rule in the menu **Split** of the toolbar, see [The rules](#the-rules). The tool starts with **Every N pages** and 10 pages per file; type your number into the field **pages per file** next to the menu.
3. Check **Files to create**. Click a file in the list to show its card.
4. In **Output files** on the right, choose the **Folder** and the **File name**, see [File names](#file-names). The box below the name shows the first and the last name you will get.
5. Click **Split into … Files** (or press **Ctrl+Enter**). The files are written into the folder at once. The files that are done have the mark **Written**; **Stop** ends the job and keeps them.
6. The dialog at the end lists the files. **Open Folder** shows them.

### The rules

| Split | A new file starts | What to set |
| --- | --- | --- |
| **Every page** | At every page | Nothing |
| **Every N pages** | After the number of pages you type; the last file can be shorter | The field **pages per file** in the toolbar, 10 by default |
| **At selected pages** | Where you put a cut | Click between two pages, see below |
| **At bookmarks** | At the pages of the bookmarks, for example at every chapter | Check the bookmarks in **Start a new file at** on the left |
| **By file size** | When the file would be larger than the size you type. The sizes are estimated, so a file can be a little larger or smaller. One page that is larger alone is a file of its own | The field **MB** in the toolbar, 10 by default (0.1 to 2047) |
| **Odd and even pages** | Two files: the odd pages and the even pages | Nothing |

**Pages to split** on the left leaves pages out: choose for example **Range** with `5-40`, and only these pages get into the files (see [Choose pages](/help/tools#choose-pages)). It is not shown for **At bookmarks**.

The middle shows the files with their pages. Click a page and go on with the arrow keys, **Page Up**, **Page Down**, **Home** and **End**.

#### Split at selected pages

1. Choose **At selected pages** in the menu **Split**.
2. Click the gap between two pages. A line shows the cut: a new file starts with the page after it. The color of the dot below each page shows its file.
3. Click the line to remove the cut. **Clear Cuts** in the toolbar removes all of them.

Without the mouse: the arrow keys go to another page, **Space** sets or removes the cut before it (click a page first). You can also type the numbers of the pages with which a new file starts into **New file starts at pages** on the right, for example `10, 20, 35`.

#### Split into chapters

1. Choose **At bookmarks** in the menu **Split**.
2. The bookmarks of the top level are checked. The tool uses the outline of the document (its table of contents), not the bookmarks you have added in the sidebar. Check or uncheck others by a click or by **Space**; **Top level** goes back to the first choice. The pages before the first bookmark join the first file.
3. Type `##_{group_name}` into **File name** to name the files after the bookmarks, for example `01_Introduction.pdf`.

### File names

The name is a pattern, the extension `.pdf` is added. **Name tokens** above the field lists the tokens; a click puts one into the name.

| In the name | Is replaced by |
| --- | --- |
| `#` | The number of the file; `##` adds zeros (`01`, `02`, …) |
| `@` | The number of the first page of the file |
| `{source_base}` | The name of the document without `.pdf` |
| `{group_name}` | The title of the bookmark (**At bookmarks**) |
| `{date}` | The date of today, for example `2026-12-24` |

The default `{source_base}_#` makes `Report_1.pdf`, `Report_2.pdf` and so on from *Report.pdf*. A character that cannot be in a file name is replaced by `_`. An empty **Folder** is the folder of the document.

### Existing files

**Existing files** says what happens when the folder has a file of the same name already:

| Choice | What happens |
| --- | --- |
| **Ask** (default) | The tool asks at the first such file: **Overwrite**, **Skip**, **Rename** or **Stop Export**. **Do the same for the other … files** uses the answer for the rest |
| **Overwrite** | The old files are replaced |
| **Skip** | The old files stay, these files are not written |
| **Rename** | The new files get ` (2)`, ` (3)`, … in their names |

A document that is open in PDF4QT is never overwritten.

### Smaller pictures in the new files

**Optimize** in the toolbar is **Off** by default: the pictures are copied as they are. **Prefer quality** reduces large pictures to 200 dpi, **Minimum size** to 110 dpi with a stronger compression. **Thumbnails** changes only the size of the pages in the preview.

### What the new files keep

- Text, pictures, comments, form fields, links between the pages of the file, page labels and the bookmarks of its pages are kept. A link to a page in another file is removed.
- Files attached to the document are only in the first file.
- Digital signatures are removed, because a part of a signed document is not the signed document. The signature fields stay empty.
- Tags for accessibility are removed, and the result says so.
- The new files are not protected by a password.

### When something does not work

| What you see | What to do |
| --- | --- |
| *The names must differ* and the mark **Duplicate name** | More files would get the same name. Add `#` to **File name** |
| *The document has no bookmarks* | Choose another rule |
| *Check at least one bookmark* | No bookmark is checked in **Start a new file at**. Check one, or click **Top level** |
| *No file will be created* | No page is chosen in **Pages to split**, or a field has a wrong value; with **At bookmarks**, no checked bookmark leads to a page |
| *The pages would be split into more than 10,000 files* | Choose more pages per file |
| *Discard the … cuts?* when you leave the tool | Your cuts would be lost. **Keep Splitting** returns to the tool |
| **Owner password for …** | The author restricts printing, copying or changing the document, and the new files would not keep the restriction. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
