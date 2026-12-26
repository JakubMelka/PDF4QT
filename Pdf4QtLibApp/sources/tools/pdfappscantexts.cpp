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

#include "pdfappscantexts.h"
#include "pdfapplocale.h"
#include "pdfappplaintext.h"

#include <QLocale>

namespace pdf
{

// ------------------------------------------------------------------ the settings

QString PDFAppScanTexts::getSourceTitle(PDFScanSource source)
{
    switch (source)
    {
        case PDFScanSource::Automatic:
            return tr("Automatic");
        case PDFScanSource::Flatbed:
            return tr("Flatbed");
        case PDFScanSource::Feeder:
            return tr("Feeder");
        case PDFScanSource::FeederBothSides:
            return tr("Feeder, both sides");
    }
    return QString();
}

QString PDFAppScanTexts::getSourceShortTitle(PDFScanSource source)
{
    return source == PDFScanSource::FeederBothSides ? tr("Both sides") : getSourceTitle(source);
}

QString PDFAppScanTexts::getSourceDescription(PDFScanSource source)
{
    switch (source)
    {
        case PDFScanSource::Automatic:
            return tr("The feeder when it has paper");
        case PDFScanSource::Flatbed:
            return tr("Glass plate, one page at a time");
        case PDFScanSource::Feeder:
            return tr("A stack of sheets, one side");
        case PDFScanSource::FeederBothSides:
            return tr("Two pages from each sheet");
    }
    return QString();
}

QString PDFAppScanTexts::getModeTitle(PDFScanMode mode)
{
    switch (mode)
    {
        case PDFScanMode::Color:
            return tr("Color");
        case PDFScanMode::Grayscale:
            return tr("Grayscale");
        case PDFScanMode::BlackAndWhite:
            return tr("Black and white");
    }
    return QString();
}

QString PDFAppScanTexts::getModeDescription(PDFScanMode mode)
{
    switch (mode)
    {
        case PDFScanMode::Color:
            return tr("Photos and colored documents");
        case PDFScanMode::Grayscale:
            return tr("Shades of gray, smaller pages");
        case PDFScanMode::BlackAndWhite:
            return tr("No shades, best for plain text");
    }
    return QString();
}

QString PDFAppScanTexts::getPaperTitle(PDFAppScanPaper paper, PDFScanSource source)
{
    switch (paper)
    {
        case PDFAppScanPaper::Automatic:
            return tr("Automatic");
        case PDFAppScanPaper::A4:
            return tr("A4");
        case PDFAppScanPaper::A5:
            return tr("A5");
        case PDFAppScanPaper::Letter:
            return tr("Letter");
        case PDFAppScanPaper::Legal:
            return tr("Legal");
        case PDFAppScanPaper::WholeArea:
            return source == PDFScanSource::Flatbed ? tr("Whole glass") : tr("Largest size");
        case PDFAppScanPaper::Custom:
            return tr("Custom area");
    }
    return QString();
}

QString PDFAppScanTexts::formatResolution(int resolution)
{
    QLocale locale = PDFAppLocale::getUiLocale();
    locale.setNumberOptions(locale.numberOptions() | QLocale::OmitGroupSeparator);
    return locale.toString(resolution);
}

QString PDFAppScanTexts::getResolutionTitle(int resolution)
{
    return tr("%1 dpi").arg(formatResolution(resolution));
}

qint64 PDFAppScanTexts::getDataFactor(int resolution)
{
    const double ratio = double(resolution) / double(PDFDocumentToolScan::DEFAULT_RESOLUTION);
    return qRound64(ratio * ratio);
}

QString PDFAppScanTexts::getResolutionDescription(int resolution, const QSizeF& area, PDFScanMode mode)
{
    if (isResolutionHuge(resolution))
    {
        const QString factor = PDFAppLocale::formatNumber(getDataFactor(resolution));
        const QString standardResolution = getResolutionTitle(PDFDocumentToolScan::DEFAULT_RESOLUTION);
        if (area.isEmpty())
        {
            return tr("Archival, %1 times more data than %2").arg(factor, standardResolution);
        }

        // What the scanner sends for the page: 3 bytes a pixel, 1 byte, 1 bit
        constexpr double MILLIMETERS_PER_INCH = 25.4;
        const double pixels = area.width() / MILLIMETERS_PER_INCH * resolution * area.height() / MILLIMETERS_PER_INCH * resolution;
        const double bytesPerPixel = mode == PDFScanMode::Color ? 3.0 : (mode == PDFScanMode::Grayscale ? 1.0 : 1.0 / 8.0);
        return tr("Archival, %1 of data a page, %2 times more than %3").arg(PDFDocumentToolFormat::formatSize(qRound64(pixels * bytesPerPixel)), factor, standardResolution);
    }
    if (resolution >= 400)
    {
        return tr("Fine print and drawings");
    }
    if (resolution >= 250)
    {
        return tr("Standard for documents");
    }
    return resolution >= 150 ? tr("Reading on screen") : tr("Draft");
}

QString PDFAppScanTexts::getHugeResolutionText(int resolution)
{
    return tr("%1 has %2 times more data than %3. Scanning takes longer and the PDF is much larger; %3 is enough for text.")
        .arg(getResolutionTitle(resolution), PDFAppLocale::formatNumber(getDataFactor(resolution)), getResolutionTitle(PDFDocumentToolScan::DEFAULT_RESOLUTION));
}

QString PDFAppScanTexts::getQualityTitle(PDFScannedPageCoder::Quality quality)
{
    switch (quality)
    {
        case PDFScannedPageCoder::Quality::Standard:
            return tr("Standard");
        case PDFScannedPageCoder::Quality::High:
            return tr("High quality");
        case PDFScannedPageCoder::Quality::Lossless:
            return tr("Lossless");
    }
    return QString();
}

QString PDFAppScanTexts::getQualityDescription(PDFScannedPageCoder::Quality quality)
{
    switch (quality)
    {
        case PDFScannedPageCoder::Quality::Standard:
            return tr("Good for documents, small files");
        case PDFScannedPageCoder::Quality::High:
            return tr("Photos and fine detail, larger files");
        case PDFScannedPageCoder::Quality::Lossless:
            return tr("Exact pixels, very large files");
    }
    return QString();
}

QString PDFAppScanTexts::getSizeText(const QSizeF& millimeters)
{
    return tr("%1 × %2 mm").arg(PDFAppLocale::formatNumber(qRound64(millimeters.width())), PDFAppLocale::formatNumber(qRound64(millimeters.height())));
}

QString PDFAppScanTexts::getSheetsHint(PDFScanSource source, int sheetCount)
{
    if (source != PDFScanSource::FeederBothSides)
    {
        return QString();
    }
    if (sheetCount <= 0)
    {
        return tr("One sheet makes two pages. All scans until the feeder is empty.");
    }
    return tr("One sheet makes two pages: %1, %2. All scans until the feeder is empty.").arg(getSheetCountText(sheetCount), getPageCountText(2 * sheetCount));
}

// ------------------------------------------------------------------ the scanner

QString PDFAppScanTexts::getScannerName(const PDFAppScanWorkspace* workspace)
{
    const QString name = workspace ? workspace->getDevice().name : QString();
    if (!name.isEmpty())
    {
        return name;
    }
    return workspace && workspace->getPhase() == PDFAppScanWorkspace::Phase::Searching ? tr("Searching…") : tr("No scanner");
}

PDFAppScanStateLine PDFAppScanTexts::getErrorLine(PDFScannerError::Kind kind)
{
    using Tone = PDFAppScanStateLine::Tone;
    switch (kind)
    {
        case PDFScannerError::Kind::Busy:
            return PDFAppScanStateLine{ Tone::Warning, tr("The scanner is busy") };
        case PDFScannerError::Kind::WarmingUp:
            return PDFAppScanStateLine{ Tone::Warning, getErrorTitle(kind) };
        case PDFScannerError::Kind::LibraryMissing:
            return PDFAppScanStateLine{ Tone::Error, tr("The SANE library was not found") };
        default:
            return PDFAppScanStateLine{ Tone::Error, getErrorTitle(kind) };
    }
}

PDFAppScanStateLine PDFAppScanTexts::getStateLine(const PDFAppScanWorkspace* workspace)
{
    using Phase = PDFAppScanWorkspace::Phase;
    using Tone = PDFAppScanStateLine::Tone;
    if (!workspace)
    {
        return getErrorLine(PDFScannerError::Kind::NotAvailable);
    }

    switch (workspace->getPhase())
    {
        case Phase::Unavailable:
            return getErrorLine(workspace->getUnavailability().kind);

        case Phase::Searching:
            return PDFAppScanStateLine{ Tone::Busy, tr("Looking for scanners…") };

        case Phase::NoScanner:
        {
            const PDFScannerError error = workspace->getSearchError();
            return error.isError() ? getErrorLine(error.kind) : PDFAppScanStateLine{ Tone::Error, tr("No scanner found") };
        }

        case Phase::Connecting:
            return PDFAppScanStateLine{ Tone::Busy, tr("Connecting to the scanner…") };

        case Phase::ScannerFailed:
            return getErrorLine(workspace->getScannerError().kind);

        case Phase::Stopping:
            return PDFAppScanStateLine{ Tone::Busy, tr("Stopping…") };

        case Phase::Previewing:
        case Phase::Scanning:
        {
            const PDFScanSnapshot scan = workspace->getScanSnapshot();
            if (!scan.isResponding)
            {
                return PDFAppScanStateLine{ Tone::Warning, getNoAnswerTitle() };
            }
            return scan.state == PDFScanSnapshot::State::Waiting ? PDFAppScanStateLine{ Tone::Busy, tr("Waiting for the scanner…") }
                                                                 : PDFAppScanStateLine{ Tone::Good, tr("Scanning") };
        }

        case Phase::Ready:
            break;
    }

    if (workspace->isScannerUsedElsewhere())
    {
        return PDFAppScanStateLine{ Tone::Warning, tr("The scanner is used in another tab") };
    }
    if (workspace->getScanError().isError())
    {
        return getErrorLine(workspace->getScanError().kind);
    }
    if (workspace->isPageTooLarge())
    {
        return PDFAppScanStateLine{ Tone::Warning, tr("The page is too large for %1").arg(getResolutionTitle(workspace->getSettings().resolution)) };
    }
    return workspace->isSearching() ? PDFAppScanStateLine{ Tone::Busy, tr("Looking for scanners…") } : PDFAppScanStateLine{ Tone::Good, tr("Scanner ready") };
}

QString PDFAppScanTexts::getErrorTitle(PDFScannerError::Kind kind)
{
    switch (kind)
    {
        case PDFScannerError::Kind::None:
            return QString();
        case PDFScannerError::Kind::NotAvailable:
            return tr("Scanning is not available");
        case PDFScannerError::Kind::LibraryMissing:
            return tr("Scanning needs the SANE library");
        case PDFScannerError::Kind::ServiceDisabled:
            return tr("The scanner service of Windows is not running");
        case PDFScannerError::Kind::DeviceNotFound:
            return tr("The scanner is not connected");
        case PDFScannerError::Kind::Busy:
            return tr("The scanner is used by another program");
        case PDFScannerError::Kind::AccessDenied:
            return tr("You are not allowed to use this scanner");
        case PDFScannerError::Kind::FeederEmpty:
            return tr("The feeder is empty");
        case PDFScannerError::Kind::PaperJam:
            return tr("The paper is jammed");
        case PDFScannerError::Kind::MultipleFeed:
            return tr("The scanner took more sheets at once");
        case PDFScannerError::Kind::CoverOpen:
            return tr("The cover of the scanner is open");
        case PDFScannerError::Kind::NotResponding:
            return tr("The scanner does not answer");
        case PDFScannerError::Kind::NeedsOwnProgram:
            return tr("This scanner cannot be used");
        case PDFScannerError::Kind::InvalidPage:
            return tr("The scanned page cannot be read");
        case PDFScannerError::Kind::StorageFailed:
            return tr("The scanned page cannot be stored");
        case PDFScannerError::Kind::WarmingUp:
            return tr("The scanner is warming up");
        case PDFScannerError::Kind::PageTooLarge:
            return tr("The scanned page is too large");
        case PDFScannerError::Kind::Failed:
            return tr("The scan failed");
    }
    return QString();
}

QString PDFAppScanTexts::getErrorText(PDFScannerError::Kind kind)
{
    switch (kind)
    {
        case PDFScannerError::Kind::None:
            return QString();
        case PDFScannerError::Kind::NotAvailable:
            return tr("This version of the application cannot use a scanner here. Scan the pages with another program and use Images to PDF.");
        case PDFScannerError::Kind::LibraryMissing:
            return tr("Install it with the package manager of your system, then try again.");
        case PDFScannerError::Kind::ServiceDisabled:
            return tr("Start the service Windows Image Acquisition in the Windows services, then reload the devices.");
        case PDFScannerError::Kind::DeviceNotFound:
            return tr("Turn the scanner on, check its cable or network and reload the devices.");
        case PDFScannerError::Kind::Busy:
            return tr("Close the other program or wait until it has finished, then try again.");
        case PDFScannerError::Kind::AccessDenied:
            return tr("Ask the person who manages the scanner, or choose another scanner.");
        case PDFScannerError::Kind::FeederEmpty:
            return tr("Put paper in the feeder and try again.");
        case PDFScannerError::Kind::PaperJam:
            return tr("Remove the jammed paper and try again. The scan goes on with the next page.");
        case PDFScannerError::Kind::MultipleFeed:
            return tr("Put the last sheets back in the feeder and try again.");
        case PDFScannerError::Kind::CoverOpen:
            return tr("Close the cover and try again. The scan goes on with the next page.");
        case PDFScannerError::Kind::NotResponding:
            return tr("Turn the scanner off and on, then try again.");
        case PDFScannerError::Kind::NeedsOwnProgram:
            return tr("This scanner cannot be used without the program of its manufacturer. Scan the pages with that program and use Images to PDF.");
        case PDFScannerError::Kind::InvalidPage:
            return tr("Try again, or choose another resolution or mode.");
        case PDFScannerError::Kind::StorageFailed:
            return tr("Make some free space on the disk and try again.");
        case PDFScannerError::Kind::WarmingUp:
            return tr("Wait until its lamp is ready, then try again.");
        case PDFScannerError::Kind::PageTooLarge:
            return tr("Choose a lower resolution or a smaller paper, then scan again.");
        case PDFScannerError::Kind::Failed:
            return tr("Turn the scanner off and on, then try again.");
    }
    return QString();
}

// ------------------------------------------------------------------ the scan

QString PDFAppScanTexts::getTooLargeText(int resolution, int possible)
{
    return possible > 0 ? tr("Too large for %1. Choose %2 or a smaller paper.").arg(getResolutionTitle(resolution), getResolutionTitle(possible))
                        : tr("Too large for %1. Choose a smaller paper.").arg(getResolutionTitle(resolution));
}

QString PDFAppScanTexts::getScanRefusal(const PDFAppScanWorkspace* workspace)
{
    if (!workspace || workspace->isScanning())
    {
        return QString();
    }
    if (workspace->isScannerUsedElsewhere())
    {
        return tr("The scanner is used in another tab");
    }
    return workspace->isPageTooLarge() ? getTooLargeText(workspace->getSettings().resolution, workspace->getLargestPossibleResolution()) : QString();
}

QString PDFAppScanTexts::getScannedPageText(int pageNumber, bool isReplacement)
{
    const QString number = PDFAppLocale::formatNumber(pageNumber);
    return isReplacement ? tr("Scanning page %1 again").arg(number) : tr("Scanning page %1").arg(number);
}

QString PDFAppScanTexts::getProgressTitle(const PDFAppScanWorkspace* workspace)
{
    using Phase = PDFAppScanWorkspace::Phase;
    if (!workspace || !workspace->isScanning())
    {
        return QString();
    }

    const PDFScanSnapshot scan = workspace->getScanSnapshot();
    switch (workspace->getPhase())
    {
        case Phase::Stopping:
            return tr("Stopping…");
        case Phase::Previewing:
            return scan.state == PDFScanSnapshot::State::Waiting ? tr("Waiting for the scanner…") : tr("Scanning the preview");
        default:
            return scan.state == PDFScanSnapshot::State::Waiting ? tr("Waiting for the scanner…") : getScannedPageText(workspace->getScannedPageNumber(), workspace->getReplacedPageId() != 0);
    }
}

QString PDFAppScanTexts::getProgressText(const PDFAppScanWorkspace* workspace)
{
    return workspace && workspace->isScanning() ? getProgressText(workspace->getPhase(), workspace->getScanSnapshot()) : QString();
}

QString PDFAppScanTexts::getProgressText(PDFAppScanWorkspace::Phase phase, const PDFScanSnapshot& scan)
{
    using Phase = PDFAppScanWorkspace::Phase;
    const QString percentage = PDFAppLocale::formatNumber(qBound(0, scan.percentage, 100));
    switch (phase)
    {
        case Phase::Stopping:
            return tr("The scanner may finish the sheet it has taken in. The scanned pages are kept.");
        case Phase::Previewing:
            return scan.percentage > 0 ? tr("%1 % · Stop ends the preview").arg(percentage) : tr("Stop ends the preview");
        default:
            break;
    }
    if (scan.state == PDFScanSnapshot::State::Waiting)
    {
        return tr("It may still finish its last work, or its lamp warms up.");
    }
    return scan.percentage > 0 ? tr("%1 % of this page · Stop ends the scan and keeps the scanned pages").arg(percentage) : tr("Stop ends the scan and keeps the scanned pages");
}

QString PDFAppScanTexts::getNoAnswerTitle()
{
    return tr("The scanner does not answer");
}

QString PDFAppScanTexts::getNoAnswerText(const PDFAppScanWorkspace* workspace)
{
    return workspace && workspace->isScanning() ? getNoAnswerText(workspace->getPhase(), workspace->getScanSnapshot()) : QString();
}

QString PDFAppScanTexts::getNoAnswerText(PDFAppScanWorkspace::Phase phase, const PDFScanSnapshot& scan)
{
    if (scan.isResponding)
    {
        return QString();
    }
    switch (phase)
    {
        case PDFAppScanWorkspace::Phase::Stopping:
            // Stop was pressed already: nothing more can be done for the scan, the pages can be used
            return tr("No answer for a while. Check the scanner, or turn it off. The scanned pages are kept.");
        case PDFAppScanWorkspace::Phase::Previewing:
            return tr("No answer for a while. Some scanners are slow, so the preview goes on. Check the scanner, or press Stop.");
        default:
            return tr("No answer for a while. Some scanners are slow, so the scan goes on. Check the scanner, or press Stop – the scanned pages are kept.");
    }
}

// ------------------------------------------------------------------ the pages

QString PDFAppScanTexts::getPageSizeText(const std::vector<PDFAppScanPageItem>& pages)
{
    // A scanner gives a pixel more or less: the sizes are compared as they are shown
    constexpr double MILLIMETERS_PER_POINT = 25.4 / 72.0;
    QString text;
    for (const PDFAppScanPageItem& item : pages)
    {
        QSizeF size = item.page.getPageSize() * MILLIMETERS_PER_POINT;
        if (item.turn == PageRotation::Rotate90 || item.turn == PageRotation::Rotate270)
        {
            size.transpose();
        }
        const QString pageText = getSizeText(size);
        if (!text.isEmpty() && pageText != text)
        {
            return tr("Different sizes");
        }
        text = pageText;
    }
    return text.isEmpty() ? QStringLiteral("–") : text;
}

QString PDFAppScanTexts::getTurnText(PageRotation turn)
{
    switch (turn)
    {
        case PageRotation::None:
            break;
        case PageRotation::Rotate90:
            return tr("90° right");
        case PageRotation::Rotate180:
            return tr("180°");
        case PageRotation::Rotate270:
            return tr("90° left");
    }
    return QString();
}

QString PDFAppScanTexts::getScannedAtText(const PDFScannedPage& page)
{
    QString color;
    switch (page.getColor())
    {
        case PDFScannedPage::Color::Color:
            color = tr("color");
            break;
        case PDFScannedPage::Color::Grayscale:
            color = tr("grayscale");
            break;
        case PDFScannedPage::Color::BlackAndWhite:
            color = tr("black and white");
            break;
    }
    return tr("%1, %2").arg(getResolutionTitle(qRound(page.getResolutionX())), color);
}

int PDFAppScanTexts::getBlankPageCount(const std::vector<PDFAppScanPageItem>& pages)
{
    int count = 0;
    for (const PDFAppScanPageItem& item : pages)
    {
        count += item.page.isBlank() ? 1 : 0;
    }
    return count;
}

QString PDFAppScanTexts::getPageCountText(int count)
{
    // The English texts have no numerus forms: the singular is a text of its own
    return count == 1 ? tr("1 page") : tr("%Ln pages", nullptr, count);
}

QString PDFAppScanTexts::getSheetCountText(int count)
{
    return count == 1 ? tr("1 sheet") : tr("%Ln sheets", nullptr, count);
}

QString PDFAppScanTexts::getConfirmRefusal(const PDFAppScanWorkspace* workspace)
{
    if (!workspace || workspace->isScanning())
    {
        return tr("The scanner is working");
    }
    return workspace->getPages().empty() ? tr("Scan a page first") : QString();
}

QString PDFAppScanTexts::getStatusText(const PDFAppScanWorkspace* workspace)
{
    return getStatusText(workspace, PDFAppScanDestination());
}

QString PDFAppScanTexts::getStatusText(const PDFAppScanWorkspace* workspace, const PDFAppScanDestination& destination)
{
    using Phase = PDFAppScanWorkspace::Phase;
    const QString title = tr("Scan to PDF");
    if (!workspace)
    {
        return title;
    }

    // The work of the scanner first
    const int count = int(workspace->getPages().size());
    const Phase phase = workspace->getPhase();
    if (workspace->isScanning())
    {
        const PDFScanSnapshot scan = workspace->getScanSnapshot();
        if (phase == Phase::Stopping)
        {
            return tr("Stopping · the scanner may finish its sheet");
        }
        if (scan.isResponding && scan.state == PDFScanSnapshot::State::Waiting)
        {
            return tr("%1 · waiting for the scanner").arg(title);
        }
        if (phase == Phase::Previewing)
        {
            return scan.isResponding ? tr("Scanning the preview") : tr("Scanning the preview · the scanner does not answer");
        }
        const QString pageText = getScannedPageText(workspace->getScannedPageNumber(), workspace->getReplacedPageId() != 0);
        return scan.isResponding ? tr("%1 · Stop ends the scan and keeps the scanned pages").arg(pageText)
                                 : tr("%1 · the scanner does not answer · Stop keeps the scanned pages").arg(pageText);
    }

    // Then why the last scan ended early
    const PDFScannerError& scanError = workspace->getScanError();
    if (scanError.isError())
    {
        switch (scanError.kind)
        {
            case PDFScannerError::Kind::Busy:
                return tr("%1 · the scanner is used by another program").arg(title);
            case PDFScannerError::Kind::NeedsOwnProgram:
                return tr("%1 · the scanner needs the program of its manufacturer").arg(title);
            case PDFScannerError::Kind::WarmingUp:
                return tr("%1 · the scanner is warming up").arg(title);
            default:
                break;
        }
        if (count == 0)
        {
            return tr("%1 · the scanner stopped, nothing was scanned").arg(title);
        }
        return count == 1 ? tr("%1 · the scanner stopped, 1 page is kept").arg(title) : tr("%1 · the scanner stopped, %Ln pages are kept", nullptr, count).arg(title);
    }

    // The frame of the preview
    if (workspace->isPreviewShown() && !workspace->getScanArea().isEmpty())
    {
        return tr("%1 · preview · the frame of %2 will be scanned").arg(title, getSizeText(workspace->getScanArea().size()));
    }

    // The pages, which the user can use without a scanner too
    if (count > 0)
    {
        QString scanned = count == 1 ? tr("%1 · 1 page scanned").arg(title) : tr("%1 · %Ln pages scanned", nullptr, count).arg(title);
        const int blankCount = getBlankPageCount(workspace->getPages());
        if (blankCount > 0)
        {
            scanned = blankCount == 1 ? tr("%1, 1 is blank").arg(scanned) : tr("%1, %Ln are blank", nullptr, blankCount).arg(scanned);
        }
        if (destination.isAddedToDocument && destination.addRefusal.isEmpty())
        {
            const QString place = PDFAppLocale::formatNumber(destination.documentPageCount);
            const QString name = PDFAppPlainText::isolate(destination.documentName);
            return count == 1 ? tr("%1 · it will be added after page %2 of %3").arg(scanned, place, name) : tr("%1 · they will be added after page %2 of %3").arg(scanned, place, name);
        }
        return tr("%1 · about %2").arg(scanned, PDFDocumentToolFormat::formatSize(workspace->getEstimatedSize()));
    }

    switch (phase)
    {
        case Phase::Unavailable:
            return workspace->getUnavailability().kind == PDFScannerError::Kind::LibraryMissing ? tr("%1 · the SANE library was not found").arg(title)
                                                                                               : tr("%1 · scanning is not available on this system").arg(title);
        case Phase::Searching:
            return tr("%1 · looking for scanners").arg(title);
        case Phase::NoScanner:
            return tr("%1 · no scanner found").arg(title);
        case Phase::Connecting:
            return tr("%1 · connecting to the scanner").arg(title);
        case Phase::ScannerFailed:
            return tr("%1 · the scanner cannot be used now").arg(title);
        default:
            break;
    }
    const QString name = PDFAppPlainText::isolate(workspace->getDevice().name);
    if (workspace->isScannerUsedElsewhere())
    {
        return tr("%1 · the scanner is used in another tab").arg(title);
    }
    return name.isEmpty() ? tr("%1 · nothing scanned yet").arg(title) : tr("%1 · %2 ready · nothing scanned yet").arg(title, name);
}

}   // namespace pdf
