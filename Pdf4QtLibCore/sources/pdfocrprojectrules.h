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

#ifndef PDFOCRPROJECTRULES_H
#define PDFOCRPROJECTRULES_H

#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"

#include <QCoreApplication>
#include <QString>

namespace pdf
{

class PDFOCRDocumentState;

/// THE RULES OF THE PROJECT FILE OF THE TOOL Recognize Text (stage O4): the one gate of a save and
/// the bounds of an opened file, which PDFOCRProjectJob adds to the old loader
/// (PDFOCRProjectSerializer bounds the size of the file, the pages, the regions, the words and the
/// length of a word only).
///
/// THE GATE OF A SAVE (coordinator's decision 5 of stage O4, 2026-12-19): a project keeps the
/// recognized text in a readable form, so it leaves the document like an export -
/// getSavePermissionGuard is the ONE function that decides it (the permission CopyContent by
/// PDFOCRReviewEdits::getCopyTextGuard). The item "Save project…", the save of the leave and the
/// job itself (before anything is written) ask it; the owner turns the decision here alone.
///
/// Thread: the gates in the thread of the state; the bounds are constants.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRProjectRules
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFOCRProjectRules)

public:
    PDFOCRProjectRules() = delete;

    // ------------------------------------------------------------------ the bounds of an opened file

    /// Blocks of one page, and lines of one page (each of the editable blocks and of the original
    /// recognition): a block or a line without words costs memory too
    static constexpr int MaximumBlocksPerPage = PDFOCRValidator::MaximumWordsPerPage;
    static constexpr int MaximumLinesPerPage = PDFOCRValidator::MaximumWordsPerPage;

    /// Identifiers of predecessors of all words of one page (each of the two block lists)
    static constexpr int MaximumPredecessorsPerPage = PDFOCRValidator::MaximumWordsPerPage;

    /// Rectangles of each list of the analysis of a page (annotations, redactions, text)
    static constexpr int MaximumAnalysisRectangles = PDFOCRValidator::MaximumRegionsPerPage;

    /// Entries of the short lists of a page: the notes and the ambiguity reasons of the analysis,
    /// the steps of the pipeline, the models and the parameters of the provenance
    static constexpr int MaximumListEntries = 64;

    /// Nesting of the parameters of the provenance: they are the configuration of the recognition
    /// (PDFOCRConfiguration::toParameterMap) with its objects and lists (languages, user words,
    /// preprocessing, compression), which has at most 4 levels
    static constexpr int MaximumParameterDepth = 8;

    /// The largest identifier of a region, a block, a line or a word and the largest next free
    /// identifier: the identifiers are made again by PDFOCRPageResult::assignIdentifiers, which
    /// counts above the largest one
    static constexpr int MaximumIdentifier = 1 << 30;

    /// The largest magnitude of a number, which the loader converts to an integer (a page index, a
    /// page count, a selected page, a duration): exactly representable as a double
    static constexpr qint64 MaximumInteger = qint64(1) << 53;

    /// THE BOUNDS OF THE WHOLE FILE (R12a-1): the bounds above are per page or per list, these two
    /// bound the objects and arrays and the units of all pages by the size of the file. The scalars
    /// (numbers, strings, keys) are NOT bounded beyond the size of the file (PDFOCRValidator::
    /// MaximumProjectFileSize; the owner's decision of 2026-12-20: a project the tool writes opens,
    /// and its own minimum, a rectangle [0,0,0,0], is the minimum of JSON): the parser of Qt stores
    /// about 16 bytes per value, so a file of numbers costs it several times its size - a file of the
    /// tool as a hostile one (SECURITY_TODO.md item 103).
    ///  - The objects and arrays of the JSON ('{' and '[' outside of strings), counted in ONE pass
    ///    over the raw bytes BEFORE the parser builds its tree: at most the size of the file divided
    ///    by MinimumBytesPerJsonContainer (at least MinimumJsonContainerBudget). The tool writes the
    ///    compact JSON of PDFOCRProjectSerializer; its densest container is a rectangle of the
    ///    analysis of a page in whole points, [0,0,0,0], with its comma 10 bytes (PDFJsonHelper::
    ///    rectToJson; a list of such rectangles holds no other container) - a block without a line
    ///    has 4 containers in 78 bytes, a word 4 in more than 200, a line 6 in more than 150, a
    ///    region 3 in more than 100, a page record about 22 in more than 1 000 - so 10 bytes per
    ///    container never refuses a file of the tool; "[]," of a hostile file has 3.
    ///  - The blocks, lines and words of both block lists and the regions of all pages together:
    ///    at most the size of the file divided by MinimumBytesPerProjectUnit (at least
    ///    MinimumProjectUnitBudget). The smallest of them the tool writes is the block above (78
    ///    bytes), so 64 bytes per unit never refuses a file of the tool either; within
    ///    PDFOCRValidator::MaximumProjectFileSize (512 MiB) that is at most 8 388 608 units.
    /// R12a-8: the largest raster (and image of the engine) of a record - twice the pixel bound of
    /// the preparer (PDFOCRPagePreparer::DefaultMaximumPixels, 80 megapixels): the straightened
    /// image of the engine is at most twice the raster - and the largest deskew angle in degrees
    static constexpr qint64 MaximumRasterPixels = qint64(160) * 1000 * 1000;
    static constexpr double MaximumDeskewAngle = 45.0;

    /// C-12: the most pairs of a word and an excluded rectangle (excluded regions and redactions)
    /// the load of one record may test in the GUI thread (PDFOCRPagePreparer::
    /// updateExcludedRegionFlags: one rectangle test of a few nanoseconds per pair, so about a
    /// tenth of a second per page); a record above it keeps none of its regions, and one whose
    /// redactions alone are above it keeps no marks of its redactions (dropped and counted, R12c-2;
    /// never refused: the tool writes such a file)
    static constexpr qint64 MaximumExcludedRegionChecks = qint64(20) * 1000 * 1000;

    static constexpr qint64 MinimumBytesPerJsonContainer = 10;
    static constexpr qint64 MinimumJsonContainerBudget = 1024;
    static constexpr qint64 MinimumBytesPerProjectUnit = 64;
    static constexpr qint64 MinimumProjectUnitBudget = 256;

    /// The most containers / units of a file of \p fileSize bytes (see above)
    static qint64 getJsonContainerBudget(qint64 fileSize);
    static qint64 getProjectUnitBudget(qint64 fileSize);

    // ------------------------------------------------------------------ the gates

    /// THE GATE OF THE PERMISSION of a save (see the class): Done, or Refused with the reason
    static PDFOCRPartOutcome getSavePermissionGuard(PDFOCRDocumentState* state);

    /// A project may be saved now: a revision is held, the permission (getSavePermissionGuard) and
    /// nothing runs (the activity of the state is None). Done, or Refused with the reason.
    static PDFOCRPartOutcome getSaveGuard(PDFOCRDocumentState* state);

    /// A project may be opened now: a revision is held and nothing runs. Done, or Refused.
    static PDFOCRPartOutcome getOpenGuard(PDFOCRDocumentState* state);

    /// "Not available while the text is recognized or written"
    static QString getBusyText();
};

}   // namespace pdf

#endif // PDFOCRPROJECTRULES_H
