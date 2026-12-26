---
title: Set Page Boxes
category: tools
order: 26
summary: Set the media, crop, bleed, trim and art box of pages for a print shop.
keywords: page boxes, media box, crop box, bleed box, trim box, art box, bleed, add bleed, 3 mm bleed, trim marks, print shop, prepress, printing house
related: /tools/pages.boxes, /tools/pages.crop, /tools/pages.resize, /help/tools
---
Set Page Boxes prepares a document for a print shop: it writes the page boxes, which tell the printer how large the sheet is, where the page is cut and how far the pictures reach over the cut. The content of the pages is not changed. If you only want to cut the margins you see, use [Crop Pages](/help/tool-pages-crop); to change the paper size, use [Resize Pages](/help/tool-pages-resize).

### The boxes

| Box | What it says | Color in the preview |
| --- | --- | --- |
| **Media box** | The whole sheet of paper | gray |
| **Crop box** | What viewers show and print | blue, dashed |
| **Bleed box** | The finished page and the strip around it that is cut off, so that a picture reaches the edge without a white line | red |
| **Trim box** | The finished page after cutting | green |
| **Art box** | The part with the meaningful content; rarely used | violet, dashed |

A page that does not define its bleed, trim or art box uses its crop box for them; the tool shows *not set*.

### Step by step

The example gives the pages a bleed of 3 mm around the trim box. The tool has these settings when you use it for the first time.

1. Open the document, click **Tools** in its toolbar and choose **Set Page Boxes**. Or press **Ctrl+K**, type *page boxes* and choose the document on the page of the tool. The middle shows one page with its boxes as colored lines; the thumbnails on the left choose the page you see.
2. Check **Pages** on the left. The tool starts with **All** pages, or with the pages selected in **Thumbnails** when you selected two or more (see [Choose pages](/help/tools#choose-pages)).
3. In **Based on** of the toolbar, choose the box from which you measure: **Trim box**.
4. In **Write to**, check the box you want to write: **Bleed box**. You can check more boxes; all of them get the same rectangle.
5. Type the distances in **New box = trim box +** on the right: 3 mm for **Left**, **Top**, **Right** and **Bottom**. A positive value makes the new box larger than the box you measure from, a negative value smaller.
6. Check the result: the thick line in the preview is the new box, and **Boxes of page …** shows its size after an arrow.
7. Click **Set Boxes on … Pages** (or press **Ctrl+Enter**). The document has not changed until now.
8. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**.

The sides are those you see on the screen, also when the page is turned. The button with the eye, **Show page boxes**, shows or hides the lines in the preview; it does not change the document.

### Frequent tasks

| Task | Settings |
| --- | --- |
| The whole sheet has the bleed around the page already; mark the finished page | **Based on: Media box**, **Write to: Trim box**, all sides **-3 mm** |
| Make a trim box the same as the visible page | **Based on: Crop box**, **Write to: Trim box**, all sides **0 mm** |
| Show the whole sheet in viewers | **Based on: Media box**, **Write to: Crop box**, all sides **0 mm** |
| Make the sheet large enough for the bleed (the pages have a trim box) | **Based on: Trim box**, **Write to: Media box** and **Bleed box**, all sides **3 mm** |

> [!IMPORTANT] The tool does not add content
> A bleed box only says how far the pictures reach. If the pictures of the page end at the cut, the added strip is white – the bleed has to be made in the program where the page was designed.

### What happens to the file

- Only the boxes of the chosen pages change. Text, pictures, comments and form fields stay.
- A document declared as PDF/X (a standard for print shops) keeps the declaration. PDF/X needs a trim box or an art box on every page.
- A signed document stays signed: the change is saved after the signed part of the file. A certified document can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved).

### When something does not work

| What you see | What to do |
| --- | --- |
| *No box is selected* | Check at least one box in **Write to** |
| *The … box is larger than the media box* | You can confirm, but viewers and printers cut the box at the edge of the sheet. Check **Media box** in **Write to** too, or type smaller distances; the note says the largest value that fits |
| *The new box of page … would be smaller than 3 points or larger than 14,400 points* | Type other distances |
| *The boxes of the pages have these values already* | There is nothing to change |
| **Owner password for …** | The author does not allow changing the document. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
