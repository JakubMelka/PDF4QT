---
title: Edit Content
category: tools
order: 76
summary: edit or add text, images and graphics on the pages
keywords: edit content, edit pdf, edit text, change text, move object, delete object, add text, add image, vector graphics, editor
related: /tools/edit.content, /help/tools
---
Edit Content changes what is drawn on the pages: you select text, images and vector graphics on the page, move, change or delete them, and add new ones. It edits the content of the pages only – comments, links and form fields are not page content; they are shown dimmed and cannot be selected here.

### Step by step

1. Open the tool on a document. The page is shown on the canvas, the left panel has the tabs **Objects**, **Pages**, **Layers** and **Structure**, the right panel shows the cards of what is selected.
2. Click an object on the page or its row in **Objects**. Shift adds more objects, a drag from an empty place selects the objects inside the rectangle.
3. Change it: drag it, drag its handles, use the cards of the right panel, the menu of the right mouse button or the keys. Choose another tool in the toolbar to add text, images and shapes.
4. **Preview** (or P) shows the page exactly as it will be written; editing is paused until you turn it off.
5. Undo and Redo of the tool undo every change while the tool is open, also on other pages.
6. Press **Apply Changes**. Nothing is written into the document before that. The result says which pages changed and how many objects were added, edited and removed; it can stay in this tab, be saved as a copy or overwrite the original file. After the result is kept in the tab, Undo of the document brings the original pages back in one step.

You can edit more pages before you apply: go to another page in **Pages**, by the keys of the document or by **Go to Page**; the changes of each page stay in the tool. Closing the tool with changes asks first (**Keep Editing** or **Discard Changes**). Saving the document while the tool has changes asks whether to apply them: **Apply and Save**, **Save Without the Changes** or **Cancel**.

When a page cannot be written, the tool tells you which objects are wrong: **Back to Editing** selects the first of them; skipping the page writes the other pages and leaves that page as it is.

### Objects and selection

- **Select** (V) selects, moves, resizes and rotates objects. Double-click an object, or press Enter, to edit it: the text of a text, the nodes of a path, the content of a group.
- **Objects** lists the objects of the page in the order of the content: the last row is painted on top. Drag a row to reorder it or to move it into a group; double-click a group to enter it. **Filter objects** finds an object by its type or name.
- **Hide** and **Lock** act in the editor only: hide an object to reach what is under it, lock it to protect it from a change on the page. Neither is written into the document.
- **Arrange** aligns and distributes the selected objects, matches their size and changes their order; **Position and size** sets the position, the size, the rotation and the matrix of an object.
- The menu of the right mouse button has **Cut**, **Copy**, **Paste**, **Paste in Place**, **Delete**, **Group**, **Ungroup** and the other commands of the selection. Copied objects can be pasted on another page and into another document; text copied from another application is pasted as a new text.
- **Clear Page** removes every object of the page; layers and tags stay in the document and Undo brings the content back while the tool is open.

### Text

- **Text** (T): click to type a line, or drag to draw a block that wraps. Esc finishes the text.
- Double-click a text to type in it. Enter starts a new line and the rest of the line moves; a block with **Wrap text** wraps its lines to its width, other text keeps its line breaks.
- The card **Text** sets the font, the size, the colors, the spacing, the horizontal scale, the rise, the rendering mode and the alignment of the selected text.
- New text, and a character which the font of a text does not have, are written with a font of your computer, which is embedded in the document: the text stays selectable and searchable and looks the same on every computer. A TrueType font is embedded as a subset of its own outlines. A font of another kind - other outlines, a variable font, a bold or italic style the family does not have - is embedded as drawings of its characters; **Rendering** and **Add to the clipping path** of the card **Text** are not available for such a text. A character typed and deleted again can stay in the embedded font of the saved file: in a font of drawings always, in a TrueType font when the text was made a transparency group, or was pasted from another document or after its typing was undone. The original font of the document is kept for the text you do not change. A character, which no font has, is shown as an empty box and cannot be written: select it and choose another font, or delete it.
- When you type into a text, which this tool wrote into a document saved earlier, a character the text did not have yet is embedded as a second small font of the same family; the font written earlier is not extended.
- **Find** (Ctrl+F) searches the text of this page or of all pages and replaces it, one match at a time or all of them by **Replace All**. A replacement keeps the font and the position of its line.
- **Convert to Paths** turns a text into outlines: they look the same, but they are no longer text. **Merge Texts** joins texts, **Split Text at the Caret** divides one.
- The card **Glyph** gives a character a Unicode value, so that search and copy find it in every text of that font.
- Some texts cannot be typed in: vertical text, right-to-left text and a text whose font has no character widths. The tool says so, and such a text can still be moved, deleted, reordered and colored as a whole.
- A ligature – one glyph for more letters, such as “fi” – is one place of the caret: it is selected and deleted as a whole.

### Shapes and paths

- **Shape** offers a rectangle (R), a rounded rectangle, an ellipse (E), a line (L), horizontal and vertical lines, a dot, a check mark and a cross mark. Drag on the page to draw one; a dot is placed by a click. While a shape tool is active, the cards set the appearance of the next shape; the objects already on the page keep their look.
- **Pen** (N): a click adds a corner, a drag adds a curve. Each node is one step of Undo; Esc ends the path and keeps it. **Freehand** (F) draws a curve while the button is pressed.
- **Multiple** keeps a creation tool active to place several objects.
- Double-click a path to edit its nodes. The card **Node** moves a node, makes it a corner or smooth, adds and removes nodes and closes the path; Tab selects the next node and the arrows move it.
- Resizing a path changes its coordinates, so its line keeps its width.
- **Clipping Path** (C): draw a shape, and the objects under it are shown only inside it. The card **Clipping** has **Edit Clipping Path** and **Release**.
- **Path operations** of the card **Arrange** unite, subtract, intersect or exclude the selected paths.

### Images

- **Image** (I): choose a file, then place it on the page. A file dropped on the page or an image on the clipboard is placed too. JPEG and JPEG 2000 files are embedded without recompression; an SVG file is placed as paths, and parts of it, which cannot be placed (pictures, filters, masks and similar), are left out with a notice.
- The card **Image** shows the pixels, the size, the resolution and the compression and offers **Replace…** (the new image keeps the frame of the current one), **Crop** and **Save Image…**.
- **Crop** hides the edges of an image by a clipping path; the hidden pixels stay in the document. **Discard the cropped pixels** removes them and makes the file smaller.

### Colors and print

- The card **Fill and stroke** sets the fill and the stroke in the color space of the object: the first swatches are the colors used on this page, the others are standard colors. Choosing another color space converts the color of the selection by the color management. The eyedropper picks a color from another object.
- **Pattern…** fills an object with a tiling pattern or with a new axial or radial shading.
- The card **Transparency** sets the opacity of the fill and of the stroke and the blend mode.
- The card **Print production** sets overprint, the overprint mode, the rendering intent and the text knockout. The editing view does not show them; **Preview** shows the text knockout, and the overprint when **Simulate overprint** is on.

### Layers

- **Layers** shows the layers (optional content) of the document with the number of their objects. **New Layer** adds one; the eye shows or hides a layer in the editor only.
- The card **Layer** sets the name, the initial state and the state when printing and exporting, which are written into the document. **Select on Page** selects the objects of the layer.
- Move objects to a layer by dragging them onto it, by **Move to Layer** in their menu or by the card **Layer and tag**.
- **Delete Layer…** asks what happens to its objects: **Keep Content** leaves them in the document, always visible; **Delete Content** removes them from every page.

### Forms, groups and patterns

- A form (a form XObject) is content shared by its uses, often on many pages. **Enter Group** opens it: the rest of the page is dimmed and the changes inside appear at every use. **Make this use unique** gives the selected use its own copy. Esc or the bar above the page leaves it.
- **Make Transparency Group** makes a transparency group of the selection; the card **Transparency** sets whether it is isolated or a knockout group and its blending space.
- **Edit Pattern Cell** of the card **Tiling pattern** edits the cell of a pattern like a group: every object filled with the pattern changes with it.
- The card **Shading** edits an axial or a radial shading: its type, its color space, the color stops and the extension. Its handles are shown on the page with the selected object.

### Tags and reading order

- **Structure** shows the tags of the document. **This page** lists the tags of the page, **Whole document** all of them. Drag a tag to move it; drag objects from the page onto a tag to add them to it. A document without tags offers **Add a Document Tag**.
- With the **Structure** tab open, the card **Actions** has **Tag as…** (a new tag of a type for the selected objects) and **Mark as Artifact**. The card **Layer and tag** shows the tag of an object and removes it.
- The card **Tag** sets the type, the alternate text, the actual text, the title and the language of a tag; a cell of a table gets its scope, its header cells and its row and column span. The card **Artifact** sets the type of an artifact.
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
| Ctrl+/ | Keyboard Shortcuts |
| Ctrl+R | Rulers |
| Ctrl+' | Grid |

The letters of the tools and P act while the page has the focus. On the page, Tab and Shift+Tab select the next and the previous object, the arrows move the selection by 1 pt and Shift with the arrows by 10 pt, Enter edits the selected object, Delete deletes it and Esc finishes the action or clears the selection. With the tool **Text** and nothing selected, Enter starts a new text in the middle of the visible part of the page. Shift+F10 or the menu key opens the menu of the selection. Ctrl+F opens **Find**, F6 moves to the next pane and Shift+F6 to the previous one. In the **Structure** tab, Delete removes the selected tags, Alt+Up and Alt+Down move a tag, Alt+Shift+Left moves it out of its parent and Alt+Shift+Right into the tag above it.

Ctrl+/ shows the list of the keys in the tool (the card **Keyboard**); F1 opens this topic.

### What the tool does not do

- It does not edit comments, links and form fields; they are shown dimmed so that you can see where they are.
- The text of a scanned page is a picture: new content can be added on top of it, but the scanned text cannot be edited.
- A page, whose content cannot be read completely or is too large to be read, is shown as far as it can be read and cannot be changed; its content stays in the document as it is.
- Tags are given to whole objects only, never to a part of a text, and the content inside a form or a pattern cell is not tagged.
- Mesh shadings can only be moved and transformed; a soft mask is drawn exactly only in **Preview** and is not edited.
- A form or a pattern, which is new in this editing (pasted, for example), can be changed only after the changes are applied.
- Deleting an object is not redaction. A signed document is saved after its signed part, so the signed revision, with the deleted content, stays in the file; content hidden under another object or by a white color stays in the file too. To remove confidential content for good, use Redact Content.

### Good to know

- The editing view draws every object with simple painting, so that it stays easy to select. Blend modes, soft masks, spot colors and overprint are exact in **Preview**.
- A signed document stays signed: the change is saved after the signed part of the file, and the signature then shows that the document was changed after signing. A certified document does not allow a change of its pages: only a copy without the certification and the signatures can be saved, and the result says so.
- A document, which declares PDF/A or PDF/UA, says so in a notice when the tool opens: **Apply Changes** removes the declaration, because the edited content is not checked against the standard. The result names the removed declaration.
- In a tagged document the result says how many objects of the changed pages have no tag.
- When you skip a page, a changed form, which that page shares with other pages, is not written either, so that the skipped page stays as it is; the result says so.
- A page with its own unit (UserUnit) is edited in the points of the page without it; a notice says so.
- When the document changes under edits, which were not applied yet, they cannot be applied to it: close the tool and open it again.
- An assistant changes the content of the pages only after you allow it in PDF4QT. Its question lists the kinds of the changes, every changed layer, every text the assistant writes, which the pages do not show, whole (names of layers, alternate texts, the texts of glyphs, invisible texts and texts in a hidden layer), the first 20 texts of the pages (the others are counted) and every changed page, whose result Show on Page draws on the canvas. Some changes cannot be seen there: a text in the color of its background, fully transparent, very small or clipped away, content outside of the page or under another object, content added inside of a form or a pattern, which a hidden layer hides on the page, a difference that only a print or an export shows. While this tool has edits, which were not applied, an assistant cannot change the document; while a tool is open, an assistant cannot apply a change of Edit Content.
- The thumbnails of **Pages** show the pages as they were opened; **Preview** shows the edits.
