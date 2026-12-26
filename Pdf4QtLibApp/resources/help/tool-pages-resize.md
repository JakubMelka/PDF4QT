---
title: Resize Pages
category: tools
order: 24
summary: Put pages on another paper size, or add margins.
keywords: resize, page size, paper size, change format, scale, enlarge, shrink, fit to page, margins, add margins, binding margin, anchor, a5, a4, a3, letter, legal, orientation, same size for all pages
related: /tools/pages.resize, /tools/pages.crop, /help/tools
---
Resize Pages puts pages on another paper size, for example Letter pages on A4, gives all pages of a mixed document the same size, or adds margins. The content is scaled to fit, or it keeps its size. To cut the edges of pages, use [Crop Pages](/help/tool-pages-crop); to make the file smaller, use [Compress](/help/tool-optimize-compress).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Resize Pages**. Or press **Ctrl+K**, type *resize* and choose the document on the page of the tool. The middle shows one page as it is (**Now**) and as it will be (**After**); the dashed line is the area inside the margins.
2. Check **Pages to resize** on the left. The tool starts with **All** pages, or with the pages selected in **Thumbnails** when you selected two or more. To change only the page you see, click **Current** (see [Choose pages](/help/tools#choose-pages)).
3. Choose the new paper in **Size** of the toolbar, for example **A4**.
4. If you want white edges around the content, type them in **Margins** on the right.
5. Click other thumbnails on the left to check these pages before and after. A click there only shows the page, it does not change which pages are resized.
6. Check **Summary** on the right and click **Resize … Pages** (or press **Ctrl+Enter**). The document has not changed until now.
7. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**.

### The settings

In the toolbar:

| Setting | What it does | Default |
| --- | --- | --- |
| **Size** | The new paper: **A5**, **A4**, **A3**, **Letter**, **Legal** or **Custom**. **Keep page size** changes only the margins and the place of the content | A4 |
| **Orientation** | **Auto**: a page that lies on its side gets paper that lies on its side. **Portrait** and **Landscape** give every page the same paper. Only for a named size | Auto |
| **Content** | **Scale to fit** enlarges or reduces the content to fill the area inside the margins. **Keep size** leaves it as large as it is; what does not fit on the paper is hidden, not deleted | Scale to fit |
| **Anchor** | Where the content lies when the area is larger or smaller than it: one of nine places | Middle center |

In the panel on the right:

| Setting | What it does | Default |
| --- | --- | --- |
| **Width**, **Height** | The paper of the size **Custom** | 210 × 297 mm |
| **Margins**: **Left**, **Top**, **Right**, **Bottom** | White edges around the content | 0 mm |
| **Offset X** | Moves the content to the right, a negative value to the left | 0 mm |
| **Offset Y** | Moves the content down, a negative value up | 0 mm |
| **Preserve aspect ratio** | The content keeps its proportions. Turned off, it is stretched over the whole area | on |
| **Scale comments and form fields** | Comments and form fields are scaled together with the content. Turned off, they only move with it | on |

The last two are for **Scale to fit** only.

### Frequent tasks

| Task | Settings |
| --- | --- |
| Print an American document on A4 | **Size: A4**, **Content: Scale to fit** |
| Give all pages the same size | **All** pages, **Size: A4**, **Orientation: Portrait** (with **Auto**, pages that lie on their side stay so) |
| Add a margin for binding | **Size: Keep page size**, **Content: Scale to fit**, **Left** 15 mm |
| Add white space for notes without making the text smaller | **Size: Custom** with a larger **Width**, **Content: Keep size**, **Anchor: Middle left** |

### What happens to the file

- The visible area of each page is put on the new paper. What was cropped before stays hidden.
- With **Scale to fit**, everything that belongs to a place on the page moves with the content: links and bookmarks, comments, form fields and the tags for accessibility. A measurement still shows the same real distance.
- With **Keep size**, nothing on the pages is rewritten; only their size changes, so you can resize them back later.
- A signed document stays signed: the change is saved after the signed part of the file. A certified document can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved).

### When something does not work

| What you see | What to do |
| --- | --- |
| *Margins exceed the page size* | The margins leave no room for the content; the text says which of them and for which page. Type smaller margins or choose a larger size |
| **Resize Pages** is gray | No page is selected, or the margins do not fit |
| *The pages have this size already* | There is nothing to change |
| *The permissions of the document do not allow moving its comments and form fields* | Choose **Content: Keep size**, or open the document with its owner password |
| **Owner password for …** | The author does not allow changing the document. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
