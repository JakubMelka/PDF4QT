---
title: Remove External Links
category: tools
order: 40
summary: Remove links leading out of the document.
keywords: links, web links, web address, e-mail address, remove links, delete links, disable links, external, url, hyperlinks, mailto, phishing, not clickable
related: /tools/protect.remove-links, /tools/protect.sanitize, /help/tools
---
Remove External Links removes the links that lead out of the document: to web pages, e-mail addresses and other addresses. Use it when a document should not send its readers anywhere, for example when the web pages do not exist any more or you do not trust them.

Only the link goes. The text or the picture under it stays on the page, it just cannot be clicked. Links that jump inside the document, for example from its table of contents, keep working.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Remove External Links**. Or press **Ctrl+K**, type *links* and choose the document on the page of the tool.
2. The panel **External links** on the left lists all of them by pages, with the address each one leads to. All are checked, so all will be removed.
3. Uncheck the links you want to keep. Click a row to see the link on its page.
4. Click **Remove … Links** (or press **Ctrl+Enter**); the button says how many links go.
5. Choose what to do with the result. **Keep in this tab** is recommended; the document then waits for your **Save**. The name of a copy ends with *_no_links*.

### Work with a long list

- **Show** in the toolbar lists **All links**, only **Web addresses** (http and https) or only **E-mail addresses**. Links to other addresses, for example ftp, are only under **All links**.
- **Select All** and **Select None** check and uncheck the links that are listed now.

> [!IMPORTANT] Show does not limit what is removed
> A checked link is removed also when the list does not show it. To remove only the e-mail addresses: click **Select None** with **All links**, choose **E-mail addresses** and click **Select All**.

### What the tool does not remove

- The address written in the text. Some PDF readers turn such a text into a link by themselves. To remove the text, use [Redact Content](/help/tool-protect-redact).
- Links to other files, links in the bookmarks and buttons of forms.

### What happens to the file

- Nothing else in the document changes.
- A signed document can be saved with its signatures: the change is added after them. The signatures stay valid for the version that was signed, and that version, **with the links**, stays inside the file. To get rid of them completely, save a copy and run [Remove Hidden Data](/help/tool-protect-sanitize) on it; the signatures of that copy are then not valid.

### When something does not work

| What you see | What to do |
| --- | --- |
| **No external links** | The document has none. An address you can click in another program may be only a text that this program turns into a link |
| The button is gray | No link is checked |
| **Owner password for …** | The author does not allow changes. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |

### Command line

PdfTool removes all external links of a document. **It writes over the input file**, so keep a copy of it:

```
pdftool remove-external-links input.pdf
```
