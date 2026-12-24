---
title: Batch Recognize Text
category: tools
order: 58
summary: Make many scanned files searchable in one run.
keywords: batch ocr, batch recognize text, bulk ocr, ocr folder, many files, multiple files, searchable pdf, scanned files, text layer, tesseract, many scans, whole folder, archive of scans, text export of many files
related: /tools/convert.ocr-batch, /help/tool-convert-ocr, /help/ocr-languages, /help/tools
---
Batch Recognize Text runs the text recognition over a list of PDF files. Every file gets a copy with a searchable text layer, text exports, or both. The originals are never overwritten. For one document, and when you want to check the words, use [Recognize Text](/help/tool-convert-ocr).

### Step by step

1. Open [Tools](/tools) in the sidebar of the Home tab, click Batch Recognize Text and then *Open Batch Recognize Text*. Or press Ctrl+K and type *batch*. The tool opens in its own tab; no document has to be open.
2. Add the files with **Add files…** or **Add folder…**, or drop them onto the table.
3. In the left panel choose where the outputs go (**Where**) and what is written (**What**). At first each file gets a copy next to the original with `_ocr` in its name.
4. In the right panel check the **Languages** of the text and choose the **Models**. This is the most important setting: with a wrong language the result has many errors. All files use the same languages.
5. Click **Start Batch**. The files are recognized one after another, the pages of a file in parallel. The card in the right panel shows the progress. You can work in other tabs meanwhile.
6. The table shows the state of each file, the number of its words and the words to review; the column **Message** says why a file was skipped or failed. Double-click a finished row to open its result. When the batch has finished, **Open result** shows its summary.

Try one or two files first. When their text is good, add the rest: the finished files are left out by themselves.

### Files and folders

- **Add folder…** adds the PDF files of the folder itself, not of its subfolders. Links in the folder are not followed.
- The list holds at most 10,000 files. A file that is in the list already is not added again.
- **Remove the selected file** and **Clear the list** change only the list, never the files.

### Settings of the recognition

- The settings in the right panel are only those a batch needs most. The menu of the settings in the toolbar (*Last settings*) takes the resolution, the page layout, the preparation of the image, the restrictions and the user words from **Last settings of Recognize Text** or from a saved profile. To change them, set them in Recognize Text, or save them there as a profile. **Settings in use** shows what the batch will use.
- **Pages that already have text** and **Pages with text and scanned images** have the same meaning as in [Recognize Text](/help/tool-convert-ocr). Drawn regions are not offered, because a batch has none.
- **Write results even if pages fail** is off: a file with a failed page writes nothing. Turn it on to keep the pages that succeeded.
- **Reduce resolution of large pages** is off. It lets a page too large for the memory be read with a lower resolution instead of failing.

### Names of the outputs and existing files

- The outputs go **Next to the original file** or **Into the folder** you choose. Their name is the name of the original with the **Suffix**, `_ocr` at first: `scan.pdf` gives `scan_ocr.pdf`.
- The suffix has at most 64 characters, none of `\ / : * ? " < > |`, and does not end with a dot or a space. Next to the original it cannot be empty.
- **Write the PDF with the text layer** is on. The scanned images are compressed without a loss, or stay as they are with **Do not change the images**.
- **Exports** adds the recognized text as Text, hOCR, ALTO or TSV files.
- **Skip files whose outputs already exist** is on, so a batch can be started again and only the missing files are done. When it is off and outputs exist, the tool asks before the start: **Skip Them** or **Overwrite**.
- Two files whose outputs would have the same name stop the start, as does an output that would replace a file of the list.

### Files that are skipped and why

The column **Message** of the table gives the reason:

- The outputs of the file already exist.
- The file needs a password. A batch asks for none: open the file and use Recognize Text.
- The permissions of the document do not allow what should be written. Without the permission to copy, the exports are not written; without the permission to change the document, the PDF is not written. A file for which nothing is left is skipped.

A file that cannot be read or recognized is marked as failed, and the batch goes on with the next one.

### Stop

**Stop** ends the file in work and writes nothing of it. The files finished before keep their outputs, the files not started yet keep the state Waiting. Closing the tab while a batch runs asks first: **Stop and Close** or **Continue**. A window has one tab of the batch.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Start Batch** is gray | The status bar says why: no file is in the list, no language is checked, nothing to write is chosen, the folder is missing or the models are not installed |
| *The language models of the recognition are not installed* | Click **Manage…** and download them, or choose Fast in **Models** |
| *Two files of the batch would write the same output* | Two files of the same name from different folders go into one folder. Choose **Next to the original file**, or do them in two batches |
| *An output would be written over a file of the batch* | Change the **Suffix**, or take the older output out of the list |
| *The list of the files or the settings changed* | Click **Start Batch** again |
| *Outputs exist* | The file was done before. To do it again, turn off **Skip files whose outputs already exist** |
| Words are missing or wrong | Check the languages, then try one of the files in [Recognize Text](/help/tool-convert-ocr), where you see the pages and can change the settings |

### What the tool does not do

- Nobody reviews the words. Open a result in [Recognize Text](/help/tool-convert-ocr) to correct it.
- It never compresses the images with a loss: such a result has to be checked in a preview, which only Recognize Text has.
- It downloads no language models. Get them in **Manage…** before the start, see [Languages of text recognition](/help/ocr-languages).
- It is not available to AI assistants.
