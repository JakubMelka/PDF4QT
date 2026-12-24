---
title: Crop Pages
category: tools
order: 22
summary: Cut the edges of pages, or bring a cropped part back.
keywords: crop, trim, cut, margins, cut margins, cut edges, crop box, remove crop, undo crop, visible area, white margins, remove white margins, black edges of a scan
related: /tools/pages.crop, /tools/pages.resize, /help/tools
---
Crop Pages cuts the edges of pages, for example wide white margins or the dark border of a scan. The cropped part is only hidden: it stays in the file and **Remove Crop** brings it back. To delete content for good, use [Redact Content](/help/tool-protect-redact); to put the pages on another paper size, use [Resize Pages](/help/tool-pages-resize).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Crop Pages**. Or press **Ctrl+K**, type *crop* and choose the document on the page of the tool. The page you were on is shown in the middle; the bright part stays, the dark part will be hidden.
2. Check **Pages to crop** on the left. The tool starts with **All** pages, or with the pages selected in **Thumbnails** when you selected two or more. To crop only the page you see, click **Current** (see [Choose pages](/help/tools#choose-pages)).
3. Set the crop, in one of these ways:
   - The same strip off every side: keep **Crop: Equal margins** in the toolbar and type the **Margin** on the right.
   - Your own area: drag the box in the preview, or drag its handles to make it smaller or larger. The tool switches to **Crop: Custom box**.
   - Exact numbers: choose **Custom box** in the menu **Crop** of the toolbar and type **Left**, **Top**, **Width** and **Height** on the right. **Left** and **Top** are the distances of the box from the left and from the top edge of the page.
4. Click other thumbnails on the left to check how the crop fits these pages. A click there only shows the page, it does not change which pages are cropped.
5. **Result** on the right says the size of the page now and after the crop. Click **Crop … Pages** (or press **Ctrl+Enter**). The document has not changed until now.
6. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**.

### The settings

| Setting | What it does | Default |
| --- | --- | --- |
| **Crop** | **Equal margins** cuts the same strip off all four sides, **Custom box** keeps the box you draw or type | Equal margins |
| **Margin** | The width of the strip | 10 mm |
| **Left**, **Top**, **Width**, **Height** | The position and the size of the box | 20, 25, 170 and 240 mm |
| **Remove Crop** | Shows the whole page again, see below | off |
| **Fit**, **100 %** | The zoom of the preview | Fit |

All values are in millimeters and are measured on the page as you see it, also when the page is turned or cropped already: another crop cuts from the part that is visible now.

When the pages have more sizes, a note says so. **Equal margins** cuts the same strip from each of them. **Custom box** cuts from the other pages the same strips as from the page in the preview, so the boxes of larger pages are larger.

### Bring the hidden part back

1. Choose the pages in **Pages to crop**.
2. Click **Remove Crop** in the toolbar. The preview shows the whole page, a dashed line shows the crop that will be removed.
3. Click **Remove Crop from … Pages**.

This works for every crop, also for one made by another program. Click **Remove Crop** once more to return to cropping.

### Keyboard and mouse in the preview

| Input | What it does |
| --- | --- |
| Drag inside the box | Moves the box |
| Drag a handle | Moves a side or a corner |
| Arrow keys | Move the box by a small step (1 point, about 0.35 mm) |
| Shift+arrow keys | Change the width and the height |
| Ctrl with the arrow keys | Ten times larger steps |

Click the box first, so that the keys belong to it.

### What happens to the file

- Only the visible area of each page changes (its *crop box*). The content, the comments, the form fields and the bookmarks stay. The file does not get smaller.
- **What you cropped can be read by anyone who removes the crop.** Do not use it to hide secrets.
- The boxes for a print shop (bleed, trim and art box) follow the crop on pages that do not define them; where the page defines them, they stay as they are.
- A signed document stays signed: the change is saved after the signed part of the file. A certified document can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved).

### When something does not work

| What you see | What to do |
| --- | --- |
| *The crop box is wider than the page* or *higher than the page* | The text below says the largest value that fits. Type a smaller **Width** or **Height**, or move the box |
| *The crop leaves nothing of the pages* | The margin is too large for the pages it names. Type a smaller one, or take these pages out of **Pages to crop** |
| **Crop Pages** is gray | No page is selected, or the crop does not fit; the red note on the right says why |
| *The pages have this crop already* or *The pages have no crop* | There is nothing to change |
| **Owner password for …** | The author does not allow changing the document. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
