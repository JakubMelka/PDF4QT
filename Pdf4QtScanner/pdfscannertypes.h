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

#ifndef PDFSCANNERTYPES_H
#define PDFSCANNERTYPES_H

#include "pdf4qtscanner_export.h"
#include "pdfscannedpage.h"

#include <QMetaType>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include <vector>

namespace pdf
{

/// Where a scanner takes the paper from
enum class PDFScanSource
{
    Automatic,          ///< The scanner decides (the feeder with paper, else the glass)
    Flatbed,            ///< The glass
    Feeder,             ///< The feeder, one side of a sheet
    FeederBothSides     ///< The feeder, both sides (a sheet = two pages, the front first)
};

/// What a scanner is asked for
enum class PDFScanMode
{
    Color,
    Grayscale,
    BlackAndWhite
};

/// Why a search or a scan has ended without what was asked. Only the kind goes to the user interface, which has the
/// texts; the detail (a code of the system) is for a log and is never shown.
class PDF4QTSCANNERSHARED_EXPORT PDFScannerError
{
public:
    enum class Kind
    {
        None,
        NotAvailable,       ///< This build cannot scan (no backend for the system)
        LibraryMissing,     ///< Linux: the SANE library is not installed
        ServiceDisabled,    ///< Windows: the service of the scanners does not run or is disabled
        DeviceNotFound,     ///< The scanner is unplugged, off, or was in an old list only
        Busy,               ///< Another program (or the end of the last scan) holds the scanner
        AccessDenied,       ///< The scanner asks for a password or the user may not use it
        FeederEmpty,        ///< No paper in the feeder (after a page it is the normal end of the scan)
        PaperJam,
        MultipleFeed,       ///< Two sheets at once
        CoverOpen,
        NotResponding,      ///< The driver does not answer
        NeedsOwnProgram,    ///< The scanner works only with the program of its manufacturer
        InvalidPage,        ///< The scanner has sent data, which are no page
        StorageFailed,      ///< The page cannot be stored (a full disk)
        Failed,             ///< Any other error of the driver
        WarmingUp,          ///< The lamp has not been ready for PDFScannerServiceLimits::warmUpTime; nobody else holds the scanner
        PageTooLarge        ///< The scanned page is larger than a page can be (PDFScannedPageCoder::isStorable): a lower resolution or a smaller area helps
    };

    PDFScannerError() = default;
    explicit PDFScannerError(Kind kind, QString detail = QString()) : kind(kind), detail(std::move(detail)) { }

    Kind kind = Kind::None;
    QString detail;

    bool isError() const { return kind != Kind::None; }
    bool operator==(const PDFScannerError&) const = default;
};

/// A scanner of the list. The texts come from its driver: they are cut to MAXIMUM_TEXT_LENGTH and shown as plain text.
class PDF4QTSCANNERSHARED_EXPORT PDFScannerDevice
{
public:
    static constexpr int MAXIMUM_TEXT_LENGTH = 256;

    QString id;             ///< Identifier of the backend, stable between the starts of the application
    QString name;           ///< "Office scanner A4"
    QString manufacturer;
    QString model;

    bool operator==(const PDFScannerDevice&) const = default;

    /// A text of a driver on one line, without control characters, at most MAXIMUM_TEXT_LENGTH characters
    static QString cleanText(const QString& text);
};

/// What one source of a scanner offers
class PDF4QTSCANNERSHARED_EXPORT PDFScanSourceCapabilities
{
public:
    PDFScanSource source = PDFScanSource::Flatbed;
    std::vector<PDFScanMode> modes;
    std::vector<int> resolutions;       ///< dpi, ascending, never empty in valid capabilities; a range of a driver is given by its usual values
    QSizeF maximumSize;                 ///< Largest area in millimeters (the glass is no paper: 216 x 297 mm)
    QSizeF minimumSize;                 ///< Smallest area in millimeters
    bool hasPreview = false;            ///< A quick picture of the whole glass; never of a feeder (it would take a sheet in)
    bool hasAutomaticSize = false;      ///< The scanner finds out the size of the paper itself

    bool operator==(const PDFScanSourceCapabilities&) const = default;
};

/// What a scanner offers: its sources in the order of the menu
class PDF4QTSCANNERSHARED_EXPORT PDFScannerCapabilities
{
public:
    std::vector<PDFScanSourceCapabilities> sources;

    /// The source, nullptr = the scanner does not have it
    const PDFScanSourceCapabilities* findSource(PDFScanSource source) const;

    /// There is a source and every source can scan something
    bool isValid() const;

    bool operator==(const PDFScannerCapabilities&) const = default;
};

/// How to scan
class PDF4QTSCANNERSHARED_EXPORT PDFScanSettings
{
public:
    PDFScanSource source = PDFScanSource::Flatbed;
    PDFScanMode mode = PDFScanMode::Color;
    int resolution = 300;               ///< dpi in both directions
    QRectF area;                        ///< Area in millimeters from the top left corner; empty = everything the source has
    bool isAutomaticSize = false;       ///< The scanner finds out the size (PDFScanSourceCapabilities::hasAutomaticSize)
    int sheetCount = 0;                 ///< Sheets of a feeder, 0 = until it is empty (a sheet from both sides = 2 pages); not used for the glass

    bool operator==(const PDFScanSettings&) const = default;
};

/// One scan asked of PDFScannerService: a value, which the service keeps for the time of the scan
class PDF4QTSCANNERSHARED_EXPORT PDFScanRequest
{
public:
    QString deviceId;
    PDFScanSettings settings;
    bool isPreview = false;             ///< The preview of the glass: one page, the lowest useful resolution (chosen by the caller), the whole source
    PDFScannedPageCoder::Quality quality = PDFScannedPageCoder::Quality::Standard;
    QString temporaryFolder;            ///< Folder of the files of the pages (PDFAppContext::getToolTemporaryFolder)
};

/// The state of a scan at one moment (a value read by the user interface)
class PDF4QTSCANNERSHARED_EXPORT PDFScanSnapshot
{
public:
    enum class State
    {
        None,       ///< No such scan (never started, released)
        Waiting,    ///< The scanner still ends the scan before this one, it is busy (tried again for some seconds) or its lamp warms up
        Scanning,
        Stopping,   ///< Stopped by the user; the scanner may finish its sheet
        Finished    ///< error says how
    };

    State state = State::None;
    int pageCount = 0;              ///< Finished pages
    int percentage = 0;             ///< The page in work, 0 to 100 (0 = not known yet)
    bool isResponding = true;       ///< false: no message of the driver for PDFScannerServiceLimits::notRespondingTime; the scan still goes on
    bool isStopped = false;         ///< Finished after a stop
    PDFScannerError error;          ///< Finished: why the scan has ended early (None = as asked, or stopped)

    bool isRunning() const { return state == State::Waiting || state == State::Scanning || state == State::Stopping; }
    bool operator==(const PDFScanSnapshot&) const = default;
};

}   // namespace pdf

#endif // PDFSCANNERTYPES_H
