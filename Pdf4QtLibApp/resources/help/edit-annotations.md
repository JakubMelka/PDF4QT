---
title: Edit annotations
category: edit-content
order: 15
summary: Select, move, recolor and comment annotations - the annotation bar, the menus, Properties, Geometry and Copy to Pages.
keywords: annotation, edit, change, select, move, resize, rotate, color, width, arrow, arrowhead, opacity, properties, geometry, comment, reply, copy, paste, copy to pages, watermark, stamp on every page, hide, delete, locked, align, distribute
related: /help/annotations, /help/notes-and-outline, /help/keyboard-shortcuts
---
You can change every annotation after you have added it. Every change is one step that **Undo** (Ctrl+Z) removes.

## Change an annotation

1. Click the annotation on the page. A frame with handles appears around it, and a bar appears above the page.
2. Drag the annotation to move it, or drag a square handle to change its size.
3. Choose another color or width in the bar.
4. For everything else press **F2**: the window with all properties opens.
5. Press **Esc** to leave the annotation, and **Save** (Ctrl+S) to write the changes into the file.

If a click does not select it, end the active tool of **Annotate** or **Insert** by **Esc** first. An annotation can also be selected in the panel **Notes** of the sidebar.

## Select annotations

- Click an annotation to select it. **Shift+click** adds another annotation or removes it from the selection.
- **Ctrl** + drag on an empty place of the page draws a rectangle: the annotations that lie completely inside are selected.
- Where annotations overlap, a click selects the topmost one and **Alt+click** selects the next one below it. A right click on overlapping annotations lists them, each with its own menu.
- **Select All on Displayed Pages** in the menu of an annotation selects every annotation of the pages you see.
- **Esc** or a click on an empty place clears the selection. The panel **Notes** shows the same selection.

The status bar says what you can do with the selection, for example which handles it has.

## The annotation bar

When annotations are selected, a bar appears above the page. For one annotation it shows its type and author, the color and the line width, **Comment**, **Properties** and **More** (the menu of the selection). A rectangle, an ellipse and a polygon have a fill too: choose **Stroke** or **Fill** in the bar.

Trying several colors or widths one after another is one step – one **Undo** returns the original look. For more annotations the bar shows the common color and width (*Mixed* for different widths) and the buttons that align the annotations or distribute them evenly.

To align more annotations, click the first one, **Shift+click** the others and choose the way in the bar or in the menu **Align**: to the **Left**, **Right**, **Top** or **Bottom** edge of the frame around the selection, or to its center. **Distribute Horizontally** and **Distribute Vertically** make the gaps between them the same.

## Move, resize and rotate

Drag an annotation to move it, the square handles change its size (**Shift** keeps the proportions) and the round handle above it rotates it (**Shift** turns it in steps of 15 degrees); some annotations turn only in steps of 90 degrees. The menu **Rotate and Flip** turns the selection by 90 degrees or by 180 degrees, or mirrors it horizontally or vertically. The handles of a highlight and of the other text marks make each marked line longer or shorter.

The points of a line, a polyline, a polygon and a freehand drawing have their own handles: drag a point to move it. **Shift** keeps the direction to multiples of 45 degrees, **Ctrl** turns off the snapping to the content of the page. A right click on a point or on a part of an annotation offers what is possible there: **Delete Point**, **Insert Point**, **Remove This Part**, **Add Stroke** and **Erase Here** (freehand drawings), **Mark More Text** (highlights and other text marks), **Add Callout Line** and **Remove Callout Line** (text boxes).

A click always follows a link, also a selected one. To edit a link, select it by **Ctrl+click** (**Shift+click** adds it to the selection), **Alt+click** or a right click. Then drag it to move it, or drag its handles to change the size of its clickable area. A link that is not selected is not moved by a drag. A link cannot be rotated.

**Geometry…** of the menu sets the exact position, size and rotation in points, millimeters or inches. The reference point chooses the corner (or the center) that stays in place. The points of a line, a polyline or a polygon can be typed too; you can change either the rectangle or the points at once, the other group is gray after your first change.

## Change the text of a text box or a note

1. Double-click the text box or the note. The window with its comment opens.
2. Click **⋯** (**More**) in its corner and choose **Edit Text**.
3. Change the text and click **Save** (or press **Ctrl+Enter**).

The font, its size and color, the alignment and the border of a text box are in its **Properties…** (**F2**).

## Properties

**Properties…** (**F2**) opens all properties of the annotation: the author, the subject and the text of the comment, the color, the fill, the opacity, the border and the parts of its type – the line endings, the icon of a sticky note, the font of a text box, the leader lines of a measurement. **Apply** changes everything as one step, **Cancel** keeps the annotation as it was.

To make an arrow of a line, choose **Open arrow** or **Closed arrow** in **Line end** (or **Line start**).

The section **Behavior** of **Properties** has the flags of the annotation:

| Flag | What it does |
| --- | --- |
| **Locked** | The annotation cannot be moved, resized, restyled or deleted |
| **Contents locked** | The text of its comment cannot be changed |
| **Hidden on the page** | It is not shown; the panel **Notes** still lists it |
| **Printed with the page** | It is on the printed page. Turn it off for a remark that is meant only for the screen |
| **Keeps its size when zoomed** | It has the same size on the screen at every zoom |
| **Stays upright when the page is rotated** | It does not turn with the page |

The properties of a link have its **Destination**: the page (a page label such as *iv* works too) and the way the page is shown – the whole page, its width or height, an area or a position. **Go to target** shows the target, **Set to current view** takes the page and the place you see now. The **Text** of a link is its description for screen readers.

## Comments and replies

**Comment** of the bar, **Open Comment** of the menu or a double click opens the comment of an annotation with all its replies. Write a reply into the field at the bottom and press **Reply** (or **Ctrl+Enter**). **Esc** closes the comment. The panel **Notes** of the sidebar lists the comments of the whole document, see [Edit notes and the outline](/help/notes-and-outline).

## Copy, paste and copy to pages

**Cut**, **Copy** and **Paste** work with annotations as with text, also between two documents. **Paste at Original Position** (**Ctrl+Shift+V**) puts the copy at the same place of the page. Annotations can also be dragged onto the page of another document; hold **Ctrl** to copy them.

**Copy to Pages…** copies the selected annotations – with their comments and replies – to other pages at the same position and size: all pages, the current page, the pages selected in the thumbnails or a range such as *2-10*, and only the even, odd, portrait or landscape pages of them. One copy makes at most 100,000 annotations.

This is also the way to mark every page, for example with the stamp *Draft* or with your own text (a simple watermark): add the stamp or the text box on one page, select it and copy it to all pages. Anybody can delete such an annotation.

## Hide and delete

**Hide on Page** hides an annotation; it stays in the document and in the panel **Notes**, where **Show on Page** shows it again. **Delete** (**Del**) removes the selected annotations together with their replies.

## Locked annotations and documents

An annotation marked **Locked** cannot be moved, resized, restyled or deleted, but its comment can still be changed. **Contents locked** protects only its comment text. Both are in the section **Behavior** of **Properties**.

To change a locked annotation, press **F2**, turn off **Locked** and click **Apply**.

> [!NOTE] Documents that do not allow changes
> In a locked document, or in a document whose author did not allow changes, annotations can still be selected, copied and read: the bar shows only **Comment**, **Properties** (F2) show the values without changing them and the comment has no reply field. Unlock the document by the lock in its tab. When the author did not allow the changes, right-click an annotation and choose **Unlock with Owner Password…** (the item is there when the document has an owner password).

## Keyboard and mouse

| Key or mouse | What it does |
| --- | --- |
| Click, Shift+click | Selects an annotation, adds it to the selection or removes it |
| Ctrl+drag on an empty place | Selects the annotations inside the rectangle |
| Alt+click | Selects the next annotation below |
| Arrow keys | Move the selection by one point (1/72 inch); with **Shift** by ten points |
| F2, Enter | Properties |
| Shift+F10, menu key | The menu of the selection |
| Ctrl+C, Ctrl+X, Ctrl+V | Copy, cut, paste |
| Ctrl+Shift+V | Pastes at the original position |
| Delete | Deletes the selection |
| Alt+Left, Alt+Right | Selects a point of a line, a polyline or a polygon; the arrow keys then move it, **Insert** adds a point behind it, **Delete** removes it |
| Esc | Ends a drag, then the selection |
