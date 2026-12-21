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

#ifndef PDFAPPPREPAREFACTS_H
#define PDFAPPPREPAREFACTS_H

#include "pdfappglobal.h"
#include "pdfdocumenttool.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfglobal.h"
#include "pdfscanpreparation.h"

#include <QCoreApplication>
#include <QString>

#include <set>
#include <vector>

namespace pdf
{

class PDFAppToolResultInput;
class PDFScanPreparationSession;

/// The two notes of Prepare Scanned Pages that are true of the whole run, not of one page: the
/// question r1.7 and the result r1.8 say them ("Annotations of the straightened pages are not
/// rotated; text outside the cropped area stays in the file."). Plain data.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareNotes
{
    bool hasAnnotationsNotRotated = false;  ///< A changed page has PDFScanPreparationWarning::AnnotationsNotRotated
    bool hasTextOutsideCrop = false;        ///< A changed page has PDFScanPreparationWarning::TextOutsideCrop

    /// The notes of the changed pages of the session except \p excludedPages (the pages a Skip leaves
    /// as they are). ONE pass over the facts of the pages (PDFScanPreparationSession::getPageFacts,
    /// kept per page by the session) - called once per confirmation, never per change; no pass at all
    /// when the forecast has no page with a warning. Nothing for a session without an answer.
    static PDFAppPrepareNotes collect(const PDFScanPreparationSession* session, const std::set<PDFInteger>& excludedPages);

    bool operator==(const PDFAppPrepareNotes&) const = default;
};

/// THE RESULT FACTS OF PREPARE SCANNED PAGES (frame convert-prepare-scans-done, r1.8): the title
/// ("24 pages prepared – the document has 52 pages"), the subtitle ("Nothing has been written yet –
/// choose what to do with the result." with the notes of the run) and the fact rows ("Straightened",
/// "Split" "4 spreads → 8 pages", "Cropped", "Text layer from PDF4QT removed" "3 pages – recognize
/// them again", "Not changed" "2 pages" - no frame, owner 2026-12-20 -, "Content"), in the shape of the
/// shared result dialog (PDFAppToolResultInput: title, subtitle, result.facts - as
/// PDFAppToolGUICompare::fillResultInput gives its facts).
///
/// A plain value. THE RESULT DIALOG SHOWS WHAT WAS WRITTEN (package WIRE, fix wave R13c-5): fromResult takes
/// the numbers and the notes of the result of the run (the data of PDFDocumentToolPrepareScans: what
/// PDFScanPreparation::apply did); the page of the tool fills the dialog by fill in fillResultInput - the
/// titles and the sentences of r1.8 are made only here. create is the same value from the forecast (what a
/// run would make now; its notes are those of the changed pages, PDFAppPrepareNotes). "Then continue with
/// Recognize Text / Compress" is NOT made here: the result dialog takes it from the successors of the row of
/// the catalog.
///
/// The counts of the forecast count every page the settings change; a page a Skip leaves as it is
/// (a changed page with a text layer from PDF4QT) is taken out of them by its facts - linear in those
/// pages only. A count that would fall below zero is 0. GUI thread (the session).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareFacts
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppPrepareFacts)

public:
    PDFAppPrepareFacts() = default;

    /// The facts of the run the session would make now with \p layerAction for the changed pages with
    /// a text layer from PDF4QT. Not valid without a session or without a forecast that is an answer.
    static PDFAppPrepareFacts create(const PDFScanPreparationSession* session, PDFScanPreparation::LayerAction layerAction);

    /// THE FACTS OF WHAT WAS WRITTEN (the result dialog r1.8, package WIRE): the counts of the result of the run of
    /// PDFDocumentToolPrepareScans - its data keys, the ONE home of which is PDFDocumentToolPrepareScans::DATA_* (source
    /// pages: what PDFScanPreparation::apply really did) - and THE NOTES OF THE RUN (the flags DATA_NOTES,
    /// PDFDocumentToolPrepareScans::getNotes; owner 2026-12-20), never the forecast. A count that is missing, not a
    /// number or negative is 0. Not valid for a result without the data of the tool.
    static PDFAppPrepareFacts fromResult(const PDFDocumentToolResult& result);

    bool isValid() const { return m_isValid; }

    int getPreparedPages() const { return m_preparedPages; }
    int getOutputPages() const { return m_outputPages; }
    int getStraightenedPages() const { return m_straightenedPages; }
    int getSplitPages() const { return m_splitPages; }
    int getCroppedPages() const { return m_croppedPages; }
    int getRemovedLayerPages() const { return m_removedLayerPages; }
    int getNotChangedPages() const { return m_notChangedPages; }
    bool isLabelsRenumbered() const { return m_isLabelsRenumbered; }
    const PDFAppPrepareNotes& getNotes() const { return m_notes; }

    /// The notes of the run (fromResult; none for create)
    PDFDocumentToolPrepareScans::Notes getRunNotes() const { return m_runNotes; }

    /// The sentences of the notes of a run (r1.8), in the order of PDFDocumentToolPrepareScans::Note; the notes the fact
    /// rows say (TextLayersRemoved, LabelsRenumbered) and None have none; empty without a note
    static QString getRunNotesText(PDFDocumentToolPrepareScans::Notes notes);

    /// "24 pages prepared – the document has 52 pages"
    QString getTitle() const;

    /// "Nothing has been written yet – choose what to do with the result." and the notes
    QString getSubtitle() const;

    /// The fact rows; a row whose count is 0 is left out ("Content" is always there)
    std::vector<PDFDocumentToolFact> getFacts() const;

    /// The result dialog of the run: its title, subtitle and facts (the facts of the run of the tool are
    /// replaced by these rows - the frame draws exactly them). Nothing for an invalid value or nullptr.
    void fill(PDFAppToolResultInput* input) const;

    /// The sentence of the notes ("Annotations of the straightened pages were not rotated; text outside
    /// the cropped area stays in the file."), \p isPast: "were not rotated" (r1.8) or "are not rotated"
    /// (r1.7); empty without a note
    static QString getNotesText(const PDFAppPrepareNotes& notes, bool isPast);

    /// "1 page", "12 pages"
    static QString formatPages(int count);

    /// The fact identifiers (the machine-readable names of the rows)
    static constexpr const char* FACT_STRAIGHTENED = "straightened";
    static constexpr const char* FACT_SPLIT = "split";
    static constexpr const char* FACT_CROPPED = "cropped";
    static constexpr const char* FACT_LAYER_REMOVED = "textLayerRemoved";
    static constexpr const char* FACT_NOT_CHANGED = "notChanged";
    static constexpr const char* FACT_CONTENT = "content";

private:
    bool m_isValid = false;
    bool m_isRunResult = false;             ///< fromResult: the notes are those of the run
    int m_preparedPages = 0;
    int m_outputPages = 0;
    int m_straightenedPages = 0;
    int m_splitPages = 0;
    int m_croppedPages = 0;
    int m_removedLayerPages = 0;
    int m_notChangedPages = 0;              ///< The row "Not changed" (owner 2026-12-20; no frame)
    bool m_isLabelsRenumbered = false;      ///< "page labels renumbered" of the row Content
    PDFAppPrepareNotes m_notes;             ///< create: the notes of the forecast
    PDFDocumentToolPrepareScans::Notes m_runNotes;
};

}   // namespace pdf

#endif // PDFAPPPREPAREFACTS_H
