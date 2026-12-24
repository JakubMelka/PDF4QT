---
title: Remove Password
category: tools
order: 54
summary: Remove the encryption of a document you have access to.
keywords: remove password, open without a password, take the password away, unlock, decrypt, remove security, remove restrictions, allow printing, allow copying, remove encryption, unprotect, owner password, forgotten password
related: /tools/protect.unlock, /tools/protect.password, /tools/protect.permissions, /help/tools
---
Remove Password writes the document without any protection: it opens without a password, and everybody can print, copy and change it. The tool also removes the restrictions of a document that opens without a password, and the encryption with a certificate.

**PDF4QT does not break passwords.** You need the owner password of the document, or the certificate it is encrypted for.

### Step by step

1. Open the document with its password, click **Tools** in its toolbar and choose **Remove Password**. Or press **Ctrl+K**, type *remove password* and choose the document on the page of the tool.
2. If the dialog **Owner password needed** opens, enter the owner password and click **Unlock**. It opens when the password you used for opening is not the owner password.
3. The card **What changes** shows the encryption, the password and the permissions before and after.
4. Click **Remove Protection** (or press **Ctrl+Enter**).
5. Choose what to do with the result and confirm. **Save as a copy** is recommended: the protected original stays as it is, and the name of the copy ends with *_unprotected*.

> [!WARNING] Anybody can read the result
> Remove the protection only when the content no longer needs it, and mind where you save the copy.

### Which password do I need

| The document | What you need |
| --- | --- |
| Asks for a password when it opens | The **owner password**. When the author used one password for everything, it is the password you already know, and no dialog opens |
| Opens without a password, but does not allow printing, copying or changes | The **owner password**. Only the author knows it |
| Is encrypted with a certificate | The certificate (.pfx) you open it with, and it must allow the change. A document made by [Encrypt with Certificate](/help/tool-protect-certificate-encrypt) allows it only when all permissions were left checked |

The panel **Current protection** on the left says what you have: **Your access** is *Owner* when you can remove the protection, *Reader* when the owner password is missing. For a certificate, **Opens for** names its holder.

If you forgot the password, nobody can recover it for you. Look for another copy of the document, or ask its author.

### What happens to the file

- The whole file is written anew without encryption. The pages, comments and forms stay as they are.
- A digital signature does not survive that: a signed document can be saved only as a copy, and the signatures of the copy are not valid.

### When something does not work

| What you see | What to do |
| --- | --- |
| **That is not the owner password** | You typed the password for opening, or made a mistake. Check Caps Lock and try again |
| **The protection cannot be removed** | The certificate you opened the document with does not allow it. No password helps; ask the author for another copy |
| **This document is not protected**, **Remove Protection** is gray | There is nothing to remove: the document has no password, no encryption and no restrictions |
| The tool is gray in the panel | The document is locked against changes, which is not the same as protected by a password. See [The document is locked](/help/tools#the-document-is-locked) |

To set another password instead, use [Protect with Password](/help/tool-protect-password#change-the-password): it replaces the old one in one step.
