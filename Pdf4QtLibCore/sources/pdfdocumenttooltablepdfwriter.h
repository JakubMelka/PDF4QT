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

#ifndef PDFDOCUMENTTOOLTABLEPDFWRITER_H
#define PDFDOCUMENTTOOLTABLEPDFWRITER_H

#include "pdfdocumenttooltablewriter.h"

#include <QCoreApplication>

namespace pdf
{

/// Writer of the exports of the analysis tools as a PDF document (PDFDocumentToolTableFormat::Pdf; Document
/// Report, owner 2026-12-24). PDFDocumentToolTableWriter::write calls it.
///
/// The document: pages of PDFDocumentToolTableWriter::Options::pageSize; on the first page the title, the subject
/// (the name of the document) and the date; a heading for each section (also a bookmark of the outline); tables,
/// whose head is repeated on each page and whose rows are not divided (only a row higher than a page is); a code
/// with its lines; a text without a space (a hash, a path) is wrapped anywhere, nothing is cut off. At the bottom of
/// each page the subject and "Page 2 of 7". The texts are texts (they can be selected and searched), their fonts
/// are embedded as subsets; a character, which the font does not have, takes a font of the system, as anywhere
/// in the application. The colors of a cell are circles with a thin line around, their values are a text.
///
/// How: the layout is made here by QTextLayout and drawn by QPdfWriter (it embeds the fonts and maps them to Unicode, as
/// for the content of PDFPageContentStreamBuilder); the outline, the title and the dates are added to the result by
/// PDFDocumentBuilder. QTextDocument is not used: it divides the rows of a table between pages and its layout of
/// a table of 100,000 rows needs gigabytes.
///
/// Limits: MAXIMUM_PAGES pages. A longer report ends there and says so on its first and on its last page.
///
/// Threads: reentrant, any thread (a worker of a tool); it needs a QGuiApplication (the fonts), without one the
/// write fails with a reason.
class PDF4QTLIBCORESHARED_EXPORT PDFDocumentToolTablePdfWriter
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFDocumentToolTablePdfWriter)

public:
    PDFDocumentToolTablePdfWriter() = delete;

    /// Most pages with the content of the report (a report of 100,000 named destinations has about 2,200)
    static constexpr int MAXIMUM_PAGES = 5000;

    /// Writes the document (its root section)
    /// \param document The root section (its title is the title of the document)
    /// \param options The formatter, the date format, the options of PDF, the cancellation (a canceled write is a failure)
    /// \param maximumPages Most pages with the content (tests)
    static PDFDocumentToolTableWriter::Result write(const PDFDocumentToolTableSection& document, const PDFDocumentToolTableWriter::Options& options, int maximumPages = MAXIMUM_PAGES);
};

}   // namespace pdf

#endif // PDFDOCUMENTTOOLTABLEPDFWRITER_H
