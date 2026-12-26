---
title: Object Inspector
category: tools
order: 81
summary: Browse the internal objects of the PDF file.
keywords: object inspector, objects, streams, content stream, dictionary, pdf syntax, developer, debug, xref, trailer, catalog, internal structure, hex dump, look inside a pdf, raw
related: /tools/review.object-inspector, /tools/review.statistics, /tools/review.report, /help/tools
---
Object Inspector shows what a PDF file is made of inside: its objects, their entries and the data stored in them. It is meant for developers and for people who look for the cause of a problem in a file. Nothing in the document changes.

For ordinary questions you do not need it: [Document properties](/help/document-properties) show the title, the fonts and the security, [Document Statistics](/help/tool-review-statistics) what makes the file big.

### A PDF file in one minute

- A PDF file is a set of numbered **objects**. `12 0 R` is a *reference* – a link to the object number 12.
- A **dictionary** is a list of named entries, for example `/Type /Page`. An **array** is a list of values in brackets.
- A **stream** is a dictionary with data: the drawing commands of a page, an image, a font.
- The **trailer** is the starting point. Its entry `/Root` leads to the *catalog*, and from there the entry `/Pages` leads to the pages.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Object Inspector**. Or press **Ctrl+K**, type *object* and choose the document on the page of the tool.
2. Choose what the tree at the left shows by the first button of the toolbar. It has the name of the current view, **Document** at first.
3. Click the arrow of a row to open the object. The text says what it is, for example *Dictionary [6 items]*.
4. Click a row. The middle, **Contents**, shows the object; the right panel shows its reference, its type and a short description.
5. Click **Close** when you are done.

### Views

| View | What the tree shows |
| --- | --- |
| **Document** | Everything, starting from the trailer |
| **Pages**, **Content Streams**, **Graphic States**, **Color Spaces**, **Patterns**, **Shadings**, **Images**, **Forms**, **Fonts**, **Actions**, **Annotations** | The objects of one kind. A kind the document does not contain is not listed. **Forms** are reusable pieces of drawing, not forms to fill in |
| **Object List** | Every object of the file once, by its number. References are not followed there |

Examples:

- *Which font is used here?* Choose **Fonts** and open an object; `/BaseFont` is its name.
- *What draws this page?* Choose **Pages**, open the page and click its entry `/Contents`.
- *What is the object 45?* Choose **Object List** and scroll to `45 0 R`.

In the view **Document** an object is opened only once. At other places its reference is shown without the arrow – otherwise the tree would never end, because a page leads to its parent and back. Click such a reference: the object is shown in the middle all the same.

### Contents

- A dictionary, an array or a value is shown in PDF syntax, as it would be written in the file.
- A stream is decoded: a text is shown as text, other data as a hex dump (the bytes as numbers with the letters beside them). Only the first 1 MB is shown.
- An image is shown as a picture. The right panel adds its size, bits per component, color space and filter (the way it is compressed).
- The row **Stored** at the right appears when the object is packed together with others in an *object stream*, which makes a file smaller.

To copy, select a part of the contents and press **Ctrl+C**, or right-click and choose **Copy**. Without a selection the whole shown content is copied. **Select All** (**Ctrl+A**) selects everything.

### Compare two objects

1. Click the first object and then **Pin** in the toolbar. The object gets a tab of its own beside **Current Object**.
2. Click **Current Object** and choose the other object in the tree.
3. Switch between the two tabs.

A pinned tab keeps what it showed, also when the document changes. **Unpin** closes the pinned tab you are looking at. At most 16 objects can be pinned; pinned tabs are not kept after you close the tool.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Reading the objects…* | A large document takes a moment, wait |
| *The stream cannot be decoded* | The data are damaged, or they use an unknown compression; the message names the filter. A stream with more than 256 MB of data is not decoded |
| *The image cannot be shown* | The image is damaged or too large |
| **Copy** asks for the owner password | The document does not allow copying its content. You can still look at it. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
| **Pin** is gray | No object is chosen, or a pinned tab is shown. Click **Current Object** first |

A locked document can be inspected too. To write all objects into a file, use **Structure as XML** of [Document Report](/help/tool-review-report).

### Assistants

An AI assistant can read the objects of a document, see [What assistants can do](/help/ai-tools).
