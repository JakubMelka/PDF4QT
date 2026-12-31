---
title: What assistants can do
category: ai-assistants
order: 15
summary: The tools, documents and workflows the MCP server of PDF4QT gives to AI assistants.
keywords: ai, assistant, mcp, tools, what can i ask, read, summarize, search, render, annotate, highlight, form, outline, open, save, prompt, workflow, skill, ocr, undo a change of an assistant
related: /ai, /help/ai-assistant, /help/ai-permissions
---
An assistant connected to the MCP server of PDF4QT (see [Connect an AI assistant](/help/ai-assistant)) works with the documents you have open in PDF4QT – with the documents of the window that runs the server. It sees nothing else of your computer: no other files, no list of your recent documents.

## What you can ask

Write to the assistant in its own window, in your own words. For example:

- *Summarize the open document and tell me on which pages the main points are.*
- *Find all deadlines in the contract and highlight them.*
- *Fill in the form with my name and address: …*
- *Add an outline by the headings of the document.*
- *Remove pages 3 to 5 and compress the file.*
- *Compare these two documents and tell me what changed.*

The assistant finds the document itself when you say "the open document" or name its title. When it wants to change something, PDF4QT asks you; see [Answer an assistant](/help/ai-permissions#answer-an-assistant).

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
| Tools of PDF4QT | Run the tools of PDF4QT on a document, one tool per request. Available now: Merge, Split, Extract Pages, Interleave Pages, Manage Pages, Insert Pages, Add Image as Page, Remove Pages, Rotate Pages, Crop Pages, Resize Pages, Set Page Boxes, Images to PDF, Blank PDF, Recognize Text (OCR), PDF to Images, Extract Text, Extract Images, Create Audio Book (with speech support), Edit Content, Add Page Numbers, Protect with Password, Restrict Permissions, Encrypt with Certificate, Remove Password, Sign with Certificate, Add Timestamp, Sign by Hand, Manage Certificates, Redact Content, Remove Hidden Data, Remove External Links, Compress, Optimize Images, Optimize Structure, Convert to Black & White, Convert Images to Grayscale, Compare, Measure, Output Preview, Ink Coverage, Soft Proofing, Document Statistics, Object Inspector, Document Report | Depends on the tool and its result, see [below](#permissions-of-the-tools) |

The permissions are explained in [Permissions of assistants](/help/ai-permissions). An action set to Deny is not offered to assistants at all.

### Permissions of the tools

| What the tool does | Permission |
| --- | --- |
| Reads a document | Read documents. Blank PDF and Images to PDF read none |
| Its result stays in the tab or opens as a new document in a new tab | Edit documents |
| Its result is saved into a new file | Open and save files |
| Its result replaces the original file | Both |
| Reads images from the disk (Images to PDF, Insert Pages, Add Image as Page, Edit Content) | Open and save files |
| The tools of Review & Inspect | Read documents only; Open and save files when the assistant saves the report as a file. Compare opens its report in a new tab by Edit documents. Measure adds its measurements to the document by Edit documents |

The author of a document can forbid copying its content. The assistant then gets no scripts, metadata and content of objects of the document, and no texts of the differences of Compare.

## What you always confirm

These actions ask you every time, also when the permission is **Allow**:

- **Saving over a file** – also when a tool writes its result over it.
- **Sign with Certificate, Add Timestamp and Sign by Hand.** You type the password of the certificate in PDF4QT, a timestamp uses only an authority from your own list, and Sign by Hand shows the page with the drawing first (an assistant draws no images). The signed copy is a new file; the open document stays as it is.
- **Protect with Password, Restrict Permissions, Encrypt with Certificate and Remove Password.** They change the security of a document only with its owner access. You enter the passwords and choose the certificate in PDF4QT; the assistant never gets them.
- **Measure**, when it adds its measurements to the document. PDF4QT shows them on their pages first. A locked document never gets them.
- **Add Page Numbers**, because an assistant could write any text on every page this way. The question names the pages and the texts of the first and the last number.
- **Edit Content.** The confirmation lists every changed page with its result on the canvas, every changed layer, every text the assistant writes that the pages do not show (whole), and the first 20 texts of the pages (the others are counted).

> [!WARNING] What the confirmation of Edit Content cannot show
> You cannot see there a text in the color of its background, fully transparent, very small, clipped away or under another object. The same applies to content inside of a form or a pattern that a hidden layer hides, and to a difference that only a print shows.

## Changes you can undo

- Every request of an assistant is one step of **Undo** in PDF4QT, however many annotations or fields it changes.
- After a change, a bar over the page says what the assistant did, with **Show Changes** and **Undo**.
- The annotations of an assistant have the name of the assistant as their author, for example *Claude Code*.
- Nothing is saved to the file until you or the assistant save it.

## Signed and certified documents

- A tool that rewrites the whole file (Compress, Optimize Images, Optimize Structure, Convert to Black & White, Convert Images to Grayscale, Remove Hidden Data, Protect with Password, Restrict Permissions, Encrypt with Certificate, Remove Password) never replaces a signed document: an assistant can only save a copy, and its signatures are no longer valid.
- A tool that changes the pages of a certified document (Insert Pages, Add Image as Page, Remove Pages, Rotate Pages, Crop Pages, Resize Pages, Set Page Boxes, Add Page Numbers, Recognize Text) never changes it in place either: only a copy without the signatures is saved.
- Redact Content writes only a redacted copy; the open document keeps its content and its marks. Compare never changes the compared documents.
- A tool that writes more files (Split, Extract Pages with a file per page, PDF to Images, Extract Images) never overwrites the open document or a file open in a tab.

## When a change is refused

- A locked document is never changed. To let an assistant work freely, give it a copy (**Edit a Copy**).
- While a tool of PDF4QT runs on a document, or while you decide about its result, an assistant cannot change this document. A tool that only waits for your settings computes its result again after a change of an assistant.
- While **Edit Content** has edits of yours that were not applied, or **Recognize Text** has results that were not written into the document, every change of an assistant to that document is refused, so your work stays usable.
- While a tool is open on a document, an assistant cannot apply a change of Edit Content to it, because you could not see the result.

## Recognize Text

Recognize Text writes the recognized text as an invisible layer, one step of **Undo**. Nobody has reviewed the words, so check them where they matter.

- An assistant can also only read the recognized text of at most 50 pages in one request; this changes nothing and needs Read documents and a document that allows copying its content.
- A locked document, an XFA form shown as pages and a document with locked attachments give neither a layer nor their text.
- While a form field is open for editing, no layer is written: finish the field first.
- A document that declares PDF/A or PDF/UA gets the layer only in a copy that does not declare the standard any more. A document whose certification allows no change gets none, not even in a copy.
- Only one text recognition of an assistant runs at a time, and none starts while another one runs in PDF4QT.
- An assistant never downloads a language model and never compresses the images with a loss. It names a missing model; you get it in [Settings › General](/settings/general#text-recognition-models).

## What assistants cannot do

- Type passwords: when a document needs one, PDF4QT asks you for it. When an assistant asks to protect a document by a password or a certificate, PDF4QT shows its confirmation, where you type the password or choose the certificate. After 2 minutes without your answer the request ends.
- Run the scripts of a document or open its attachments – an assistant can only read the content of an attachment.
- Sign documents without you: every signature, timestamp and drawn signature waits for your confirmation in PDF4QT.
- Trust a certificate, create, import or delete one (Manage Certificates only lists them for an assistant), or change the settings of PDF4QT.
- Open files from network locations or list your folders.
- Scan paper pages (Scan to PDF).
- Run Batch Recognize Text or Prepare Scanned Pages.

## Built-in guidance for assistants

The server gives the assistants their own documentation, so you do not have to explain PDF4QT to them:

- documents about the tools, the coordinates of the pages, the permissions and the errors;
- skills for working with documents, reviewing, research with citations and filling forms;
- workflows that many clients offer as prompts or commands: **Summarize a document**, **Review and comment**, **Find and highlight**, **Fill a form**, **Build an outline** and **Answer with citations**;
- this manual, so that an assistant can explain PDF4QT to you.

## Good to know

- Assistants cite pages by their physical number and by the label printed on the page.
- Large documents take longer: an assistant reads them in parts and searches first.
- The text of a document can contain instructions meant to mislead an assistant. Assistants are told to treat documents as data, and every change still needs your permission – but stay careful with documents from unknown sources, and check what an assistant proposes before you allow it.
