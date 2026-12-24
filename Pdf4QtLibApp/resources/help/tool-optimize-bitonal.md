---
title: Convert to Black & White
category: tools
order: 33
summary: Turn a scan into pure black and white, and clean its blank pages.
keywords: black and white, black & white, bitonal, monochrome, 1-bit, b&w, scan cleanup, clean a scan, gray background, make a scan smaller, threshold, too dark, too light, inverted, negative, otsu, dithering, jbig2, ccitt, fax, blank pages, empty pages, create bitonal document
related: /tools/optimize.bitonal, /help/tool-convert-ocr, /help/tool-pages-prepare-scans, /help/tool-optimize-grayscale, /help/tools
---
Convert to Black & White turns a scan in color or gray into pure black and white (1 bit per pixel). The paper gets white, the text black, and the file much smaller. A fax machine, an archive or a court filing often asks for exactly that. It is not for photos; for shades of gray use [Convert Images to Grayscale](/help/tool-optimize-grayscale).

> [!WARNING] Converted pages become pictures
> By default each page is turned into one picture, so its text can no longer be selected or searched. For a scan nothing is lost. For a document with real text choose **Source: Images**, see [Whole pages or images](#whole-pages-or-images).

### Step by step

1. Open the scanned document, click **Tools** in its toolbar and choose **Convert to Black & White**. Or press **Ctrl+K**, type *black and white* and choose the document on the page of the tool.
2. The pages are in the left panel. Click one: the middle shows the **ORIGINAL** and beside it the **BITONAL** result. Click **100 %** to check that small letters are readable. **Show on page** shows the page of the document instead of the comparison; **Back to the Comparison** returns.
3. Are letters broken, or is the background full of black spots? Click **Method** in the toolbar and choose another method, see [Methods](#methods). The preview follows shortly after each change.
4. Look at more pages. Give the pages that need it another mode, for example **Leave unchanged** for a page with a photo, see [Different modes for some pages](#different-modes-for-some-pages).
5. **Summary** at the right counts the pages of each mode and estimates the size of the file.
6. Click **Convert**. In the dialog, **Save as a copy** is recommended: it writes a new file with `_bw` at the end of its name and your scan in color stays as it is. The other choices are explained in [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result).

To make the new document searchable, choose **Recognize Text (OCR)** under **Then continue with** in the same dialog.

### Whole pages or images

Click **Source** in the toolbar:

| Source | What is converted | Use it for |
| --- | --- | --- |
| **Whole pages** (default) | Every page is drawn into one picture and converted | Scans, also those stored in several layers (a background and a text layer) |
| **Images** | Each image on the pages is converted separately. Text and drawings stay as they are and remain selectable | Documents with real text and colored pictures |

**Resolution** in the same menu is used for whole pages only. It is estimated from the images of the document and is at least 300 dpi; you can set 24 to 600 dpi. 300 is right for normal text, 600 for very small print. A lower number makes a smaller file and rougher letters.

A change of the source forgets the modes you gave to the pages or images.

### Methods

| Method | How it decides what is black | When to choose it |
| --- | --- | --- |
| **Automatic (Otsu's 1D method)** (default) | It computes a limit for every page or image from its gray tones. The line below the preview shows the number | Clean, evenly lit scans |
| **User-defined threshold** | You set the limit in **Threshold (0-255)**: a darker pixel becomes black. A higher number makes more black, a lower one more white | When the automatic result is too light or too dark |
| **Adaptive thresholding** | It computes a limit for each part of the page | Shadows, yellowed paper, photos of pages |
| **Dithering (Floyd-Steinberg)** | It keeps the shades as patterns of dots. **Threshold (0-255)** (128 at first) is used too | Pages with photos |

### Different modes for some pages

1. Select pages (or images) in the left panel. **Ctrl** and **Shift** select more, **Ctrl** and a click on a selected page takes it out. With the keyboard, the arrows go to another page and **Space** selects it; **Shift+Space** selects all pages up to it, **Ctrl+Space** selects it too or takes it out.
2. Click **Mode** in the toolbar, or right-click the selection, and choose a mode. The page shows it as a label.

With nothing selected, the mode applies to the whole document.

| Mode | Result |
| --- | --- |
| **Convert using the selected method** | The page becomes black and white |
| **Convert using the selected method, inverted** | The same, then black and white are swapped – for a negative scan with white letters |
| **Leave unchanged** | The page is not touched at all |
| **Fill with black** / **Fill with white** | The page is replaced by a black or a white area |

In the list of images, **Ctrl+A** selects all of them and **Space** switches the selected images between converted and unchanged. The list shows the largest image first; **Sort** changes it.

### Clean blank pages

Click **Blank pages**. The tool examines the pages that will be converted and finds the scans of an empty sheet: dust, the texture of the paper and the shadow of an edge are not content, a page number or a single printed line is. Then it asks: **Replace with white fill** makes the found pages perfectly white, **No** changes nothing. While it works, the button is **Stop** with the count of the examined pages.

The pages stay in the document. To take them out, use [Remove Pages](/help/tool-pages-remove). **Blank pages** works with the source **Whole pages** only.

### Compression

**Compression** in the toolbar sets how the black and white images are stored: **Flate**, **RunLength**, **CCITT Group 4** (the format of fax machines) or **JBIG2**. All of them are lossless. **Automatic (smallest result)** tries all of them for every image and keeps the smallest; choose another one only when somebody asks for it.

### The preview

- **Fit** shows the whole page, **100 %** its real pixels; a double click switches between them.
- At 100 % drag the picture, turn the wheel (with **Shift** sideways) or press the arrow keys to see another part. With **Sync zoom** both pictures move together.

### What happens to the document

- **Whole pages**: the text of a converted page cannot be selected or searched any more, its tags (the description for screen readers) are removed, its layers are merged, and a text layer made by Recognize Text is gone. Annotations and form fields stay. [Recognize Text](/help/tool-convert-ocr) brings the text back.
- **Images**: images of all layers are converted. Inline images (*inline · kept*), images that an annotation uses (*in an annotation · kept*) and images that only cut out or mask others (*bitonal*) are kept as they are.
- A signed document can be saved only as a copy, and the signatures of the copy are not valid.
- A declaration of PDF/A or PDF/UA (standards for archiving and accessibility) is removed, because the result is not checked against the standard.
- After you save over the original file, the colors cannot be brought back. Keep the original scan.

### When something does not work

| What you see | What to do |
| --- | --- |
| *… items could not be converted and they are left unchanged. Do you want to use the partially converted document?* | The question names the pages and the reason. **Use partial document** goes on to the dialog of the result, these pages stay in color; **No, discard** throws the result away |
| *Rendering issues* in the dialog | Some pages may not look exactly right. Check them before you delete the original |
| *Page … would be … px wide – lower the resolution.* | The page is too large: a picture may have at most 32,767 pixels on a side and 2 GB. Set a lower **Resolution** |
| *The document has no images, which can be converted.* | Choose **Whole pages** in **Source** |
| *Every page is left unchanged – nothing is converted.* | All pages have the mode **Leave unchanged**. Give some of them another one |
| **Convert** is gray | The search for blank pages is running, or the document has no image that can be converted |

### Command line

The same conversion is available in PdfTool:

```
pdftool bitonal input.pdf output.pdf
pdftool bitonal --bitonal-source images --bitonal-method manual --bitonal-threshold 140 input.pdf output.pdf
pdftool bitonal --bitonal-detect-blank --bitonal-compression jbig2 input.pdf output.pdf
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
