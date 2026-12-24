# Errors and what to do

PDF4QT reports two kinds of errors:

- **Execution errors** are tool results with `isError: true`. Their text is written for you: what happened, why, and what to pass or to ask the user. Read it and act on it.
- **Protocol errors** are JSON-RPC errors: the request itself was wrong or could not be served.

## Execution errors

| Error family (start of the text) | Meaning | What to do |
| --- | --- | --- |
| "Invalid arguments: …" | The arguments do not match the schema; the text names the JSON path, such as `search.query` | Fix the named argument. The reference of the tool lists every parameter: pdf4qt://docs/tools/{tool}.md |
| "items[2]: highlight needs quads …" | One item of a batch is incomplete | Fix the item; nothing of the call was done |
| "No open document has the id …" | The tab was closed, or the id is wrong | Call `application.get_state` for the open documents |
| "No document is open in PDF4QT …" | Nothing is open | Ask the user to open the document, or `files.open` a path the user gave you |
| "Several documents are open … Pass documentId, one of: …" | The document is not clear and your client cannot ask the user | Pick the right id from the list, or ask the user |
| "The document is still loading …" | The document is not ready | Try again in a moment |
| "The document needs a password …" | The user must type it in PDF4QT | Ask the user to type it in PDF4QT; never ask for the password itself |
| "The user denied …" | The user said no in PDF4QT | Tell the user; do not repeat the call |
| "The user did not answer … within 2 minutes" | The confirmation expired | Ask the user whether to try again |
| "The user did not type the password in PDF4QT within 2 minutes (state password_required) …" | A protect action (`password`, `permissions`, `certificate-encrypt`, `sign`) waited for the password (or the certificate) in the confirmation of PDF4QT, and the user did not type it | Ask the user whether to try again; never ask for the password itself |
| "PDF4QT already asks the user for a password of another request …" | One confirmation with a password is open; PDF4QT asks for one at a time | Wait for the answer to the first request, then call again |
| "Invalid arguments: …" naming a password or a certificate | A password, a certificate or its password were sent in the arguments; they are typed only by the user in PDF4QT | Leave them out: the action opens the confirmation, where the user types them |
| "The confirmation waited in PDF4QT for 10 minutes without being shown …" | The question never appeared (other questions, a hidden tab or another dialog of PDF4QT) | Ask the user whether to try again |
| "The user does not allow …" | The permission is Deny | Tell the user; the permission can be changed on the AI page |
| "PDF4QT cannot ask the user …" | No confirmation can be shown right now | Ask the user to allow the action on the AI page, or try later |
| "The document is locked in PDF4QT …" | The user locked the document | Ask the user to unlock it or to use Edit a Copy |
| "The document does not allow … (its security settings, ISO 32000-2 Table 22) …" | The author of the encrypted document restricts the action (printing, copying, annotations, forms, pages, changes) | Tell the user which permission is missing; the user can unlock the document in PDF4QT with its owner password (until the tab is closed). Never ask for the password; call again after the user has unlocked it. "… come from the certificate …": no password can lift it |
| "Changing the security of the document needs owner access (ISO 32000-2 7.6.4.1) …" | A protect action (`password`, `permissions`, `certificate-encrypt`, `unlock`) on a document opened with its open (user) password - only the owner changes or removes the encryption, also when the document restricts nothing | Tell the user; the user can unlock the document in PDF4QT with its owner password (until the tab is closed). Never ask for the password; call again after the user has unlocked it |
| "Changing the security of the document is not allowed: it is encrypted with a certificate …" | The recipient permissions of the certificate do not allow changing the encryption (ISO 32000-2 Table 24, bit 2) | Tell the user; no password can lift it |
| "tsaUrl: PDF4QT sends a request only to a timestamp authority of the list of the user …" | `protect.timestamp`, or `protect.sign` with a timestamp, named an authority, which is neither a preset of PDF4QT nor an address the user has used in PDF4QT; nothing was asked, nothing was sent | Use an address of the list in the text; a new authority must first be used by the user in PDF4QT |
| "… The timestamp authority failed (timestampError …)" | The authority did not give the timestamp (no network, no answer within 15 seconds, an HTTP error, an invalid answer); nothing was written | Tell the user; ask before trying again or using another authority |
| "This document is certified with no changes allowed …" | `protect.sign` of a document certified with no changes allowed (ISO 32000-2 Table 257, P 1), or `protect.timestamp` of such a document with unsaved changes | Tell the user; a timestamp is possible after the unsaved changes are undone |
| "The redacted copy was not created …" | The check after `protect.redact` found content, which was not removed under an area; no copy was written | Tell the user what the text says; do not try to get around it by other tools |
| "The tool gave no verified file …" | `sign`, `timestamp` or `redact` gave no checked file; nothing was written | Tell the user |
| "result: … returns its data; it takes neither result nor path" | `protect.certificates` is a list; `review.output-preview`, `review.soft-proof` and `review.object-inspector` return their data | Leave `result` and `path` out |
| "result: save_file writes the file of a format …" | `review.statistics`, `review.ink-coverage` or `review.report` with `format` `none` has no file to write; nothing ran | Set a `format`, or use `return_text` for the data |
| "result: format pdf writes a PDF file, which is no text …" | `review.report` with `format` `pdf` and `return_text`; nothing ran | Use `save_file` with a `path` of a `.pdf` file, or another `format` |
| "The document does not allow copying text and images … Without this permission, review.report works with …" | `review.report` with the sections `javascript` or `metadata` (both on by default) or with `exportStreams` or `streamsAsText`, or `review.object-inspector` with `decodeStream`, on a document, which does not allow copying its content (ISO 32000-2 Table 22, bit 5); nothing ran | Call again without the content, as the text says, or ask the user to unlock the document in PDF4QT with its owner password; never ask for the password |
| "result: output report makes a new PDF document …" / "result: open_new_tab opens the report PDF …" / "result: mode add adds the measurements …" / "result: keep, save_copy and overwrite take the annotations of mode add …" | `review.compare` and `review.measure` take the results of their output: the data and the XML or the CSV by `return_text` or `save_file`, the report of `review.compare` by `open_new_tab` or `save_file`, the annotations of `review.measure` by `keep`, `save_copy` or `overwrite`; nothing ran | Use the result the text names, or change `output` or `mode` |
| "documentIds[1]: The document does not allow … Without this permission, review.compare works with output summary …" | `review.compare` with `output` `xml` (the texts of the differences, bit 5 of Table 22), or with `output` `report`, a new unencrypted document of the inputs, which keeps no restriction of an input (as `pages.merge`); the index names the document; nothing ran | Tell the user; the summary works without it. The user can unlock the document in PDF4QT with its owner password – never ask for the password |
| "Measurement 3: …" / "At most 500 measurements can be given at once." | An item of `measurements` of `review.measure` is not valid (a page outside of the document, a kind, the points of the kind, a point outside of the MediaBox of its page, a scale), or there are too many; nothing ran | Fix the named measurement, or send the measurements in more calls |
| "The document is certified and its certification allows no new annotations …" | `review.measure` with `mode` `add` on a document certified with no annotations allowed (ISO 32000-2, Table 257, P 1 or 2); nothing ran, nothing was asked | Tell the user; `mode` `list` and `csv` work |
| "Soft proofing needs the color management Little CMS 2 …" / "The document has no output intent. Choose a CMYK profile …" | `review.soft-proof` has no color management or no profile to proof against | Tell the user; a profile of Settings › Color management is passed by `profile` when the user names it |
| "PDF4QT is busy with another operation …" | A save, a print or a tool runs on the document | Try again when it has finished |
| "PDF4QT shows a dialog …" | A dialog of PDF4QT is open; changes are refused meanwhile | Try again after the user closes it |
| "Too many requests are waiting for the user …" | 16 requests wait in the tab | Wait for the answers; send fewer calls with more items each |
| "The document changed in the meantime …" | An annotation or an outline item you referred to is gone | Read the document again and call with the current ids |
| "The document changed in the meantime." / "The layers of the document changed in the meantime." / "The tags of the document changed in the meantime." (`edit.content`) | A revision of the script is not the one of the document: a page, the layers or the tags changed after your listing; nothing was written | Call the mode list again and build the script from the new identifiers and revisions; never send the old script again |
| "… The script has to give the revision of the layers …" / "… The script has to give the revision of the tags …" / "The content of the page … is not loaded: the script has to give the revision of the page." (`edit.content`) | The script names a layer, a tag or an object of a page without the revision of its listing; nothing was written | Add the revision of the section or of the page to the revisions of the script |
| "… The operation “paste” is not available in a script …" (`edit.content`) | The clipboard of the editor cannot be used by a script; nothing was written | Use the operation copy |
| "… The text contains the character U+…, which is not allowed." (`edit.content`) | A text of the script has a control character or a character of the text direction; nothing was written | Remove the character |
| "The change of the layer “…” changes … one call changes at most 20." (`edit.content`) | Switching the layer on or off, changing its print or export state or deleting it changes more than 20 pages, which draw it; nothing was written | Tell the user; the change cannot be made by one call |
| "The operations write … which the pages do not show; one call writes at most 20 of them – split the script." (`edit.content`) | The script writes more than 20 texts no page shows (names, titles, alternate texts, glyph meanings, invisible texts, texts in a hidden layer); nothing was written | Split the script into more calls |
| "The operations write a text of the kind … which the pages do not show; such a text has at most 1024 characters – shorten the text." (`edit.content`) | A text no page shows is longer than the confirmation can show whole; nothing was written | Shorten the text; splitting the script does not help |
| "The document changed in PDF4QT after the operations ran, so nothing was written …" (`edit.content`) | The document changed while the script ran or while the confirmation waited; the tool never runs again on a changed document | Call the mode list again and send the operations with the new revisions |
| "The user has unsaved changes in Edit Content open in this document …" (`edit.content` and every change of a document: `annotations`, `forms`, `outline`, a tool with `keep` or `overwrite`) | The user works in Edit Content on the document; a change now would make the work of the user impossible to apply. `save_copy` and reading work | Ask the user to apply or discard the changes, then call again |
| "A tool is open on this document in PDF4QT and covers its pages …" (`edit.content`) | A tool is open on the document, so the user could not see the result of a page before allowing it; `list` works | Ask the user to close the tool, then call again |
| "Another change of the page content of this document runs or waits for the user's answer …" (`edit.content`) | One change of the page content of a document runs or waits for the user at a time | Wait for the answer, then call again |
| "PDF4QT holds the previews of other changes of the page content, which run or wait for the user's answer …" (`edit.content`) | The changes of other documents, which run or wait for the user, hold as many images of their pages as PDF4QT keeps at once | Try again later, when they have ended |
| "… See pdf4qt://docs/tools/edit.md for the operations and their keys." (`edit.content`) | The script failed; the start of the text names the operation and its key; nothing was written | Fix the operation by the reference |
| "PDF4QT recognizes text already …" (`convert.ocr`) | The user, a batch or another call recognizes text; one recognition of an assistant runs at a time. Nothing ran | Try again later; do not repeat the call at once |
| "These language models are not installed: …" / "PDF4QT knows no language model …" (`convert.ocr`) | A model of a language of `languages` (or of the settings) is missing for the `profile`; nothing ran and nothing is downloaded | Tell the user to install it in PDF4QT in Settings > Language models of text recognition, or use installed languages |
| "Nothing was written, because … pages could not be recognized (page 3: …)" / "No page could be recognized (…)" (`convert.ocr`) | Some pages failed; the text names them with their reasons | Tell the user; `allowFailedPages` `true` writes the other pages, `reduceLargePages` `true` recognizes a page, which is too large, with a lower resolution |
| "The document changed in PDF4QT while the tool ran, so nothing was written …" (`convert.ocr`) | The user changed the document during the recognition; the pages are not recognized again by themselves | Tell the user; call again when the user has finished |
| "A form field of the document is open for editing in PDF4QT …" (`convert.ocr`) | The text of the field may not be in the document yet, and a call does not end the editing of the user; nothing ran | Ask the user to finish the field, then call again; `return_text` works also meanwhile |
| "The document is certified and its certification allows no change at all …" (`convert.ocr`) | The certification (P 1) allows not even a copy with a text layer; nothing ran | Use `result` `return_text` |
| "The document declares …, and PDF4QT cannot keep that conformance …" (`convert.ocr`) | A text layer takes the declaration PDF/A or PDF/UA away, so the document itself is not changed; nothing ran | Tell the user; use `result` `save_copy` with a `path` |
| "ocr.pages: expected an object …" (`convert.ocr`) | `pages` is an object as in the other actions of `convert`, not a text | Use `{"pages": "1-3,7"}` |
| "The tab of the document was closed" | The user closed the document while the call ran | Tell the user |
| "… has unsaved changes …" (`view.close`) | Closing would lose the user's changes | Ask the user to save or to close the tab |
| "The user has unsaved work in a tool …" (`view.close`, `view.navigate`) | A tool open in the document holds unsaved work of the user (temporary measurements, a drawing, edited pages); closing or leaving it would lose it | Ask the user to finish or close the tool |
| "The user is answering a question of a tool in PDF4QT …" (`view.*`) | A question of a tool is open in PDF4QT (whether to discard or keep the unsaved work of the user); the views do not change meanwhile | Try again when the user has answered it |
| "… use save_copy" | The document has no file of its own | Use `files.save_copy` with a path |
| "The image would have … megapixels …" / "The image has … MiB, more than the limit of 12 MiB …" | The image is too large | Render with a lower `dpi`, an `area`, or `jpeg` |
| "This tool is not available …" | A tool of the catalog was removed | Call `tools/list` again |
| "The file was written, but the document in the tab of PDF4QT did not take the result …" | `result` `overwrite`: while its file was written, the document was locked, or the user started to work in Edit Content or opened it over the pages (the text says which). The file has the result, the tab shows the previous version until the file is read again | Tell the user |
| "The document is signed: this tool rewrites the file …" | The tool would make the signatures invalid, so `keep` and `overwrite` are refused; nothing ran | Tell the user; use `result` `save_copy` with a `path` |
| "The document has no file …" | `result` `overwrite` of a copy or of an attachment, which has no file | Use `result` `save_copy` with a `path` |
| "The file of the document cannot be written …" | `result` `overwrite` of a read-only file; the tab is unchanged | Use `result` `save_copy` with a `path` |
| "path: the output of this tool is … the file must have the extension …" | `result` `save_file` writes only the kind of file the tool made | Use the extension from the message |
| "The output of the tool is not a text …" | `result` `return_text` of an output in another encoding | Use `result` `save_file` with a `path` |
| "The run was canceled" / "The request was canceled" / "… stopped" | Your client canceled the call, or the server stopped | Nothing; call again if the user still wants it |
| "The user declined …" / "The user did not choose … in the client …" | The user declined a question of PDF4QT in your client | Ask the user in the conversation |
| "The choice of the user expired or is not valid …" | An answer to a question of PDF4QT came too late (5 minutes) | Call the tool again |

## Protocol errors

| Code / HTTP status | Meaning | What to do |
| --- | --- | --- |
| -32602 "Unknown tool" / "Unknown action …" | The tool or the action does not exist, or the user denies it | Use the names of `tools/list` |
| -32602 / -32002 "Resource not found" | The URI does not exist (a closed document) | List the resources again |
| -32601 / HTTP 404 | The method is not implemented by PDF4QT | Do not use it |
| -31001 / HTTP 429 | Too many calls; `data.retryAfterMs` says how long to wait | Wait, then send fewer calls |
| -31002 / HTTP 503 | The server is stopping | Wait until the user starts it again |
| HTTP 401 | The access token is missing or wrong (the user turned on Require access token; it is off by default on this computer and always on with remote connections) | The user must set up the client again with the current token (AI page of PDF4QT) |
| HTTP 403 | The request came from a browser page or an unknown host | Connect directly, not through a browser |
| HTTP 404 with a session id | The session ended (30 minutes idle, disconnected, a new token, a restart) | Initialize a new session |

## Limits

| Limit | Value |
| --- | --- |
| Pages of `text.get_text` per call | 50 (and 1000000 characters) |
| `convert.ocr` | `return_text`: 50 pages and 1000000 characters per call; 32 languages; 100 pages with a reason in `issues`; one recognition at a time |
| Results of `text.search` | 500 |
| Items of `annotations.add` | 500 |
| Pages of `render.overview` | 24 |
| Resolution of `render.page` | 600 dpi, 50 megapixels |
| Attachment content | 8 MiB |
| Text of `return_text` of `review` | 1 MiB (`save_file` writes all of it) |
| Data of a result of `review` | 4 MiB (`dataOmitted`) |
| `review.object-inspector` | `depth` 4, `maxBytes` 1048576, `limit` 1000 items of a list, 10 000 values of an object; a stream is decoded up to 256 MiB |
| Resolution of `review.ink-coverage`, `review.output-preview`, `review.soft-proof` | 4096 pixels of the longer side of a page |
| Pages of `review.soft-proof` | 50 |
| `review.compare` | 2 documents (`documentIds`), 1000 differences in the data (`truncated`; the counts are complete) |
| `review.measure` | 500 measurements per call (each on one page, the pages may differ), 200 points of a measurement, 4194304 characters of the JSON of `measurements`; 10000 measurements listed |
| `edit.content` | 20 pages a call lists, a script names or changes; 500 operations and 4194304 characters of a script; 65536 characters of a text of an operation, 64 of a key; 20 texts of a script, which the pages do not show, each of at most 1024 characters; one change of a document running or waiting; the previews of all waiting and running changes at most as large as those of 4 changes of 20 pages |
| `edit.page-numbers` | 256 characters of `format`; `firstNumber` 1 to 3999, the last number at most 3999 in roman numerals and 2600 in letters; 64 characters of `fontFamily`; `fontSize` 1 to 512 points |
| Text resource of a document | 4194304 characters |
| Waiting confirmations per tab | 16 |
| Confirmation timeout | 2 minutes from the moment the question appears; at most 10 minutes waiting before it appears |
| Confirmation with a password (protect) | One at a time; 2 minutes from the moment it appears, at most 10 minutes waiting before it appears |
| Timestamp authority (`protect.timestamp`, `protect.sign`) | 15 seconds, an answer of at most 1 MiB, no redirection; only an address of the list of the user |
| Drawing of `protect.sign-by-hand` | 1000 elements, 100000 points of all curves, 4096 characters of a text, 4194304 characters of the JSON; no images |
| Wait of `files.open` | 2 minutes for the reading of the file, then 2 minutes from the password screen for the password |
| Calls running at once | 16 per assistant |
| Rate | 20 calls per second (short bursts up to 50) per assistant |

`application.get_state` returns the limits, which apply to you, in `limits`.
