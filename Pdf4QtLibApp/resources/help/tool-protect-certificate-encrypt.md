---
title: Encrypt with Certificate
category: tools
order: 53
summary: Encrypt the document, so only the holder of the certificate can open it.
keywords: certificate encryption, encrypt with a key, encryption, public key, pfx, p12, private key, digital id, encrypt for, certificate security, self-signed certificate, import certificate, open on another computer, backup of the certificate
related: /tools/protect.certificate-encrypt, /tools/protect.certificates, /tools/protect.unlock, /tools/protect.password, /help/tools
---
Encrypt with Certificate encrypts the document for your digital ID: a certificate with its private key, kept in a file (.pfx) or, on Windows, in the certificate store of the system. Only a person who has this certificate and its password can open the result. No password has to be sent with the document.

Use it to keep your own documents secret, or to share documents with people who have the same certificate file. **The tool encrypts only for a certificate you have with its private key.** It cannot encrypt for another person from the public certificate (.cer) that person sent you. To send a document to somebody else, [Protect with Password](/help/tool-protect-password) is usually simpler.

> [!WARNING] Keep a backup of the certificate
> Without the certificate file and its password nobody can open the document any more, not even PDF4QT. Copy the .pfx file to a safe place before you encrypt: **Open Folder** in [Manage Certificates](/help/tool-protect-certificates#back-up-your-certificate) shows it.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Encrypt with Certificate**. Or press **Ctrl+K**, type *encrypt with certificate* and choose the document on the page of the tool.
2. In the card **Certificate**, click your certificate. Without one, click **Create Certificate…** or **Import…** in the toolbar, see [below](#get-a-certificate).
3. Type the **Certificate password**, the password of the .pfx file. It is not asked for a certificate marked **System store**, nor for a file without a password.
4. Look at the panel **After encrypting** on the right. **Opens for** names the only person who will be able to open the document.
5. Click **Encrypt Document** (or press **Ctrl+Enter**).
6. Choose what to do with the result. **Save as a copy** is recommended; the name of the copy ends with *_encrypted*. **The original file stays unencrypted** – delete it, or keep it where nobody else can read it.
7. Close the document and open the encrypted file, to be sure that it opens.

### Open an encrypted document

PDF4QT finds the certificate itself and asks for the password on the screen **This document is protected**. Type the password of the .pfx file there. A certificate of the system store needs no password; Windows may ask for its PIN in its own window.

On another computer, first get the certificate there: open [Manage Certificates](/help/tool-protect-certificates), click **Import…** and choose the .pfx file. Without the certificate the document does not open: PDF4QT says that no certificate in this computer can open it.

### Get a certificate

- **Create Certificate…** makes a new one for you in a minute. See [Create a certificate](/help/tool-protect-certificates#create-a-certificate) for the fields.
- **Import…** copies a .pfx or .p12 file you received, for example from your company, into your certificate folder. See [Import a certificate](/help/tool-protect-certificates#import-a-certificate).

The new certificate is chosen at once. It can be used for [signing](/help/tool-protect-sign) too.

### What the list says about a certificate

| Text | What it means |
| --- | --- |
| **.pfx file** / **System store** | Where the certificate is |
| *Details are shown after the password* | The file was not used in PDF4QT yet. Its name and validity are read when you use it for the first time |
| *from an older PDF4QT application* | A file of PDF4QT Editor or Viewer. Click **Copy to My Certificates**, so you do not lose it when you uninstall the older application |
| *Expired on … – cannot be used* | Choose or create another certificate. Keep the expired file: you still need it to open the documents encrypted for it |
| *Valid from … – cannot be used yet* | The validity of the certificate has not started |
| *Not meant for encryption – cannot be used* | The certificate is only for other purposes. Older versions of PDF4QT created such certificates. Create a new one |

### Settings

| Encrypt | What is protected |
| --- | --- |
| **Everything** | The default. The whole document |
| **Everything except metadata** | The whole document but its XMP metadata (information for search programs, such as the title and the author). Anybody can read these |
| **File attachments only** | Only the attached files. **Everybody can read the pages** |

The encryption is always AES 256-bit.

**Permissions of whoever opens the document** is a card you open by the arrow at its end. Everything is allowed; uncheck an action to forbid it. The actions are explained in [Restrict Permissions](/help/tool-protect-permissions#what-you-can-allow).

> [!WARNING] The restrictions apply to you too
> The document is encrypted for your own certificate. When you forbid anything, you cannot change or remove this protection later, not even with your certificate. Leave everything allowed unless you keep the original.

### What happens to the file

- The whole file is written anew. An earlier protection – a password, restrictions or another certificate – is replaced. Restrictions the document had are not kept, set them again in the card with the permissions.
- A digital signature does not survive the encryption: a signed document can be saved only as a copy, and the signatures of the copy are not valid. Encrypt first and sign afterwards.
- A document that declares PDF/A (the format for archives) loses the declaration. A declaration of PDF/UA (accessible documents) stays.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Encrypt Document** is gray | Read the status bar. Choose a certificate and type its password |
| *Invalid certificate or password* | The password does not open the file, or the file is damaged. Check Caps Lock and type it again |
| **Create Certificate…** and **Import…** are gray | PDF4QT runs in the [portable mode](/help/portable-mode): a private key would stay on a computer that may not be yours. A .pfx file that is in your certificate folder already can be used |
| **Owner password needed** | The document is protected by a password. Enter its owner password |
| **The security cannot be changed** | The document is encrypted with a certificate that does not allow it |

The password of the certificate is used only for this one job. PDF4QT does not store it.
