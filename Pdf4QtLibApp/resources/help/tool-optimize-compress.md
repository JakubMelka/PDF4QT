---
title: Compress
category: tools
order: 29
summary: Make a PDF smaller in one step.
keywords: compress, shrink, smaller, reduce size, make a pdf smaller, make the file smaller, file too large, too big for e-mail, attachment, upload limit, optimize, file size, jpeg, dpi, downsample, preset, before and after
related: /tools/optimize.compress, /help/tool-optimize-images, /help/tool-optimize-structure, /help/tool-optimize-bitonal, /help/tools
---
Compress makes a PDF smaller in one step, for example to send it by e-mail. You do not have to understand image compression or the inner structure of a PDF: pick a preset, look at the measured result and click **Compress**.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Compress**. Or press **Ctrl+K**, type *compress* and choose the document on the page of the tool.
2. The tool opens with the preset **Balanced** or with the one you used last, and measures the result at once. **Result** at the right shows the size before and after, for example *18.2 MB → 4.1 MB*, and the saving in percent.
3. Too large still? Choose **Smaller file** in the toolbar. Do the pictures look bad? Choose **Best quality**. Every change is measured again.
4. Check the pages. The blue line in the middle divides the page: left of it is the page **BEFORE**, right of it the page **AFTER** the compression. Drag the round handle of the line over a picture to compare it. Zoom in and go to other pages as usual.
5. Click **Compress**. The dialog shows the new size. **Save as a copy** is recommended: it writes a new file with `_compressed` at the end of its name and your original stays as it is. **Keep in this tab** and **Overwrite the original file** are the other choices, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result).

Nothing is written before the last step. **Cancel** or **Esc** leaves the tool and the document stays as it was.

### Presets

| Preset | Images | Structure | Typical use |
| --- | --- | --- | --- |
| Smaller file | Reduced to 110 dpi (enough for the screen), JPEG quality 60 | Full clean-up | E-mail attachments, upload limits |
| Balanced | Reduced to 200 dpi, JPEG quality 80; usually no visible difference | Full clean-up | Default for most documents |
| Best quality | Kept as they are | Full clean-up (lossless) | Print, archiving |
| Custom… | Your settings in the Custom panel | Your settings in the Custom panel | When a preset is not enough |

*dpi* is the number of image points per inch of the page: more points mean sharper pictures and a larger file. An image that already has fewer points than the preset asks for is not enlarged.

### The Custom panel

Click **Custom…** in the toolbar to open the panel. Click outside of it to close it; click **Custom…** again to change the values.

| Setting | What it does | Default |
| --- | --- | --- |
| **Downsample to** | The resolution of the images: 72, 96, 110, 150, 200 or 300 dpi. 110 is enough for the screen, 300 is print quality | 150 dpi |
| **JPEG quality** | 1 to 100. A lower number makes a smaller file and photos with more visible damage | 75 |
| **Prefer quality** / **Minimum size** | **Prefer quality** leaves an image alone when its resolution is only slightly above the chosen one, **Minimum size** reduces it too | Minimum size |
| **Keep original image if the new one is larger** | An image is replaced only when it gets smaller | On |
| **Preserve transparency** | Transparent parts of images stay transparent. Off: they become white | On |
| **Clean up and recompress the file structure** | The steps of [Optimize Structure](/help/tool-optimize-structure). They do not change the look of the pages | On |

### What the right panel shows

**What changes** lists the parts of the file with their size before and after: **Images**, **Fonts**, **Page content** and **Structure**. It tells you where the space is. If almost everything is in the images, a stronger preset helps; if it is in the fonts or in the page content, no preset can save much.

### When another tool is better

- [Convert to Black & White](/help/tool-optimize-bitonal) – scanned text on white paper. A page in pure black and white takes much less space than one in color or gray.
- [Optimize Images](/help/tool-optimize-images) – to choose the settings image by image, or to leave some images out.
- [Optimize Structure](/help/tool-optimize-structure) – to choose the steps of the clean-up.
- [Split](/help/tool-pages-split) – when the file must fit a limit and the pictures must stay sharp.

### What happens to the file

- Text, drawings, forms, annotations, the outline and the metadata stay as they are. Text stays searchable and sharp.
- The images of every layer are recompressed, also those of a layer that is hidden now. Small images written directly into the content of a page (inline images) and the images of annotations, such as stamps, stay as they are.
- CMYK and Lab images are converted to RGB when they are recompressed. For a file that goes to a print shop use **Best quality**.
- The file is written anew as a whole, so older versions stored in it are gone. **Fast Web View** (a file arranged for viewing while it downloads) is not kept.
- A declaration of PDF/A or PDF/UA (standards for archiving and accessibility) is removed, because the result is not checked against the standard. The dialog says so.
- A signed document can be saved only as a copy, and the signatures of the copy are not valid. Compress first, sign then.
- A document protected by a password stays protected by the same password.

### Keyboard and mouse

| Key or mouse | What it does |
| --- | --- |
| Drag the handle of the blue line | Moves the line between **BEFORE** and **AFTER** |
| Left, Right | Move the line when its handle has the keyboard focus; with Shift by one pixel |
| Home, End | Show the whole page after, or the whole page before the compression |

### When something does not work

| What you see | What to do |
| --- | --- |
| *File cannot be reduced with these settings* and a gray **Compress** | The result would not be smaller, for example because the file was compressed before. Click **Try Smaller file**, or look in **What changes** where the space is. Nothing is written |
| *Measuring…* takes long | A document with many images needs time. You can click **Compress** without waiting |
| *Not measured* | You stopped the job. Click **Compress**, or choose a preset to measure again |
| *Cannot be measured* | The reason is below the text, for example that the author of the document does not allow changes. See [When a tool refuses the document](/help/tools#when-a-tool-refuses-the-document) |
| The tool is gray for a document | The document is locked. Unlock it, or use **Edit a Copy** |

> [!NOTE] Little memory
> The tool works on several images at once. If the computer runs out of memory with a very large document, set [Multithreading strategy](/settings/advanced#multithreading-strategy) to Single thread: the tool is slower, but it holds one image at a time. The setting also slows down the drawing of pages until you change it back.

### Command line

The same optimization is available in PdfTool for scripts and batch jobs. The command overwrites its input file, so work on a copy:

```
pdftool optimize --opt-images input.pdf
pdftool optimize --opt-images --opt-images-color-dpi 150 --opt-images-gray-dpi 150 input.pdf
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
