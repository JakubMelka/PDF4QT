---
title: Sign by Hand
category: tools
order: 43
summary: Draw your signature, text and marks on the pages.
keywords: sign by hand, sign with a pen, sign a contract by hand, handwritten signature, draw signature, my signature, signature image, picture of a signature, scanned signature, photo of a signature, png signature, initials, add a date, type my name, freehand, check mark, cross, fill in a form without fields, svg signature
related: /tools/protect.sign-by-hand, /tools/protect.sign, /help/forms, /help/tools
---
Sign by Hand draws your signature on a page, as with a pen on paper. You can also type your name and the date, insert a picture of your signature, and put check marks and crosses into a form that has no fields.

The drawing becomes a part of the page. **It is not a digital signature**: it does not prove who signed, and anybody could draw it. When you need a proof, use [Sign with Certificate](/help/tool-protect-sign); it can show a drawn signature too.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Sign by Hand**. Or press **Ctrl+K**, type *sign by hand* and choose the document on the page of the tool.
2. Go to the page you want to sign and zoom in, so there is enough room.
3. Set the line first: in the panel **Style** on the right, choose the **Pen color** and the **Pen width**. About 2 pt looks like a pen; the default of 1 pt is thin.
4. Click the button with the wavy line in the toolbar, **Freehand curve**. Hold the left mouse button and write your signature. You can write it in more strokes.
5. Press **Esc** when the signature is finished.
6. Add your name or the date by **Text label**, if you need it. See [Draw on the page](#draw-on-the-page).
7. Move and resize what you have drawn, see [Change what you have drawn](#change-what-you-have-drawn).
8. Click **Apply to Pages** (or press **Ctrl+Enter**).
9. Choose what to do with the result. **Keep in this tab** is recommended; the document then waits for your **Save**. **Save as a copy** writes a new file, its name ends with *_signed_by_hand*.

### Draw on the page

Hold the pointer over a button of the toolbar to read its name. Each element is drawn differently:

| Element | How to draw it |
| --- | --- |
| **Text label** | Click one corner of the place for the text, then click the opposite corner. Type the text and press **Enter**, or click outside. **Esc** throws the text away |
| **Freehand curve** | Hold the mouse button and draw. The button stays on, so you can draw more strokes; each stroke is one element. **Esc** ends it |
| **Image…** | Choose the file with the picture of your signature, then click two opposite corners of its place. The picture keeps its proportions |
| **Accept mark** (a check mark), **Reject mark** (a cross) | Click two opposite corners. The marks are always black |
| **Dot** | Click once. Its size is the **Pen width** |
| **Shapes**: **Rectangle**, **Rounded rectangle**, **Line**, **Horizontal line**, **Vertical line** | Click the first corner or end, then the opposite one |

Click both corners, do not drag from one to the other. A click with the right button cancels a corner you clicked by mistake. After one element the tool is finished; click its button again for the next one.

A picture can be a photo or a scan – a PNG, JPEG, BMP, TIFF or WebP file of at most 32 MB – or a drawing in an SVG file of at most 4 MB that does not refer to other files. A PNG with a transparent background is the best choice: the page stays visible around the signature. A photo on white paper covers what is below it. The hidden data of a photo, such as the place it was taken, are not put into the document.

### Change what you have drawn

- **Select**: click the element on the page or in the list on the left. **Ctrl+click** adds an element to the selection, **Shift+click** takes it out, **Ctrl+A** selects all.
- **Move**: drag the element. **Copy**: hold **Ctrl** and drag it.
- **Resize**: select it and drag its handles.
- **Change the text**: double-click the text label, on the page or in the list.
- **Remove**: click it on the page or in the list and press **Delete**. **Clear All** removes everything after a question.
- **Undo** (Ctrl+Z) takes back every step.
- **Arrange** aligns the selected elements, makes them the same size, centers them on the page or lays them out in a row, a column, a grid or as a form.

### Style

The panel **Style** changes the selected elements. When nothing is selected, it sets the style of what you draw next.

| Setting | For | Values |
| --- | --- | --- |
| **Pen color** | Curves, lines, shapes, dots | Seven colors, **+** chooses another one. Black by default |
| **Pen width** | Curves, lines, shapes, dots | 0.1 to 72 pt, 1 pt by default |
| **Fill** | Closed shapes | **None** (the default), **Pen color** or **White** |
| **Font**, **Size** | Text labels | The fonts of your computer, 4 to 144 pt, 12 pt by default |
| **Text color**, **Alignment**, **Text angle** | Text labels | Black, left and 0° by default |

The settings of the text appear after you click **Text label** or select a text.

### What happens to the file

- After you save and close the document, the drawing is a part of the page like any other picture. It cannot be selected and removed as a comment. Until then **Undo** brings the document back.
- Anybody who gets the document can also copy your signature from it.
- When the document has digital signatures, the drawing is added after them. They stay valid for the version that was signed, but the panel **Signatures** reports a change made after signing.
- When the document is certified and its author allows no change of the pages, only a copy without the certification and the signatures can be saved. The right panel says so before you start.
- A document that declares PDF/A or PDF/UA keeps the declaration, but the drawing is not checked against it, and programs that read aloud do not read it.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Apply to Pages** is gray | Nothing is drawn yet |
| Nothing appears after a drag | The element needs two clicks. Click the opposite corner |
| **The image cannot be used** | The dialog says why. The file is not a picture, it is damaged or too large, or it is an SVG file that refers to other files |
| **Discard the drawing?** | You are leaving the tool and the drawing is not applied yet. **Keep Drawing** returns to it, **Discard Drawing** throws it away |
| **Owner password for …** | The author does not allow changes. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
