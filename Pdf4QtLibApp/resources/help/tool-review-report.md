---
title: Document Report
category: tools
order: 82
summary: A report of the information, scripts, destinations and structure of the document.
keywords: report, document info, information about a pdf, javascript, scripts, named destinations, structure tree, tags, xmp, metadata, xml export, structure as xml, fonts, list of fonts, inks, file hashes, checksum, sha256, md5, page boxes, page size, permissions
related: /tools/review.report, /tools/review.object-inspector, /tools/review.statistics, /help/document-properties, /help/tools
---
Document Report writes what PDF4QT knows about a document into a file you can keep, send or print: its properties, fonts, page sizes, scripts, checksums and more. Nothing in the document changes.

Do you only want to look at the title, the fonts or the security? [Document properties](/help/document-properties) (Ctrl+D) show them without a file.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Document Report**. Or press **Ctrl+K**, type *report* and choose the document on the page of the tool.
2. Check the **Sections** you want at the left. The middle shows a preview of the report; a click on the name of a section scrolls to it.
3. Click **HTML** in the toolbar to choose another format: **Text**, **HTML** or **XML**. HTML is the best one for reading.
4. Click **Create Report**. Enter the file name, choose the folder by **Browse…** and click **Save Report**.
5. The report opens in the program your system uses for such files, for example a web browser. To prevent it, uncheck **Open the report when it is saved**.
6. **Close** returns to the document.

### Sections

| Section | What it has | At first |
| --- | --- | --- |
| **Basic information** | Title, author, dates, PDF version, pages and their size, file size, form, encryption and permissions, the declared standards (for example PDF/A) | On |
| **File hashes** | The checksums MD5, SHA1, SHA256, SHA384 and SHA512 of the saved file | Off |
| **Metadata (XMP)** | The information about the document stored in it as XML | On |
| **JavaScript** | Every script of the document, as a text | On |
| **Named destinations** | The named places links can lead to. *Unresolved* means that the page does not exist | On |
| **Page boxes** | The sizes of the pages in millimeters: the paper (media box), the visible page (crop box), the printed area with the margin for cutting (bleed box), the page after cutting (trim box) and its main content (art box) | On |
| **Structure tree** | The tags of a tagged document – its headings, paragraphs and tables, as a screen reader reads them | On |
| **Inks** | The process inks and the spot inks (ready-mixed colors) the document is printed with | Off |
| **Fonts** | The fonts: the type, whether they are embedded in the file, the fonts used instead of missing ones and the pages. **Include character maps of the fonts** at the right adds the list of the characters of each font | Off |

A section the document has nothing for is gray and says why, for example *The document has no XMP metadata.*

**Pages** at the left limits **JavaScript**, **Named destinations** and **Page boxes** to some pages, see [Choose pages](/help/tools#choose-pages). The other sections always describe the whole document.

### Formats and dates

| Format | For what |
| --- | --- |
| **Text** | Plain text with aligned tables, for an e-mail or a text editor |
| **HTML** | For reading and printing in a web browser |
| **XML** | For other programs. Numbers and dates are always in the form programs expect, whatever dates you choose |

**Short dates** in the toolbar chooses how dates are written: **Short**, **Long**, **ISO** or **RFC 2822**. The menu shows the date of today in each of them.

### Common tasks

- **Check that a file is the same as the original.** Check only **File hashes**, create the report and compare the SHA256 with the one you got from the sender. One different character means a different file.
- **Find out why the text looks different on another computer.** Check **Fonts** and look for the fonts that are not embedded.
- **See what the scripts of a form do.** Check **JavaScript**. The scripts are only written as a text, they are never run. Scripts of an XFA form (an older kind of forms) may be missing.
- **Check the page sizes before printing.** Check **Page boxes**.

### The whole file as XML

**Structure as XML** writes every inner object of the file as XML. It is for developers who want to inspect or compare documents with other tools.

1. Click **Report** in the toolbar and choose **Structure as XML**. The preview shows the first lines.
2. Set the **XML options** at the right.
3. Click **Export XML** and save the file.

| Option | What it does |
| --- | --- |
| **Export streams as hexadecimal data** | Adds the data of the streams (images, fonts, the drawing of the pages) as they are. The file is then several times bigger than the PDF |
| **Export streams as text, if possible** | Adds the data decoded, as text where it is a text. Only one of these two options can be on; without them the data are left out |
| **Indent the XML** | Makes it easier to read; on at first |
| **Never convert strings to text** | Writes every text value as numbers, so nothing is lost by the conversion |

To look at single objects on the screen use the [Object Inspector](/help/tool-review-object-inspector).

### When something does not work

| What you see | What to do |
| --- | --- |
| **Create Report** is gray | Check at least one section and correct the range of the pages. After you have saved a report, the button waits for a change: a report of the same settings would be the same |
| *Save the document first* at **File hashes** | The document has unsaved changes, so its file is not what you see. Save it (Ctrl+S) |
| *The report is out of date* | The document or the settings have changed since the report was created. Create it again |
| **Create Report** asks for the owner password | **JavaScript**, **Metadata (XMP)** and the data of the streams are the content of the document, and this document does not allow copying it. Enter the owner password, or uncheck these sections. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
| *Not all scripts could be read*, *Not all fonts could be read* in the report | The document has too many of them; the report has the others |
| The list ends with *only the first … are listed* | A section has at most 100,000 named destinations or structure elements |

A locked document can have a report too.

### Command line

`pdftool` writes the same sections: `info`, `info-metadata`, `info-javascript`, `info-dests`, `info-page-boxes`, `info-struct-tree`, `info-inks`, `info-fonts` and `xml`.

### Assistants

An AI assistant can read the sections and save the report, see [What assistants can do](/help/ai-tools).
