---
title: Extract Text
category: tools
order: 60
summary: Save the text of a document as a file, or copy it to the clipboard.
keywords: extract, text, export, plain text, pdf to text, pdf to txt, pdf to html, pdf to word, convert to word, number of words, word count, html, xml, txt, encoding, utf-8, latin-1, reading order, copy all text, copy text, select all, clipboard
related: /tools/convert.extract-text, /help/tool-convert-ocr, /help/tool-convert-audiobook, /help/tools
---
Extract Text takes the text out of a document and saves it as one file – plain text, HTML or XML – or puts it on the clipboard. Use it to copy the text of a whole document at once. The document is not changed. The tool keeps the text, not the look of the pages: pictures, fonts and columns are not in the file. It does not make Word files; for a word processor choose the format HTML, which keeps the headings and paragraphs.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Extract Text**. Or press **Ctrl+K**, type *extract text* and choose the document on the page of the tool.
2. Choose the pages in **Pages** at the left: **All**, **Current**, **Selected** or **Range**. **Only** keeps the even, odd, portrait or landscape ones. See [Choose pages](/help/tools#choose-pages).
3. Compare the two halves of the middle: the **PAGE** and the **EXTRACTED TEXT** you will get from it. Click another thumbnail to check another page.
4. Are the paragraphs or the columns in a wrong order? Click **Order** in the toolbar and choose another one, see [Reading order](#reading-order).
5. Plain text is the default. For another kind of file click **Format**.
6. Click **Extract Text**.
7. In the dialog choose **Save as a file**, check the name and the folder and click **Save Text**. Or choose **Copy to clipboard**, click **Copy to Clipboard** and paste the text into another program with **Ctrl+V**.

> [!TIP] A few words only
> You do not need this tool to copy a sentence or a paragraph: select it on the page and press **Ctrl+C**.

### Reading order

A PDF stores where each letter is, not always in which order you read it. **Order** decides how the text is put together:

| Order | What it does |
| --- | --- |
| **Auto** (default) | **Structure**, when the document is tagged; otherwise **Layout** |
| **Layout** | Blocks of text as they are placed on the page, columns one after another |
| **Content stream** | The order in which the text is written in the file; fast, but often not the order you read |
| **Structure** | Follows the tags of a tagged document – the hidden description of its headings, paragraphs and tables. A document without tags cannot use it |

**Settings** at the right says what is used, for example *Auto → layout*; **Document** says whether the document is tagged.

### What is included

Click **Include** in the toolbar to add more than the text of the pages:

| Item | What it adds |
| --- | --- |
| **Page numbers** | A line “Page N” before the text of every page. Not with the order **Structure**, because the tags do not end with a page |
| **Alternative descriptions** (on) | The text that describes a picture to people who cannot see it |
| **Structure titles** | Titles of the tagged parts |
| **Languages** | The language of the tagged parts |
| **Expanded forms** | Abbreviations written out |
| **Actual text** | The text that replaces a content, for example a word drawn as a picture |
| **Phonemes** | Hints for the pronunciation |

All but the page numbers come from the tags, so they add nothing to a document without tags. When only some pages are chosen, the tags of the other pages are left out.

### Format and encoding

| Format | File |
| --- | --- |
| **Plain text** (default) | A .txt file for any editor, one empty line after each paragraph |
| **HTML** | A .html file with headings and paragraphs, for a browser or a word processor |
| **XML** | A .xml file, structured for other programs |

The menu **Format** has also the encoding – how the letters are stored. **UTF-8** (default) holds every language and is the right choice in almost every case. **Latin-1** is for old Western European programs, **System** is the encoding of this computer. A character the encoding cannot hold is written as a question mark, and the dialog says how many there are.

### What the right panel shows

**Result** estimates the words, the characters and the size of the file from a sample of the pages; the dialog at the end has the exact numbers. *… pages have no text* warns that some of the chosen pages are most likely scans.

### When something does not work

| What you see | What to do |
| --- | --- |
| *This page has no text.* or *… pages have no text* | The page is a scan, a picture of the text. Run [Recognize Text](/help/tool-convert-ocr) first; then its text is extracted as any other |
| *The selected pages have no text.* | None of the chosen pages has text and no file is written. The same help |
| Some words are missing | They are drawn as a picture or as shapes. [Recognize Text](/help/tool-convert-ocr) can read them |
| *The document is not tagged, so it has no structure to follow.* | Choose the order **Auto** or **Layout** |
| **Extract Text** is gray | No page is chosen. Choose the pages at the left; an empty **Range** selects none |
| *The text is too large to be written as one file.* | Choose fewer pages and extract the text in parts |
| A question for the owner password, *Copying content: Not allowed* | The author does not allow copying the content. You can still read the document, see [When a tool refuses the document](/help/tools#when-a-tool-refuses-the-document) |

### Command line

PdfTool writes the same text to the standard output:

```
pdftool fetch-text --console-format text input.pdf
pdftool fetch-text --console-format html --text-analysis-alg layout --text-show-page-numbers input.pdf
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
