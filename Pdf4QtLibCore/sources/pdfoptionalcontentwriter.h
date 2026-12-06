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

#ifndef PDFOPTIONALCONTENTWRITER_H
#define PDFOPTIONALCONTENTWRITER_H

#include "pdfcontentlayers.h"
#include "pdfglobal.h"
#include "pdfobject.h"

#include <QCoreApplication>
#include <QString>

#include <map>

namespace pdf
{
class PDFContentEditSession;

// Edit Content, stage E4, package P42 (layers). Plan: zadani_jadro.md 4.11, 4.14 (the order of the write); zadani.md
// KE.10. The declarations and the comments are the contract of the package; the bodies are in
// pdfoptionalcontentwriter.cpp.
//
// =====================================================================================================================
// CONTRACT 7 - THE WRITER OF /OCProperties
// =====================================================================================================================
//
// The writer writes no file and has no step in PDFContentDocumentWriter: it COMPUTES the objects of the document,
// which a change of the layers model replaces (PDFOptionalContentWriter::write: the model before, the model after ->
// reference -> object), and the layer command gives each to PDFContentCommandWork::replaceObject. The objects are
// read as the session sees them (PDFContentEditSession::getObject: the replacements of the earlier commands first), so
// the commands of a session compose. It runs in the thread of the session; the work is proportional to the size of
// /OCProperties (and for a deleted group to the objects of its usage), never to the document.
//
// The rule of every change: a dictionary is never written anew - its changed keys are set, every other key (known or
// not) keeps its value as the object it is, in the order of the keys (PDFDictionary; "byte for byte" means: the same
// PDFObject values, which the document writer writes as before). Only a dictionary or a stream can be replaced
// (PDFContentCommandWork::replaceObject: a dictionary by a dictionary). So:
//   - a changed dictionary, which is an indirect object, is replaced at its reference; a changed direct dictionary
//     changes the nearest indirect dictionary, which holds it (for /OCProperties and /D: the catalog, or the object
//     of /OCProperties);
//   - a changed ARRAY, which is an indirect object (/OCGs 7 0 R), is never replaced: the key gets the new array as a
//     direct value (the old array object stays in the file unused).
//
// The keys (ISO 32000-2, 8.11.4.2 the optional content properties dictionary, 8.11.4.3 the configuration dictionary,
// 8.11.4.4 the usage application dictionary, 8.11.2.1 the group dictionary; the numbers of the tables are not given
// here - the clauses are those of the standard, the same content is in PDF 1.7, Tables 4.45, 4.48 - 4.53):
//
//   A new layer G (a new object of the session << /Type /OCG /Name (name) >>; PDFOptionalContentWriter::createGroup)
//     /OCProperties /OCGs      G appended (the array created, when the key is missing).
//     /D /Order                G appended at the end of the top level (the array created as [G], when missing: a group,
//                              which /Order does not name, is not presented by a viewer).
//     /D /ON                   G appended (the array created, when missing) - see "The initial state".
//     Nothing else: no /Intent (the default /View), no /Usage, no /Name or /Creator of /D.
//   The first layer of a document without /OCProperties
//     catalog /OCProperties    << /OCGs [G] /D << /Order [G] /ON [G] >> >> as a direct dictionary of the catalog.
//     The catalog is a replaced object then (also when /OCProperties is a direct dictionary of the catalog; when it
//     is an indirect object, only that object is replaced).
//   The version (optional content is PDF 1.5; /Locked is PDF 1.6): PDFDocumentWriter writes the header from
//     PDFDocumentInfo::version and raises it only for an encryption, so the writer sets /Version of the catalog
//     (ISO 32000-2, 7.7.2) to /1.5 - to /1.6, when the change sets /Locked -, when the version of the document (the
//     larger of the header and of /Version of the catalog) is lower; a higher version is never lowered.
//   The name
//     G /Name                  the text string (PDFDocEncoding, when every character has a code there, else UTF-16BE
//                              with the byte order mark - as PDFDocumentBuilder writes a text string).
//   The initial state (isOn)
//     /D /ON, /D /OFF          G is removed from both arrays and appended to /ON (on) or to /OFF (off); an array, which
//                              is missing, is created only for the one G goes to; an emptied array stays as [].
//     /D /BaseState            NEVER written and never changed. With /BaseState /OFF or /Unchanged a group is what its
//                              explicit mention says, so EVERY group the writer touches for its state (a new one, one
//                              with a changed state) is listed in exactly one of /ON and /OFF afterwards; the groups
//                              the user did not touch keep their meaning under the existing /BaseState.
//   The print and the export state (PDFContentLayerUsageState)
//     G /Usage /Print          On / Off: /Usage (created as a direct dictionary, when missing; an indirect usage
//                              dictionary is replaced at its reference and G is not) gets /Print << ... /PrintState
//                              /ON | /OFF >> - an existing /Print dictionary keeps its other keys (/Subtype). Unset:
//                              the key /PrintState is removed from /Print; a /Print dictionary left empty is removed;
//                              /Usage left empty stays as << >>.
//     G /Usage /Export         the same with /ExportState.
//     /D /AS                   On / Off only: G must be in /OCGs of a usage application dictionary with /Event /Print
//                              (/Export), whose /Category contains /Print (/Export). When one of the existing
//                              dictionaries of /AS is such, G is appended to /OCGs of the FIRST such dictionary (not
//                              when any such dictionary has it already); else << /Event /Print /OCGs [G] /Category
//                              [/Print] >> is appended to /AS (the array created, when missing). All three keys are
//                              written: /Event and /Category are required, a dictionary without /OCGs applies to
//                              nothing. Existing dictionaries are never removed, reordered or merged, and G is not
//                              removed from one, when the state returns to Unset (without /PrintState the entry has no
//                              effect on G).
//   The lock
//     /D /Locked               G appended or removed (the array created, when missing; an emptied array stays as []).
//   The order
//     /D /Order                written anew from the tree of the model ONLY when the tree differs from the tree of
//                              the model before (a move, a new layer, a deleted layer): Layer -> the reference, followed
//                              by an array of its children, when it has any; Label -> [ (label) children ]; List ->
//                              [ children ]; Other -> the object as it was. The top-level array is written where it was
//                              (a direct value, or - an indirect array - as a direct value of /D); nested arrays are
//                              direct. A tree, which is equal, leaves the key untouched.
//   A deleted layer G (contract 6 in pdfcontentcommands_layers.h says why)
//     the object G             replaced by << /Type /OCMD >> (PDFOptionalContentWriter::createNeutralMembership): a
//                              membership dictionary without /OCGs has no effect on the visibility (ISO 32000-2,
//                              8.11.2.2), so every /Properties entry and every /OC, which names G, stays valid and its
//                              content is always visible.
//     /OCProperties /OCGs      G removed.
//     /D and every dictionary of /Configs: /ON, /OFF, /Locked - G removed; /Order - G removed with the rule of the
//                              model (its children take its place; a label left alone stays; an emptied array without
//                              a label is removed from its parent) - for /Configs on the raw arrays, to the depth
//                              PDFContentLayersModel::MAXIMUM_ORDER_DEPTH (deeper: the command is refused). An
//                              indirect array met a second time (shared by two places, a cycle) is kept as it is -
//                              in /D a Kind::Other item of the model, in /Configs the second mention: when it names G
//                              (ISO 32000-2, 8.11.4.3, Table 99), the command is refused (fix wave E4, R22-9);
//                              /RBGroups - G removed from each inner array, an emptied inner array removed; /AS - G
//                              removed from /OCGs of each dictionary (a dictionary with an emptied /OCGs stays).
//     the objects of PDFContentLayerUsage::Uses::cleanedObjects and every new object of the session (R22-8): in every
//                              membership dictionary (/Type /OCMD) inside -
//                              /OCGs without G (a single reference G: the key removed; an array left empty: the key
//                              removed - the membership then has no effect, as with a deleted object); in every
//                              SetOCGState action (/S /SetOCGState, ISO 32000-2, 12.6.4.13) inside - /State without G,
//                              and a state name (/ON, /OFF, /Toggle), which is followed by no group any more, removed
//                              too; an emptied /State stays as [] (the action does nothing; it is not taken out of
//                              its /Next chain).
//
// Failures (translated): "The optional content of the document cannot be changed: %1." with the reason - /OCProperties
// or /D is no dictionary; the catalog cannot be replaced; a /Configs /Order is too deep; G in an /Order array used more
// than once (above); and what replaceObject refuses (its own texts).
//   deleteOrderShared       (R22-9) /Order [6 0 R 6 0 R] with 6 0 obj [(L) A]; /Order 5 0 R, 5 0 obj [A 5 0 R]; /Configs
//                           order [9 0 R 9 0 R] with 9 0 obj [(Label) A]: deleting A is refused, B is deleted; /Configs
//                           /Order [A 9 0 R] with 9 0 obj [(Label) A]: [[(Label)]].
//   deleteNewObjectCleaned  (R22-8) a new object of the session with a direct OCMD /OCGs [A B]: /OCGs [B]; undo.
//   deleteDirectMembershipWritten (R22-6) the WRITTEN page / form carries the cleaned direct OCMD of its /Resources.
//
// Test rows (UnitTestsContentLayers; the replaced objects compared key by key with the expected dictionaries; "the
// rest" means every other key is the same object as before):
//   firstLayer              a document without /OCProperties, a new layer "Notes": the catalog is replaced and has
//                           /OCProperties << /OCGs [G] /D << /Order [G] /ON [G] >> >> with G the provisional reference;
//                           the group object is << /Type /OCG /Name (Notes) >>; a document of the version 1.4 gets
//                           /Version /1.5, one of 1.7 gets no /Version.
//   newLayerIndirect        /OCProperties 9 0 R with /OCGs 7 0 R (an array object) and /D 8 0 R: 9 0 obj is replaced
//                           with /OCGs as a direct array [old items, G]; 8 0 obj is replaced with /Order and /ON
//                           completed; 7 0 obj and the catalog are not replaced.
//   newLayerBaseStateOff    /D << /BaseState /OFF /ON [A] >>: afterwards /BaseState /OFF and /ON [A G]; A and every
//                           other group mean what they meant.
//   stateOff                A in /ON, set off: /ON [] and /OFF [A]; /BaseState absent stays absent. With /BaseState
//                           /Unchanged and A in neither: /OFF [A] is created, /ON is not.
//   stateOn                 A in /OFF [A B], set on: /OFF [B], /ON [... A].
//   unknownKeysSurvive      /D << /Name (Default) /Creator (X) /ListMode /VisiblePages /Foo << /Bar 1 >> ... >> and a
//                           group << /Type /OCG /Name (A) /GTS_Metadata 5 0 R >>: after a rename, a state change and
//                           a new layer every one of these keys is there with the same value.
//   rename                  A renamed to "Ätherisch": /Name is the PDFDocEncoding string; to a name with a character
//                           outside of PDFDocEncoding (U+010D): the UTF-16BE string FE FF ...; the rest of A unchanged.
//   printStateNew           A without /Usage, print state Off: A /Usage << /Print << /PrintState /OFF >> >>; /D /AS
//                           [<< /Event /Print /OCGs [A] /Category [/Print] >>].
//   printStateCompleted     /D /AS [<< /Event /View /OCGs [B] /Category [/Zoom] >> << /Event /Print /OCGs [B]
//                           /Category [/Print /Language] >>], print state On for A: the second dictionary has /OCGs
//                           [B A], the first is unchanged, no dictionary is added.
//   printStateOtherCategory /D /AS [<< /Event /Print /OCGs [A] /Category [/Language] >>]: a new dictionary is appended
//                           (the existing one does not consult /Print).
//   printStateUnset         back to Unset: /PrintState is gone, a /Print << /Subtype /Trapped /PrintState /ON >> keeps
//                           /Subtype, /AS is unchanged.
//   exportState             as printStateNew with /Export, /ExportState.
//   usageIndirect           A /Usage 12 0 R: 12 0 obj is replaced, A is not.
//   locked                  lock A: /D /Locked [A] and /Version /1.6 for a document of 1.5; unlock: /Locked [].
//   orderUntouched          a rename and a state change leave /Order the same object (an indirect /Order 5 0 R stays
//                           that reference).
//   orderMoved              pdfcontentlayers.h, the row move: the written arrays are those of the row.
//   deletedGroup            /OCGs [A B], /D << /ON [A] /OFF [B] /Locked [A] /Order [A [B] (x)] /RBGroups [[A B] [A]]
//                           /AS [<< /Event /Print /OCGs [A B] /Category [/Print] >>] >>, /Configs [<< /ON [A] /Order
//                           [[(L) A]] >>], delete A: /OCGs [B]; /ON []; /OFF [B]; /Locked []; /Order [B (x)];
//                           /RBGroups [[B]]; /AS [<< ... /OCGs [B] ... >>]; /Configs [<< /ON [] /Order [[(L)]] >>];
//                           the object A is << /Type /OCMD >>.
//   deletedMembership       << /Type /OCMD /OCGs [A B] /P /AllOn >> -> /OCGs [B], /P kept; << /Type /OCMD /OCGs A >>
//                           -> << /Type /OCMD >>; /OCGs 20 0 R (an array object [A]) -> the key removed.
//   deletedAction           << /S /SetOCGState /State [/OFF A B /Toggle A /ON C] >> -> /State [/OFF B /ON C];
//                           /State [/ON A] -> /State [].
//   composes                two commands in one session (a new layer, then its rename): the second reads the objects
//                           of the first; after undo of both no object is replaced.
// Mutations to name: /BaseState written; the group not removed from the other of /ON and /OFF; the /AS dictionary
// without /Category; G added to an /AS dictionary of another category; an unknown key dropped (the dictionary written
// anew); /Order rewritten by a rename; the state name of /State left without a group; the group object not replaced.

/// Computes the objects of the document a change of the layers replaces (see the head of this file). Static; the
/// thread of the session.
class PDF4QTLIBCORESHARED_EXPORT PDFOptionalContentWriter
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFOptionalContentWriter)

public:
    PDFOptionalContentWriter() = delete;

    /// The dictionary of a new group: << /Type /OCG /Name (name) >>
    static PDFObject createGroup(const QString& name);

    /// The dictionary, which stands at the reference of a deleted group: << /Type /OCMD >>
    static PDFObject createNeutralMembership();

    /// The objects, which differ between two models of the layers: the new layers, the changed properties, the order
    /// and the deleted layers without their uses outside of /OCProperties (writeDeletedUses).
    /// \param session The session (the objects are read through it)
    /// \param before The model before the change
    /// \param after The model after the change (made from \p before by its functions with...)
    /// \param replacedObjects The objects to replace are added, by their references
    /// \param errorText Translated reason of a failure
    /// \returns false with \p errorText; \p replacedObjects is not to be used then
    static bool write(const PDFContentEditSession* session,
                      const PDFContentLayersModel& before,
                      const PDFContentLayersModel& after,
                      std::map<PDFObjectReference, PDFObject>* replacedObjects,
                      QString* errorText);

    /// The objects of the uses of a deleted group outside of /OCProperties (the membership dictionaries and the
    /// SetOCGState actions of PDFContentLayerUsage::Uses::cleanedObjects), cleaned. An object, which \p replacedObjects
    /// has already, is cleaned further (two layers deleted by one command are not a case of this stage, a second
    /// command reads the objects of the first through the session). Every new object of the session (numbers 1 ...
    /// PDFContentEditSession::getNextNewObjectNumber, as the session sees it) is cleaned the same way: the flat pass
    /// reads the document only (fix wave E4, R22-8).
    /// \param session The session
    /// \param group The deleted group
    /// \param usage The usage of the document (complete, of the current revision of the replaced objects)
    /// \param replacedObjects The objects to replace are added
    /// \param errorText Translated reason of a failure
    static bool writeDeletedUses(const PDFContentEditSession* session,
                                 PDFObjectReference group,
                                 const PDFContentLayerUsage& usage,
                                 std::map<PDFObjectReference, PDFObject>* replacedObjects,
                                 QString* errorText);
};

}   // namespace pdf

#endif // PDFOPTIONALCONTENTWRITER_H
