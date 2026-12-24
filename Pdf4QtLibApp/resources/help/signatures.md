---
title: Digital signatures
category: open-and-view
order: 55
summary: How PDF4QT verifies the digital signatures and timestamps of a document and which certificates it trusts.
keywords: signature, digital signature, signed, sign, who signed, check a signature, timestamp, certificate, trusted certificates, trust a certificate, verify, verification, valid, invalid, needs attention, not verified, AATL, certificate chain
related: /help/tool-protect-sign, /help/tool-protect-certificates, /help/save-and-print, /help/settings-security
---
A digital signature says who signed a document and whether the document has been changed since. This topic is about checking the signatures of a document you have received. To sign a document yourself use:

- [Sign with Certificate](/help/tool-protect-sign) for a digital signature that others can verify,
- [Sign by Hand](/help/tool-protect-sign-by-hand) for the picture of your handwritten signature,
- [Add Timestamp](/help/tool-protect-timestamp) to prove that the document existed at a certain time.

## Check the signatures of a document

1. Open the document. PDF4QT verifies its signatures and timestamps in the background. The verification is offline: nothing is sent over the network.
2. Look at the status bar at the bottom. It shows a summary, for example *2 signatures · 1 needs attention*. When nothing is there, the document has no signature.
3. Click the summary. The panel **Signatures** opens in the sidebar, with a card for each signature.
4. Read the result on the card, see [What the result means](#what-the-result-means).
5. Click **Show details** of the card to see when the document was signed, the hash algorithm, which part of the document the signature covers, its timestamp and the chain of the certificates from the signer to the root.

*Signed on … · claimed by the signer* means that the time comes from the computer of the signer. Only a timestamp proves the time.

> [!NOTE] A picture is not a digital signature
> A handwritten signature that you see on the page is only a drawing. Only what the panel **Signatures** lists is verified.

## What the result means

| Result | Meaning |
| --- | --- |
| Valid | The document has not been changed since it was signed, and the certificate of the signer is trusted |
| Needs attention | The signature is intact, but something is not certain – usually the certificate of the signer is not trusted or has expired, the document was changed after it was signed, or the file is damaged and what is shown may not be what was signed |
| Invalid | The document has been changed after it was signed, the signature is damaged, or the certificate has been revoked (canceled by its issuer) |

What to do:

| The card says | What to do |
| --- | --- |
| *…the certificate of the signer is not trusted.* | Ask the signer, by another way than the document itself, for the SHA-256 fingerprint of the certificate. When it is the same, trust the certificate, see [Trust a certificate](#trust-a-certificate) |
| *…the certificate of the signer has expired.* | The certificate is old. The signature could have been made while the certificate was valid; a timestamp on the card proves it. Without one, ask the signer |
| *…a part of the document is not covered by it.* | Something was added after the signing, for example a comment. The signed version itself is intact. Ask who made the change |
| *The document has been changed since it was signed, or the signature is damaged.* | Do not rely on the document. Ask the signer for the original file |
| *The certificate of the signer has been revoked.* | Do not rely on the signature, the issuer has canceled the certificate |

## Trusted certificates

A signature is valid only when its chain ends at a certificate you trust. PDF4QT trusts:

- the certificates of the Adobe Approved Trust List (AATL) that come with PDF4QT,
- the certificates of your operating system, when [Use system certificate store](/settings/security#use-system-certificate-store) is on (it is on by default),
- the certificates you have added yourself.

### Trust a certificate

1. Open the panel **Signatures** and click **Show details** of the card.
2. In the chain at the end of the card, one certificate says *Not among trusted certificates*. Click **Add to trusted certificates** next to it.
3. The window shows to whom and by whom the certificate was issued and its SHA-256 fingerprint. Compare the fingerprint with the one you got from the signer.
4. Click **Trust**. The signatures are verified again.

Trust a certificate only when you know where it comes from: every signature made with it, or with a certificate issued by it, will then be shown as valid, in all documents.

### Stop trusting a certificate

The table *Trusted certificates* in [Settings › Security](/settings/security) lists the certificates you have added (type *User*) and, with *Use system certificate store*, the certificates of your system (type *System*); the line below it counts the certificates of the AATL. Select your own certificates and click **Remove** (or press Delete) to stop trusting them; the confirmation shows the name and the SHA-256 fingerprint of each certificate. The certificates of the system are managed by your operating system and cannot be removed here. *Restore defaults* of the section keeps your certificates.

## Settings

Settings › Security has the options of the verification:

- [Signature verification](/settings/security#signature-verification) turns the verification off and on (on by default). Without it, the status bar says *not verified*.
- [Strict mode](/settings/security#strict-mode) treats every warning as an error, so a signature that needs attention is shown as invalid.
- [Ignore expired certificates](/settings/security#ignore-expired-certificates) does not check the validity period of the certificates. Use it with care: an expired certificate is no longer guaranteed by its issuer.
- [Use system certificate store](/settings/security#use-system-certificate-store) trusts the certificates of your operating system.

A change applies at once: the signatures of the open documents are verified again. See [Security settings](/help/settings-security).

## Your changes and the signatures

You can read, print, comment and fill in a signed document. Your changes are saved after the signed part of the file, so the signed version stays in it and can be verified; see [Signed documents](/help/save-and-print#signed-documents). When you save the document, its signatures are verified again, because the file has changed.

Some tools write the whole file anew, for example Compress, and a signature does not survive that. The panel **Signatures** warns you before you save: *The signature will not be valid after saving*. **Undo** brings the signed version back.
