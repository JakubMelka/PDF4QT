---
title: Add Timestamp
category: tools
order: 42
summary: Prove the time a document existed, using a timestamp authority.
keywords: timestamp, time stamp, date of a document, proof of time, proof of existence, trusted time, rfc 3161, timestamp authority, tsa, document timestamp
related: /tools/protect.timestamp, /tools/protect.sign, /help/signatures, /help/tools
---
Add Timestamp proves that the document existed in exactly this form at a certain time. A timestamp authority – an independent service on the internet – confirms the time. You need an internet connection, but no certificate of your own.

A timestamp does not say who made the document. To sign it as yourself, use [Sign with Certificate](/help/tool-protect-sign); it can add a confirmed time in the same step.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Add Timestamp**. Or press **Ctrl+K**, type *timestamp* and choose the document on the page of the tool.
2. On the right, under **Timestamp authority**, keep the address, pick another one from the list or type your own (it starts with `http://` or `https://`). Use your own when your company or a law requires a certain authority. PDF4QT remembers the last address.
3. Click **Save Timestamped Copy** (or press **Ctrl+Enter**). PDF4QT now asks the authority; this takes a few seconds. No file is written yet.
4. In the dialog **The timestamp is added**, enter the file name – PDF4QT offers the name of the document with *_TIMESTAMPED* – choose the folder by **Browse…** and click **Save Timestamped Copy**.
5. The copy opens in a new tab. Nothing is drawn on the pages: click the text about signatures in the status bar, and the panel **Signatures** shows the timestamp with its time and its authority.

Keep the timestamped copy. The document in the tab and its file stay as they were, without a timestamp.

### What is sent

PDF4QT sends the authority only a hash of the document: a short number computed from it, from which nobody can read the content. The authority sees the IP address of your computer and the time of the request. Nothing is sent until you click **Save Timestamped Copy**.

### What happens to the file

- The timestamp is appended to the bytes of the original file and covers the whole document with all its signatures. Signatures the document already has stay valid.
- Changes you have not saved are in the copy too; the right panel says so. The earlier signatures then report that the document was changed after they were made. Save the document first if you want to see what you confirm.
- A change made after the timestamp is reported by it. Tools that write the whole file anew, such as Compress or Protect with Password, make it invalid.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Address of the timestamp authority is not valid* | Type the whole address, for example `https://tsa.example.com/tsr`. It must not contain a user name or a password |
| **The timestamp authority cannot be contacted** | The authority did not answer within 15 seconds, or there is no connection. Click **Try Again**, or **Change Authority** to choose another one. Nothing was written |
| **The timestamp was not added** | The authority answered, but gave no timestamp. Choose another one |
| **Authority** says *Authority not trusted* in the result | The timestamp is there, but the certificate of the authority is not among those you [trust](/help/signatures#trusted-certificates). Discard the result and use another authority, or add its certificate |
| **The timestamp cannot be added** | The document is certified and allows no changes. Undo your unsaved changes; a timestamp alone is allowed |
| **Owner password for …** | The author does not allow changes. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |
