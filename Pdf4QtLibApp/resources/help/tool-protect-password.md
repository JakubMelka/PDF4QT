---
title: Protect with Password
category: tools
order: 51
summary: Require a password to open the document.
keywords: password, protect, lock a pdf, set a password, change the password, new password, forgotten password, lost password, encrypt, encryption, aes, rc4, open password, owner password, user password, password strength, attachments, encrypt attachments
related: /tools/protect.password, /tools/protect.permissions, /tools/protect.unlock, /help/tool-protect-certificate-encrypt, /help/tools
---
Protect with Password encrypts the document, so only a person who knows the password can open and read it. Use it for confidential documents, for example before you send one by e-mail.

To let everybody read the document but not print, copy or change it, use [Restrict Permissions](/help/tool-protect-permissions). To take a password away, use [Remove Password](/help/tool-protect-unlock).

> [!WARNING] A lost password cannot be recovered
> PDF4QT does not store the password anywhere, and it cannot open the document without it. Write the password down in a safe place before you close the document.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Protect with Password**. Or press **Ctrl+K**, type *password* and choose the document on the page of the tool.
2. In the card **Open password**, type the password, then type it once more into **Repeat password**. The eye at the end of the field shows what you typed.
3. Leave **Use the open password for owner access too** checked. Uncheck it only when somebody should be able to open the document but not to change its protection, see [Two passwords](#two-passwords).
4. Look at the panel **After protecting** on the right: it says how the result will be protected. The defaults are right for most documents.
5. Click **Protect Document** (or press **Ctrl+Enter**).
6. Choose what to do with the result, see [below](#save-the-protected-document), and confirm.
7. Close the document, open the protected file and enter the password. So you know that you typed what you meant.

Send the password to the recipient in another way than the file, for example by phone. Whoever gets both in one e-mail can open the document.

### Save the protected document

| Choice | What you have then |
| --- | --- |
| **Save as a copy** (recommended) | A new protected file; its name ends with *_protected*. **The original file stays without a password** – delete it, or keep it where nobody else can read it |
| **Overwrite the original file** | Only the protected file. Make sure that you know the password |
| **Keep in this tab** | The document in the tab is protected, but its file is not until you **Save** it. **Undo** takes the protection back |

### Two passwords

- The **open password** is asked every time somebody opens the document.
- The **owner password** is needed to change or remove the protection later.

By default the open password is also the owner password, so everybody who can open the document can also remove its protection. To keep that for yourself, uncheck **Use the open password for owner access too**, type an **Owner password** and repeat it. Use a password that differs from the open password.

If the document already restricts printing, copying or changes, these restrictions are kept. It then needs its own owner password: the check box is off and gray, and the text below it says why.

### Choose a good password

The line **Password strength** estimates how hard the password is to guess, from *Very weak* to *Very strong*. The marks below it turn green for 12 or more characters, for lower and upper case letters, for digits and for symbols. A longer password is better than a complicated short one. You may use a weak password, the tool only warns you.

### Settings

Both settings are in the toolbar. PDF4QT remembers what you used the last time, but never a password.

| Algorithm | When to use it |
| --- | --- |
| **AES 256-bit** | The default. Very strong, opens in all current PDF readers |
| **AES 128-bit** | Only when the recipient has a PDF reader older than 2010 |
| **RC4 128-bit** | Weak, it can be broken. Only for very old readers |

With AES 128-bit and RC4 128-bit only the first 32 characters of the password count, and only basic Latin and a few accented letters are allowed. The tool says which characters it cannot use.

| Encrypt | What is protected |
| --- | --- |
| **Everything** | The default. The whole document |
| **Everything except metadata** | The whole document but its XMP metadata (information for search programs, such as the title and the author). Anybody can read these without the password |
| **File attachments only** | Only the attached files. **Everybody can read the pages.** Without attachments nothing is protected, and the result says so |

### Change the password

1. Open the document with its current password and open Protect with Password.
2. If the dialog **Owner password needed** opens, enter the owner password. The open password is not enough when the two differ.
3. Type the new password and go on as above. It replaces the old one, also when the document was encrypted with a certificate.

### Open a document whose attachments are encrypted

A document protected by **File attachments only** asks for the password in PDF4QT when you open it. If you do not know it, click **Open without attachments**: you can read the pages, but the document is locked and cannot be changed or saved. To unlock it later, open the panel **Attachments** and click **Enter Password…**.

### What happens to the file

- The whole file is written anew. Its pages, comments and forms stay as they are.
- A digital signature does not survive the encryption, so a signed document can be saved only as a copy, and the signatures of the copy are not valid. If you need both, protect the document first and [sign](/help/tool-protect-sign) it afterwards.
- A document that declares PDF/A (the format for archives) loses the declaration, because PDF/A does not allow encryption. A declaration of PDF/UA (accessible documents) stays.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Protect Document** is gray | Read the status bar at the bottom. Usually a password is missing, not repeated, or *The passwords do not match* |
| *The password contains characters that … cannot use* | Choose **AES 256-bit**, or a password with basic Latin letters |
| *The restrictions of the document are kept, so it needs an owner password different from the open password* | Type another owner password |
| **Owner password needed** | The document is protected already. Enter its owner password. Without it nobody can change the protection |
| **The security cannot be changed** | The document is encrypted with a certificate that does not allow it. Ask the author for another copy |
| The tool is gray in the panel | The document is locked, see [The document is locked](/help/tools#the-document-is-locked) |

The passwords are cleared as soon as the tool starts to work. If you discard the result and try again, type them again.
