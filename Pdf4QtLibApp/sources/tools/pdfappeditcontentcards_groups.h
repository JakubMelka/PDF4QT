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

#ifndef PDFAPPEDITCONTENTCARDS_GROUPS_H
#define PDFAPPEDITCONTENTCARDS_GROUPS_H

#include "pdfappglobal.h"
#include "pdfcontentgroups.h"
#include "pdfobject.h"

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading). Plan: zadani_gui.md 4.19 (the cards Shared
// content, Shading, Tiling pattern, the group rows of Transparency), 4.16 (the tool Shading); zadani.md KE.27, QE.16;
// the frames -form-xobject, -transparency-group, -shading, -tiling-pattern. Core: pdfcontentgroups.h (contracts 8, 9),
// pdfshadingwriter.h (contract 10), pdfcontentcommands_groups.h (contracts 10 command, 11).
//
// What this file registers:
//  - the service PDFAppEditContentServiceIds::PATTERNS: a PDFAppEditContentPatternService
//    (pdfappeditcontentcontext.h) - what the paint rows of package P41 ask; and the one background job of the owners
//    of the shared content (PDFContentSharedContent::collectOwners; QtConcurrent::run, canceled when retired).
//  - the card SHARED_CONTENT (a use of a form with more uses: the two radio buttons - "Edit all N uses" is the state,
//    choosing "Make this use unique" triggers FORM_MAKE_UNIQUE, one MakeFormUnique command -, Enter Group; a form
//    with one use: Enter Group only), the card SHADING (the type, the color space, the stops, Add stop, the two
//    Extend check boxes; each change one EditShading command), the card TILING_PATTERN with its Actions (the facts
//    of the pattern, "Used by N objects", Edit Pattern Cell).
//  - the rows Isolated group, Knockout group, Blending space of the card Transparency for a use of a transparency
//    group: ONE card row entry (PDFAppEditContentCardRowEntry of the card PDFAppEditContentCardIds::TRANSPARENCY,
//    registered by PDFAppEditContentRegistry::addCardRow) - its widget holds the three rows, its isShown says "the
//    selection is one use of a transparency group" (PDFContentTransparencyGroups::isGroup). The card Transparency of
//    stage E1 (pdfappeditcontentcards_appearance.cpp, a file of package P41 in this stage) puts such rows under its
//    row Blend mode and above its notes since the skeleton of this stage: this file changes nothing there.
//  - the actions FORM_MAKE_UNIQUE, MAKE_TRANSPARENCY_GROUP (a row of the context menu, PDFAppEditContentMenuIds::
//    GROUP_GROUPING after Make Clipping Group, and a button of the card Arrange beside Group).
//  - The handles of a shading are no mode (the owner's decision of 2026-12-05): the tool Select shows them on a plain
//    selection (pdfappeditcontenttools_shading.h); the card Shading is in pdfappeditcontentcards_shading.*.
//  - getUses keeps its answers while nothing they depend on changes (the service PATTERNS, R20-18).
//
// The classes are private to the .cpp.

/// The entries of this file for the registry: the service of the patterns, the cards of the forms, the groups, the
/// shadings and the tiling patterns, the tool Shading
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentGroupCards
{
public:
    PDFAppEditContentGroupCards() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The uses of a form XObject or of a pattern (PDFContentSharedContent::getUses) with the owners of the document
    /// the service PATTERNS of \p context has collected so far (contract 8, "The number of uses"); without that
    /// service the loaded containers only. The card Shared content, the card Tiling pattern, the tag of the bar of
    /// the isolation and the card Selection ask here; PDFAppEditContentPatternService::choicesChanged of the service
    /// tells, that an answer may have changed. GUI thread.
    static PDFContentSharedUses getUses(const PDFAppEditContentContext* context, PDFObjectReference object);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCARDS_GROUPS_H
