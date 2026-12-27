---
title: Images to PDF
category: tools
order: 56
summary: Make a new document from photos, scans or screenshots.
keywords: images to pdf, jpg to pdf, jpeg to pdf, png to pdf, tiff to pdf, photos, pictures, scans, combine images, photo of a document, page size, margins, anchor, crop, rotate, paste, screenshot
related: /tools/convert.images-to-pdf, /tools/pages.add-image, /help/tool-convert-ocr, /help/tool-pages-prepare-scans, /help/tools
---
Images to PDF makes a new PDF from photos, scans or screenshots: one page for each image, in the order you choose. The image files are not changed. To scan paper pages, use [Scan to PDF](/help/tool-convert-scan). To put images into a document that already exists, use [Add Image as Page](/help/tool-pages-add-image).

### Step by step

1. Open [Tools](/tools) in the sidebar of the Home tab, click **Images to PDF** and then **Open Images to PDF**. Or press **Ctrl+K** and type *images to pdf*. No document has to be open. The tool opens in its own tab “New document”.
2. Add the images: drop the files anywhere in the window, or click **Add Images › Image files…** (**Ctrl+Alt+I**) and choose them. You can add more at any time.
3. Put them in order in the left panel: the first image is page 1. Drag an image to its place, or let **Sort** in the toolbar do it.
4. Click an image to see its page in the middle, exactly as it will be in the PDF. Is a photo on its side? Click **Rotate Left** or **Rotate Right** in the toolbar.
5. The pages are A4 with a margin of 10 mm and the whole image in the middle. To change that, use **Size** in the toolbar and **Page layout** at the right, see [The page](#the-page).
6. Click **Create PDF**.
7. In the dialog choose **Open in this tab** and click **Open Document**: the new document opens as unsaved, press **Ctrl+S** to save it. Or choose **Save as a file** to write it to a file at once. **Discard result** returns to your images.

The new document is a set of pictures. To search and copy its text, run [Recognize Text](/help/tool-convert-ocr) on it.

### The images

PNG, JPEG, TIFF, BMP, WebP, GIF and other pixel formats can be added, at most 1000 images. Every page of a multi-page TIFF becomes a page.

Click an image to select it; **Ctrl** or **Shift** selects more. These buttons of the toolbar work with the selected images:

| Button | What it does |
| --- | --- |
| **Rotate Left**, **Rotate Right** | Turn the image by 90°. With **Orientation: Auto** its page turns with it |
| **Crop** | Cuts the edges off, see [Crop an image](#crop-an-image) |
| **Duplicate** | Adds the image once more, as a page of its own |
| **Remove** | Takes the image out of the list; the file stays on the disk |

**Sort** orders the list by **File name** (*scan 2* comes before *scan 10*), by **Folder, then file name**, by **File type**, or turns it around (**Reverse order**).

To paste a picture you copied in another program, for example a screenshot, press **Ctrl+V** or click **Add Images › Paste from clipboard**.

**Rename** beside **Selected image** at the right gives the image another name in the tool. The first image gives the PDF its name; the image file keeps its own.

### Crop an image

1. Select the image and click **Crop** in the toolbar.
2. Drag the handles of the frame in the middle; the darkened parts will be cut off. Or type the numbers at the right: **Equal margins** cuts the same **Margin** from all four sides, **Crop box** has **Left**, **Top**, **Width** and **Height** in pixels.
3. To cut all images in the same way, for example the black edge of a scanner, choose **All images** in **Apply to**.
4. Click **Apply Crop**. **Esc** or **Crop** leaves the crop without a change; **Create PDF** is gray until then.

**Reset Crop** shows the whole image again; click **Apply Crop** after it to remove an earlier crop. The image file is never cut.

### The page

| Setting | What it does | Default |
| --- | --- | --- |
| **Size** (toolbar) | **A4**, **A3**, **A5**, **Letter**, **Legal**, or **Custom** (the fields **Width** and **Height** appear in **Page layout**). **Fit to image** makes each page as large as its image with its margins; set the margins to 0 for a page without white edges | A4 |
| **Orientation** | **Auto** turns each page to match its image; **Portrait** and **Landscape** keep every page the same way | Auto |
| **Margins** | The white space on every side in millimeters; less than half of the shorter side of the page. 0 is without margins | 10 mm |
| **Image** | **Fit, keep ratio** shows the whole image inside the margins. **Fill, keep ratio** covers the whole area, the edges may be cut. **Stretch** fills the area exactly, the picture may be distorted. **Original size** keeps the size on paper stored in the image | Fit, keep ratio |
| **Anchor** | Where the image lies inside the margins, one of nine places | Middle center |

The settings are the same for all pages. **Original size** and **Fit to image** use the resolution stored in the image (a scan of an A4 sheet gets the size of A4); an image without a resolution is taken as 300 dpi.

### The size of the file

**Summary** at the right shows the estimated size. Photos of a phone make a large PDF; choose another value in **Optimize** in the toolbar:

| Optimize | What it does |
| --- | --- |
| **Off** (default) | The images are stored without a loss of quality |
| **Prefer quality** | Large photos are reduced to 200 dpi, JPEG quality 80 |
| **Minimum size** | 110 dpi, JPEG quality 60 – for e-mail |

The hidden data of a photo – the place and the time it was taken, the phone – are not put into the PDF.

### Keyboard and mouse

| Key or mouse | What it does |
| --- | --- |
| Ctrl+Alt+I | Adds image files |
| Ctrl+V | Pastes the picture from the clipboard |
| Alt+Up, Alt+Down | Moves the image in the list |
| Delete, Backspace | Removes the selected images from the list |
| Arrows, with Ctrl by ten pixels | Move the crop frame; with Shift they change its size (click the frame first) |
| Esc in the crop | Leaves the crop without a change |

**Undo** and **Redo** in the toolbar go through every change of the images and of the settings.

### When something does not work

| What you see | What to do |
| --- | --- |
| A reason in red in the list, for example *The image cannot be read.*, and a gray **Create PDF** | The file is damaged or it is not an image. Click **Remove file** on its row |
| *… is already in the list* | A file can be added only once. Use **Duplicate** for a second page with it |
| *The clipboard has no image* | Copy the picture first, not its file name |
| *Discard the list of … files?* | You are leaving the tool with images you added or changed. **Keep Converting** goes back, **Discard List** forgets them; the image files stay as they are |

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
