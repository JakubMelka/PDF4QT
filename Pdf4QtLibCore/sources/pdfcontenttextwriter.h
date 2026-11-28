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

#ifndef PDFCONTENTTEXTWRITER_H
#define PDFCONTENTTEXTWRITER_H

#include "pdfcontentnode.h"
#include "pdfcontenttext.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

#include <vector>

namespace pdf
{

// Edit Content, stage E2, package P21 (the core of the text). Plan: zadani_jadro.md 4.7, the
// paragraph of the rewriting (PDFContentTextWriter: the canonical rewriting of a changed
// TextObject), 4.4 (R-1: a text of the rendering modes 4 - 7 is rewritten in place without a
// wrap; R-3: the state at the end of the rewrite equals what the original leaked).

/// The canonical text object of a model: new operations and the nodes over them, which a command
/// puts in the place of the children of the TextObject node.
///
/// Threads and ownership: a plain value; it co-owns the states and fonts of its nodes.
struct PDFContentTextWriteResult
{
    /// A node of the new subtree. The spans of \p data index \p operations of the result (not the
    /// pool of a container): a command appends the operations to the pool and moves the spans by
    /// the index of the first one. Identifiers and the parent are not set (\p parent indexes
    /// \p nodes; -1 = a child of the text object).
    struct Node
    {
        PDFContentNode::Data data;
        PDFInteger parent = -1;
    };

    bool isSuccess = false;
    QString errorText;                              ///< Translated: why the text cannot be rewritten (a value, which cannot be written, a number, which is not finite)
    std::vector<PDFContentOperation> operations;    ///< Generated operations (PDFContentOperation::createGenerated / createCopy) in the order of writing
    PDFContentOperationSpan prefix;                 ///< BT
    PDFContentOperationSpan suffix;                 ///< ET
    std::vector<Node> nodes;                        ///< The children of the text object in the order of writing; a parent comes before its children, the children of a parent in their order
    QRectF boundingBox;                             ///< The union of the item quads in the default space of the container (PDFContentTextModel::getMatrix)
    size_t showCount = 0;                           ///< The show operators written (one per pair of a line and a run, a wrap boundary splits it)
};

/// Writes a changed text object canonically (zadani_jadro.md 4.7):
///  - BT; for each line Tm (the first line and a line, whose matrix is no translation of the
///    previous one in its space) or Td; state changes only where the state differs (each changed
///    property of the run by the operator of an override, a font by "/name size Tf"); one TJ per
///    pair (line, state run) - a change of the font inside of a line is a new Tf and a new TJ;
///    numbers in TJ for the spacers and for the difference between the position of an item and
///    the sum of the advances before it; the word spacing Tw applies only to the single-byte code
///    32, so a space of another code keeps its position by a number of TJ; ET.
///  - Hard and soft line ends (R9-4): a line after a hard line end (Enter: PDFContentTextModelItem::
///    isParagraphStart of its first item) is always begun by Tm, also when its matrix is a
///    translation; a line begun by the wrap (and every other line, whose matrix is a translation of
///    the line before) by Td. Both are laid out identically by every reader (9.4.2: Tm sets Tm and
///    Tlm, Td translates Tlm); the model builder (PDFContentTextModel::create) reads a line begun by
///    Tm as a line after a hard line end and every other one as a line, which the wrap may join to
///    the line before (PDFContentTextModel::wrapped). So the hard line ends survive Apply, a reload
///    of the page and undo / redo with no state outside of the content. A text, which this writer
///    did not write, keeps the rule of the wrap (a line, whose line before ends with a space,
///    continues the paragraph) for its lines begun by Td, TD, T*, ' and "; its lines begun by Tm
///    end their paragraph.
///  - Every item, which the model has not moved, is written at its position (the position by the
///    standard after a reading of the written content differs by at most 0.001 text space units).
///  - Behind the last show the properties, whose value differs from the state the original text
///    object left behind (its leak, R-3; the state at its beginning for a property it did not
///    leak), are set back to that value: the end state of the rewrite equals the original one.
///  - The marked content inside (PDFContentTextModel::getWraps) is written again around its items
///    (copies of its BDC / BMC, a generated EMC).
///  - A text of the rendering modes 4 - 7 is written in place without a wrap (R-1).
///  - A glyph without a font (PDFContentTextModelItem::isWithoutFont) is written as a TextShow node
///    with an empty override and a glyph item without a code: the stream writer refuses that node
///    with the error of the character, named by the text object, so the page is not written
///    (zadani_jadro.md 4.7, step 3; PDFContentWriteError).
///
/// The new nodes: StateRun nodes (the positioning operator as their generated operation, the
/// changed properties as their override), TextShow nodes (one generated TJ; textState, textItems
/// and the states of their run), MarkedContent nodes of the wraps, MarkedPoint copies. Their states
/// are those of their runs; the leak of each node is empty except the last state run.
///
/// Threads and ownership: static and reentrant; reads the immutable container and model only.
class PDF4QTLIBCORESHARED_EXPORT PDFContentTextWriter
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentTextWriter)

public:
    PDFContentTextWriter() = delete;

    /// Writes the model.
    /// Bound of the work: the items, runs and wraps of the model (each written once).
    /// \param container The container the model was read from (the source of the operations its
    ///        states refer to: the values of a run are made from its state and these operations)
    /// \param model The changed model of a TextObject of the container
    /// \returns a result with isSuccess false and errorText, when the text cannot be written
    static PDFContentTextWriteResult write(const PDFContentContainer& container, const PDFContentTextModel& model);

    /// The bytes of a result as the stream writer writes them for the new text object (the raw
    /// bytes of its operations in the order of writing, one operator a line; the overrides of the
    /// state runs written as their operators with the resource names of \p resources). For tests
    /// and the clipboard; a command writes nothing itself.
    /// \param resources The resources of the container (names are added for the fonts and the
    ///        ExtGState dictionaries of the overrides; nullptr: a copy is used)
    /// \returns empty with \p errorText, when a node cannot be written
    static QByteArray toBytes(const PDFContentTextWriteResult& result, PDFContentResources* resources, QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTTEXTWRITER_H
