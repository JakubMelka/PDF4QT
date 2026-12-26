---
title: Edit Content
category: tools
order: 76
summary: Edit or add text, images and graphics on the pages.
keywords: edit content, edit pdf, edit text, change text, move object, delete object, add text, add image, vector graphics, editor, correct typo, fix text, replace text, find and replace, replace image, insert picture, logo, draw line, rectangle, change color, remove object, layers, reading order, alternate text, crop image
related: /tools/edit.content, /help/tools
---
Edit Content changes what is drawn on the pages: you select text, images and vector graphics on the page, move, change or delete them, and add new ones. It edits the content of the pages only – comments, links and form fields are not page content; they are shown dimmed and cannot be selected here. To mark or comment a page without changing it, use [annotations](/help/annotations); to fill in a form, see [Forms](/help/forms).

### Step by step

1. Open the document, click Tools in its toolbar and choose Edit Content. Or press Ctrl+K, type *edit content* and choose the document on the page of the tool. The tool shows the page you were reading.
2. Click an object on the page. It gets a frame with handles, and the cards of the right panel show its properties. The status bar says what you can do with it.
3. Change it: drag it, drag its handles, type in a text after a double-click, set the values in the cards, or choose a command in the menu of the right mouse button. To add something new, choose a tool in the toolbar.
4. Check the result: **Preview** (or P) shows the page exactly as it will be written; editing is paused until you turn it off.
5. Go to another page when you need to: click it in the tab **Pages** of the left panel, press Page Down or Page Up, or press Ctrl+G and type its number. The changes of each page stay in the tool.
6. Click **Apply Changes** (or press Ctrl+Enter). Nothing is written into the document before that. The result says which pages changed and how many objects were added, edited and removed. Choose what to do with it: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). When you keep it in this tab, save the document by Ctrl+S; Undo of the document brings the original pages back in one step.

**Undo** and **Redo** of the tool (Ctrl+Z, Ctrl+Y) undo every change while the tool is open, also on other pages. Closing the tool with changes asks first (**Keep Editing** or **Discard Changes**). Saving the document while the tool has changes asks whether to apply them: **Apply and Save**, **Save Without the Changes** or **Cancel**.

The parts of the tool:

| Part | What it is for |
| --- | --- |
| Toolbar | **Select**, **Text**, **Image**, **Shape**, **Pen**, **Freehand**, **Clipping Path** and **Multiple**, then **Find**, **View**, **Preview** and **Clear Page**. Hold the pointer over an icon to see its name and its key |
| Left panel | The tabs **Objects**, **Pages**, **Layers** and **Structure** |
| Page | The canvas you work on. The wheel scrolls, Ctrl and the wheel zooms around the pointer, a drag with the middle button moves the page; Ctrl++, Ctrl+- and Ctrl+0 zoom too |
| Right panel | The cards of what is selected or of what you are going to draw. A card may be folded; click *Expand* beside its title |
| Status bar | What the next click or drag does; the number of the page (click it to go to another page) and the zoom |

### Frequent tasks

| What you want | What to do |
| --- | --- |
| Correct a word | Double-click the text, correct it and press Esc |
| Change a word on all pages | Press Ctrl+F, type the word and its replacement, choose *All pages* and click **Replace All** |
| Add a line of text | Press T, click the place, type and press Esc |
| Change the color or the size of a text | Click the text and use the cards **Text** and **Fill and stroke**. To change only some characters, double-click the text and select them first |
| Move or delete an object | Click it, then drag it or press Delete |
| Add a picture or a logo | Press I, choose the file and click the place |
| Exchange a picture | Click it, then click **Replace…** in the card **Image** |
| Put the same object on another page | Click it, press Ctrl+C, go to the other page and choose **Paste in Place** in the menu of the right mouse button |
| Reach an object under another one | Hold Alt and click: each click selects the next object below. Or hide the upper one by **Hide** |
| Draw a line or a frame | Press L or R and drag on the page; the color and the width are in the card **Fill and stroke** |
| Remove confidential content | Do not use this tool. Use [Redact Content](/help/tool-protect-redact) |

### Objects and selection

- **Select** (V) selects, moves, resizes and rotates objects. Shift+click or Ctrl+click adds an object to the selection, Ctrl+click on a selected one takes it out. A drag from an empty place selects the objects inside the rectangle, Ctrl+A selects everything on the page. Esc or a click on an empty place clears the selection.
- A drag of the object moves it: with Shift only in one direction, with Ctrl it makes a copy. A drag of a handle of the frame changes the size: images keep their proportions, Shift frees them; other objects are resized freely and Shift keeps their proportions. The round handle above the frame rotates the object, with Shift by steps of 15°.
- While you drag, the object snaps to the edges and centers of other objects, to the page, the grid and the guides. Hold Alt to move it without snapping, or turn the snapping off in **View**.
- Double-click an object, or press Enter, to edit it: the text of a text, the nodes of a path, the crop of an image, the content of a group or a form.
- **Objects** lists the objects of the page in the order of the content: the last row is painted on top. Click a row to select its object. Drag a row to reorder it or to move it into a group; double-click a group to enter it. **Filter objects** finds an object by its type or name.
- **Hide** and **Lock** act in the editor only: hide an object to reach what is under it, lock it to protect it from a change on the page. Neither is written into the document. A click goes through a locked object to the object below it; the card then offers **Unlock**.
- **Arrange** aligns and distributes the selected objects, matches their size and changes their order. With more objects selected, they are aligned to the key object, the one with the thicker frame; click a selected object to make it the key one. **Position and size** sets the position, the size, the rotation and the matrix of an object.
- The menu of the right mouse button has **Cut**, **Copy**, **Paste**, **Paste in Place**, **Delete**, **Group**, **Ungroup**, **Select Enclosing Group** and the other commands of the selection. Copied objects can be pasted on another page and into another document; text copied from another application is pasted as a new text.
- **View** shows or hides the rulers, the grid, the guides, the outlines of clipping paths, invisible text (for example the text layer of a scan), the dimmed comments and form fields, and the reading order. With the rulers on, drag a guide out of a ruler; drag it back onto the ruler to remove it. **Grid and Units…** sets the spacing of the grid, its origin and the units (points, millimeters or inches).
- **Clear Page** removes every object of the page; layers and tags stay in the document and Undo brings the content back while the tool is open.

### Text

- **Text** (T): click to type a line, or drag to draw a block that wraps. Esc finishes the text. After the click you can choose the font, the size and the color in the cards of the right panel, before you type or while you type.
- Double-click a text to type in it. The arrows, Home, End, Ctrl+C, Ctrl+X and Ctrl+V work as in any editor; Page Up and Page Down go to the start and the end of the text. Enter starts a new line and the rest of the line moves; a block with **Wrap text** wraps its lines to its width, other text keeps its line breaks.
- A PDF does not know paragraphs: often each line, or even a part of a line, is an object of its own, so a longer text does not flow into the next line. Join the lines first: select them and choose **Merge Texts** in the menu of the right mouse button, then turn on **Wrap text** in the card **Text**. **Split Text at the Caret** in the same menu divides the text you type in.
- The card **Text** sets the font, the size, the colors, the spacing, the horizontal scale, the rise, the rendering mode and the alignment of the selected text. While you type, it changes only the selected characters.
- **Find** (Ctrl+F) opens the search and the replacement above the page. Type the text; Enter goes to the next match, Shift+Enter to the previous one. *Match case* and *Whole words* narrow the search, *This page* and *All pages* set where it looks. *Replace* changes the match shown, **Replace All** all of them in one press. A replacement keeps the font and the position of its line; the rest of the line moves. Matches in locked texts, in texts that cannot be typed in and inside forms are kept, and the panel says how many.
- **Convert to Paths** turns a text into outlines: they look the same, but they are no longer text – they cannot be searched, copied or typed in.
- The card **Glyph** gives a character a Unicode value, so that search and copy find it in every text of that font. It is shown while you type and a character without a Unicode value is selected.
- Some texts cannot be typed in: vertical text, right-to-left text and a text whose font has no character widths. The tool says so, and such a text can still be moved, deleted, reordered and colored as a whole.
- A ligature – one glyph for more letters, such as “fi” – is one place of the caret: it is selected and deleted as a whole.

How the fonts are written:

- New text, and a character the font of a text does not have, are written with a font of your computer, which is embedded in the document: the text stays selectable and searchable and looks the same on every computer. The original font of the document is kept for the text you do not change.
- A TrueType font is embedded as a subset of its own outlines. A font of another kind – other outlines, a variable font, a bold or italic style the family does not have – is embedded as drawings of its characters; **Rendering** and **Add to the clipping path** of the card **Text** are not available for such a text.
- A character that no font has is shown as an empty box and cannot be written: select it and choose another font, or delete it.
- When you type into a text that this tool wrote into a document saved earlier, a character the text did not have yet is embedded as a second small font of the same family; the font written earlier is not extended.
- A character typed and deleted again can stay in the embedded font of the saved file: in a font of drawings always, in a TrueType font when the text was made a transparency group, or was pasted from another document or after its typing was undone.

### Shapes and paths

- **Shape** offers a rectangle (R), a rounded rectangle, an ellipse (E), a line (L), horizontal and vertical lines, a dot, a check mark and a cross mark. Drag on the page to draw one; a dot is placed by a click. Shift keeps a square or a circle, or turns a line by steps of 45°. While a shape tool is active, the cards set the appearance of the next shape; the objects already on the page keep their look.
- **Pen** (N): a click adds a corner, a drag adds a curve. Enter or a double-click finishes the path, a click on the first node closes it, Backspace removes the last node. Each node is one step of Undo; Esc ends the path and keeps it. **Freehand** (F) draws a curve while the button is pressed.
- **Multiple** keeps a creation tool active to place several objects. A click then places a shape of the size you drew last; Shift+click draws a new size.
- Double-click a path to edit its nodes. Drag a node or its handles, double-click the path to add a node, Shift+click selects more nodes, Esc finishes. The card **Node** moves a node, makes it a corner or smooth, adds and removes nodes and closes the path; Tab selects the next node and the arrows move it.
- Resizing a path changes its coordinates, so its line keeps its width.
- **Clipping Path** (C): draw a shape, and the objects under it are shown only inside it. Select an object first to clip only this one. The card **Clipping** has **Edit Clipping Path** and **Release**.
- **Path operations** of the card **Arrange** unite, subtract, intersect or exclude the selected paths. Select at least two paths; the result keeps the look of the key object.

### Images

- **Image** (I): choose a file, then click the page to place the image at its size, or drag to set another size; the proportions are kept. A file dropped on the page or an image on the clipboard is placed too. JPEG and JPEG 2000 files are embedded without recompression; an SVG file is placed as paths, and the parts of it that cannot be placed (pictures, filters, masks and similar) are left out with a notice.
- The card **Image** shows the pixels, the size, the resolution and the compression and offers **Replace…** (the new image keeps the frame of the current one), **Crop** and **Save Image…**.
- **Crop** (also a double-click on the image) hides the edges of an image: drag the corners or the edges of the frame, Enter applies the crop, Esc cancels it. The hidden pixels stay in the document. **Discard the cropped pixels** removes them and makes the file smaller.

### Colors and print

- The card **Fill and stroke** has the fill (the inside, or the color of the letters) and the stroke (the outline). Turn each on or off by its check box and choose its color: the first swatches are the colors used on this page, the others are standard colors. You can also type the values, or click the eyedropper beside the swatches and then an object to take its color; Esc finishes the eyedropper. The width and the dashes of the line are below the stroke.
- Choosing another color space converts the color of the selection by the [color management](/help/color-management).
- **Pattern…** in the list of the color spaces fills an object with a tiling pattern or with a new axial or radial shading (a gradient).
- The card **Transparency** sets the opacity of the fill and of the stroke and the blend mode.
- The card **Print production** sets overprint, the overprint mode, the rendering intent and the text knockout. The editing view does not show them; **Preview** shows the text knockout, and the overprint when **Simulate overprint** is on.

### Layers

A layer (optional content) is a group of objects that a reader can show or hide.

- **Layers** shows the layers of the document with the number of their objects. **New Layer** adds one; the eye shows or hides a layer in the editor only.
- The card **Layer** sets the name, the initial state and the state when printing and exporting, which are written into the document. **Select on Page** selects the objects of the layer.
- Move objects to a layer by dragging them onto it, by **Move to Layer** in their menu or by the card **Layer and tag**.
- **Delete Layer…** asks what happens to its objects: **Keep Content** leaves them in the document, always visible; **Delete Content** removes them from every page.

### Forms, groups and patterns

- A form (a form XObject) is content shared by its uses, often on many pages, for example a logo or a header. It has nothing to do with form fields. **Enter Group** opens it: the rest of the page is dimmed and the changes inside appear at every use. **Make this use unique** gives the selected use its own copy. Esc or the bar above the page leaves it.
- **Make Transparency Group** makes a transparency group of the selection: its opacity and blend mode apply to it as a whole. The card **Transparency** sets whether it is isolated or a knockout group and its blending space.
- **Edit Pattern Cell** of the card **Tiling pattern** edits the cell of a pattern like a group: every object filled with the pattern changes with it.
- The card **Shading** edits an axial or a radial shading: its type, its color space, the color stops and the extension. Its handles are shown on the page with the selected object.

### Tags and reading order

Tags describe the structure of a document – headings, paragraphs, figures, tables – for screen readers.

- **Structure** shows the tags of the document. **This page** lists the tags of the page, **Whole document** all of them. The order of the tree is the reading order: drag a tag to move it; drag objects from the page onto a tag to add them to it. A document without tags offers **Add a Document Tag**.
- With the **Structure** tab open, the card **Actions** has **Tag as…** (a new tag of a type for the selected objects) and **Mark as Artifact** (decoration that a screen reader skips). The card **Layer and tag** shows the tag of an object and removes it.
- The card **Tag** sets the type, the alternate text (the description of a picture), the actual text, the title and the language of a tag; a cell of a table gets its scope, its header cells and its row and column span. The card **Artifact** sets the type of an artifact.
- **Reading order** in **View** numbers the tagged content on the page. Drag a number onto another one to move its tag in the tree; the page itself does not change.

### Large pages

Every page opens, however large it is. A page with very many objects or path segments says so in a notice: everything can be edited as usual, but a drag shows the outline of the selection instead of the objects, and snapping looks only at the objects near the pointer.

### Keyboard

| Keys | What it does |
| --- | --- |
| V | Tool Select |
| T | Tool Text |
| I | Tool Image |
| N | Tool Pen |
| F | Tool Freehand |
| C | Tool Clipping Path |
| R | Tool Rectangle |
| E | Tool Ellipse |
| L | Tool Line |
| Ctrl+Shift+] | Bring to Front |
| Ctrl+] | Bring Forward |
| Ctrl+[ | Send Backward |
| Ctrl+Shift+[ | Send to Back |
| Ctrl+Alt+G | Group |
| Ctrl+Alt+Shift+G | Ungroup |
| Ctrl+Alt+H | Hide or show in the editor |
| Ctrl+Alt+L | Lock or unlock in the editor |
| Ctrl+Shift+D | Duplicate |
| P | Preview |
| Ctrl+R | Rulers |
| Ctrl+' | Grid |

- The letters of the tools and P act while the page has the focus; click the page first.
- On the page, Tab and Shift+Tab select the next and the previous object, the arrows move the selection by 1 pt and Shift with the arrows by 10 pt, Enter edits the selected object, Delete deletes it and Esc finishes the action or clears the selection.
- With the tool **Text** and nothing selected, Enter starts a new text in the middle of the visible part of the page.
- Shift+F10 or the menu key opens the menu of the selection. Ctrl+F opens **Find**, Ctrl+G asks for a page, Ctrl+Enter applies the changes. F6 moves to the next pane and Shift+F6 to the previous one.
- In the **Structure** tab, Delete removes the selected tags, Alt+Up and Alt+Down move a tag, Alt+Shift+Left moves it out of its parent and Alt+Shift+Right into the tag above it.

Ctrl+/ shows the list of the keys in the tool that work now (the dialog [Keyboard shortcuts](/help/keyboard-shortcuts#the-shortcuts-that-work-now), also by the button with the keyboard in the toolbar); F1 opens this topic.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Apply Changes** is gray | There is no change to write. Showing, hiding and locking in the editor are no changes |
| The toolbar is gray and nothing can be selected | **Preview** is on. Press P or click **Preview** again |
| *This text cannot be typed in* | See [Text](#text). Delete the text and write a new one over its place, or change it in the program that made the document |
| *Scanned page* | The page is one picture, so there is no text to edit. Add new content on top of it. To make the text searchable, use [Recognize Text](/help/tool-convert-ocr) |
| *This page cannot be edited* | A part of the page is damaged. It is shown as far as it can be read and stays in the document as it is |
| *No font has the character …* | Select the empty box and choose another font in the card **Text**, or delete it |
| *Fallback font used* | Only a note: the font of the text does not have this character, so it is written with a similar font of your computer |
| A changed text looks different from its neighbors | The font of the document is not on your computer in full. Choose the same font for the whole line in the card **Text** |
| *The document has changed* | The document was changed outside of the tool, for example by an assistant. The edits belong to its older version and cannot be applied: close the tool and open it again |
| *Some content could not be written* | The tool lists the objects with an error. **Back to Editing** selects the first of them; *Skip Page …* writes the other pages and leaves that page as it is |
| The object cannot be moved out of a clipping path, a form or a pattern | What lies outside of it is cut off. Leave the group by Esc and move it as a whole |

### What the tool does not do

- It does not edit comments, links and form fields; they are shown dimmed so that you can see where they are. A link does not move with the text under it.
- The text of a scanned page is a picture: new content can be added on top of it, but the scanned text cannot be edited.
- A page whose content cannot be read completely or is too large to be read is shown as far as it can be read and cannot be changed; its content stays in the document as it is.
- Tags are given to whole objects only, never to a part of a text, and the content inside a form or a pattern cell is not tagged.
- Mesh shadings can only be moved and transformed; a soft mask is drawn exactly only in **Preview** and is not edited.
- A form or a pattern that is new in this editing (pasted, for example) can be changed only after the changes are applied.
- Deleting an object is not redaction. A signed document is saved after its signed part, so the signed revision, with the deleted content, stays in the file; content hidden under another object or by a white color stays in the file too. To remove confidential content for good, use Redact Content. See [its topic](/help/tool-protect-redact).

### Good to know

- The editing view draws every object with simple painting, so that it stays easy to select. Blend modes, soft masks, spot colors and overprint are exact in **Preview**.
- A signed document stays signed: the change is saved after the signed part of the file, and the signature then shows that the document was changed after signing. A certified document does not allow a change of its pages: only a copy without the certification and the signatures can be saved, and the result says so.
- A document that declares PDF/A or PDF/UA (the standards for archiving and for accessibility) says so in a notice when the tool opens: **Apply Changes** removes the declaration, because the edited content is not checked against the standard. The result names the removed declaration.
- In a tagged document the result says how many objects of the changed pages have no tag.
- When you skip a page, a changed form which that page shares with other pages is not written either, so that the skipped page stays as it is; the result says so.
- A page with its own unit (UserUnit) is edited in the points of the page without it; a notice says so.
- The thumbnails of **Pages** show the pages as they were opened; **Preview** shows the edits.
- An assistant changes the content of the pages only after you allow it in PDF4QT. Its question lists the kinds of the changes, every changed layer, every text the assistant writes, which the pages do not show, whole (names of layers, alternate texts, the texts of glyphs, invisible texts and texts in a hidden layer), the first 20 texts of the pages (the others are counted) and every changed page, whose result *Show on Page* draws on the canvas.
- Some changes of an assistant cannot be seen there: a text in the color of its background, fully transparent, very small or clipped away, content outside of the page or under another object, content added inside of a form or a pattern, which a hidden layer hides on the page, a difference that only a print or an export shows.
- While this tool has edits that were not applied, an assistant cannot change the document; while a tool is open, an assistant cannot apply a change of Edit Content.
