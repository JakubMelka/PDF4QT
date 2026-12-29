---
title: Measure
category: tools
order: 84
summary: Measure distances, perimeters, areas and angles on the pages.
keywords: measure, dimensions, distance, length, area, square meters, square feet, perimeter, angle, scale, ruler, calibrate, floor plan, drawing, blueprint, map, takeoff, units
related: /tools/review.measure, /help/edit-annotations, /help/tools
---
Measure tells you the real distances, perimeters, areas and angles of a drawing, for example the size of a room on a floor plan. You set the scale of the drawing, click the points and read the values. Nothing in the document changes until you save the measurements as annotations.

### Step by step

1. Open the document and go to the page with the drawing. Click **Tools** in the toolbar and choose **Measure**. Or press **Ctrl+K**, type *measure* and choose the document on the page of the tool.
2. **Set the scale first**, or all values will be wrong. Click the button with the current scale in the toolbar (**Real size (1:1)** at first) and choose the scale printed on the drawing, for example **Metric 1:50**. You do not know it? See [Find out the scale](#find-out-the-scale).
3. Choose what to measure: click **Linear** in the toolbar and choose a kind from the table below.
4. Click the points on the page. The cursor jumps to the lines of the drawing, see [Snap to the drawing](#snap-to-the-drawing), and the value is shown while you draw. After the last point the measurement is listed at the left and you can start the next one at once.
5. Choose the units at the right, in **Units**: for example **mm** instead of **m**.
6. Keep the result: **Save as Annotations** adds the measurements to the document, **Export CSV** writes them to a file for a spreadsheet. Then click **Close**.

> [!TIP] Check the scale
> Measure something whose size you know – a dimension written in the drawing, or a door – before you trust the other values. A drawing that was printed or scanned smaller than the original is no longer in the scale printed on it.

### What you can measure

| Kind | How to draw it |
| --- | --- |
| **Horizontal** | Two points; only the distance from left to right counts |
| **Vertical** | Two points; only the distance from top to bottom counts |
| **Linear** | Two points; the direct distance |
| **Perimeter** | Click the corners of a shape one after another, then click the first point again or press **Enter** |
| **Rectangle Perimeter** | Two opposite corners |
| **Area** | The corners of a shape, as for Perimeter |
| **Rectangle Area** | Two opposite corners |
| **Angle** | Three points: a point on the first arm, the vertex, a point on the second arm |

- A shape needs at least 3 corners. Then a ring at its first point shows that a click there closes it. **Enter** closes it wherever the cursor is: it joins the last corner with the first one.
- **Right-click** forgets the points of the measurement you are drawing, so you can start it again.
- The button **Large cross (C)** or the key **C** shows a cross over the whole view, which helps to line up points that are far apart.
- Scroll with the mouse wheel and zoom with **Ctrl** and the wheel, also between two points. Zoom in for a more exact click.
- All points of one measurement lie on one page; different measurements can be on different pages.
- On a scanned drawing the cursor has no lines to jump to, because the page is one image. Zoom in and click carefully.

### Snap to the drawing

Near to a line of the drawing the cursor jumps to it. The mark says to what:

| Mark | Point |
| --- | --- |
| Square | Corner or end of a line, corner of the page or of a picture |
| Cross | Crossing of two lines |
| Circle | Center of a circle |
| Triangle | Middle of a line |
| Right angle | Foot of the perpendicular from the last point: the shortest distance to the line |
| Hourglass | Nearest place on the line |

- Corners, crossings and centers go first, a place on a line comes last.
- Hold **Alt** to place a point without snapping.
- Text and scanned drawings have no lines to snap to.

### Find out the scale

The scale says how much of the real thing one unit on the paper is: 1:50 means that 1 mm on the paper is 50 mm in reality. The button of the scale in the toolbar opens the menu:

- **A preset** – 1:1, metric scales from 1:20 to 1:10000, and architectural and engineering scales in inches and feet.
- **Calibrate Scale…** – when you do not know the scale but know one real distance. Click its two ends in the drawing, enter the **Real distance** with its unit and click **Use Scale**.
- **Custom Scale…** – enter the **Distance on the paper** and the **Real distance** it stands for, for example 1 mm and 75 mm.
- **Manage Presets…** – adds, edits and removes the presets. **Restore Defaults** brings the original list back. The changes apply after **Save Presets**.

When you type a **Name** in **Calibrate Scale…** or **Custom Scale…**, the scale is also added to the presets.

Which scale a document starts with:

1. The scale you used for it the last time, when **Remember the scale per document** is checked (it is at first). PDF4QT remembers it for the last 200 documents, also when you rename or move the file; it is not written into the document. A copy of the file starts without it.
2. The scale stored in the document itself, when its author defined it. The button then says **From the document**, or **Several (from the document)**. A measurement inside a part of the page with its own scale (a *viewport*) always uses the scale of this part.
3. The **Default scale**, real size (1:1) at first. **Change…** beside it sets another one, for example when all your plans are 1:100.

The temporary measurements always use the scale you have set now: when you change it, their values are computed again.

### The list of measurements

- Click a row to go to the page of the measurement and to mark it.
- When you are not drawing (press **Esc** first), click a measurement on the page to select its row.
- **×** of a row (or **Delete**) removes one measurement. The trash in the toolbar, **Clear temporary measurements**, removes all temporary ones; it asks first when there is more than one. A removed temporary measurement cannot be brought back.
- The eye, **Show measurements**, hides the temporary measurements on the page; they stay in the list.
- Rows with the tag **Annotation** are measurements stored in the document, also those of other programs. **×** or **Delete** removes them from the document, **Undo** brings them back. In a locked or certified document, or for a locked annotation, this is not possible and the row says why; when the author did not allow it, PDF4QT asks for the owner password.

### Units and labels

| Setting | Values |
| --- | --- |
| **Lengths** | m at first; also pt, in, mm, cm, ft, yd, km, mi |
| **Areas** | sq. m at first; also sq. pt, sq. in, sq. mm, sq. cm, sq. ft, sq. yd, ha, acre, sq. km, sq. mi |
| **Angles** | ° (degrees) at first; also rad and gon |
| **Font**, **Size**, **Bold**, **Italic** | The labels, 10 pt at first (4 to 144 pt). While you measure, they are equally large at every zoom. In the saved annotations the size is the size on the paper, so choose a smaller one for a small page; they use the standard font of annotations |
| **Text color**, **Background color** and their **Opacity** | The colors of the lines, the labels and the filled areas, on the page and in the saved annotations. Black at first; the background has the opacity 10 % |

The tool remembers the kind of measurement, the units and the labels for the next time. The scale belongs to the document.

### Keep the measurements in the document

New measurements are **temporary**: they are drawn over the page and are lost when you close the tool. There are two ways to store them:

- **Save as Annotations** adds all temporary measurements to the document. Other PDF readers show them too.
- Click **Temporary** in the toolbar and choose **Annotations in the document**: from now on each new measurement goes into the document at once.

Either way the file changes only when you **Save** the document (Ctrl+S). **Undo** takes the annotations back: all of one **Save as Annotations** together, or one after another when they went in one by one.

### Export to a spreadsheet

**Export CSV** writes the temporary measurements and those stored in the document, ordered by pages. The file has the columns Page; Type; Value; Unit; Text; Scale, separated by semicolons, in UTF-8, with a dot as the decimal separator.

### Leave the tool

**Esc** goes back step by step: it forgets the points you have picked, ends the calibration, ends the drawing (then choose a kind in the toolbar to draw again), clears the selected row and closes the tool.

When there are temporary measurements or a started one, **Close** asks first – also when you close the tab or the window or open another tool:

| Answer | What happens |
| --- | --- |
| **Keep Measuring** | Nothing is lost, you are back in the tool |
| **Save and Close** | Stores the measurements as annotations and closes the tool. Save the document afterwards to have them in the file |
| **Discard Measurements** | Throws the temporary measurements away |

When you close the tab or the window by **Save and Close**, PDF4QT then asks about the unsaved changes of the document. **Cancel** there keeps the document open, the measurements stay in it as annotations.

### Signed, certified and restricted documents

- You can always measure and export; only storing the measurements in the document can be refused.
- A locked document, a certified document that allows no new annotations and a document that does not allow them keep the measurements temporary. **Save as Annotations** is gray and the right panel says why.
- **Enter Owner Password…** allows annotations in a restricted document, when you know the password. The permission lasts until you close the tab.
- In a PDF/A document (a document for long-term archiving) the annotations are written without transparency, as the standard asks: a pale color instead of a transparent one, an area only as an outline. The document stays PDF/A.

### When something does not work

| What you see | What to do |
| --- | --- |
| The values are much too small, for example 0.05 m | The scale is 1:1, or the unit is too big. Set the scale of the drawing and choose mm or cm in **Units** |
| A click on the page draws nothing | Drawing was ended by Esc. Choose the kind in the toolbar again |
| **Enter** does not close the shape | It has fewer than 3 corners. Click the missing ones (a shape can have at most 200) |
| *The scale cannot be calculated* | Both points of the calibration are the same. Click **Pick Again** and choose two different points |
| *The scale cannot be remembered for this document* | The document has no file yet, or no identifier. The scale is used until you close the document |
| *… measurements could not be stored* | The others are in the document. These stay temporary; you can still export them. When you were closing the tool, **Discard and Close** closes it without them |
| **Save as Annotations** is gray | There is no temporary measurement, or the document does not allow annotations |

### Keyboard and mouse

| Key | What it does |
| --- | --- |
| Click | Sets a point |
| Right-click | Starts the measurement over |
| Enter | Closes a shape with at least 3 corners |
| C | Shows or hides the large cross |
| Delete | Removes the selected measurement, in the list and on the page |
| Esc | One step back, see [Leave the tool](#leave-the-tool) |

### Assistants

An AI assistant can list the measurements of a document, export them as CSV and, after you confirm it, add new ones, see [What assistants can do](/help/ai-tools).
