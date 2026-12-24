---
title: Add Page Numbers
category: tools
order: 77
summary: Number the pages, or write the same text on every page.
keywords: same text on every page, company name, watermark, page numbers, insert page numbers, numbering, number pages, pagination, page x of y, roman numerals, footer number, folio, add page numbers, header, footer, skip cover, start at page, first number
related: /tools/edit.page-numbers, /tools/edit.content, /help/tools
---
Add Page Numbers writes a number on every selected page: a plain number, a text such as “Page 3 of 120” or a format of your own, in arabic or roman numerals or in letters, in the top or the bottom margin or in a box you draw. The numbers become a part of the content of the pages.

### Step by step

1. Open the document, click Tools in its toolbar and choose **Add Page Numbers**. Or press Ctrl+K, type *page numbers* and choose the document on the page of the tool. The pages to number are at the left, the page with the number is in the middle, the look of the number is at the right.
2. Choose the pages in **Pages to number** at the left: all, the current page, the pages selected in Thumbnails or a range such as `5-20`, narrowed by Even, Odd, Portrait or Landscape (see [Choose pages](/help/tools#choose-pages)). The selected pages are numbered in their order.
3. Type the **First number** below it: the first selected page gets it, the next selected page the number after it.
4. Choose the style (the first menu of the toolbar, for example *Arabic 1, 2, 3*) and the format (the second menu, for example *Page 1 of N*). The format menu offers **Number only**, **Number / total**, **Page number**, **Page number of total** and **Custom…**.
5. Click **Position…** in the toolbar and click a cell of the small page: the left edge, the middle or the right edge of the top or the bottom margin. Or choose **Draw on the page** there and click two corners of a box. You have to choose the position each time you open the tool; before that **Add Page Numbers** is gray.
6. The canvas now shows the box with the number of the first selected page. Drag the box to move it, drag a corner to change its size.
7. Choose the font, the size and the color in **Appearance** at the right. **Preview** shows the text of the first numbered page, **Summary** the pages, the numbers, the position and the size of the box.
8. Click **Add Page Numbers** (or press Ctrl+Enter). The result says how many pages got a number. Choose what to do with it: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). When you keep it in this tab, save the document by Ctrl+S; Undo of the document removes the numbers in one step.

Until you click **Add Page Numbers**, the document does not change: **Undo** and **Redo** in the toolbar of the tool take back your settings, **Cancel** leaves the tool. The next time the tool starts with the style, the format, the font and the other settings you used last; only the pages and the position are chosen again.

### Frequent tasks

| What you want | What to choose |
| --- | --- |
| Leave out the cover, page 2 gets the number 1 | Range `2-`, **First number** 1 |
| Leave out the cover, page 2 gets the number 2 | Range `2-`, **First number** 2 |
| Roman numerals for the first 8 pages, then arabic from 1 | Run the tool twice: range `1-8` with a roman style, then range `9-` with the arabic style and **First number** 1. Use the format **Number only**, because the total is always the count of all pages |
| Numbers at the outer edge of a book | The right cell of the bottom margin and **Mirror on even pages** |
| Continue the numbering of another file | **First number** = the last number of that file plus 1 |
| Only a number, no text | The format **Number only** |
| The same text on every page, for example the name of a company or *Draft* | The format **Custom…**, then type the text without `@` into **Custom format** |
| Change numbers you have just added | Undo of the document, then run the tool again |

### Style and format

- The style sets how the number of a page is written: arabic numerals (1, 2, 3), uppercase or lowercase roman numerals (I, II, III or i, ii, iii), uppercase or lowercase letters (A to Z, then AA to ZZ, then AAA and so on, or the same in lowercase).
- **Custom…** shows the field **Custom format** in **Appearance**. In the format, `@` is the number of the page in the chosen style and `#` the count of all pages of the document in arabic numerals. `@@` writes the character @ and `##` the character #; every other character is written as you typed it. `Page @ of #` gives “Page 3 of 120”, `- @ -` gives “- 3 -”. A format without `@` writes the same text on every page. A format is one line; it cannot be empty nor have more than 256 characters.
- The total `#` does not change when you number only some of the pages.
- The numbers have no thousands separator and do not depend on the language of PDF4QT: the last page of a document of 1592 pages is “Page 1592 of 1592”.
- The first number can be 1 to 3999. Roman numerals go up to 3999 (MMMCMXCIX) and letters up to the number 2600 (100 times Z).

### Position

- The menu **Position…** shows the chosen position as its title. A cell places the box at the left edge, in the middle or at the right edge of the top or the bottom margin, and sets the alignment of the number to the same side. The box of a preset is 200 × 24 pt.
- **Distance from the edge** in the same menu is the distance of the box from the edges of the page it touches (12 mm by default).
- **Mirror on even pages** in the same menu: on the pages with an even page number of the document the box is mirrored about the vertical middle of the page, and the left and right alignment swap – the numbers of a book stay at the outer edge of each page.
- The three buttons of the alignment in the toolbar place the number at the left edge, in the middle or at the right edge of its box; it is always in the vertical middle. A number is always one line: a text longer than its box reaches beyond it.
- **Draw on the page**: click two corners of the box on the page, or press the mouse button at one corner, drag to the opposite one and release it there. Guide lines follow the pointer, C shows the large cross. A second corner too close to the first one is ignored – the status bar says so and the drawing waits for another corner. A right click starts again; Esc forgets the first corner, without one it ends the drawing.
- When you draw, move or resize the box, the position becomes custom: the box is measured on the page of the preview, and every other selected page keeps its distance from the same corner of the page – the corner of the quarter of the page, in which the middle of the box is. **Distance from the edge** is not available then.
- With the box focused (click it), the arrows move it by 1 pt and with Shift change its size; with Ctrl the step is 10 pt.
- Pages of another size: a preset is placed on each page by its own size, a custom box keeps its distance from its corner. A box that would reach outside of a page is moved inside of it; a box wider or higher than the page is first made as wide or as high as the page, so the number stays on the page. The result counts such pages.

The canvas shows the first selected page only. To see the number on another page, type this page as the range for a moment, then choose your pages again.

### Rotated and cropped pages

- The position is measured on the page as it is shown: inside its crop box (the visible area of the page), after its rotation. The number is always upright for the reader, also on a page turned by 90°.
- The size of the font and of the box is in points of the paper: a page with its own unit length gets numbers of the same size as the other pages.

### Font and color

- The font is a font of your computer; the fonts of the document cannot be chosen. At first it is the font of the interface of PDF4QT.
- The font is embedded in the document, so the numbers look the same on every computer. A TrueType font is embedded as a subset of its outlines, a font of another kind as drawings of its characters, the same way as a new text of [Edit Content](/help/tool-edit-content).
- A font that is not installed on this computer (a font remembered from another computer) is shown first in the list with a note under the field. It is replaced by a similar font, and the result says so.
- The size is 1 to 512 pt, 12 pt at first; the color is one of the swatches or a color of your own (the button + beside the swatches).

### Screen readers and search

- Every number is marked as a part of the page layout, not of the text – a header in the upper half of the page, a footer in the lower half. A screen reader that reads a tagged document (a document with a description of its structure) skips it like other running heads. The numbers are marked so also in a document without tags; no tags are added.
- A number is text: search finds it and it can be selected and copied.

### Signed and protected documents

- A signed document stays signed: the numbers are saved after the signed part of the file, and the signature then shows that the document was changed after signing.
- A certified document does not allow a change of its pages: only a copy without the certification and the signatures can be saved, and the tool says so before you start.
- A document that does not allow changes asks for its [owner password](/help/tools#the-document-does-not-allow-it) first.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Add Page Numbers** is gray | The status bar at the bottom says what is missing. Mostly it is the position: choose it in the toolbar. During **Draw on the page** finish the box or press Esc |
| *Fix the page range to continue* | The range has a page the document does not have, or no page is left after Even, Odd, Portrait or Landscape. Correct the range |
| A red text under **First number** | The last page would get a number above 3999 in roman numerals or above 2600 in letters. Choose arabic numerals, a lower first number or fewer pages |
| A red text under **Custom format** | The format is empty, has a line break or a control character, or more than 256 characters. Correct it |
| *No font of the system can write the character …* | Remove the character from the format or choose another style |
| *The number box reaches outside the page* | The first selected page is smaller than the page you placed the box on. Drag the box inside, or choose a cell of the position |
| Pages under *Skipped* in the result | Their content cannot be changed or they have no visible area, so they got no number. The pages after them keep their numbers, as if every page had its own |
| *The tags of the document cannot be read …* | The structure of the document is damaged and no page was numbered |

### What the tool does not do

- The page labels of the document – the page numbers a viewer shows in its navigation – do not change.
- Numbers already on the pages are not removed or replaced: running the tool twice on the same pages writes two numbers on each. Numbers you have just added are removed by Undo in the tab; numbers of a saved document can be deleted in [Edit Content](/help/tool-edit-content).

### Assistants

The tool is also available to AI assistants through the action `edit.page-numbers` (see [What assistants can do](/help/ai-tools)). An assistant could write any text on every page, so you always confirm its call in PDF4QT, also when every permission of the assistant is set to Allow: the question names the pages and the texts of the first and the last number.
