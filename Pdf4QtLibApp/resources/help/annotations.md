---
title: Annotate a document
category: edit-content
order: 10
summary: Highlights, notes, text boxes, shapes, stamps and links - the Annotate and Insert panels.
keywords: annotation, annotate, note, comment, highlight, underline, strikeout, squiggly, text box, write on a pdf, add text, type on a page, sticky note, shape, arrow, line, rectangle, draw, stamp, approved, link, hyperlink, mark search results, delete, eraser, author
related: /help/edit-annotations, /help/notes-and-outline, /help/forms, /help/search
---
Annotations are notes, marks and links that lie over the pages of a document. The page below them does not change. They are a part of the PDF file, so other PDF applications show them too. Every new annotation is one step that **Undo** (Ctrl+Z) removes. The annotations are in the file only after you **Save** (Ctrl+S) the document.

What to use:

| You want to | Use |
| --- | --- |
| Mark a text you read | **Annotate** in the toolbar, or the bar above a selected text |
| Write a remark that opens by a click | A sticky note: **Insert › Comment** |
| Write a text that is seen on the page | **Insert › Text box** |
| Draw an arrow, a frame, a sketch | The shapes of **Insert** |
| Correct the text of the page itself | The tool [Edit Content](/help/tool-edit-content) |
| Sign the page | The tool [Sign by Hand](/help/tool-protect-sign-by-hand) |
| Hide a text for good | The tool [Redact Content](/help/tool-protect-redact). A black mark or a filled rectangle only covers the text, anyone can still read it |

## Mark text

1. Choose **Select text** in the menu **Select** of the toolbar (the button next to the search field) and drag over the text with the mouse. A small bar appears above the selection.
2. Click **Highlight**, **Underline**, **Strikeout** or **Squiggly** in the bar. The text is marked at once. **Highlight and comment** marks the text and asks for a comment, **Copy** copies the text.

To mark more places one after another, use the panel **Annotate** of the toolbar:

1. Click **Annotate** and choose the kind of the mark. No text may be selected now, else only that text is marked.
2. Drag over each text you want to mark.
3. Press **Esc** when you are done.

The marks have shortcuts: **Ctrl+Shift+H** highlights, **Ctrl+Shift+L** underlines, **Ctrl+Shift+K** strikes out and **Ctrl+Shift+Q** draws a squiggly line.

The color row of the panel **Annotate** chooses the color; the line above it says of which mark, for example *Highlight color*. Point at another tile to choose its color. Each kind of mark remembers its own color. **Show all comments** opens the panel **Notes** of the sidebar, which lists all annotations of the document.

> [!NOTE] Nothing can be selected
> A scanned page is a picture, it has no text to select. Make the text by [Recognize Text](/help/tool-convert-ocr), or mark the place with a shape.

> [!TIP] Turn the bar off
> The bar above a selection can be turned off in [Settings › Editing](/settings/editing#show-markup-bar-when-text-is-selected): *Show markup bar when text is selected*.

## Highlight and comment

**Highlight and comment** (**Ctrl+Shift+M**) highlights the selected text and opens a small window for the comment. **Post** (or **Ctrl+Enter**) creates one highlight with the comment; **Esc** creates nothing. Later, a double click on the highlight shows the comment.

## Insert a note, a text box, a shape or a stamp

1. Click **Insert** in the toolbar and choose a tile. A bar of the tool appears above the page with its options, for example the color and the width of the line.
2. Click or drag on the page, as the bar and the status bar say.
3. The tool stays active, so you can add more annotations. **Esc** or the **×** of the bar ends it.

| Tile | What to do on the page |
| --- | --- |
| **Text box** | Drag a rectangle. In the window **New text box** type the text and choose its font, size, color, alignment and border; the page shows the result at once. **Add** (or **Ctrl+Enter**) adds the text box, **Esc** cancels it |
| **Comment, Note, Help, Key, Insert, Paragraph, New paragraph** | Sticky notes; they differ only by the icon. Click the place and write the comment into the small window. **Post** (or **Ctrl+Enter**) adds the note, **Esc** adds nothing |
| **Line** | Click the start and the end. For an arrow, add the arrowhead in [Properties](/help/edit-annotations#properties): **Line end** |
| **Polyline, Polygon** | Click at least three points, press **Enter** after the last one. A polygon closes itself |
| **Rectangle, Ellipse** | Drag a rectangle |
| **Freehand** | Draw with the mouse |
| **Stamp** | Click a stamp (for example *Approved*, *Draft*, *Final* or *Confidential*), then click on the page |

**Rectangle**, **Ellipse** and **Polygon** can have a fill: choose **Fill** instead of **Stroke** in the bar of the tool, then its color.

While you draw, the pointer snaps to the edges and the corners of the page and to other annotations; the blue points show where. A right click starts the shape again. The key **C** hides or shows the large cross under the pointer. With a line, a polyline or a polygon, the key **O** turns on or off drawing only horizontal and vertical lines.

Two tiles of **Insert** lead elsewhere: **Page numbers** opens the tool [Add Page Numbers](/help/tool-edit-page-numbers), **Outline item** adds an item of the outline for the place you see, see [Edit notes and the outline](/help/notes-and-outline).

## Add a link

**Web link** opens a web page or a new e-mail:

1. Click **Insert › Web link** and drag a rectangle over the area that readers will click.
2. Enter the address, for example `https://example.com` or `mailto:name@example.com`, and click **Add Link**. Only addresses starting with *http*, *https* or *mailto* can be added.

**Link to page** goes to a place in the same document:

1. Click **Insert › Link to page** and drag the link area.
2. Go to the target page: scroll, use the page field, the thumbnails or **Go to**.
3. When the whole page is not what you want to show, choose another **Target** in the bar: the page width, the page height, an area, a position, or the visible content of the page (whole, its width or its height). The bar says what to click then.
4. Click the target page. The link is added and the view returns to it.

**Back** (or **Esc**) in the second step draws the link area again. For the target **Position**, **Keep the reader's zoom** opens the page at the zoom of the reader; when it is off, the current zoom is stored with the link.

A link has no frame. The reader sees it only by the pointer, so put it over a text or a picture that looks like a link.

## Mark search results

To highlight every occurrence of a word:

1. Search the word in the document (Ctrl+F).
2. Click **Mark as annotations…** at the bottom of the search results.
3. Choose the kind of the mark, the color, and which results: all of them, those on this page or the selected one only.
4. Click the button at the bottom, for example **Highlight 12 results**.

All marks are one step that **Undo** removes. Many results are marked in the background; the tab shows the progress and the marking can be stopped.

## Delete annotations

To delete one annotation, click it and press **Delete**.

To delete more of them, click **Delete annotations** at the bottom of the panel **Insert**. The pointer becomes an eraser: click an annotation, or drag a rectangle around annotations. **Esc** ends it.

## The author of new annotations

Every new annotation stores the name of its author in the document, where anyone who opens the document can read it. By default the author is anonymous. To sign your annotations, choose **System user name** or **Custom name** in [Settings › Editing](/settings/editing#author-of-new-annotations); the custom name is set by [Custom author name](/settings/editing#custom-author-name). A change applies to the annotations you add from then on.

## Change, hide and print annotations

Click an annotation to select it. Its handles move it and change its size, its bar changes the color and the width, and a right click opens its menu with **Properties…**, **Hide on Page** and **Delete**. See [Edit annotations](/help/edit-annotations).

**View › Show annotations** hides all annotations and form fields in every document, or shows them again. The file does not change.

## When you cannot annotate

- **The document is locked.** Click the lock in its tab: **Unlock** allows changes, **Edit a Copy** opens a copy that you can annotate. **Annotate** and **Insert** are gray in a locked document.
- **The author did not allow changes.** When the document has an owner password, choose a mark in **Annotate** or anything in **Insert** except **Outline item**: PDF4QT asks for the owner password. After you enter it, start the mark again. Without the password you can only read, or ask the author for a file that allows comments. When no password can lift the restriction, **Annotate** and **Insert** are gray. See [The document does not allow it](/help/tools#the-document-does-not-allow-it).

The bar above a selected text offers only **Copy** in both cases.
