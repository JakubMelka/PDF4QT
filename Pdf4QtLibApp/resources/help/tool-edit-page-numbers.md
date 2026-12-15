---
title: Add Page Numbers
category: tools
order: 77
summary: number the pages in a chosen style, format, position, font and color
keywords: page numbers, insert page numbers, numbering, number pages, pagination, page x of y, roman numerals, footer number, folio
related: /tools/edit.page-numbers, /tools/edit.content, /help/tools
---
Add Page Numbers writes a number on every selected page: a plain number, a text such as “Page 3 of 120” or a format of your own, in arabic or roman numerals or in letters, in the top or the bottom margin or in a box you draw. The numbers become a part of the content of the pages.

### Step by step

1. Choose the pages in **Pages to number**: all, the current page, the pages selected in Thumbnails or a range such as `5-20`, narrowed by Even, Odd, Portrait or Landscape. The selected pages are numbered in their order.
2. Type the **First number**: the first selected page gets it, the next selected page the number after it.
3. Choose the style and the format in the toolbar. The format menu offers **Number only**, **Number / total**, **Page number**, **Page number of total** and **Custom…**.
4. Choose the position in the toolbar – the left edge, the middle or the right edge of the top or the bottom margin – or **Draw on the page**. The canvas shows the box of the number with the number of the first selected page in it.
5. Choose the alignment of the number in its box by the three buttons of the toolbar, and the font, the size and the color in **Appearance**. **Preview** shows the text of the first numbered page, **Summary** the pages, the numbers, the position and the size of the box.
6. Press **Add Page Numbers**. The result says how many pages got a number; it can stay in this tab, be saved as a copy or overwrite the original file. After the result is kept in the tab, Undo of the document removes the numbers in one step.

### Style and format

- The style sets how the number of a page is written: arabic numerals (1, 2, 3), uppercase or lowercase roman numerals (I, II, III or i, ii, iii), uppercase or lowercase letters (A to Z, then AA to ZZ, then AAA and so on, or the same in lowercase).
- In the format, `@` is the number of the page in the chosen style and `#` the count of all pages of the document in arabic numerals. `@@` writes the character @ and `##` the character #; every other character is written as you typed it. `Page @ of #` gives “Page 3 of 120”, `- @ -` gives “- 3 -”. A format without `@` writes the same text on every page.
- **Custom…** shows the field **Custom format** in **Appearance**. A format, which cannot be written – an empty one, a line break, a control character, more than 256 characters – says why under the field, and the tool cannot run until you correct it.
- The numbers have no thousands separator and do not depend on the language of PDF4QT: the last page of a document of 1592 pages is “Page 1592 of 1592”.
- The first number can be 1 to 3999. Roman numerals go up to 3999 (MMMCMXCIX) and letters up to the number 2600 (100 times Z): when the last selected page would get a larger number, the tool says so under **First number**; choose arabic numerals or fewer pages.

### Position

- A preset places the box at the left edge, in the middle or at the right edge of the top or the bottom margin; **Distance from the edge** is its distance from the edges of the page it touches (12 mm by default). The box of a preset is 200 × 24 pt.
- The number is in the vertical middle of its box; the alignment places it at the left edge, in the middle or at the right edge of the box. A number is always one line: a text longer than its box reaches beyond it.
- **Mirror on even pages**: on the pages with an even page number of the document the box is mirrored about the vertical middle of the page, and the left and right alignment swap – the numbers of a book stay at the outer edge of each page.
- **Draw on the page**: click two corners of the box on the page, or press the mouse button at one corner, drag to the opposite one and release it there. Guide lines follow the pointer, C shows the large cross. A second corner too close to the first one is ignored – the status bar says so and the drawing waits for another corner. A right click starts again; Esc forgets the first corner, without one it ends the drawing.
- Drag the box to move it and drag a corner to change its size. With the box focused, the arrows move it, Shift and the arrows change its size, Ctrl makes the step larger. The position then becomes custom: the box is measured on the page of the preview, and every other selected page keeps its distance from the same corner of the page – the corner of the quarter of the page, in which the middle of the box is.
- Pages of another size: a preset is placed on each page by its own size, a custom box keeps its distance from its corner. A box, which would reach outside of a page, is moved inside of it; a box wider or higher than the page is first made as wide or as high as the page, so the number stays on the page. The result counts such pages.

### Rotated and cropped pages

- The position is measured on the page as it is shown: inside its crop box, after its rotation. The number is always upright for the reader, also on a page turned by 90°.
- The size of the font and of the box is in points of the paper: a page with its own unit length (UserUnit) gets numbers of the same size as the other pages.
- A page without a visible area gets no number; the result lists it under Skipped.

### Font and color

- The font is a font of your computer; the fonts of the document cannot be chosen. At first it is the font of the interface of PDF4QT, which PDF4QT brings with it. A font, which is not installed on this computer (a font remembered from another computer), is shown first in the list with a note under the field. The font is embedded in the document: a TrueType font as a subset of its outlines, a font of another kind as drawings of its characters, the same way as a new text of Edit Content. A family, which is not installed, is replaced by a similar font, and the result says so.
- A character, which no font of your computer can write, is refused before the run, with the character named.
- The size is 1 to 512 pt; the color is one of the swatches or a color of your own.

### Screen readers and search

- Every number is written as an artifact of pagination – a header in the upper half of the page, a footer in the lower half (ISO 32000-2, 14.8.2.2.2). A screen reader, which reads a tagged document by its tags, skips it like other running heads. The numbers are marked so also in a document without tags; no tags are added. A document, whose tags cannot be read (a damaged structure tree), gets no numbers: the tool says so before any page.
- A number is text: search finds it and it can be selected and copied.

### Signed and protected documents

- A signed document stays signed: the numbers are saved after the signed part of the file, and the signature then shows that the document was changed after signing. A certified document does not allow a change of its pages: only a copy without the certification and the signatures can be saved, and the result says so.
- A document, which does not allow changes, asks for its owner password first.
- A page, whose content cannot be changed, gets no number: the result lists it under Skipped, and the pages after it keep their numbers, as if it had its own.

### What the tool does not do

- The page labels of the document – the page numbers, which a viewer shows in its navigation – do not change.
- Numbers already on the pages are not removed or replaced: running the tool twice writes two numbers on a page. Numbers you have just added are removed by Undo in the tab; numbers of a saved document can be deleted in Edit Content.

### Assistants

The tool is also available to AI assistants through the action `edit.page-numbers` (see [AI tools](/help/ai-tools)). An assistant could write any text on every page, so you always confirm its call in PDF4QT, also when every permission of the assistant is set to Allow: the question names the pages and the texts of the first and the last number.
