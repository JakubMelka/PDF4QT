---
title: Interleave Pages
category: tools
order: 15
summary: Put the front and the back sides of a two-sided scan together.
keywords: interleave, alternate, mix, front and back, odd and even, duplex scan, two-sided scan, double sided, both sides, collate, scan of a stack, reversed back sides
related: /tools/pages.interleave, /tools/pages.merge, /help/tools
---
Interleave Pages puts together a two-sided document that you scanned on a one-sided scanner: one file has all front sides, another file all back sides, and the tool alternates their pages – front 1, back 1, front 2, back 2 and so on. To join files one after another, use [Merge](/help/tool-pages-merge).

### Scan the paper

1. Scan the front sides of the whole stack into one PDF file, for example by [Scan to PDF](/help/tool-convert-scan). If your scanner has a feeder for both sides, choose **Feeder, both sides** there; then you do not need this tool.
2. Turn the whole stack over, without changing the order of the sheets, and scan it into another PDF file. The scanner now starts with the back side of the last sheet; the tool expects that.

### Step by step

1. Open [Tools](/tools) in the sidebar of the Home tab and click **Interleave Pages**. Or press **Ctrl+K** and type *interleave*.
2. Under **Choose documents**, click the open document with the front sides, then the one with the back sides, or add the files by **Add files…** or by dropping them. The first one is marked **Front sides**, the second one **Back sides**. Click **Open Interleave Pages with 2 Documents**; the tool opens in its own tab.
3. Check **Sources** on the left. When the two files are the wrong way round, click **Swap**. **Change…** takes another file or an open document instead.
4. Check the first pages in the middle (after a click the arrow keys go to another page). A blue dot is a front side, a green dot a back side, and the text says the page of the scan, for example *front 1*, *back 6*. Both sides of a sheet have to be next to each other. If the back sides come in the wrong order, change **Back sides** in the toolbar.
5. Click **Create PDF** (or press **Ctrl+Enter**).
6. Choose **Open in a new tab** – the new document is not saved yet – or **Save as a file**, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). Your two files are not changed.

The scans have no text you can search. **Then continue with** in the last dialog offers [Recognize Text](/help/tool-convert-ocr), which adds it.

### The settings

| Setting | What it does | Default |
| --- | --- | --- |
| **Back sides** | **Reversed**: the back sides were scanned from the last sheet to the first, as after turning over the whole stack. **In order**: they are in the same order as the front sides | Reversed |
| **Extra pages** | What happens with sides without a partner, when one file has more pages: **At the end** puts them after the others, **Leave out** does not use them | At the end |
| **Thumbnails** | The size of the pages in the preview | Small |

An example with three sheets:

| Back sides | Order of the result |
| --- | --- |
| **Reversed** | front 1, back 3, front 2, back 2, front 3, back 1 |
| **In order** | front 1, back 1, front 2, back 2, front 3, back 3 |

With **Reversed**, *back 3* is the third page of the second file: the back side of the first sheet.

### What happens to the files

- The pages are copied as they are; the pictures are not compressed again.
- Bookmarks of the scans are not kept, and the result says so.
- The result is not protected by a password.

### When something does not work

| What you see | What to do |
| --- | --- |
| *2 front sides have no back side* or the like | The files have a different number of pages. Usually the scanner took two sheets at once: check the scans and scan the missing side again. If the last sheets have only one side, it is fine |
| *Interleave needs PDF files* | A picture cannot be used here. Make a PDF of the pictures by [Images to PDF](/help/tool-convert-images-to-pdf) first |
| **Create PDF** is gray | The tool needs two PDF files it can read. **Sources** says what is wrong with a file |
| A file is protected by a password | Click **Enter password…** in its row under **Sources** |
| A file does not allow printing, copying or changes | The result would not keep the restriction. Click **Enter owner password…** in its row |
| A question when you leave the tool | You have changed the files. **Keep Interleaving** returns to the tool, **Discard List** closes it; your files stay as they are |

An assembly of more scans, or a scan with sheets in a different order, can be put together in [Manage Pages](/help/tool-pages-manage): its menu **Group** has **Alternate two files** too.
