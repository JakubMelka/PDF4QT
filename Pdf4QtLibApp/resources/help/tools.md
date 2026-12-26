---
title: Find and use the tools
category: getting-started
order: 36
summary: Find, pin and open a tool, choose pages and files, save the result, undo, leave the tool, passwords and permissions.
keywords: tools, catalog, find a tool, tool search, category, pinned tools, pin, unpin, star, recent tools, clear recent tools, collections, keyword, how to use a tool, page selection, select pages, page range, only even pages, result, keep in this tab, save as a copy, overwrite, undo, cancel, stop, leave a tool, discard, owner password, permission denied, not allowed, locked document, file name, output files, name tokens, existing files
related: /tools, /help/tool-collections, /help/save-and-print, /help/search
---
A tool does one job with your PDF files: it merges them, turns their pages, signs them, makes them smaller. The first part of this topic shows how to find and open a tool; the rest explains what works the same way in every tool.

## Use a tool, step by step

1. Open the document in a tab.
2. Click **Tools** in the toolbar of the document. Type a word into **Search tools and actions…**, for example *compress*, and click the tool; your pinned and recent tools are there without a search. The tool opens in the tab of the document. Its own toolbar replaces the toolbar of the document.
3. Set what you want in the toolbar and in the panels of the tool. The document does not change yet.
4. Click the blue button at the right end of the toolbar, or press **Ctrl+Enter**. The button has the name of what it does, for example **Compress** or **Rotate 3 Pages**.
5. A dialog shows the result. Choose what to do with it – keep it in the tab, save it as a copy or overwrite the original file – and confirm.

Some tools have no result to save: those of **Review**, for example **Measure** or **Document Statistics**, show you something about the document and you just close them.

You can also start with the tool: click [Tools](/tools) in the sidebar of the Home tab, or press **Ctrl+K** anywhere and type what you want to do, for example *merge* or *password*. Click the tool and then the document on the page of the tool.

## Find a tool

The page [Tools](/tools) shows the 48 tools in six categories, your pinned tools, your collections and the tools you used recently.

- Type into **Search tools by name, action or keyword…**. The search looks in the names, the descriptions and the keywords of the tools, without regard to case and accents, and it tolerates one typo. *join* finds Merge, *shrink* finds Compress.
- When a tool is found only by one of its keywords, its row says which one, for example *matches “combine”* instead of its description.
- The chips **All**, **Pinned**, **Pages**, **Convert**, **Edit**, **Protect & Sign**, **Optimize** and **Review** show the tools of one category. Each chip shows the number of its tools; during a search, the number of the matching tools. A chip without a match is gray.
- When you search in one category and other categories have matches too, a line above the results counts them; **show all … matches** shows the matches of all categories.
- **Esc** in the search field clears the search. When nothing matches, **Search Everywhere** looks for the text also in the commands, the settings, the pages of PDF4QT, your documents and this manual (see [Search](/help/search)).

After you filter the catalog, **Back** (Alt+Left) returns to the whole catalog.

A tool marked **Advanced** is meant for experts, for example for prepress or for developers.

## Pin a tool

Click the star of a tool to pin it, click it again to unpin it. The pinned tools are the first ones you see on the Tools page, on [Home](/home) and in the panel **Tools** of a document, in the order you pinned them. The chip **Pinned** shows only them.

A right click on a tool (or **Shift+F10** or the menu key) opens its menu:

- **Open** opens the tool.
- **Pin** or **Unpin**.
- **Add to Collection** lists your collections; the collections that contain the tool are checked. Click a collection to add the tool to it or to remove it. **New Collection…** opens the editor of a new collection with the tool.

## Collections and recent tools

The side column **Collections** lists the built-in collections and yours. A click on a collection shows its tools in the order of the collection; **Edit** changes it. **Manage** opens the list of the collections, **New collection…** creates one. See [Tool collections](/help/tool-collections).

**Recent tools** lists the five tools you used last, with the time of the last use. **Clear** removes the list (after a question) from this page, Home and the panel **Tools** of documents. Your pinned tools, your collections and the suggestions of the next tools are kept. **Clear** is shown only when the list is not empty.

With the keyboard, **Tab** moves between the parts of the page: the search field, the chips, the pinned tools, all tools, the collections and the recent tools. The arrow keys, **Home** and **End** move inside a part, **Enter** opens the tool.

## Open a tool

### From the document

Click **Tools** in the toolbar of the document. The panel has the search field **Search tools and actions…**, which finds every tool, your pinned tools and three recent tools. The tool you choose works on this document at once. It uses the document as you see it, with the changes you have not saved yet. **All tools** opens the page Tools in the Home tab; there you choose the document again.

A tool that would change a locked document is gray in the panel: *Not available for a locked document. Unlock it or use Edit a Copy.* See [When a tool refuses the document](#when-a-tool-refuses-the-document).

### From the Tools page

A click on a tool of the catalog opens the page of the tool. It has three parts:

- **Choose a document** – click one of the **OPEN DOCUMENTS**, click **Open a file…**, or drop a PDF on the page. The tool then opens in the tab of the document. A document marked **Locked** cannot be used by this tool.
- **How … works** – the topic of this manual about the tool.
- **At a glance** – what the tool needs, what it creates, and what happens to a locked and to a signed document.

### Tools with their own tab

Some tools work with more files or need no document. They open in a tab of their own, and your open documents are not changed:

| Tools | How you start them |
| --- | --- |
| Merge, Interleave Pages, Compare | Click the open documents you want (**OPEN DOCUMENTS**), add others by **Add files…** or by dropping them on the page, then click the button **Open …** below the list |
| Manage Pages | The same way; from the panel **Tools** of a document it opens in the tab of this document |
| Scan to PDF | Click **Open Scan to PDF** on the page of the tool; from the panel **Tools** of a document it opens in the tab of this document and can add the pages to it |
| Images to PDF, Blank PDF, Batch Recognize Text, Manage Certificates | Click **Open …** on the page of the tool |

When you open Merge, Interleave Pages or Compare from the panel **Tools** of a document, the document is already in the list.

## Choose files for a tool

On the page of a tool that takes more files, a click checks a document or a file; the row then says its place, for example *2nd in the result*. Drag the handle at the end of a checked row to change the order, or press **Alt+Up** and **Alt+Down** on it. The **×** of a file takes it out of the list. The button **Open …** is available as soon as the tool has enough documents; the line next to it says what is missing.

- An open document is used as it is at the moment you add it, with its unsaved changes. What you change in its tab later is not included.
- A file is in the list only once, and the list has at most 1000 files.
- The files are only read. The tool never changes, moves or deletes them.

A file that needs your attention says why:

| Text | What to do |
| --- | --- |
| Loading… | Wait, the file is being read |
| Protected by a password | Enter the password of the file. It is used only to read the file and it is not stored |
| Restricted – enter the owner password | The author of the file does not allow what the tool needs. Enter the owner password, or remove the file |
| Damaged – the file cannot be read | Remove the file |
| Not supported | It is not a file for this tool, for example an image where only PDF files are taken. Remove it |
| No pages | Remove the file, there is nothing in it to use |

## What you see in a tool

- **The toolbar.** From the left: the button that shows or hides the left panel (F4), the name of the tool, **Undo** and **Redo**, the settings and commands of the tool, **Cancel** and the blue button that confirms. A setting with a list opens it by a click; **Esc** closes the list. In a narrow window the buttons show only their icons; hold the pointer over an icon to read its name. The button with the keyboard lists the keys of the tool (Ctrl+/). **Tutorial** is gray, there is no video yet.
- **The left panel.** Many tools keep the sidebar of the document there, so you can look for a page in **Thumbnails** or in **Outline**. Other tools show their own panel: the pages to work with, the list of files.
- **The middle.** The document, or a preview of the result. Tools for pages show all pages as thumbnails; **Thumbnails** or **Size** in the toolbar makes them **Small**, **Medium** or **Large**, and the size is remembered for all these tools.
- **The right panel.** The settings that did not fit in the toolbar, a summary of what will happen, and notes about your document.
- **The status bar.** What the tool is doing now, or what a click will do.

Drag the edge of a panel to make it wider. When you accept a result, PDF4QT remembers the settings of the tool for the next time. Tools without a result (Measure, Output Preview, Soft Proofing, Object Inspector) remember them when you leave the tool. The chosen pages and passwords are not remembered.

## Choose pages

Tools that work with only some of the pages have this control:

| Choice | Pages |
| --- | --- |
| **All** | Every page of the document |
| **Current** | The page you are on. Go to another page and the choice follows it |
| **Selected** | The pages selected in **Thumbnails** of the sidebar, or by clicks in the preview of the tool |
| **Range** | The pages you type, for example `1-3, 8, 10-12` |

**Only** narrows the choice: **Even pages**, **Odd pages**, **Portrait** or **Landscape**. For example **All** with **Landscape** takes every page that lies on its side. Both boxes of a pair checked are the same as none.

The line below says how many pages are chosen and which ones, for example *3 pages selected · 9–10, 15*. *No pages selected* means that the tool has nothing to work with, and its button is gray.

How to write a range:

- Separate pages by commas, write a sequence with a hyphen: `1-3, 8`.
- `-5` is the first five pages, `10-` is everything from page 10 to the end.
- Type the order of the page in the document (1, 2, 3…), not the label printed on it (*iii*).
- A page that does not exist, or a sequence written backwards (`8-3`), is an error; the text below the field says what is wrong.
- An empty field selects no page. Use **All** for the whole document.

To select pages in **Thumbnails**, click the first one, then hold **Ctrl** and click others, or hold **Shift** and click the last one of a row. When two or more pages are selected there before you open a tool, the tool starts with them.

## Undo in a tool

While a tool is open, **Undo** (Ctrl+Z) and **Redo** (Ctrl+Y) go through your steps in the tool: a changed setting, a page added to the selection, a moved file. They never undo what you did in the document before you opened the tool.

After you keep the result in the tab, one **Undo** takes back the whole result of the tool and shows the document as it was before.

## Run and stop

A longer job shows its progress and the time that is left. The document cannot be changed meanwhile, but you can read it and work in other tabs. **Stop** or **Esc** ends the job: nothing is written, and the tool stays open with your settings. A tool that writes more files keeps the files written before you stopped; the dialog lists them, and **Delete Written Files** removes them again.

If a tool finds nothing to do, or if it fails, it says so and leaves the document as it was. Change the settings and run it again.

## Choose what to do with the result

When the tool finishes, a dialog says what was done. Nothing has been written yet; you decide now. The dialog offers only the choices that are possible for your document, and marks one of them as **Recommended**.

| Choice | What happens |
| --- | --- |
| **Keep in this tab** | The result replaces the document in the tab. The file on the disk stays as it was until you **Save** (Ctrl+S). **Undo** brings the original back |
| **Save as a copy** | The result is written to a new file. The document in the tab and its file stay as they were. Enter the name, choose the folder by **Browse…**; **Open the copy in a new tab** opens it at once |
| **Overwrite the original file** | The result replaces the document in the tab and is saved to its file right away |
| **Open in a new tab** | For tools that make a new document. It is not saved yet – save it when you are ready |
| **Open in this tab** | The same, in the tab of the tool |
| **Save as a file** | The new document, or the text or another output of the tool, is written to a file of your choice |
| **Copy to clipboard** | For results that are text: the text is put on the clipboard and no file is written |

**Then continue with** is optional: choose a tool and it opens on the result as soon as you confirm, for example **Protect with Password** after **Compress**. **Another tool…** offers all tools. When you choose nothing, the tool just finishes.

**Discard result** throws the result away. The document stays as it was. A tool with its own tab stays open with your files and settings, so you can change them and try again.

> [!TIP] Not sure?
> Choose **Save as a copy**. Your original stays untouched, whatever the tool did.

### When only a copy can be saved

- **The signatures of the copy will not be valid.** Some tools, for example Compress, write the whole file anew, and a digital signature does not survive that. The signed document stays as it is.
- **The certification is removed in the copy.** The author certified the document and allows no change of its pages. The tool says so already while you work in it: *This document is certified*.
- **Only a copy can be saved.** The file is damaged, so PDF4QT does not write over it.

### When the file cannot be saved

- *A file of this name exists already.* Click **Replace File**, or enter another name.
- *This file is open in a tab. Choose another name.* A copy never replaces a document you have open.
- *The copy could not be written*: the folder is read-only, the disk is full or another program uses the file. The result is not lost: click **Choose location…** and save it elsewhere.

## Tools that write more files

Split, PDF to Images, Extract Images and other exports ask for the folder and the names before they run.

| Setting | What it does |
| --- | --- |
| **Folder** | Where the files go. An empty field is the folder of the document |
| **File name** | The pattern of the names. The box below shows the names you will get |
| **Name tokens** | Opens the list of the tokens you can put into the name: `#` is the number of the file (`##` writes 01, 02…), `@` the number of its first page, `{source_base}` the name of the document without *.pdf*, `{group_name}` the title of the bookmark or of the group (Split and Manage Pages), `{date}` the date of today. The list has only the tokens that the tool can use. A click inserts the token at the cursor |
| **Existing files** | What to do when a file of the same name is in the folder: **Ask** (the default), **Overwrite** it, **Skip** the new file, or **Rename** the new file by adding (2), (3)… |

When the tool asks, choose **Overwrite**, **Skip** or **Rename**; **Do the same for the other … files** uses the answer for the rest, **Stop Export** ends the job. A file that is open in PDF4QT, or that is the source of the export, is never overwritten.

At the end, **Open Folder** shows the files. If some of them could not be written, **Retry … Files** tries only these again and **Choose Folder…** writes them somewhere else.

## Leave a tool

**Cancel** or **Esc** closes the tool without a change; you are back in the document, on the page and with the zoom you had. **Esc** first ends what is in progress: an open list, a drag, a drawing. So you may have to press it more than once.

Closing the tab, closing the window or opening another tool also leaves the tool. Whichever way you leave, the tool asks first when you have work in it that would be lost: pages turned but not confirmed, a drawn signature, marks for redaction, a list of files, scanned pages. The button that stays in the tool (for example **Keep Rotating**) returns to it, the button with the trash (for example **Discard Rotations**) throws the work away; some tools also offer to keep the work, for example **Save and Close** in Measure. Changed settings alone are not work, so no question comes for them.

When a tool is making its result and you have such work, the job is stopped first and the same question comes. When you stay in the tool, you can start the job again. Without such work, or with only a list of files in the own tab of a tool, the question is *Stop … and leave the tool?* **Stop and Leave** ends it and writes nothing, **Keep Running** lets it finish. Closing the whole window ends such a job in the tab of a document without a question.

## When a tool refuses the document

### The document is locked

A tool that changes the document is not available for a locked one. A click on the lock in the tab of the document offers **Unlock**, which allows changes again, and **Edit a Copy**, which leaves the locked document as it is. Tools that only read the document (Extract Text, Document Statistics) or make a new one (Split, Extract Pages) work with a locked document too. See [Locked documents](/help/open-documents#locked-documents).

### The document does not allow it

The author of a PDF can forbid printing, copying or changing it. A tool that needs such a permission opens the dialog **Owner password for …**. It says what is not allowed and which tool needs it.

- If you know the owner password, enter it and click **Unlock**. The document stays unlocked until you close its tab; the password is not stored.
- If you do not know it, click **Cancel**. The tool closes, you can still read the document. Ask the author for the password or for a file without the restriction; PDF4QT has no way around it.
- The owner password is not the password you typed to open the file. The one for opening is not enough here: *That is not the owner password*, or *Wrong password – check Caps Lock and try again*.
- A document encrypted with a certificate has no owner password. What you may do is set by the certificate it was opened with.

To change or remove the restrictions for good, use [Restrict Permissions](/help/tool-protect-permissions) or [Remove Password](/help/tool-protect-unlock).

### The document is busy

*The document is busy with another operation.* Something else is changing the document at this moment, for example an AI assistant runs a tool on it. Wait until it ends and confirm again.

## Keys in every tool

| Key | What it does |
| --- | --- |
| Ctrl+Enter | Confirms, the same as the blue button |
| Esc | Stops a running job; closes an open list; ends a drag or a drawing; closes the tool |
| Ctrl+Z, Ctrl+Y | Undo and Redo of your steps in the tool |
| F4 | Shows or hides the left panel (in Manage Pages and in the list of Scan to PDF it turns the selected pages) |
| F1 | Opens this manual at the topic of the tool |
| Ctrl+/ | Lists the keys that work now, see [Keyboard shortcuts](/help/keyboard-shortcuts#the-shortcuts-that-work-now) |
| Space | In a preview of pages: the same as a click on the page with the keyboard focus; the arrow keys move between the pages |
| Alt+Up, Alt+Down | In a list of files: moves the file |
| Delete | In a list of files or pages: takes the file or the page out |

The keys of a single tool are in its own topic.
