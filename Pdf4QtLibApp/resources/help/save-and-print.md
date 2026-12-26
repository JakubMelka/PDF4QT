---
title: Save, print and send
category: open-and-view
order: 50
summary: Save and Save as, signed and damaged documents, the automatic refresh, printing and sending a document by e-mail.
keywords: save, save as, save a copy, autosave, automatic save, rename, signed, signature, incremental, read-only, damaged, repaired, copy, refresh, reload, changed on the disk, print, printer, copies, paper, print to pdf, flatten, two-sided, duplex, double-sided, pages per sheet, booklet, print without comments, print without annotations, black and white, even pages, odd pages, e-mail, mail, send, attachment
related: /help/read-documents, /help/signatures, /help/keyboard-shortcuts
---
The commands of this topic are in the panel **File** of the toolbar of a document: the tiles **Save**, **Save as**, **Print** and **E-mail**, and the rows **Properties…**, **Automatic refresh**, **Lock document**, **Settings…** and **Close document**.

## Save and Save as

**Save** (Ctrl+S) writes the changes into the file of the document. A dot in the tab shows that there are changes to save. PDF4QT never saves a document on its own.

The file is written safely: PDF4QT writes a new file next to it first and replaces the old file only when everything has been written, so a full disk or a crash never leaves a damaged file. You can keep reading and changing the document while it is being saved; a change made meanwhile stays unsaved.

**Save as** (Ctrl+Shift+S) writes the document into another file, and the tab continues with the new file. The old file stays as it was at its last save. A copy made by **Edit a Copy** has no file yet, so its first **Save** asks for a file name.

### When Save is gray

- There is nothing to save: no dot in the tab.
- The document is locked: its tab has a lock. Click the lock and choose **Unlock** or **Edit a Copy**.

### When the file could not be saved

PDF4QT says why, leaves the file on the disk as it was, and your changes stay in the document. **Save As…** in the message keeps them in another file.

| Reason | What to do |
| --- | --- |
| The file is read-only | Save to another file, or make the file writable and save again |
| The folder of the file does not exist | Save to another folder; perhaps a disk or a USB stick was removed |
| The file is open in another tab | Choose another name, or close the other tab and save again |
| The file could not be written | The disk may be full, or another program uses the file. Close it there and save again |

## Signed documents

A document with digital signatures is saved as an *incremental update*: the signed versions stay in the file byte by byte and the new changes are appended after them, so the signatures can still be verified. The first **Save** of a signed document asks *Save the signed document?*:

- **Save Incrementally** saves it so.
- **Save as Copy…** writes the signed document with your changes into another file and leaves the original untouched.
- **Cancel** saves nothing.

The signatures panel then lists the changes made after signing.

## Damaged files

When a file is damaged, PDF4QT repairs it to open it and says so in a bar above the page: *This file is damaged*. Something may be missing or differ from the original. When even the latest changes of the file cannot be read, the bar says *This file is damaged and you may be seeing an old version*. **Details** in the bar lists what was wrong in the file, for example which objects could not be read. You can close the bar; it comes back only when the file changes.

A damaged file with a signature, or one of which only the oldest content can be read, is never saved over: that would lose the signed version or the changes PDF4QT cannot read. **Save** and **Save as** ask *This damaged file can be saved only as a copy*: **Save as Copy…** writes a new, whole file with your changes, the damaged file stays as it is. The signatures are not valid in the copy. Any other damaged file is saved as usual and is a valid file afterwards.

## Automatic refresh

When another program changes the file of an open document, PDF4QT reads the new version and shows it at the same place. The history of **Undo** starts again with the new version.

If you have unsaved changes, nothing is replaced without a question: **Reload and Lose Changes** shows the new version, **Keep My Version** leaves the file on the disk as it is – your next **Save** replaces it.

The automatic refresh is on for every newly opened document. **Automatic refresh** in the **File** panel turns it off and on for the current document. While a tool with unfinished work is open, the refresh waits; if you save the document meanwhile, the question above comes first.

## Print

1. Press **Ctrl+P**, or click **Print** in the panel **File**.
2. Choose the **Printer**. The line below says whether it is ready.
3. Choose the pages and the number of copies. The preview at the left shows the pages on the paper as they will be printed; the arrows below it move between them.
4. Check the line at the bottom, for example *4 pages on 4 sheets – 2 copies*, and click **Print**.

The document is printed in the background, so you can keep working with it. The bar at the top of the pages shows the progress; **Stop** stops the printing after the page being printed. When the printer stops responding, **Print the Rest…** opens the dialog again with the pages that were not printed.

| Setting | What it does |
| --- | --- |
| Printer | The printers of your system, the default one first; **Printer properties…** opens the settings of the driver of the printer (Windows), for example the paper tray or the quality |
| Pages | **All**, **Current**, **Selected** (the pages selected in the thumbnails) or **Range** such as `1-3, 8`; **Only** narrows them to **Even pages**, **Odd pages**, **Portrait** or **Landscape** pages. See [Choose pages](/help/tools#choose-pages) |
| Copies | The number of copies, 1 to 999; **Collate** (on by default) prints whole copies one after another, without it every page is printed several times in a row |
| Orientation | **Auto** (the default) prints each page on the paper of its own orientation; **Portrait** or **Landscape** turns every sheet the same way |
| Paper size | The paper of the printer |
| Scaling | **Fit to page** (the default) fills the paper, **Actual size** keeps the size of the page, for example for drawings with a scale, **Custom** prints at 10 to 400 % of the actual size |
| Color | **Color** (the default) or **Grayscale** |

### Print only some pages

Select the pages in **Thumbnails** of the sidebar (hold **Ctrl** or **Shift** and click) and press **Ctrl+P**: the dialog starts with these pages. Or choose **Range** in the dialog and type the pages.

### Print into a PDF file

Choose a printer that writes files, for example **Microsoft Print to PDF** on Windows. After you click **Print**, PDF4QT asks for the name of the new file. The comments and the filled-in form fields are drawn into the pages of this file, so they cannot be changed there any more (such a file is called *flattened*). To save only some pages as a PDF, [Extract Pages](/help/tool-pages-extract) is better: the text and the quality stay as they are.

### Print without comments

Comments, highlights and stamps are printed with the page. To print it without them:

1. Open the panel **Notes** of the sidebar and select the notes that should not be printed (hold **Ctrl** or **Shift** and click).
2. Right-click them and choose **Hide on Page**.
3. Print the document, then press **Ctrl+Z** to show the notes again.

**View › Show annotations** hides them only on the screen, not in print.

### Two-sided printing and more pages on a sheet

PDF4QT puts one page on one side of a sheet. It has no setting of its own for two-sided printing, for more pages on a sheet or for a booklet. When your printer can do it, set it in its driver: on Windows click **Printer properties…** before you print, on other systems set it for the printer in the settings of the system. Without such a printer, print the odd pages first (**Only › Odd pages**), put the paper back into the printer and print the even pages.

### What is printed

- Filled form fields, highlights, stamps and other annotations are printed, except those whose properties turn off **Printed with the page**.
- The page colors of the panel **View**, its rotation and the layers you switched off in the sidebar change only the screen, not the print.
- Text is printed as drawings of its letters, so it looks exactly as on the screen. **Draw text as real text** in [Settings › Viewing](/settings/viewing#draw-text-as-real-text) prints it as text instead, which keeps it selectable in files of a PDF printer; a font that the document does not embed in a usable form is replaced by a similar font of your system, so some letters may look different.

### When you cannot print

| What you see | What to do |
| --- | --- |
| *No printer is installed* | Add a printer in the settings of your system and click **Refresh** |
| **Print** is gray in the dialog | No page is chosen. Correct the range, or uncheck the boxes of **Only** |
| *Owner password for …* | The author does not allow printing. If you own the document, enter its owner password and print again, see [Restricted documents](/help/document-properties#restricted-documents-and-the-owner-password) |
| *low resolution (the document allows no more)* | The author allows printing only in a low quality; the document is printed so |

## Send by e-mail

**E-mail** (the command *Send by e-mail…*) opens a new message of your e-mail program with the file of the document attached. Write the address and the text there and send the message as usual.

The message takes the file from the disk, so for a document with unsaved changes PDF4QT asks *Save the document first?* – **Save and Send** saves it and creates the message. On Windows the e-mail program of the system creates the message, on Linux `xdg-email` of your desktop; on macOS the command is not available. When no e-mail program is set up (or when you read your mail only in a web browser), PDF4QT says so – attach the file to a message yourself.

When the file is too large for an e-mail, [Compress](/help/tool-optimize-compress) makes it smaller.
