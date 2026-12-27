---
title: Recognize Text (OCR)
category: tools
order: 57
summary: Make scanned pages searchable by an invisible text layer.
keywords: ocr, recognize text, text recognition, searchable pdf, scanned, make searchable, image to text, tesseract, read text from image, selectable text, text layer, digitize, review, hocr, alto, tsv, ocr project, scan, search a scan, copy text from a scan, photographed page, picture of text, remove text layer, correct recognized text
related: /tools/convert.ocr, /help/tool-convert-ocr-batch, /help/tool-pages-prepare-scans, /help/ocr-languages, /help/tools
---
Recognize Text reads the text of scanned pages and writes it as an invisible layer over the picture of the page. The page looks the same, and its text can then be searched, selected and copied. Use it when the search (Ctrl+F) finds nothing in a scan and no text can be selected. Everything runs on this computer: neither the pages nor the recognized text are sent anywhere.

### Step by step

1. Open the scanned document (to make one from paper, use [Scan to PDF](/help/tool-convert-scan)), click Tools in its toolbar and choose Recognize Text (OCR). Or press Ctrl+K, type *ocr* and choose the document on the page of the tool. The list of the pages is at the left, the page in the middle, the settings at the right.
2. Click the languages in the toolbar (the button shows for example *English*) and check the languages of the text. This is the most important setting: with a wrong language the result has many errors.
3. Check the pages in the left panel. All pages are checked at first. Pages that have text already are skipped by themselves; the line below the name of a page says why.
4. Click **Recognize N Pages**, the blue button in the toolbar (N is the number of the pages). The right panel shows the progress and the time that is left. The document is not changed yet. **Stop** ends the run; the pages finished so far keep their results.
5. A card at the top of the right panel says how many pages and words were recognized. Click **Review N Words** there, or open the tab **Review**, and look over the words the engine was not sure about. You can skip this step: it only improves the text.
6. Click **Apply to PDF**, now the blue button in the toolbar. Choose what to do with the result: keep it in this tab, save it as a copy or overwrite the original file, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). When you keep it in this tab, save the document by Ctrl+S; Undo of the document removes the text layer in one step.
7. Try it: press Ctrl+F in the document and search for a word you see on a page.

When some checked pages have no result yet, **Recognize Remaining N Pages** in the right panel reads only those; **Recognize Again (N Pages)** in the tab **Settings** repeats pages that have one, for example after you changed the settings.

### Frequent tasks

| What you want | What to do |
| --- | --- |
| Get the text only, leave the PDF as it is | Recognize the pages and choose *Plain text (TXT)…* in the menu **Export**. Then click **Cancel** and, when the tool asks, **Discard** |
| Read only a part of a page | **Add region** in the menu **Regions**, then drag a rectangle around the part |
| Read a page that lies on its side | Turn on **Detect the orientation automatically** in **Settings**, section **Image**, or set the rotation in **Page settings…** of the page. To turn the page itself, use [Rotate Pages](/help/tool-pages-rotate) |
| Improve a page with many errors | Check only this page, change the resolution, the layout or the models and click **Recognize Again (N Pages)** |
| Recognize one word or line again | Select the word in the tab **Review** and choose **Recognize again…** in the menu **More** |
| Go on another day | **Save project…** in the menu **Project** |
| Replace a bad text layer | From PDF4QT: **Replace the text layer from PDF4QT**, see below. A layer of another program cannot be replaced |
| Recognize many files | [Batch Recognize Text](/help/tool-convert-ocr-batch) |

### Choose the pages and languages

- The left panel offers all pages, the current page, the pages selected in Thumbnails or a range such as `1-3, 8`, narrowed by even, odd, portrait or landscape pages. Each page also has a check box; a check by hand turns the choice into a range. A click on a page shows it in the middle.
- **Check Pages** checks pages by what they are: the visible pages, pages without text, pages with a text layer from PDF4QT, pages with errors or pages with words to review.
- The chips **Will be skipped**, **Attention** and **To review** show only such pages in the list. After a run, **Attention** has the pages that failed, were skipped, have no text or have changed since.
- A right click on a page checks or unchecks it, checks only this page, recognizes it again or opens **Page settings…**.
- The button of the languages in the toolbar lists the installed languages; type into its field to find one. Check every language of the text, but no others: each one makes the recognition slower. The most important language is the first; Alt+Up and Alt+Down change the order. At most 32 languages can be checked. **Manage OCR languages…** at the end of the list downloads others.
- **Models** in **Settings**, section **Recognition**, chooses between Fast, Standard and Quality. Fast is enough for most scans. A language without a model of the chosen set is never replaced by another set: the tool says what is missing. See [Languages of text recognition](/help/ocr-languages).

### Pages that already have text

A page made by a program (not scanned) has its text already and needs no recognition; the tool skips it. What happens with such pages is set in **Settings**, section **Recognition**. **Pages that already have text** decides about pages with digital text or with a text layer:

| Choice | What it does |
| --- | --- |
| Skip them | The pages are left out (the default) |
| Recognize only the drawn regions | Only the regions you drew are read; a region over the existing text is for export only |
| Replace the text layer from PDF4QT | Layers written by PDF4QT earlier are recognized again; other text is skipped |
| Recognize for export only | The text can be reviewed and exported, nothing is written into the PDF |

**Pages with text and scanned images** decides about pages that have both: **Skip them** (the default), **Recognize the images with the text masked**, which keeps the existing text and reads only the pictures, or **Recognize for export only**.

### Settings of the recognition

You can leave these settings as they are for the first run. They are in the tab **Settings**, sections **Recognition** and **Image**.

- **Page layout** says how the text lies on the page. Automatic finds columns and blocks itself; the other choices are a single column, a single block, a single line and sparse text (a form or a poster). **Show all layouts** offers all 12.
- **Advanced** has the review threshold (80 of 100 by default): words with a lower score are offered in **Review**. It also has the number of parallel workers and the memory for images (more of them are faster, but the computer has less for other programs), a time limit for one page (none at first), allowed and forbidden characters (for example only digits), and your own words and patterns, one per line.
- The section **Image** prepares the picture for the engine. **Resolution** is 300 DPI by default; 400 or 600 DPI helps with small print, and a custom value can be 150 to 1200 DPI. **Straighten skewed pages (deskew)**, **Remove noise (mild)** and **Invert light text on dark** help with poor scans; they are off at first. **Reduce resolution of large pages** (on at first) reads a page too large for the memory with a lower resolution; when it is off, such a page is skipped. These settings change only the working image, never the PDF; annotations and form fields are not part of it.
- To see what the engine sees, choose **Working image** or **Side by side** in the menu **View**.
- The list **Profile** in the section **Recognition** saves the current settings under a name with **Save current as…** and loads them again.

### Regions and settings of one page

Usually you need no regions: the layout Automatic finds the text by itself. Draw them when a page has parts that disturb the recognition, or when you want only a part of it.

- **Regions** in the toolbar has **Add region** (read this area with its own type, order, languages and layout), **Add excluded region** (leave this area out) and, after the recognition, **Regions from blocks**. A page with a region to recognize is read only inside of its regions.
- Click a region to select it, drag it to move it, drag a corner to change its size. **Region properties…** changes its settings, Delete removes it.
- Two overlapping regions with different settings stop the start of the run: the tool names the page and both regions.
- **Page settings…** in the context menu of a page gives this page its own languages, layout and rotation. **Use common settings** removes them.
- For a photographed page, turn on **Correct the perspective of this page** in the section **Image** and drag the four corners of the document on the page. Enter confirms them, Esc cancels; **Set Corners** lets you change them later. **Apply to Checked Pages** uses the same corners for the checked pages of the same size. Only the working image is corrected; the page in the PDF stays as it is.

### Review the words

1. Open the tab **Review**. It lists the words of every recognized page. Leave **Show** on *Words to review*, or choose all words, words below the threshold, words not found in the dictionary, corrected words and others.
2. Click the first word. The panel shows the picture of the word in its line and, below it, the field **Text** with what was recognized. The word is also marked on the page.
3. Compare them. If the text is right, press Enter. If not, correct it and press Enter. The next word to review follows by itself.
4. Go on to the last word, or stop at any time and click **Apply to PDF**: the words you have not reviewed are written as they were recognized.

You can also click a word on the page: a small field opens for a quick correction. The menu **View** switches the marks of the words on and off and has a legend of their colors.

- **Confirm and Next** saves the text of the word and goes to the next word to review. **Skip** goes on without a decision, **Not Text** marks a speck or a line the engine took for a word.
- The field **Line** changes the text of the whole line. **Previous** returns to the word before, **Restore Original** brings back what was recognized.
- **More** (Alt+M) merges and splits words and lines, moves lines, inserts a missing word (**Insert word after…**) or line (**Add text line…**), changes the box of a word (**Edit box**), confirms all words of a page (**Confirm all on page…**) and recognizes a word or a line again (**Recognize again…**).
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
- **Compress scanned images** is off at first. Turn it on to make the file smaller: Lossless never changes how the page looks. **Black and white text scans** and **Custom** can change the pictures, so they must be confirmed in **Preview…** before the layer is written.

**Remove the text layer from PDF4QT…** in the menu **Project** removes the layer from the checked pages again. The text of other programs stays.

### Export

The menu **Export** saves the recognized text as a file, without a change of the PDF:

| Format | File |
| --- | --- |
| Plain text (TXT) | The text in reading order, UTF-8 |
| hOCR (HTML) | Words with their boxes and confidence |
| ALTO XML 4 | Layout and text for digital libraries |
| TSV | A table of words, compatible with Tesseract |

Choose the format and the dialog **Export recognized text** opens. Under **Pages** choose the checked pages, the current page or all results, then set the options of the format, the file name and the folder, and click the button at the bottom. **One file per page** writes the pages separately. For plain text, **Preserve lines** keeps the lines of the page, and **Page separator** says what is written between the pages. At the end **Open File** and **Show in Folder** show the result.

The export needs the permission to copy the content of the document.

### OCR projects

Results that were not written or saved are lost when the tool closes; it asks before that. **Save project…** in the menu **Project** keeps the settings, the results and your corrections in a file `.ocrproj`; **Open project…** loads it again, so the work can go on another day. The project does not contain the PDF: open the project like a document (Ctrl+O) or from the file manager, and PDF4QT opens the PDF beside it with Recognize Text, or asks where the PDF is. Like the export, saving it needs the permission to copy the content of the document. When pages of the document have changed since, the tool asks whether to load only the matching pages, or all of them for review and export.

> [!WARNING] A project is readable
> The project and the exported files hold the recognized text without encryption, also when the document is encrypted. Save them only where the text may be read.

### Keyboard

| Keys | What they do |
| --- | --- |
| + and −, 0 or P | Zoom in and out, fit the page |
| Space in the list of the pages | Checks or unchecks the selected pages; Ctrl+A selects all |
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

In **Edit box** the arrows move the box of the word by 1 pixel of the view, with Shift by 10; with Ctrl they change its size, with Ctrl and Shift by 10 pixels. Enter ends the change. While you set the corners of a photographed page, Tab goes to the next corner and Shift+Tab to the previous one, the arrows move it, with Shift by 10 pixels.

### Signed and protected documents

- A signed document stays signed: the layer is added after the signed part of the file, and the signature then shows that the document was changed after signing. Some kinds of signatures may become invalid; a copy leaves the original untouched.
- A document certified without permitted changes is for export only. Any other certified document, and a document that declares PDF/A or PDF/UA, can only be saved as a copy, which is an ordinary PDF.
- A document that does not allow changes asks for its [owner password](/help/tools#the-document-does-not-allow-it) before the layer is written. Without it the text can still be reviewed, and exported when copying is allowed.
- In a tagged document the layer is written as an artifact; the tags stay as they are.

### When something does not work

| What you see | What to do |
| --- | --- |
| The button says *Recognize 0 Pages* and is gray | No page is checked, or every checked page is skipped, because it has text already. See the chip **Will be skipped** and the section *Pages that already have text* |
| *No language is checked* | Check a language in the toolbar |
| *… models are not installed* | Click **Manage OCR Languages…** and download them, or choose Fast in **Models** |
| Many wrong words | Check the languages first. Then try 400 DPI, **Straighten skewed pages (deskew)** and the models Quality. A poor scan is best scanned again with 300 DPI |
| *no text was found, although the page is not empty* | Try a different resolution, language or layout, or turn off **Detect blank pages** |
| Text of columns or of a table is mixed | Draw a region for each column and set their order, or choose another **Page layout** |
| *… overlapping regions* | Move or resize one of the two regions, or give both the same settings |
| *Skipped, too large* | Choose a lower **Resolution**, or turn on **Reduce resolution of large pages** |
| Some pages failed | The card of the result says how many. Its button checks only the failed pages; change the settings and recognize them again |
| *The text layer was not written* | The document was not changed. The message names the page and the reason; its button unchecks this page and writes the others |
| *Lossy compression is not confirmed* | Click **Preview…** in the section **Output** and confirm the pictures there, or choose Lossless |
| **Apply to PDF** or **Export** stays gray | Recognize the pages first. A certified document can be for export only; a document that does not allow copying cannot be exported |
| The recognition takes too long | Uncheck languages you do not need, use the models Fast and 300 DPI |

### What the tool does not do

- It does not make editable text of a scan: the picture stays, the text lies invisibly over it.
- It does not straighten, split or crop the pages of the PDF. [Prepare Scanned Pages](/help/tool-pages-prepare-scans) does; run it before the recognition.
- It adds no tags, so a scan does not become an accessible document.
- It does not read handwriting reliably.
- For many files at once use [Batch Recognize Text](/help/tool-convert-ocr-batch).

### Assistants

The tool is available to AI assistants through the action `ocr` (see [What assistants can do](/help/ai-tools)). An assistant can write the text layer, or only read the recognized text of at most 50 pages in one request. Nobody reviews the words of an assistant's run, and a missing language model is never downloaded for it. While this tool holds results of yours that were not written, or while a form field is open for editing, an assistant cannot write into the document. A locked document, an XFA form shown as pages and a document with locked attachments give an assistant neither a layer nor their text.
