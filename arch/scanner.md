# Scanning (Scan to PDF)

The tool `convert.scan`: paper pages from a scanner to a new document or to the end of the open one. The plan is GUI_overhaul/newapp_tools_scan.md (not in git).

## Parts

| Part | What |
| --- | --- |
| [Pdf4QtScanner](../Pdf4QtScanner/) | The scanners without a user interface: `PDFScannerService` over a `PDFScannerBackend`. Only this library includes the headers of WIA (Windows, linked `wiaguid`) or SANE (Linux, loaded at run time, never linked), and only in `pdfwiascanner.cpp` / `pdfsanelibrary.h` (the table of the functions of SANE, included only by `pdfsanescanner.cpp` and its test). |
| Pdf4QtLibCore | `PDFScannedRawPage` (the bytes of a scanner, not trusted) -> `PDFScannedPageCoder` -> `PDFScannedPage` (a coded page in a temporary file); the work row by row (reader of BMP and rows, threshold, scaler, blank page, writers and decoders) is in the internal header `pdfscannedpagecodec.h`. `PDFDocumentToolScan` writes the coded pages into a PDF. No scanner here. |
| Pdf4QtLibApp | `PDFAppScanWorkspace` (one open tool without widgets: scanner, settings, pages, history, scan), `PDFAppScanToolGUI` and its parts, each only over the workspace: `PDFAppScanToolbar` (menus `PDFAppScanMenu`), `PDFAppScanPageList` (left), `PDFAppScanCanvas` (middle: `PDFAppScanStage` the page and the preview with the frame `PDFAppScanAreaFrame`, `PDFAppScanStateView` a state, `PDFAppScanMessageView` a message; what is shown is decided by the value `PDFAppScanCanvasFacts` alone), `PDFAppScanPanel` (right), `PDFAppScanEdits` (every command of the pages with its refusal and its key), `PDFAppScanTexts` (the shared wording), `PDFAppScanSave` (*Save as PDF…* of the question before leaving). `PDFAppContext::getScannerService` makes the one service of the application at the first opening of the tool. |

Option `PDF4QT_ENABLE_SCANNER` (ON) and the system decide the backend; without one the library is built with a service which says "not available", so the tool needs no `#ifdef`. `PDFScannerBackendFactory::isBuilt` is the dependency `Scanner` of the catalog: this build can scan, not "a scanner is connected" - the search may take a minute (a scanner of the network wakes up) and begins when the tool is opened.

## Threads

- `PDFScannerService` lives in the GUI thread. It has at most three threads: search, scan, cancel (a driver may block in each of them, and the stop comes while the scan blocks). A backend which is not reentrant (SANE) searches in the scan thread.
- A thread never calls the service. They share `std::shared_ptr` objects under a lock; the service reads them by a timer which runs only while a thread works, and emits in the GUI thread, last.
- COM: every thread of the service enters the multithreaded apartment itself (`initializeThread`) and releases its objects there; no COM object goes to the GUI thread (single-threaded apartment of Qt).
- A page is coded inside of `PDFScannedPageReceiver::addPage`, in the thread of the scan: the driver waits, so never more than one page is not coded. In the memory stay the thumbnails and the shown picture only.
- One scan of the application at a time. `releaseScan` (the tool is closed) never waits for the driver: the scan is stopped and forgotten, its late pages are dropped. The next scan waits for the driver (`State::Waiting`), because a scanner moves for some seconds after a stop. A stopped scan is Finished after 3 s (`stopTime`) even when the driver has not returned: the WIA driver of a network scanner (`WSDScDrv`) hears `Cancel` only after an answer of the scanner or its own limit of 30 s (seen on 2026-12-25; the trace is `C:\Windows\debug\WIA\wiatrace.log`).
- The count "client(s) are currently connected to this driver" in that trace grows by one with each transfer and never goes down, also after the process has ended: the service of WIA keeps the connection, not the application (the same after a scan by the window of Windows itself, `wiaacmgr`; a connection without a transfer is released at once). Our references are checked by `UnitTestsWiaScanner` `objectsAreReleased` and by the count of the fake objects after each test.
- The limits of the wait (`PDFScannerServiceLimits`): the time for a busy scanner (8 s) begins when the scan thread takes the scan, not while that thread still searches or the old scan has not returned; the whole wait has its own limit (60 s). A lamp, which warms up, is nobody else's scanner: it is waited for up to 2 minutes (`PDFScannedPageReceiver::waitForWarmUp`), on the open device, because a closed one turns the lamp off. A driver, which says it as a message and goes on by itself, has no limit. The stop ends each of these waits at once.
- An abandoned thread on Linux: `exit` runs the destructors of the libraries, while the thread may still be inside of a driver, so a crash after everything was saved is possible. On Windows the threads are ended first.
- The stop: WIA is stopped from the cancel thread. SANE is stopped by the scan thread itself between two reads; only when it stays inside of a call of the driver for 1 s (`PDFSaneScannerBackend::STOP_TIME`), the cancel thread calls `sane_cancel`, and the device is closed after that call.

## The page

- Color and gray are a JPEG (4:2:0 or 4:4:4) or Flate, black and white is JBIG2 without a loss; *Create PDF* writes these bytes, nothing is coded twice. Black and white of a scanner which sends gray is the automatic threshold.
- The size of the page is pixels by resolution, each axis alone, from what the scanner has sent, never from what was asked: a driver gives a pixel or a row less than it has accepted. Only a resolution in the header, which differs from the one read back from the driver by more than a tenth, is not believed (a constant of a screen).
- A page over the limits (160 million pixels, 65500 on a side) cannot be stored. `PDFScannedPageCoder::isStorable` says it before a scan; found only after it, the error is `PageTooLarge`.
- Whether a page is whole is decided at one place, `PDFScannedPageCoder::checkPage`; space, which a driver has only reserved in the stream, is no part of the page.
- The coded page never changes. A turn of the user is `/Rotate` of the page (ISO 32000-2, Table 31); a turned page keeps its picture and its MediaBox.
- The file of a page lies in a temporary folder, where another program may delete, cut or rewrite it: each section has its size and its CRC-32, a wrong one is an unreadable page, never a wrong picture in the PDF.
- A blank page is only marked; the rule is in the comment of `PDFScannedPageCoder`. In a doubt a page is not blank: at the edges only a dark stripe, a wedge or a corner without a hole and with a smooth border is a shadow, everything else may be letters.

## Ownership and the end

- A scanned page is a value: copies share the immutable data, the last copy deletes the file. The history of the tool, a run of the shell and the list hold their own copies.
- The service is a child of `PDFAppContext`; `close` shuts it down and waits at most 5 s for all threads together. A thread whose driver does not return is abandoned: it goes with the process, it holds the backend and its own task and nothing else. This is the only job of the application which is not waited for.
- The tool is asked about by its pages in every way of leaving; `PDFAppScanToolGUI::retire` shuts the workspace down.

## Why no window can open

The owner wants no window of Windows, of a driver or of a manufacturer, ever.

- The dialogs of WIA are functions (`SelectDeviceDlg`, `GetImageDlg`, `DeviceDlg`, ...): they are never called.
- The error windows during a transfer are shown only to an application whose callback offers `IWiaAppErrorHandler`: ours answers `E_NOINTERFACE`, the error comes back as a code and is a state of the page of the tool.
- A WIA driver runs in the service of Windows, not in our process. TWAIN is not used: a TWAIN source runs in the application and has its own window. A scanner which works only with the program of its manufacturer is the error `NeedsOwnProgram`.
- No program is started (no wizard, no PowerShell, no `scanimage`).
- Windows itself shows nothing for our threads (`SetThreadErrorMode` in `PDFWiaScannerBackend::initializeThread`).
- The gate `UnitTests/scanner_no_dialogs.py --strict` (CTest `ScannerNoDialogs`) forbids the names in the library and in the files of the tool, in texts and `#include` lines too; it has no table of exceptions.

## Tests

No test looks for a real scanner. `UnitTests/testscannerguard.cpp` is in every test which links the application or Pdf4QtScanner: `PDFScannerBackendFactory::create` ends the program there. `AppDocumentFixture` gives each context an empty fake scanner; a context made without the fixture calls `PDFAppContext::setScannerBackend` itself, when it opens the tool. The fake one ([testscannerbackend.h](../UnitTests/testscannerbackend.h)) has gates instead of waits and checks the rules of the threads (`getViolations`).
