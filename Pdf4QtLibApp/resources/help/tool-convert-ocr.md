---
title: Recognize Text (OCR)
category: tools
order: 57
summary: make scanned pages searchable by an invisible text layer
keywords: ocr, recognize text, text recognition, searchable pdf, scanned, make searchable, image to text, tesseract, read text from image, selectable text, text layer, digitize, review, hocr, alto, tsv, ocr project
related: /tools/convert.ocr, /help/tool-convert-ocr-batch, /help/tool-pages-prepare-scans, /help/ocr-languages, /help/tools
---
Recognize Text reads the text of scanned pages and writes it as an invisible layer over the picture of the page. The page looks the same, and its text can then be searched, selected and copied. Everything runs on this computer: neither the pages nor the recognized text are sent anywhere.

### Step by step

1. Check the languages of the text in the toolbar and the pages in the left panel.
2. Press **Recognize N Pages**. The document is not changed yet. **Stop** ends the run; the pages finished so far keep their results.
3. Look over the words the engine was not sure about in the tab **Review**. You can skip this step.
4. Press **Apply to PDF** and choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file. After the result is kept in the tab, Undo of the document removes the text layer in one step.

When some checked pages have no result yet, **Recognize Remaining N Pages** reads only those; **Recognize Again (N Pages)** repeats pages that have one.

### Choose the pages and languages

- The left panel offers all pages, the current page, the pages selected in Thumbnails or a range such as `1-3, 8`, narrowed by even, odd, portrait or landscape pages. Each page also has a check box; a check by hand turns the choice into a range.
- **Check Pages** checks pages by what they are: the visible pages, pages without text, pages with a text layer from PDF4QT, pages with errors or pages with words to review.
- The chips **Will be skipped**, **Attention** and **To review** show only such pages in the list.
- The button of the languages in the toolbar lists the installed languages. Check every language of the text, but no others: each one makes the recognition slower. The most important language is the first; Alt+Up and Alt+Down change the order. At most 32 languages can be checked.
- **Models** chooses between Fast, Standard and Quality. A language without a model of the chosen set is never replaced by another set: the tool says what is missing. See [Languages of text recognition](/help/ocr-languages).

### Pages that already have text

What happens with such pages is set in **Settings**, section **Recognition**. **Pages that already have text** decides about pages with digital text or with a text layer:

| Choice | What it does |
| --- | --- |
| Skip them | The pages are left out (the default) |
| Recognize only the drawn regions | Only the regions you drew are read; a region over the existing text is for export only |
| Replace the text layer from PDF4QT | Layers written by PDF4QT earlier are recognized again; other text is skipped |
| Recognize for export only | The text can be reviewed and exported, nothing is written into the PDF |

**Pages with text and scanned images** decides about pages that have both: **Skip them** (the default), **Recognize the images with the text masked**, which keeps the existing text and reads only the pictures, or **Recognize for export only**.

### Settings of the recognition

- **Page layout** says how the text lies on the page. Automatic finds columns and blocks itself; the other choices are a single column, a single block, a single line and sparse text. **Show all layouts** offers all 12.
- **Advanced** has the review threshold (80 of 100 by default), the number of parallel workers, the memory for images, a time limit for one page, allowed and forbidden characters, and your own words and patterns.
- The section **Image** prepares the picture for the engine. **Resolution** is 300 DPI by default; 400 or 600 DPI helps with small print, and a custom value can be 150 to 1200 DPI. **Straighten skewed pages (deskew)**, **Remove noise (mild)** and **Invert light text on dark** help with poor scans. These settings change only the working image, never the PDF; annotations and form fields are not part of it.
- The menu of profiles in the right panel saves the current settings under a name with **Save current as…** and loads them again.

### Regions and settings of one page

- **Regions** in the toolbar has **Add region** (read this area with its own type, order, languages and layout), **Add excluded region** (leave this area out) and, after the recognition, **Regions from blocks**. A page with a region to recognize is read only inside of its regions.
- Click a region to select it, drag it to move it, drag a corner to change its size. **Region properties…** changes its settings, Delete removes it.
- Two overlapping regions with different settings stop the start of the run: the tool names the page and both regions.
- **Page settings…** in the context menu of a page gives this page its own languages, layout and rotation. **Use common settings** removes them.
- For a photographed page, **Correct the perspective of this page** in the section **Image** and drag the four corners of the document. Only the working image is corrected; the page in the PDF stays as it is.

### Review the words

The tab **Review** lists the words of every recognized page. **Show** chooses which of them: all, the words to review, words below the threshold, words not found in the dictionary, corrected words and others. A click on a word on the page opens a small field for a quick correction.

- **Confirm and Next** saves the text of the word and goes to the next word to review. **Skip** goes on without a decision, **Not Text** marks a speck or a line the engine took for a word.
- **More** merges and splits words and lines, moves lines, inserts a missing word or line, changes the box of a word, confirms all words of a page and recognizes a word or a line again.
- The confidence is a score of the engine, not a probability, and a high score does not prove that nothing is missing. Look the pages over for lines that were not found.
- Undo and Redo work on the corrections, at most 200 steps back.
- When you recognize a page with your corrections again, the tool asks: **Keep Corrections (Skip Pages)** leaves such pages alone, **Recognize and Compare** shows both texts and lets you choose page by page.

> [!IMPORTANT] Correcting the text does not redact the image
> A word you correct or delete is still visible in the picture of the page. To remove sensitive content, use [Redact Content](/help/tool-protect-redact).

### Find and replace

The tab **Find** looks for a text in the recognized words of the current page, the checked pages or all results. **Find Next** goes to the next occurrence, also with Enter in the field. **Replace All…** lists the occurrences first and then replaces them as one step of Undo. In a long document it shows its progress; **Stop** then leaves every word as it was. Only the invisible text changes, never the picture. A replacement with a space is refused when the text you search for has none, because one word would become two.

### Write the text layer

**Apply to PDF** writes the results of the checked pages. When no checked page has a result, it writes all pages that have one. The section **Output** of the settings decides how:

- **Write only reviewed words** leaves out the words you have not confirmed or corrected.
- **Keep review data in the document** stores the confidence and your corrections in the PDF, so the review can go on after the file is opened again. The file gets larger.
- **Compress scanned images** is off at first. Lossless never changes how the page looks. **Black and white text scans** and **Custom** can change the pictures, so they must be confirmed in **Preview…** before the layer is written.

**Remove the text layer from PDF4QT…** in the menu **Project** removes the layer from the checked pages again. The text of other programs stays.

### Export

The menu **Export** saves the recognized text as a file, without a change of the PDF:

| Format | File |
| --- | --- |
| Plain text (TXT) | The text in reading order, UTF-8 |
| hOCR (HTML) | Words with their boxes and confidence |
| ALTO XML 4 | Layout and text for digital libraries |
| TSV | A table of words, compatible with Tesseract |

The export takes the checked pages, the current page or all results, as one file or as one file per page. It needs the permission to copy the content of the document.

### OCR projects

Results that were not written or saved are lost when the tool closes; it asks before that. **Save project…** in the menu **Project** keeps the settings, the results and your corrections in a file `.ocrproj`; **Open project…** loads it again, so the work can go on another day. The project does not contain the PDF. Like the export, saving it needs the permission to copy the content of the document. When pages of the document have changed since, the tool asks whether to load only the matching pages, or all of them for review and export.

> [!WARNING] A project is readable
> The project and the exported files hold the recognized text without encryption, also when the document is encrypted. Save them only where the text may be read.

### Keyboard

| Keys | What they do |
| --- | --- |
| + and −, 0 | Zoom in and out, fit the page |
| Ctrl+F | The tab Find |
| Enter or F2 on the page | The field of the current word; Esc closes it |
| Enter | Confirm and Next |
| Shift+Enter | Previous |
| Ctrl+Right | Skip |
| Ctrl+Delete | Not Text |
| F2 in the review | The field Text |
| Alt+M | More |
| R, Shift+R | The next and the previous region of the page |
| Delete | Removes the selected region |

A region can be drawn without a mouse. Choose **Add region** or **Add excluded region** and press an arrow key: a crosshair appears in the middle of the visible part of the page. The arrows move it by 1 pixel of the view, with Shift by 10 and with Ctrl by 100. Enter or Space sets the first corner and then the opposite one, which adds the region. Backspace goes one step back, Esc ends the drawing without a region.

### Signed and protected documents

- A signed document can get the text layer, but the change may invalidate its signatures; a copy leaves the original with its signatures untouched.
- A document certified without permitted changes is for export only. Any other certified document, and a document that declares PDF/A or PDF/UA, can only be saved as a copy, which is an ordinary PDF.
- A document that does not allow changes asks for its owner password before the layer is written. Without it the text can still be reviewed, and exported when copying is allowed.
- In a tagged document the layer is written as an artifact; the tags stay as they are.

### What the tool does not do

- It does not make editable text of a scan: the picture stays, the text lies invisibly over it.
- It does not straighten, split or crop the pages of the PDF. [Prepare Scanned Pages](/help/tool-pages-prepare-scans) does; run it before the recognition.
- It adds no tags, so a scan does not become an accessible document.
- It does not read handwriting reliably.
- For many files at once use [Batch Recognize Text](/help/tool-convert-ocr-batch).

### Assistants

The tool is available to AI assistants through the action `ocr` (see [AI tools](/help/ai-tools)). An assistant can write the text layer, or only read the recognized text of at most 50 pages in one request. Nobody reviews the words of an assistant's run, and a missing language model is never downloaded for it. While this tool holds results of yours that were not written, or while a form field is open for editing, an assistant cannot write into the document. A locked document, an XFA form shown as pages and a document with locked attachments give an assistant neither a layer nor their text.
