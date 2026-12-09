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

#ifndef PDFNAMETREEWRITER_H
#define PDFNAMETREEWRITER_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QByteArray>

#include <map>

namespace pdf
{
class PDFDocumentBuilder;

// Edit Content, stage E5, package P51 (the skeleton K5 wrote the declaration and a body, which writes a valid tree of
// one node). Plan: zadani_jadro.md 4.12 (writing: /IDTree); zadani.md 11.2 (new code - the core had no writer of a
// name tree, pdfnametreeloader.h reads only).
//
// The contract (ISO 32000-2:2017, 7.9.6, Table 36):
//   - the keys are strings, written as string objects with the bytes of the map key unchanged (no encoding: the key
//     of /IDTree is the byte string of /ID of the element, 14.7.2, Table 354, Table 355);
//   - the keys are "sorted in lexical order" by their BYTES, compared as unsigned values, a shorter key before a longer
//     one with the same beginning - this is the order of std::map<QByteArray, ...> (QByteArray compares by memcmp
//     and then by the length), so the map is written in its own order;
//   - the shape of the tree is the one of PDFNumberTreeWriter: the leaves are filled one after the other with
//     KEYS_PER_LEAF keys, the nodes of a level are grouped by KIDS_PER_NODE, until at most KIDS_PER_NODE are left -
//     the kids of the root; every leaf at the same depth; a tree of at most KEYS_PER_LEAF keys is the root alone with
//     /Names; /Limits (the least and the greatest key of the leaves under the node) in every node except the root
//     (Table 36, Limits: "Required for intermediate and leaf nodes; not permitted in root nodes");
//   - the values are written as they are (a direct object or a reference); a null value is written as null (the node
//     is set, not added - PDFDocumentBuilder::addObject removes the null entries of a dictionary);
//   - an empty map gives a root with an empty /Names array (a valid tree; the caller decides, whether it removes the
//     key of the tree instead).
// THE SKELETON writes the root alone with /Names for any number of keys (valid by Table 36: the root may hold
// /Names, no limit of its length is given); P51 writes the balanced shape above and its rows (the row "one node" of
// K5 stays true for a map of at most KEYS_PER_LEAF keys).
//
// Bounds: none of its own - the number of keys is the size of the map of the caller (the /IDTree of a model has at
// most as many entries as the model has elements). Threads and ownership: static and reentrant; the nodes
// are added to the builder as indirect objects, the root is returned.

/// Writes a name tree (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFNameTreeWriter
{
public:
    PDFNameTreeWriter() = delete;

    static constexpr size_t KEYS_PER_LEAF = 64;
    static constexpr size_t KIDS_PER_NODE = 64;

    /// Writes a name tree.
    /// \param builder Builder of the document (may be nullptr: the root then holds all keys)
    /// \param items Key -> value (a direct object or a reference; written as it is)
    /// \returns the root dictionary (a direct object: the caller stores it or adds it as an object)
    static PDFObject write(PDFDocumentBuilder* builder, const std::map<QByteArray, PDFObject>& items);
};

}   // namespace pdf

#endif // PDFNAMETREEWRITER_H
