# Roadmap

What is planned for PDF4QT: the work that remains before the release of the unified application, the larger topics after it, new tools, and the known defects and small tasks. Nothing here has a date.

## Overview

**P1** = before the first release of the unified application, **P2** = the next versions, **P3** = later, or after a trial shows that it is worth it.

| Priority | Task | What it brings | State | Depends on |
| --- | --- | --- | --- | --- |
| P1 | [Final checks of all tools](#final-checks) | Memory and thread checks on Windows and Linux, manual testing on real systems | Planned | Removal of the old applications |
| P1 | [Removal of the old applications](#removal-of-the-old-applications) | One application instead of Editor, Viewer, PageMaster, Diff and LaunchPad | Done 2026-12-27 | - |
| P1 | Security fixes ([SECURITY_TODO.md](SECURITY_TODO.md)) | Protection against damaged and hostile documents | Planned, some fixed | Removal of the old applications |
| P1 | [Installers and file types](#installers-and-file-types) | Packages for Windows and Linux, association of the file types | Built, to be tried on real systems | Removal of the old applications |
| P1 | [Texts, help and videos](#texts-help-and-videos) | Consistent texts, ready to be translated, and real videos in place of the samples | Planned | - |
| P1 | [Speed of the transparency renderer](transparency-renderer-speed.md) | *Output Preview*, *Ink Coverage* and the preview of *Edit Content* several times faster | Planned | - |
| P1 | [Translation pipeline](#1-translation-pipeline) | Complete and current translations for every release | Planned | Texts |
| P1 - P3 | [Known defects and small tasks](#known-defects-and-small-tasks) | Fixes that do not need a plan of their own | Planned | - |
| P2 | [High-quality rendering](#2-high-quality-rendering) | Pages that look right on the screen and on paper, transparency and overprint included | Planned | - |
| P2 | [Automatic download of trusted certificates](#3-automatic-download-of-trusted-certificates) | Signatures recognized in the European Union are trusted without manual work | Planned | - |
| P2 | [Long-term validation of signatures (LTV)](#5-long-term-validation-of-signatures-ltv) | Signatures that can be verified years later, both checked and created | Planned | Trusted certificates |
| P2 - P3 | [New tools](#new-tools) | Watermark, header and footer, flattening, forms, PDF/A, conversions and more | Proposals | - |
| P2 | [Batch processing](#functions-across-the-tools) | One tool over many files or a folder | Proposal | - |
| P3 | [Barcodes](#6-barcodes) | Reading and creating barcodes and QR codes | Planned | - |
| P3 | [Version for macOS](#7-version-for-macos) | PDF4QT on the third desktop system | Trial build first | Release for Windows and Linux |
| P3 | [PaddleOCR](#4-paddleocr) | A second recognition engine, mainly for Asian scripts and difficult pictures | Trial first | - |

The chapters below say what each part should bring, where the project stands today and what has to be decided first.

## Before the release

### Final checks

They run once over the final sources, after the removal of the old applications and the cleaning of the libraries. How to run them is in [arch/checks.md](../arch/checks.md).

| Task | What to do, what to look out for | Priority |
| --- | --- | --- |
| Valgrind | The whole set of tests. The tests of *Add Page Numbers* have never run under it. | P1 |
| AddressSanitizer | The whole set on Linux (with UBSan) and on Windows; the last small fixes were tested without it. `UnitTestsAppToolPagesLifetime` must run completely, with the rows `-end-` that end the application while a tool is open: a full run has never been finished. | P1 |
| ThreadSanitizer | The whole set, mainly `UnitTestsAppData` `abandonedWorkers` and `UnitTestsAppToolPages` `gridWorkersLeaveGlobalPoolWhenIdle`, `gridPicturesOfHostilePages`. The known reports that are no races are described in [arch/checks.md](../arch/checks.md). | P1 |
| The whole collection of documents | `UnitTestsDocumentToolCorpus` over all documents (the collection is not a part of the repository). Under AddressSanitizer at most 4 to 6 processes at a time and without the two samples of an endless rendering in the folder `Bugs` (`infiniteloop.pdf` and the one whose name begins with `runsforever`): one page takes minutes and gigabytes there. In `UnitTestsContentRoundTrip` `corpus` about 15 of the largest files end by the time limit, so they are not checked completely. | P1 |
| A rare failure to watch | `UnitTestsAppPagesLifetime` `about-page-0` failed once and 320 repetitions did not repeat it; the deletion of pages was rewritten since then. | P2 |

### Manual testing

The automatic tests run without a real window system, printer or screen reader. To be tried by hand:

- **Window:** the window without a system frame on Windows 10 and 11, X11 and Wayland, remembered geometry, more monitors with different scaling, high DPI, themes.
- **Input:** work without the mouse, keyboard layouts with AltGr, input methods, drag and drop and the clipboard with other applications, touch, pen and touchpad.
- **System:** printing on real printers, sending by e-mail, file dialogs (also in Flatpak and AppImage), end of the session with unsaved changes, more instances and the opening of files from the shell.
- **Documents:** a collection of real files (damaged, huge, signed, encrypted, forms, XFA, Asian and right-to-left texts), compared with the old Viewer and with other programs; every tool over them; performance of large documents.
- **Assistants:** the MCP server with real clients. The names of some clients and the links to their documentation are marked *unverified* in `pdfappmcpclientnames.cpp` and `pdfappmcpclientsetup.cpp`; check and correct them.
- **Accessibility:** the whole application with a screen reader (see [User interface and accessibility](#user-interface-and-accessibility) for what is known already).
- **Speech:** *Create Audio Book* has never been tried on Linux and in Flatpak.
- **Scanners:** *Scan to PDF* was tried with the glass of one network scanner on Windows. To be tried: the feeder, both sides, the errors (a jam, no paper, an open cover, a scanner turned off), a scanner connected by USB, any scanner on Linux.
- **Beta:** several days of common work, then testers with their own documents.

### Texts, help and videos

The order matters: first the texts, then the update of the translations ([Translation pipeline](#1-translation-pipeline)).

| Task | What to do | Priority |
| --- | --- | --- |
| One pass over the texts of *Edit Content* | The same thing is named in two ways, straight and curly quotation marks are mixed, "which", "where" and "whether" follow a comma where American English uses "that", tooltips end with and without a period, plurals are written in two styles (`%Ln` and a branch for one item). The notice about the left out parts of an SVG says "0 pictures and 1 effect" (`pdfappeditcontenttools_image.cpp`). Three texts about the reading of layers are never shown. Some tests compare the texts literally. | P1 |
| Plurals written by hand | The confirmation of the import of a settings backup (`pdfappsettingssection_storage.cpp`) builds the plural itself ("%1 more certificates"); use `%Ln`, which also formats the number. | P1 |
| Errors of the tools for assistants stay English | The errors of a run are made by `tr()` in the core (`pdfdocumenttool_content.cpp`, `pdfcontentmcp.cpp`, `pdfcontentjson.cpp`, the other tools of the catalog) and go to the assistant unchanged. After the translations are updated, the assistant would get them in the language of the user, while its documentation quotes them in English. Carry an English text beside the translated one; test it with a translator installed. | P1 |
| The default format of *Add Page Numbers* | `PDFAppPageNumbersToolGUI::translateDefaultFormat` replaces "Page @ of #" by its translation, also when the user has stored or typed that text. The parameter model has to remember which values were read from the storage. | P1 |
| Labels in Settings | The same setting is called *Language* in the panel *Read aloud* and *Locale* in Settings: use *Language*. *Thumbnail image cache size* limits the whole shared cache of images: call it *Image cache size*. | P2 |
| Videos on the page *Support* | `PDFSupportVideoCatalog` contains sample entries that lead to the channel, not to real videos. Fill in the real ones. | P1 |
| Catalog of videos from the website | A new video now needs a new version of the application. Planned: a signed file `videos.json` on the website of the project, downloaded at most once a day in the same way as the check of updates and only when that check is turned on. Its content is not trusted (strict check of the format, plain text, only links to YouTube). The built-in catalog stays for the first start and for work offline, and each release updates it. Needs a new table of the database (a migration) and a decision about the address of the website. | P2 |

### Removal of the old applications

All tools of the unified application are finished. Order:

1. **Check of completeness:** every function of Editor, Viewer, PageMaster and Diff has its place in the unified application; what is missing is decided before the removal. *Done 2026-12-26: 544 functions compared, nothing prevents the removal. The small gaps are added before it, the others are in [Known defects and small tasks](#known-defects-and-small-tasks). Not taken over: files `.pagemaster`, bookmarks exported by the old Viewer, `--theme-light` / `--theme-dark` and the old default shortcuts. The release notes say it.*
2. **One separate commit** removes the applications Editor, Viewer, PageMaster, Diff and LaunchPad, the library `Pdf4QtLibGui`, the plugins (`Pdf4QtEditorPlugins`, `PDFPlugin`) and what belongs to them: CMake targets, tests, documentation. The core, `Pdf4QtLibWidgets` and `PdfTool` stay. *Done 2026-12-27.*
3. **Cleaning of `Pdf4QtLibWidgets`:** the places marked `TODO(remove-old-apps)`, among them `PDFWidgetAnnotationManager::showSelectionMenu` and `showUnselectableAnnotationMenu`, which show a menu by `exec()` and are used only by the old applications. Then the deferred deletion ([arch/conventions.md](../arch/conventions.md)) also in this library, in place of its own lifetime guards. This changes the ownership of objects, so the lifetime tests and the memory checks run again after it. *Done 2026-12-27, with the code which nothing used any more; `CodeGenerator` is gone and the viewer of JBIG2 is `Pdf4QtJbig2Viewer`.*
4. **[SECURITY_TODO.md](SECURITY_TODO.md):** the items that concern only the old applications get the status *removed with the old applications*. They are not deleted.
5. The remaining security fixes.

Must not be lost: the language models of the text recognition downloaded by the old Editor. The unified application reads them from the same folder (`PDFOCRModelManager::getApplicationDataRoot`). The settings and the history of the old applications are not transferred. Projects `.pdf4qt-ocr` of the versions 1.7.0 to 1.7.2 still open, they are saved as `.ocrproj`. Version 1.6.0.0 stays in the history of the repository and in the published packages.

### Installers and file types

The packages of the unified application are built: MSI, MSIX and ZIP for Windows, AppImage and Flatpak for Linux. The package `.deb` is not made any more. Each package is checked by a script (`WixInstaller/check_package.py`, `cmake/CheckLinuxPackage.cmake`): its files, license texts, icons and names. No package has been installed on a real system yet.

| Task | What to do | Priority |
| --- | --- | --- |
| Trial on Windows | A clean Windows 10 and 11: installation, update from 1.7.2 (one PDF4QT stays, in `Program Files`), a double click on a PDF, `.pdfasm` and `.ocrproj` and on more selected files, removal. The same for the MSIX package. | P1 |
| Trial on Linux | AppImage and Flatpak on X11 and Wayland: start, file dialogs, opening of the three file types, a USB and a network scanner in the Flatpak. The first run of the workflows on GitHub. | P1 |
| Signing | The Windows packages by [Release_Process.txt](../Release_Process.txt). | P1 |
| Flathub | New screenshots, the release entry and the manifest in the repository of Flathub; the reason for `runFullTrust` in the Microsoft Store. | P1 |

### Design

| Task | What to do | Priority |
| --- | --- | --- |
| Design file in agreement with the application | Some states of the application have no drawing and some drawings show an older state; the application is right in both cases. Two things are to be decided on the way: the look of a keyboard shortcut in a tooltip (plain text or a frame) and the icon of the color picker (an own pipette in place of the crosshair). | P3 |

## Larger topics

### 1. Translation pipeline

**Goal:** a new or changed text of the application gets into every language by a repeatable process, not by a manual effort before a release.

**Today:** eleven languages in `translations/*.ts`. The files are updated by the target `PDF4QT_lupdate` and built by `release_translations`, both started by hand. A large part of the texts has no translation, and the texts of the new application have not been processed yet. The user guide and What's New are Markdown files in English; the application can already load translated versions of both.

**Scope**

- One command or CI job: extract the texts, find the new and changed ones, translate them, check the result, build the `.qm` files.
- Machine translation as the first draft, marked as unreviewed until a person confirms it. A reviewed translation is never overwritten.
- A glossary for each language (tool names, PDF terms) and a context for short texts, so that the same word is translated the same way everywhere.
- Automatic checks: placeholders (`%1`, `%Ln`), plural forms, keyboard mnemonics, HTML tags, length of the texts of buttons.
- A report of the completeness of each language, and a rule from which level a language is offered to the users.
- The English plural forms, which come from `PDF4QT_en.ts` as well. Until that file is updated, new texts with `%Ln` show "1 files".
- **All translations are made anew** (decided 2026-12-26). The present files hold translations of the old applications and a part of them is by a machine without a review, so they are not taken over: every language starts from an empty `.ts` file, made after the removal of the old applications. `PDF4QT_lupdate` alone is not enough for it, because it keeps the texts of the remaining classes and offers translations of the same texts elsewhere.

**Before the first run:** the tasks of the chapter [Texts, help and videos](#texts-help-and-videos).

**To decide**

- Which service or model translates, and whether volunteers contribute by a platform (Weblate, Crowdin) or by pull requests.
- Whether the user guide is translated too, or only the user interface.
- Support of right-to-left languages, which needs work in the layout of the windows, not only translations.

**Done when** a release contains no untranslated text in the languages that are offered as complete, and the check runs in CI.

### 2. High-quality rendering

**Goal:** one renderer that is correct and good-looking at every zoom, fast enough for normal viewing, and used for the screen, printing and export alike.

**Today:** pages are drawn by QPainter or Blend2D, which implement only basic transparency. A separate renderer, `PDFTransparencyRenderer`, handles transparency groups, blend modes, spot colors and overprint, but it works in software and serves only Output Preview, Ink Coverage and previews. The known gaps are listed in [NOTES.txt](../NOTES.txt), chapters 8 to 11.

**Scope**

- **Correctness:** full transparency (groups, soft masks, blend modes, knockout) in the normal view, overprint, rendering intent and black point compensation taken from the document, remaining font types.
- **Very wide lines:** `QPen::setWidthF` refuses a width of 32,768 and more and leaves the width 1, so a line given in a strongly reduced space is drawn many times thinner (`PDFPainterHelper::createPenFromState`). The width has to be converted to a space where it fits, or the path stroked by hand.
- **Spacing of glyphs:** the advance of a glyph of an embedded font comes from the font program, not from `/Widths` and `/W` (`PDFRealizedFontImpl::fillTextSequence`). A document in which they differ gets another spacing than in viewers that use the dictionary. For simple fonts this is a deliberate deviation in [NOTES.txt](../NOTES.txt), for Type 0 fonts it is not recorded. Either record it, or use the dictionary; that changes the rendering of existing documents, so it needs a test with a font whose widths differ and a comparison over real documents.
- **Appearance:** sharp small text, thin lines with automatic stroke adjustment, smooth downscaling of images and scans, gradients without banding.
- **Speed:** a decision for each page - simple pages by the fast path, pages with transparency by the full one; tiles and a progressive preview for heavy pages; possibly the GPU.
- **Speed of the existing transparency renderer:** a task of its own with a higher priority (P1), described step by step in [transparency-renderer-speed.md](transparency-renderer-speed.md).
- **Inline images:** the abbreviation `/I` of `Indexed` inside a color space array (`/CS [/I /RGB 1 <...>]`, ISO 32000-2, Table 92) is refused (`pdfcolorspaces.cpp`).
- **Faster decoding of images:** `PDFAbstractColorSpace::getImage` reads and converts each pixel separately; a black and white scan of 4368 x 6375 pixels takes almost 4 seconds, and *Stop* waits for it. An image with one component of at most 8 bits has at most 256 values: compute their colors once and copy them. The result must be the same pixel by pixel, also with `/Decode` and `/Indexed`.
- **Consistency:** the same result on the screen, in print, in thumbnails and in exported pictures.
- **Measurement:** a set of reference pages compared automatically with approved pictures, and a time budget for each page, so that every improvement and every regression is visible.

**To decide**

- Extend the existing transparency renderer, build on Blend2D, or start a new GPU backend.
- What the reference is: other viewers, or pages with a result known from the specification.

**First step:** the reference set and the measurement. Without them nobody can say that a change made the rendering better.

### 3. Automatic download of trusted certificates

**Goal:** the application knows the current certification authorities, so that a valid signature from a recognized provider is shown as trusted without importing certificates by hand.

**Today:** the Adobe Approved Trust List (AATL) is a file built into the application and becomes old until the next release. The user can add certificates or use the store of the system. The trusted lists of the European Union are not supported.

**Scope**

- **EU trusted lists:** the List of Trusted Lists (LOTL) published by the European Commission and the national lists it refers to, in the format ETSI TS 119 612. From them the certificates of the providers of qualified signatures, seals and timestamps.
- **AATL** updated the same way, instead of only with a release.
- **Verification of the lists themselves:** the signature of the LOTL against the certificates published in the Official Journal of the EU, then each national list against the LOTL. A list that fails is not used and the last good one stays.
- **Correct use of the lists:** the status of a service at the time of the signature, not only today, and the difference between a qualified and an ordinary certificate shown to the user.
- **Storage and updates:** a local copy with the date of the last update, an update on demand and at a set interval, work without the Internet with the stored copy.
- **Privacy:** no download without the consent of the user; the settings say exactly what is contacted and when. Nothing about the opened documents is ever sent.

**To decide**

- Whether the lists are downloaded by the application itself from the official sources, or prepared and distributed by the project.
- Whether the automatic update is offered at the first signed document or only in Settings.
- Which other lists follow (for example the United Kingdom or Switzerland).

**Done when** a document signed by a qualified certificate from any member state shows a trusted signature, and a forged or damaged list is refused.

### 4. PaddleOCR

**Goal:** a second engine in *Recognize Text*, which users can choose where Tesseract gives poor results: Chinese, Japanese and Korean, photographs, text in pictures, low quality scans.

**Today:** the recognition is independent of the engine (`PDFOCREngine`, `PDFOCREngineRegistry`), and Tesseract is a separate library behind that interface. The model manager, the review, the batch and the text layer do not depend on Tesseract directly, but only one engine was ever used with them.

**Scope**

- A new library beside `Pdf4QtOcrTesseract` that implements the same interface: detection of text lines, orientation, recognition, confidence.
- Mapping of the results to words and characters. PaddleOCR works with whole lines, while the review and the text layer need the position of each word.
- Models in the language manager: size, source, checksum, license, download only with the consent of the user.
- The choice of the engine in the settings of the tool, in the batch, in `PdfTool` and for the assistant, with an automatic recommendation by language.
- A comparison of both engines on the same set of pages: error rate, time, memory.

**To decide**

- The runtime: Paddle Inference, or the models converted for ONNX Runtime, which is smaller and easier to build on all three systems.
- Whether the engine is a part of the installation or an optional download, because of its size.
- Whether the GPU is supported in the first version.

**First step:** a small trial outside of the application that compares the quality and the size on real scans. The topic continues only when the difference is worth the size.

### 5. Long-term validation of signatures (LTV)

**Goal:** a signature stays verifiable after the certificate expires or the authority ends. The application checks such signatures correctly and can also create them.

**Today:** signatures are created in the PAdES format, with a timestamp if the user wants one (levels B-B and B-T). When verifying, revocation lists (CRL) stored in the document are used, but OCSP responses are not, nothing is looked up on the Internet, and long-term validation as a whole is not performed. Document timestamps can be created and verified, without storing their validation data.

**Scope**

- **Validation**
  - Revocation by CRL and OCSP, first from the data in the document (`/DSS`, `/VRI`, the signature itself), then online if the user allows it.
  - Validity judged at the proven time of the signature: the timestamp of the signature and the chain of document timestamps, not the date of today.
  - A clear result for the user: valid now, valid at the time of signing, cannot be proven, and why.
- **Creation**
  - Level B-LT: certificates, CRL and OCSP responses stored in the document after signing.
  - Level B-LTA: a document timestamp over them, and its renewal before it expires.
  - A tool *Add Validation Data* for documents signed earlier, also by somebody else. It is an incremental update, so the existing signatures stay valid.
- **Standards:** ISO 32000-2, 12.8.4 and 12.8.5; ETSI EN 319 142-1 (PAdES) and ETSI EN 319 102-1 (validation procedure); RFC 5280, RFC 6960, RFC 3161.

**To decide**

- Whether *Sign with Certificate* creates the level B-LT by default when an Internet connection is allowed.
- Online checks and privacy: a request to an authority reveals that somebody verifies the given certificate.

**Depends on** the trusted certificates (chapter 3): without current authorities there is nothing to validate against.

**Done when** documents created by PDF4QT pass an independent validator (for example the DSS demonstration of the European Commission) as B-LT and B-LTA, and reference documents of other programs are judged the same way.

### 6. Barcodes

**Goal:** read the codes that are in a document and add new ones without another program.

**Today:** nothing. Barcode fields of XFA forms are recognized, but a message is shown in place of the code.

**Scope**

- **Reading:** find the codes on the pages, both in scans and drawn as vectors; show the type, the content and the position; copy them or export a table (CSV, JSON).
- **Creating:** a code as vector graphics placed on a page, with the size, quiet zone, error correction and the text below it. The most common types first: QR Code, Data Matrix, PDF417, Aztec, Code 128, Code 39, EAN / UPC, ITF.
- **Series:** a different code on every page (a number, a value from a table, the name of the file), similarly to *Add Page Numbers*.
- **Use of the codes in other tools:** *Split* at the pages with a separator code, names of files taken from a code, separator sheets in *Scan to PDF* and in the batch recognition.
- **Forms:** drawing of the XFA barcode fields, later the barcode fields of AcroForm that encode the values of other fields.
- **Command line and assistant:** the same functions in `PdfTool` and for the assistant.

**To decide**

- The library. ZXing-C++ is a natural candidate: it reads and writes and has a permissive license.
- One tool with two modes, or a tool for reading and a tool for creating.
- Safety: a link read from a code is only text until the user opens it, and it goes through the same rules as the links of the document.

**First step:** reading and creating as two simple functions; the series and the use in other tools after that.

### 7. Version for macOS

**Goal:** the unified application on macOS, with the behavior its users expect.

**Today:** nothing has ever been built there. Qt and all libraries support the system, and the code already counts with it in many places (folders, keyboard, buttons of the window, opening of a file from Finder). All of this comes from reading the code.

| Part | What to do | Effort |
| --- | --- | --- |
| Build | The parallel algorithms of the standard library (`std::execution`: `pdfvisitor.h`, `pdfexecutionpolicy.h`) are not offered by the compiler of Apple by default; the few places need another way. A job in CI. | Low |
| Fonts | The search for substitute fonts uses fontconfig on every system but Windows (`pdffont.cpp`). Use Core Text, otherwise some documents are shown with another font. | Medium |
| Look and behavior | Menu bar of the system, closing of windows, full screen, gestures of the trackpad, sending by e-mail. It cannot be checked without a real computer. | Medium |
| Certificates | Connection to Keychain. Certificates from files are enough for the first version. | Medium |
| Scanning | *Scan to PDF* needs a third backend (ImageCaptureCore), without any window of the system. The application can be built without scanning, so the first version may do without it. | Medium to high |
| Package | An application bundle in a disk image, signed and notarized by Apple, for Apple silicon and possibly for Intel too. | Medium |

**First step:** a trial build with the tests in CI, which offers macOS. It needs no computer of Apple and shows the real extent.

**To decide after it**

- Purchase of a computer for the testing and of the yearly Apple Developer account. Without a signature the system blocks the application.
- Who will test it and report defects: a third system is a permanent work, not a single task.
- The oldest supported version of macOS (given mostly by Qt) and whether Intel is supported.

**Done when** the application installs from a signed package, the tests pass in CI, and the manual testing has been done on a real computer.

## New tools

Proposals, not promises: none of them blocks the first release. In each table the most wanted tools are first. The effort is a rough estimate: **low** = a user interface over an existing function, **medium**, **high** = a large new part or an external component. The last column says what the library or the application has today.

### Organize Pages

| Tool | What it does | Priority | Effort | What exists today |
| --- | --- | --- | --- | --- |
| Remove Blank Pages | Finds empty pages and offers them for removal | P3 | Low | *Convert to Black & White* and *Recognize Text* detect blank pages, *Remove Pages* removes chosen ones; the two are not connected |
| Multiple Pages per Sheet | Puts 2, 4 or more pages on one sheet, with a grid, margins and order | P3 | Medium | Nothing |
| Make Booklet | Reorders and pairs the pages for a booklet folded at the spine | P3 | Medium | Nothing |
| Overlay Pages | Puts the pages of one PDF over or under the pages of another, for example a letterhead | P3 | Medium | Nothing |
| Page Labels | Edits the page numbers shown by viewers (i, ii, 1, 2, A-1) | P3 | Medium | The labels are read and shown, the page tools keep them correct, *Remove Hidden Data* removes them |
| Poster | Divides a large page into tiles for printing on smaller paper | P3 | Medium | Nothing |

### Create & Convert

| Tool | What it does | Priority | Effort | What exists today |
| --- | --- | --- | --- | --- |
| PDF to Word, Excel, PowerPoint | Exports to editable office files; needs a reconstruction of the layout | P2 | High | *Extract Text*, the text layout, the tags of a document |
| Office to PDF | Converts office files, probably by an external program such as LibreOffice | P2 | High | Nothing |
| Convert to PDF/A | Makes an archival, self-contained PDF, which authorities and archives require | P2 | High | The tools only remove a declaration of PDF/A that they would break |
| Text to PDF | Makes a PDF from plain text, Markdown or HTML | P3 | Medium | Nothing |
| Rasterize PDF | Replaces the content of each page by its picture; the text is then neither searchable nor selectable. It is not a protection against copying. | P3 | Low | The rendering; the same can be done by *PDF to Images* and *Images to PDF* |
| PDF to SVG | Exports pages as vector pictures | P3 | Medium | Nothing |
| E-Invoice | Creates, reads and checks electronic invoices in a PDF (ZUGFeRD, Factur-X) | P3 | High | Attached files can be read and saved |

### Edit

| Tool | What it does | Priority | Effort | What exists today |
| --- | --- | --- | --- | --- |
| Add Watermark | Text or an image across the pages, with opacity, rotation, position and page range | P2 | Medium | *Add Page Numbers* writes the same text on every page, a stamp can be copied to all pages; no picture, opacity or rotation as a part of the content |
| Header & Footer | Text, date, title, file name and page number in several places at once | P2 | Medium | *Add Page Numbers* writes one place at a time, without a date and names |
| Flatten | Draws comments and filled form fields into the content of the pages and removes them as objects. It is not a protection against changes. | P2 | Medium | The drawing of annotations and fields, the writing of new content |
| Prepare Form | Creates and changes form fields, later finds them automatically | P2 | High | Filling in of forms, creation of signature fields |
| Remove Comments | Removes comments by type or author | P3 | Low | *Remove Hidden Data* removes all comments at once |
| Bates Numbering | Continuous numbering with a prefix and a suffix over more documents | P3 | Medium | *Add Page Numbers* for one document |
| Import / Export Form Data | Values of a form as FDF, XFDF, CSV or XML | P3 | Medium | Nothing |
| Import / Export Comments | Comments without the document, and a printable summary of them | P3 | Medium | Nothing |
| Generate Outline | Creates the outline from the headings or from the text of the pages | P3 | Medium | The outline can be edited by hand; personal bookmarks are generated from its chapters |
| Set Initial View | Sets the layout, the panel and the zoom for the opening of the document | P3 | Low | The settings are read and shown in *Properties* |
| Detect Links | Makes links from the web addresses in the text | P3 | Medium | Links are added by hand |
| Page Background | A color or a picture behind the content | P3 | Medium | Nothing |

### Protect & Sign

| Tool | What it does | Priority | Effort | What exists today |
| --- | --- | --- | --- | --- |
| Add Validation Data | See [Long-term validation of signatures](#5-long-term-validation-of-signatures-ltv) | P2 | High | Validation data of a document are partly read |
| Find & Redact | Ready patterns (e-mail, phone, bank account, identity number, date) and one step from the search to the redaction | P3 | Low | *Redact Content* searches by a text or a regular expression and marks the results |
| Remove Scripts & Actions | Removes JavaScript and actions that start programs | P3 | Medium | *Document Report* lists the scripts (`PDFJavaScriptScanner`); no tool removes only them |
| Certify Document | A certification signature that limits later changes | P3 | Medium | The restrictions of a certified document are read and respected |

### Optimize

| Tool | What it does | Priority | Effort | What exists today |
| --- | --- | --- | --- | --- |
| Repair PDF | Repairs a damaged file, says what was repaired and saves it. The category would then be called *Optimize & Repair*. | P2 | Medium | A damaged file is repaired when it is opened, and saving writes it anew; there is no report and no tool |
| Convert Colors | Converts the whole content, text and vector graphics included, to grayscale, sRGB or CMYK | P3 | High | *Convert Images to Grayscale* converts only images |
| Clean Up Scans | Removes noise and turns pages upright automatically | P3 | Medium | *Prepare Scanned Pages* straightens, splits and crops; *Recognize Text* cleans only its working picture |
| Fast Web View | Linearizes the file for reading during the download | P3 | Medium | Only the reading of such files |
| Embed Fonts | Embeds missing fonts, makes subsets or replaces a font | P3 | High | New text of *Edit Content* is written in an embedded subset |

### Review & Inspect

| Tool | What it does | Priority | Effort | What exists today |
| --- | --- | --- | --- | --- |
| Check PDF Standards | Checks PDF/A, PDF/X or PDF/UA and reports what is wrong | P3 | High | Nothing |
| Search in Files | Searches the text of all PDF files of a folder | P3 | Medium | The search and the text index of one document (`PDFDocumentTextIndex`) |
| Check Accessibility | Checks tags, alternate texts and the reading order. With it: automatic tagging, tagging of a part of a text, the connection of annotations and form fields with the structure, and the reading order inside of one structure element (the text flow gives the texts of an element first and its children after them, whatever their order is). | P3 | High | *Edit Content* edits the tags, the alternate texts and the attributes of tables by hand |
| Word Count | Counts words, characters and pages | P3 | Low | Nothing |

### Functions across the tools

| Function | What it does | Priority | What exists today |
| --- | --- | --- | --- |
| Batch processing | One tool over many files or a folder: *Compress*, *Protect with Password*, *Remove Hidden Data*, *PDF to Images*, *Split* and others. It needs the state of each file and a repetition of only the failed ones. | P2 | *Batch Recognize Text* for the text recognition, `PdfTool` for scripts |
| Adding attachments | Attaches a file to the document in the panel *Attachments* | P2 | Attachments can be opened, saved and removed |
| Own stamps | Stamps from a picture or a text of the user | P2 | A fixed set of stamps |
| Watched folder | Files that appear in a folder are processed automatically | P3 | Nothing |
| Moving a tab to a new window | A tab continues in a window of its own, with its unsaved changes | P3 | More windows are possible, but each of them is a separate process, so the state of the document has to be handed over |
| Frequently used tools | A third personal section beside the pinned and the recent tools | P3 | The use of the tools is counted already |
| MP3 in *Create Audio Book* | A smaller file than WAV. To be decided whether it is worth another library. | P3 | WAV |

### Not planned

- **AI chat, summaries and translation of documents.** They need a cloud service or a large model, against the principle of local work without an account. An assistant of the user can be connected by the MCP server.
- **Requests for a signature by e-mail and shared reviews.** They need a service on a server.
- **Multimedia, portfolios and rights management.** Rarely used. Work on 3D content has a branch of its own.
- **Specialized measuring** (radius, volume, counting of elements). It is meant for the building industry.
- **Chains of tools started by one step.** Collections stay groups of tools; the result of a tool offers the next one.

## Known defects and small tasks

Each table is sorted by priority. *To be confirmed* means that reading of the code was not enough to say whether it is a defect.

### Documents and the core

| Task | Where | Priority |
| --- | --- | --- |
| **Object streams.** A complete save writes every object separately, so a file that had object streams is often not smaller after *Compress* or *Optimize Structure*. The repair of a damaged file does not unpack object streams, so nearly all objects of such a file are lost. Both have to be done together, or our own damaged files could not be repaired. Rules: ISO 32000-2, 7.5.7 and 7.5.8 (streams, `/Encrypt`, `/Length` of a stream and objects with a generation other than 0 stay outside); the limits of `processObjectStreams` hold for the repair too; test encrypted files as well. | `pdfdocumentwriter.cpp`, `PDFDocumentReader::readDamagedDocumentFromBuffer` | P1 |
| **Older versions of a damaged file.** When the last version of a damaged file cannot be read, the oldest content is shown and the versions between are not tried. Go from the newest to the oldest (the borders are `%%EOF` / `startxref`, with a limited number of attempts), take the first readable one and say so in the bar. A forged signed file must still be reported as invalid. | `PDFDocumentReader::readDamagedDocumentFromBuffer` | P2 |
| **Extracted text of ligatures.** A code whose text has more than one UTF-16 unit (a ligature "fi" mapped to two letters, a character above U+FFFF, glyph names such as `T_h`) has no character in the text layout, so it is missing in *Extract Text*, the search, the selection and the reading aloud. Divide the glyph into more characters and its box along the advance. Traps: `PDFTextLine` sorts by x, so a zero advance gives an undefined order; the halves of a surrogate pair would be separate characters. | `pdfpagecontentprocessor.cpp`; [NOTES.txt](../NOTES.txt), 9.10.2 and 9.10.3 | P2 |
| **Metadata of an encrypted document.** With `/EncryptMetadata false` and a catalog in an object stream, all metadata streams are taken as not encrypted, also those of pages and images, which then stay unreadable. Decrypt and unpack the catalog first, then decide. Do it with the object streams. | `PDFDocumentReader::processSecurityHandler` | P2 |
| **Layers and the drawing threads.** The state of a layer is changed in the main thread while the threads that compile pages read it; the compilation is stopped only afterwards. No effect was seen. Give the threads a copy of the states, as the thumbnails do. | `PDFOptionalContentActivity::setState`, `PDFDrawWidgetProxy` | P2 |
| **Comments in the sources** that refer to internal working notes: rewrite them so that they can be understood on their own. | sources and tests | P2 |
| **Pointer to the color manager.** A color management object keeps a pointer to its manager, which may be gone. It is not read after the creation. Pass it only to the functions that create the profiles. | `PDFLittleCMS::m_manager` (`pdfcms.cpp`) | P3 |
| **Warnings of GCC.** A deprecated member of OpenJPEG (`bpp`, correctly only `prec`) and an ambiguous index of `QByteArray`; 11 warnings, no real error. | `pdfimage.cpp`, `pdfsignaturehandler.cpp` | P3 |
| **Names of the formats** (settings backup, bookmarks, recognition project and the recognized text layer) contain the name of the application. To be decided when the application is renamed; what is written into the files of users must be readable forever. | `pdfdatabase.h`, `pdfbookmarkrepository.cpp`, `pdfocrproject.h`, `pdfocrtextlayerwriter.h` | P3 |

### Rendering and fonts

Wide lines, the spacing of glyphs and the decoding of images are in [High-quality rendering](#2-high-quality-rendering).

| Task | Where | Priority |
| --- | --- | --- |
| **Characters above U+FFFF** (emoji, rare Asian characters) typed into a text with a Type 0 font of the document are never found in that font, because the value is cut to 16 bits. A substitute font is written in place of it, and typing the character again after a save adds one more. Nothing is drawn wrong. Compare the whole code point (`getToUnicodeText`). | `PDFType0Font::buildEncodeMap` (`pdffont.cpp`) | P2 |
| **Cell of an uncolored tiling pattern.** Only the color operators are ignored. The specification forbids also `ri`, `sh`, the painting of an image (an image mask is allowed) and the entries `TR`, `TR2`, `BG`, `BG2`, `UCR`, `UCR2`, `HT` of `gs`; they are applied. *Edit Content* should then mark the ignored operators too. | `pdfpagecontentprocessor.cpp` (`isColorOperatorsIgnored`), `pdfcontenttreebuilder.cpp`; ISO 32000-2, 8.7.3.3 | P3 |
| **Dictionary of `gs`.** `/LC` and `/LJ` are read as real numbers instead of integers, and `/OPM` is not limited to 0 and 1. | `PDFPageContentProcessor::processApplyGraphicState` | P3 |
| **Output color profile** offers only sRGB. A profile of the monitor could be offered too. | `PDFCMSManager::getOutputProfilesImpl` | P3 |

### Edit Content

| Task | Where | Priority |
| --- | --- | --- |
| **Orientation of a replaced picture.** The orientation from EXIF is known only until the picture is copied and pasted or the document is saved. *Replace* then turns the new picture by the orientation of the old one (a photograph upside down). The best way: rotate the samples of an oriented JPEG when it is inserted, so the orientation never gets into the matrix; the price is one new compression. | `pdfcontentcommands_images.h` (*KNOWN LIMIT*) | P2 |
| **New groups can be edited only after *Apply Changes*.** A form or a pattern cell made in the session (*Make this use unique*, a new transparency group, a pasted form) can be opened, but not changed. The session has to build an editable container of the new object and the writer has to write it; Undo of the command that made the object must drop the changes inside. | `pdfcontenteditsession.cpp`, `PDFContentDocumentWriter`, `pdfcontentgroups.h` | P2 |
| **Notice "Fallback font used"** is shown for every character of a new text, although the font is the one chosen by the user. Show it only for a character that the font of an edited text of the document does not have. | `PDFAppEditContentTextEditor::createEncodingNotice` | P2 |
| **SVG with connected scripts.** An Arabic word divided into more styles (another color of one letter) gets isolated letters at the border of the styles, and Indic ligatures can fall apart, because each part is laid out without its neighbors. Take the glyphs Qt has laid out already. | `PDFContentPaintDeviceEngine::drawTextItem` (`pdfcontentpaintdevice.cpp`) | P2 |
| **Pen after Undo.** The last node of a curve is read back as a corner, so the next segment is a line. Remember the outgoing control point of the last node beside the step of Undo. | `pdfappeditcontenttools_shapes.cpp` | P3 |
| **Operations with paths** are refused from about 38 overlapping round shapes (26 for an exclusion), because Qt could compute them for more than a second. The limit can be raised when the computation runs in the background and can be canceled. | `pdfcontentpathoperations.h` (`MAXIMUM_WORK`, `MAXIMUM_CROSSINGS`) | P3 |
| **Index for snapping** is built in the main thread at the first drag after each change: 0.2 seconds for a page with 20,000 objects. | `pdfcontentsnap.cpp` | P3 |
| **Price of a command** grows with the page: 5 ms for 30,000 objects, 35 ms for 100,000. Acceptable now. A container editor that prepares only the touched objects would be about 5 times faster, but it needs a test that compares it with the complete one on large trees. Related: a refused command prepares the whole editor too, and `getDirtyPages` walks all loaded contents after a replacement of objects. To be measured: a command inside of a pattern cell. | `PDFContentContainerEditor` (`pdfcontentnode.cpp`), `PDFContentCommandWork::getContainer` | P3 |
| **Rounding of copied colors.** A command that copies a color (the eyedropper) writes `0.123450004` in place of `0.12345`. It cannot be seen. Take the components from the operands of the operator. | `PDFContentCommandHelper::makeColorValue` (`pdfcontentcommandengine.h`) | P3 |
| **Type 3 font after an error.** When the library cannot read the substitute font just made, its objects stay in the session and may be written. To be confirmed. | `createVersion` (`pdfcontentfonts.cpp`) | P3 |

### Tools for pages

| Task | Where | Priority |
| --- | --- | --- |
| **Actions after *Remove Pages*.** An action "go to a page" that is the second or a later one in a chain `/Next` stays after its page is removed. Walk the whole chain with a visited set and a depth limit, and remove only the affected links (ISO 32000-2, 12.6.2). | `PDFDocumentPageRemoval::isActionRemoved`, `filterActions` (`pdfdocumentpageoperations.cpp`) | P2 |
| **Attachments after *Split*.** The second and later parts lose the attachments but keep `/Collection` and `/PageMode /UseAttachments`, so they open with an empty panel. Remove both keys. | `removeDocumentAttachments` (`pdfdocumentsplitter.cpp`) | P2 |
| **Merge of forms.** A period inside of a partial name of a field, and the handling of scripts in a partial result with only one PDF. To be confirmed by a small test. | `pdfdocumentmerger.cpp` | P3 |
| ***PDF to Images* and a huge media box.** A page is refused although its crop box is small, because the whole media box is rendered. Render only the crop box. | `PDFDocumentToolPdfToImages::getPageGeometry` | P3 |
| **Limits of an assembly.** 65,536 pages but 100,000 items: the second limit is never reached. Use the same number. | `PDFDocumentAssembly::MAXIMUM_ITEM_COUNT` | P3 |
| **Work in the main thread.** *Split* computes the parts and the names of the files at every change (*By size* of a document with 10,000 pages was never measured), *Merge* reads the headers of all pictures during its check. Measure first. | `pdfapptoolgui_split.cpp`, `pdfdocumenttool_merge.cpp` | P3 |

### User interface and accessibility

| Task | Where | Priority |
| --- | --- | --- |
| **Remove a session.** A session whose files are gone stays in the lists of *Open* and *Recent* until newer sessions push it out. Offer *Remove* in its row and in the menu on *Home*. | `PDFAppSessionList`, `PDFSessionRepository` | P2 |
| **Input methods in form fields.** Chinese, Japanese and Korean cannot be typed into a form field on the page, and the touch keyboard does not appear. `PDFDrawWidget` needs `Qt::WA_InputMethodEnabled` while a text field is edited, `inputMethodQuery` and `inputMethodEvent`. | `pdfdrawwidget.cpp`, `pdfwidgetformmanager.cpp` | P2 |
| **Order of the Tab key in the tools.** It goes from the page and the right panel to the left panel, which is built last. Expected: toolbar, left panel, page, right panel. The panels cannot be scrolled by the arrows, so a text below the last control of a long panel may be out of reach of the keyboard. Go through the panels of all tools. | `pdfapptooldocumentpage.cpp`, `pdfapptoolpanelparts.cpp` | P2 |
| **Text of the page for a screen reader.** The text of the displayed page and the form fields on it are not available to a screen reader; only the controls around the page are, and *Edit Content* has accessible objects of its own. | `PDFDrawWidget`, the document view | P2 |
| **Selected row that is not clickable** (the chosen input of *Compare*) is not announced as selected by a screen reader. | `PDFTileRow::setStaticChosen`, `PDFComponentButtonAccessible::state` | P2 |
| **A new page shown scrolled.** After a navigation the focus goes to some control of the new page, and the page scrolls to it. Scroll only when the focus moves by the keyboard inside of the same page. It is solved only in the help. | `PDFAppScrollArea::onFocusChanged` (`pdfappworkspace.cpp`) | P2 |
| **Tree of the help** does not react to clicks after a refused navigation: the flag `m_isNavigating` is not returned. | `pdfapphelppage.cpp` | P2 |
| **Copy and continue.** After *Save as a copy* with the opening of the copy and a next tool, the tool does not start when a second result dialog is open, because the copy opens only after that dialog is closed. Pass the tool in the request for the opening. | `pdfapptoolresultdialog.cpp`, `PDFAppOpenRequest` | P2 |
| **Status bar of an open tool** shows the old name and size of the file after *Save As*. | `PDFDocumentToolShell` (listen to `fileChanged` too) | P2 |
| **Signals during the destruction.** The fields of *Blank PDF* and the page range of *Insert Pages* report the end of editing while the form is destroyed, and the filter of the panel *Notes* asks a list that may be half destroyed. The same pattern caused a crash elsewhere; here none was seen. | `pdfapptoolgui_blank.cpp`, `PDFAppToolPageRangeField`, `PDFAppNotesPanel::eventFilter` | P2 |
| **Copied table.** *Select table* joins the cells by semicolons without quotation marks, so a semicolon or a line break in a cell damages the table. Quote such cells (RFC 4180), possibly offer tabs too. | `PDFSelectTableTool` (`pdfwidgettool.cpp`) | P2 |
| **Scanner drivers of Linux in a separate process.** A driver of SANE runs inside of the application, so a driver that crashes or ends its thread in a bad moment can freeze or close PDF4QT, and the scanned pages with it. The known case is fixed (`PDFSaneScannerHelper::loadUnwinder`); a complete protection is a small helper program that runs the driver and sends the pages. | `Pdf4QtScanner`, `pdfsanescanner.cpp` | P3 |
| **Remaining time.** When *Compress* is started during the measuring, the card jumps to 0 % and promises "About a second left". Start from the real progress and compute the time from the progress since the start. | `PDFDocumentToolShell::onRunStarted`, `getRemainingSeconds` | P3 |
| **Suggested next tools** follow the lock of the original document, also when the next tool runs over an unlocked copy. | `pdfapptoolresultdialog.cpp` (`isDocumentLocked`) | P3 |
| **Text of a write error** is in the language of the system, not of the application. Use own texts by the kind of the error and the text of the system as a detail. | `PDFAppToolResultDialog::showWriteError` | P3 |
| **Name with two colons** is refused on Linux, where it is valid. | `PDFAppToolPathRules::hasStream` | P3 |
| **Estimated size in *PDF to Images*** disappears after a change of the rendering settings and is not computed again. | `PDFAppToolGUIPdfToImages::startEstimate` | P3 |
| **Right panel of *Compress*** jumps at each change of the preset, because the card of the measuring is lower than the card of the result. | `pdfapptoolgui_compress.cpp` | P3 |
| **Own colors for reading are lost.** A preset overwrites the two colors of the user, and *Custom...* does not return them. Store them separately. | `pdfappsettingssection_colormodes.cpp` | P3 |
| **Custom properties.** *Properties* changes the existing custom properties of a document but cannot add a new one. | `pdfappdocumentpropertiespage.cpp` | P3 |
| **Settings.** Separate the built-in, system and own profiles in the lists of color profiles. The import of a backup checks a large file twice in the main thread (seconds for 128 MB). The list of the watched security settings is in two places. The page *Storage* reads its files at every show, and the focus can jump away from *Delete...*. | `pdfappsettingssection_colormanagement.cpp`, `pdfappsettingssection_storage.cpp`, `pdfdatabase.cpp` | P3 |
| **Printing on Linux** has no duplex, no more pages on a sheet, no properties of the printer and no print to a PDF file; the old applications had them by the dialog of Qt. Before the release for Linux. | `pdfappprint*` | P1 |
| **Clicked links.** A destination `/FitR` only goes to the page and does not fit its rectangle, `/XYZ null null null` may scroll to the middle of the page, and a link to a missing page goes to page 1. Destinations written as `<< /D [...] >>` in the old dictionary `/Dests` are not read (ISO 32000-2, 12.3.2.4). | `PDFDrawWidgetProxy::goToDestination`, `PDFCatalog` | P2 |
| **Fit width with pages of different widths** in the continuous layout may keep the zoom of the previous page. | `pdfdrawspacecontroller.cpp` | P3 |
| **Shortcuts of tools.** No tool can get a keyboard shortcut, nor can *Settings* and *Manage Certificates*. The old applications allowed it for every action. | `pdfappcommand.cpp`, `pdfappsettingssection_shortcuts.cpp` | P2 |
| **Scale of a renamed document.** *Measure* finds the remembered scale by the path and the identifier of the document together, so a renamed or moved file loses it. Look for the identifier alone, when the path is not known. | `PDFMeasureScaleRepository::findDocumentScale` | P2 |
| **Annotations:** opacity of more annotations at once, *Replace Attached File...* of a file attachment and the cloudy border of shapes. The first two have their functions in the library. | properties of annotations | P3 |
| ***Manage Pages*:** export of the selected part only, a command that makes one group of each file, *Crop* with the choice of the box and a preview, pixel size of a picture and the content of a group in *Properties*, dropping of a picture from a browser. Sorting by a column in *Details* moves the items one by one and may be slow with tens of thousands of pages (not measured). | `pdfappmanagecanvas.cpp`, `pdfdocumentassembly.cpp` | P3 |
| **Certificate of a signature.** The panel *Signatures* shows only the name, the kind of the key and the end of the validity. Open the complete details, which *Manage Certificates* already has. | `pdfappdocumentsignatures.cpp`, `PDFAppCertificateDetails` | P3 |
| **Unsupported requirements.** A document with `/Requirements` that the application does not support opens without a notice. | catalog of the document | P3 |
| **Magnifier** is at most 400 px wide, the old one was up to 2,000 px. | `pdfappdocumentview.cpp` | P3 |
| **Progress on the taskbar button** of Windows, as the old applications had. | `PDFAppMainWindow` | P3 |
| **Finished functions without a button.** The storage can already change the order of the pinned files, folders and tools (a newly pinned item is always the last), return the styles of the annotations and the values of a tool to the defaults, and forget the scale that *Measure* remembers for a document. Only the user interface is missing. The order of the pinned items and the defaults of a tool help the most. After the release 2.0. | `PDFRecentRepository::setPinnedOrder`, `setPinnedLocationOrder`, `PDFToolRepository::setPinnedOrder`, `PDFAnnotationStyleRepository::resetAll`, `PDFToolParameterRepository::clearValues`, `PDFMeasureScaleRepository::removeDocumentScale` | P2 |
| **Reduced motion on Linux.** The application follows the setting *Animation effects* of Windows, on Linux it always animates the indicators of progress. Read the setting of the desktop environment. After the release 2.0. | constructor of `PDFThemeManager` | P3 |
| **Thumbnails** use the common pool of threads, so opening, saving and the tools wait for them. Give them their own pool, when a measurement shows that it can be felt. | `pdfappdocumentpanels_thumbnails.cpp` | P3 |

### Assistant (MCP)

| Task | Where | Priority |
| --- | --- | --- |
| **Question about a change** says only "Run" and the name of the tool. Show the facts of the result (key and value, limited and cleaned as the other rows), as the question about a save does. | `PDFAppMcpConfirmDialog::addChangeBody` | P2 |
| **State of a waiting task.** The documentation promises the text "Waiting for the user to confirm in PDF4QT", the server never sends it. Set it when the question opens. | `pdfmcpdispatcher_calls.cpp`; `permissions.md`, `getting-started.md` | P2 |
| **Examples in the documentation** have `documentId` in capital letters, which the server refuses. Correct them and check the form in the test of the examples. | `annotations.md`, `tools/annotations.md` in `resources/mcp/docs`; `isValidDocumentId` | P2 |
| **Text box** added by an assistant is always black and without a fill. Support both colors, as the tool of the user does. | `pdfappannotationoperations_create.cpp`, `annotations.md` | P3 |
| **Full queue of questions** is found only after the whole run of a tool. Check it before the run, when the result needs a confirmation. | `requestConfirmation` in `pdfappmcpcatalogtools.cpp` | P3 |
| **Refused saving** does not say that the result could be kept in the tab. | `getDeniedText` in `pdfappmcpcatalogtools.cpp`, `errors.md` | P3 |
| **Memory of `save_files`.** All files stay in the memory until the confirmation (gigabytes for 1,600 pages at 300 dpi). Use a temporary folder and move the files by the same rules. | `PDFAppToolMemoryFileSink` in `pdfappmcpcatalogtools.cpp` | P3 |
| **Repeated run of a tool** when the document changes twice during the call: a test that the chosen pages follow both changes is missing. The code looks right. | `mapParameters` in `pdfappmcpcatalogtools.cpp` | P3 |
| **Protocol.** The revision 2026-07-28 marks the logging as obsolete; the server still offers it. Decide with the next revision. | `Pdf4QtLibMcp` | P3 |

### Command line

| Task | Where | Priority |
| --- | --- | --- |
| **Owner password in `fetch-text` and `fetch-images`.** A document with an empty open password is opened by it, and the owner password given by the user is not used, so the command is refused. Use `PDFToolAbstractApplication::isContentCopyAllowed`, as the other commands do. | `pdftoolfetchtext.cpp`, `pdftoolfetchimages.cpp` | P2 |

### Tests

| Task | Where | Priority |
| --- | --- | --- |
| **Unstable test** `replaceKeepsTheOldFileOnError` of the audio book failed once. It does not print the reason: use `QVERIFY2` for the copying of the file. | `tst_documenttoolaudiobooktest.cpp` | P2 |
| **Three lifetime programs** watch also an object whose constructor still runs, and can report a crash that cannot happen in the application. Two others have the solution (`isConstructionEvent`). | `tst_appannotationlifetimetest.cpp`, `tst_appsettingslifetimetest.cpp`, `tst_apptoolslifetimetest.cpp` | P2 |
| **Missing checks of *Compress*:** the hash of the source data after a run, and encrypted inputs with RC4 and AES-128 (only AES-256 is tested). | `tst_documenttoolcompresstest.cpp` (`presetsRun`, `encryptedInput`) | P3 |
| **Missing checks of the tool shell:** the computation of the remaining time, and a target file that is a link to nowhere. | `tst_apptoolshelltest.cpp` | P3 |
| **To be confirmed by mutations:** the question and *Stop* in the bar of a tool, the lock of a document during a question about a copy, the leaving of a tool with an open result dialog, the use of a finished computation without a new run, the closing of the panels when a tool opens, small rules of paths. | tests of the tool shell and of the assistant | P3 |
| ***Measure*** has no row in the test over the collection of documents. | `tst_documenttoolcorpustest.cpp` | P3 |
| **Waiting in tests:** the time limits of `QTRY_VERIFY` without `PDF4QT_TEST_TIMEOUT_FACTOR`, and the waiting for a settled page that ends after one unchanged round. | `appmcpcatalogtests.h`, `settleLayout` in `tst_appaitest.cpp` | P3 |
| **One check of the leak color.** Violet marks a color of the system palette that got into the application. Dozens of test programs have their own function for it, some with an exact comparison that misses antialiased text. One helper with one tolerance; it may reveal real leaks (suspicious: the corners of a grabbed card in *Object Inspector*, to be confirmed). | `UnitTests` | P3 |
| **Table of the tests** lacks `UnitTestsDrawSpace`, `UnitTestsImageScaling`, `UnitTestsPathBoolean` and `UnitTestsSignatureAppearance`. | [arch/tests.md](../arch/tests.md) | P3 |

## Suggested order

Before the release:

1. The **object streams**, which change how every file is written and repaired.
2. **Removal of the old applications** with the cleaning of the libraries (done), then the **security fixes**, so that nothing is fixed in a code that goes away.
3. **[Speed of the transparency renderer](transparency-renderer-speed.md)**, together with item 59 of the security fixes: both change the bitmaps of the groups. After it the security items that wait for it, because they are in the same files (listed at the beginning of [SECURITY_TODO.md](SECURITY_TODO.md)).
4. **Final checks** and the start of the manual testing.
5. **Texts**, then the **Translation pipeline**: every release without it leaves more texts untranslated.
6. The trial of the **installers** on real systems, a beta, the release.

After it:

1. **Trusted certificates**, then **LTV**, which builds on them.
2. **The reference set for rendering** early, even if the work on the renderer itself comes later: it takes time to collect and protects all other changes.
3. **The most wanted tools:** watermark, header and footer and flattening need the least new code; forms, PDF/A and the office formats are projects of their own.
4. **Barcodes**, a self-contained topic that can be done at any time.
5. **PaddleOCR** after the trial has shown whether it is worth it.
6. **macOS**: the trial build can be done any time after the release, the rest after its result.
