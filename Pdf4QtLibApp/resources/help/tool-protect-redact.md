---
title: Redact Content
category: tools
order: 45
summary: Permanently remove text, images and areas from a copy of the document.
keywords: redact, redaction, black out, blacken, black bar, remove text, delete text, erase, censor, anonymize, personal data, hide a name, hide information, cover, permanently remove, search and redact
related: /tools/protect.redact, /tools/protect.sanitize, /tools/protect.password, /help/tools
---
Redact Content removes names, numbers, pictures or whole pages for good, for example before you publish a document. You mark what should disappear, and PDF4QT creates a **new copy** without it. The content is really gone from the copy, it is not only covered by a black bar.

> [!WARNING] The open document still contains everything
> The tool changes only the copy. Send the file whose name ends with *_REDACTED*, never the original.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Redact Content**. Or press **Ctrl+K**, type *redact* and choose the document on the page of the tool.
2. Mark what should disappear, see [Mark the content](#mark-the-content). Each mark is shown in red on the page and listed under **Marked areas** on the left.
3. Click **Keep** in the toolbar and uncheck what the copy should not take over, see [Title, metadata and outline](#title-metadata-and-outline). **The title and the metadata, for example the name of the author, are kept by default.**
4. If you like, click **Fill** and choose the color of the removed areas: **Black** (the default), **White**, **Custom color…** or **No fill**.
5. Click **Preview result** at the top of the right panel and look through the pages: the marked areas are filled as they will be in the copy. **Marks** goes back.
6. Click **Create Redacted Copy** (or press **Ctrl+Enter**). PDF4QT makes the copy and checks it. No file is written yet.
7. In the dialog **The redacted copy is ready**, enter the file name, choose the folder by **Browse…** and click **Save Redacted Copy**.
8. The copy opens in a new tab. **Read it through before you send it.** Look also at its name and its title: they can contain what you removed from the pages.

### Mark the content

| Button | How to mark |
| --- | --- |
| **Area** | Drag a rectangle over the text, picture or signature. Right for scanned pages and pictures too |
| **Text** | Drag over the text, as when you select it. A page without text says *This page has no text. Mark the area instead.* |
| **Pages…** | Choose [the pages](/help/tools#choose-pages) and click **Mark … Pages**. A marked page becomes a blank page of the same size |
| **Search…** | Finds a text in the whole document, see [Redact every occurrence of a word](#redact-every-occurrence-of-a-word) |

**Area** and **Text** stay on, so you can make more marks one after another. Click the button again or press **Esc** to end it.

Make an area a little larger than the content, so no part of a letter is left.

To change the marks, end **Area** or **Text** first:

- Click a mark on the page or in the list to select it.
- Drag an area to move it, drag its handles to resize it. The arrow keys move it by 1 point, with **Shift** by 10 points. **Ctrl+drag** makes a copy of it on the page.
- The mark of a text or of a page cannot be changed, only removed.
- The **×** in the list or **Delete** removes a mark. **Clear All** removes all of them after a question, also those the document had before.
- **Undo** (Ctrl+Z) takes back the last mark.

### Redact every occurrence of a word

1. Click **Search…**. The left panel changes to **Search and mark**.
2. Type the text and press **Enter**.
3. All matches are selected. Click a match to see it on its page; a click also takes it out of the selection or back in. **Select all** selects them again.
4. Click **Mark … Selected Matches**.
5. Repeat it for other forms of the word, then click **Back to Marked Areas**.

| Option | What it does |
| --- | --- |
| **Match case** | *Novak* does not find *NOVAK* |
| **Whole words** | *art* does not find *part* |
| **Across line breaks** | Finds a phrase also when a line ends inside it. Turn it on for names and other phrases of more words |
| **Regular expression** | The text is a pattern, for example `\d{3}-\d{4}` finds numbers such as 555-0123 |

A word divided by a hyphen that the program put at the end of the line is always found (**Ignore soft hyphens** is always on).

> [!IMPORTANT] The search finds only text
> It does not find a name in a picture, in a scan without recognized text, or misspelled. Look through the pages yourself. At most 10,000 matches are listed; when there are more, a note says so – search for a longer text.

PDF4QT does not remember what you searched for.

### Title, metadata and outline

| Keep | What it is | By default |
| --- | --- | --- |
| **Document title** | The title in the properties of the document | Kept |
| **Metadata** | The author, the subject, the keywords, the dates and the programs that made the document | Kept |
| **Outline** | The bookmarks. They often repeat the headings of the pages | Not copied |

Uncheck all three unless you know that they contain nothing secret. When a kept title, metadata or outline still contains a word you removed, the dialog with the result warns you. The warning compares whole words only, so look yourself too. PDF4QT remembers your choice for the next time, so look at the right panel under **Result** each time.

### What the copy does not contain

- Everything under the marks: text, the part of a picture, drawings.
- What lies outside the visible part of a page.
- **Comments, highlights and stamps, and form fields with what is filled in them**, also where you did not mark them. **Preview result** does not show them either. If the reader needs a filled-in value, write it to the recipient in another way.
- Links, attached files, digital signatures, layers that are hidden now, and the structure for assistive technologies. PDF/A and PDF/UA are not declared.
- **The password and the restrictions.** The copy is not encrypted, although the original was. In the dialog with the result, choose **Protect with Password** under **Then continue with** to protect it again.

> [!NOTE] Text becomes shapes
> The text of the copy looks the same, but it is drawn as shapes: it cannot be searched, selected, copied or read aloud. To make it searchable, use [Recognize Text](/help/tool-convert-ocr) on the copy.

### Finish later

The marks are saved with the document as redaction annotations, so you can continue another day, and other programs show them too. When you leave the tool with new marks, it asks:

- **Keep Marks and Close** leaves them in the document. Save the document to keep them.
- **Remove New Marks** removes only the marks you made now; those the document had before stay.
- **Back to Redacting** returns to the tool.

Marks made by another program work here too. A text such a mark wants to show over the area is not drawn into the copy.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Create Redacted Copy** is gray | Nothing is marked yet |
| *The redacted copy was not created* | The check found something left under a mark, or could not check the copy. No file was made, so nothing leaked. The message names the page: mark a larger area there, or the whole page |
| *The copy still contains a redacted word* | Click **Discard result**, uncheck the named part in **Keep** on the toolbar and create the copy again |
| **Rendering issues** in the result | Some content of a page could not be drawn, so it is missing in the copy. Compare that page with the original |
| *Locked mark selected* | The mark is locked against changes. It is redacted as the others, but it cannot be moved or removed |
| *A document can have at most 10,000 marks* | Mark whole pages, or redact the document in parts |
| **Owner password for …** | The author does not allow changing or copying. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |

### Command line

PdfTool creates the copy from the marks saved in a document. The title, the metadata and the outline are left out unless you add `--redact-copy-title`, `--redact-copy-metadata` or `--redact-copy-outline`:

```
pdftool redact input.pdf output.pdf
```
