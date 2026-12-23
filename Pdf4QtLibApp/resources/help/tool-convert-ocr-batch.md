---
title: Batch Recognize Text
category: tools
order: 58
summary: make many scanned files searchable in one run
keywords: batch ocr, batch recognize text, bulk ocr, ocr folder, many files, multiple files, searchable pdf, scanned files, text layer, tesseract
related: /tools/convert.ocr-batch, /help/tool-convert-ocr, /help/ocr-languages, /help/tools
---
Batch Recognize Text runs the text recognition over a list of PDF files. Every file gets a copy with a searchable text layer, text exports, or both. The originals are never overwritten.

### Step by step

1. Add the files with **Add files…** or **Add folder…**, or drop them onto the table.
2. Choose in the right panel where the outputs go and what is written.
3. Check the languages of the text and choose the models.
4. Press **Start Batch**. The files are recognized one after another, the pages of a file in parallel.
5. The table shows the state of each file, the number of its words and the words to review. Double-click a finished row to open its result. When the batch has finished, **Open result** shows its summary.

### Files and folders

- **Add folder…** adds the PDF files of the folder itself, not of its subfolders. Links in the folder are not followed.
- The list holds at most 10,000 files. A file that is in the list already is not added again.
- **Remove the selected file** and **Clear the list** change only the list, never the files.

### Settings of the recognition

- The menu of the settings in the toolbar takes the resolution, the page layout, the preparation of the image, the restrictions and the user words from **Last settings of Recognize Text** or from a saved profile.
- **Pages that already have text** and **Pages with text and scanned images** have the same meaning as in [Recognize Text](/help/tool-convert-ocr). Drawn regions are not offered, because a batch has none.
- **Write results even if pages fail** is off: a file with a failed page writes nothing. Turn it on to keep the pages that succeeded.
- **Reduce resolution of large pages** lets a page too large for the memory be read with a lower resolution instead of failing.

### Names of the outputs and existing files

- The outputs go **Next to the original file** or **Into the folder** you choose. Their name is the name of the original with the **Suffix**, `_ocr` at first: `scan.pdf` gives `scan_ocr.pdf`.
- The suffix has at most 64 characters, none of `\ / : * ? " < > |`, and does not end with a dot or a space. Next to the original it cannot be empty.
- **Write the PDF with the text layer** is on. The scanned images are compressed without a loss, or stay as they are with **Do not change the images**.
- **Exports** adds the recognized text as Text, hOCR, ALTO or TSV files.
- **Skip files whose outputs already exist** is on, so a batch can be started again and only the missing files are done. When it is off and outputs exist, the tool asks before the start: **Skip Them** or **Overwrite**.
- Two files whose outputs would have the same name stop the start, as does an output that would replace a file of the list.

### Files that are skipped and why

The column Message of the table gives the reason:

- The outputs of the file already exist.
- The file needs a password. A batch asks for none: open the file and use Recognize Text.
- The permissions of the document do not allow what should be written. Without the permission to copy, the exports are not written; without the permission to change the document, the PDF is not written. A file for which nothing is left is skipped.

A file that cannot be read or recognized is marked as failed, and the batch goes on with the next one.

### Stop

**Stop** ends the file in work and writes nothing of it. The files finished before keep their outputs, the files not started yet keep the state Waiting. Closing the tab while a batch runs asks first: **Stop and Close** or **Continue**. A window has one tab of the batch.

### What the tool does not do

- Nobody reviews the words. Open a result in [Recognize Text](/help/tool-convert-ocr) to correct it.
- It never compresses the images with a loss: such a result has to be checked in a preview, which only Recognize Text has.
- It downloads no language models. Get them in **Manage…** before the start, see [Languages of text recognition](/help/ocr-languages).
- It is not available to AI assistants.
