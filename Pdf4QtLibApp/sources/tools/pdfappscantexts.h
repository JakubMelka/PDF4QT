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

#ifndef PDFAPPSCANTEXTS_H
#define PDFAPPSCANTEXTS_H

#include "pdfappglobal.h"
#include "pdfappscanworkspace.h"

#include <QCoreApplication>
#include <QString>

namespace pdf
{

/// Where the pages go, as the panel shows it: a value made by the GUI of the tool, which knows the document of the tab
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanDestination
{
public:
    bool hasDocument = false;           ///< The tool runs in the tab of a document: both choices (else only New document)
    QString documentName;               ///< "Project_Report.pdf"
    PDFInteger documentPageCount = 0;
    QString addRefusal;                 ///< Why the pages cannot be added (locked, no permission); empty = they can
    bool isAddedToDocument = false;     ///< The chosen destination

    bool operator==(const PDFAppScanDestination&) const = default;
};

/// The one line, which says what is with the scanner now (the card Scanner of the right panel)
struct PDFAppScanStateLine
{
    enum class Tone
    {
        Good,       ///< The scanner can be used
        Busy,       ///< Something is on its way (the search)
        Warning,    ///< The user may wait or do something, nothing has failed
        Error
    };

    Tone tone = Tone::Good;
    QString text;

    bool operator==(const PDFAppScanStateLine&) const = default;
};

/// The texts of Scan to PDF, which more of its parts say (the frames convert-scan*): pure functions of their
/// arguments. No code of a driver and no name of a technology of the system is in them, only the advice for Linux
/// names the SANE library.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanTexts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppScanTexts)

public:
    PDFAppScanTexts() = delete;

    // ------------------------------------------------------------------ the settings

    static QString getSourceTitle(PDFScanSource source);        ///< "Flatbed", "Feeder", "Feeder, both sides"
    static QString getSourceShortTitle(PDFScanSource source);   ///< "Both sides" (the button of the toolbar), else the title
    static QString getSourceDescription(PDFScanSource source);  ///< "A stack of sheets, one side"
    static QString getModeTitle(PDFScanMode mode);              ///< "Color"
    static QString getModeDescription(PDFScanMode mode);        ///< "Photos and colored documents"

    /// "A4", "Whole glass" of a glass ("Largest size" of a feeder), "Custom area"
    static QString getPaperTitle(PDFAppScanPaper paper, PDFScanSource source);

    /// "300 dpi"
    static QString getResolutionTitle(int resolution);

    /// "Standard for documents"; of a resolution with very large pages also how much one page of \p area (millimeters)
    /// has before it is compressed (QS.10)
    static QString getResolutionDescription(int resolution, const QSizeF& area, PDFScanMode mode);

    /// The pages of the resolution are very large: the panel and the menu say it
    static bool isResolutionHuge(int resolution) { return resolution >= HUGE_RESOLUTION; }

    /// "1200 dpi has 16 times more data than 300 dpi. …"
    static QString getHugeResolutionText(int resolution);

    static QString getQualityTitle(PDFScannedPageCoder::Quality quality);          ///< "High quality"
    static QString getQualityDescription(PDFScannedPageCoder::Quality quality);    ///< "Photos and fine detail, larger files"

    /// "210 × 297 mm"
    static QString getSizeText(const QSizeF& millimeters);

    /// "One sheet makes two pages: 10 sheets, 20 pages. …" (a feeder for both sides), else empty
    static QString getSheetsHint(PDFScanSource source, int sheetCount);

    // ------------------------------------------------------------------ the scanner

    /// The name of the chosen scanner, "Searching…", "No scanner"
    static QString getScannerName(const PDFAppScanWorkspace* workspace);

    /// What is with the scanner now, one line
    static PDFAppScanStateLine getStateLine(const PDFAppScanWorkspace* workspace);

    /// The error in one short sentence for a title ("The feeder is empty") and what the user can do
    static QString getErrorTitle(PDFScannerError::Kind kind);
    static QString getErrorText(PDFScannerError::Kind kind);

    // ------------------------------------------------------------------ the scan

    /// Why Scan is refused by the settings or by another tab ("Too large for 1200 dpi. …"); empty = nothing of that.
    /// What is with the scanner itself says getStateLine.
    static QString getScanRefusal(const PDFAppScanWorkspace* workspace);

    /// "Too large for 1200 dpi. Choose 600 dpi or a smaller paper."; without a resolution, which fits (\p possible 0), only
    /// a smaller paper helps
    static QString getTooLargeText(int resolution, int possible);

    /// "Scanning page 4" (the place in the list of the tool), "Scanning page 3 again" of a replacement
    static QString getScannedPageText(int pageNumber, bool isReplacement);

    /// The card of the progress: "Scanning page 2" and "50 % of this page · Stop ends the scan and keeps the scanned
    /// pages"; empty texts when the tool does not scan
    static QString getProgressTitle(const PDFAppScanWorkspace* workspace);
    static QString getProgressText(const PDFAppScanWorkspace* workspace);
    static QString getProgressText(PDFAppScanWorkspace::Phase phase, const PDFScanSnapshot& scan);

    /// The callout of a scanner, which sends no message ("No answer for a while. …"); empty = it answers
    static QString getNoAnswerText(const PDFAppScanWorkspace* workspace);
    static QString getNoAnswerText(PDFAppScanWorkspace::Phase phase, const PDFScanSnapshot& scan);
    static QString getNoAnswerTitle();

    // ------------------------------------------------------------------ the pages

    /// "210 × 297 mm" of the pages as they are turned, "Different sizes", "–" without a page
    static QString getPageSizeText(const std::vector<PDFAppScanPageItem>& pages);

    /// "90° left", "90° right", "180°"; empty = the page is not turned
    static QString getTurnText(PageRotation turn);

    /// "300 dpi, color"
    static QString getScannedAtText(const PDFScannedPage& page);

    /// Blank pages of the list
    static int getBlankPageCount(const std::vector<PDFAppScanPageItem>& pages);

    /// "3 pages"
    static QString getPageCountText(int count);

    /// "3 sheets"
    static QString getSheetCountText(int count);

    /// "Scan a page first", "The scanner is working" (PDFDocumentToolGUI::getConfirmRefusalReason); empty = nothing refuses
    static QString getConfirmRefusal(const PDFAppScanWorkspace* workspace);

    /// The message of the status bar ("Scan to PDF · 3 pages scanned · about 2.4 MB")
    static QString getStatusText(const PDFAppScanWorkspace* workspace);
    static QString getStatusText(const PDFAppScanWorkspace* workspace, const PDFAppScanDestination& destination);

private:
    /// From this resolution a page has more than a hundred megabytes before it is compressed
    static constexpr int HUGE_RESOLUTION = 1200;

    /// How many times more data than STANDARD_RESOLUTION
    static qint64 getDataFactor(int resolution);

    /// The number of a resolution: no separator of the thousands, as a user knows it from every scanner
    static QString formatResolution(int resolution);

    /// The line of the state for an error
    static PDFAppScanStateLine getErrorLine(PDFScannerError::Kind kind);
};

}   // namespace pdf

#endif // PDFAPPSCANTEXTS_H
