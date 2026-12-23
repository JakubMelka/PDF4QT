---
title: Prepare Scanned Pages
category: tools
order: 27
summary: straighten, split and crop scanned pages
keywords: prepare scans, prepare scanned pages, deskew, straighten, skew, skewed scan, split spread, two-page spread, book scan, gutter, spine, crop scan, clean up scan
related: /tools/pages.prepare-scans, /help/tool-convert-ocr, /help/tools
---
Prepare Scanned Pages straightens skewed pages, splits the two-page spreads of a scanned book and cuts off dark or empty borders. The pictures are not encoded again, so they lose no quality. Run it before the text recognition: straight pages are read better.

### Step by step

1. Check the pages in the left panel.
2. Press **Detect on checked**. The tool measures the skew, the content and the spine of the pages.
3. Go through the pages and change what does not fit: the angle, the split line, the crop. **Copy to checked** gives the settings of one page to all checked pages.
4. The result view shows the pages as they will be written.
5. Press **Prepare Pages** and choose what to do with the result. After the result is kept in the tab, Undo of the document returns the original pages in one step.

The settings of the pages belong to the open tool. When you close it with changes that were not written, it asks first.

### Detection

- A detected skew is applied by itself only on a scanned page, when the detection is sure enough and the angle is not smaller than **Ignore angles below**, 0.10° at first.
- A split is never chosen by itself. When you choose one, the split line starts at the detected spine, or in the middle of the page when no spine was found.
- A value you have changed is never overwritten by a new detection. **Reset page** returns the page to the detected values.
- A page larger than about 116 × 116 inches is not detected; you can still set its values by hand.
- **Stop** ends the detection and keeps the values detected so far.

### Deskew, split and crop

- **Straighten the page** turns the page by at most 10° in either direction. **Use detected** takes the measured angle. The keys `[` and `]` turn the page by 0.05°, with Shift by 0.5°; the grid over the page helps to judge the lines.
- **Split** makes two pages of one: side by side or one above another. **Position** is the split line, which you can also drag on the page. **Gutter** is the width of the band at the line that is left out of both pages, 0 to 200 mm. **Order** says which half comes first.
- **Crop** is off at first. **Automatic to content** cuts to the detected content, **Manual** to the rectangle you drag on the page, **Same size on all pages** gives all pages one size, for odd and even pages separately if you want. **Margin** is the free space around the content, 5 mm at first.
- A split page cannot be cropped by hand.
- The arrows move a manual crop by 1 pt, with Shift they change its size. Undo takes back at most 100 steps.

### The table

The table view lists all pages with the detected and the applied skew, the split, the crop and the warnings. Click a column to sort by it; F2 changes the applied skew of a page. With the keyboard, Ctrl+Left and Ctrl+Right choose the column to sort by, Ctrl+Up and Ctrl+Down the order. The filter of the left panel shows only the pages with changes, with a skew above a threshold or with warnings.

### Pages with a text layer

A text layer written by PDF4QT would not fit a changed page. When pages to change have one, the tool asks:

- **Remove the Text Layer and Continue** changes the pages without their layer. Recognize them again afterwards.
- **Skip These Pages** leaves them as they are.

### Signed and protected documents

- The change of the pages invalidates the signatures of a signed document.
- The result of a certified document can only be saved as a copy, which loses the certification.
- The document must allow changes; a split also needs the permission to assemble pages. Without it the tool asks for the owner password.

### What the tool does not do

- A crop does not delete anything: the text outside of the cropped area stays in the file and search still finds it. To remove content, use [Redact Content](/help/tool-protect-redact).
- Annotations are not turned with a straightened page.
- A page of a tagged document is not split, and a page whose content is damaged is not straightened. The warnings say so.
- Bookmarks and links to a split page lead to its first half. The page labels are numbered again.
- It does not remove noise and does not correct the perspective of a photograph. [Recognize Text](/help/tool-convert-ocr) can do both on its working image.
- It is not available to AI assistants.
