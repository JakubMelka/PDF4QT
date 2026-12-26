---
title: Extract Pages
category: tools
order: 14
summary: Copy pages to one new document, or each page to a file of its own.
keywords: extract pages, export pages, save pages, save one page, copy pages to a new document, selected pages, page range, one file per page, new document, part of a document
related: /tools/pages.extract, /tools/pages.split, /tools/pages.remove, /help/tools
---
Extract Pages copies the pages you choose to a new PDF, or each of them to a file of its own. The open document is not changed, so the tool works with a locked document too. To divide a whole document into parts, use [Split](/help/tool-pages-split); to delete pages, use [Remove Pages](/help/tool-pages-remove).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Extract Pages**. Or press **Ctrl+K**, type *extract pages* and choose the document on the page of the tool. The left panel shows the pages of the document, the middle shows only the pages of the new one.
2. Click the thumbnails on the left to add pages or to take them out; the pages with a blue frame are the pages to extract. The tool starts with the pages selected in **Thumbnails** of the sidebar, otherwise with the page you were on. You can also type them: click **Range** in **Pages to extract** and type for example `2-5, 9` (see [Choose pages](/help/tools#choose-pages)).
3. Check the preview: each page says where it comes from, for example *from page 8*.
4. Choose **Output** in the toolbar: **One file** for one new document, or **One file per page**.
5. Click **Extract … Pages** (or press **Ctrl+Enter**).
6. With **One file**, choose **Open in a new tab** – the new document is not saved yet – or **Save as a file**, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). With **One file per page**, the files are written into the folder at once; **Open Folder** shows them.

The new document always has the pages in the order of the original, also when you type `9, 2-5`. To change the order, use [Manage Pages](/help/tool-pages-manage).

### One file per page

With this output, the panel **Output files** appears on the right:

| Setting | What it does | Default |
| --- | --- | --- |
| **Folder** | Where the files go; **Browse…** chooses the folder | The folder of the document |
| **File name** | The pattern of the names. `{source_base}` is the name of the document, `@` the page number, so *Report.pdf* gives `Report_p2.pdf`, `Report_p3.pdf`, … The box below shows the first and the last name | `{source_base}_p@` |
| **Existing files** | What to do when a file of the same name exists: **Ask**, **Overwrite**, **Skip** or **Rename** | Ask |

**Name tokens** lists everything you can put into the name. More about the folder, the names and the existing files is in [Tools that write more files](/help/tools#tools-that-write-more-files).

### Keyboard and mouse

| Input | What it does |
| --- | --- |
| Click a thumbnail on the left | Adds the page or takes it out |
| Shift+click a thumbnail | Adds all pages between the one you clicked before and this one |
| Delete on a page in the preview | Takes the page out (click the page first) |
| Arrow keys in the preview | Go to another page |

### What the new files keep

- Text, pictures, comments, links, form fields and page labels of the pages are copied as they are.
- Digital signatures are removed, because they would not be valid in a new file. The signature fields stay empty.
- Tags for accessibility are removed when you take only some of the pages, and the result says so.
- The new files are not protected by a password. Use [Protect with Password](/help/tool-protect-password) on them if you need it.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Nothing to extract yet* | No page is chosen. Click a thumbnail on the left |
| **Extract … Files** is gray | Two files would get the same name. Put `@` into **File name** |
| **Owner password for …** | The author restricts printing, copying or changing the document, and the new files would not keep the restriction. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
