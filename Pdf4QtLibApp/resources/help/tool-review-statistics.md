---
title: Document Statistics
category: tools
order: 80
summary: See what takes up the space in the file.
keywords: statistics, object statistics, space usage, audit space, file size, file too big, object count, size breakdown, why so big, large pdf, what makes the pdf big
related: /tools/review.statistics, /tools/review.object-inspector, /tools/optimize.compress, /help/tools
---
Document Statistics shows what takes up the space in a PDF file: images, fonts, the drawing of the pages and so on. Use it when a file is bigger than you expect, to decide how to make it smaller. Nothing in the document changes.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Document Statistics**. Or press **Ctrl+K**, type *statistics* and choose the document on the page of the tool. The statistics are computed at once.
2. Look at the colored bar and the table in the middle. The first row takes the most space.
3. Click a row, or move by the arrow keys (**Home** and **End** go to the first and the last row), to see its details at the right: the share, the count, the size and the average size.
4. Choose what to do, see the next table.
5. Click **Close**.

### What to do with a big file

| The most space is in | What it is | What helps |
| --- | --- | --- |
| **Image** | Photos and scans. The usual cause of a big file | [Compress](/help/tool-optimize-compress), or [Optimize Images](/help/tool-optimize-images) with your own settings |
| **Font** | The fonts embedded in the file, so the text looks the same everywhere | Little can be saved. [Optimize Structure](/help/tool-optimize-structure) keeps identical fonts only once |
| **Content Stream** | The drawing of the pages: texts, lines, shapes. Large in maps and technical drawings | [Optimize Structure](/help/tool-optimize-structure) can pack it better |
| **Other** | Everything without its own row, also leftovers of earlier edits | [Optimize Structure](/help/tool-optimize-structure) |
| **File Structure** | The inner tables of the file | [Optimize Structure](/help/tool-optimize-structure) |

The other rows are usually small: **Page**, **Annotation** (comments, links, form fields), **Form** (reusable pieces of drawing, not forms to fill in), **Pattern**, **Shading** (color gradients), **Color Space**, **Graphic State** and **Action** (what a link or a button does). Only the kinds the document has are listed.

### The two tables

The first button of the toolbar chooses the table:

- **By Function** – every object belongs to what it is used for. **Share (%)** is its part of the size of all objects in bytes.
- **By Object Type** – every value is counted by its PDF type (dictionary, stream, integer, …). **Share (%)** is its part of the number of all values. This table is for developers; it has no sizes.

**File** at the left has the **File size**, the **Pages**, the **PDF version** and the number of **Objects**. *Repaired when opened* means that the file is damaged and PDF4QT had to repair it.

The numbers describe the document as it is open now, with your unsaved changes. After a change they are computed again after a moment.

> [!NOTE] Why the sum is not the file size
> The table adds up the objects themselves. The file also has inner tables, and objects can be packed together in it. So the sum is near the size of the file, but not equal to it.

### Export

**Export** in the toolbar writes the numbers into a file:

| Format | What is in it |
| --- | --- |
| **CSV Table…** | The table shown now, for a spreadsheet (separated by semicolons, UTF-8) |
| **Text…** | Both tables as plain text |
| **HTML…** | Both tables for a web browser |
| **XML…** | Both tables for other programs |

Enter the file name, choose the folder by **Browse…** and click **Save File**.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Analyzing the document…* | A large document takes a moment, wait |
| *Save the document first* instead of the file size | The document has unsaved changes, so the size of the new file is not known yet. Save it (Ctrl+S) |
| *The statistics could not be computed* | The message says why; the document is probably damaged |

A locked document and a document with restrictions have statistics too. To look at a single object use the [Object Inspector](/help/tool-review-object-inspector).

### Command line

`pdftool statistics input.pdf` writes the same statistics.

### Assistants

An AI assistant can read the statistics and save them, see [What assistants can do](/help/ai-tools).
