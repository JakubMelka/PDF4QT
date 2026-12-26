---
title: PDF to Images
category: tools
order: 62
summary: Save pages as pictures, one image file for each page.
keywords: pdf to images, pdf to jpg, pdf to jpeg, pdf to png, pdf to tiff, save page as picture, export page as image, render, export pages, png, jpeg, tiff, webp, bmp, dpi, pixels, image files, picture of a page, screenshot of a page, thumbnail
related: /tools/convert.pdf-to-images, /help/tool-convert-extract-images, /help/tool-convert-images-to-pdf, /help/tools
---
PDF to Images saves pages as pictures, for example to put a page into a presentation or on a web page: one image file for each page you choose. The document is not changed. To get only the photos that are placed on the pages, in their own quality, use [Extract Images](/help/tool-convert-extract-images).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **PDF to Images**. Or press **Ctrl+K**, type *pdf to images* and choose the document on the page of the tool.
2. Choose the pages in **Pages** at the left: **All**, **Current**, **Selected** or **Range**, for example `1-12, 17`. **Only** keeps the even, odd, portrait or landscape ones. See [Choose pages](/help/tools#choose-pages).
3. Click **Format** in the toolbar and choose the kind of the files. PNG is a good choice for text, JPEG for pages with photos.
4. Click the resolution beside it (**300 dpi** at first) and choose another one if you need it: 150 for the screen, 300 for print.
5. In **Output files** at the right check the folder and the names. An empty field **Folder** means the folder of the document; **Browse…** chooses another one. The box below the name shows the first and the last file, for example *Report_1.png … Report_12.png*.
6. Click **Export Images**. The files are written at once, page after page.
7. The dialog says how many files were written. **Open Folder** shows them.

Click a thumbnail to see its page in the middle. The line above the page says the name of its file and the size of the picture, for example *Page 1 → Report_1.png · 2480 × 3508 px*, or *not exported* for a page you did not choose. The status bar estimates the size of all files.

### Format

| Format | Use it for |
| --- | --- |
| **PNG** (default) | Text and drawings; exact, no loss |
| **JPEG** | Pages with photos; small files with a small loss |
| **TIFF** | Print and archives; exact |
| **WebP** | Web pages; small files |
| **BMP** | Old programs; large files |
| **More formats** | Every other format the application can write |

### The size of the images

- **Resolution** (72 to 6000 dpi) is the number of pixels per inch of the page. An A4 page has 1240 × 1754 pixels at 150 dpi and 2480 × 3508 pixels at 300 dpi. The menu of the toolbar has 72, 150, 300 and 600 dpi; **Custom** goes to the field in the right panel, where you type any other number.
- To give every image the same size in pixels, set **Size by** in the right panel to **Pixels** and type the **Longer side** (100 to 16,384 pixels, 2000 at first). The shorter side follows the shape of the page.

An image shows the visible area of the page (its crop box), turned as you see it.

### Options

| Setting | What it does |
| --- | --- |
| **Subtype** | A variant of the format, when it has any |
| **Compression**, **Quality** | 0 to 100, or **Default**. For JPEG and WebP a lower **Quality** makes smaller files with more visible damage. For the other formats leave **Default** |
| **Options › Optimized write** | A smaller JPEG file, a slower export |
| **Options › Progressive scan write** | A JPEG that gets sharper step by step while a web page loads it |

A setting that the format does not have is gray. JPEG and BMP know no transparency, so their background is white.

### File names

**File name** is a pattern: `{source_base}_@` gives *Report_1*, *Report_2* and so on. The ending, for example *.png*, is added for you. The pattern must contain `@`, so that each page gets its own file. **Name tokens** lists what you can put in and inserts it by a click:

| In the name | Is replaced by |
| --- | --- |
| `@` | The number of the page |
| `#` | The number of the file in the export; `##` writes it with a zero in front (01, 02) |
| `{source_base}` | The name of the document without its ending |
| `{date}` | The date of today, for example 2027-03-15 |

### When the files exist already

| Existing files | What happens |
| --- | --- |
| **Ask** (default) | At the first such file the tool asks: **Overwrite**, **Skip**, **Rename** or **Stop Export**. **Do the same for the other … files** answers for the rest |
| **Overwrite** | The existing files are replaced |
| **Skip** | The existing files are kept, their pages are not exported |
| **Rename** | The new files get ` (2)`, ` (3)` and so on in their names |

A file that is open in PDF4QT is never overwritten.

### What is on the pictures

- The pages look as on the screen, with the layers you have switched on in this tab and with the color management of the [settings](/help/color-management). The color modes of the view (inverted, high contrast, gray) are not used.
- Annotations and form fields are drawn as they are printed.

### Stop the export

**Stop** or **Esc** ends the export after the page being written. The files written before stay; the dialog lists them and **Delete Written Files** removes them again.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Page … would be … px wide – lower the resolution* | A picture may have at most 32,767 pixels on a side (WebP 16,383) and 2 GB of data. Choose a lower resolution or another format |
| *The name must contain @ for the page number* | Add `@` to **File name** |
| *No pages selected* and a gray **Export Images** | Choose the pages at the left |
| *The folder does not exist.* | Choose an existing folder by **Browse…** |
| *Rendering issues* in the dialog | The pictures of these pages may be incomplete, for example because the document does not contain a font it uses. Look at them |
| *PDF to Images finished with errors* | Some files could not be written: the disk is full, or another program uses the file. **Retry … Files** writes only the missing ones again, **Choose Folder…** writes them into another folder |
| A question for the owner password | The author does not allow copying the content, see [When a tool refuses the document](/help/tools#when-a-tool-refuses-the-document) |

### Command line

PdfTool renders the pages by the same tool; its pattern uses `%` for the page number:

```
pdftool render input.pdf --image-output-dir out --image-template-fn "Page_%" --image-res-dpi 300
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
