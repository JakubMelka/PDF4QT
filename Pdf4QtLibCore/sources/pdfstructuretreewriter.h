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

#ifndef PDFSTRUCTURETREEWRITER_H
#define PDFSTRUCTURETREEWRITER_H

#include "pdfcontentstructure.h"
#include "pdfglobal.h"

#include <QString>

#include <vector>

namespace pdf
{
class PDFDocumentBuilder;

// Edit Content, stage E0 (base) and E5 (extension by P51), package P04. Plan: zadani_jadro.md 4.12
// (writing).
//
// =====================================================================================================================
// CONTRACT 6 - THE WRITER OF THE STRUCTURE (stage E5; the skeleton K5 wrote this text, the body is that of stage E0
// until P51 extends it. ISO 32000-2:2017, 14.7.2, Tables 354, 355, 357 - 359; 14.7.5.4; 14.8.1, Table 353; 7.9.6;
// 7.9.7; 7.7.2, Table 29)
// =====================================================================================================================
//
// In: the builder of the document the model was read from (the changed content of the pages is in it already - the
// step (5) of the document writer, pdfcontentdocumentwriter.cpp) and the model of the snapshot. Out: the result
// (isWritten; errors - with an error NOTHING is written: every check runs before the first object is set).
//
// What stage E0 writes and stage E5 keeps: only the MODIFIED elements (isModified) - /S, /P, /Pg, the text keys /T,
// /Alt, /ActualText, /E, /Lang (PDFObjectFactory::createTextString; a key, whose text reads the same as the original,
// keeps the original bytes), /ID, /K (one item written directly, more as an array; an integer for a content item of
// /Pg of the element, << /Type /MCR /Pg /MCID >> for another page with /Stm and /StmOwn kept, << /Type /OBJR >> as
// read, a reference for a child element, a foreign child as it was read), and EVERY OTHER key of the element as it
// was read (otherEntries: /A, /C, /R, /Ref, /NS, unknown keys - they survive). A new element becomes a new indirect
// object with /Type /StructElem. When an item of the parent tree is modified, the WHOLE /ParentTree is written again
// from the model by PDFNumberTreeWriter - the foreign items with their raw values, the nulls of the page arrays at
// their indices - and /ParentTreeNextKey. /RoleMap, /ClassMap and every other key of the root are not changed;
// /Namespaces only as stage E5 says below.
//
// What stage E5 adds (P51):
//   - /A of an element, whose table attributes changed (the model keeps the new value of /A in otherEntries; the
//     rules of the change are contract 5, pdfcontentcommands_structure.h): written as the model has it.
//   - A REMOVED element (isRemoved, with an object of the document): it is no child of any written element any more
//     (the model took it out of its parent), and its object becomes null in the builder (a reference to it, which
//     the editor does not know - /SE of an outline item, a structure destination, /Ref of another element - then
//     reads as null: the known limit, named in the report). A removed element without an object is not written.
//   - /StructParents of a page, which got its key in the session (PDFContentStructureModel::getAssignedKeys): the
//     integer is set in the page dictionary (Table 359). A page, which has the key already, is not touched.
//   - /IDTree (Table 354; a name tree, 7.9.6): when an element got an /ID or an element with an /ID was removed,
//     the tree is written WHOLE by PDFNameTreeWriter: the entries of the tree of the document (read by one walk
//     bounded by MAXIMUM_NUMBER_TREE_DEPTH levels and one visited set of nodes; an entry is taken wherever it stands,
//     so a tree, which is NOT SORTED, is read all and written sorted; of two entries with the same key the first
//     one is kept) without the keys of the removed elements, with the keys of the new identifiers. A key the tree
//     had for something else is replaced only, when its value names nothing (null, a reference to no dictionary) or
//     an element, which lost the identifier; a key, which names another object, refuses the write ("The identifier
//     %1 of a tag is the identifier of another tag of the document." - the model never gives a key of the tree it
//     read: PDFContentStructureModel reserves them, so only a tree changed in place since the reading gets here).
//     A tree, which cannot be read whole (the bound, a node, which is no
//     dictionary): the error "The identifiers of the tags of the document cannot be read." - only when the tree
//     must be changed; else it is not touched at all.
//   - The standard structure namespace of PDF 2.0 (14.7.4, 14.8.6; pdfcontentstructuretypes.h, "The namespace"): an
//     element with hasNewNamespace gets /NS of ONE new object << /Type /Namespace /NS (http://iso.org/pdf2/ssn) >>,
//     and /Namespaces of the root becomes a NEW direct array - the items of the array of the document as they are
//     (an indirect array is never changed in place; a value, which is no array, is its first item), then the new
//     dictionary (Table 354, 14.8.6.2). The model never puts /Namespaces into otherEntries of its root: a new root
//     stays new for check. When a written (new or modified) element is in that namespace, /Version /2.0 of the
//     catalog, unless the header or /Version says 2.0 or more (a version is never lowered).
//   - A NEW ROOT (the model was empty before the session: the catalog has no /StructTreeRoot; check must allow it):
//     a new indirect object << /Type /StructTreeRoot /K ... /ParentTree ... /ParentTreeNextKey n >>, the catalog gets
//     /StructTreeRoot and /MarkInfo << /Marked true >>; /Version /1.4 of the catalog, when the version of the
//     document (the larger of the header and of /Version) is lower (Table 29: MarkInfo is PDF 1.4; the same rule as
//     PDFOptionalContentWriter has for /1.5).
//   - /MarkInfo of a document, which HAS a root: when the model is modified by a command of stage E5 and /Marked
//     is not true, it is set to true (14.8.1: a tagged PDF "shall" have it), the other keys of the dictionary (
//     /Suspects, /UserProperties) stay. A model modified only by the consistency rules of E0 leaves /MarkInfo alone
//     (as today).
//   - Pages the editor has not opened: nothing of them is read or written but /StructParents above (a page object,
//     not its content) - contract 4 says why no structure command needs their content.
//   - A second write: the writer never changes the model. Two writes of the same model into two builders of the same
//     document give the same objects in the same order (new elements in the order of their identifiers) - the row
//     writeTwiceSame. The session after Apply is made anew from the written document, where the new elements are
//     elements of the document ("tag:<number>").
//   - Hostile input: a /K, which is a cycle, was cut by the reader (the element met again is a foreign child of the
//     second parent) - every element is written at most once, in a loop over the elements, never by a recursion; an
//     element shared by two parents is written once with the /P the model has; items of /ParentTree the model does
//     not own are written back raw; the /IDTree as above.
//   - Bounds: one loop over the elements and one over the parent tree; the walk of /IDTree as above. No recursion.
//   - Threads: static and reentrant; writes into the builder only. Undo: none (a write is no command).
// Test rows (UnitTestsContentStructure, P51; the written document read back by PDFContentStructureModel::read and by
// the plain object functions): writeNewElement (/Type /StructElem /S /P /P <parent> /Pg, /K 0), writeTwoChildren
// (/K [0 1]), writeMcrChild, writeRemovedElement (the object null, the parent's /K without it), writeAssignedKey
// (/StructParents 7 in the page, /ParentTreeNextKey 8, the tree has the key 7), writeIdTreeAdded (sorted, /Names of
// the root for a small tree), writeIdTreeRemoved, writeIdTreeUnsorted (the unsorted tree of the document comes out
// sorted with all its entries), writeIdTreeUntouched (no identifier changed: the object of the tree byte-identical),
// writeIdTreeBroken (the error, nothing written), writeNewRoot (the catalog: /StructTreeRoot, /MarkInfo << /Marked
// true >>, /Version /1.4 for a document of 1.3, no /Version for one of 1.7), writeMarkInfoKept (/Suspects stays),
// writeUnknownKeysSurvive (/A, /C, /NS and a key /Xyz of a changed element), writeForeignParentTree, writeTwiceSame,
// writeUnloadedPagesUntouched (the content streams of the other pages byte-identical), writeTableAttributes.
// Mutations to name: the removed object left in place; /StructParents not written; the /IDTree written unsorted;
// /Marked not set; the foreign items of the parent tree dropped.

/// The result of writing the structure. Threads and ownership: a value owned by the caller.
struct PDFStructureTreeWriteResult
{
    bool isWritten = false;         ///< Something was written (false for an unmodified model: nothing is touched)
    std::vector<QString> errors;    ///< Translated; with an error nothing was written
};

/// Writes the changes of a structure model into the document being built.
///
/// - Only modified elements are written (/K, /P and the text keys; the other keys as they were
///   read); new elements become new objects.
/// - When an item of the parent tree changed, the whole /ParentTree is built again from the model
///   by PDFNumberTreeWriter, the foreign items included unchanged and the nulls of the arrays
///   kept at their indices; /ParentTreeNextKey is written.
/// - /RoleMap and /ClassMap are not changed.
/// - Stage E5 (contract 6 above): a removed element becomes the null object, a page with a new key
///   gets /StructParents, /IDTree is written again, when an identifier was added or removed, a
///   document without a structure tree gets its root, /MarkInfo and, when needed, /Version; the
///   namespace dictionary of PDF 2.0 is created and listed in /Namespaces, when an element needs it.
///
/// Threads and ownership: static and reentrant; writes into the builder only.
class PDF4QTLIBCORESHARED_EXPORT PDFStructureTreeWriter
{
public:
    PDFStructureTreeWriter() = delete;

    /// Writes the model. The version of the header of the document is not known to this overload:
    /// it is taken as 1.7 (PDFVersion::getFallback), so /Version /1.4 of the catalog is never written (/Version /2.0
    /// is, for an element of the standard structure namespace of PDF 2.0).
    /// \param builder Builder of the document, from which the model was read (with the changes
    ///        of the content already in it)
    /// \param model The model
    static PDFStructureTreeWriteResult write(PDFDocumentBuilder* builder, const PDFContentStructureModel& model);

    /// Writes the model.
    /// \param builder Builder of the document, from which the model was read (with the changes
    ///        of the content already in it)
    /// \param model The model
    /// \param headerVersion The version of the header of the document (PDFDocumentInfo::version;
    ///        a version, which is not valid, counts as lower than every version): when the writer
    ///        sets /Marked of /MarkInfo and the larger of this version and of /Version of the
    ///        catalog is lower than 1.4, the catalog gets /Version /1.4 (ISO 32000-2, 7.7.2); when an
    ///        element of the standard structure namespace of PDF 2.0 is written and it is lower than
    ///        2.0, /Version /2.0
    static PDFStructureTreeWriteResult write(PDFDocumentBuilder* builder, const PDFContentStructureModel& model, PDFVersion headerVersion);

    /// The checks of write without writing: the structure tree root of the catalog of the builder
    /// is the one of the model (a model, whose root the editor has made, needs a catalog without
    /// /StructTreeRoot), every modified element and every page with a new key is an object of the
    /// builder, and /IDTree can be read, when it must change.
    /// \returns the translated error, which write would give; empty, when write would write the
    ///          model (or write nothing: an empty or unmodified model)
    static QString check(const PDFDocumentBuilder* builder, const PDFContentStructureModel& model);
};

}   // namespace pdf

#endif // PDFSTRUCTURETREEWRITER_H
