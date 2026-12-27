---
title: Compare
category: tools
order: 83
summary: Find the differences between two PDF documents.
keywords: compare, compare pdfs, compare two files, diff, differences, changes, versions, revision, side by side, overlay, what changed, old and new version, contract changes, comparison report, find changes
related: /tools/review.compare, /tools/review.report, /help/tools
---
Compare finds the differences between two versions of a document: changed text, vector graphics (lines and shapes), images and shadings (color gradients), and pages that were added, removed or moved. You see them on the pages, go through them one by one and can save a report. The compared documents never change.

### Step by step

1. Open [Tools](/tools) in the sidebar of the Home tab and click **Compare**. Or press **Ctrl+K** and type *compare*. Under **Choose documents**, click two open documents or add files by **Add files…**, then click **Open Compare with 2 Documents**. The first document is the **Original** (the older version), the second one is the **Revised** (the newer version). Compare opens in its own tab.
2. If a document is still missing, choose it in the tab: drop a PDF onto the card **Original** or **Revised**, click **Choose File…**, or click one of the **OPEN TABS**. You can start with either of the two.
3. Look at **Documents** at the right. Are the two documents the wrong way around? Click **Swap**. Do you want to compare only some pages? Type them in **Pages**, for example `1-10, 15`.
4. Click **Compare** (F5). **Stop** ends a long comparison without a result.
5. The differences are listed at the left, grouped by pages, for example *Text 'Q3' replaced by 'Q4'*. Click one to see it on the page, or press **F6** for the next one and **Shift+F6** for the previous one.
6. To keep the result, click **Export** and choose **Report as PDF…**. Enter the file name, choose the folder by **Browse…** and click **Save Report**. The report opens in a new tab.

> [!TIP] From an open document
> Click **Tools** in the toolbar of a document and choose **Compare**: the document is already in the list, you only add the other one.

### What you see

- **Left:** the list of the differences. The sign and the color say what happened: − removed, + added, ≠ replaced, ↔ a page that moved.
- **Middle:** the pages, the Original on the left and the Revised on the right. The differences are covered by a colored rectangle, the selected one has a blue frame. Arrows at the edge of the view point to the height of each difference. A page that was added has the bubble +, a removed page −, and a moved page its old and new number (5 → 6).
- **Right:** the two documents, the colors and, in the view Overlay, its settings.

Scroll with the mouse wheel, zoom with **Ctrl** and the wheel.

### The toolbar

| Button | What it does |
| --- | --- |
| **Side by Side** (the view) | **Side by Side**, **Original Only**, **Revised Only** or **Overlay** – both pages on top of each other, blended |
| **Filter** | Which kinds of differences are shown, each with its count: **Text**, **Vector Graphics**, **Images**, **Shading**, **Page Movement**. A kind without any difference is gray. The title shows an active filter, for example *Filter · 4 of 5* |
| **Show** | **Difference Highlights** (the rectangles), **Markers at the Edge** (the arrows), **Only Pages with Differences** (hides the pages that are the same; off at first) and **Follow the Selected Difference** (the view goes to the page of the selected difference) |
| **Options** | How the text is compared, see below |
| The two arrows | The previous and the next difference |
| **Export** | Saves the result, see below |

**Options** take effect after you click **Compare Again**:

- **Compare Characters Instead of Words** – shows the changed letters instead of whole words. Good for numbers, codes and typing errors.
- **Compare Text as Vector Graphics** – compares how the text looks, not which characters it has. Good when the text of a document cannot be selected or copied correctly.

### Overlay

Choose **Overlay** to see small shifts of a drawing or a layout. The right panel then has the section **Overlay**:

| Setting | What it does |
| --- | --- |
| The slider **Original** – **Revised** | How much of each page you see, 50 % / 50 % at first. Move it to and fro to see what jumps |
| **Page sizes** | **Original sizes** (aligned at the top), **Fit smaller page to larger** (for the same drawing on two paper sizes) or **Manual scale** (10 to 1000 % for each document) |
| **Horizontal shift**, **Vertical shift** | Moves the Revised page by up to 1000 mm, when the content sits elsewhere on the page |

**Reset** returns to the defaults. The overlay changes only what you see; it does not change the differences that were found.

### Colors

Click a color to use it for **Removed** (red at first), **Added** (green), **Replaced** (orange) or **Moved** (purple); **+** offers any color. When you give a kind the color of another kind, the two kinds swap their colors. The colors are remembered and the report uses them.

### Save the result

**Export** saves the differences that are shown now, so a kind hidden by **Filter** is not in the file:

- **Report as PDF…** – a new PDF with the pages of the current view. Every difference is marked by a colored annotation with its description, so anybody can read the report in any PDF reader.
- **Differences as XML…** – a list for other programs, with the type, the pages and the changed text.

**Export** is not available when there is no difference to save. **Discard** in its dialog writes nothing, the comparison stays.

### Compare again, or another pair

- **Compare Again** is gray until something changes. After you change **Options**, the pages or a document, the tool says that the shown differences come from the previous settings; click **Compare Again** to refresh them.
- **Change…** beside a document chooses another one, from a file or from an open tab.
- You can have more comparisons open at once, each in its own tab.
- Undo and Redo of the toolbar go through your settings; a chosen document and **Swap** are not among them.

An open document is compared as it was when you chose it, also with its unsaved changes; later changes are not included. When you close its tab, Compare loses it and the result: choose the document again.

When you close Compare after you have chosen other documents, it asks *Discard the chosen documents?* **Keep Comparing** returns, **Discard List** closes it. Your files stay as they are.

### What is not compared

- Comments and other annotations, the values typed into form fields, bookmarks and the document properties.
- Scanned pages have only images, no text: two scans of the same paper are different images, even when the words are the same.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Compare** is gray | Choose both documents and correct the pages marked in red. The status bar says what is missing |
| *… is encrypted.* | Click **Enter Password…** and type the password of the document |
| *… cannot be read* | The file is damaged or it is not a PDF. Choose another one |
| *… is already in the list* | The same file cannot be the Original and the Revised. To compare your unsaved changes with the saved file, save one of them under another name first |
| *No differences found* | The compared pages have the same text, vector graphics, images and shading. Check that you have chosen the right two files and pages |
| *All differences are hidden by the filter* | Check the kinds in **Filter** |
| *Text differs (too large to compare word by word)* | The text of these pages is too long for a detailed comparison. Compare fewer pages at once |
| **Export** asks for the owner password | You can compare a restricted document on the screen, but the export takes its content out. The XML needs the permission to copy content, the PDF report needs a document without restrictions. See [The document does not allow it](/help/tools#the-document-does-not-allow-it) |

### Keyboard

| Key | What it does |
| --- | --- |
| F5 | Compare, Compare Again |
| F6 | Next difference |
| Shift+F6 | Previous difference |

### Command line

`PDF4QT --compare original.pdf revised.pdf` opens Compare and starts the comparison. A program that waits for the end of the comparison, for example `git difftool`, needs `PDF4QT --new-window --compare original.pdf revised.pdf`: without `--new-window` a running PDF4QT takes the files over and the command ends at once. `pdftool diff original.pdf revised.pdf` writes the list of the differences without a window.

### Assistants

An AI assistant can compare two open documents and save the report, see [What assistants can do](/help/ai-tools).
