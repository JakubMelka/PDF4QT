---
title: What assistants can do
category: ai-assistants
order: 15
summary: The tools, documents and workflows the MCP server of PDF4QT gives to AI assistants.
keywords: ai, assistant, mcp, tools, read, search, render, annotate, highlight, form, outline, open, save, prompt, workflow, skill, ocr
related: /ai, /help/ai-assistant, /help/ai-permissions
---
An assistant connected to the MCP server of PDF4QT (see [Connect an AI assistant](/help/ai-assistant)) works with the documents you have open in PDF4QT – with the documents of the window, which runs the server. It sees nothing else of your computer: no other files, no list of your recent documents.

## The tools

| Tool | What the assistant can do | Permission |
| --- | --- | --- |
| PDF4QT application | See which documents are open, which one is active, and your permissions | – |
| Document information | Read the properties, pages, outline, annotations, form fields, attachments, signatures, layers, images, your text selection and your bookmarks | Read documents |
| Document text | Read the text of pages and search it | Read documents |
| Render pages | Look at pages as images – figures, tables, scans | Read documents |
| Show in PDF4QT | Switch tabs, go to a page, point at a place on a page, open the search, open a page of PDF4QT, close a tab | Read documents |
| Edit annotations | Add highlights, notes, text boxes, shapes, stamps and links; change, delete and reply to annotations | Edit documents |
| Fill forms | Fill and reset form fields | Edit documents |
| Edit the outline | Add, rename, move and delete outline items, or build a new outline | Edit documents |
| Open and save files | Open a PDF file whose path it knows, save a document, save a copy | Open and save files |
| Tools of PDF4QT | Run the tools of PDF4QT on a document, one tool per request. Available now: Merge, Split, Extract Pages, Interleave Pages, Manage Pages, Insert Pages, Add Image as Page, Remove Pages, Rotate Pages, Crop Pages, Resize Pages, Set Page Boxes, Images to PDF, Blank PDF, Recognize Text (OCR), PDF to Images, Extract Text, Extract Images, Create Audio Book, Edit Content, Add Page Numbers, Protect with Password, Restrict Permissions, Encrypt with Certificate, Remove Password, Sign with Certificate, Add Timestamp, Sign by Hand, Manage Certificates, Redact Content, Remove Hidden Data, Remove External Links, Compress, Optimize Images, Optimize Structure, Convert to Black & White, Convert Images to Grayscale, Compare, Measure, Output Preview, Ink Coverage, Soft Proofing, Document Statistics, Object Inspector, Document Report | Read documents, then by what happens with the result: Edit documents for a result that stays in the tab or opens as a new document in a new tab, Open and save files for new files, both for replacing the original file. Blank PDF and Images to PDF read no document, so they need no Read documents; Images to PDF, Insert Pages and Add Image as Page read image files by Open and save files. The tools of Review & Inspect only read the document and need only Read documents - Open and save files when an assistant saves their report as a file; the JavaScript, the metadata, the content of streams and the texts of the differences of Compare are given only when the document allows copying its content. Compare opens its report PDF in a new tab (Edit documents) or saves it (Open and save files); Measure adds its measurements as annotations only when Edit documents is allowed, and you always confirm them first. You always confirm Add Page Numbers too: the question names the pages and the first and the last number. Edit Content lists the content of the pages with Read documents and changes it only after you allow it - the confirmation lists every changed page with its result on the canvas, every changed layer, every text it writes, which the pages do not show (whole), and the first 20 texts of the pages (the others are counted), but a text in the color of its background, fully transparent, very small, clipped away or under another object, content added inside of a form or a pattern, which a hidden layer hides on the page, or a difference only a print shows cannot be seen there; it reads image files by Open and save files |

The permissions are explained in [Permissions of assistants](/help/ai-permissions). An action set to Deny is not offered to assistants at all.

## Changes you can undo

- Every request of an assistant is one step of **Undo** in PDF4QT, however many annotations or fields it changes.
- After a change, a bar over the page says what the assistant did, with **Show Changes** and **Undo**.
- The annotations of an assistant have the name of the assistant as their author, for example *Claude Code*.
- Nothing is saved to the file until you or the assistant save it; saving over the file is always confirmed by you, also when a tool writes its result over the file.
- A tool, which rewrites the whole file (Compress, Optimize Images, Optimize Structure, Convert to Black & White, Convert Images to Grayscale, Remove Hidden Data, Protect with Password, Restrict Permissions, Encrypt with Certificate, Remove Password), never replaces a signed document: an assistant can only save a copy, whose signatures are no longer valid.
- The tools of the encryption change the security of a document only with its owner access, and the passwords and the certificate are always entered by you in PDF4QT, see below.
- Sign with Certificate, Add Timestamp and Sign by Hand are always confirmed by you, also when the action is allowed without asking: you type the password of the certificate in PDF4QT, a timestamp uses only an authority from your own list, and Sign by Hand shows the page with the drawing first (an assistant draws no images). The signed copy is a new file; the open document stays as it is.
- Redact Content writes only a redacted copy; the open document keeps its content and its marks. Manage Certificates only lists the certificates for an assistant.
- Measure adds measurement annotations only after your confirmation, also when the action is allowed without asking: PDF4QT shows the measurements on their pages first. A locked document never gets them. Compare never changes the compared documents; its report is a new document.
- Add Page Numbers writes its numbers only after your confirmation, also when the action is allowed without asking, because an assistant could write any text on every page: the question names the pages and the texts of the first and the last number.
- Recognize Text writes the recognized text as an invisible layer, one step of **Undo**. Nobody has reviewed the words, so check them where they matter. An assistant can also only read the recognized text of at most 50 pages in one request; this changes nothing and needs Read documents and a document that allows copying its content. A locked document, an XFA form shown as pages and a document with locked attachments give neither a layer nor their text. While a form field is open for editing, no layer is written: finish the field first. A document that declares PDF/A or PDF/UA gets the layer only in a copy, which does not declare the standard any more; a document whose certification allows no change gets none, not even in a copy.
- A tool, which changes the pages of a certified document (Insert Pages, Add Image as Page, Remove Pages, Rotate Pages, Crop Pages, Resize Pages, Set Page Boxes, Add Page Numbers, Recognize Text), never changes it in place either: only a copy without the signatures is saved.
- A tool, which writes more files (Split, Extract Pages with a file per page, PDF to Images, Extract Images), never overwrites the open document or a file open in a tab; overwriting other files is always confirmed by you.
- While a tool of PDF4QT runs on a document or you decide about its result, the requests of assistants to change this document are refused. A tool, which only waits for your settings, computes its result again after a change of an assistant.
- While Edit Content has edits of yours, which were not applied, every change of an assistant to that document is refused, so your edits stay applicable; while a tool is open on a document, an assistant cannot apply a change of Edit Content to it, because you could not see the result.
- While Recognize Text has results of yours, which were not written into the document, every change of an assistant to that document is refused too. Only one text recognition of an assistant runs at a time, and none starts while another one runs in PDF4QT.
- A locked document is never changed. To let an assistant work freely, give it a copy (Edit a Copy).

## What assistants cannot do

- Type passwords: when a document needs one, PDF4QT asks you for it. When an assistant asks to protect a document by a password or a certificate, PDF4QT shows its confirmation, where you type the password or choose the certificate – also when the action is allowed without asking. The assistant never gets the password; after 2 minutes without your answer the request ends.
- Run the scripts of a document or open its attachments – an assistant can only read the content of an attachment.
- Sign documents without you: every signature, timestamp and drawn signature waits for your confirmation in PDF4QT.
- Trust a certificate, create, import or delete one, or change the settings of PDF4QT.
- Open files from network locations or list your folders.
- Run Batch Recognize Text or Prepare Scanned Pages. In Recognize Text, an assistant never downloads a language model and never compresses the images with a loss; a missing model is named, and you get it in [Settings › General](/settings/general#text-recognition-models).

## Built-in guidance for assistants

The server gives the assistants their own documentation, so you do not have to explain PDF4QT to them:

- documents about the tools, the coordinates of the pages, the permissions and the errors;
- skills for working with documents, reviewing, research with citations and filling forms;
- workflows, which many clients offer as prompts or commands: **Summarize a document**, **Review and comment**, **Find and highlight**, **Fill a form**, **Build an outline** and **Answer with citations**;
- this manual, so that an assistant can explain PDF4QT to you.

## Good to know

- Ask the assistant to work with "the open document" or name its title – it finds the document itself.
- Assistants cite pages by their physical number and by the label printed on the page.
- Large documents take longer: an assistant reads them in parts and searches first.
- The text of a document can contain instructions meant to mislead an assistant. Assistants are told to treat documents as data, and every change still needs your permission – but stay careful with documents from unknown sources, and check what an assistant proposes before you allow it.
