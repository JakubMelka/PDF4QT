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

#ifndef PDFCONTENTSTRUCTURETYPES_H
#define PDFCONTENTSTRUCTURETYPES_H

#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

#include <vector>

namespace pdf
{

// Edit Content, stage E5 (tagging). Plan: zadani_jadro.md 4.12; zadani.md 2.9 (More Types...), 12.8. The ONE list of
// the standard structure types and of the types and subtypes of an artifact, with the texts the menus, the combos
// and the tree show. Real code of the skeleton of the stage (not a placeholder): the list is data of the standard.
//
// What is offered (ISO 32000-2:2017, 14.8.4, Tables 364 - 375; the standard structure namespace of PDF 2.0, 14.8.6.1):
//   document level   Document, DocumentFragment                                         (Table 364)
//   grouping level   Part, Div, Aside                                                   (Table 365)
//   block level      P, H1 ... H6, H, Title, FENote                                     (Table 366; Hn is offered for
//                    n = 1 ... 6, which both standard namespaces have; Hn, n > 6, written by a script is of PDF
//                    2.0 only - see "The namespace" below)
//   sub-block level  Sub                                                                (Table 367)
//   inline level     Lbl, Span, Em, Strong, Link, Annot, Form                           (Table 368)
//                    Ruby, RB, RT, RP, Warichu, WT, WP                                  (Table 369)
//   lists            L, LI, LBody                                                       (Table 370)
//   tables           Table, TR, TH, TD, THead, TBody, TFoot                             (Table 371)
//   other            Caption (Table 372), Figure (Table 373), Formula (Table 374)
// Known and NOT offered for a new tag:
//   - the types of PDF 1.7, which PDF 2.0 dropped (Annex M): Sect, Art, BlockQuote, TOC, TOCI, Index, NonStruct,
//     Private, Quote, Note, Reference, BibEntry, Code;
//   - the structure type Artifact (Table 375): the row Artifact of the menus marks content as an artifact by a
//     marked-content sequence (14.8.2.2.2, the first method), never by an element.
// An element of a document, which has one of them, shows it by its name and keeps it; the combo Type of the card Tag
// lists the type of the element itself also when it is not offered.
//
// The namespace (ISO 32000-2, 14.7.4, 14.8.6): an element without /NS is in the default standard structure
// namespace, which is that of PDF 1.7 (14.8.6.1, NAMESPACE_PDF_1_7). A NEW element of a type only PDF 2.0 defines
// (isOnlyInVersion2: DocumentFragment, Aside, Title, FENote, Sub, Em, Strong, Artifact, Hn for n > 6; Annex M) is
// written with /NS - an indirect reference to the namespace dictionary NAMESPACE_PDF_2_0 of the document (one of
// /Namespaces of the root is reused), else to one the writer creates and lists in /Namespaces - and the catalog gets
// /Version /2.0; an element of a type both namespaces have gets no /NS. A type the editor sets moves the element to
// the namespace of the new type (a type of another namespace - MathML ... - can be changed to a standard type only;
// pdfcontentstructure.h, SetElementProperties). The standard type of an element with /NS comes from /RoleMapNS of its
// namespace (followed across namespaces), never from /RoleMap of the root (14.8.6.2); a mapping, which does not end in
// a standard structure namespace, gives no standard type (an element of MathML, 14.8.6.3, is no table cell). An /NS,
// which is a reference to nothing, is no /NS (7.3.10, 7.3.7). Attribute objects owned through
// a namespace (/O /NSO, Table 360) are not read: the table attributes are those of /O /Table.
//
// A type, which is none of the list, is a type of the document: it is shown by its own name, with the standard type
// its role map leads to ("Heading1 (H1)"; PDFContentStructureElement::standardType).
//
// The artifact types and subtypes (ISO 32000-2:2017, 14.8.2.2.2, Table 363): Type Pagination, Layout, Page,
// Background; Subtype (only with Pagination) Header, Footer, Watermark, PageNum, LineNum, Redaction, Bates. A type or
// a subtype of a document, which is none of them, is shown by its name and kept.
//
// Threads and ownership: static functions over constant data; reentrant.

/// A structure type of the list
struct PDFContentStructureTypeInfo
{
    enum class Category
    {
        Document,
        Grouping,
        Block,
        SubBlock,
        Inline,
        Ruby,
        List,
        Table,
        Other
    };

    QByteArray name;                    ///< The name as it is written (/S): "P"
    Category category = Category::Other;
    bool isNewInVersion2 = false;       ///< Defined by PDF 2.0 only (Annex M)
    bool isOffered = false;             ///< Offered for a new tag; false for the types PDF 2.0 dropped
};

/// The structure types and the artifact kinds the editor knows (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentStructureTypes
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentStructureTypes)

public:
    PDFContentStructureTypes() = delete;

    /// Every type the editor knows, in the order above: the offered ones first (by category), then the types PDF
    /// 2.0 dropped (in the order of Annex M)
    static const std::vector<PDFContentStructureTypeInfo>& getTypes();

    /// The types offered for a new tag (the list of More Types... and of the combo Type), in the order above
    static std::vector<PDFContentStructureTypeInfo> getOfferedTypes();

    /// The short list of the menu Tag as (the frame edit-content-v2-structure-tag-selection): P, H1, H2, H3, L,
    /// Table, Figure, Span
    static std::vector<QByteArray> getMenuTypes();

    /// The type of the list; nullptr for a type of a document
    static const PDFContentStructureTypeInfo* findType(const QByteArray& name);

    /// The translated description of a type of the list in lower case ("paragraph", "heading 1", "list item");
    /// empty for a type, which is none of the list
    static QString getDescription(const QByteArray& name);

    /// The row of a menu or of a combo, which offers a new tag of the type: "P · paragraph", "H1 · heading 1",
    /// "L · list" (the name, a middle dot between two spaces, the description) for the types, whose name is an
    /// abbreviation, and the bare name for a type, whose name is a word (Table, Figure, Span, Caption, Document ...)
    static QString getMenuText(const QByteArray& name);

    /// The text of the type of an element in the tree and in the cards: the name as written; a type of a document,
    /// which its role map leads to another type, with that type ("Heading1 (H1)")
    static QString getElementText(const QByteArray& type, const QByteArray& standardType);

    /// The names of the two standard structure namespaces (ISO 32000-2, 14.8.6.1): of PDF 2.0 and of PDF 1.7 (the
    /// default standard structure namespace of an element without /NS)
    static constexpr const char* NAMESPACE_PDF_2_0 = "http://iso.org/pdf2/ssn";
    static constexpr const char* NAMESPACE_PDF_1_7 = "http://iso.org/pdf/ssn";

    /// The type is defined only in the standard structure namespace of PDF 2.0 (Annex M): DocumentFragment, Aside,
    /// Title, FENote, Sub, Em, Strong, Artifact and Hn for n > 6. A new element of such a type is written with /NS of
    /// the namespace NAMESPACE_PDF_2_0.
    static bool isOnlyInVersion2(const QByteArray& name);

    /// The type is a standard structure type of one of the two standard namespaces: a type of the list (also one PDF
    /// 2.0 dropped) or Hn (n >= 1)
    static bool isStandardType(const QByteArray& name);

    /// The type is a table cell (TH, TD) / a header cell (TH) / a table (Table): asked of the STANDARD type
    static bool isTableCell(const QByteArray& standardType);
    static bool isTableHeaderCell(const QByteArray& standardType);
    static bool isTable(const QByteArray& standardType);

    // ---- artifacts (ISO 32000-2, 14.8.2.2.2, Table 363) ----

    /// The types of an artifact the editor offers: Pagination, Layout, Page, Background
    static std::vector<QByteArray> getArtifactTypes();

    /// The subtypes offered with the type Pagination: Header, Footer, Watermark, PageNum, LineNum, Redaction, Bates;
    /// none for another type (Table 363: "should appear only when the Type entry has a value of Pagination")
    static std::vector<QByteArray> getArtifactSubtypes(const QByteArray& artifactType);

    /// The translated text of an artifact type or subtype ("Pagination", "Page number"); the name itself for one,
    /// which is none of the lists; "None" for an empty name (a generic artifact, /Artifact BMC)
    static QString getArtifactText(const QByteArray& name);
};

}   // namespace pdf

#endif // PDFCONTENTSTRUCTURETYPES_H
