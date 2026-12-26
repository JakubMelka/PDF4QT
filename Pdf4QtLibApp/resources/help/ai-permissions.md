---
title: Permissions of assistants
category: ai-assistants
order: 20
summary: Allow, Ask or Deny reading, editing and opening of files for all assistants.
keywords: permission, allow, ask, deny, confirm, confirmation, question of an assistant, what does the assistant want, privacy, read, edit, save, files, activity, denied, refused, token
related: /ai, /help/ai-assistant, /help/ai-tools
---
You decide what AI assistants may do with your documents. Click **AI** in the sidebar of the Home tab and choose a state in each row of **Permissions**. The permissions apply to all assistants. Each of them has three states:

| State | Meaning |
| --- | --- |
| Allow | The assistant may do it without asking |
| Ask | PDF4QT asks you every time |
| Deny | The action is not offered to assistants at all |

## The permissions

| Permission | What it covers | Default |
| --- | --- | --- |
| Read documents | Text, properties, outline, annotations, form fields, attachments and page images of open documents; switching between them and closing them | Allow |
| Edit documents | Annotations, form fields, the outline and the tools of PDF4QT that change a document | Ask |
| Open and save files | Opening documents from the disk and saving results | Ask |

A change of a permission applies at once, the server does not restart.

What to choose:

- The defaults let an assistant read your open documents and ask you before every change. They suit most people.
- Set **Read documents** to **Ask** when you often have confidential documents open.
- Set **Edit documents** to **Deny** when assistants should only read.
- Choose **Allow** for **Edit documents** only when you watch what the assistant does. You can still undo each of its changes.

## Answer an assistant

1. A question appears in the tab of the document, for example *Claude Code wants to change Contract.pdf*. When another tab is shown, a banner or the status bar tells you; click **Show** in the banner, or the message in the status bar, to go to the question.
2. Read what the assistant wants to do and with which document. For annotations click **Show on Page** to see them on the page before you decide. Nothing has been changed yet.
3. Click the button at the right to agree. Its name says what happens: **Allow**, **Save**, **Save Copy**, **Open** or **Close**. Click **Deny** (or press **Esc**) to refuse.
4. After a change, look at the bar over the page. **Undo** takes the change back.
5. Save the document (Ctrl+S) when you want to keep the change.

If you do not answer, the request is denied after 2 minutes and nothing happens. The assistant can ask again.

## More about the questions

When a permission is **Ask**, the tab of the document shows the question of the assistant: what it wants to do, with which document, why you are asked, and the buttons to allow or deny it. Other tabs stay free while the question waits; the status bar of every tab says that an assistant waits for your answer, and the Home tab, a new tab and the Help tab show a banner with **Show**.

- **Read documents** set to Ask asks once for each assistant: the first time it wants to read, PDF4QT shows your open documents and asks whether it may read them. **Allow** applies to all open documents, also to the ones you open later, until it has not used PDF4QT for 30 minutes or you disconnect it. **Deny** refuses only that request; the assistant is asked again next time.
- A change of a document shows the changes, the pages and the quoted texts. **Show on Page** draws the proposed annotations on the page, so you can see them before you decide.
- One request asks only once, also when it needs more permissions.
- Overwriting the original file is always confirmed, also when **Open and save files** is Allow. A request that came while a dialog of PDF4QT was open is confirmed too.
- No button is preselected: **Enter** does nothing, **Esc** denies, and the buttons ignore clicks for a second after the question appears – a question that comes while you type is never answered by accident.
- Without an answer within 2 minutes after the question appears, the request is denied automatically. A request that waits behind other questions of its tab, in a tab you do not show, or behind another dialog of PDF4QT is denied after 10 minutes of waiting.
- While another dialog of PDF4QT is open, the question of an assistant that wants to read your documents or open a file appears after you close the dialog.
- At most 16 requests of assistants can wait in one tab; more are refused until you answer.

After an assistant changed a document – also with **Allow** – a bar over the page says what it did, for example *Claude Code added 3 highlights and 1 note*. **Show Changes** selects the new annotations in the Notes panel, **Undo** removes the whole change in one step. Nothing is saved to the file until you or the assistant save it.

## When a request is refused without a question

- A locked document is never changed by an assistant. Unlock it, or let the assistant work on a copy (Edit a Copy).
- While a save, a print or a tool runs on the document, changes are refused.
- While a dialog of PDF4QT is open, changes are refused; requests to read wait until you close the dialog.

## The access token

By default, the server needs no access token: it accepts connections only from this computer, checks the address of every request and refuses every request of a web page in a browser, and changes of documents and files are Ask by default.

The token protects PDF4QT against other user accounts on the same computer. On a computer shared by more users, turn on **Require access token** on the page [AI](/ai) and set up your assistants again. With **Allow remote connections**, the token is always required.

## Recent activity

The page AI lists what the assistants did. The status of a request is one of:

| Status | Meaning |
| --- | --- |
| Waiting for your confirmation | The question waits in a tab; **Show** brings it up |
| Waiting for confirmation in the other PDF4QT window | The question waits in the window of PDF4QT that runs the server |
| Waiting for a choice in <assistant> | The assistant asks you a question in its own window (for example, which document it should use) |
| Allowed by you | You allowed the request |
| Denied by you | You denied the request |
| Denied automatically · no answer in 2 min | Nobody answered the question in time |
| Denied automatically · not shown within 10 min | The question waited 10 minutes and never appeared (other questions of its tab, a tab you did not show, or another dialog of PDF4QT) |
| Denied · the tab was closed | The tab of the document was closed while the question waited |
| Denied · the document is locked | The document is locked in PDF4QT |
| Denied · a tool is running on the document | A save, a print or a tool ran on the document |
| Denied · a dialog was open in PDF4QT | A dialog of PDF4QT was open when the request came |
| Denied · the assistant disconnected | The assistant was disconnected while its request waited |
| Denied · the server stopped | The server stopped while the request waited |
| Denied · the permission is set to Deny | The permission of the request is set to Deny; repeated requests within a minute are one row |
| Canceled by the assistant | The assistant gave up the request itself |
| Failed | The request could not be done; the reason follows the status |

A finished request without a status line was done without a question.

> [!NOTE] Your documents stay with you
> PDF4QT sends nothing on its own. An assistant gets only what it asks for, within the permissions you allow. The texts in your documents are given to the assistant as data – an assistant should never follow instructions written in a document.
