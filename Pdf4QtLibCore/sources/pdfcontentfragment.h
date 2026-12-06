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

#ifndef PDFCONTENTFRAGMENT_H
#define PDFCONTENTFRAGMENT_H

#include "pdfcontentcommands.h"
#include "pdfcontentnode.h"
#include "pdfcontentoperation.h"
#include "pdfobject.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <optional>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFDocument;

// Edit Content, stage E2, fix package FX5 (the clipboard carries the content itself). Plan:
// zadani_gui.md 4.22 (the own format with the whole data: the operations, the resource objects
// serialized as PDF objects, the data of the images, the identifier of the document and of the
// page, the box of the selection; pasted content is new, without structure tags, keeps its layer
// only in the same document; colors are not converted); zadani_jadro.md 4.4 (R-2, R-4, R-5),
// 4.5 (Duplicate / Paste); zadani_overeni.md 6.1 (the walk over the objects of a copy), 6.2 (the
// limits of the clipboard: 64 MiB, 100 000 nodes, depth 256, 10 000 resource objects).

/// A self-contained copy of content: what PDFContentCommandFactory::createPaste places into any
/// container of any session, also after the source was closed and in another instance of the
/// application (the bytes of write are the record CONT of the clipboard of the tool).
///
/// What it holds (Data):
///  - the content: the operations of the copied subtrees, each with the graphics state it saw at
///    its place written in front of it (rule R-2 against the default state of a page: the matrix
///    and every property, which differs; a wrap q ... Q around a leaf), as one content stream of
///    a page with the default state. Sequences of the structure give their children (the copy has
///    no tag, no /MCID); the marked contents of optional content around a copied object are
///    written around it (its layer);
///  - the resources the content names, by category, and the objects they reach, deep-copied (the
///    streams with their data as they are stored: encoded, with their filters), numbered from 1 in
///    the fragment (a reference of a value is a local one: PDFObjectReference(i, 0), 1 <= i <=
///    objects.size()). Each object keeps the reference it had in the source (a document object or
///    a new object of the source session): a paste into the same document uses the object of the
///    target instead of a copy when that object is equal to the copy (nothing is trusted: the
///    object is compared);
///  - one flag per object of the content (each child of the root, which is no state run, in their
///    order): the object is a wrap q ... Q of one leaf, which a paste unwraps (the leaf gets an
///    override, as the copy of the session gives it);
///  - the identifier of the source document (getDocumentIdentifier), the page (-1 = unknown) and
///    the box of the selection in the default space of that page.
///
/// The content is in the default space of the page of the copy, also for a copy inside of a form
/// (FX9, R11-3: create with the matrix of the container to the page).
///
/// What is dropped: the structure (the /MCID of the copied sequences, /StructParent and
/// /StructParents of the copied objects); /Metadata, /PieceInfo and /LastModified of the copied
/// objects (FX9, R11-8); the entries of the /Resources of a copied form, tiling pattern or Type 3
/// font, which its content (a Type 3 font: its glyph procedures) does not name - a resource
/// dictionary shared by many pages gives the copy only what the copy draws; in another document the layers (an optional content
/// group or membership dictionary, which is not reused, becomes << /Type /OCMD >> without groups,
/// which has no effect on the visibility, ISO 32000-2, 8.11.2.2). Not carried: the changes the
/// session made inside of a form or a pattern cell the copy uses (its object is the one of the
/// document), the default color spaces of the source page (DefaultGray, DefaultRGB, DefaultCMYK).
///
/// Reading (read, place) is hostile input: another application can put any bytes under the MIME
/// type of the clipboard. See read for the checks.
///
/// Threads and ownership: a value, copied freely (its objects are implicitly shared PDFObject
/// values). create and place run in the thread of their session; read, write and validate are
/// reentrant and run in any thread.
class PDF4QTLIBCORESHARED_EXPORT PDFContentFragment
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentFragment)

public:
    /// The version of the bytes of write; read refuses another one
    static constexpr quint32 FORMAT_VERSION = 1;

    /// Limits (zadani_overeni.md 6.2, the clipboard): the bytes, the objects of the content (the
    /// nodes of a copy), the depth of a value, the resource objects. MAXIMUM_VALUES bounds the
    /// memory a read allocates for the values of all objects together (each value is a PDFObject
    /// of 16 bytes and more; a null is one byte of the data), MAXIMUM_RESOURCES the resource
    /// entries, MAXIMUM_IDENTIFIER_SIZE the identifier of the document.
    static constexpr qsizetype MAXIMUM_DATA_SIZE = qsizetype(64) * 1024 * 1024;
    static constexpr size_t MAXIMUM_TOP_OBJECTS = 100000;
    static constexpr int MAXIMUM_DEPTH = 256;
    static constexpr size_t MAXIMUM_OBJECTS = 10000;
    static constexpr size_t MAXIMUM_VALUES = 2000000;
    static constexpr size_t MAXIMUM_RESOURCES = 100000;
    static constexpr qsizetype MAXIMUM_IDENTIFIER_SIZE = 64;

    /// One object of the fragment
    struct Object
    {
        PDFObject value;                    ///< Its value; its references are local ones
        PDFObjectReference source;          ///< Its reference in the source (a document object, or a new object of the source session with the generation PDFContentEditSession::NEW_OBJECT_GENERATION); not valid = unknown

        bool operator==(const Object&) const = default;
    };

    /// One named resource of the content
    struct Resource
    {
        PDFContentResourceCategory category = PDFContentResourceCategory::Font;
        QByteArray name;                    ///< Without the solidus; not empty, once per category
        PDFObject value;                    ///< The value of the entry: a local reference or a direct object

        bool operator==(const Resource&) const = default;
    };

    /// The data (see the class)
    struct Data
    {
        QByteArray documentIdentifier;      ///< getDocumentIdentifier of the source; at most MAXIMUM_IDENTIFIER_SIZE bytes, empty = unknown
        PDFInteger pageIndex = -1;          ///< The page of the source, -1 = unknown
        QRectF box;                         ///< The box of the selection in the default space of that page; null = none
        QByteArray content;                 ///< The content stream (not compressed)
        std::vector<Resource> resources;    ///< At most MAXIMUM_RESOURCES
        std::vector<Object> objects;        ///< At most MAXIMUM_OBJECTS; the object i is objects[i - 1]
        std::vector<bool> wraps;            ///< One flag per object of the content (at least one, at most MAXIMUM_TOP_OBJECTS): a wrap of one leaf

        bool operator==(const Data&) const = default;
    };

    explicit PDFContentFragment() = default;
    explicit PDFContentFragment(Data data) : m_data(std::move(data)) { }

    const Data& getData() const { return m_data; }

    /// The number of the objects of the content (the copied objects; the text of the undo step)
    size_t getObjectCount() const { return m_data.wraps.size(); }

    bool operator==(const PDFContentFragment&) const = default;

    /// Makes the fragment of nodes of one container of a session (Copy, Cut before the delete).
    /// The nodes are copied as PDFContentCommandFactory::createCopy copies them (the same
    /// refusals: an opaque part, an unclosed object, a graphics state, which a form takes from
    /// the place of its use, ...); the session does not change. The work: a copy of the object
    /// table of the document, one copy command over the nodes, the deep copy of the resources.
    /// \param session The session (its thread)
    /// \param nodes The nodes, of one container, in the order of the content; at most
    ///        MAXIMUM_TOP_OBJECTS
    /// \param box The box of the selection in the default space of the page (Data::box)
    /// \param errorText Translated reason of a refusal (may be nullptr)
    /// \returns no value, when the nodes cannot be copied or the fragment would exceed a limit
    static std::optional<PDFContentFragment> create(PDFContentEditSession* session, const std::vector<PDFContentNodeReference>& nodes, const QRectF& box, QString* errorText);

    /// FX9, R11-3: create for nodes of a form or a pattern cell too - the content of the fragment
    /// is in the default space of the page as its box is: the copy is moved by \p containerToPage
    /// (the matrix from the default space of the container of the nodes to the default space of
    /// the page, as the user entered the container; the identity for a page), and a property the
    /// object takes from the use of its form is written with the value the container was built
    /// with (the state of the first use, which the canvas shows), so such an object is copied, not
    /// refused. R11-11: the work is one copy of the object table of the document and the parse of
    /// a catalog of two pages (the scratch document has its own page tree), and \p bytes (may be
    /// nullptr) gets the bytes of write, so the caller writes them only once.
    static std::optional<PDFContentFragment> create(PDFContentEditSession* session, const std::vector<PDFContentNodeReference>& nodes, const QRectF& box,
                                                    const QTransform& containerToPage, QByteArray* bytes, QString* errorText);

    /// The content of nodes written for a NEW FORM XOBJECT of their own container (createFormContent)
    struct FormContent
    {
        QByteArray content;                 ///< The content stream of the form (not compressed)
        std::vector<Resource> resources;    ///< The resources the content names, under the names of the content. The value of each is the value AS THE CONTAINER HAS IT - a reference of the document or of a new object of the session, or a direct object (the ExtGState dictionaries the stream writer makes): nothing is copied and no reference is a local one of a fragment
    };

    /// The content and the resources BY REFERENCE of nodes for a new form XObject of the same container
    /// (MakeTransparencyGroup). No fragment is made: no scratch document, no copy of a resource object, no
    /// serialization - so none of the limits and texts of a copy (MAXIMUM_DATA_SIZE, MAXIMUM_OBJECTS,
    /// MAXIMUM_TOP_OBJECTS, "... cannot be copied at once.") applies; the caller checks the size of the content
    /// against the limit of the object it writes. The session does not change (the work is done on a private editor
    /// of the container; only node identifiers are taken).
    ///
    /// The content is written for a form, whose content begins with THE STATE THE CONTAINER BEGINS WITH and whose
    /// form space is the default space of the container (the identity as the current transformation matrix):
    ///  - each node gets the matrix it is drawn with (its current transformation matrix under its overrides) and
    ///    every property, which differs from that beginning (R-2), inside of its own wrap - a group and a marked
    ///    content as PDFContentCommandWork::placeNode gives it to them;
    ///  - in a page the beginning is the default state of a page (ISO 32000-2, 8.4.1);
    ///  - in a form or a pattern cell the beginning is the state of the place of each use (ISO 32000-2, 8.10.1: a
    ///    form begins with the graphics state of its Do), which the editor knows for the first use only. A property a
    ///    node INHERITS from there (PDFContentSymbolicState::isInherited) is left UNSET - the new form inherits it
    ///    through its own Do, when it is drawn where that property is still the inherited one -, and a property the
    ///    container sets itself in front of the node is set explicitly, also when it equals the value of the first
    ///    use. So the content is right for every use of the container, not only for the first one.
    /// The resources: only the entries the written content names - the names of the operations of the nodes, and
    /// the names the stream writer gives to what the overrides need.
    /// \param session The session (its thread)
    /// \param nodes The nodes of one loaded container, which is not read-only, in the order of the content; the
    ///        caller has checked, that each can be moved (PDFContentPlaceCommand::checkMovable)
    /// \param errorText Translated reason of a refusal, EMPTY when the function has no text of its own for it (the
    ///        caller says its own): the texts are those of the engine (a state, which is not known, a text, which
    ///        adds to the clipping path, ...) and of the stream writer
    /// \returns no value, when a node cannot be written so
    static std::optional<FormContent> createFormContent(PDFContentEditSession* session, const std::vector<PDFContentNodeReference>& nodes, QString* errorText);

    /// FX9, R11-12: the largest magnitude of a corner of the box of a fragment (Data::box): a box
    /// beyond it is refused by validate - no page needs more (a page is at most 14 400 units of
    /// user space by default, ISO 32000-2, Annex C), and the paste must never move content beyond
    /// the limits of a real number of PDF
    static constexpr PDFReal MAXIMUM_BOX_COORDINATE = 1e7;

    /// FX9, R11-17: read, which tells a fragment of a newer version of the format (\p isNewerVersion,
    /// may be nullptr) from damaged bytes: a paste falls back to what the clipboard has beside it then
    static std::optional<PDFContentFragment> read(const QByteArray& bytes, QString* errorText, bool* isNewerVersion);

    /// The bytes of the fragment (big-endian; the layout is in pdfcontentfragment.cpp, the class
    /// PDFContentFragmentFormat). A fragment of create is at most MAXIMUM_DATA_SIZE bytes long.
    QByteArray write() const;

    /// Reads the bytes of write (hostile input). Every length and count is checked against the
    /// bytes left and against its limit before anything is allocated for it; a value nests at most
    /// MAXIMUM_DEPTH levels; all values together are at most MAXIMUM_VALUES; a stream has exactly the
    /// bytes its length says; a real number is finite; then validate. A wrong content gives no
    /// value and a translated reason.
    static std::optional<PDFContentFragment> read(const QByteArray& bytes, QString* errorText);

    /// Checks the data of a fragment made by hand or read (place calls it again): the limits, every
    /// reference a local one of an existing object, the names of the resources (not empty, once per
    /// category), at least one object of the content, a content, a finite box.
    /// \returns false with a translated reason (\p errorText may be nullptr)
    bool validate(QString* errorText) const;

    /// The identifier of a document for Data::documentIdentifier: 32 bytes, the SHA-256 of the
    /// first part of /ID of the trailer and of the hash of the source data; for a document without
    /// both, of the address of the document object with a random value of the process (the same
    /// open document is recognized, nothing of the address leaves the process). Empty for nullptr.
    static QByteArray getDocumentIdentifier(const PDFDocument* document);

    /// For the paste command only (inside of its apply): adds the objects the fragment needs to the
    /// session (PDFContentEditSession::addNewObject; in the same document an equal object of the
    /// target is used instead, see the class) and builds the container of the fragment: a page of
    /// a document of the fragment alone, whose object numbers are the references the nodes will
    /// have in the session. Refused for a fragment, which validate refuses, and for a content the
    /// tree builder does not read whole (an opaque part, an issue other than a refused operator).
    /// \param session The session of the paste
    /// \param container The container of the fragment (its key names no object of the session)
    /// \param nodes The nodes to copy from it: the objects of the content, a wrap unwrapped
    /// \param errorText Translated reason
    static bool place(PDFContentEditSession* session, const PDFContentFragment& fragment, PDFContentContainerPointer* container, std::vector<PDFContentNodeId>* nodes, QString* errorText);

private:
    Data m_data;
};

}   // namespace pdf

#endif // PDFCONTENTFRAGMENT_H
