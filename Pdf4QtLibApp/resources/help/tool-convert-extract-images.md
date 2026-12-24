---
title: Extract Images
category: tools
order: 63
summary: Save the pictures of a document as image files.
keywords: extract images, get pictures out of a pdf, export images, save pictures, save photos, save an image from a pdf, photos, png, jpeg, fetch images, copy image, copy picture, embedded images, logo
related: /tools/convert.extract-images, /help/tool-convert-pdf-to-images, /help/tools
---
Extract Images takes the pictures out of a document and saves them as image files, each in its own pixels – photos, scans, logos. The document is not changed. To save a whole page with its text and drawings as a picture, use [PDF to Images](/help/tool-convert-pdf-to-images).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Extract Images**. Or press **Ctrl+K**, type *extract images* and choose the document on the page of the tool.
2. The left panel lists the images of the document. Click one: the middle shows its page with the image framed, **Selected image** at the right says its size, its pages and the name of its file. You can also click an image on the page.
3. Every image with a check mark will be saved. Click the check mark of an image you do not want.
4. Click **Format** in the toolbar and choose the kind of the files; PNG keeps the images exactly.
5. In **Output files** at the right check the folder and the names. An empty field **Folder** means the folder of the document; **Browse…** chooses another one.
6. Click **Export Images**. The files are written at once, in the order of the list.
7. The dialog says how many files were written and why some images were left out. **Open Folder** shows the files.

### Save or copy only one image

- To use an image in another program, select it and click **Copy Image**. Then paste it there with **Ctrl+V**.
- To save only one image or a few, click **Exclude all**, then click the place of the check mark of the images you want. **Export Images** saves only these.

### Choose the images

- **Pages** in the toolbar limits the list to **All pages**, the **Current page** or a **Page range** such as `1-12, 17, 24-`. Type the range and click **Apply**.
- **Include all** and **Exclude all** check or uncheck all images of these pages.
- **Ctrl** and **Shift** select more images in the list, **Ctrl+A** all of them; **Space** leaves the selected ones out or puts them back.
- **All** and **To export** above the list show all images, or only those that will be saved.

### Which images are in the list

- All pictures placed on the pages, also very small ones and those of hidden layers. An image that is only in a layer hidden now is marked **hidden layer**; it is saved too unless you leave it out.
- An image used on more pages is in the list once.
- *identical to Image …* marks an image that is stored in the file twice. It is saved once.
- *an image mask is not exported* marks a stencil: it has no picture of its own, the color of the page paints through it.

Not in the list: letters of fonts that are drawn as pictures, stamps and other annotations, and the masks of other images. Drawings made of lines and shapes are not images either – save the whole page by [PDF to Images](/help/tool-convert-pdf-to-images).

### Format and options

| Setting | What it does |
| --- | --- |
| **Format** (toolbar) | **PNG** (default) and **TIFF** are exact, **JPEG** and **WebP** make small files with a small loss, **BMP** is for old programs. **More formats** lists every other format |
| **Options** (toolbar) | **Optimized write** makes a JPEG smaller, **Progressive scan write** lets it get sharper step by step while it loads. For JPEG only |
| **Compression**, **Quality** (section **Image** at the right) | 0 to 100, or **Default**. For JPEG and WebP a lower **Quality** makes smaller files with more visible damage. For the other formats leave **Default** |

An image keeps its size in pixels and it has the colors you see on the page. Its transparent parts stay transparent; JPEG and BMP know no transparency and get a white background.

### File names

**File name** is a pattern: `{source_base}_img_#` gives *Report_img_1*, *Report_img_2* and so on. The ending, for example *.png*, is added for you. The number is the number of the image in the list, so the numbers of the images you leave out are missing. **Name tokens** lists what you can put in and inserts it by a click:

| In the name | Is replaced by |
| --- | --- |
| `#` | The number of the image in the list; `##` writes it with a zero in front (01, 02) |
| `@` | The number of the first page with the image |
| `{source_base}` | The name of the document without its ending |
| `{date}` | The date of today, for example 2027-03-15 |

**Existing files** says what to do when a file of the same name is in the folder: **Ask**, **Overwrite**, **Skip** or **Rename**, see [Tools that write more files](/help/tools#tools-that-write-more-files).

### When something does not work

| What you see | What to do |
| --- | --- |
| *No images on the chosen pages* | The pages contain only text and drawings. **Search All Pages** looks in the whole document |
| *Every file would be named …* or *… files would have the same name as another file* | Add `#` to **File name** |
| **Export Images** is gray | No image has a check mark, or the names are not right – the reason is above **Output files** |
| *Extract Images finished with errors* | The dialog lists the images that were not saved and why: the image cannot be read, it is too large for the format (WebP holds at most 16,383 pixels on a side), the disk is full, or another program uses the file. **Retry … Files** tries only these again, **Choose Folder…** writes them into another folder |
| A picture comes out in many strips or pieces | The program that made the PDF stored it so. Save the whole page by [PDF to Images](/help/tool-convert-pdf-to-images) |
| A question for the owner password | The author does not allow copying the content, see [When a tool refuses the document](/help/tools#when-a-tool-refuses-the-document) |

**Stop** ends the export; the files written before stay whole, and **Delete Written Files** in the dialog removes them again.

### Command line

PdfTool exports the images by the same tool; its pattern uses `%` for the number of the image:

```
pdftool fetch-images input.pdf --image-output-dir out --image-template-fn "Image_%"
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
