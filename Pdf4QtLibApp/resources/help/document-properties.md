---
title: Document properties, links and rendering issues
category: open-and-view
order: 60
summary: The properties of a document, how links and actions of a document are opened, rendering issues and the developer view.
keywords: properties, information, title, author, subject, keywords, custom properties, metadata, XMP, change title, change author, paper size, page size, file size, PDF version, fonts, embedded, security, encryption, permissions, password, owner password, restricted, cannot print, cannot copy, unlock, viewer preferences, print settings, link, web link, URL, program, launch, JavaScript, script, form, rendering issues, errors, developer, text blocks, render times
related: /help/read-documents, /help/signatures, /help/settings-security, /settings/security
---
The properties of a document describe the document itself and the file on the disk. Open them by **File › Properties…** or by **Ctrl+D**. They replace the view of the document in its tab; **Back to document** at the top returns to the pages.

## Sections

Click a section in the list at the left:

| Section | What it shows |
| --- | --- |
| Properties | The title, the subject, the author and the keywords of the document, the program that made it, the PDF version, the dates, the number of the pages and their paper, the name, the folder and the size of the file, and the custom properties of the author |
| Security | The encryption of the document and what you are allowed to do with it (print, copy, change pages, fill forms) |
| Fonts | The fonts used by the pages and whether they are embedded in the document. A font that is *Not embedded* may look different on another computer |
| Display and print | How the author asks a viewer to show and to print the document |
| XMP metadata | The metadata of the document as XML, for experts |

**Copy all** copies the properties of every section as text; the copy button of a row copies its value.

## Change the properties

The title, the subject, the author, the keywords and the custom properties can be changed:

1. Click the pencil (**Edit**) at the end of the row.
2. Type the new value and press **Enter**. **Esc** cancels the change.
3. Press **Ctrl+S** to save the document.

Each change is one step of **Undo**. The other rows, for example the dates and the program, cannot be changed, and a new custom property cannot be added here. To remove the metadata from a document before you give it away, use [Remove Hidden Data](/help/tool-protect-sanitize).

In the section **XMP metadata** edit the XML and click **Apply changes**, or **Discard** to return to the metadata of the document. When the XML has a mistake, the text below says the line and nothing is changed. **Create default metadata** makes the XMP metadata from the properties of a document that has none.

> [!NOTE] Locked documents
> A locked document cannot be changed and its rows have no pencil. Unlock it first, or use **Edit a Copy**.

## Restricted documents and the owner password

The author of an encrypted document can restrict what may be done with it: printing, copying text and images, annotations, filling in forms, inserting, rotating and removing pages or other changes. Such a document opens without a question, and PDF4QT respects its restrictions – also for an AI assistant. **Permissions** in the section **Security** lists what the document allows.

When you start an action that the document does not allow, PDF4QT says which permission is missing and asks for the **owner password** of the document. If you own the document:

1. Type the owner password and click **Unlock**. The restrictions are lifted until you close the tab.
2. Start the action again (a tool goes on by itself).

**Unlock with Owner Password…** in the section **Security** does the same without an action. The password is not stored; a saved file keeps the encryption and its restrictions, so it is restricted again when you open it. To remove the restrictions for good, use [Remove Password](/help/tool-protect-unlock).

If you do not know the owner password, ask the author of the document for it. The password you typed to open the document is usually another one. There is no setting to ignore the restrictions of a document.

A document encrypted for certificates has no owner password: its permissions come from the certificate with which you opened it, and no password can change them.

## Links and actions

A link of a document shows where it leads when the pointer is over it: the address in a tooltip and in the status bar.

- **A link in the document** goes to its page at once.
- **A web link** (http, https or an e-mail address) asks every time – *Open the web link?* or *Open the e-mail link?* – before it opens in your web browser or your e-mail program. Check the address – a link in a document can lead to a fake site. Click **Open Link** to open it; **Copy Link** copies the address instead. Other kinds of addresses are never opened. **Allow URI link launch** in [Settings › Security](/settings/security#allow-uri-link-launch) turns web links off (it is on by default).
- **A link to another PDF document** opens it in a new tab.
- **A link to a file on another computer** (a network share) is not opened by a click, because opening it connects to that computer. The bar above the page says so; **Open Anyway** opens it.
- **A program or a file** that a document wants to start is never started without your confirmation (*Start a program from …?*, *Open a file from …?*), and only when **Allow application launch** in [Settings › Security](/settings/security#allow-application-launch) allows it (it is turned off by default).

When a link is not opened, a bar above the page says why. **Security Settings** opens the setting that turns web links or programs on and off. See [Security settings](/help/settings-security).

To select or edit a link instead of following it, click it with **Ctrl** (**Command** on macOS); the tooltip of a link says so in a document that can be changed. To remove the links that lead out of the document, use [Remove External Links](/help/tool-protect-remove-links).

> [!WARNING] Scripts and forms
> PDF4QT does not run JavaScript of documents. A form that uses scripts to calculate or to check its fields works without them, and a bar says so: fill in the calculated fields yourself. A form is never sent to the internet; save it and send the file by e-mail.

## Rendering issues

When a part of a page cannot be drawn exactly (a font that is not embedded, an unsupported shading, a damaged content), the status bar shows the number of the issues. Click it, or press **Ctrl+E**, to see the list; a click on an issue shows its page. Only the pages that have been shown are checked.

The issues do not change the document. When something important is missing on a page, try to get a new copy of the file from its author; when other programs show it well, you can report it by **Report an issue** on the page [Support](/support).

## Developer view

With **Developer mode** in [Settings › Advanced](/settings/advanced#developer-mode) the pages can show the blocks (**Display text blocks**) and the lines (**Display text lines**) of the recognized text and the time of compiling and drawing of each page (**Display page compile/draw time**). It helps to find why a text is selected or read aloud in a wrong order. See [Advanced settings](/help/settings-advanced).
