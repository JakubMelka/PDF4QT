---
title: Prepare Scanned Pages
category: tools
order: 27
summary: Straighten, split and crop scanned pages.
keywords: prepare scans, prepare scanned pages, deskew, straighten, skew, skewed scan, split spread, two-page spread, book scan, gutter, spine, crop scan, clean up scan, black border, dark edge, crooked page, double page, two pages on one sheet, separate pages of a book
related: /tools/pages.prepare-scans, /help/tool-convert-ocr, /help/tools
---
Prepare Scanned Pages straightens skewed pages, splits the two-page spreads of a scanned book and cuts off dark or empty borders. The pictures are not encoded again, so they lose no quality. Run it before the [text recognition](/help/tool-convert-ocr): straight pages are read better. To make a document of paper pages use [Scan to PDF](/help/tool-convert-scan), to turn pages by 90° [Rotate Pages](/help/tool-pages-rotate), to cut the margins of a document that is not a scan [Crop Pages](/help/tool-pages-crop).

### Step by step

1. Open the scanned document, click Tools in its toolbar and choose Prepare Scanned Pages. Or press Ctrl+K, type *prepare scans* and choose the document on the page of the tool. The pages are listed at the left, the page is in the middle, its settings are at the right.
2. Check the pages in the left panel. All pages are checked at first.
3. Click **Detect on checked** and choose **Checked pages**. The tool measures the skew, the content and the spine of the pages. Skewed scanned pages are now straightened; nothing is split or cropped yet.
4. When the pages are spreads of a book, choose **Two pages side by side** in **Split**, **Mode**. To cut off dark borders, choose **Automatic to content** in **Crop**, **Mode**.
5. Click **Copy to checked** and choose what the other checked pages take from this page: **Straightening**, **Split**, **Crop** or **All settings**. Each page keeps its own detected angle and split line, unless you have changed them on the page you copy from.
6. Click through the pages at the left and change what does not fit: the angle, the split line, the crop. The marks beside a page say what will be done with it.
7. Click the button **Result view** in the toolbar: it shows the pages as they will be written. Click it again to go back.
8. Click **Prepare Pages** (or press Ctrl+Enter) and choose what to do with the result, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). When you keep it in this tab, save the document by Ctrl+S; Undo of the document returns the original pages in one step.

The line at the bottom of the right panel counts the pages to be straightened, split and cropped, and says how many pages the document will have. The settings of the pages belong to the open tool. When you close it with changes that were not written, it asks first: **Keep Preparing** or **Discard Settings**.

### Frequent tasks

| What you want | What to do |
| --- | --- |
| Straighten all pages | Steps 1 to 3, then **Prepare Pages** |
| Straighten one page by eye | Show the page, turn on **Straighten the page** and press `[` or `]` until the lines are level. *Grid 10 mm* in the toolbar shows lines to compare with |
| Split a scanned book | Detect, choose **Two pages side by side** on one page, then **Copy to checked**, **Split** |
| Leave the cover whole | Show the cover, choose **None** in **Split**, **Mode** |
| Split a book read from right to left | Choose **Right page first** in **Order** |
| Cut off the shadow in the middle of a book | Set the **Gutter** to the width of the shadow |
| Give all pages the same size | Choose **Same size on all pages** in **Crop**, **Mode**, then **Copy to checked**, **Crop** |
| Begin again with one page | **Reset page**, **This page** |

### Detection

- **Detect on checked** offers **Checked pages** and **This page** (only the page shown).
- A detected skew is applied by itself only on a scanned page, when the detection is sure enough and the angle is not smaller than **Ignore angles below**, 0.10° at first.
- A split is never chosen by itself. When you choose one, the split line starts at the detected spine, or in the middle of the page when no spine was found.
- A value you have changed is never overwritten by a new detection. **Reset page** returns this page or the checked pages to the defaults and the detected values.
- A page larger than about 116 × 116 inches is not detected; you can still set its values by hand.
- **Stop** ends the detection and keeps the values detected so far.

### Deskew, split and crop

- **Straighten the page** turns the page by at most 10° in either direction. **Use detected** takes the measured angle. The keys `[` and `]` turn the page by 0.05°, with Shift by 0.5°; the grid over the page, switched on by *Grid 10 mm* in the toolbar, helps to judge the lines. The grid is only on the screen.
- **Split** makes two pages of one: side by side or one above another. **Position** is the split line, which you can also drag on the page (the orange line). **Gutter** is the width of the band at the line that is left out of both pages, 0 to 200 mm. **Order** says which half comes first.
- **Crop** is off at first. **Automatic to content** cuts to the detected content, **Manual** to the green rectangle you drag on the page by its handles, **Same size on all pages** gives all pages one size, for odd and even pages separately if you want. **Margin** is the free space around the content, 5 mm at first.
- A split page cannot be cropped by hand.
- The arrows move a manual crop by 1 pt, with Shift they change its size. Undo takes back at most 100 steps.
- On the page, `+` and `-` zoom in and out, `0` or `P` fits the page. In the list at the left, Space checks or unchecks the page.

### The table

**Table view** in the toolbar shows a table in place of the page; click the button again to return. It lists all pages with the detected and the applied skew, the split, the crop and the warnings. Click a column to sort by it; F2 changes the applied skew of a page. With the keyboard, Ctrl+Left and Ctrl+Right choose the column to sort by, Ctrl+Up and Ctrl+Down the order. The filter of the left panel shows only the pages with changes, with a skew above a threshold or with warnings.

### Pages with a text layer

A text layer written by PDF4QT would not fit a changed page. When pages to change have one, the tool asks before it writes:

- **Remove the Text Layer and Continue** changes the pages without their layer. Recognize them again afterwards.
- **Skip These Pages** leaves them as they are.

### Signed and protected documents

- A signed document stays signed: the change is added after the signed part of the file. The signatures do not cover the changed pages, and they then show that the document was changed after signing.
- A certified document can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved).
- The document must allow changes; a split also needs the permission to assemble pages. Without it the tool asks for the [owner password](/help/tools#the-document-does-not-allow-it).

### When something does not work

| What you see | What to do |
| --- | --- |
| **Prepare Pages** is gray, *No page would change* | Detect the pages, or change the settings of a page |
| *No page is checked* | Check the pages at the left; **All** checks every page |
| *No spine was detected* | The split line is in the middle of the page. Drag it, or type its **Position** |
| *Detected …, below the ignored angle* | The page is almost straight. Click **Use detected**, or lower **Ignore angles below** |
| **Use detected** is gray | The skew of this page is not known: detect it, or type the **Angle** |
| **Manual** crop cannot be chosen | The page is split. Choose another crop, or do not split the page |
| A page is straightened to the wrong side | Correct the **Angle**; a positive value is for lines that descend to the right |
| The other pages did not change after **Copy to checked** | Only the checked pages take the settings. The status bar says how many pages changed and how many kept their own values |
| The tool asks about a text layer | See [Pages with a text layer](#pages-with-a-text-layer) |

### What the tool does not do

- A crop does not delete anything: the text outside of the cropped area stays in the file and search still finds it. To remove content, use [Redact Content](/help/tool-protect-redact).
- Annotations are not turned with a straightened page.
- A page of a tagged document is not split, and a page whose content is damaged is not straightened. The warnings say so.
- Bookmarks and links to a split page lead to its first half. The page labels are numbered again.
- It does not remove noise and does not correct the perspective of a photograph. [Recognize Text](/help/tool-convert-ocr) can do both on its working image.
- It is not available to AI assistants.
