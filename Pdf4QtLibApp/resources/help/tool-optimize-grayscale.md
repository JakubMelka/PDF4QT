---
title: Convert Images to Grayscale
category: tools
order: 32
summary: Convert the color images of a document to gray.
keywords: grayscale, gray, shades of gray, black and white photos, convert images, color images, remove color, save ink, monochrome, desaturate, devicegray
related: /tools/optimize.grayscale, /help/tool-optimize-bitonal, /help/tool-optimize-images, /help/color-modes, /help/tools
---
Convert Images to Grayscale turns the color images of a PDF into shades of gray, for example to save ink or space. Only the images change: colored text, drawings and annotations keep their colors.

Three things look similar and are different:

- To see a document in gray without changing it, use [View › Page colors › Grayscale](/help/color-modes).
- To print everything in gray, choose **Color: Grayscale** in the [print dialog](/help/save-and-print#print).
- To turn a scan of text into pure black and white, use [Convert to Black & White](/help/tool-optimize-bitonal).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Convert Images to Grayscale**. Or press **Ctrl+K**, type *grayscale* and choose the document on the page of the tool.
2. The left panel lists all images of the document, the largest first. The color ones will be converted; the others are dimmed and marked *already gray* or *bitonal* (black and white).
3. Click an image to see it **BEFORE** and **AFTER** in the middle. **Summary** at the right shows the number of the color images and their size before and after.
4. Should an image stay in color, for example a logo? Select it and click **Exclude**.
5. Click **Convert to Grayscale**. The dialog says how many images were converted, excluded and skipped. Choose what to do with the result, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result).

The defaults keep the resolution and a good quality of the images, so you do not have to set anything.

### The list of the images

- **All**, **Color** and **Excluded** show all images, the color images, or those you excluded. **Sort** orders them by **Page order**, **Largest** or **Smallest**.
- **Ctrl** or **Shift** selects more images, **Ctrl+A** selects all.
- **Exclude**, the key **Space**, or the box **Convert this image** under **Selected image** leaves the selected images in color; the same again converts them.
- **Fit** and **100 %** above the picture change its size; a double click switches between them. **Show on page** shows the page of the document instead of the comparison; **Back to the Comparison** returns.

An image counts as a color image when the file stores it in colors, even if it looks gray. It is converted too – it only gets smaller.

Two kinds of images always keep their colors: *inline · kept* (a small image written directly into the content of a page) and *in an annotation · kept* (an image that a stamp or another annotation uses).

### Settings

Change these only when the size of the file matters. They are the same as in [Optimize Images](/help/tool-optimize-images).

| Setting | What it does | Default |
| --- | --- | --- |
| **Algorithm** | How the gray images are compressed: **Auto**, **Flate** and **RunLength** (lossless), **JPEG** (photos), **JPEG 2000** | Auto |
| **Target DPI** | Images with a higher resolution are reduced to it; 0 keeps the resolution. At most 2400 | 0 |
| **Resample** | Filter for reducing the image. Choose Automatic, Area, Bicubic or Lanczos. | Automatic |
| **JPEG quality** | 0 to 100. A lower number makes a smaller file and more visible damage | 85 |
| **JPEG 2000 rate** | 0 is lossless; a higher rate compresses more | 0 |
| **PNG predictor** | Makes most images stored by Flate smaller | On |
| **Goal** (toolbar) | **Prefer quality** or **Minimum size** – the second one also reduces images whose resolution is only slightly above **Target DPI** | Prefer quality |
| **Options** (toolbar) | **Keep original if larger**: the smallest gray encoding is used; the color images are converted in any case. **Preserve transparency**: transparent parts stay transparent | Both on |

### What happens to the file

- The images of all layers are converted. The images of annotations and of fonts are not.
- Spot colors (special inks of a print shop) in an image are converted to gray too, and the dialog counts such images.
- A declaration of PDF/A or PDF/UA (standards for archiving and accessibility) is removed, because the result is not checked against the standard. The dialog says so.
- A signed document can be saved only as a copy, and the signatures of the copy are not valid.
- After you save over the original file, the colors cannot be brought back. Keep the original, or save a copy.

### When something does not work

| What you see | What to do |
| --- | --- |
| *The document has no color images to convert.* | All images are gray or black and white already. The colors you see belong to text or drawings, and this tool does not change them |
| *No color image is converted: the others are excluded or already gray.* | You excluded every color image. Select one and click **Exclude** to convert it |
| *Not measured* | You stopped the job. Click **Convert to Grayscale**, or change a setting to measure again |
| The dialog says *Problems* | Some images cannot be read. They stay as they were |

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
