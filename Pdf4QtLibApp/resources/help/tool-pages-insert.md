---
title: Insert Pages
category: tools
order: 16
summary: Add pages of other files, pictures or blank pages to a document, or replace its pages.
keywords: insert pages, add pages, append pages, blank pages, empty page, add an empty page, replace pages, replace a page, import pages, page range, position, insert pdf, add pdf to pdf
related: /tools/pages.insert, /tools/pages.add-image, /tools/pages.merge, /help/tools
---
Insert Pages adds pages of other PDF files, pictures or blank pages to the open document at the place you choose, or replaces some of its pages. The document keeps its bookmarks, form fields, signatures and password. To make a new document from several files, use [Merge](/help/tool-pages-merge); to choose the size and the margins of a page with a picture, use [Add Image as Page](/help/tool-pages-add-image).

### Step by step

1. Open the document that should get the pages, click **Tools** in its toolbar and choose **Insert Pages**. Or press **Ctrl+K**, type *insert pages* and choose the document on the page of the tool.
2. Click **Add** in the toolbar and choose what to insert, or drop files anywhere on the tool:
   - **PDF files…** and **Images…** choose files from the disk,
   - **Blank pages** adds one empty page,
   - **Paste image** adds the picture you copied,
   - **Open documents** lists the documents in other tabs. A document with unsaved changes is used as it is now.
3. Choose the place. **Insert position** on the left shows the pages of your document and a blue line where the new pages go; the tool starts after the page you were on. Click between two other pages to move the line, or choose **At the beginning** or **At the end** in **Position** of the toolbar.
4. Choose the pages. Each source has its card in the middle: the pages with a blue frame are inserted, the dimmed ones are not. At first all pages are inserted, see [Insert only some pages](#insert-only-some-pages).
5. Check **Summary** on the right, for example *48 → 54 pages*, and click **Insert … Pages** (or press **Ctrl+Enter**). The document has not changed until now.
6. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**.

After **Keep in this tab**, **Undo** (Ctrl+Z) takes the new pages out again until you close the document.

### Insert only some pages

Click the card of a PDF source. In the panel on the right, choose **Page range** and type the pages. **All pages** goes back to the whole file.

| You type | Inserted pages |
| --- | --- |
| `1-5, 7` | 1, 2, 3, 4, 5 and 7 |
| `10-` | From page 10 to the end |
| `-3` | The first three pages |
| `9-7` | 9, 8 and 7, in this order |
| `odd`, `even` | Every odd or every even page |
| `2, 2` | Page 2 twice |

You can click the pages in the card instead. The first click takes that page alone, the next clicks add pages or take them out. The pages are inserted in the order in which you click them.

### Insert blank pages

**Add › Blank pages** (Ctrl+Shift+I) adds one page, each time you use it one more. In the panel on the right you set:

| Setting | What it does | Default |
| --- | --- | --- |
| **Count** | The number of blank pages, up to 10,000 | 1 |
| **Size** | **As page …** has the size of the page next to the place, or choose **A4**, **A3**, **A5**, **Letter** or **Legal** | As the page next to the place |
| **Orientation** | **Portrait** or **Landscape** | As the page next to the place |

### Replace pages

1. Before you open the tool, select the pages you want to replace in **Thumbnails** of the sidebar (hold **Ctrl** to select more).
2. Open **Insert Pages** and add the new pages.
3. Choose **Replace selected pages** in **Position**. The old pages have the mark *replaced* on the left.
4. Click **Replace with … Pages**.

The old pages are removed as by [Remove Pages](/help/tool-pages-remove#what-else-is-removed), with the bookmarks and links that lead to them. The tags for accessibility are then removed from the whole document.

### More about the sources

- The sources are inserted in the order in which you added them. To change the order, remove a source and add it again; the trash button in the toolbar removes the selected source.
- A file or an open document can be in the tool only once.
- A picture becomes one page of the size of the page next to the place, turned to the orientation of the picture, with margins of 10 mm. Every page of a TIFF file becomes a page.
- **Thumbnails** in the toolbar changes the size of the pages in the preview.

### Keyboard and mouse

| Input | What it does |
| --- | --- |
| Ctrl+I | **PDF files…** |
| Ctrl+Alt+I | **Images…** |
| Ctrl+Shift+I | **Blank pages** |
| Ctrl+V | **Paste image** |
| Drop files between two pages in **Insert position** | Adds them and moves the line there. Hold them at the upper or lower edge to scroll |
| Arrow keys in **Insert position** | Move the line by a page or by a row; Page Up and Page Down by a screen, Home and End to the beginning and to the end |
| The same keys on the pages of the sources | Go to another page, by a screen, to the first or the last page |

The keys belong to the part you clicked last: click between two pages, or a page of a source, first.

### What happens to the document

| Part | What happens |
| --- | --- |
| Your document | It keeps its bookmarks, links, form fields, layers, attachments, page labels and settings |
| Signatures | A signed document stays signed: the new pages are added after the signed part of the file. A signature on an inserted page is removed, its field stays empty |
| Certified document | It can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved) |
| Password | The document stays protected by its password, with the new pages |
| Bookmarks of the inserted files | They are not added. Links between the inserted pages work |
| Page labels | When your document has page labels, an inserted page gets the label from its own file, or its page number. Without them no labels are added |
| Form fields | A field of an inserted file that has the same name as a field of your document is renamed, for example to *Name_2* |
| Tags for accessibility | They are joined when no page is replaced, your document and every inserted file have tags, and the files are inserted whole. When your document has tags and the new pages cannot join them, the result says *Inserted pages are not tagged* |
| PDF/A, PDF/UA, PDF/X | The document stays declared so; the result says that the inserted pages were not checked |

### When something does not work

| What you see | What to do |
| --- | --- |
| **Insert Pages** is gray | There is nothing to insert, a file is still being read, or a file cannot be used. Look at the cards in the middle |
| *Password required* | Click **Enter Password…** in the card and type the password of the file, or **Remove File** |
| *Owner password required* | The author restricts printing, copying or changing the file, and your document would not keep this. Enter the owner password, or remove the file |
| *Enter the pages, for example 1-5*, *Page … does not exist* | Correct the text in **Page range** |
| *A source inserts at least one page* | You took out the last page. Remove the source by the trash button instead |
| **Replace selected pages** is gray | No pages are selected in **Thumbnails**. Close the tool, select them and open it again |
| *Every page of the document would be replaced* | A document cannot lose all its pages in one step. Insert the pages at the beginning and remove the old ones by **Remove Pages** |
| *Discard the … pages to insert?* when you leave the tool | The sources you added would be forgotten. **Keep Inserting** returns to the tool |
| **Owner password for …** | The author of your document does not allow inserting pages. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
