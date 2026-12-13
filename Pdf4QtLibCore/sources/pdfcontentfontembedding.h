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

#ifndef PDFCONTENTFONTEMBEDDING_H
#define PDFCONTENTFONTEMBEDDING_H

#include "pdfcontentnode.h"
#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdftruetypesubsetter.h"

#include <QByteArray>
#include <QRectF>
#include <QString>

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFFont;
struct PDFContentEditSnapshot;

// Edit Content, stage E7, package P71b: a new text, and a character the font of an edited text cannot write, in an
// embedded subset of a font with TrueType outlines - the font objects, what the document writer writes of them, how
// they travel. Plan: zadani.md 12.1 / 12.2 (QE.1), 12.7 (the core needs no canvas); zadani_jadro.md 4.7. The standard:
// ISO 32000-2, 9.6.3 (the name of a TrueType font), 9.7.3 (Table 114), 9.7.4 (Table 115, 9.7.4.2, 9.7.4.3), 9.7.5.2
// (Identity-H), 9.7.6 (Table 119), 9.8 (Tables 120, 121), 9.9.1 (Tables 124, 125), 9.9.2 (font subsets), 9.10.3
// (ToUnicode CMaps), 9.3.3 (word spacing).
//
// The provider of the fonts of a session is contract 3 (pdfcontentfonts.h); the subset of the font program is
// contract 1 (pdftruetypesubsetter.h). This header holds the contracts 2, 4 and 5.
//
// =====================================================================================================================
// CONTRACT 2 - the font objects
// =====================================================================================================================
//
// AN EMBEDDED FONT is SIX objects, always these and always indirect (createObjects makes them; in a session they are
// six new objects, in a written document six objects of the document):
//
//   font         << /Type /Font /Subtype /Type0 /BaseFont /<name> /Encoding /Identity-H /DescendantFonts [ <descendant>
//                   ] /ToUnicode <toUnicode> >>                                       (Table 119; a reference each)
//   descendant   << /Type /Font /Subtype /CIDFontType2 /BaseFont /<name> /CIDSystemInfo << /Registry (Adobe) /Ordering
//                   (Identity) /Supplement 0 >> /FontDescriptor <descriptor> /DW <dw> /W [ ... ] /CIDToGIDMap
//                   <cidToGidMap> >>
//                   (Table 115: the descriptor SHALL be an indirect reference; /CIDToGIDMap is required with an
//                   embedded program; /DW, a number, is getWidth of the advance of the glyph 0 of the program - the
//                   glyph of the CID 0 and of every CID the object does not have, so their width agrees with the
//                   program too (9.7.4.3: "consistent with the actual widths"); whether the font HAS a CID is read
//                   from /W (PDFType0Font::hasExplicitGlyphAdvance: PDFContentTextModel::encodeInRun, readWidths of
//                   the provider), never from /DW; the layout of the model (PDFContentTextLayout::getDictionaryWidth)
//                   takes /DW for a CID missing from /W, as 9.7.4.3 says - the content of this editor never shows such
//                   a CID: it writes only CIDs of the version it names, and a reduced font has every CID the written
//                   content shows (contract 4); no /DW2, /W2)
//   descriptor   << /Type /FontDescriptor /FontName /<name> [/FontFamily (<family>)] [/FontWeight <weight>] /Flags
//                   <flags> /FontBBox [ ... ] /ItalicAngle <angle> /Ascent <a> /Descent <d> /CapHeight <c> /StemV <s>
//                   /FontFile2 <fontFile> >>                                          (Table 120)
//   fontFile     the stream of the font program (contract 1): << /Length <compressed> /Length1 <the length of the
//                   program> /Filter /FlateDecode >>                                  (Table 125: /Length1 required)
//   cidToGidMap  a stream << /Length .. /Filter /FlateDecode >>: two bytes per CID from 0 to the largest CID of the
//                   object, the high-order byte first - the index of the glyph of the CID IN THE WRITTEN PROGRAM (the
//                   subset index of contract 1), 0 for the CID 0 and for a CID the object does not have
//   toUnicode    a stream << /Length .. /Filter /FlateDecode >> with the CMap below
//
// The three streams are compressed in every embedded font, in a session too (PDFFlateDecodeFilter::compress): an
// object of a session is a complete font of a file (contract 5: the clipboard copies it as it is).
//
// A CHARACTER CODE IS A CID, AND A CID IS ONE CODE POINT OF ONE FONT. A font of a session gives its code points the
// CIDs 1, 2, 3 ... in the order, in which they were first written in it (PDFContentEmbeddedFont::glyphs[i] is the CID
// i + 1); the CID 0 is never given (the glyph .notdef, 9.7.4.2). The code in the content is the CID as two bytes, the
// high-order one first (/Identity-H, 9.7.5.2). A CID never changes its code point or its glyph for the life of the
// font; a font has at most PDFContentFontProvider::MAXIMUM_EMBEDDED_CODES of them (contract 3).
//   WHY THE CID IS NOT THE GLYPH INDEX: two code points can have one glyph in the system font (U+0020 and U+00A0, U+002D
//   and U+00AD). With the glyph index as the code /ToUnicode could name one of them only, and a text typed, written and
//   read back would differ from the text typed. With a CID per code point both CIDs map to the same glyph in
//   /CIDToGIDMap (the program holds the glyph once) and each has its own entry of /ToUnicode: THE TEXT READ BACK IS THE
//   TEXT TYPED, CODE POINT BY CODE POINT (the row typedTextReadsBack).
//   One code point is one glyph as before the stage (no shaping, no ligature, no pair of a base and a mark): the glyph
//   is the one QRawFont::glyphIndexesForString gives for the code point alone; a code point, which gives no glyph, or
//   more than one, or the glyph 0, is not in this font.
//
// THE WIDTHS. /W lists every CID of the object: runs of consecutive CIDs as "c [ w w ... ]" (9.7.4.3; a font of a
// session with the CIDs 1 ... n has /W [ 1 [ w1 ... wn ] ]). A width is THE ADVANCE OF THE GLYPH IN THE PROGRAM, in
// thousandths of the em and NOT ROUNDED: getWidth = 1000.0 x advance / unitsPerEm as a real number, where advance is
// the advance width of "hmtx" (PDFTrueTypeSubset::advances); the object is an integer, when the value is a whole
// number (every width of a font of 1000 units per em), else a real number (9.7.4.3: "The elements of the W array
// shall be numbers", and "These widths shall be consistent with the actual widths given in the CIDFont program").
//   WHY NOT ROUNDED: a reader takes the advance of a glyph of an embedded font from /W - or from the program: the
//   renderer of this library does (PDFRealizedFontImpl::fillTextSequence, "m_isEmbedded ? glyph.advance : ..."; read
//   in the code, not changed by this stage). With a rounded /W a line of a hundred glyphs would end up to a twentieth
//   of the em apart in the two kinds of readers, and the Preview of this tool would not show what the canvas shows.
//   With the exact number every reader, the canvas and the written positions agree.
// THE LAYOUT, THE WRITTEN POSITIONS AND THE DICTIONARY AGREE BY CONSTRUCTION: PDFContentFallbackGlyph::width is
// getWidth x 0.001 and nothing else - never the advance QRawFont gives - and the model reads the same number back from
// /W (PDFContentTextLayout::getWidth multiplies the entry by 0.001). The document writer prints a real number in its
// shortest form, which reads back as the same value (PDFDocumentWriter::getRealNumberText), so the font of a document
// written and read again has the widths of the session.
//
// THE WORD SPACE. A code of an embedded font is two bytes: the word spacing Tw never applies to it (9.3.3: "It shall
// not apply to occurrences of the byte value 32 in multiple-byte codes") - also not to the CID 32. The item of such
// a character has isWordSpace false and the text writer keeps its position by the advances and the numbers of TJ. This
// is what a new text does before the stage too: a Type 3 fallback font never gives the code 32, so the field Word
// spacing of the card has no effect on a new text. Nothing changes.
//
// /ToUnicode (9.10.3; the bytes before the compression, each line ended by one LF):
//     /CIDInit /ProcSet findresource begin
//     12 dict begin
//     begincmap
//     /CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def
//     /CMapName /Adobe-Identity-UCS def
//     /CMapType 2 def
//     1 begincodespacerange
//     <0000> <FFFF>
//     endcodespacerange
//     <n> beginbfchar                 one section per 100 CIDs of the object, ascending (the last one shorter)
//     <0001> <0041>                   the CID as four uppercase hexadecimal digits, the code point in UTF-16BE: four
//     <0002> <D83DDE00>               digits, or eight for a code point above U+FFFF (a surrogate pair)
//     endbfchar
//     endcmap
//     CMapName currentdict /CMap defineresource pop
//     end
//     end
//
// THE NAME (9.6.3, 9.9.2). <name> = the subset tag, "+", the PostScript name. The PostScript name is the nameID 6 of
// the face (PDFTrueTypeFaceInfo::postScriptName) with every character other than A - Z, a - z, 0 - 9, "-", "_" and "."
// left out, cut to 63 characters; when that is empty, the family name of the face the same way; when that is empty too,
// "Font". The tag is getSubsetTag of the font program (the bytes before the compression): the SHA-256 of the program,
// the first six bytes of the digest, each one modulo 26 as a letter "A" + value. So two different subsets - of two
// versions, of two sessions, of a font written earlier and one written now, of a pasted font - have different tags
// (9.9.2: "different subsets of the same font in the same PDF file shall have different tags"; 26^6 tags); two
// versions with the same glyph set (a code point added, whose glyph the font has already) have the same program and
// so the same tag - they are the same subset. The same program has the same name in every run, and A FONT WRITTEN BY
// THIS EDITOR IS RECOGNIZED BY ITS OWN NAME:
// isEmbeddedFont is true for a Type 0 font, whose /FontName begins with the tag of its own /FontFile2. (The model of
// a text has no session; it used to recognize a fallback font by the fixed tag PDFContentFontProvider::FONT_NAME_TAG.
// That fixed tag of every Type 3 fallback font stays as it is - a Type 3 font has no font program and 9.9.2 speaks of
// subsets of font programs; two Type 3 fallback fonts of one family with the same /FontName are reported to the
// coordinator, not changed here.)
//
// THE DESCRIPTOR. s(v) = v x 1000 / unitsPerEm; "rounded" is to the nearest integer, a half away from zero.
//     /FontFamily   the family of the face (PDFContentEmbeddedFace::familyName) as UTF-8 - as the Type 3 fonts write it;
//                   left out for an empty family name
//     /FontWeight   only with a known weight (weightClass not 0): the weight rounded to a hundred and kept inside of
//                   100 ... 900: ((min(max(weightClass, 100), 900) + 50) / 100) x 100
//     /Flags        the bit 3 (Symbolic, the value 4) ALWAYS and the bit 6 (Nonsymbolic) NEVER - a CIDFont selects its
//                   glyphs by CID (/CIDToGIDMap, 9.7.4.2), the flag steers the glyph selection of simple fonts only
//                   (9.6.5.4), and Symbolic is what writers put on an Identity-H CIDFont; + 1 (FixedPitch) with
//                   isFixedPitch; + 2 (Serif), when the high byte of familyClass is 1, 2, 3, 4, 5 or 7; + 8 (Script),
//                   when it is 10; + 64 (Italic), when macStyle has the bit 1, or fsSelection the bit 0 or the bit 9, or
//                   italicAngle is not 0. No other bit.
//     /FontBBox     [ floor(s(xMin)) floor(s(yMin)) ceil(s(xMax)) ceil(s(yMax)) ] of the box of "head" (integers)
//     /ItalicAngle  italicAngle as a real number
//     /Ascent       s(ascender) rounded;  /Descent  s(descender) rounded, when that is below 0; else (a descender of 0
//                   or above the base line) min(floor(s(yMin)), -1) of the box of "head" - Table 120: "The value shall
//                   be a negative number"
//     /CapHeight    s(capHeight) rounded with hasCapHeight, else the value of /Ascent
//     /StemV        no table has it: 0 ("unknown", Table 120) with the weight 0, else 10 + 220 x (weightClass - 50) /
//                   900 rounded, the weight kept inside of 1 ... 1000 (400 -> 96, 700 -> 169)
//
// WHAT MAKES A FACE EMBEDDABLE - all of it, else the face stays a Type 3 font as before the stage (or, for the first
// two, the next font of the cascade is asked, as before):
//     1  it is a font of the system with a font file                 (unchanged: PDFContentFontProvider, "head")
//     2  its fsType permits embedding and subsetting                 (unchanged: isEmbeddingPermitted,
//                                                                     isSubsettingPermitted; the owner's decision 2)
//     3  PDFTrueTypeSubsetter::readFaceInfo accepts its tables       (createFace: TrueType outlines, no "fvar" - the
//                                                                     owner's decision 1 -, tables in order)
//     4  the system does not synthesize the style of the request     (isStyleSynthesized and isShapeDifferent; the
//                                                                     owner's decision 3)
//     5  createSubset accepts the glyphs asked for                   (a refusal: the characters of that call, which
//                                                                     are new in the face, go to the Type 3 fonts of
//                                                                     the request, and the face is not asked again)
//     6  the face is one of at most MAXIMUM_EMBEDDED_FACES faces     (PDFContentFontProvider, contract 3, "what stays
//        in use by the embedded fonts of the session                  in memory")
//   THE SYNTHESIZED STYLE (the experiment of the skeleton, 2026-12-13, Qt 6.11.2; a family with a Regular face only,
//   made from Liberation Sans): for a bold request QRawFont::weight() is 700 and for an italic one QRawFont::style()
//   is not StyleNormal, while the tables stay those of the regular file (macStyle 0, usWeightClass 400, fsSelection
//   0x0040). On Windows (DirectWrite) QRawFont::pathForGlyph gives the EMBOLDENED outline with a wider advance (the
//   "H" of 1000 pixels: the box 82 .. 661 instead of 82 .. 641, the advance 742.19 instead of 722.16) and the
//   SLANTED outline (the box to 874 instead of 641); with the FreeType font database (the offscreen platform) the
//   outline is slanted too (to 787) and not emboldened. So a Type 3 fallback font carries the faked style in its
//   glyph procedures, differently on each platform; the font file has only the regular shapes. An embedded face would
//   draw the regular shape: SUCH A REQUEST STAYS TYPE 3 AND THE PAGE LOOKS AS BEFORE. The rule has two parts; the
//   style is synthesized, when either says so:
//   BY THE FLAGS - the raw font of the request against its own tables (isStyleSynthesized):
//       the face is bold    <=>  macStyle has the bit 0, or weightClass >= 600, or fsSelection has the bit 5
//       the face is italic  <=>  macStyle has the bit 1, or fsSelection has the bit 0 or the bit 9
//       synthesized         <=>  (QRawFont::weight() >= 600 and the face is not bold)
//                                or (QRawFont::style() != QFont::StyleNormal and the face is not italic)
//   BY THE GEOMETRY - what the raw font draws of one glyph against the glyph of the face (isShapeDifferent): the
//   glyph of "H", else the first glyph with an outline of the glyphs 1 ... 64; both in thousandths of the em:
//     the advance of QRawFont::advancesForGlyphIndexes against "hmtx" - TWO-SIDED: off by more than SHAPE_TOLERANCE
//       (5) either way is another shape;
//     the TIGHT box of QRawFont::pathForGlyph (QPainterPath::boundingRect, the extrema of its curves) against the box of
//       the glyph header (PDFTrueTypeSubsetter::readGlyphMetrics) - ONE-SIDED: another shape only, when a side of the
//       drawn outline lies OUTSIDE of the header box by more than SHAPE_TOLERANCE; inside by any amount is the same.
//   Why one-sided and tight: the header box is, by the usual tools, the box of all points of the glyph, the off-curve
//   ones included; a platform draws a quadratic segment as a cubic one, whose control points lie two thirds of the
//   way towards the off-curve point - so the box of the control points (or of the curve) is smaller than the header
//   box wherever an off-curve point is an extreme (the arch of ContentTestFonts::getNoLetterHFamily: the points to 900,
//   the control points to 600, the curve to 450 - on both platforms), and a composite's header box may be larger than
//   its outline (Inter: 5.7). The tight box lies inside the box of the points whatever convention the header follows
//   (the box of the points or of the curve), so neither gives a false "differs" - A FACE WITHOUT "H" (a symbol face, a
//   face of another script) is probed by any glyph and gets no false "synthesized" from its curves. An emboldened or a
//   slanted outline reaches OUT of the box and stays caught (synthesizedOutlineIsCaught, the "H" of the test family):
//   windows (DirectWrite) bold: the advance +20.02, the right side +20.02 and the top +19.53 outside; windows italic:
//   the right side +233.81 outside; offscreen (FreeType) italic: the right side +146.23 outside; offscreen bold: drawn
//   as the face (FreeType never emboldens - the flags catch it). The regular request of the six fonts of the repository
//   (Liberation Sans, Inter Regular, Medium, SemiBold, Bold, JetBrains Mono, each the only face of its family) differs
//   for "H" by at most 0.4 in the advance and 0.01 in the box (offscreen, FreeType: the advances rounded; windows,
//   DirectWrite: 0.012 and 0), and for any glyph by at most 0.51 in the advance. PLATFORMS DIFFER: DirectWrite
//   simulates a bold weight by its own weight of the face (of an application font made of a style-linked bold face it
//   takes 700 even with usWeightClass 500 - tried, no emboldening), Core Text by its bold and italic traits (not
//   tried); FreeType of the offscreen platform slants and never emboldens. The flags alone take some of them for not
//   synthesized; the geometry catches what any platform draws otherwise. A request the rule takes for synthesized
//   without need only stays Type 3 (the look of before the stage).
//
// BOUNDS. createObjects: the CIDs given (at most 65535, each once), one createSubset, three compressions. Nothing
// here loops over a document.
//
// THREADS. Static functions, reentrant. createObjects and prepareWrite read immutable values only (a face, a font,
// a snapshot): the provider calls them in the thread of its session, the document writer in the thread of the run.
//
// ROWS of contract 2 (UnitTestsContentFontEmbedding; the face of the rows "the basic face": the tables of
// TrueTypeTestFonts::createBasicDescription with "OS/2" createOs2Table(700, 8, 0x0020, 0x0802, 660), "post"
// createPostTable(quint32(-12 * 65536), true) and "name" createNameTable("Test Sans", "Bold", "Test Sans-Bold!"); the
// font F of the rows: that face with the glyphs { U+0041, glyph 2 }, { U+0020, glyph 1 }, { U+00A0, glyph 1 },
// { U+1F600, glyph 4 } - the CIDs 1, 2, 3, 4):
//
//   subsetTagKnownAnswers      getSubsetTag("abc") is "EQWJNB" (SHA-256 BA 78 16 BF 8F 01 ...: 186, 120, 22, 191, 143,
//                              1 modulo 26 = 4, 16, 22, 9, 13, 1); getSubsetTag("") is "TUOOWS" (E3 B0 C4 42 98 FC: 19,
//                              20, 14, 14, 22, 18).
//   widthValues                getWidth(1479, 2048) is 722.16796875 exactly; (1366, 2048) 666.9921875; (1024, 2048)
//                              500; (300, 1000) 300; (0, 1000) 0; (65535, 16) 4095937.5; unitsPerEm 0 gives 0. In /W
//                              of a font: 500 and 300 are integer objects, 722.16796875 a real one; the font read
//                              back by PDFFont::createFont gives the same numbers (PDFType0Font::getGlyphAdvance).
//   objectsOfFont              createObjects(F, { 1, 2, 3, 4 }, references R): font /Subtype /Type0, /Encoding
//                              /Identity-H, /DescendantFonts [ R.descendant ], /ToUnicode R.toUnicode; descendant
//                              /Subtype /CIDFontType2, /CIDSystemInfo (Adobe) (Identity) 0, /FontDescriptor
//                              R.descriptor, /CIDToGIDMap R.cidToGidMap, /W [ 1 [ 300 250 250 900 ] ], /DW 500 (the
//                              advance of the glyph 0); the
//                              program decoded: sourceGlyphs 0, 1, 2, 3, 4 (the closure of the glyph 4) - numGlyphs 5;
//                              /Length1 its length; cidToGidMap decoded: 00 00 00 02 00 01 00 01 00 04 (the CIDs 2 and
//                              3 share the glyph 1); the three /BaseFont and /FontName equal: getSubsetTag(program) +
//                              "+TestSans-Bold" (the space and the "!" left out).
//   toUnicodeBytes             the decoded /ToUnicode of that font is the text of the contract with "4 beginbfchar",
//                              <0001> <0041>, <0002> <0020>, <0003> <00A0>, <0004> <D83DDE00>, byte for byte.
//   toUnicodeSections          a font of 101 glyphs: "100 beginbfchar" with <0001> ... <0064>, then "1 beginbfchar"
//                              with <0065>.
//   descriptorOfBasicFace      /Flags 69 = 4 + 1 (fixed pitch) + 64 (the angle is not 0; familyClass 0x0802 has the high
//                              byte 8, sans serif); the same face with familyClass 0x0102: 71; with 0x0A00: 77;
//                              /FontBBox [ 0 0 800 700 ]; /ItalicAngle -12; /Ascent 800; /Descent -200; /CapHeight
//                              660; /StemV 169; /FontWeight 700; /FontFamily (Test Sans).
//   descriptorOfRealFont       the face of LiberationSans-Regular.ttf (2048 units per em; "head" box -1114 -621 2666
//                              2007, "hhea" 1854 / -434, "OS/2" weight 400, class 0x0805, sCapHeight 1409, "post"
//                              angle 0, not fixed): /FontBBox [ -544 -304 1302 980 ], /Ascent 905, /Descent -212,
//                              /CapHeight 688, /StemV 96, /FontWeight 400, /Flags 4, /ItalicAngle 0.
//   descriptorRounding         a face of 2048 units per em with the box -11 -5 1001 1903, the ascender 1854, the
//                              descender 434 (positive in the file), no "OS/2": /FontBBox [ -6 -3 489 930 ] (-5.37
//                              down, -2.44 down, 488.77 up, 929.2 up); /Ascent 905 (905.27); /Descent -3 (no depth
//                              below the base line: the floor of the box, -2.44); /CapHeight 905; /StemV 0; no
//                              /FontWeight; /Flags 4. /Descent of the descender and the lowest point of the box:
//                              (-434, -5) -212; (-1, -5) -3 (-0.49 rounds to 0); (0, -5) -3; (0, 0) -1; (0, 7) -1.
//   nameWithoutPostScriptName  no "name" table and the family "Míša Sans 2": /BaseFont ends with "+MaSans2", /FontFamily
//                              the UTF-8 bytes of the family; no family either: "+Font" and no /FontFamily.
//   reducedObjects             createObjects(F, { 2, 4 }, R): /W [ 2 [ 250 ] 4 [ 900 ] ] and /DW 500 (the CIDs 1 and
//                              3, which the object has not, map to the glyph 0 of 500 units); the program has the
//                              glyphs 0, 1, 2, 3, 4 again (the glyph 4 needs 2 and 3); cidToGidMap 00 00 00 00 00 01
//                              00 00 00 04;
//                              /ToUnicode "2 beginbfchar" <0002> <0020>, <0004> <D83DDE00>. createObjects(F, { 1 },
//                              R): the program has the glyphs 0 and 2 only (numGlyphs 2), cidToGidMap 00 00 00 01, /W
//                              [ 1 [ 300 ] ], and its name differs from the name of the font of all four.
//   objectsRefused             createObjects with a CID 0, a CID above the glyphs of the font, the same CID twice,
//                              an empty list, or a face the subsetter refuses (TrueTypeTestFonts::Damage::
//                              ComponentIndex with a glyph 4): no value (five rows).
//   faceRefusals               createFace over the damaged tables NoGlyf (NoGlyphOutlines), Variable (VariableFont),
//                              NoHead (MissingTable), HeadMagic (InvalidTable): nullptr with that reason (four rows).
//   styleSynthesized           isStyleSynthesized(weight, isSlanted, info): (700, false, regular) true; (400, true,
//                              regular) true; (700, false, a face with weightClass 700) false; (700, false, macStyle 1)
//                              false; (700, false, fsSelection 0x0020) false; (400, true, macStyle 2) false; (400, true,
//                              fsSelection 0x0001) false; (400, true, fsSelection 0x0200) false; (700, true, macStyle 2
//                              and weightClass 400) true; (400, false, regular) false; (599, false, regular) false;
//                              (600, false, regular) true.
//   directObjectReadsAsFont    PDFFont::createFont(createDirectFontObject(objects), ...) is a Type 0 font: its
//                              descriptor has the program (fontFile2 == the decoded program); isEmbeddedFont of it is
//                              true; of the same font with /FontName /ABCDEF+TestSans-Bold false; of a Type 3 font and
//                              of nullptr false.
//   realFontReadsBack          the face of ":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf" (the tables by
//                              TrueTypeTestFonts::readFontFile; the glyphs of "A", " ", U+00A0, "Á" by QRawFont::
//                              fromData over the same bytes): the font made of it, read by PDFFont::createFont and
//                              realized (FreeType): the two-byte codes 0001 ... 0004 give the outlines of those
//                              glyphs of the whole file read the same way, and the widths of the font (getWidth of
//                              "hmtx": 1366 -> 666.9921875, 569 -> 277.83203125, 569 -> 277.83203125, 1366 ->
//                              666.9921875); the advance the realized font gives each glyph (the program, in the size
//                              100) is its width x 0.1 within 0.01 - the dictionary and the program agree. /DW 750 (the
//                              glyph 0, 1536 of 2048), the default width of the font read back; no CID 0 or 5 in /W.
//   shapeDifference            isShapeDifferent of "H" of 2048 units (1479; 168 0 1312 1409) at 1000 pixels: the same
//                              numbers - no; the advance 20 off either way or one side 20 outside - yes; 4.9 and 5
//                              off or outside - no, 5.1 - yes (the advance both ways, each side outside); a side
//                              inside of the box by 20, 300 or half of the glyph - no; at 500 pixels the halves - no,
//                              10 pixels outside - yes; unitsPerEm or the pixel size 0 - no; a glyph without an outline:
//                              no, unless the raw font draws one.
//
// =====================================================================================================================
// CONTRACT 4 - the write of the document
// =====================================================================================================================
//
// WHAT TODAY'S TYPE 3 WAY WRITES (read in the code, reported, NOT changed in this stage): a Type 3 fallback font
// only grows - every code point ever encoded in it keeps its glyph in every later version, also a character, which
// was typed and deleted again and one of a refused or an undone command; the document writer writes the newest version
// the written content reaches, WITH ALL OF THEM (/CharProcs, /Widths, /Differences, /ToUnicode in the order of first
// typing). A deleted text can be read from the written font.
//
// THE EMBEDDED FONTS: THE PROGRAM OF A REDUCED FONT HOLDS THE GLYPHS THE WRITTEN CONTENT USES AND NOTHING ELSE (and
// the glyph 0 and the components of those glyphs), and so do /W, /CIDToGIDMap and /ToUnicode. The fonts of a session
// keep every character typed (a CID never changes); the document writer reduces them at the write. A FONT IS WRITTEN
// AS THE SESSION HAS IT - with every character of its version, also one typed and deleted again - in these cases
// (known limits of the stage, item 93 of SECURITY_TODO.md; the help of the tool says so):
//   - it is PINNED (c below): a new object of the session, which is no container of the write (a form made of a
//     selection, MakeTransparencyGroup), or a replaced object names it;
//   - a show of it has no text items (PDFContentBuildOptions::layoutText off, b below): every CID of the newest
//     version is used;
//   - it is a font the provider does not know: pasted from another session or document, or pasted in the same session
//     after the version it was copied from was dropped (contract 5) - for the writer a font of the document;
//   - createObjects refuses the reduction (e below).
// The version of a command merged into the step before it, which the undo position takes for pending while a later
// step is undone, is reduced like every other one (getEmbeddedFonts gives every version, whose objects the session
// has).
//
//   prepareWrite(snapshot, containers) - called by PDFContentDocumentWriter in its step (1), after every check, with
//   the containers it writes (the hook of the skeleton in writeNewObjects; it is called for every write, a page
//   preview too). For each FONT of PDFContentEditSnapshot::embeddedFonts (the versions with the same
//   PDFContentEmbeddedFontVersion::font pointer are the versions of one font):
//     a  the NEWEST version N: the one with the largest glyphCount (of two equal ones the one with the larger object
//        number of references.font). Every other version v of the font: versions[v.font] = N.font - the writer renames
//        the Font entries the editor has added from v to N (N has every CID of v with the same glyph; no test of the
//        objects is needed, unlike the Type 3 versions).
//     b  USED = the CIDs of the glyph items (PDFContentTextItem::cid) of every TextShow node of the given containers
//        (the whole tree of each, every node once), whose font is a version of this font - the reference of the
//        source of PDFContentStateProperty::Font of the symbolic state of the node. A show of the font without text
//        items (PDFContentBuildOptions::layoutText off) makes ALL CIDs of N used. A CID above the glyphCount of N is
//        ignored.
//     c  PINNED: a new object of the snapshot other than the objects of the versions of this font themselves, or a
//        replaced object of the snapshot, refers directly to the font object of a version (PDFObjectUtils::
//        getDirectReferences; every object once - a form made of a selection names its fonts by reference and its
//        content is not a container). A pinned font is NOT reduced: nobody has read what such an object shows.
//     d  not pinned and USED not empty: createObjects(font, USED ascending, the references of N) replaces the six
//        objects of N in PDFContentEmbeddedFontWrite::newObjects (a copy of PDFContentEditSnapshot::newObjects;
//        isChanged true). The writer adds the objects the written content reaches from this map, so the font of the
//        file is the reduced one, at ONE object set per font of a session.
//     e  createObjects gives no value: the font stays as the session has it - a complete font with every character
//        typed. NEVER A FAILED WRITE, NEVER A MISSING GLYPH. The subsetter does not refuse the reduction: USED is a
//        part of the CIDs of N, whose glyphs it accepted when N was made, and it accepts every part of an accepted set
//        (contract 1: every glyph is checked on its own; a component too deep is a property of the glyph - the
//        height rule; the size of a part is not larger) over the same tables (the face of the font); the one way left
//        is an exception of the compression (PDFFlateDecodeFilter::compress).
//   A snapshot without embedded fonts: isChanged false, both maps empty, and the writer works on the snapshot as
//   before the stage.
//
// ONE FONT OBJECT PER FONT OF A SESSION in the written file (a) + d)). "Per face" holds with these two limits, as for
// the Type 3 fonts before: a request with more than MAXIMUM_EMBEDDED_CODES characters has a second font of the face,
// and two requests, which the system resolves to one face, have a font each.
//
// A SIGNED DOCUMENT (QE.3): the tool saves it incrementally, when the user chose so; the fonts are new objects of the
// builder (PDFDocumentBuilder::addObject in the step (1)), so the incremental save appends them like every new object
// - nothing of this contract is special for it (confirmed in PDFContentDocumentWriter::writeNewObjects: the new
// objects are added, no existing object is changed by them).
//
// BOUNDS of prepareWrite: the nodes of the given containers (each once), the new and the replaced objects of the
// snapshot (each once), the embedded fonts (each one createObjects).
//
// UNDO takes back nothing here: a write reads a snapshot.
//
// ROWS of contract 4 (UnitTestsContentFontEmbedding; the system font of the rows is the family the test registers
// from the repository - ContentTestFonts::registerEmbeddableFamily, "PDF4QT Test Sans", Regular only):
//
//   writtenFontHasUsedGlyphsOnly   a new text "ABC" in the family, "B" deleted again, the page written: the font of
//                                  the page has /W [ 1 [ 666.9921875 ] 3 [ 722.16796875 ] ] (A 1366, C 1479 of 2048),
//                                  /ToUnicode <0001> <0041> and <0003> <0043> and no entry of "B" (0042), cidToGidMap of
//                                  eight bytes with 00 00 at the CID 2; the program has three glyphs (the glyph 0, A,
//                                  C); the content shows <0001> and <0003>.
//   deletedTextLeavesNoFont        a new text typed and deleted, the page written with another change: the written
//                                  document has no new font object.
//   olderVersionEntriesNameNewest  two texts, the first one typed before a character of the second one made a new
//                                  version: both Font entries of the written page name ONE font object.
//   sharedByTwoPages               the same font used on two written pages: one font object; its glyphs are the union.
//   skippedPageKeepsGlyphsOut      the two pages, one of them in Options::skippedPages: the font has the glyphs of
//                                  the written page only.
//   pinnedFontIsNotReduced         a text of the font made a form (MakeTransparencyGroup) after a character of it
//                                  was deleted elsewhere: the written font has every CID of the session (the row pins
//                                  the known limit above).
//   mergedStepVersionIsReduced     "AB", "B" deleted, "X" and "Y" typed in one merged step, another step undone: the
//                                  version of "Y" is pending by the undo position, the text names it; the written font
//                                  /W [ 1 [ 666.9921875 ] 3 [ 666.9921875 666.9921875 ] ], no <0042>, four glyphs.
//   previewHasTheFont              writePagePreview: one Type 0 font with /FontFile2, reduced ("AB", "B" deleted: /W
//                                  [ 1 [ 666.9921875 ] ]); the text of the preview page read back is "A" and names that
//                                  font object; the font realized by the library draws the code 0001 with an outline.
//   incrementalSaveAppendsFont     a document written with PDFDocumentWriter in the incremental mode: the six objects
//                                  are in the appended part, no object of the original part changed.
//   typedTextReadsBack             "a b" with U+00A0 and "-" with U+00AD typed into a new text, written, the document
//                                  read again: PDFContentTextModel of the text gives exactly U+0061 U+0020 U+0062
//                                  U+00A0 U+002D U+00AD, six items with six different codes. (In Liberation Sans
//                                  the four space and hyphen characters have four glyphs - 3, 98, 16, 111; two code
//                                  points of ONE glyph are the row objectsOfFont, and the row sharedGlyphReadsBack: the
//                                  font F of contract 2 written as the font of a page "<0002> Tj <0003> Tj" and read
//                                  again gives U+0020 and U+00A0.)
//   textOutsideBasicPlane          a code point above U+FFFF of the family (the row asks the font for one; none: the
//                                  row uses the basic face of contract 2 instead of a system font) is read back as
//                                  that code point.
//   wordSpacingHasNoEffect         a new text "a b" with the word spacing 5 (SetTextProperties): the items have
//                                  isWordSpace false; the position of "b" is that of the text without word spacing.
//   invisibleNewTextIsFlagged      a script of an assistant: add_text in the family, then set_text_properties with
//                                  renderingMode 3 on it - ACCEPTED now (it was refused for a Type 3 text); the data
//                                  of the result have textsInvisibleCount 1 and the item of textsWritten "invisible":
//                                  true (the confirmation of an assistant's apply still flags it: PDFDocumentToolContent
//                                  counts the mode of the shows, whatever the font).
//
// =====================================================================================================================
// CONTRACT 5 - the clipboard and later sessions
// =====================================================================================================================
//
// THE CLIPBOARD (pdfcontentfragment.*: NOT CHANGED by this stage). A fragment deep-copies the resource objects its
// content reaches, a font of the session among them, AS THE SESSION HAS THEM - the Type 3 fallback fonts before the
// stage and the embedded fonts now. That is why every version of an embedded font is a complete, valid, compressed
// font of a file with a subset program, and why no object of a session ever holds more of a face than was typed.
//   - Pasted in the SAME SESSION (the same page or another one), while the session has the version it was copied
//     from: the paste finds the object of the fragment equal to the new object of the session at its source reference
//     and uses it (as before): the pasted text is a text of the provider's font, typing into it continues the font,
//     and the write gives one font. Pasted after that version was dropped (its typing undone and pushed over), the
//     objects are not equal any more: they are copied as a font the provider does not know - as below.
//   - Pasted into ANOTHER SESSION or ANOTHER DOCUMENT: the six objects are copied as new objects of that session. They
//     are a font the provider of that session does not know - for it a font of the document. It is written as it is:
//     with every character its version had in the source session (at most MAXIMUM_EMBEDDED_CODES), also one deleted
//     there. This is one of the cases of contract 4, in which a written font holds more than the written content uses;
//     the Type 3 fonts do the same. (Accepted by the owner; reducing a pasted font needs a font read back from its
//     objects and is not a part of this stage.)
//
// LATER SESSIONS. A document saved, opened again and typed into: the embedded font is a font of the document now.
// A character it has is written in it (step 1 of typing: its /ToUnicode gives the code, its program has the glyph, /W
// the width); a character it lacks goes to a NEW font of the provider (step 2: the request PDFContentFontRequest::
// similarToFont with that font - /FontFamily, /FontWeight and the flags of its descriptor name the family and the
// style). So the written file has a second subset of the same face with another tag. EXTENDING A SUBSET WRITTEN
// EARLIER IS OUT OF SCOPE OF THIS STAGE (the help of the tool says so in one sentence, contract 6).
//   /FontFamily is written as UTF-8 (by the Type 3 fonts before the stage too); the request similarToFont used to
//   read it as Latin-1, so a family with a character outside of ASCII resolved to another font of the system and
//   the second font would be of ANOTHER face. The provider reads the bytes as UTF-8, when they are valid UTF-8, else
//   as Latin-1 (PDFContentFontProvider, the family of a request similarToFont; the row familyOfNonAsciiName).
//   A text of a Type 3 fallback font written by the stages before (a document saved by them, or a face, which stays
//   Type 3) and typed into now: its characters are NOT converted (zadani.md 12.2); a character its font has stays in
//   it, a new one goes to a font of the provider - an embedded one, when the face is embeddable.
//
// ROWS of contract 5 (UnitTestsContentFontEmbedding):
//   pasteInSameSessionSharesFont      a new text copied (PDFContentFragment::create) and pasted on another page of
//                                     the session: both runs name fonts of the provider (isFallbackFont); the written
//                                     document has one font object for both pages.
//   pasteInOtherDocumentCopiesFont    the fragment placed into a session of another document: the text is drawn
//                                     (its font read back is a Type 0 font with a program, isEmbeddedFont true); the
//                                     provider of that session does not know it (isFallbackFont false); a character
//                                     typed into the pasted text, which the font lacks, is in a font of that provider.
//   reopenedDocumentGetsSecondFont    a text written, the document read again, "Z" typed into the text: two font
//                                     objects with different names (tags) and the same PostScript name behind the tag;
//                                     the first one unchanged, byte for byte.
//   familyOfNonAsciiName              the bytes "PDF4QT Te" C5 A1 "t Sans" read as UTF-8 and "PDF4QT Caf" E9 " Sans"
//                                     as Latin-1 (written again as C3 A9) by a request similarToFont; a family
//                                     registered under the name "PDF4QT Tešt Sans" (ContentTestFonts::registerFamily),
//                                     a text in it written, the document read again, a character the font lacks typed
//                                     into the text: the second font has the same PostScript name behind its tag. On a
//                                     platform, whose font database does not keep the name, the family is registered
//                                     under an ASCII name, the written /FontFamily gets the UTF-8 bytes by hand and the
//                                     name is a substitute of the family (the read side is the subject).
//   type3TextIsNotConverted           a text of a Type 3 fallback font (a bold request of the family: the style is
//                                     synthesized) typed into with a regular character of the family: the old glyphs
//                                     keep their Type 3 font and codes, the write keeps the Type 3 font object.

/// One character of an embedded font (contract 2): its CID is its position in PDFContentEmbeddedFont::glyphs plus 1
struct PDFContentEmbeddedGlyph
{
    char32_t codePoint = 0;     ///< The one code point of the CID
    quint16 sourceGlyph = 0;    ///< Its glyph in the face (never 0)
};

/// A face of a system font, whose subsets are embedded: its tables and what was read from them. Threads and
/// ownership: immutable after createFace, shared by a shared pointer (the provider, its fonts, the snapshots).
struct PDFContentEmbeddedFace
{
    PDFTrueTypeTables tables;       ///< The tables of the face (PDFTrueTypeSubsetter::getTableTags), read once
    PDFTrueTypeFaceInfo info;       ///< PDFTrueTypeSubsetter::readFaceInfo of them
    QString familyName;             ///< For /FontFamily and for a name without a PostScript name
};

using PDFContentEmbeddedFacePointer = std::shared_ptr<const PDFContentEmbeddedFace>;

/// An embedded font of a session at one moment: a face and the characters written in it so far. Threads and
/// ownership: immutable, shared by a shared pointer; the provider makes a new value, when the font gets a character.
struct PDFContentEmbeddedFont
{
    PDFContentEmbeddedFacePointer face;
    std::vector<PDFContentEmbeddedGlyph> glyphs;    ///< glyphs[i] is the CID i + 1; never shortened, never reordered
};

using PDFContentEmbeddedFontPointer = std::shared_ptr<const PDFContentEmbeddedFont>;

/// The references of the six objects of an embedded font (contract 2)
struct PDFContentEmbeddedFontReferences
{
    PDFObjectReference font;
    PDFObjectReference descendant;
    PDFObjectReference descriptor;
    PDFObjectReference fontFile;
    PDFObjectReference cidToGidMap;
    PDFObjectReference toUnicode;
};

/// The six objects of an embedded font (contract 2); they name each other by the references they were made for
struct PDFContentEmbeddedFontObjects
{
    PDFObject font;
    PDFObject descendant;
    PDFObject descriptor;
    PDFObject fontFile;
    PDFObject cidToGidMap;
    PDFObject toUnicode;
};

/// A version of an embedded font, which a session has (PDFContentEditSnapshot::embeddedFonts: by the reference of its
/// font object). Threads and ownership: an immutable value of a snapshot.
struct PDFContentEmbeddedFontVersion
{
    PDFContentEmbeddedFontPointer font;             ///< The font as the snapshot saw it; the SAME pointer for every version of one font
    size_t glyphCount = 0;                          ///< The version has the CIDs 1 ... glyphCount
    PDFContentEmbeddedFontReferences references;    ///< Its six objects (keys of PDFContentEditSnapshot::newObjects)
};

/// What the document writer writes instead of the fonts of a snapshot (contract 4)
struct PDFContentEmbeddedFontWrite
{
    bool isChanged = false;                                         ///< false: newObjects is empty and the writer takes PDFContentEditSnapshot::newObjects
    std::map<PDFObjectReference, PDFObject> newObjects;             ///< With isChanged: the new objects of the snapshot with the reduced fonts
    std::map<PDFObjectReference, PDFObjectReference> versions;      ///< The font object of an older version -> the font object of the newest version of its font
};

/// The font objects of an embedded subset of a TrueType font and what is written of them (the contracts 2, 4 and 5
/// above).
///
/// Threads and ownership: static and reentrant; it keeps nothing.
class PDF4QTLIBCORESHARED_EXPORT PDFContentFontEmbedding
{
public:
    PDFContentFontEmbedding() = delete;

    /// A face of tables (contract 2, "what makes a face embeddable", point 3).
    /// \param tables The tables of the face (QRawFont::fontTable of PDFTrueTypeSubsetter::getTableTags)
    /// \param familyName The family, as the provider names it
    /// \param error The reason of a refusal, None otherwise (may be nullptr)
    /// \returns nullptr for a face PDFTrueTypeSubsetter::readFaceInfo refuses
    static PDFContentEmbeddedFacePointer createFace(PDFTrueTypeTables tables, const QString& familyName, PDFTrueTypeSubsetError* error);

    /// The system synthesizes the style of a request over this face (contract 2, "the synthesized style")
    /// \param weight QRawFont::weight() of the raw font of the request
    /// \param isSlanted QRawFont::style() of it is not QFont::StyleNormal
    /// \param info The values of the tables of the same raw font
    static bool isStyleSynthesized(int weight, bool isSlanted, const PDFTrueTypeFaceInfo& info);

    /// The subset tag of a font program (contract 2, "the name"): six uppercase letters, without the plus sign
    static QByteArray getSubsetTag(const QByteArray& fontFile);

    /// The width of a glyph in thousandths of the em, not rounded (contract 2, "the widths"); 0 for unitsPerEm 0
    static PDFReal getWidth(quint16 advance, quint16 unitsPerEm);

    /// The six objects of a font with some of its CIDs (contract 2).
    /// \param font The font
    /// \param cids The CIDs the objects have: each from 1 to the count of the glyphs of the font, each once, at least one
    /// \param references The references the objects name each other by
    /// \returns no value for a list, which is not so, and when the subsetter refuses the glyphs
    static std::optional<PDFContentEmbeddedFontObjects> createObjects(const PDFContentEmbeddedFont& font, const std::vector<quint16>& cids, const PDFContentEmbeddedFontReferences& references);

    /// The font dictionary of the six objects with every reference replaced by the object itself: the object
    /// PDFFont::createFont reads without a document (as the provider reads its Type 3 fonts)
    static PDFObject createDirectFontObject(const PDFContentEmbeddedFontObjects& objects);

    /// A font written by this editor as an embedded subset (contract 2, "the name"): a Type 0 font, whose /FontName
    /// is six letters, a plus sign and a name, the letters being getSubsetTag of its own /FontFile2. false for nullptr.
    static bool isEmbeddedFont(const PDFFont* font);

    /// What the document writer writes instead of the embedded fonts of a snapshot (contract 4).
    /// \param snapshot The snapshot
    /// \param containers The containers the writer writes
    static PDFContentEmbeddedFontWrite prepareWrite(const PDFContentEditSnapshot& snapshot, const std::vector<PDFContentContainerPointer>& containers);

    // ---- additions of the fixes of stage E7 ----

    /// The system draws a glyph otherwise than the face has it (contract 2, "the synthesized style", the geometry): the
    /// advance differs by more than SHAPE_TOLERANCE thousandths of the em either way, or a side of the drawn box lies
    /// OUTSIDE of the box of the glyph header by more than that (a side inside of it by any amount is the same shape).
    /// \param metrics The glyph in the face (PDFTrueTypeSubsetter::readGlyphMetrics), in the units of the font
    /// \param unitsPerEm The units per em of the face (0: no answer, false)
    /// \param pixelSize The pixel size of the raw font of the request (0: no answer, false)
    /// \param advance The advance the raw font gives the glyph (QRawFont::advancesForGlyphIndexes), in pixels
    /// \param box The tight box of the outline the raw font gives the glyph (QPainterPath::boundingRect of QRawFont::
    ///            pathForGlyph: the extrema of its curves), in pixels, the y axis down
    static bool isShapeDifferent(const PDFTrueTypeGlyphMetrics& metrics, quint16 unitsPerEm, PDFReal pixelSize, PDFReal advance, const QRectF& box);

    /// The largest difference of isShapeDifferent, which still is the same shape, in thousandths of the em
    static constexpr PDFReal SHAPE_TOLERANCE = 5.0;
};

}   // namespace pdf

#endif // PDFCONTENTFONTEMBEDDING_H
