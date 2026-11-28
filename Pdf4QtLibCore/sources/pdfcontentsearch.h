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

#ifndef PDFCONTENTSEARCH_H
#define PDFCONTENTSEARCH_H

#include "pdfcontentcommands.h"
#include "pdfcontentnode.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QPolygonF>
#include <QRectF>
#include <QString>

#include <utility>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFOperationControl;

// Edit Content, stage E2, package P23 (Find and Replace, clipboard). Plan: zadani_jadro.md 4.7,
// the paragraph of the search: PDFContentTextSearch over the text model of P21 (PDFContentTextModel):
// matches as glyph ranges and quads, case, whole words, across lines and neighboring objects;
// Replace All is one macro (of the caller: PDFContentUndoStack::beginMacro, PDFAppEditContentContext::
// beginMacro).

/// The options of a search
struct PDFContentTextSearchOptions
{
    bool isCaseSensitive = false;   ///< Match case: the characters compared as they are; else by simple case folding (QChar::toCaseFolded)
    bool isWholeWords = false;      ///< Whole words: the character in front of the match and the one behind it are no word characters (PDFContentTextSearch::isWordCharacter)

    bool operator==(const PDFContentTextSearchOptions&) const = default;
};

/// The part of a match inside of one text object
struct PDFContentTextSearchPart
{
    PDFContentNodeId textObject;        ///< The TextObject node
    qsizetype textStart = 0;            ///< The part in the text of the object (PDFContentTextModel::getText): the first UTF-16 code unit ...
    qsizetype textLength = 0;           ///< ... and the number of the code units
    QString text;                       ///< The text of the part (getText().mid(textStart, textLength)): a replacement checks it is still there
    size_t firstItem = 0;               ///< The items of the part at the time of the search (PDFContentTextModel positions) ...
    size_t itemCount = 0;               ///< ... their number (the glyphs and spacers from the first to the last character of the part)
    std::vector<QPolygonF> quads;       ///< The quads of the glyphs of the part (PDFContentTextModel::getItemQuad) in the default space of the container

    bool operator==(const PDFContentTextSearchPart&) const = default;
};

/// A match: one part per text object it covers, in the order of the content
struct PDFContentTextSearchMatch
{
    std::vector<PDFContentTextSearchPart> parts;
    QString text;                       ///< The matched text as the search sees it (a run of white space as one space, a line or an object break as one space)
    QRectF boundingRect;                ///< The box of the quads of all parts (default space of the container)

    // FX9, R11-4 (findInSession only; find leaves them empty)
    PDFContentContainerKey container;   ///< The container of the text objects of the parts: the searched one, or a form it uses (directly or through other forms)
    PDFContentNodeId formUse;           ///< A match inside of a form: the use of the outermost form (a FormUse node of the searched container), through which it is seen; not valid for a match of the searched container itself

    bool operator==(const PDFContentTextSearchMatch&) const = default;

    /// The match is inside of a form the searched container uses (findInSession)
    bool isInForm() const { return formUse.isValid(); }
};

/// The search of a text over the text model of the text objects of a container (zadani_jadro.md
/// 4.7) and the commands of a replacement.
///
/// The text, which is searched: the texts of the text objects (PDFContentTextModel::getText) in the
/// order of the content; a run of white space (also a line break and a spacer, which the model
/// writes as a space) is one space, and between two text objects there is one space - unless the
/// second one starts where the first one ended (the origin of its first item within a quarter of
/// the height of the last glyph of the first one from the end of that glyph: a word split into two
/// objects), then nothing. A run of white space of the query is one space too, so a match goes
/// across lines and neighboring objects. Matches do not overlap; they are found from the start.
///
/// Hostile input (zadani_overeni.md 6.2): the query is at most MAXIMUM_QUERY_LENGTH code units
/// (a longer query finds nothing); the results at most \p maximumMatches; the walk over the tree
/// visits each node once, iteratively, not deeper than PDFContentContainer::MAXIMUM_DEPTH + 2; the
/// matching is QString::indexOf from each found or rejected position, the cancellation is checked
/// before each step.
///
/// Threads and ownership: static and reentrant; it reads the immutable container only (the
/// models it builds are values) - any thread. The replacement functions read the session (its
/// thread).
class PDF4QTLIBCORESHARED_EXPORT PDFContentTextSearch
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentTextSearch)

public:
    PDFContentTextSearch() = delete;

    /// The longest query (code units) and the default maximum of the matches of one search
    static constexpr qsizetype MAXIMUM_QUERY_LENGTH = 1024;
    static constexpr size_t MAXIMUM_MATCHES = 100000;

    /// The text objects of the container in the order of the content (also inside of groups and
    /// marked content; not inside of forms - a form is another container)
    static std::vector<PDFContentNodeId> getTextObjects(const PDFContentContainer& container);

    /// Finds the query in the text objects \p textObjects of the container (in their order; an
    /// unknown node or another kind is skipped).
    /// \param maximumMatches At most so many matches (0 = MAXIMUM_MATCHES)
    /// \param control Cancellation (nullptr = none): the matches found until then are returned
    /// \param isTruncated Set (may be nullptr), when more matches would follow
    static std::vector<PDFContentTextSearchMatch> find(const PDFContentContainer& container,
                                                       const std::vector<PDFContentNodeId>& textObjects,
                                                       const QString& query,
                                                       const PDFContentTextSearchOptions& options,
                                                       size_t maximumMatches,
                                                       const PDFOperationControl* control,
                                                       bool* isTruncated);

    /// find over every text object of the container (getTextObjects)
    static std::vector<PDFContentTextSearchMatch> find(const PDFContentContainer& container,
                                                       const QString& query,
                                                       const PDFContentTextSearchOptions& options);

    /// A letter, a digit or a mark (the word of PDFContentTextModel::getWordAt)
    static bool isWordCharacter(char32_t codePoint);

    /// The parts of matches in the order, in which a replacement executes them: the parts of one text object
    /// from its last to its first (the commands read the positions of the text at the moment they are applied,
    /// so a replaced part never moves a part still to be replaced), the text objects in the order of the
    /// matches. Each part comes with the text it is replaced by: \p replacement for the first part of a
    /// match, an empty text (a deletion) for the other parts of a match over more objects.
    static std::vector<std::pair<PDFContentTextSearchPart, QString>> getReplacementOrder(const std::vector<PDFContentTextSearchMatch>& matches, const QString& replacement);

    /// The command, which replaces a part by \p text in the current model of its text object in the session
    /// (PDFContentTextCommands::createReplaceText of the items of the characters of the part, without a wrap:
    /// the line keeps its breaks, the rest of the line moves). The characters are found by the place of the
    /// part in the text of the object, which must still be the text of the part.
    /// \returns nullptr with \p errorText (translated, may be nullptr), when the text object is gone, its text
    ///          there differs (it was changed since the search) or the part has no item
    static PDFContentCommandPointer createReplaceCommand(const PDFContentEditSession* session,
                                                         const PDFContentContainerKey& container,
                                                         const PDFContentTextSearchPart& part,
                                                         const QString& text,
                                                         QString* errorText);

    // ---- FX9 (stage E2, review R11) ----

    /// The limits of findInSession (zadani_overeni.md 6.2): forms inside of forms deeper than
    /// MAXIMUM_FORM_DEPTH levels and the uses of forms behind the first MAXIMUM_FORM_USES of one
    /// search are not searched
    static constexpr int MAXIMUM_FORM_DEPTH = 16;
    static constexpr size_t MAXIMUM_FORM_USES = 1000;

    /// R11-4: the search of a container of a session together with the forms it uses, directly or
    /// through other forms - what the user sees on the page. The text objects of each container are
    /// searched as find does (the text joined inside of one container only: the text of a form is
    /// no neighbor of the text around its use); a text object or a form use hidden in the editor
    /// (PDFContentEditSession::isNodeHidden, also by an ancestor) is not searched.
    ///  - The matches of a form are given at each use of it (a form used twice counts twice), in the
    ///    order of the content: a match of a form stands where its use stands. Their quads and box
    ///    are mapped into the default space of the searched container by the matrix of each use
    ///    (/Matrix of the form x the override and the current transformation matrix of the use, as
    ///    the canvas draws it); PDFContentTextSearchMatch::container names the form,
    ///    PDFContentTextSearchMatch::formUse the use in the searched container.
    ///  - The walk: each container is searched once for the whole walk (one map key -> its
    ///    matches; a form used many times costs one search), a form already on the path of the walk
    ///    is not entered again (a form, which contains itself), at most MAXIMUM_FORM_DEPTH levels and
    ///    MAXIMUM_FORM_USES uses of forms are followed. A form, whose container the session has not
    ///    loaded, is not searched and is given in \p missingForms (each once; may be nullptr): the
    ///    caller requests it and searches again when it is there.
    /// \param maximumMatches At most so many matches together (0 = MAXIMUM_MATCHES)
    /// \param isTruncated Set (may be nullptr), when more matches would follow
    static std::vector<PDFContentTextSearchMatch> findInSession(const PDFContentEditSession* session,
                                                                const PDFContentContainerKey& key,
                                                                const QString& query,
                                                                const PDFContentTextSearchOptions& options,
                                                                size_t maximumMatches,
                                                                std::vector<PDFContentContainerKey>* missingForms,
                                                                bool* isTruncated);

    /// R11-9: one command, which replaces every given part of one text object, each by its text
    /// (PDFContentTextCommands::createReplaceTextParts - the model is built once). The parts are
    /// checked as createReplaceCommand checks one; a part, whose text is not there any more, is left
    /// out (\p isIncluded, may be nullptr, gets one flag per part).
    /// \param parts The parts of one text object (PDFContentTextSearchPart::textObject) with their
    ///        texts, as getReplacementOrder gives them; they do not overlap
    /// \returns nullptr with \p errorText (translated, may be nullptr), when the text object is gone,
    ///          the parts are of more objects or no part is left
    static PDFContentCommandPointer createReplaceCommand(const PDFContentEditSession* session,
                                                         const PDFContentContainerKey& container,
                                                         const std::vector<std::pair<PDFContentTextSearchPart, QString>>& parts,
                                                         std::vector<bool>* isIncluded,
                                                         QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTSEARCH_H
