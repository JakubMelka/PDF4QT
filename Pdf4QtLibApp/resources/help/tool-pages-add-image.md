---
title: Add Image as Page
category: tools
order: 17
summary: Insert pictures into a document as new pages.
keywords: add image, add picture, insert image, insert photo, image as page, picture page, photo page, scan page, jpg, png, tiff, page size, margins, anchor, fit
related: /tools/pages.add-image, /tools/pages.insert, /tools/convert.images-to-pdf, /help/tools
---
Add Image as Page inserts pictures into the open document as new pages, for example a photo or a scanned page. You choose the size of the pages and how the picture lies on them. To make a new document of pictures, use [Images to PDF](/help/tool-convert-images-to-pdf); to put a picture on a page that exists already, use [Edit Content](/help/tool-edit-content).

### Step by step

1. Open the document that should get the pages, click **Tools** in its toolbar and choose **Add Image as Page**. Or press **Ctrl+K**, type *add image* and choose the document on the page of the tool.
2. Click **Choose Images…** and choose one or more files (Ctrl+Alt+I). You can also drop them on the tool, or paste a copied picture by **Ctrl+V**. **Add Images** in the toolbar adds more of them later.
3. Check the new pages in the middle. When a picture lies on its side, click it and then **Rotate Left** or **Rotate Right** (the round arrows in the toolbar).
4. Choose the place. The pages of your document are on the left, under **Insert position**; the blue line shows where the new pages go. The tool starts after the page you were on. Click between two other pages to move the line (then the arrow keys move it by a page or by a row, **Page Up** and **Page Down** by a screen, **Home** and **End** to the beginning and to the end), or choose **At the beginning** or **At the end** in **Position** of the toolbar.
5. When the size of the pages does not suit you, change **Page** in the toolbar; **Page layout** on the right sets the margins and the place of the picture, see [The settings](#the-settings).
6. Check **Summary** on the right and click **Add … Pages** (or press **Ctrl+Enter**). The document has not changed until now.
7. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**.

### The settings

| Setting | What it does | Default |
| --- | --- | --- |
| **Page** | **Same as page …**: the size of the page next to the place. **Fit to image**: the size of the picture by its resolution, plus the margins. **A4**, **A3**, **Letter**, or **Custom** with your **Width** and **Height** | Same as the page next to the place |
| **Margins** | The empty space around the picture | 10 mm |
| **Image** | How the picture fills the page, see below | Fit, keep ratio |
| **Anchor** | Where the picture lies when it does not fill the page: one of nine places | Middle center |

The page always follows the picture: a wide photo gets a page that lies on its side.

| **Image** | What you get |
| --- | --- |
| **Fit, keep ratio** | The whole picture, as large as possible |
| **Fill, keep ratio** | No empty space inside the margins; what is over the edge is cut off |
| **Stretch** | No empty space and nothing cut off, but the picture can be distorted |
| **Original size** | The size by the resolution of the picture; a larger one is cut off at the margins |

> [!TIP] A picture over the whole page
> Set **Margins** to 0 mm and choose **Page: Fit to image**: the page is exactly as large as the picture.

### The list of the images

**Images** on the left shows each picture with its size and the number of its new page. Drag a picture to change the order, or press **Alt+Up** and **Alt+Down**. **Delete**, **Backspace** or the trash button in the toolbar takes the selected picture out. Every page of a TIFF file becomes a page.

Above the preview, **Fit** shows each new page whole and **100 %** in its real size.

### What happens to the document

- Your picture files are not changed. A JPEG photo is put into the document without a loss of quality. Its hidden data – the place and the time it was taken, the phone – are left out.
- The document keeps its bookmarks, links, form fields and password.
- A signed document stays signed: the new pages are added after the signed part of the file. A certified document can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved).
- A document declared as PDF/A stays declared so; the result says that the new pages were not checked.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Add Pages** is gray | There is no picture yet, or one cannot be read. Click **Remove file** at the red one in **Images** |
| *Add Image as Page takes images* | A PDF file cannot be added here. Use [Insert Pages](/help/tool-pages-insert) for it |
| *The clipboard has no image* | Copy a picture first, not a file or a text |
| *The margins leave no room for the image* | Type a smaller value into **Margins**; the text says the largest one |
| *Discard the … added images?* when you leave the tool | The pictures you added would be forgotten. **Keep Adding** returns to the tool |
| **Owner password for …** | The author of the document does not allow inserting pages. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
