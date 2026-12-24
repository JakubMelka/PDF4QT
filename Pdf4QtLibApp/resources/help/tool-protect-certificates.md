---
title: Manage Certificates
category: tools
order: 44
summary: Create, import and remove your certificates, and choose whom you trust.
keywords: certificates, certificate manager, my certificate, digital id, pfx, p12, cer, trusted certificates, create certificate, import certificate, back up a certificate, move a certificate to another computer, certificate folder, delete certificate, expired certificate, self-signed, system store, trust
related: /tools/protect.certificates, /tools/protect.sign, /tools/protect.certificate-encrypt, /help/signatures, /help/settings-security, /help/portable-mode, /help/tools
---
A certificate is your digital identity card. With its private key you [sign documents](/help/tool-protect-sign) and open the documents [encrypted for you](/help/tool-protect-certificate-encrypt). Manage Certificates is the place where you create, import, back up and delete your certificates, and where you say whose signatures you trust.

### Open it

Open [Tools](/tools) in the sidebar of the Home tab, click **Manage Certificates** and then **Open Manage Certificates**, or press **Ctrl+K** and type *certificates*. No document is needed. It opens in its own tab **Certificates**.

The left panel has two lists: **My certificates** and **Trusted certificates**. Click a certificate in the middle and the right panel shows its details: the holder, who issued it, how long it is valid and what it can be used for. Changes are saved at once; **Close** closes the tab.

### My certificates

- **Certificate files** are .pfx files in your certificate folder on this computer. A .pfx file holds the certificate and its private key.
- **From the system store** (Windows) are the personal certificates of the system, for example from a smart card or your company. They are **Read-only** here.
- A file of the older PDF4QT Editor or Viewer is read-only too. **Copy to My Certificates** copies it into your folder, so it stays when you uninstall the older application.

*Details are shown after the password* means that the file was not used in PDF4QT yet. The details appear when you sign or encrypt with it for the first time.

### Create a certificate

1. In **My certificates**, click **Create…**.
2. Fill in the form:

| Field | What to enter |
| --- | --- |
| **Name**, **E-mail**, **Organization** | Who you are. People who get your signature see it. All three are required; without a company, type your name again as the organization |
| **Organization unit (optional)** | Your department |
| **Country** | Set by the region of your computer |
| **Key length** | **2048 bits** is recommended. 3072 and 4096 bits are stronger, but creating the key and signing take longer |
| **Valid until** | The last day you can sign with it. Five years are set, at most 50 are possible |
| **Saved as** | The name of the file; PDF4QT chooses it |
| **Password**, **Repeat password** | Protects the private key. It can be left empty, but then anyone who gets the file can sign as you |

3. Click **Create Certificate**. The new certificate is in the list with the tag **New**.
4. [Back it up](#back-up-your-certificate) and write the password down. Nobody can recover it.

Such a certificate is *self-signed*: you say yourself who you are. A signature made with it shows as not trusted until the recipient decides to trust you, see [When others do not trust your signature](/help/tool-protect-sign#when-others-do-not-trust-your-signature). To sign for people who do not know you, get a certificate from a certificate authority they trust and import it.

### Import a certificate

1. In **My certificates**, click **Import…** and choose the .pfx or .p12 file.
2. The file is copied into your certificate folder. The original stays where it was; delete it if it lies in an unsafe place.

PDF4QT refuses a file that is larger than 1 MB, that has no private key (a .cer or .crt file has none), or that lies on another computer of the network – copy it to this computer first. When the folder has another file of the same name, rename the file you import; an existing file is never replaced.

### Back up your certificate

1. Click **Open Folder**. The file manager shows your certificate folder.
2. Copy the .pfx file to a safe place, for example a USB stick you keep at home.

To use the certificate on another computer, import the copied file there. **Never send a .pfx file to the people you sign documents for**: whoever has the file and its password can sign as you and open your encrypted documents.

### Delete a certificate

Choose the certificate, click **Delete** and confirm by **Delete Certificate**.

> [!WARNING] This cannot be undone
> Without the file you cannot open the documents encrypted for this certificate any more, nor sign with it. Keep a backup, also of an expired certificate. Documents you have signed stay signed.

A certificate of the system store and a file of an older application cannot be deleted here.

### Trusted certificates

A signature is shown as valid only when you trust the certificate of the signer, or the authority that issued it. The table lists the certificates you added (type **User**) and those of your system (**System**, when *Use system certificate store* is on). It is the same list as in [Settings › Security](/help/settings-security#trusted-certificates).

- To trust somebody, ask for the certificate file (.cer, .crt, .der or .pem), click **Add Trusted…** and choose it. You can also trust a signer from the panel **Signatures** of a signed document, see [Digital signatures](/help/signatures#trusted-certificates).
- To stop trusting a certificate you added, choose it and click **Remove**. Its signatures are then no longer shown as valid. Certificates of the system cannot be removed here.

Trust a certificate only when you are sure whose it is. Every signature made with it will look valid in all documents.

The trusted certificates of the older PDF4QT applications are not taken over; add those you need again.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Create Certificate** in the form is gray | Fill in the name, a valid e-mail address and the organization, and type the same password twice |
| **Create…**, **Import…** and **Delete** are gray | PDF4QT runs in the [portable mode](/help/portable-mode), where no private key is written to the computer. Do it in PDF4QT started normally. **Open Folder** and the trusted certificates work as usual |
| Only **Delete** is gray | The certificate is read-only. Hold the pointer over the button to read why |
| **This certificate has expired** | It can no longer sign or encrypt. Create a new one, but keep the old one to open older documents |
| *This certificate is trusted already* | There is nothing to add |
| *The file … is not a certificate (DER or PEM) on this computer* | Choose a .cer, .crt, .der or .pem file; a .pfx file belongs to **Import…** |
