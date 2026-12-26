---
title: Fill in forms
category: edit-content
order: 30
summary: Fill in the fields of a PDF form, undo the changes and save the filled document.
keywords: form, field, fill, fill in, fill out, fillable, complete a form, check box, tick, radio button, text field, choice, list, tab, reset, undo, calculated, xfa, read only, save
related: /help/annotations, /help/tool-protect-sign-by-hand, /help/signatures, /settings/editing#highlight-form-fields
---
A PDF form has fields that you can fill in directly on the page: text fields, check boxes, radio buttons and lists of choices. No tool is needed, just open the document. PDF4QT tints the fields, so you see where you can write.

## Fill in a form

1. Open the document with the form.
2. Click a field and type its value, or choose a value of a list. Check boxes and radio buttons change by a click or by **Space**.
3. **Enter** confirms a text field, **Esc** returns its previous value. A field is also confirmed when you click elsewhere.
4. **Tab** moves to the next field and **Shift+Tab** to the previous one, page by page in the order of the fields of each page; the page scrolls to the field. After the last field **Tab** goes on to the next part of the window.
5. Save the document by **Save**, or save a filled copy by **Save as**.

Every confirmed field is one step that **Undo** (Ctrl+Z) takes back. **Undo** in a field you are just typing in confirms the field first and then takes the step back – **Redo** gives your text back. **Save** and closing the document confirm the field you are typing in, so nothing you have typed is lost.

A form can have a button that resets it. It returns the fields to their default values as one step *Reset form*; **Undo** gives your values back.

## A form without fields

Many forms are only a printed page with lines and frames: nothing is tinted and a click does nothing. You can fill them in too:

- **Insert › Text box** in the toolbar writes a text at any place of the page, see [Annotate a document](/help/annotations#insert-a-note-a-text-box-a-shape-or-a-stamp).
- [Sign by Hand](/help/tool-protect-sign-by-hand) adds a text, a tick, a cross or your signature.

## Sign a form

A field for a signature is not filled in by typing. Use [Sign with Certificate](/help/tool-protect-sign) for a digital signature in the field, or [Sign by Hand](/help/tool-protect-sign-by-hand) for the picture of your signature. Sign as the last step, after all other fields are filled in.

## Fields that cannot be filled

- A **locked** document cannot be changed – click the lock in its tab and choose **Unlock**.
- When the author of the document does not allow filling in the form, the fields do not react. If the document has an owner password, the bar above the page *This form cannot be filled in* offers **Unlock with Owner Password…**. See [The document does not allow it](/help/tools#the-document-does-not-allow-it).
- **Read-only fields** keep their values. You can allow their editing in [Settings › Editing](/settings/editing#allow-editing-of-read-only-fields).
- **XFA forms** are shown, but PDF4QT does not fill them in; a bar above the page says so. See [XFA forms](#xfa-forms).

## XFA forms

An XFA form describes its own pages. PDF4QT draws the form and shows it with the pages of its layout – also when the layout has more pages, or pages of other sizes, than the PDF file. Its fields cannot be filled in and PDF4QT does not run its scripts.

When the pages of the layout differ from the pages of the file, the document is shown for reading only:

- Annotations, notes, the outline, the pages and the properties of the document cannot be changed, and assistants cannot change it either. The bar above the page says so.
- Opening the document does not change it, so it has no unsaved changes. **Save as** writes the original file unchanged, and **E-mail** attaches the original file.
- The thumbnails, the navigation, the page numbers and printing use the pages of the layout. The form itself is drawn on the pages of the document view; the thumbnails and the printed pages show the content of the PDF pages in the size of the layout pages.
- The text of the form is drawn by the form, not by the pages of the file, so the search finds only the text that the pages of the file contain.

## Calculated fields

Some forms calculate fields by scripts, for example a total of other fields. PDF4QT does not run scripts, so these fields are unlocked and a bar above the page tells you to fill in their values yourself.

## Options

[Highlight form fields](/settings/editing#highlight-form-fields) tints all fields that can be filled, and [Highlight required form fields](/settings/editing#highlight-required-form-fields) marks the fields that must be filled; both are on by default. A change of the settings applies at once to the open documents. See [Editing settings](/help/settings-editing).

> [!WARNING] Signed documents
> Filling in a form changes the document. When the document is signed, PDF4QT asks before it saves the changes, and saves them as an update after the signed part of the file, so the signature stays valid for its version. The change after the signature is shown in the signatures of the document.
