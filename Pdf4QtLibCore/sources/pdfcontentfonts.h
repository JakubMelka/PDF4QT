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

#ifndef PDFCONTENTFONTS_H
#define PDFCONTENTFONTS_H

#include "pdfcontentnode.h"
#include "pdffont.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFDocument;
struct PDFContentEmbeddedFontVersion;

// Edit Content, stage E2, package P21 (the core of the text). Plan: zadani_jadro.md 4.7 (the
// fallback fonts: PDFContentFontProvider, an extension of PDFEditorFallbackFontManager, one
// provider per session and per run, fonts shared between pages as indirect objects, fsType
// of the system font, a glyph, which no font has, is reported, never made empty), zadani.md QE.1
// (new and fallback text is an embedded subset of a TrueType font, else a Type 3 font - contract 3
// below), zadani_overeni.md S-68.

// =====================================================================================================================
// CONTRACT 3 (stage E7, package P71b) - the provider, the session and undo with embedded TrueType fonts
// =====================================================================================================================
//
// The font objects are contract 2 and the write is contract 4 (pdfcontentfontembedding.h), the subset of the font
// program contract 1 (pdftruetypesubsetter.h). The declarations added for this contract are at the end of the class
// ("additions of stage E7") and the member PDFContentFallbackGlyph::isEmbedded; NO EXISTING DECLARATION CHANGES.
//
// TWO KINDS OF FALLBACK FONTS. The provider gives a character of a request either a glyph of a TYPE 3 font (as
// before: the codes FIRST_CODE ... LAST_CODE, one byte, everything this header says below) or a glyph of an EMBEDDED
// font (contract 2: a CID 1 ... MAXIMUM_EMBEDDED_CODES, two bytes). Which one, is decided by the FACE the glyph comes
// from, once per face and request:
//   - the SOURCES of a request, asked in this order as before: its own system font (the substitute), then the fonts
//     of the cascade; a source, which is no system font or whose fsType forbids embedding or subsetting, is skipped
//     as before; the first source, which has the glyph of the code point (one glyph, not the glyph 0), writes it.
//   - a source is EMBEDDABLE, when PDFContentFontEmbedding::createFace accepts its tables (QRawFont::fontTable for
//     PDFTrueTypeSubsetter::getTableTags) and, for the substitute, the style is not synthesized - by the flags,
//     PDFContentFontEmbedding::isStyleSynthesized(QRawFont::weight(), QRawFont::style() != QFont::StyleNormal, the
//     info of the face), and by the geometry, PDFContentFontEmbedding::isShapeDifferent of one glyph (contract 2,
//     "the synthesized style"). Decided once per request and source; the fonts of the cascade are asked for with the
//     regular style, so no style is synthesized for them.
//   - a character of an embeddable source goes to the embedded fonts OF THAT SOURCE in the request (each source has
//     its own: one font program is one face); a character of another source goes to the Type 3 fonts of the request,
//     shared by its sources as before. A request, whose substitute is embeddable and has every character typed, has
//     no Type 3 font at all.
//   - a source stops being embeddable for good, when a version of its font cannot be made (PDFTrueTypeSubsetter::
//     createSubset refuses its glyphs - contract 2, point 5 -, or the library cannot read the font made: such a version
//     is not stored, its objects leave the session): the characters of that call, which were new in its font, are
//     given to the Type 3 fonts of their source in the same call and leave the embedded fonts; the characters it wrote
//     before keep their CIDs and the version they were written with, when the session keeps that version - else they
//     are given to the Type 3 fonts in that call too. Also, when a face is read again (below) and differs, or would be
//     one more than MAXIMUM_EMBEDDED_FACES.
//   Every refusal means "this face stays Type 3" or "the next font is asked" - never an error of a command.
//
// AN EMBEDDED FONT LIVES IN A SESSION AS A TYPE 3 FONT DOES: as VERSIONS. A font is a face and its characters in the
// order of their first use (PDFContentEmbeddedFont); a version is the six new objects of the session
// PDFContentFontEmbedding::createObjects makes for all CIDs of the font so far, added in this order: fontFile,
// cidToGidMap, toUnicode, descriptor, descendant, font (the references are the next six object numbers of the
// session, PDFContentEditSession::getNextNewObjectNumber; the provider compares each reference addNewObject returns
// with the planned one). The reference of a version is the reference of its FONT object - the object with the largest
// number of the six; PDFContentFallbackGlyph::font, the Font entry of the resources and Tf name it.
//   HOW A VERSION IS TIED TO ITS FONT (both kinds). The provider keeps a version by its reference and each font the
//   list of its versions. The session gives the numbers of the objects of a refused command again, so a reference
//   could name a version of another font later. THE DEFENSE is one rule: the provider forgets each version, whose
//   objects the session does not have any more, with its place in the list of its font (eraseDeadVersions; such
//   objects never come back: an object enters the session only by addNewObject, and a number is given again only to
//   another object) - for a refused command AT ONCE: PDFContentEditSession::execute calls forgetDroppedVersions right
//   after it gives the numbers back, before any number is given again and before any emit; for the objects of undone
//   steps, which a push drops (their numbers are never given again), at the start of the next encode. A version only
//   pending by the undo position stays (Redo takes it back). So no reader by reference (isFallbackFont, getFont,
//   getRequest, getGlyphPath, isEmbeddedFont, getLatestFont) ever finds a dropped version at a number given again.
//   Two checks stay behind the rule and cannot fire while it holds (every store is inside encode, after its erase,
//   and one call never gives a number twice): (2) a version stored at a reference, which the provider still has,
//   first takes the old entry out of the list of its font (storeVersion); (3) a reader of the list of a font
//   (getCompleteVersion, getLatestFont) takes only a version of the same kind, family and index of the font
//   (isVersionOf). A version of one font is never taken for a version of another one.
//   - A call of encode gives each font it extends ONE new version, whatever the number of its new characters; a
//     font it only reads keeps its newest version, when the session still has it and it has every character of the
//     font - else it gets a new version with the same CIDs (as before: an object of a refused or a dropped command is
//     gone and such a version is never given again; a version made at a position of the undo stack, which is undone
//     now, counts as gone - the rule isPending of pdfcontentfonts.cpp for both kinds; a command merged into the step
//     before it counts as undone while a later step is undone, which only makes one more version).
//   - An older version stays valid: a text written with it names it until its next change (the commands move the
//     runs of a text to the newest version, getLatestFont - unchanged).
//   - The object the session holds is a complete font AT EVERY MOMENT: the canvas, a copy to the clipboard and a write
//     never see a font half made.
//   - PDFContentFallbackGlyph::fontPointer of a version is PDFFont::createFont of PDFContentFontEmbedding::
//     createDirectFontObject of its six objects (the identifier "PDF4QT-fallback-<number>-<generation>" as before); an
//     embedded version, whose font cannot be read, is not stored (its six objects are removed, the source is not
//     embeddable any more, the characters go to the Type 3 fonts - above); a Type 3 version, whose font cannot be
//     read, is not given (the character is not encoded - as before).
//
// WHAT A KEY PRESS COSTS. Every call: one look at the versions and at the embedded fonts the provider keeps (a version
// found dead is forgotten, a font left without a version lets its face go).
// A character the font has: a lookup. A character new in an embedded font: one createSubset over the glyphs of the
// font so far, three compressions and one PDFFont::createFont - proportional to the size of the subset, never to the
// size of the face. Measured with Liberation Sans 2.1 - 2.9 ms; the program of a font of 256 Latin characters is tens
// of kilobytes. For a CJK face (a review computed it from Microsoft YaHei: a glyph of 616 bytes on average, hinting
// tables of 4.3 KB) the program of 256 characters is about 160 KB and the time about four times that of Latin. The
// program of one version is bounded by PDFTrueTypeSubsetter::MAXIMUM_SUBSET_SIZE (4 MiB) - a font, whose glyphs are
// larger, is refused and stays Type 3.
// WHAT STAYS IN MEMORY. THE FACES: the tables of a face are read, when a source is first asked whether it is embeddable
// (isEmbeddable, or the first character the source would write - never when the cascade is loaded); the ANSWER is
// kept by the key of the face, the TABLES only while somebody holds the face: an embedded font of the session, which
// has a version the session has (or got CIDs in the running call), or a snapshot, which holds a value of a font of the
// time it had one. When the last version of a font is forgotten (above), the font gets a NEW value with the same CIDs
// and without the face - a value is immutable, so a snapshot or a version of a snapshot keeps its value with the whole
// face; the face is read again at the first character of a source, whose face nobody holds, and when a font without a
// version gets its next one (getSourceFace, the same key: a face read again with another key than at the decision, or
// refused, is not embeddable from then on; a CID never changes - the font keeps its CIDs). So a user, who tries many
// families in the card - for a new text, or applied to a selected text and undone -, holds the tables of the faces
// only, which a text uses (the face of a step undone until the push over it and the next call). A face is shared by
// every request and every font of the cascade, whose raw font has the same "head" and "maxp" tables (the key of the
// face: QRawFont::fontTable of the two, 86 bytes of a valid font - "head" carries the checksum of the whole file, so
// two files do not share it in practice; a font, which copies both tables of another font on purpose, gets the glyphs
// of that font and nothing worse, the subsetter checks every glyph index against the tables it is given). At most
// MAXIMUM_EMBEDDED_FACES faces are in use by the embedded fonts of the session; a source, whose face would be one
// more at a character, is not embeddable from then on (its characters are Type 3 as before the stage); isEmbeddable
// answers false, while the faces in use are at the limit and the face of the request is none of them, WITHOUT keeping
// that answer and without reading the tables (a face in use is let go with the last version of its fonts). A face the
// embedding refuses is remembered as refused by the same key and holds no tables.
// THE VERSIONS: per version six objects with the program of the font so far: at most MAXIMUM_EMBEDDED_CODES + 1
// glyphs and their components, and the hinting tables (each at most PDFTrueTypeSubsetter::
// MAXIMUM_HINTING_TABLE_SIZE); the provider keeps the decoded program of each version too (PDFFont::createFont). A
// font gets a version per call, which gives it new characters, and one more, when its newest version was dropped or
// is pending (the same CIDs); a version, whose objects the session has dropped, is forgotten - a refused command's at
// once, an undone step's pushed over (or a merged command's) by the next call. A request has at most
// MAXIMUM_FONTS_OF_REQUEST fonts of both kinds together; a font, which is full, is followed by a new font of the same
// source. So a long text costs memory by its DIFFERENT characters, not by its length - but with their square: the k-th new character of a font
// makes a program of k glyphs, which the session keeps while an undo step names it; for k up to 256 about k^2 / 2
// glyphs in all. With the CJK numbers above (the compressed objects and the decoded program): about 35 MB per 256
// different characters, a text of 2 000 different characters about 270 MB; the versions an undo step names are given
// back only when the tool closes. The owner accepted this design (no budget of bytes per session in this stage).
//
// UNDO, REDO, A REFUSED AND A DROPPED COMMAND - as for the Type 3 fonts, nothing is new: the provider is no part of
// undo. Undo takes back the command; the six objects of its version stay in the session until the session drops them
// (the objects of a refused command at once; those of an undone command, when a new command is pushed over it) and
// the provider forgets such a version - a refused command's at once (forgetDroppedVersions), the other at its next
// encode ("how a version is tied to its font"). Redo replays the stored difference of the command, whose runs name
// the version it made - the session still has it, and the provider has not forgotten it (pending is not dropped). A
// CID given to a code point is never taken back and never given to another one, whatever is undone: a character
// typed, undone and typed again has its old CID in a new version.
//
// THE EXISTING FUNCTIONS WITH AN EMBEDDED FONT:
//   encode           the result of a character of an embedded font: isEncoded, isEmbedded, font (the newest version),
//                    fontPointer, code = the CID as TWO bytes (the high-order one first), width = getWidth x 0.001
//                    (contract 2). The order of the results, hasGlyph, the limits of a call: unchanged.
//   isFallbackFont   true for a version of either kind made by this provider and not forgotten (forgotten: a version
//                    of a refused command at the refusal; of an undone step pushed over at the next encode - nothing
//                    names it any more and its numbers are never given again).
//   getLatestFont    as before, for both kinds: the newest version of the same font, which the session still has.
//   getEmbeddedFonts every embedded version, whose six objects the session has - WHATEVER THE UNDO POSITION SAYS: a
//                    version made by a command merged into the step before it counts as pending while a later step
//                    is undone, but the content names it, and the write must reduce it (contract 4).
//   getFont          the font of a version of either kind.
//   getGlyphPath     for a version of an embedded font and a code, which is a CID 1 ... the glyph count of the version:
//                    the outline of the glyph of the CID in the glyph space of 1000 units per em, the y axis up -
//                    QRawFont::pathForGlyph of the face at 1000 pixels, mirrored, exactly as the Type 3 glyphs are
//                    extracted. The canvas and ConvertTextToPaths draw a font of the provider from this function for
//                    both kinds (no realized font is made for a provider font); a written or pasted font is drawn
//                    from its program by the library like every font of a document.
//   getRequest       the request of a version of either kind (typing behind a glyph continues the fonts of its request).
//   getVersionMap    TYPE 3 VERSIONS ONLY, as before (the document writer tests them by their /CharProcs). The versions
//                    of the embedded fonts are given by getEmbeddedFonts.
//   isEmbeddingPermitted, isSubsettingPermitted, FONT_NAME_TAG, FIRST_CODE, LAST_CODE: unchanged; the last three are
//                    of the Type 3 fonts only.
//
// WHO GETS THE NEW FONT: every caller of encode, with no change of its call - typing into a new text and into an
// existing one (PDFContentTextCommands: EditText, step 2), a changed font of a range (SetTextProperties), AddText and
// through it the appender (PDFContentAppender::addText), an operation of an assistant (add_text, replace_text,
// set_text, set_text_properties), Replace of Find, a paste of plain text into a text.
//
// THE PLACES, WHICH TAKE A CODE OF A FALLBACK FONT FOR ONE BYTE OR A FALLBACK FONT FOR TYPE 3 (each is changed by the
// package; the files and what is right afterwards):
//   pdfcontentcommands_text.cpp   encodeText (step 2) and the font change of SetTextProperties: "item.code =
//                                 quint8(glyph.code.front()); item.cid = item.code" -> the code is the big-endian
//                                 number of ALL bytes of glyph.code, the CID the same number; isWordSpace false.
//                                 AddText: "run.isType3 = true" -> the type of the font of the first glyph.
//                                 encodeText: a fallback run, whose request the provider does not know (getRequest
//                                 gives no value: a font of another session, pasted), asks with the request
//                                 similarToFont = the font of the run, not with the default request.
//   pdfcontenttext.cpp            the builder of the model (addRun): isFallback is "Type 3 with the name tag of the
//                                 provider" OR "PDFContentFontEmbedding::isEmbeddedFont of the font", both only for a
//                                 font named by a provisional reference. encodeInRun, condition 2 ("the font program
//                                 has the glyph"): for a fallback run (isFallback: a font of the session) without a
//                                 realized font, whose font isEmbeddedFont says is one of this editor (asked only then:
//                                 a SHA-256 of the program), the glyph exists, when /W has the CID
//                                 (PDFType0Font::hasExplicitGlyphAdvance) - its program was made for exactly the CIDs
//                                 of its /W. getFontName (the name the card shows): for an embedded font of this
//                                 editor the /FontFamily of its descriptor, when it is not empty.
//   pdfcontentdisplay.cpp         getFallbackOutlines: a Type 0 font of the provider too (the glyph space is 1000 units
//                                 per em: the matrix of PDFContentType3OutlineCollector::getGlyphToDisplay for
//                                 [0.001 0 0 0.001 0 0]); getFallbackOutline: a code of one OR two bytes. The run of
//                                 such a text is no Type 3 run: the rendering modes show on the canvas (invisible,
//                                 stroked, clipping) as for every other font.
//   pdfcontentfonts.cpp           the code of a glyph, getGlyphPath.
//   The rendering mode of a text (SetTextProperties refuses it for a range with a Type 3 glyph; the card disables two
//   rows by PDFContentTextRangeState::hasType3) needs no change: a run of an embedded font is no Type 3 run.
//
// THREADS: unchanged - the provider is used in the thread of its session only (QRawFont, painter paths).
//
// ROWS of contract 3 (UnitTestsContentFontEmbedding; the family of the rows is the one the test registers from the
// repository, ContentTestFonts::registerEmbeddableFamily - Liberation Sans Regular under the name "PDF4QT Test Sans",
// the only face of its family; the code points and glyphs of that font: A 36, B 37, C 38 with the advances 1366,
// 1366, 1479 of 2048 units):
//
//   encodeGivesEmbeddedGlyphs      encode("AB", the family): both isEncoded and isEmbedded, the codes 00 01 and 00 02,
//                                  the widths 0.6669921875 both (1366 / 2048, not rounded), one font reference (a Type 0
//                                  font, isFallbackFont), the session has six more objects.
//   codeIsStable                   in a fresh session encode("B") gives 00 01; then encode("AB"): A is 00 02 and B stays
//                                  00 01, in a new version; the font of the old version still decodes 00 01 as B.
//   oneVersionPerCall              encode("ABCA"): one new version (six objects), three CIDs.
//   noVersionForKnownCharacters    encode("AB"), then encode("BA"): the second call adds no object and gives the same
//                                  font reference.
//   fontFullAfter256               encode of 257 different characters the font has (U+0021 ... of the font): the
//                                  first 256 have the CIDs 1 ... 256 of one font, the 257th the CID 1 of a second
//                                  font; both fonts are of the same face (the same PostScript name behind their tags).
//   synthesizedStyleStaysType3     the request { the family, bold }: the glyph is not embedded, its font is a Type 3
//                                  font with the code 33 (one byte); isEmbeddable(request) is false; the same for
//                                  { the family, italic }.
//   regularRequestIsEmbeddable     isEmbeddable({ the family }) is true; of a family made with fsType 0x0002 and of one
//                                  made with fsType 0x0100 (ContentTestFonts::registerRestrictedFamily,
//                                  registerNoSubsettingFamily) false, and no glyph of a text in them comes from their
//                                  face.
//   faceSharedByRequests           two requests, which resolve to one file (the family, and a request similarToFont of
//                                  a font written by the first one - its descriptor names the family): the second one
//                                  reads no tables again (the row counts the faces through a font of each: the same
//                                  PDFContentEmbeddedFontVersion::font->face pointer in getEmbeddedFonts).
//   variableFontStaysType3         the family with an "fvar" table (ContentTestFonts::registerVariableFamily), a regular
//                                  request: isEmbeddable is false; "A" is encoded in a Type 3 font with the code 33
//                                  (one byte, not embedded) - the face has the glyph, so no other font is asked.
//   cascadeGlyphInItsOwnFont       a family made of LiberationMono-Regular.ttf of the resources (it lacks U+2641) and
//                                  the family "Liberation Sans" registered from the resources (the last font of the
//                                  cascade; it has U+2641): "A" and U+2641 are in two font objects; an embedded one of
//                                  U+2641 is of another face than the font of "A".
//   glyphPathOfEmbeddedFont        getGlyphPath(font, 1) of "A": a closed outline, whose box is the box of the glyph
//                                  36 in "glyf" scaled by 1000 / 2048 (within one unit); getGlyphPath(font, 0) and
//                                  (font, 3) of a font of two characters: no value.
//   refusedCommandDropsVersion     a command, which typed a new character and was refused: the session has dropped
//                                  the six objects; the next encode of that character makes a new version with the
//                                  SAME CID.
//   undoRedoKeepsFonts             type "A", type "B", undo, undo, redo, redo: the text is "AB" again in ONE run of the
//                                  newest version; the written page has one font with the CIDs 1 and 2.
//   undoThenTypeAnotherCharacter   type "A", type "B", undo, type "C": C has the CID 3 (B keeps 2 though it is gone);
//                                  the written font has the glyphs of A and C only (contract 4).
//   latestFontOfVersions           getLatestFont of the first version is the second one after a second character;
//                                  getVersionMap is empty; getEmbeddedFonts has both versions with one font pointer
//                                  and the glyph counts 1 and 2.
//   requestOfEmbeddedFont          getRequest of the font is the request of the family; typing a new character behind
//                                  a glyph of the font extends the font (no second font).
//   typingIntoNewTextIsStep1       classifyText of a character the newest version has, at a position in a new text of
//                                  the family: Font; of a character it lacks: Fallback (as for a Type 3 new text).
//   displayDrawsEmbeddedGlyph      the display text of a new text of the family: the glyph has an outline (the path of
//                                  getGlyphPath through the matrix of 0.001 x the font size), its run is no Type 3 run;
//                                  with the rendering mode 3 the run is invisible, with 7 clipping.
//   convertToPathsOfEmbeddedText   ConvertTextToPaths of a new text of the family: accepted, the paths are the
//                                  outlines of getGlyphPath scaled by the font size.
//   renderingModeOfNewText         SetTextProperties with renderingMode 1 on a new text of the family: accepted (the
//                                  refusal "The rendering mode has no effect on a text in a Type 3 font." is for the
//                                  bold request only).
//   versionOfAnotherFont           (three tags: embedded / embedded, Type 3 / embedded, embedded / Type 3) "Hi" in F1, a
//                                  refused command with new characters of F1, the characters of F2 in one call, whose
//                                  version gets the dropped reference and the glyph count of F1, "Hi" in F1 again: a
//                                  version of F1 (its request and kind), the codes of the first "Hi", the outline of
//                                  "H" of F1; getLatestFont of the first version is a version of F1; written and read
//                                  back: "Hi" twice in one font object.
//   faceCacheReleasesTables        33 families (one face each, another key each): isEmbeddable of all true, no face
//                                  holds tables afterwards (getFaceWithTablesCount 0), a text in the 33rd is embedded
//                                  (1); in a second session 32 texts in 32 families are embedded (32 faces with tables),
//                                  the 33rd is Type 3 (the code 33) and not embeddable any more.
//   deadVersionsErased             a refused command's version is forgotten at the refusal (getVersionCount 0); a
//                                  version of an undone step stays through a call and Redo names it; "AB", a refused
//                                  "C" (the CID 3), then "C" again: the CID 3 in a new version (never the version of
//                                  "AB", which lacks it).
//   sharedGlyphThroughProvider     U+FB01 and U+F001 have the glyph 2270 in LiberationSerif-Italic.ttf: the CIDs 1 and
//                                  2 of one font, both mapped to one glyph of the written program, read back as typed.
//   documentFontIsNoFontOfSession  the font F of contract 2 as a font of the document: with the tag of another writer
//                                  it is realized and "A" is written in it (step 1); with a program the library cannot
//                                  read under the tag of that program the run has no realized font and "A" is NOT
//                                  written in it (no fallback run: isEmbeddedFont is not asked).
//   shapeDifference                isShapeDifferent with numbers by hand (contract 2, "the synthesized style").
//   repositoryFontsAreEmbeddable   Liberation Sans, Inter x 4, JetBrains Mono (each the only face of a family): the
//                                  regular request is embeddable; a face saying it is bold with the weight class 500:
//                                  a bold request is embeddable exactly when the platform draws "H" as the face has it.
//   damagedGlyphGoesToType3        the family "PDF4QT Test Damaged": "A" CID 1; "BÁ" Type 3 (the codes 33, 34), the
//                                  source not embeddable any more, the font of "A" keeps one CID; "CA": "C" Type 3
//                                  (35), "A" the CID 1 of its version.
//   faceWithoutLetterH             contract 2, "the synthesized style": the two families of ContentTestFonts::
//                                  getNoLetterHFamily (no "H"; the arch of the glyph 1 drawn with its control points to
//                                  600 and its curve to 450 of 1000, the header box to 900 or to 450): the regular
//                                  request is embeddable, "A" is embedded.
//   synthesizedOutlineIsCaught     the "H" the platform draws for the bold and the italic request of the family, against
//                                  the "H" of the face (1479; 168 0 1312 1409 of 2048): when it is drawn otherwise by 1
//                                  or more, isShapeDifferent says so; one of them is (the italic one, both platforms).
//   triedFamiliesReleaseFaces      33 families of their own faces applied one after another to one text with an Undo
//                                  between them (SetTextProperties): each finds at most two faces with tables, the 33rd
//                                  is embedded, one face keeps its tables after the next call; the first family applied
//                                  again has its CIDs 1 and 2 in a new version; 32 refused commands in 32 families leave
//                                  no face with tables, the 33rd family is embedded; a snapshot taken while a family was
//                                  applied keeps its font value with the face after the font let it go, and its write
//                                  has the font with the glyph 0, "A" and "B".
//   refusedVersionForgottenAtOnce  a refused command of both kinds: without an encode in between isFallbackFont,
//                                  getFont, getRequest, getGlyphPath, isEmbeddedFont of the dropped reference answer
//                                  "not of this provider", getLatestFont gives the reference back, getVersionCount 0.
//   embeddableAtFaceLimit          32 faces in use (one of them by an undone step): isEmbeddable of a 33rd family false,
//                                  no tables read; the step pushed over and the next call: 31 faces, the 33rd family
//                                  embeddable and its "A" embedded.
//   The rows of the existing programs, which the package changes, are listed in its brief (they assert a Type 3 font
//   for a new text in a system font; with a request, which stays Type 3 - the bold request of the family - they keep
//   their subject).

/// What a fallback font should look like: a system font family, or the font of the text the
/// character is typed into (its descriptor: family, weight, italic, serif, fixed pitch).
///
/// Threads and ownership: a plain value; it shares the font by a shared pointer (only read).
/// Exported: the GUI calls its out-of-line member (getKey).
struct PDF4QTLIBCORESHARED_EXPORT PDFContentFontRequest
{
    QString family;                 ///< A family of the system (a new text, the field Font of the card Text); empty: by \p similarToFont, else the default font of the system
    bool isBold = false;            ///< With \p family only
    bool isItalic = false;          ///< With \p family only
    PDFFontPointer similarToFont;   ///< The font of the text typed into (used when \p family is empty); may be nullptr

    /// The key of the fonts of the request: requests with equal keys share their fallback fonts
    QByteArray getKey() const;
};

/// One character encoded in a fallback font (step 2 of typing, zadani_jadro.md 4.7)
///
/// Threads and ownership: a plain value; it shares the font by a shared pointer.
struct PDFContentFallbackGlyph
{
    char32_t codePoint = 0;
    bool isEncoded = false;         ///< false: no system font has a glyph of the code point (step 3: a glyph "without a font"); the other fields are empty then
    PDFObjectReference font;        ///< The provisional reference of the font: a Type 3 font, or with \p isEmbedded the font object of an embedded font (a new object of the session, PDFContentEditSession::addNewObject)
    PDFFontPointer fontPointer;     ///< The font read from that object (PDFFont::createFont): its widths, encoding and /ToUnicode are those of the object
    QByteArray code;                ///< The character code. A Type 3 font: one byte, PDFContentFontProvider::FIRST_CODE ... LAST_CODE (never 32: no word spacing applies to it). An embedded font: two bytes, the CID 1 ... PDFContentFontProvider::MAXIMUM_EMBEDDED_CODES with the high-order byte first (no word spacing applies to a code of two bytes)
    PDFReal width = 0.0;            ///< w0 in text space units for the font size 1 (a Type 3 font: the item of /Widths x the matrix 0.001 of the font; an embedded font: the item of /W x 0.001)
    bool isEmbedded = false;        ///< Stage E7: the font is an embedded subset of a TrueType font (contract 3 above), not a Type 3 font
};

/// The fallback fonts of one session (zadani_jadro.md 4.7), made for the characters of a new text
/// and for those, which the font of a text cannot write: an embedded subset of the TrueType face
/// of a system font (contract 3 above), and - for a face, which cannot be embedded - a Type 3 font,
/// whose glyph procedures are the outlines of a system font (the extraction of
/// PDFEditorFallbackFontManager). The points below are the Type 3 fonts; an embedded font is a
/// version of six objects the same way (contract 3).
///
/// - A font holds the codes FIRST_CODE ... LAST_CODE (223 glyphs); a request with more characters
///   gets further fonts of the same request.
/// - A font is a new object of the session with a provisional reference, shared by every text of
///   every page, which uses it. A glyph added to a font gives a new version of it: a new object
///   with all glyphs of the font so far (its /ToUnicode a new object too; the glyph procedures
///   are shared by the versions - a version adds the streams of its new glyphs only), so a text
///   written earlier keeps the version it names (a code never changes its glyph in later
///   versions). One call adds one version per font it extends, whatever the number of
///   its characters. getLatestFont gives the newest version of a font, which still exists in the
///   session (an object of a refused or dropped command is removed by the session: such a version
///   is never given again).
/// - A system font, whose OS/2 table forbids embedding (fsType, isEmbeddingPermitted), is
///   skipped: the next font of the cascade is asked (zadani_overeni.md S-68).
/// - A code point, which no font of the cascade has, is not encoded (PDFContentFallbackGlyph::
///   isEncoded false) - never an empty glyph.
///
/// Undo: the provider is not a part of undo. What a command needs again is in the objects of the
/// session (redo replays the stored difference); the provider only remembers which code a code
/// point has and which version is the newest one.
///
/// Threads and ownership: owned by its session (PDFContentEditSession::getFontProvider) and used
/// in the thread of the session only (QRawFont, painter paths). It holds no pointer into the
/// document beyond the document of the session, which it reads fonts with.
class PDF4QTLIBCORESHARED_EXPORT PDFContentFontProvider
{
public:
    /// The codes of a fallback font: 0 is never given (a placeholder of decoders), 32 is never
    /// given (word spacing, ISO 32000-2, 9.3.3)
    static constexpr int FIRST_CODE = 33;
    static constexpr int LAST_CODE = 255;

    /// Limits against growth: the fonts of one request, and the code points of one call (a longer
    /// list is refused: every result is not encoded)
    static constexpr size_t MAXIMUM_FONTS_OF_REQUEST = 1024;
    static constexpr size_t MAXIMUM_CODE_POINTS_OF_CALL = 65536;

    /// \param document The document of the session (fonts are read with it; must outlive the provider)
    explicit PDFContentFontProvider(const PDFDocument* document);
    ~PDFContentFontProvider();

    PDFContentFontProvider(const PDFContentFontProvider&) = delete;
    PDFContentFontProvider& operator=(const PDFContentFontProvider&) = delete;

    /// Encodes code points in the fallback fonts of a request (step 2 of typing). A code point,
    /// which a font of the request has already, keeps its code; a new one gets the next free code
    /// (the glyph is extracted from the system font of the request, then from the cascade). The
    /// fonts extended by the call get one new version each (session->addNewObject).
    /// Bound of the work: the code points of the call (at most MAXIMUM_CODE_POINTS_OF_CALL) and the
    /// glyphs of the extended fonts.
    /// \param session The session the new objects go to (must not be nullptr)
    /// \param codePoints The characters, one result for each in this order
    /// \param request The font the fallback fonts resemble
    std::vector<PDFContentFallbackGlyph> encode(PDFContentEditSession* session, const std::u32string& codePoints, const PDFContentFontRequest& request);

    /// A system font of the request or of the cascade (one, which permits embedding) has a glyph of
    /// the code point: encode would encode it. Nothing is created.
    bool hasGlyph(char32_t codePoint, const PDFContentFontRequest& request);

    /// The reference names a version of a fallback font of this provider (made by encode)
    bool isFallbackFont(PDFObjectReference reference) const;

    /// The newest version of the font of a reference, which still exists in the session (its object
    /// is there): every code of \p reference has the same glyph in it. \p reference itself, when
    /// it is the newest one or no fallback font; an invalid reference, when no version exists.
    PDFObjectReference getLatestFont(const PDFContentEditSession* session, PDFObjectReference reference) const;

    /// The font object of a version read as a font (the same as PDFContentFallbackGlyph::
    /// fontPointer); nullptr for a reference, which is no fallback font of this provider
    PDFFontPointer getFont(PDFObjectReference reference) const;

    /// The outline of a glyph of a fallback font in its glyph space (1000 units per em, the y axis
    /// up; the font matrix is [0.001 0 0 0.001 0 0]) - for ConvertTextToPaths.
    /// \returns no value for a reference, which is no fallback font of this provider, and for a
    ///          code, which the version does not have
    std::optional<PDFContentPath> getGlyphPath(PDFObjectReference font, unsigned int code) const;

    /// The fsType of an OS/2 table (the TrueType / OpenType table "OS/2", the unsigned 16-bit
    /// value at the offset 8, big endian) permits embedding the outlines: neither the bit 0x0002
    /// (Restricted License embedding) nor the bit 0x0200 (Bitmap embedding only) is set. A table
    /// shorter than 10 bytes (also a font without one) permits it - no restriction is stated.
    static bool isEmbeddingPermitted(const QByteArray& os2Table);

    /// The request a fallback font of this provider was made for (typing behind a fallback glyph
    /// continues in the fonts of the same request); no value for another reference
    std::optional<PDFContentFontRequest> getRequest(PDFObjectReference font) const;

    // ---- additions of the fix package FX8 (review R9) ----

    /// The tag of the /FontName of every fallback font (ISO 32000-2, 9.9.2: six uppercase letters and
    /// a plus sign; the family of the system font follows): a fallback font is a subset of its outlines
    static constexpr const char* FONT_NAME_TAG = "PDFQTF+";

    /// The fsType of an OS/2 table (see isEmbeddingPermitted) permits a subset of the outlines: the bit
    /// 0x0100 (No subsetting) is not set. A table shorter than 10 bytes permits it. A fallback font is
    /// a subset, so a system font, which forbids it, is skipped as one, which forbids embedding (the
    /// next font of the cascade is asked).
    static bool isSubsettingPermitted(const QByteArray& os2Table);

    /// Every version of a fallback font, which the session still has, mapped to the newest version of
    /// its font in the session (getLatestFont), when that is another one: the newest version has every
    /// code of an older one with the same glyph, so a content, which names the older version, writes
    /// the same with the newest one. For the document writer (one font object per fallback font);
    /// a version missing in the map is the newest one itself.
    /// Bound of the work: the versions of the provider times the versions of their font.
    std::map<PDFObjectReference, PDFObjectReference> getVersionMap(const PDFContentEditSession* session) const;

    // ---- additions of stage E7 (contract 3 above) ----

    /// The character codes of one embedded font: the CIDs 1 ... MAXIMUM_EMBEDDED_CODES (the CID 0 is never given); a
    /// source of a request with more characters gets further fonts
    static constexpr int MAXIMUM_EMBEDDED_CODES = 256;

    /// The faces in use by the embedded fonts of a session (contract 3, "what stays in memory"); a source, whose face
    /// would be one more, stays a Type 3 font
    static constexpr size_t MAXIMUM_EMBEDDED_FACES = 32;

    /// The own system font of the request (its substitute, not the cascade) is embeddable: a character it has is
    /// written in an embedded subset of it, not in a Type 3 font (contract 3, "two kinds of fallback fonts"). Nothing
    /// is created in a session. For the card Text of a new text before its first character: the card asks at every
    /// update, so the answer of a request is found once (its system font is resolved and its tables are read for the
    /// decision and released, when no font of the session holds the face) and kept with the fonts of the request - a
    /// later call is a lookup by PDFContentFontRequest::getKey. false also while MAXIMUM_EMBEDDED_FACES faces are in use
    /// and the face of the request is none of them (its first character would be Type 3): that answer is not kept and
    /// reads no tables (contract 3, "what stays in memory").
    bool isEmbeddable(const PDFContentFontRequest& request);

    /// The reference names a version of an embedded font of this provider (isFallbackFont is true for it too)
    bool isEmbeddedFont(PDFObjectReference reference) const;

    /// Every version of an embedded font, whose six objects the session has (whatever the undo position says), by the
    /// reference of its font object: the font as it is now - the same pointer for every version of one font -, the
    /// glyph count of the version and its six objects. For PDFContentEditSnapshot::embeddedFonts (the document writer,
    /// contract 4 of pdfcontentfontembedding.h).
    /// Bound of the work: the versions of the provider.
    std::map<PDFObjectReference, std::shared_ptr<const PDFContentEmbeddedFontVersion>> getEmbeddedFonts(const PDFContentEditSession* session) const;

    // ---- additions of the fixes of stage E7 (contract 3 above) ----

    /// For the tests (a seam, which only counts): the faces, whose tables are held now - by a font of the session or
    /// by a snapshot (contract 3, "what stays in memory")
    size_t getFaceWithTablesCount() const;

    /// For the tests (a seam, which only counts): the versions of both kinds the provider keeps (contract 3, "undo,
    /// redo, a refused and a dropped command")
    size_t getVersionCount() const;

    /// Forgets every version of both kinds, whose objects the session does not have any more, and lets the face of an
    /// embedded font go, which has no version left (contract 3, "how a version is tied to its font", "what stays in
    /// memory"). PDFContentEditSession::execute calls it right after it has given the numbers of a refused command
    /// back; encode calls it at its start. Nothing for nullptr. Bound of the work: the versions and the embedded fonts
    /// of the provider.
    void forgetDroppedVersions(const PDFContentEditSession* session);

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

}   // namespace pdf

#endif // PDFCONTENTFONTS_H
