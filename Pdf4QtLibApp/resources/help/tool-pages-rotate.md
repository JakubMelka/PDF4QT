---
title: Rotate Pages
category: tools
order: 10
summary: Turn the pages of a document in the file.
keywords: pages, rotate, rotate pdf, rotate one page, turn, orientation, landscape, portrait, upside down, sideways, 90 degrees, 180 degrees, scan on its side, fix a scan, reset rotation
related: /tools/pages.rotate, /help/tools
---
Rotate Pages turns pages of the document in steps of 90°, and the rotation is saved in the file: everyone who opens it sees the pages turned. To turn only what you see on your screen, use **Rotate left** and **Rotate right** in the panel **View** of the toolbar instead; that is not saved.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Rotate Pages**. Or press **Ctrl+K**, type *rotate* and choose the document on the page of the tool. The middle of the window shows all pages of the document.
2. Click the pages you want to turn. A selected page has a blue frame; click it again to take it out. The tool starts with the pages selected in **Thumbnails** of the sidebar, otherwise with the page you were on – click a page that should stay as it is. You can also choose the pages in **Pages to rotate** on the left: **All**, **Current**, **Selected** or a **Range** such as `1-3, 8` (see [Choose pages](/help/tools#choose-pages)).
3. Click **Rotate Left**, **Rotate Right** or **Rotate 180°** in the toolbar. The preview turns the pages at once and shows them as they will be saved. Click again to turn them by another step.
4. To turn other pages another way, select them now and click a button again. The pages you turned before keep their turn; **Pending rotation** on the left lists all of them.
5. Click **Rotate … Pages** (or press **Ctrl+Enter**). The document has not changed until now.
6. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). After **Keep in this tab**, save the document by **Ctrl+S**.

> [!TIP] A scan with some pages on their side
> Choose **All** in **Pages to rotate** and check **Landscape**: exactly the pages that lie on their side are selected. One click on **Rotate Left** or **Rotate Right** fixes the whole scan.

### The buttons

| Button | What it does |
| --- | --- |
| **Rotate Left** | Turns the selected pages by 90° counterclockwise |
| **Rotate Right** | Turns the selected pages by 90° clockwise |
| **Rotate 180°** | Turns the selected pages upside down |
| **Reset Rotation** | Sets the rotation stored in the file to 0, also one that the page had before. A scan whose picture itself lies on its side stays on its side; turn it by the other buttons |
| **Thumbnails** | The size of the pages in the preview: **Small**, **Medium** or **Large** |
| **Undo** in **Pending rotation** | This page stays as it is |

**Undo** and **Redo** of the toolbar go through your steps while the tool is open. **Cancel** or **Esc** closes the tool; it asks first when you have turned some pages.

### Turn one page quickly

You do not need the tool for a page or two: select them in **Thumbnails** of the sidebar, right-click them and choose **Rotate Left** or **Rotate Right**. The document changes at once, **Ctrl+Z** takes it back, **Ctrl+S** saves it.

### Keyboard and mouse in the preview

| Input | What it does |
| --- | --- |
| Click, or Space on the page with the focus | Selects the page or takes it out |
| Shift+click, or Shift+Space | Adds all pages between the page you clicked before and this one |
| Arrow keys | Move the focus between the pages |

### What happens to the file

- Only the rotation of the pages you turned changes. The text, the comments and the form fields turn with their page.
- The text recognized by [Recognize Text](/help/tool-convert-ocr) stays: searching and copying work after the rotation.
- A signed document stays signed: the rotation is added after the signed part of the file. The signature then shows that the document was changed after signing.
- A certified document can be saved only as a copy without its signatures, see [When only a copy can be saved](/help/tools#when-only-a-copy-can-be-saved).

### When something does not work

| What you see | What to do |
| --- | --- |
| The Rotate buttons are gray | No page is selected (*No pages selected*). Click a page in the preview; an empty field of **Range** selects no page |
| **Rotate Pages** is gray | No page is turned yet, or the turns gave the original position again. Select pages and click a Rotate button |
| **Owner password for …** | The author does not allow rotating the pages. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
| The tool cannot be opened | The document is locked, unlock it first. See [The document is locked](/help/tools#the-document-is-locked) |

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools). When an assistant moves or removes pages while the tool is open, your turns stay with their pages.
