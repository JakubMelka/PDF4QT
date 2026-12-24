---
title: Ink Coverage
category: tools
order: 85
summary: How much of every ink the pages use.
keywords: ink coverage, ink usage, ink consumption, toner, tac, tic, total area coverage, total ink, cmyk coverage, print cost, price of printing, inks, spot color, prepress
related: /tools/review.ink-coverage, /tools/review.output-preview, /tools/review.soft-proof, /help/tools
---
Ink Coverage measures how much of every ink the pages need when they are printed: cyan, magenta, yellow, black and every special (spot) color. Use it to estimate the cost of a print or to find pages with too much ink. Nothing in the document changes.

To see on the page where the ink is, use [Output Preview](/help/tool-review-output-preview).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Ink Coverage**. Or press **Ctrl+K**, type *ink* and choose the document on the page of the tool.
2. Choose the pages at the left: all of them, or for example only a range. See [Choose pages](/help/tools#choose-pages).
3. Click **Calculate Coverage**. The finished pages appear in the table while the others are still being measured.
4. Read the table: one row per page, two columns per ink. The row **Total** and the panel **Total per ink** at the right have the sums.
5. To use the numbers elsewhere, click **Export** and choose **CSV Table…** (for a spreadsheet such as Excel or LibreOffice Calc), **Text…**, **HTML…** or **XML…**. Enter the file name and click **Save File**.
6. **Close** returns to the document. The table is not kept, so export it first when you need it later.

### What the numbers mean

| Value | What it says |
| --- | --- |
| **mm²** | The area of the ink, weighted by how strong it is: 10 mm² printed with 50 % of an ink count as 5 mm². It is measured over the whole page |
| **%** | The part of the page the ink covers. 100 % would be a page full of this ink. Only the area inside the trim box counts – the size of the finished page after it is cut –, or inside the crop box (the visible page) when the document has no trim box |
| **Total** | The sum of the areas of all measured pages. Its % is the share of the ink on all these pages together |
| **Peak coverage** | The highest sum of all inks at one single point, and the page where it is. Four inks printed over each other at full strength give 400 % |

**Peak coverage** matters for the print shop: too much ink at one place does not dry and smears. Ask the print shop for its limit (often called *TAC* or *total area coverage*). To see the places over the limit, use the mode **Coverage Warning** of [Output Preview](/help/tool-review-output-preview).

A normal page of black text has only a few percent of black and nothing else. If such a page has cyan, magenta and yellow too, its black text is mixed from four inks – that is more expensive and often a mistake.

### What is measured

- The four **process inks** (cyan, magenta, yellow and black, the inks of ordinary color printing) and every **spot ink** of the chosen pages – a ready-mixed color with a name of its own, for example for a logo. At most 26 spot inks have their own columns; the others are converted to the process inks. **Not measured** in **Summary** says how many, and a notice names them.
- Colors that are not made of inks, such as the RGB colors of photos, are converted to the process inks first, with the profiles of [Color management](/help/color-management).
- The page as it is printed: the annotations that are printed, and the layers that are visible in print.

### Stop, and calculate again

**Stop** (or Esc) ends the calculation, the table keeps the pages finished so far. **Calculate Again** always starts from the beginning.

When you change the document or the choice of the pages, the tool says that the table is out of date. **Calculate Again** is gray until then, because the result would be the same.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Calculate Coverage** is gray, *Fix the page selection first* | The range at the left has a page the document does not have, or no page is left. Correct it or choose **All** |
| *Page … was rendered with errors* | A part of the page is damaged. The page is measured and is in the totals, but its values may differ from the print |
| *Page … cannot be rendered* | The page is too damaged to be measured. It is left out of the totals |
| The numbers differ from those of another program | Another program may measure another area of the page or use another color profile. Compare the profile of the inks in [Color management](/help/color-management) |

A locked document and a document with restrictions can be measured too.

### Command line

`pdftool ink-coverage input.pdf` writes the same table.

### Assistants

An AI assistant can measure the inks and save the table, see [What assistants can do](/help/ai-tools).
