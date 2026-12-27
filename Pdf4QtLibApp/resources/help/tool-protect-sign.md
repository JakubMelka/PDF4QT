---
title: Sign with Certificate
category: tools
order: 41
summary: Sign a document digitally with your certificate.
keywords: sign, sign a contract, sign a pdf, digital signature, electronic signature, certificate, digital id, pades, pkcs7, signature with timestamp, visible signature, invisible signature, signature field, sign a form, pfx, not trusted
related: /tools/protect.sign, /tools/protect.timestamp, /tools/protect.sign-by-hand, /tools/protect.certificates, /help/signatures, /help/tools
---
Sign with Certificate adds a digital signature. It proves who signed the document and that nobody has changed it since. The open document stays as it is: the signed document is written to a new file.

### Which signature do I need

| Tool | What it proves |
| --- | --- |
| **Sign with Certificate** | Who signed, and that the document has not been changed since |
| [Add Timestamp](/help/tool-protect-timestamp) | That the document existed in this form at a certain time, confirmed by a timestamp authority. Not who signed it |
| [Sign by Hand](/help/tool-protect-sign-by-hand) | Nothing. It draws your signature on the page, like ink on paper. Enough when somebody only asks for a signed page |

You need a certificate with a private key: a .pfx file you got from a certificate authority or your company, or one you create yourself in a minute. Whether a signature made with your own certificate is accepted, or whether the law asks for another one, decides the recipient.

> [!IMPORTANT] Sign last
> Finish the document first: fill in the form, add the comments, protect it with a password, make it smaller. Changes made after signing are reported at the signature, and tools that write the whole file anew, such as Compress or Protect with Password, make it invalid.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Sign with Certificate**. Or press **Ctrl+K**, type *sign* and choose the document on the page of the tool.
2. In the panel **Signer** on the left, click your certificate. If you have none, click **Create Certificate…** (see [Create a certificate](/help/tool-protect-certificates#create-a-certificate)) or **Import .pfx…** there.
3. Type the password of the .pfx file below the list. When it is wrong, the field says so a moment after you stop typing. A certificate of the system store has no password here; the system asks for its PIN when you sign.
4. If you like, fill in **Reason** (for example *I approve this contract*) and **Contact info**. Everybody can read them in the signed document.
5. Choose how the signature looks:
   - To show nothing on the page, click **Visible** in the toolbar and choose **Invisible**.
   - To show it, go to the page, click **Draw** and draw your signature or your name where the signature should be. See [Draw the visible signature](#draw-the-visible-signature).
6. Check the card **Signature** on the right: the type, the page, the signer.
7. Click **Save Signed Copy** (or press **Ctrl+Enter**). The document is signed, but no file is written yet.
8. In the dialog **The document is signed**, enter the file name – PDF4QT offers the name of the document with *_SIGNED* – choose the folder by **Browse…** and click **Save Signed Copy**.
9. The signed copy opens in a new tab. The status bar shows its signatures; click it to see the details, see [Digital signatures](/help/signatures). Send this file, not the original.

### Draw the visible signature

1. Go to the page where the signature should be.
2. Click **Draw** and choose what to draw: **Freehand curve** to sign with the mouse or a pen, **Text label** to type your name, **Image…** to insert a picture of your signature, such as a scan or a photo, or a mark or a shape.
3. Draw it on the page. The drawing works the same way as in Sign by Hand: how to place each element, move it, resize it and change its style is in [Draw on the page](/help/tool-protect-sign-by-hand#draw-on-the-page).

A signature has one appearance. All elements on one page together make it. When you draw on more pages, only the first of these pages is used, and PDF4QT asks before it leaves out the others. When you draw nothing, it asks *Sign without a visible appearance?*: **Back** lets you draw, **Sign Invisibly** signs without a picture.

An invisible signature proves the same as a visible one.

### Sign in the field of a form

Many forms have an empty field for a signature. The menu **Visible** then has the group **Empty signature fields**.

1. Click **Visible** and choose **In field …** with the name of the field.
2. Click **Draw** and draw your signature anywhere in the document. PDF4QT fits it into the field.
3. Click **Save Signed Copy**.

You can draw before or after you choose the field. Without a drawing PDF4QT asks whether to sign invisibly. A field with no place on the page is always signed invisibly, and **Draw** is then gray.

A gray field cannot be signed here; the text under its name says why, for example because the form requires another kind of signature.

### Settings

The first button in the toolbar shows the type and opens a menu with the type and the format:

| Setting | What it does |
| --- | --- |
| **Signature** | The default. The time of signing is taken from this computer |
| **Signature with timestamp** | A timestamp authority also confirms the time. You need the internet. Use it when the time matters, for example for a contract |
| **PAdES** | The default format, the current standard for signatures in PDF |
| **Compatible (PKCS#7)** | Only when the software of the recipient is old and cannot read PAdES |

With **Signature with timestamp**, the left panel has the field **Timestamp authority**. Keep the address, pick another one from the list or type your own. PDF4QT sends the authority only a hash of the signature – a short number computed from it –, never your document; the authority sees the IP address of your computer. Nothing is sent until you click **Save Signed Copy**.

PDF4QT remembers the settings you used the last time, also the reason and the contact info. It never stores the password.

### When others do not trust your signature

A signature made with a certificate you created yourself is intact, but it shows as *not trusted* or *Needs attention*, because nobody else confirms who you are. The recipient decides to trust you:

- In PDF4QT: open the signed document, open the panel **Signatures**, expand the card of the signature and click **Add to trusted certificates**.
- In another program: in its settings of signatures, by a command with a similar name.

Tell the recipient in another way than by the same e-mail that the certificate is yours. A certificate from an authority that the recipient already trusts needs no such step.

### What happens to the file

- The signature is appended to the bytes of the original file, so signatures the document already has stay valid.
- Changes you have not saved are in the signed copy too; the right panel says so. The earlier signatures then report that the document was changed after they were made.
- A password and the restrictions of the document stay.
- The document in the tab and its file do not change. Continue your work in the signed copy.

Closing the tool with a drawing asks **Discard the drawing of the appearance?** first.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Save Signed Copy** is gray | Read the status bar: choose a certificate, type its password, or correct the address of the timestamp authority |
| *Password to open certificate is invalid* | Check Caps Lock and type the password of the .pfx file again. It is not the password of the document |
| *The certificate file uses an old or unknown encryption, which cannot be read here* | The password is not the problem: PDF4QT cannot read this .pfx file. Export the certificate again with a newer encryption (AES) where you got it, or install PDF4QT again when parts of it are missing |
| *Expired on … – cannot be used*, *Not meant for signing – cannot be used* | Choose another certificate. When no certificate in the list can sign, **Create Certificate…** and **Import .pfx…** are below the list; otherwise use [Manage Certificates](/help/tool-protect-certificates#create-a-certificate) |
| **The document cannot be signed** | The author certified the document and allows no change. A signature would break the certification |
| **The timestamp authority cannot be contacted** | Check your connection and click **Try Again**, use **Change Authority**, or **Sign Without Timestamp** |
| *The document already contains digital signatures, which cannot be preserved* | The signed file is damaged or was changed as a whole. Ask for an undamaged copy and sign that one |
| **Owner password for …** | The author does not allow changes. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
