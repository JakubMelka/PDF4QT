---
title: Optimize Images
category: tools
order: 31
summary: Recompress the images of a document with your own settings, image by image.
keywords: optimize images, images, pictures, photos, recompress, downsample, reduce resolution, dpi, jpeg quality, jpeg, jpeg 2000, jbig2, ccitt, bitonal, grayscale, override, exclude, keep one image, image size, which images are large
related: /tools/optimize.images, /help/tool-optimize-compress, /help/tool-optimize-grayscale, /help/tool-optimize-bitonal, /help/tools
---
Optimize Images recompresses the images of a PDF to make the file smaller. [Compress](/help/tool-optimize-compress) does the same with a preset and is the right start for most files; use Optimize Images when you want to see every image and choose the encoding, the resolution and the colors yourself – for all images at once or for each image on its own.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Optimize Images**. Or press **Ctrl+K**, type *optimize images* and choose the document on the page of the tool.
2. The left panel lists the images, the largest first. The tool measures the result at once: a row changes, for example, to *1.2 MB → 310 KB*, and **Summary** at the right shows the size of all images before and after.
3. Click an image. The middle shows it **BEFORE** and **AFTER**; the line below says how much it shrinks and whether its resolution changes. **Show on page** above the picture shows the page of the document instead; **Back to the Comparison** returns.
4. Change the settings if you need to: **Target DPI** and **JPEG quality** in the **Settings editor** at the right have the largest effect. Every change is measured again.
5. Is one image damaged too much? Select it and click **Exclude** to leave it as it is, or **Override** to give it its own settings.
6. Click **Optimize Images**. The dialog shows the size of the images before and after. Choose what to do with the result, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result).

### The list of the images

"Image 1" is the first image drawn in the document, "Image 2" the next one. A row shows the pixels, the lowest resolution at which the image is drawn on a page, its color space, its compression and its size.

- **Sort** orders the list by **Page order**, **Largest** or **Smallest**.
- **All**, **Overrides** and **Excluded** show all images, those with their own settings, or those you excluded.
- Hold **Ctrl** or **Shift** to select more images, **Ctrl+A** selects all.

A row can carry a label:

| Label | Meaning |
| --- | --- |
| override | The image has its own settings |
| will keep original | A new encoding would not be smaller, so the image stays as it is |
| excluded | You excluded the image, it stays as it is |
| inline · kept | The image is a part of the content of the page (an inline image). It is never changed |
| in an annotation · kept | An annotation (a stamp, a signature field) uses the image. It is never changed |
| cannot be read, too large | The image cannot be decoded. It stays as it is and the result counts it as a problem |

### The menus of the toolbar

| Menu | Choices |
| --- | --- |
| **Mode** | **Auto** (default): the tool looks at each image and picks a suitable compression – JPEG for photos, a lossless one for drawings, JBIG2 for black and white. **Custom**: only your settings decide; the algorithm **Auto** then means JPEG for color and gray images and JBIG2 for black and white ones |
| **Color** | **Auto** (default): the image stays in color, a gray one is stored as gray and a purely black and white one with 1 bit. **Preserve** keeps the kind of colors the image has in the file. **Color (RGB)**, **Grayscale** and **Bitonal** (black and white) convert the images |
| **Goal** | **Prefer quality** (default) reduces an image only when its resolution is more than 15 % above the target. **Minimum size** reduces every image above the target |
| **Options** | **Keep original if larger** (on): an image is replaced only when it gets smaller. **Preserve transparency** (on): transparent parts stay transparent; off, they become white |

### The Settings editor

The buttons **Color**, **Grayscale** and **Bitonal** switch between three groups of settings; each image uses the group of the colors it is written in. The label **Global defaults** says that you edit the settings of all images, **Override** that you edit only the selected ones.

| Setting | What it does | Default |
| --- | --- | --- |
| **Algorithm** | **Auto**; **Flate** and **RunLength** are lossless; **JPEG** is for photos; **JPEG 2000** can be both. Bitonal images have **CCITT G4** and **JBIG2** instead of the JPEG ones | Auto |
| **Target DPI** | Images with a higher resolution are reduced to it; 0 keeps the resolution. 110 is enough for the screen, 300 is print quality. At most 2400 | 150, Bitonal 300 |
| **Resample** | **Automatic** chooses Lanczos3 for reduction and Catmull-Rom for enlargement. Other choices are **Area**, **Bicubic** and **Lanczos**. | Automatic |
| **JPEG quality** | 0 to 100. A lower number makes a smaller file and more visible damage | 85 |
| **JPEG 2000 rate** | 0 is lossless; a higher rate (up to 1000) compresses more | 0 |
| **PNG predictor** | Makes most images stored by Flate smaller | On |
| **Threshold** | Bitonal only: pixels darker than this number (0 to 255) become black. **Auto** picks it from the image | Auto |

### Give one image its own settings

1. Select the image, or more of them, in the list.
2. Click **Override** in the toolbar, or check **Override settings for this image** under **Selected image**. The row gets the label *override*.
3. Change the settings. The **Settings editor** and the menus **Mode**, **Color**, **Goal** and **Options** now belong to the selected images only. What you do not change follows the settings of all images.
4. Click **Override** again to return to the common settings.

### Leave an image as it is

Select it and click **Exclude**, press **Space**, or uncheck **Enable compression** under **Selected image**. The same again brings it back.

### Look at an image closely

**Fit** shows the whole image, **100 %** its real pixels; a double click on the image switches between them. At 100 % drag a large image, turn the wheel (with **Shift** sideways) or press the arrow keys to see another part; both pictures move together.

### What happens to the file

- The images of all layers are optimized, also those of layers that are switched off.
- An image used on more pages is stored and optimized once, for the largest size in which it is drawn.
- Inline images, images in fonts and images of annotations (stamps, signature fields) are never changed. Text and drawings stay as they are.
- A declaration of PDF/A or PDF/UA (standards for archiving and accessibility) is removed, because the result is not checked against the standard. The dialog says so.
- A signed document can be saved only as a copy, and the signatures of the copy are not valid.
- The tool remembers your settings for the next time; overrides and exclusions belong to this document and are forgotten when the tool closes.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Images cannot be reduced with these settings* and a gray **Optimize Images** | No image gets smaller. Choose a lower **Target DPI**, another algorithm or **Minimum size** |
| *The document has no images.* | There is nothing to optimize. Try [Optimize Structure](/help/tool-optimize-structure) |
| *Not measured* | You stopped the job. Click **Optimize Images**, or change a setting to measure again |
| **Exclude** and **Override** are gray | No image is selected, or the selected ones are never changed (*inline · kept*, *in an annotation · kept*) |
| The dialog says *Problems* | So many images could not be read. They stay as they were |

### Command line

PdfTool optimizes the images with the same settings for the whole file. The command overwrites its input file, so work on a copy:

```
pdftool optimize --opt-images input.pdf
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
