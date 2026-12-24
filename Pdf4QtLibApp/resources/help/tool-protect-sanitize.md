---
title: Remove Hidden Data
category: tools
order: 50
summary: Remove the data a reader does not see, before you share a document.
keywords: hidden data, metadata, delete metadata, sanitize, clean a document, privacy, anonymous, remove author, my name in the file, document info, comments, delete all comments, attachments, bookmarks, ocr text, before sending
related: /tools/protect.sanitize, /tools/protect.redact, /tools/protect.remove-links, /help/tools
---
A PDF file says more than its pages: who wrote it, in which program and when, what the reviewers noted, which files are attached. Remove Hidden Data shows what a document contains and removes what you check. Use it before you send or publish a document.

The text and the pictures of the pages stay. To remove something you can see on a page, use [Redact Content](/help/tool-protect-redact).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Remove Hidden Data**. Or press **Ctrl+K**, type *hidden data* and choose the document on the page of the tool.
2. The tool looks through the document. **Kinds found** on the left says how many kinds of hidden data it has. A kind with the tag **Not found** is not there and cannot be checked.
3. Check in the middle what you want to remove. **Preset** in the toolbar checks a whole set at once, see [Presets](#presets).
4. Click **Remove Hidden Data** (or press **Ctrl+Enter**).
5. The right panel shows what was removed, and the size of the file before and after.
6. Choose what to do with the result. **Save as a copy** is recommended; the name of the copy ends with *_clean*. Send this copy, the original still has all its data.

### What can be removed

| Kind | What goes |
| --- | --- |
| **Document info** | The author, the title, the subject, the keywords, the program that made the document, and the dates |
| **All metadata** | All XMP metadata: a description of the document, of its pages, pictures and fonts, meant for programs. It often repeats the author and the title |
| **Comments and markup** | Notes, highlights, underlines, text boxes, stamps, drawings and other comments with their replies. **They disappear from the pages too**, so keep them when somebody wrote a part of the content as a text box |
| **File attachments** | The files attached to the document and to its comments |
| **Outline** | The bookmarks |
| **Page labels** | A special numbering of the pages, such as i–xii and then 1–1,580. The pages are then numbered from 1 |
| **Embedded search index** | A list of words some programs store in the file for a faster search |
| **Page thumbnails** | Small pictures of the pages stored in the file. They can show an older look of a page |
| **Invisible text (OCR layer)** | The recognized text behind scanned pages. Without it you cannot search these pages, copy their text or have them read aloud |
| **Signature fields** | The fields with the digital signatures, the names, the reasons and the certificates. Shown only when the document has them |

### Presets

A preset only checks the list, nothing is removed yet. You can change it afterwards; the button then says **Preset: Custom**.

| Preset | What it checks |
| --- | --- |
| **Standard** | Everything except the invisible text and the signature fields. The tool starts with it for the first time, later with what you used the last time |
| **Before sending** | Document info, metadata, comments, search index and thumbnails. Attachments, bookmarks and page labels stay |
| **Before publishing** | The same and the attachments |
| **Everything** | Every kind, also the invisible text and the signature fields |
| **Clear all** | Nothing, choose by hand |

### What the tool does not remove

The tool removes only the kinds in the table above. Look yourself for the rest:

- what is filled in **form fields**,
- **links** – use [Remove External Links](/help/tool-protect-remove-links),
- hidden **layers**, see the panel **Layers** of the document,
- scripts of the document,
- text you cannot see because it is white or covered by a picture – mark such a place in [Redact Content](/help/tool-protect-redact),
- content outside the visible part of a page,
- the **name of the file**.

The copy made by [Redact Content](/help/tool-protect-redact) contains only the visible pages: no form fields, links, scripts, hidden layers, nor content outside the pages. But its text cannot be searched any more.

### What happens to the file

- The whole file is written anew. Older versions of the pages that a PDF file can keep inside are not copied, so what was removed is really gone.
- A signed document can be saved only as a copy, and the signatures of the copy are not valid. Check **Signature fields** to remove them completely.
- A declaration of PDF/A (archives) or PDF/UA (accessible documents) is removed.
- A password and the restrictions of the document stay.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Remove Hidden Data** is gray | Nothing is checked, or the document has nothing hidden (**Nothing hidden was found**). The status bar says which |
| *Search and copy will stop working on … pages* | You checked the invisible text of scanned pages. Uncheck it to keep the document searchable |
| *The XMP metadata of the document cannot be read* | Check **All metadata** too; the metadata are then removed as a whole |
| *The permissions of the document do not allow changing its annotations and form fields* | Uncheck the kinds the message names, or unlock the document with its owner password |
| **Owner password for …** | The author does not allow changes. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
