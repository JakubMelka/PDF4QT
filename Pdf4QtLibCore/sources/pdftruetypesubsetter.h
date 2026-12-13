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

#ifndef PDFTRUETYPESUBSETTER_H
#define PDFTRUETYPESUBSETTER_H

#include "pdfglobal.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <vector>

namespace pdf
{

// Edit Content, stage E7, package P71a: a subset of a font with TrueType outlines. Plan: zadani.md 12.1 / 12.2 (QE.1),
// zadani_overeni.md chapter 6 (a font file is data from outside). The formats are those of the OpenType specification
// 1.9.1 ("The OpenType Font File", the tables "head", "hhea", "maxp", "hmtx", "loca", "glyf", "name", "OS/2", "post",
// "fvar") and of Apple's TrueType Reference Manual; what an embedded TrueType program of a CIDFontType2 holds is ISO
// 32000-2, 9.9.1, Table 124, the row FontFile2: "The font program shall include these tables: "glyf", "head", "hhea",
// "hmtx", "loca", and "maxp". The "cvt " (notice the trailing SPACE), "fpgm", and "prep" tables shall also be included
// if they are required by the font instructions."
//
// =====================================================================================================================
// CONTRACT 1 - the subset of a TrueType font
// =====================================================================================================================
//
// WHAT GOES IN. The tables of ONE face by their tags (PDFTrueTypeTables: four bytes each, "cvt " with its space) as
// plain bytes, and the indices of the wanted glyphs. The subsetter knows no QRawFont, no session and no document: the
// caller reads the tables (QRawFont::fontTable for each tag of PDFTrueTypeSubsetter::getTableTags). A table, which the
// face does not have, is missing in the map or empty - both mean "no table".
//
// WHAT COMES OUT. readFaceInfo: the values of the face a font descriptor and a font provider need
// (PDFTrueTypeFaceInfo), read from the tables and not rounded. createSubset: a font file with the glyph 0, the wanted
// glyphs and the glyphs they are composed of (PDFTrueTypeSubset::fontFile), the source index of every glyph of the
// subset and its advance. readGlyphMetrics: of ONE glyph its advance ("hmtx", as for a glyph of the subset) and the box
// of its glyph header (xMin, yMin, xMax, yMax of "glyf", in font units, not rounded); a glyph with an empty range has
// hasOutline false and the box 0 0 0 0. It makes the checks 1 - 5, then 7 for its index (InvalidGlyphIndex), then of
// check 8 only the range of the glyph (offsets of "loca" ascending and inside of "glyf", the length 0 or at least 10
// bytes - so the header lies inside of the glyph); the components of a composite glyph are not read (its box is the
// one of its header, which the font's tools compute over the components). The work is constant. A caller compares
// the shape of a glyph drawn by another reader with the face (pdfcontentfontembedding.h, the synthesized style).
//
// EVERY NUMBER of a font file is big-endian. A number is read only after its offset and its size were compared with
// the size of its table (in 64-bit arithmetic: no sum of an offset and a length can overflow); a font, which fails a
// check, is refused with the reason of the check and is never read past a table. No check trusts another table: the
// count of "maxp" is compared with the sizes of "hmtx" and "loca", an offset of "loca" with the size of "glyf".
//
// THE TABLES READ (the offset of a field is in parentheses; u16 / i16 / u32 are unsigned and signed numbers):
//
//   "head" (at least 54 bytes): checkSumAdjustment u32 (8), magicNumber u32 (12) = 0x5F0F3CF5, unitsPerEm u16 (18)
//     from 16 to 16384, xMin i16 (36), yMin i16 (38), xMax i16 (40), yMax i16 (42), macStyle u16 (44; the bit 0 bold,
//     the bit 1 italic), indexToLocFormat i16 (50) = 0 or 1.
//   "maxp" (at least 32 bytes): version u32 (0) = 0x00010000, numGlyphs u16 (4) at least 1.
//   "hhea" (at least 36 bytes): ascender i16 (4), descender i16 (6), numberOfHMetrics u16 (34) from 1 to numGlyphs.
//   "hmtx" (at least 4 x numberOfHMetrics + 2 x (numGlyphs - numberOfHMetrics) bytes): numberOfHMetrics records
//     (advanceWidth u16, leftSideBearing i16), then one leftSideBearing i16 for each further glyph. The advance of a
//     glyph g < numberOfHMetrics is the advanceWidth of its record, of any other glyph the advanceWidth of the LAST
//     record; its left side bearing is in its record or, for g >= numberOfHMetrics, the i16 at 4 x numberOfHMetrics +
//     2 x (g - numberOfHMetrics).
//   "loca" (at least (numGlyphs + 1) x 2 bytes for indexToLocFormat 0, x 4 bytes for 1): numGlyphs + 1 offsets into
//     "glyf" - u16 values, which are the offsets DIVIDED BY TWO (format 0), or u32 offsets (format 1). The glyph g is
//     the bytes [offset g, offset g + 1) of "glyf"; an empty range is a glyph without an outline.
//   "glyf", one glyph (at least 10 bytes, when its range is not empty): numberOfContours i16 (0), xMin, yMin, xMax,
//     yMax i16 (2 - 8). numberOfContours >= 0 is a SIMPLE glyph: its bytes are copied as they are and not read
//     further. numberOfContours < 0 is a COMPOSITE glyph: from the offset 10 component records follow, each
//         flags u16, glyphIndex u16,
//         the arguments: 2 x i16 (4 bytes) with the flag ARG_1_AND_2_ARE_WORDS (0x0001), else 2 x i8 (2 bytes),
//         the scale: 2 bytes with WE_HAVE_A_SCALE (0x0008), else 4 bytes with WE_HAVE_AN_X_AND_Y_SCALE (0x0040), else
//         8 bytes with WE_HAVE_A_TWO_BY_TWO (0x0080), else nothing (the three flags are tested in this order),
//     and another record follows while the flag MORE_COMPONENTS (0x0020) is set. A record is 6 to 16 bytes long.
//     Behind the last record, when IT has the flag WE_HAVE_INSTRUCTIONS (0x0100): a count u16 and that many bytes.
//     Every record, the count and the instructions must lie inside of the glyph; bytes of the glyph behind them
//     (padding) are allowed. No other flag changes a size.
//   "cvt ", "fpgm", "prep": not read, copied.
//   "fvar": only whether the face has it.
//   "OS/2" (copied into a subset as it is; for readFaceInfo each field only, when the table is long enough for it;
//     else its value below): usWeightClass u16 (4; else
//     0), fsType u16 (8; else 0), sFamilyClass i16 (30; else 0), fsSelection u16 (62; else 0), sCapHeight i16 (88) -
//     only when the version u16 (0) is at least 2 and the table has at least 90 bytes (else hasCapHeight false).
//   "post" (at least 16 bytes; else the angle 0 and not fixed pitch): italicAngle i32 (4), a 16.16 fixed number (the
//     value divided by 65536 is the angle in degrees), isFixedPitch u32 (12), not 0 = fixed pitch.
//   "name" (format 0 or 1; else no name): format u16 (0), count u16 (2), stringOffset u16 (4), then count records of 12
//     bytes at 6 + 12 x i: platformID, encodingID, languageID, nameID, length, offset (u16 each); the string of a
//     record is the bytes [stringOffset + offset, stringOffset + offset + length) of the table. At most
//     MAXIMUM_NAME_RECORDS records are read (a table with more gives no name); a record, which lies outside of the
//     table, whose string lies outside of it, is longer than MAXIMUM_NAME_LENGTH bytes or (UTF-16) has an odd length,
//     is skipped. The names wanted are the nameID 6 (the PostScript name) and the nameID 1 (the family). For each the
//     FIRST record in the table of the best class is taken: (a) platform 3, encoding 1, language 0x0409, (b) platform
//     3, encoding 1 or 10, (c) platform 0, (d) platform 1 with the encoding 0; (a) - (c) are UTF-16BE, (d) is one
//     byte per character (a byte above 0x7E or below 0x20 becomes "?"). Not found: an empty string.
//
// WHAT IS REFUSED, IN THIS ORDER (the first check, which fails, gives the reason; both functions make the checks 1 -
// 5, createSubset the others too). "Refused" means for the caller: THIS FACE STAYS A TYPE 3 FONT, as before stage E7
// - never a failed write of a page.
//
//   1  NoGlyphOutlines    no "glyf" table (a font with CFF outlines, a bitmap font).
//   2  VariableFont       an "fvar" table (the file holds the default shape only: the owner's decision of 2026-12-13).
//   3  TableTooLarge      "cvt ", "fpgm", "prep" or "OS/2" above MAXIMUM_HINTING_TABLE_SIZE (they are copied into
//                         every subset); any other table of getTableTags above MAXIMUM_TABLE_SIZE.
//   4  MissingTable       no "head", "hhea", "maxp", "hmtx" or "loca".
//   5  InvalidTable       "head", "maxp", "hhea" too short or with a field outside of the range named above (tested in
//                         this order: head - length, magicNumber, unitsPerEm, indexToLocFormat; maxp - length,
//                         version, numGlyphs; hhea - length, numberOfHMetrics), then "hmtx" too short, then "loca"
//                         too short.
//   6  TooManyGlyphs      more than MAXIMUM_WANTED_GLYPHS wanted indices (the list may hold an index twice).
//   7  InvalidGlyphIndex  a wanted index not below numGlyphs.
//   8  InvalidGlyph       a glyph of the subset, whose offsets in "loca" descend or end behind "glyf", which is 1 to 9
//                         bytes long, or - a composite glyph - which has a record, a count or instructions outside of
//                         itself, a component index not below numGlyphs, or more than MAXIMUM_COMPONENTS records.
//   9  CompositeCycle     a glyph is a component of itself, directly or through other glyphs.
//  10  CompositeTooDeep   a glyph of the subset has a chain of components longer than MAXIMUM_COMPONENT_DEPTH below it
//                         (a wanted glyph is at the depth 0, its components at 1; the height of a glyph is the longest
//                         chain of components below it, of a glyph without components 0): a glyph met at the depth d
//                         is refused, when d + its height > MAXIMUM_COMPONENT_DEPTH.
//  11  SubsetTooLarge     the font file would be longer than MAXIMUM_SUBSET_SIZE. The check is made twice: during the
//                         walk for "glyf" alone (after each glyph is checked, the padded lengths of the glyphs so far)
//                         - so it may come before a failure of the checks 8 - 10 of a glyph later in the walk order -,
//                         and after the walk for the whole file.
//
//   The glyphs are walked for the checks 8 - 11 in this order: the glyph 0 and the wanted glyphs ascending by their
//   index, each one depth first, its components in the order of their records; the first failure ends the walk. A
//   glyph is checked whole (check 8: its range, all of its records, the count, the instructions), then its length
//   is added for check 11, before the walk goes into its first component. Taking a component, the depth is tested
//   first (the depth of the component above MAXIMUM_COMPONENT_DEPTH: CompositeTooDeep - the bound of the recursion),
//   then whether the glyph is on the current path (CompositeCycle), then a glyph not done before is walked, and then
//   the component - done before or just now - is tested with its height (depth + height above the limit:
//   CompositeTooDeep). A cycle longer than the depth limit is refused as too deep, a shorter one as a cycle. A glyph
//   done before is not read again, but its height counts at every depth it is met: the refusal for depth is a
//   property of a wanted glyph, not of the walk. So for the checks 8 - 10 a set of wanted glyphs is refused exactly
//   when one of its glyphs is (wanted alone), and every subset of an accepted set is accepted (the reason may differ
//   with the order of the walk); check 11 alone is a property of the whole set.
//
// THE CLOSURE over the components is a walk over a graph read from outside: ONE visited set for the whole call (a
// glyph done is never read again - a component shared by two composites is read once and is in the subset once), the
// glyphs on the current path are marked (a glyph met again on its own path is the cycle), the heights of the glyphs
// done are kept (one byte per glyph of the face, beside the visited set), the depth is bounded.
//
// THE NUMBERING. The glyphs of the subset are the glyph 0, the wanted glyphs and every glyph the walk reached, ONCE
// each, ASCENDING BY THEIR SOURCE INDEX; the glyph 0 of the source is the glyph 0 of the subset. The subset index of
// a glyph is its position in that list (PDFTrueTypeSubset::sourceGlyphs). The numbering is not kept: a font of 60 000
// glyphs gives a "loca" of a few entries. (The character codes of a PDF never depend on it: the CIDFont has a
// /CIDToGIDMap stream, contract 2 of pdfcontentfontembedding.h.)
//
// THE FONT FILE WRITTEN (PDFTrueTypeSubset::fontFile):
//
//   - the offset table (12 bytes): sfntVersion u32 = 0x00010000, numTables u16, searchRange u16 = 16 x the largest
//     power of two not above numTables, entrySelector u16 = the exponent of that power, rangeShift u16 = 16 x
//     numTables - searchRange;
//   - the table records (16 bytes each), ASCENDING BY THEIR TAG as bytes ("OS/2", "cvt ", "fpgm", "glyf", "head",
//     "hhea", "hmtx", "loca", "maxp", "prep" - "OS/2" first: 'O' 0x4F is below every lowercase letter): tag,
//     checksum u32, offset u32 from the start of the file, length u32 WITHOUT padding;
//   - the tables IN THE ORDER OF THEIR RECORDS, the first one right behind the records, each beginning at a multiple
//     of four and padded with zero bytes to a multiple of four - the last one too.
//   - The checksum of a table is the sum of its u32 words (the table padded with zeros) modulo 2^32; the one of
//     "head" is computed with checkSumAdjustment = 0. checkSumAdjustment is then 0xB1B0AFBA minus the sum of the u32
//     words of the whole file (with checkSumAdjustment = 0), modulo 2^32 - so the words of the finished file sum up to
//     0xB1B0AFBA.
//
//   The tables:
//     "glyf"   the glyphs of the subset in their order; each is the bytes of its source range, padded with zero
//              bytes to a multiple of FOUR; in a composite glyph the glyphIndex of every record is replaced by the
//              subset index of that glyph and NOTHING else changes (flags, arguments, scales, instructions). A glyph
//              without an outline has no bytes.
//     "loca"   the offsets of the glyphs of the subset and the length of "glyf" (count + 1 entries): format 0 (u16,
//              offset / 2), when the length of "glyf" is at most 131070, else format 1 (u32).
//     "hmtx"   one record (advanceWidth, leftSideBearing) per glyph of the subset, with the advance and the left
//              side bearing the SOURCE gives that glyph (see "hmtx" above); no trailing bearings.
//     "head"   the first 54 bytes of the source with checkSumAdjustment and indexToLocFormat (the format of the
//              written "loca") replaced.
//     "hhea"   the first 36 bytes of the source with numberOfHMetrics = the count of the glyphs of the subset.
//     "maxp"   the first 32 bytes of the source with numGlyphs = that count (the other maxima stay: they are upper
//              bounds).
//     "cvt ", "fpgm", "prep"   each as it is, when the source has it (a non-empty table); the hinting they carry is
//              the reason to embed TrueType outlines at all.
//     "OS/2"   as it is, when the source has it (a non-empty table, at most MAXIMUM_HINTING_TABLE_SIZE - check 3). It
//              carries fsType, the embedding permissions of the font, and OpenType 1.9.1 ("OS/2", fsType) says that
//              "when embedding a font into a document, applications must not modify the embedding permissions and
//              restrictions indicated in this field" - without the table a reader of the embedded program would see
//              no restriction. ISO 32000-2, 9.9.1 allows it (it forbids only "cmap" for a CIDFont). It names no glyph
//              index; its character ranges and maxima stay true as upper bounds for a subset.
//   No other table is written (Table 124 asks for no other): no "cmap" - the codes of the PDF reach the glyphs through
//   /CIDToGIDMap (9.7.4.2: "the Type 2 CIDFont dictionary shall contain a CIDToGIDMap entry that maps CIDs to the glyph
//   indices"; 9.9.1: with a CIDFont dictionary the "cmap" table "is not needed and shall
//   not be present") -, no "name", "post", "vhea", "vmtx".
//
// BOUNDS. A table accepted: MAXIMUM_HINTING_TABLE_SIZE ("cvt ", "fpgm", "prep", "OS/2"), MAXIMUM_TABLE_SIZE (the
// others). The wanted glyphs: MAXIMUM_WANTED_GLYPHS; the glyphs of a face: 65535 (a u16). The work of one
// createSubset: the checks 1 - 5 (constant, they read the heads of the tables), then each glyph of the subset is read
// once (its "loca" entries, its bytes, at most MAXIMUM_COMPONENTS records) and written once, and "OS/2", "cvt ",
// "fpgm", "prep" are copied - the walk is bounded by MAXIMUM_SUBSET_SIZE (it stops, when the glyphs read so far are
// longer: so a walk reads at most MAXIMUM_SUBSET_SIZE bytes of glyphs plus the one glyph that crosses it, every
// record at least 6 of those bytes), the rest is proportional to the size of the written file plus the wanted list;
// never to the size of the source "glyf", "loca" or "hmtx" (but for the two arrays of numGlyphs bytes of the walk).
// readFaceInfo: constant but for the records of "name" (at most MAXIMUM_NAME_RECORDS). readGlyphMetrics: constant.
//
// THREADS AND UNDO. Static functions, reentrant, no state: any thread. Nothing here is a part of undo.
//
// ROWS (UnitTestsTrueTypeSubsetter; the fonts are built by UnitTests/truetypetestfonts.h, whose head describes the
// basic font and each damaged one; every expected value is worked out by hand there or in the row):
//
//   basicSubsetBytes             createSubset(basic font, { 4 }) is None; fontFile == TrueTypeTestFonts::
//                                getBasicSubsetFile() byte for byte (456 bytes); sourceGlyphs { 0, 2, 3, 4 }; advances
//                                { 500, 300, 600, 900 }.
//   subsetOfNothingHasGlyphZero  createSubset(basic font, { }) is None; sourceGlyphs { 0 }; "maxp" numGlyphs 1, "hhea"
//                                numberOfHMetrics 1, "loca" 0, 18 (the glyph 0 is 34 bytes, padded to 36), "hmtx" 500 50.
//   wantedTwiceAndUnordered      createSubset(basic font, { 5, 3, 5, 0 }): sourceGlyphs { 0, 3, 5 }; advances { 500, 600,
//                                900 } (the glyph 5 has no long metric: the advance of the last record, 900; its left
//                                side bearing 10 from the trailing array).
//   emptyGlyphKept               createSubset(basic font, { 1 }): sourceGlyphs { 0, 1 }; "loca" 0, 18, 18; "hmtx" 500 50
//                                250 0.
//   sharedComponentOnce          the font createSharedComponentDescription, wanted { 2, 3 }: sourceGlyphs { 0, 2, 3, 4 };
//                                the component of both composites is the subset glyph 3.
//   componentRecordSizes         the font createComponentSizesDescription, wanted { 3 }: sourceGlyphs { 0, 1, 2, 3 }; the
//                                glyph 3 of the subset is the 56 source bytes (the header 10, the records 6 + 10 + 10
//                                + 16, the count 2, the instructions 2; a multiple of four: no padding) - the indices
//                                1, 2, 1, 2 at the offsets 12, 18, 28, 38 of the glyph, the instructions 4B 4B at 54.
//                                A second font with an unused rectangle inserted as the glyph 1 (the components name
//                                the glyphs 2, 3, 2, 3 there), wanted { 4 }: sourceGlyphs { 0, 2, 3, 4 }, the glyph 3
//                                of the subset has the indices 1, 2, 1, 2 at those offsets and every other byte of it
//                                equals the source glyph.
//   longLocaWhenLarge            a font of 41 glyphs, the glyphs 1 ... 40 simple glyphs of 800 points each (the builder:
//                                10 + 2 + 2 + 800 + 3200 = 4014 bytes, padded 4016), all wanted: "glyf" is 36 + 40 x 4016
//                                = 160676 bytes > 131070: "head" indexToLocFormat 1, "loca" 42 u32 entries, the last one
//                                160676. With the glyphs 1 ... 32 wanted: 36 + 32 x 4016 = 128548: format 0.
//   shortLocaFromLongSource      the basic font with Description::isLongLoca: the subset of { 4 } is getBasicSubsetFile()
//                                (the format of the source "loca" does not reach the subset).
//   hintingTablesCopied          the basic font without "fpgm": the subset has eight tables, no "fpgm", numTables 8,
//                                searchRange 128, entrySelector 3, rangeShift 0; "cvt " and "prep" byte for byte. The
//                                basic font with "OS/2" (its nine tables and "OS/2"): ten tables, searchRange 128,
//                                entrySelector 3, rangeShift 32.
//   fileChecksum                 for the subsets of three fonts (the basic one, the basic one read back from its file,
//                                the font of the repository): the offset table (nine tables, ten for the font of the
//                                repository with its "OS/2"), the u32 words of the file sum up to 0xB1B0AFBA, every
//                                offset is a multiple of four, the records ascend by their tag, the length of the file
//                                is the offset of the last table plus its padded length.
//   os2Copied                    the basic font with createOs2Table(400, 8, 0x0040, 0x0805, 700), wanted { 4 }: the file
//                                byte for byte (568 bytes, worked out by an independent computation: "OS/2" the first
//                                of ten records at 172 with 96 bytes); the subset read back by readFaceInfo has fsType
//                                8; without "OS/2" (or with an empty one) the subset is getBasicSubsetFile().
//   chainDepthAccepted           createChainDescription(16), wanted the glyph 17: None, 18 glyphs.
//   chainDepthRefused            createChainDescription(17), wanted the glyph 18: CompositeTooDeep.
//   cycleRefused                 createCycleDescription(false), wanted { 1 }: CompositeCycle; (true), wanted { 1 }:
//                                CompositeCycle; (true), wanted { 2 }: None (the cycle is not reached).
//   depthIsPropertyOfGlyph       a font, whose glyph 19 has a chain of 17 below it through the composite 2, which the
//                                glyph 3 also uses: { 19 }, { 3, 19 }, { 2, 19 } all CompositeTooDeep; the glyph 18 (the
//                                height 16) alone and with 3: None.
//   depthOfSharedComponent       a font, whose glyph 20 has a chain of 17 below it ending in the composite 2: { 20 } and
//                                { 2, 20 } CompositeTooDeep; { 19 } and { 2, 19 }: None.
//   refusal rows, one per reason and defect, each TrueTypeTestFonts::createDamagedTables(d) with the wanted glyph its
//   comment names ({ 4 } where it names none):
//     refusedNoGlyf (NoGlyphOutlines), refusedVariable (VariableFont), refusedNoHead / NoHhea / NoMaxp / NoHmtx /
//     NoLoca (MissingTable), refusedHeadTruncated / HeadMagic / HeadUnitsPerEmZero / HeadLocaFormat / MaxpTruncated /
//     MaxpVersion / MaxpNoGlyphs / HheaTruncated / HheaNoMetrics / HheaTooManyMetrics / HmtxTruncated / LocaTruncated
//     (InvalidTable), refusedLocaPastGlyf / LocaDescending / GlyfTruncated / GlyphHeaderTruncated / ComponentPastGlyph
//     / ComponentMoreWithoutRecord / ComponentIndex / ComponentInstructionsCount / ComponentInstructionsPast
//     (InvalidGlyph); and by hand: refusedGlyphIndex (the basic font, wanted { 6 }: InvalidGlyphIndex),
//     refusedTooManyGlyphs (a wanted list of 65536 zeros: TooManyGlyphs), refusedTableTooLarge (a "cvt ", "fpgm",
//     "prep" or "OS/2" of MAXIMUM_HINTING_TABLE_SIZE + 1 bytes: TableTooLarge; of exactly that size: None;
//     MAXIMUM_TABLE_SIZE has no row - a test allocates no hundreds of megabytes), refusedSubsetTooLarge (a font of 131
//     glyphs of about 66 KiB, whose even glyphs are all the same range of 64 KiB: 4 copies None; 64 copies - "glyf"
//     exactly MAXIMUM_SUBSET_SIZE - refused after the walk, 65 refused during the walk; 65 copies and the odd glyph
//     129, whose "loca" descends: SubsetTooLarge, not InvalidGlyph - the check during the walk comes first),
//     refusedOrder (a font with "fvar" and no "glyf": NoGlyphOutlines; with "fvar" and no "head": VariableFont). For
//     every refusal: the subset given is left as it was. A defect of a glyph, which is not asked for, refuses nothing
//     (the row untouchedDefect: LocaPastGlyf with the wanted { 4 } is None).
//   faceInfoBasic                readFaceInfo(basic font + "OS/2" createOs2Table(700, 8, 0x0020, 0x0802, 660) + "post"
//                                createPostTable(-12 degrees, true) + "name" createNameTable("Test Sans", "Bold",
//                                "TestSans-Bold")): unitsPerEm 1000, numGlyphs 6, the box 0 0 800 700, macStyle 0,
//                                ascender 800, descender -200, weightClass 700, fsType 8, fsSelection 0x0020,
//                                familyClass 0x0802, hasCapHeight with 660, italicAngle -12.0, isFixedPitch,
//                                postScriptName "TestSans-Bold", familyName "Test Sans".
//   faceInfoWithoutOptionalTables  the basic font alone: weightClass 0, fsType 0, no cap height, the angle 0, empty names.
//   faceInfoShortOs2             an "OS/2" of 10 bytes: weightClass and fsType read, fsSelection 0, no cap height; of the
//                                version 1 and 96 bytes: no cap height.
//   faceInfoNameClasses          a "name" table with the PostScript name in a Macintosh record (platform 1) in front
//                                of a Windows record: the Windows one wins; with only the Macintosh one: its bytes; a
//                                record, whose string ends behind the table: skipped; an odd UTF-16 length: skipped;
//                                MAXIMUM_NAME_RECORDS + 1 records: no name.
//   realFontOutlines             a font of the repository (":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf",
//                                a resource of the library; its tables by TrueTypeTestFonts::readFontFile): the subset of
//                                the glyphs of "A", "g", "Á" and U+00A0 (their indices asked of QRawFont::fromData over
//                                the same bytes; the row first checks, that the glyph of "Á" is a composite one in the
//                                source - numberOfContours -1 - and that its components are in the subset) is read
//                                back by an independent reader: a Type 0 font with /Identity-H, /CIDToGIDMap /Identity
//                                and the subset as /FontFile2, realized by PDFFont / PDFRealizedFont (FreeType). For
//                                every glyph i >= 1 of the subset (the two-byte code i) its outline equals the outline
//                                of the glyph sourceGlyphs[i] of the same kind of PDF font over the WHOLE file, and so
//                                does its advance. (No expected number is copied from a run: both sides are read by
//                                the same reader from two different files. The library draws nothing for the code 0 -
//                                the CID 0 -, so the glyph 0 is compared by its bytes in "glyf". The helper showCodes
//                                of tst_truetypetestfontstest.cpp is the model of such a font.)
//   realFontEveryGlyph           the same font, every glyph wanted: None; numGlyphs of the subset equals the source;
//                                "glyf" of the subset is, glyph by glyph, the source bytes (padded).
//   glyphMetricsOfBasicFont      readGlyphMetrics of the basic font: the glyph 0 500 / [50 0 450 700], 1 250 / no
//                                outline and the box 0, 3 600 / [0 0 500 500], 4 900 / [100 0 800 700] (the header of
//                                the composite), 5 900 / [10 10 400 400] (behind the long metrics); the glyph 4 of
//                                Damage::ComponentIndex: None (the components are not read).
//   glyphMetricsRefused          NoHead MissingTable, Variable VariableFont, HmtxTruncated InvalidTable, the index 6 and
//                                65535 InvalidGlyphIndex, GlyphHeaderTruncated (2), LocaDescending (3), LocaPastGlyf
//                                (5), GlyfTruncated (5) InvalidGlyph - the metrics untouched; the glyph 4 of
//                                LocaPastGlyf: None.
//
// The damaged family of the tests of the fonts of a session (UnitTests/contenttestfonts.h, "PDF4QT Test Damaged") is
// the font of the repository, whose composite glyph 131 names the glyph numGlyphs: readFaceInfo None, createSubset of
// the glyph 131 InvalidGlyph, of every other glyph None (the row damagedFamily of UnitTestsTrueTypeTestFonts).
//
// What the rows cannot show and the review reads: that no table is read before its size was checked (every refusal
// row runs under ASan with a table, which ends exactly at the last valid byte).

/// The tables of one face by their tags: four bytes ("head", "cvt "); a missing or an empty table = the face has none
using PDFTrueTypeTables = std::map<QByteArray, QByteArray>;

/// Why a face is refused (contract 1, in the order of the checks); None = not refused
enum class PDFTrueTypeSubsetError
{
    None,
    NoGlyphOutlines,
    VariableFont,
    TableTooLarge,
    MissingTable,
    InvalidTable,
    TooManyGlyphs,
    InvalidGlyphIndex,
    InvalidGlyph,
    CompositeCycle,
    CompositeTooDeep,
    SubsetTooLarge
};

/// What a font descriptor and a font provider need of a face (contract 1, "THE TABLES READ"): the values of the
/// tables as they are, in the units of the font. Threads and ownership: a plain value.
struct PDFTrueTypeFaceInfo
{
    quint16 unitsPerEm = 0;         ///< "head"
    quint16 numGlyphs = 0;          ///< "maxp"
    qint16 xMin = 0;                ///< "head": the box of all glyphs
    qint16 yMin = 0;
    qint16 xMax = 0;
    qint16 yMax = 0;
    quint16 macStyle = 0;           ///< "head": the bit 0 bold, the bit 1 italic
    qint16 ascender = 0;            ///< "hhea"
    qint16 descender = 0;           ///< "hhea" (negative below the base line)
    quint16 weightClass = 0;        ///< "OS/2" usWeightClass; 0 = not known
    quint16 fsType = 0;             ///< "OS/2"; 0 without the table (no restriction is stated)
    qint16 familyClass = 0;         ///< "OS/2" sFamilyClass: the high byte is the class (1 - 5 and 7 serifs, 8 sans serif, 10 scripts)
    quint16 fsSelection = 0;        ///< "OS/2": the bit 0 italic, the bit 5 bold, the bit 9 oblique
    bool hasCapHeight = false;      ///< "OS/2" of the version 2 and above
    qint16 capHeight = 0;           ///< "OS/2" sCapHeight, with hasCapHeight
    double italicAngle = 0.0;       ///< "post": degrees counterclockwise from the vertical (negative for a font leaning to the right)
    bool isFixedPitch = false;      ///< "post"
    QString postScriptName;         ///< "name", nameID 6; empty = none
    QString familyName;             ///< "name", nameID 1; empty = none
};

/// A subset (contract 1). Threads and ownership: a plain value.
struct PDFTrueTypeSubset
{
    QByteArray fontFile;                ///< The font file: "OS/2", "cvt ", "fpgm", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "prep"
    std::vector<quint16> sourceGlyphs;  ///< For each glyph of the subset its index in the source, ascending; the first one is 0
    std::vector<quint16> advances;      ///< For each glyph of the subset its advance width in the units of the font ("hmtx")
};

/// The metrics of one glyph as the face gives them (contract 1, readGlyphMetrics), in the units of the font.
/// Threads and ownership: a plain value.
struct PDFTrueTypeGlyphMetrics
{
    quint16 advance = 0;        ///< "hmtx": the advance width
    qint16 xMin = 0;            ///< "glyf": the box of the glyph header; 0 without an outline
    qint16 yMin = 0;
    qint16 xMax = 0;
    qint16 yMax = 0;
    bool hasOutline = false;    ///< false for a glyph with an empty range in "loca"
};

/// The subset of a font with TrueType outlines (contract 1 above).
///
/// Threads and ownership: static and reentrant; it keeps nothing.
class PDF4QTLIBCORESHARED_EXPORT PDFTrueTypeSubsetter
{
public:
    PDFTrueTypeSubsetter() = delete;

    /// The largest table accepted
    static constexpr qsizetype MAXIMUM_TABLE_SIZE = qsizetype(256) * 1024 * 1024;

    /// The largest "cvt ", "fpgm", "prep" and "OS/2" table accepted (they are copied into every subset, and a session
    /// holds one subset per version of a font: pdfcontentfonts.h, contract 3, "THE COST")
    static constexpr qsizetype MAXIMUM_HINTING_TABLE_SIZE = qsizetype(128) * 1024;

    /// The longest list of wanted glyphs (an index may be there more than once)
    static constexpr size_t MAXIMUM_WANTED_GLYPHS = 65535;

    /// The deepest nesting of components: a wanted glyph is at the depth 0, its components at 1
    static constexpr int MAXIMUM_COMPONENT_DEPTH = 16;

    /// The component records of one composite glyph
    static constexpr int MAXIMUM_COMPONENTS = 4096;

    /// The longest font file written (a version of a font holds at most 256 characters, contract 3: their glyphs, the
    /// components of them and the copied tables of a real font fit many times over)
    static constexpr qsizetype MAXIMUM_SUBSET_SIZE = qsizetype(4) * 1024 * 1024;

    /// The records of a "name" table read, and the longest string of one taken
    static constexpr int MAXIMUM_NAME_RECORDS = 4096;
    static constexpr int MAXIMUM_NAME_LENGTH = 1024;

    /// The tags of the tables the two functions read, in the order a caller asks its font for them: "head", "hhea",
    /// "maxp", "hmtx", "loca", "glyf", "cvt ", "fpgm", "prep", "OS/2", "post", "name", "fvar"
    static std::vector<QByteArray> getTableTags();

    /// The values of a face (the checks 1 - 5 of the contract).
    /// \param tables The tables of the face
    /// \param info The values; left as it is, when the face is refused (may not be nullptr)
    /// \returns None, or the reason the face is refused
    static PDFTrueTypeSubsetError readFaceInfo(const PDFTrueTypeTables& tables, PDFTrueTypeFaceInfo* info);

    /// The subset of a face with the glyph 0, the wanted glyphs and their components (all checks of the contract).
    /// \param tables The tables of the face
    /// \param glyphs The indices of the wanted glyphs in the face, in any order
    /// \param subset The subset; left as it is, when the face is refused (may not be nullptr)
    /// \returns None, or the reason the face is refused
    static PDFTrueTypeSubsetError createSubset(const PDFTrueTypeTables& tables, const std::vector<quint16>& glyphs, PDFTrueTypeSubset* subset);

    /// A name of a reason for a log and for the message of a failed test row ("NoGlyphOutlines", ...); never shown to
    /// the user and not translated
    static const char* getErrorName(PDFTrueTypeSubsetError error);

    /// The advance and the box of one glyph (contract 1, readGlyphMetrics): the checks 1 - 5, then InvalidGlyphIndex,
    /// then InvalidGlyph for the range of the glyph. The components of a composite glyph are not read: its box is the
    /// one of its glyph header.
    /// \param tables The tables of the face
    /// \param glyph The index of the glyph in the face
    /// \param metrics The metrics; left as they are, when the face or the glyph is refused (may not be nullptr)
    /// \returns None, or the reason the face or the glyph is refused
    static PDFTrueTypeSubsetError readGlyphMetrics(const PDFTrueTypeTables& tables, quint16 glyph, PDFTrueTypeGlyphMetrics* metrics);
};

}   // namespace pdf

#endif // PDFTRUETYPESUBSETTER_H
