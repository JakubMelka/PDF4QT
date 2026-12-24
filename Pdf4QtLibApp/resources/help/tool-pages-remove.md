---
title: Remove Pages
category: tools
order: 20
summary: Remove pages from a document, also what refers to them.
keywords: pages, remove, delete, delete pages, delete a page, erase page, discard, drop pages, trash, blank pages, unwanted pages
related: /tools/pages.remove, /tools/pages.extract, /help/tools
---
Remove Pages deletes pages from the document. The bookmarks, links and form fields that lead to them are removed too, so nothing points at a page that no longer exists. To save the pages to another file first, use [Extract Pages](/help/tool-pages-extract).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Remove Pages**. Or press **Ctrl+K**, type *remove pages* and choose the document on the page of the tool. The middle of the window shows all pages of the document.
2. Check what is marked already: the tool starts with the pages selected in **Thumbnails** of the sidebar, otherwise with **the page you were on**. A marked page is dimmed, it has a trash icon and the text *will be removed*.
3. Click each page you want to remove. Click a marked page again to keep it. You can also choose the pages in **Pages to remove** on the left, for example **Range** with `4-6, 20` (see [Choose pages](/help/tools#choose-pages)).
4. Check **Marked for removal** on the left and **Summary** on the right: they say which pages go and how many stay. The marked pages stay visible until you confirm.
5. Click **Remove … Pages** (or press **Ctrl+Enter**). The document has not changed until now.
6. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**.

After **Keep in this tab**, **Undo** (Ctrl+Z) brings the pages back until you close the document.

> [!TIP] Remove every second page
> Choose **All** in **Pages to remove** and check **Even pages** or **Odd pages**, for example to take the empty back sides out of a scan.

### The buttons

| Button | What it does |
| --- | --- |
| **Keep All Pages** | Takes the marks off all pages |
| **Keep** in **Marked for removal** | Takes the mark off this page |
| **Thumbnails** | The size of the pages in the preview: **Small**, **Medium** or **Large** |

**Undo** and **Redo** of the toolbar go through your steps while the tool is open. **Cancel** or **Esc** closes the tool and removes nothing.

### Keyboard and mouse in the preview

| Input | What it does |
| --- | --- |
| Click, or Space on the page with the focus | Marks the page or keeps it |
| Shift+click, or Shift+Space | Marks all pages between the page you clicked before and this one |
| Delete | Marks the page with the focus |
| Arrow keys | Move the focus between the pages |

### What else is removed

| Part of the document | What happens |
| --- | --- |
| Bookmarks (outline) | A bookmark that leads to a removed page is removed. If bookmarks below it stay, it stays as their heading, without a target |
| Links | A link to a removed page is removed; a button stays, but without its action |
| Named destinations (places other files can link to) | The names of the removed pages are removed |
| Form fields | A field that was only on removed pages is removed, also a signature field |
| Layers | A layer used only by the removed pages is removed |
| Page labels | Every page that stays keeps its label (“iii” stays “iii”) |
| Tags for accessibility, article threads, the action run when the document opens | Removed from the whole document. A document declared as PDF/UA or PDF/A loses the declaration, and the result says so |

The text recognized by [Recognize Text](/help/tool-convert-ocr) stays on the pages that stay.

### Signed documents

- When a signature is on a page that stays, the change is saved after the signed part of the file and the signature is kept. **The removed pages are then still inside the file**, in its signed version. If nobody may see them, use **Extract Pages** for the pages that should stay: it makes a new file without the others.
- When you remove the last signed page, the file is written anew and the removed pages are gone from it.
- A certified document can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved).

### When something does not work

| What you see | What to do |
| --- | --- |
| *All pages are selected* | A document must keep at least one page. Click a page that should stay, or close the document if you do not need it |
| **Remove Pages** is gray | No page is marked. Click a page in the preview; an empty field of **Range** selects no page |
| **Owner password for …** | The author does not allow removing the pages. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
| The tool cannot be opened | The document is locked, unlock it first. See [The document is locked](/help/tools#the-document-is-locked) |

When an AI assistant moves or removes pages while the tool is open, your marks stay with their pages.
