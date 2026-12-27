---
title: Open documents
category: open-and-view
order: 10
summary: The page Open, drag and drop, the file manager and the command line, passwords and files that cannot be opened.
keywords: open, browse, drag, drop, file, command line, page, arguments, options, help, version, config, profile, pdf, ctrl+o, password, protected, encrypted, locked, unlock, edit a copy, could not be opened, network share, compare, default program, default pdf viewer, attachments
related: /open, /help/recent-files, /help/workspaces, /help/data-storage
---
Every document opens in its own tab. A document that is already open in the window is not opened twice: PDF4QT switches to its tab.

## Open a file

1. Press **Ctrl+O** anywhere in PDF4QT, or click **Browse Files…** on the page [Open](/open).
2. Choose a PDF file in the dialog of your system. Hold **Ctrl** or **Shift** to choose more files. The dialog also offers the assemblies of [Manage Pages](/help/tool-pages-manage) (`.pdfasm`) and the projects of [Recognize Text](/help/tool-convert-ocr) (`.ocrproj`); they open with their tool.
3. Confirm the dialog. Each file opens in its own tab.

A file you opened recently is one click away in **Recent Files** on the pages Home and Open.

## The page Open

[Open](/open) in the sidebar collects everything you need to open a document:

- **Drop PDF files here** – drop one or more files on the area, or click **Browse Files…** to choose them.
- **Recent Folders** – the standard folders of your system first, then the folders you opened files from recently. A click on a folder opens the dialog of your system in it.
- **Pinned Files** and **Recent Files** – some of the files you pinned with the star and the files you opened last. A click opens the file. **View all** shows all of them on the page [Recent](/recent).
- **Recent Assemblies** – the assembly files of [Manage Pages](/help/tool-pages-manage), when you have used some.
- **Workspaces** and **Pinned Locations** at the side, see [Workspaces and sessions](/help/workspaces).

## Drag and drop

You can drop PDF files from the file manager anywhere on the window of PDF4QT; the drop areas are highlighted while you drag. Each file opens in its own tab, at most 100 files at once.

A file is taken when its name ends with *.pdf* or when its content is a PDF document. Folders, other files and files on another computer (an address of the internet or a network share) are not opened this way; PDF4QT lists them in the message *Some items were not opened*. To open a PDF from a network share, use **Browse Files…**.

## From the file manager

When you open a PDF file with PDF4QT from the file manager of your system and PDF4QT is already running, the file opens as a new tab of the running window, which comes to the front. A window started with `--config` receives only the files of starts with the same folder.

> [!TIP] Always open PDF files with PDF4QT
> The program that opens a file by a double-click is a setting of your system. On Windows, right-click a PDF file, choose **Open with** and then another app, and select PDF4QT there.

## From the command line

```
PDF4QT [file…] [--page <n>] [--compare <original> <revised>] [--portable] [--new-window]
       [--config <folder>] [--help] [--version]
```

| Option | Meaning |
| --- | --- |
| `file…` | Files to open (at most 500); relative paths are relative to the current folder |
| `--page <n>` or `--page=<n>` | Open the files at the physical page `n` (the first page is 1); a page out of the range is ignored |
| `--compare <original> <revised>` | Compare two files in the tool [Compare](/help/tool-review-compare); they are not opened as documents |
| `--portable` | Write nothing to the disk, see [Portable mode](/help/portable-mode) |
| `--new-window` | Start a separate window that does not receive the files of other starts |
| `--config <folder>`, `--config=<folder>` or `-c <folder>` | Keep the settings, the history and the logs in this folder, see [Another folder for the data](/help/data-storage#another-folder-for-the-data) |
| `--help`, `-h` or `-?` | Show the options of the command line and quit |
| `--version` or `-v` | Show the version of PDF4QT and quit |
| `--` | Everything after it is a file, also a name starting with `-` |

A missing file or an invalid argument never stops PDF4QT: the window that opens the files lists them in one message. Only a folder of `--config` that cannot be used stops it: PDF4QT says why and does not start, so your normal settings are never used by mistake.

The answer to `--help` and `--version` is written to the command line, also into a file or another program (`PDF4QT --version > version.txt`). On Windows the command line does not wait for PDF4QT, so the text may appear after its next prompt; press **Enter** to get a new one. Started from a shortcut, PDF4QT shows the text in a window.

## While a document opens

The tab of a document appears at once and the file is read in the background: the tab shows *Opening…* with the progress of a large file. The opening cannot be stopped, but you can close the tab meanwhile. While a dialog of PDF4QT is open, the files wait and open when you close it.

## The page where a document opens

A document opens at the page you give it (`--page` of the command line). Without a page it opens where you left it the last time, as long as it is in the list of [Recent files](/help/recent-files); the list shows the page as *Page 12 of 24*. A document of a [workspace](/help/workspaces) that is not in the list opens at the page saved in the workspace.

## Documents protected by a password

A document that needs a password shows the screen **This document is protected** instead of its pages.

1. Type the password. The eye button shows what you typed.
2. Press **Enter** or click **Open document**.
3. A wrong password is cleared and the screen says *Incorrect password. Check it and try again.* Check **Caps Lock** and the language of the keyboard. PDF4QT cannot open the document without the password; ask its author for it.

**Close tab** closes the tab. The password is kept only in the memory of the tab (an automatic refresh of the file uses it again) and never written anywhere. To stop typing it every time, use [Remove Password](/help/tool-protect-unlock).

A document that is encrypted with an owner password only opens without a question; its tab shows the icon of a password. Its author may restrict printing, copying or changes, see [Restricted documents and the owner password](/help/document-properties#restricted-documents-and-the-owner-password).

### Only the attachments are encrypted

For some documents the screen also offers **Open without attachments**. Only the attached files are encrypted there, so you can read the pages without the password. The document opens locked: the attachments stay encrypted and nothing can be changed or saved. To get to the attachments later, open the panel **Attachments** of the sidebar and click **Enter Password…**; the document opens again with its attachments and is unlocked.

## Files that cannot be opened

Files that cannot be opened are listed in one message *N files could not be opened*, together with the options of the command line that were not used. When another file of the same request opens fine, it opens in its tab as usual. **Copy Details** copies the list as text.

| Reason | What to do |
| --- | --- |
| File not found | The file was moved, renamed or deleted. Find it with **Browse Files…** |
| A folder, not a file | Open the files in the folder instead |
| Not a PDF document | The file has another format. Pictures are turned into a PDF by [Images to PDF](/help/tool-convert-images-to-pdf) |
| The file is empty | The download or the copy did not finish. Get the file again |
| The file cannot be read | Another program blocks the file, or you have no right to read it |
| There are too many tabs | Close some tabs and open the file again |

Any other reason usually means that the file is too damaged to be repaired; get it again from its source. A file that PDF4QT can repair opens with a bar that says so, see [Damaged files](/help/save-and-print#damaged-files).

## Locked documents

A locked document cannot be changed by accident: its tab shows a lock and the commands that change the document are gray. To lock a document, choose **Lock document** in the panel **File**. To change it again, click the lock in the tab:

- **Unlock** allows changes of this file.
- **Edit a Copy** opens a new tab with a copy of the document that is not saved to a file yet; the original stays locked.

The lock is remembered with the file, so the document is locked again when you open it next time (as long as the file is in the list of Recent files). It is a protection against your own mistakes, not against others – for that use [Protect with Password](/help/tool-protect-password).
