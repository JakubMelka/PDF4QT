// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#ifndef PDFAPPSCANWORKSPACE_H
#define PDFAPPSCANWORKSPACE_H

#include "pdfappglobal.h"
#include "pdfapptoolundotarget.h"
#include "pdfdocumenttool_scan.h"
#include "pdfscannerservice.h"

#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QVariantMap>

#include <set>
#include <vector>

namespace pdf
{

class PDFAppContext;
class PDFAppScanWorkspace;

/// The size of the paper (QS.3)
enum class PDFAppScanPaper
{
    Automatic,      ///< The scanner finds it out (only when it can)
    A4,
    A5,
    Letter,
    Legal,
    WholeArea,      ///< Everything the source has ("Whole glass")
    Custom          ///< The frame of the preview ("Custom area")
};

/// What the user has chosen: a value. The texts of the last values (the parameters of PDFDocumentToolScan) and the
/// names of the enumerations are here only.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanSettings
{
public:
    QString deviceId;
    PDFScanSource source = PDFScanSource::Flatbed;
    PDFScanMode mode = PDFScanMode::Color;
    int resolution = PDFDocumentToolScan::DEFAULT_RESOLUTION;
    PDFAppScanPaper paper = PDFAppScanPaper::A4;
    QRectF customArea;              ///< Millimeters from the top left corner of the glass (Custom only)
    int sheetCount = 0;             ///< Sheets of the feeder, 0 = All
    PDFScannedPageCoder::Quality quality = PDFScannedPageCoder::Quality::Standard;

    bool operator==(const PDFAppScanSettings&) const = default;

    /// The settings of the parameters of the tool (the last values); an unknown value has its default, an empty paper
    /// is the paper of the region of the computer
    static PDFAppScanSettings createFromParameters(const QVariantMap& parameters);

    /// The parameters of the tool without the destination. The custom area and the sheets belong to one scan and are not
    /// remembered: the paper is the whole area then.
    QVariantMap toParameters() const;

    static QString getSourceId(PDFScanSource source);
    static QString getModeId(PDFScanMode mode);
    static QString getPaperId(PDFAppScanPaper paper);

    /// A4 or Letter by the region of the computer
    static PDFAppScanPaper getRegionalPaper();

    /// Size of the paper in portrait in millimeters, empty for Automatic, WholeArea and Custom
    static QSizeF getPaperSize(PDFAppScanPaper paper);

    /// The papers the source can scan, in the order of the menu (Custom only for a glass with a preview)
    static std::vector<PDFAppScanPaper> getOfferedPapers(const PDFScanSourceCapabilities& capabilities);

    /// The modes of the source; Black and white always (the coder makes it of a gray scan)
    static std::vector<PDFScanMode> getOfferedModes(const PDFScanSourceCapabilities& capabilities);

    /// The area of the scan in millimeters within the source (empty = Automatic)
    QRectF getArea(const PDFScanSourceCapabilities& capabilities) const;

    /// The settings the scanner can do: what it does not offer is replaced by its nearest or its first value
    PDFAppScanSettings getAdjusted(const PDFScannerCapabilities& capabilities) const;

private:
    /// A paper may be larger than the source by this (Letter 215.9 mm on a glass of 215 mm)
    static constexpr double SIZE_TOLERANCE = 2.0;
};

/// A page in the tool
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanPageItem
{
public:
    quint64 id = 0;                             ///< Identity in the open tool (a turned or moved page keeps it, a replaced one too)
    PDFScannedPage page;
    PageRotation turn = PageRotation::None;     ///< Turn of the user clockwise

    bool operator==(const PDFAppScanPageItem& other) const { return id == other.id && turn == other.turn && page.isSame(other.page); }
};

/// Undo and Redo of the tool (PDFDocumentToolGUI::getOwnUndoTarget): the steps of the pages of the workspace
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanUndoTarget : public PDFAppToolUndoTarget
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolUndoTarget;

public:
    explicit PDFAppScanUndoTarget(PDFAppScanWorkspace* workspace);

    virtual bool canUndo() const override;
    virtual bool canRedo() const override;
    virtual void undo() override;
    virtual void redo() override;
    virtual QString getUndoText() const override;
    virtual QString getRedoText() const override;

private:
    PDFAppScanWorkspace* m_workspace;       ///< The parent
};

/// ONE OPEN TOOL Scan to PDF WITHOUT ITS WIDGETS: what its parts share (the list of the pages, the canvas, the toolbar,
/// the right panel). A child of the GUI of the tool (PDFAppScanToolGUI); the parts hold it by QPointer and connect its
/// signals by PDFDeferredDeletion::connect (it is outside of their subtrees). A part never talks to another part and
/// never to PDFScannerService.
///
/// It has:
///  - THE SCANNERS as the service of the application knows them and the chosen one with what it offers. start begins
///    the first search of the application; another open tool, which has searched already, is enough.
///  - THE SETTINGS (setSettings): always what the chosen scanner can do. The stored last values stay wanted until the
///    scanner has said what it offers.
///  - THE PAGES in their order, the current page (the canvas) and the selected pages (the commands).
///  - THE HISTORY: a step holds the list of the pages before it - a copy of the values, the files of the pages are
///    shared and stay as long as a step has them. commitPages makes a step; the pages of one scan are one step
///    together; a replaced page too. Undo and Redo do nothing while the scanner works (isEditable).
///  - THE SCAN: startScan, startReplacement, startPreview, stopScan. Its pages come one by one by pagesChanged, its end
///    by scanFinished. The error of the last scan stays until the next one or clearError. One scan of the application
///    at a time: isScannerUsedElsewhere.
///
/// THE DOCUMENT of the tab is not here: the scan does not depend on it (closed, reloaded, locked - only the destination
/// changes, PDFAppScanToolGUI).
///
/// THE END: shutDown is the retire hook of the GUI. The scan is stopped and given back to the service, nobody waits for
/// the driver, nothing of the workspace is emitted any more, every later call is refused. The pages stay readable until
/// the deletion (their files go with the last copy: a run of the shell holds its own).
///
/// GUI thread. Signals are emitted last; a slot may delete the workspace.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanWorkspace : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Most steps of Undo
    static constexpr int MAXIMUM_UNDO_STEPS = 100;

    explicit PDFAppScanWorkspace(PDFAppContext* context, QObject* parent);
    virtual ~PDFAppScanWorkspace() override;

    PDFAppContext* getContext() const;

    /// Takes the stored settings and begins the search, when the application has not searched yet, or when its last
    /// search has found nothing or has ended by an error (the scanner was turned on meanwhile, the library installed)
    void start(const PDFAppScanSettings& settings);
    bool isShutDown() const { return m_isShutDown; }
    void shutDown();

    // ------------------------------------------------------------------ the scanners

    /// What the tool can do now; the first one which holds
    enum class Phase
    {
        Unavailable,        ///< No scanning on this computer (getUnavailability: the build, the SANE library)
        Previewing,         ///< This tool scans a preview
        Scanning,           ///< This tool scans (also while it waits for a busy scanner)
        Stopping,           ///< Stopped, the scanner finishes its sheet
        Searching,          ///< The scanners are looked for, none is known
        NoScanner,          ///< The search has found none (getSearchError: also why)
        Connecting,         ///< The chosen scanner is asked what it offers
        ScannerFailed,      ///< The chosen scanner cannot be used (getScannerError)
        Ready
    };

    Phase getPhase() const;

    /// The tool scans (Previewing, Scanning, Stopping): the settings and the pages cannot be changed
    bool isScanning() const { return m_scanId != 0; }

    /// Another tab scans now: Scan is refused until busyness ends (stateChanged)
    bool isScannerUsedElsewhere() const;

    PDFScannerError getUnavailability() const;
    std::vector<PDFScannerDevice> getDevices() const;
    PDFScannerError getSearchError() const;

    /// The search runs (also with known scanners: Reload devices)
    bool isSearching() const;

    /// Reload devices, Try Again without the library. Nothing while canRefreshDevices is false.
    void refreshDevices();

    /// The scanners can be looked for now: no search runs, this tool does not scan, nor another one, beside which the
    /// system cannot search
    bool canRefreshDevices() const;

    /// The chosen scanner (an empty one = none)
    PDFScannerDevice getDevice() const;

    /// What the chosen scanner offers, nullptr = not known (Connecting, ScannerFailed); valid until the next event
    const PDFScannerCapabilities* getCapabilities() const;

    /// What the chosen source offers, nullptr = not known
    const PDFScanSourceCapabilities* getSourceCapabilities() const;

    /// Why the chosen scanner cannot be used (Phase::ScannerFailed)
    PDFScannerError getScannerError() const;

    // ------------------------------------------------------------------ the settings

    const PDFAppScanSettings& getSettings() const { return m_settings; }

    /// Changes the settings; what the scanner does not offer is adjusted. Another scanner is asked what it offers.
    /// Nothing while the tool scans.
    void setSettings(const PDFAppScanSettings& settings);

    /// The frame of the preview: the paper becomes Custom
    void setCustomArea(const QRectF& area);

    /// The area, which will be scanned, in millimeters on the glass; empty = not known or automatic
    QRectF getScanArea() const;

    /// A page of the settings is larger than a page can be (PDFScannedPageCoder::isStorable): Scan is refused before the
    /// scanner works on it for minutes. False, while the area is not known (an automatic size).
    bool isPageTooLarge() const;

    /// The largest offered resolution, at which the page of the settings can be stored, 0 = none
    int getLargestPossibleResolution() const;

    // ------------------------------------------------------------------ the scan

    /// Scan and Scan More: the pages come after the last one. \returns the scan has begun
    bool startScan();

    /// The page is replaced by the first page of a new scan (one sheet)
    bool startReplacement(quint64 pageId);

    /// The preview of the glass (only a glass has one): the lowest resolution, the whole area
    bool startPreview();

    /// Try Again: the last scan once more with what it did - new pages, the same replaced page (new pages, when it is
    /// not in the list any more), the preview. Of a number of sheets only the rest is scanned (at least one; a sheet
    /// with one of its two sides counts as not scanned).
    bool repeatScan();

    /// The scan ends: the page in work is dropped, the finished pages are in the list when the function returns (the
    /// slots of pagesChanged have run, one of them may have closed the tool)
    void stopScan();

    /// The number of the page, which comes next from the running scan, in the list: the one after the last page, or the
    /// place of the replaced page; 0 = none (a preview, no scan)
    int getScannedPageNumber() const;

    /// The page, which the running scan replaces, 0 = none
    quint64 getReplacedPageId() const { return isScanning() && m_scanKind == ScanKind::Replace ? m_replacedPageId : 0; }

    /// Scan may start now (a scanner is ready and free, the shell edits, the page is not too large)
    bool canScan() const;

    /// The preview may start now (also for a page too large to be scanned: its frame makes it smaller)
    bool canPreview() const;

    /// The progress of the running scan
    PDFScanSnapshot getScanSnapshot() const;

    /// Why the last scan ended early; None = it did not. Stays until the next scan.
    const PDFScannerError& getScanError() const { return m_scanError; }
    void clearScanError();

    /// The last preview (an invalid page = none) and whether the canvas shows it (instead of the current page). It is
    /// not shown while a source without a preview is chosen (a feeder): with the glass it comes back.
    const PDFScannedPage& getPreview() const { return m_preview; }
    bool isPreviewShown() const;
    void setPreviewShown(bool isShown);

    // ------------------------------------------------------------------ the pages

    const std::vector<PDFAppScanPageItem>& getPages() const { return m_pages; }
    int getPageIndex(quint64 pageId) const;     ///< -1 = no such page
    const PDFAppScanPageItem* findPage(quint64 pageId) const;

    /// The size of the PDF: the sum of the coded pages
    qint64 getEstimatedSize() const;

    /// The pages of the run (PDFDocumentToolScan)
    std::vector<PDFDocumentToolScan::Page> createToolPages() const;

    quint64 getCurrentPageId() const { return m_currentPageId; }                    ///< 0 = no page
    const std::set<quint64>& getSelectedPageIds() const { return m_selectedPageIds; }

    /// The current page and the selected ones (unknown pages are left out; the current page is always selected)
    void setSelection(quint64 currentPageId, std::set<quint64> selectedPageIds);

    /// The pages can be changed: the tool does not scan and the shell edits (setEditing)
    bool isEditable() const { return m_isEditing && !isScanning() && !m_isShutDown; }

    /// The shell edits (false while it runs and while its result is decided); told by the GUI
    void setEditing(bool isEditing);

    /// Replaces the list of the pages as one step of Undo with its text ("Turn Page Right"): a command of the pages
    /// makes the new list of getPages. A list equal to the present one is no step. \returns the pages were changed
    bool commitPages(std::vector<PDFAppScanPageItem> pages, const QString& stepText);

    PDFAppScanUndoTarget* getUndoTarget() const { return m_undoTarget; }
    bool canUndo() const { return isEditable() && !m_undoSteps.empty(); }
    bool canRedo() const { return isEditable() && !m_redoSteps.empty(); }
    void undo();
    void redo();
    QString getUndoText() const;
    QString getRedoText() const;

Q_SIGNALS:
    /// The phase, the scanners, what they offer, the use of the scanner by another tab, the error of the last scan or
    /// isEditable have changed
    void stateChanged();

    void settingsChanged();

    /// The running scan has gone on (getScanSnapshot)
    void scanProgressChanged();

    /// The scan of this tool has ended (getScanError); comes after the last pagesChanged and stateChanged
    void scanFinished();

    /// The list of the pages has changed (a page has come, a command, Undo)
    void pagesChanged();
    void selectionChanged();

    /// The picture of the preview or whether it is shown
    void previewChanged();

private:
    /// What the running scan does with its pages, after its end the last one (repeatScan)
    enum class ScanKind
    {
        Append,
        Replace,
        Preview
    };

    struct Step
    {
        std::vector<PDFAppScanPageItem> pages;
        QString text;
    };

    void onDevicesChanged();
    void onCapabilitiesChanged(const QString& deviceId);
    void onScanChanged(quint64 scanId);
    void onScanFinished(quint64 scanId);

    PDFScannerService* getService() const { return m_service.data(); }

    /// Chooses the scanner (the wanted one, else the first one), asks what it offers, adjusts the settings. \returns the
    /// settings have changed
    /// \param isWantedNew The wanted settings are new (they are taken before the scanner has answered)
    bool updateDevice(bool isWantedNew);

    /// The preview is the glass of one scanner: it goes with it. \returns there was one of another scanner
    bool dropPreviewOfOtherDevice(const QString& oldDeviceId);

    /// A scanner is ready and free, the shell edits
    bool isScannerFree() const;

    /// \param sheetCount Sheets of the feeder, 0 = All
    bool startScanOfKind(ScanKind kind, quint64 replacedPageId, int sheetCount);

    /// Takes the finished pages of the running scan. \returns the pages, the preview, the selection have changed
    struct TakenPages
    {
        bool isPagesChanged = false;
        bool isPreviewChanged = false;
        bool isSelectionChanged = false;
    };
    TakenPages takePages();

    /// Takes the pages and says what has changed. \returns false, when a slot has closed the tool
    bool takeAndTellPages();

    void pushStep(std::vector<Step>& steps, const QString& text);
    void restoreStep(std::vector<Step>& from, std::vector<Step>& to);

    /// The selection has only pages of the list. \returns it has changed
    bool repairSelection();

    QPointer<PDFAppContext> m_context;
    QPointer<PDFScannerService> m_service;
    PDFAppScanUndoTarget* m_undoTarget = nullptr;       ///< A child
    PDFAppScanSettings m_settings;
    PDFAppScanSettings m_wantedSettings;                ///< The settings before they were adjusted to a scanner

    quint64 m_scanId = 0;                               ///< The running scan, 0 = none
    ScanKind m_scanKind = ScanKind::Append;
    quint64 m_replacedPageId = 0;
    int m_scanSheetCount = 0;                           ///< Sheets asked by the last scan, 0 = All
    int m_scanPageCount = 0;                            ///< Pages the last scan has brought
    bool m_isScanStopped = false;                       ///< stopScan was called: Stopping until the end of the scan is told
    bool m_isScanStepMade = false;                      ///< The step of the running scan is in the history
    PDFScannerError m_scanError;

    PDFScannedPage m_preview;
    bool m_isPreviewShown = false;                      ///< The wish of the user (isPreviewShown)

    std::vector<PDFAppScanPageItem> m_pages;
    quint64 m_lastPageId = 0;
    quint64 m_currentPageId = 0;
    std::set<quint64> m_selectedPageIds;
    std::vector<Step> m_undoSteps;                      ///< At most MAXIMUM_UNDO_STEPS
    std::vector<Step> m_redoSteps;

    bool m_isEditing = true;
    bool m_isShutDown = false;
};

}   // namespace pdf

#endif // PDFAPPSCANWORKSPACE_H
