---
title: Optimize Structure
category: tools
order: 30
summary: Make the file smaller without changing how its pages look.
keywords: optimize, structure, objects, lossless, clean up, smaller without losing quality, remove unused objects, merge identical objects, recompress, flate, object streams, copy report
related: /tools/optimize.structure, /help/tool-optimize-compress, /help/tool-optimize-images, /help/tools
---
Optimize Structure makes a PDF smaller by cleaning up its inner objects – the small building blocks a PDF file consists of. Every step is lossless: text, images, forms, annotations and the pages look exactly the same. It helps most with files that were edited many times or made by a program that does not compress well. The images are not recompressed; for that use [Compress](/help/tool-optimize-compress) or [Optimize Images](/help/tool-optimize-images).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Optimize Structure**. Or press **Ctrl+K**, type *optimize structure* and choose the document on the page of the tool.
2. Look at **Steps to run** at the right. All six steps are on; you do not have to change anything. **Document** above it shows the size of the file and the number of its objects and streams.
3. Click **Optimize Structure**. The saving is not known before: the tool measures it while it runs.
4. The dialog shows the size before and after, how many steps ran and the time. Choose what to do with the result, see [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). **Copy report** in the dialog puts the sizes and the counts of every step on the clipboard as text.

### Choose the steps

Click **Steps: 6 of 6** in the toolbar and click a step to turn it off or on. **Select all** and **Clear** in the toolbar turn on or off all of them; **Restore defaults** in the menu turns all six on again. The names in the menu are a little longer than those in the right panel. Steps that are off are gray in the right panel: *Will be skipped*.

| Step | What it does |
| --- | --- |
| Embed simple objects | Small values (numbers, names, short strings) are written in place instead of being referenced |
| Remove null objects | Entries without a value are dropped |
| Remove unused objects | Objects no part of the document refers to, leftovers of earlier edits, are deleted |
| Merge identical objects | Objects with the same content are stored once |
| Shrink object storage | The objects are renumbered so no gaps remain |
| Recompress flate streams | Compressed data is compressed again with the strongest setting. The slowest step; it often saves the most |

The tool remembers your choice for the next time.

### What happens to the file

- The file is written anew as a whole, so older versions stored in it are gone. **Fast Web View** (a file arranged for viewing while it downloads) is not kept. With **Remove unused objects** turned off, the objects that only an older version used stay in the file.
- The PDF version of the file stays as it is.
- A declaration of PDF/A or PDF/UA (standards for archiving and accessibility) is removed, because the result is not checked against the standard. The dialog says so.
- A signed document can be saved only as a copy, and the signatures of the copy are not valid.
- A document protected by a password stays protected by the same password.

### When something does not work

| What you see | What to do |
| --- | --- |
| *File cannot be reduced with these steps* under **Result** | The file is already in good order and the result would not be smaller. Nothing was written. Turn on more steps, or use [Compress](/help/tool-optimize-compress), which also reduces the images |
| *Choose at least one step to run.* and a gray **Optimize Structure** | Every step is off. Click **Select all** |
| The tool is gray for a document | The document is locked. Unlock it, or use **Edit a Copy** |
| A question for the owner password | The author does not allow changes, see [When a tool refuses the document](/help/tools#when-a-tool-refuses-the-document) |

### Command line

The same clean-up is available in PdfTool for scripts and batch jobs. The command overwrites its input file, so work on a copy; `--opt-all` runs all the steps, each step has its own option:

```
pdftool optimize --opt-all input.pdf
pdftool optimize --opt-remove-unused --opt-merge-identical --opt-recompress-flate input.pdf
```

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
