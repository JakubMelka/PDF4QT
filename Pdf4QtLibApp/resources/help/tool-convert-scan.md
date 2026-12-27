---
title: Scan to PDF
category: tools
order: 61
summary: Scan paper pages from a scanner to a new document or to the end of the open one.
keywords: scan, scan pages, scanner, scan to pdf, paper, digitize, acquire, document feeder, feeder, adf, flatbed, glass, both sides, duplex, two-sided, blank pages, resolution, dpi, paper size, preview, scan more, paper jam, no scanner found, scanner not found, scanner busy, sane, twain, wia
related: /tools/convert.scan, /help/tool-convert-ocr, /help/tool-pages-prepare-scans, /help/tool-convert-images-to-pdf, /help/tools
---
Scan to PDF makes a document of the paper pages in your scanner, or adds them to the end of the open document. Everything happens in the page of the tool: no window of the system and no program of the manufacturer opens. When your pages are pictures on the disk already, use [Images to PDF](/help/tool-convert-images-to-pdf).

### Step by step

1. Turn the scanner on. Lay a page on its glass with the printed side down, or put a stack of sheets in its feeder as the scanner shows it.
2. Open [Tools](/tools) in the sidebar of the Home tab, click **Scan to PDF** and then **Open Scan to PDF**. Or press **Ctrl+K** and type *scan to pdf*. No document has to be open. To add the pages to an open document, click **Tools** in its toolbar instead and choose **Scan to PDF** there.
3. The tool looks for scanners. This can take up to a minute.
4. Check the toolbar: the scanner, the source (**Flatbed** is the glass), the mode, the resolution and the paper. Color, 300 dpi and the usual paper of your region are set at first.
5. Click **Scan** or press **F5**. The pages appear at the left as they come from the scanner.
6. For more pages change the paper and click **Scan More**. They come after the last one.
7. Click the pages at the left and look at them in the middle. Turn, move, replace or remove what is not right, see [Arrange the pages](#arrange-the-pages).
8. Click **Create PDF** (or press **Ctrl+Enter**) and choose what to do with the new document, see [The result](#the-result).

The scanned pages are pictures. To search and copy their text, choose **Recognize Text (OCR)** under **Then continue with** in the last dialog, or run [Recognize Text](/help/tool-convert-ocr) later.

### The settings

The menus offer only what your scanner can do, so some of these choices may be missing.

| Setting | What it does |
| --- | --- |
| Scanner | The scanner to use. **Reload devices** at the end of the menu looks for scanners again, for example after you turned one on |
| Source | **Flatbed** scans one page from the glass. **Feeder** takes a stack of sheets and scans one side. **Feeder, both sides** makes two pages from each sheet. **Automatic** uses the feeder when it has paper |
| Mode | **Color** for photos and colored documents. **Grayscale** for smaller pages with shades. **Black and white** has no shades: the smallest pages, best for plain text, not for photos |
| Resolution | How fine the picture is, see [Choose the resolution](#choose-the-resolution) |
| Paper | **A4**, **A5**, **Letter**, **Legal**, or all that the scanner can see: **Whole glass**, with a feeder **Largest size**. **Automatic** leaves the size to the scanner; only some scanners offer it |
| **Sheets** (right panel) | How many sheets of the feeder are scanned. **All** goes on until the feeder is empty |
| **Quality** (right panel) | How color and gray pages are stored. **Standard** is good for documents, **High quality** for photos and fine detail, **Lossless** keeps the exact pixels in a very large file. Black and white pages are always stored without a loss |

A change is used for the next scan. The pages you have already stay as they were scanned.

### Choose the resolution

| Paper | Resolution |
| --- | --- |
| Letters, invoices and other text, also for [Recognize Text](/help/tool-convert-ocr) | 300 dpi |
| Fine print and drawings | 400 or 600 dpi |
| Photos | 300 dpi to print them in the same size, 600 dpi to enlarge them. Choose **High quality** too |
| Pages only to read on the screen | 150 or 200 dpi |
| Archiving of the finest detail | 1200 dpi |

Twice the resolution is four times more data. At 1200 dpi the scanner sends 16 times more than at 300 dpi, about 400 MB for one A4 page in color: the scan takes much longer and the PDF is much larger. The panel warns you by *Very large pages*.

When the scanner offers many resolutions, the menu has the usual ones, and **Custom** lets you type another one into **Resolution** at the right. A number the scanner does not offer becomes the nearest one it does.

A large paper at a very high resolution, for example **Legal** at 1200 dpi, is more than one page can hold. **Scan** is gray then, and the right panel says which resolution still fits.

### Scan only a part of the glass

1. Put the paper on the glass and choose the source **Flatbed**. A feeder has no preview, because it would take the sheet in.
2. Click **Preview**. The scanner makes a quick picture of the whole glass; it is not a page of your PDF.
3. Drag the blue frame or its handles around the part you want. **Paper** changes to **Custom area** and the right panel shows its size.
4. Click **Scan**. Only the part inside the frame is scanned.

A paper size chosen in **Paper** sets the frame again. **Preview** or **Esc** hides the preview, the frame stays valid.

### Scan More and Stop

One document can have pages from different scans. Scan a stack from the feeder, then choose **Flatbed** and scan the cover from the glass, or change the mode to **Color** for one page: every page keeps its own size, mode and resolution. A stack larger than the feeder is scanned in parts by **Scan More**.

While the scanner works, the button at the right end of the toolbar is **Stop** with the number of the finished pages. **Stop** or **Esc** ends the scan. The finished pages are kept, the page in work is not. The scanner may finish the sheet it has taken in, so the next scan can start a few seconds later. Some scanners take in one sheet more than you asked for by **Sheets**: look at the last sheet that came out, and when it is not among the pages, put it back before **Scan More**.

### Arrange the pages

Click a page at the left to see it in the middle; **Ctrl** or **Shift** selects more. **Selected page** in the right panel shows its size and how it was scanned. A right click on a page has these commands; the buttons above the page turn it, replace it and remove it:

| Command | What it does |
| --- | --- |
| **Turn Left**, **Turn Right** | Turn the selected pages by 90° |
| **Replace by New Scan** | Scans one sheet with the present settings and puts it in the place of the shown page. Put the paper in first |
| **Remove** | Takes the selected pages out |
| **Move Back**, **Move Forward** | Move the selected pages by one place. You can also drag them |

**Undo** and **Redo** in the toolbar go through these changes and through the scans. To straighten the pages or cut off dark borders, use [Prepare Scanned Pages](/help/tool-pages-prepare-scans) on the finished document.

### Remove blank pages

When you scan both sides of a stack, some back sides are empty. The tool marks such pages **Blank** and offers **Remove Blank Pages** with their number above the list. It never removes a page by itself.

- Dust, the text of the other side showing through the paper and shadows along the edges do not count as content. A printed line or a page number inside the page does.
- In a doubt the page is not marked: a page with the holes of a binder, with a stripe from a dirty glass or of dark paper stays.
- A page with nothing but very faint pencil writing, or with a mark right at the edge of the paper, can be marked by mistake. **Color** finds pale marks, such as a stamp or a highlighter, better than **Grayscale**.

> [!WARNING] Look before you remove
> Click every page marked **Blank** before you click **Remove Blank Pages**. **Undo** brings the pages back only while the tool is open.

### The result

**Destination** at the right is offered when you started the tool from an open document:

- **New document**: the pages become a new PDF.
- **Add to** with the name of the document: the pages come after its last page, and the blue button says for example **Add 3 Pages**. This choice is gray when the document is locked or when its author does not allow pages to be added; the line below it says which.

The dialog at the end shows the number of the pages, and the size of a new document. A new document can be opened (**Open in this tab** or **Open in a new tab**) and saved later by **Ctrl+S**, or written at once by **Save as a file**. Added pages have the choices of a changed document, for example **Keep in this tab**. All of them are explained in [Choose what to do with the result](/help/tools#choose-what-to-do-with-the-result). **Then continue with** offers **Recognize Text (OCR)**, **Prepare Scanned Pages** and **Compress**. **Discard result** returns to your pages.

### When you close the tool

Until you accept the result, the scanned pages are only in the open tool; a dot on its tab reminds you of them. When you close the tool, its tab or PDF4QT, the tool asks first, also while it scans or makes the PDF:

- **Keep Scanning** goes back to the pages.
- **Save as PDF…** asks for a file, saves the pages into it and closes the tool. When you cancel the choice of the file or when the file cannot be written, the tool stays open with the pages.
- **Discard Pages** throws them away.

When you sign out of the computer or shut it down, PDF4QT stops that and asks the same question. Answer it, then sign out again.

When another program changes the file of the open document, PDF4QT loads the changed file after you close the tool.

### Keyboard and mouse

| Key or mouse | What it does |
| --- | --- |
| F5 | **Scan** and **Scan More** |
| Arrows, Home, End, Page Up, Page Down | Go to another page in the list; the arrows, Home and End with Shift select more pages |
| Ctrl with an arrow, Ctrl+Space | Moves only the focus; selects the page with the focus or takes it out |
| Ctrl+A | Selects all pages |
| F4, Shift+F4 in the list | Turns the selected pages right, left |
| Alt with an arrow | Moves the selected pages one place back or forward |
| Delete, Backspace | Removes the selected pages |
| Arrows on the frame of the preview, with Ctrl by larger steps | Move the frame; with Shift they change its size (click the frame first) |
| Esc | Closes a message or the preview; stops the scan; then closes the tool |

### When something does not work

After an error the pages scanned so far stay in the tool. **Try Again** scans on; the new pages come after them. When you chose a number of **Sheets**, only the rest of them is scanned. The page that was being scanned when the error came is not among them, so put its sheet back too.

| What you see | What to do |
| --- | --- |
| *No scanner found* | Turn the scanner on, connect it by its cable or to the same network as this computer, install the driver of its manufacturer and click **Reload Devices**. An old scanner may work only with its own program, see below |
| *The scanner is not connected* | Turn it on, check its cable or network and reload the devices |
| *The scanner is busy* | Another program uses the scanner, for example the one of its manufacturer: close it or wait until it has finished, then click **Try Again**. When another tab of PDF4QT scans, wait until its scan has ended |
| *The scanner is warming up* | Wait until its lamp is ready, then click **Try Again** |
| *The feeder is empty* | Put paper in the feeder, push it all the way in and click **Try Again**, or choose **Flatbed** |
| *The paper is jammed*, *The cover of the scanner is open* | Remove the paper, close the cover and click **Try Again** |
| *The scanner took more sheets at once* | Fan the sheets, put the last ones back in the feeder and click **Try Again**. Compare the last pages with the paper |
| *The scanner does not answer* | It has said nothing for half a minute, or for 15 seconds during a preview. Some scanners are slow, so the scan goes on; look at the scanner, or click **Stop** and scan again. If it does not help, turn the scanner off and on |
| *You are not allowed to use this scanner* | Ask the person who manages the scanner, or choose another one |
| *The scanner service of Windows is not running* | Start the service named in the message in the services of Windows, then reload the devices |
| *This scanner cannot be used* | It works only with the program of its manufacturer. Scan with that program, save the pages as pictures and use [Images to PDF](/help/tool-convert-images-to-pdf) |
| *Scanning needs the SANE library* (Linux) | Install the package `libsane1` (Debian, Ubuntu, Linux Mint), `sane-backends` (Fedora, openSUSE) or `sane` (Arch Linux), then click **Try Again** |
| The scanner works in other programs, but PDF4QT installed from Flatpak does not find it (Linux) | PDF4QT from Flatpak uses only the drivers in its package, never those installed in the system. Most scanners work with them, also in the network. When yours needs a driver of its manufacturer, use the AppImage of PDF4QT |
| *Scanning is not available on this system* | This version cannot use a scanner here. Scan with another program and use [Images to PDF](/help/tool-convert-images-to-pdf) |
| *The scanned page cannot be read* | Try again, or choose another resolution or mode |
| *The scanned page is too large* | Choose a lower resolution or a smaller paper, then scan again |
| *The scanned page cannot be stored* | Make some free space on the disk and try again |
| *The scan failed* | Turn the scanner off and on, then click **Try Again** |
| **Preview** is gray | The source is a feeder. Choose **Flatbed** |
| **Scan** is gray | The scanner is used in another tab, or the page would be too large: choose the resolution named in the right panel, or a smaller paper |
| **Create PDF** is gray | Nothing is scanned yet, or the scanner is still working |
| The page is cut off, or it has a wide empty border | Choose the right size in **Paper** and scan it again by **Replace by New Scan** |

### Assistants

The tool is not available to AI assistants: only you can scan.
