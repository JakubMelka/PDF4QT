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

#ifndef PDFSTANDARDFONTMETRICS_H
#define PDFSTANDARDFONTMETRICS_H

#include "pdffont.h"
#include "pdfglobal.h"

#include <QByteArray>

#include <map>
#include <optional>

namespace pdf
{

// Edit Content, stage E2, package P21 (the core of the text). Plan: zadani.md 12.4, the part
// about reading the widths (PDFStandardFontMetrics: the widths of the glyphs of the 14 standard
// fonts by the glyph name, read from the lines "C ... ; WX ... ; N ... ;" of the AFM files; only
// for a Type 1 font of a standard name without /Widths; immutable after a one-time protected
// load, read by any thread without a lock; no kerning, no bounding boxes).
//
// The data: the resources ":/afm/<FontName>.afm" of Pdf4QtLibCore (afm.qrc; the 14 files of
// Pdf4QtLibCore/afm, byte for byte as Adobe published them - never changed, never converted to
// a table in C++; ":/afm/MustRead.html" is their license and stays in the same .qrc). The file
// names are the PostScript names of the fonts: Courier, Courier-Bold, Courier-BoldOblique,
// Courier-Oblique, Helvetica, Helvetica-Bold, Helvetica-BoldOblique, Helvetica-Oblique, Symbol,
// Times-Bold, Times-BoldItalic, Times-Italic, Times-Roman, ZapfDingbats.

/// The widths of the glyphs of the 14 standard fonts from the AFM files of Adobe (zadani.md 12.4).
///
/// Units: a width is WX of the AFM file, thousandths of the text space unit for the font size 1
/// (the unit of /Widths, ISO 32000-2, 9.6.2.1); getCodeWidth gives w0 in text space units (WX /
/// 1000), the unit of PDFContentTextItem::width.
///
/// Threads and ownership: static. The first call of any function reads all 14 files once (a
/// function-local static, whose initialization the language makes thread-safe); the data are
/// immutable afterwards and read by any thread without a lock. A file, which cannot be read,
/// gives a font without widths (every query of it has no value).
class PDF4QTLIBCORESHARED_EXPORT PDFStandardFontMetrics
{
public:
    PDFStandardFontMetrics() = delete;

    /// Limits of the parser (parseWidths). The AFM files are resources of the library, not data
    /// of a document; the limits only bound the work for an input given to parseWidths directly.
    static constexpr qsizetype MAXIMUM_DATA_SIZE = 1 << 20;     ///< Bytes of one file; a larger input gives no width
    static constexpr qsizetype MAXIMUM_NAME_LENGTH = 128;       ///< A longer glyph name is not a glyph of the table

    /// The PostScript name of a standard font, which is the name of its AFM file
    /// (":/afm/<name>.afm"); empty for StandardFontType::Invalid
    static QByteArray getFontName(StandardFontType font);

    /// WX of the glyph of the name in the AFM file of the font (thousandths of the text space unit).
    /// \returns no value for StandardFontType::Invalid, for a name, for which the file has no line
    ///          "C <code> ; WX <width> ; N <name> ; ...", and when the file cannot be read
    static std::optional<PDFReal> getGlyphWidth(StandardFontType font, const QByteArray& glyphName);

    /// The number of the glyphs with a width in the AFM file of the font (0 for Invalid and for a
    /// file, which cannot be read)
    static size_t getGlyphCount(StandardFontType font);

    /// The AFM widths apply to the font (zadani.md 12.4): a font of the subtype Type1 (not MMType1,
    /// not TrueType, not Type 3 or Type 0) with the name of a standard font - also one of the
    /// alternative names PDFFont::createFont recognizes (ArialMT, TimesNewRomanPSMT, ...), so
    /// PDFSimpleFont::getStandardFontType is not Invalid - whose dictionary has no /Widths (no code
    /// has a width in it: PDFSimpleFont::hasGlyphAdvance is false for every code 0 - 255). A font
    /// with /Widths uses its dictionary, never the table.
    static bool isUsedFor(const PDFFont* font);

    /// w0 of a single-byte character code in text space units for the font size 1 (WX / 1000):
    /// the code -> the encoding of the font including /Differences -> the glyph name -> the width of
    /// the AFM file of its standard font type. The glyph name of a code is its name of /Differences,
    /// else its name in the base encoding by ISO 32000-2, Annex D.2 (PDFEncoding::getLatinGlyphName of
    /// PDFSimpleFont::getBaseEncodingType: StandardEncoding, MacRomanEncoding, WinAnsiEncoding - 267
    /// of WinAnsiEncoding is periodcentered, 240 is space), else the name of PDFSimpleFont::
    /// getGlyphNames (a code the table does not assign - the unused codes of WinAnsiEncoding map to
    /// the bullet by its note 3 -, and the other encodings: Symbol, ZapfDingbats).
    /// \returns no value, when isUsedFor is false, the code is above 255, the code has no glyph
    ///          name (.notdef included), or the AFM file has no glyph of that name - such a glyph has
    ///          no width: its text is edited as a whole only
    static std::optional<PDFReal> getCodeWidth(const PDFFont* font, unsigned int code);

    /// Reads the widths of an AFM file: the lines between "StartCharMetrics" and
    /// "EndCharMetrics", each of the form "C <code> ; WX <width> ; N <name> ; ..." (the keys in any
    /// order, separated by ";"; also the key W0X; a line without WX / W0X or without N is no
    /// glyph). Kerning, bounding boxes and every other key are not read. The first width of
    /// a name counts.
    /// Bound of the work: the input is at most MAXIMUM_DATA_SIZE bytes (a larger one gives an empty
    /// table), one pass over the lines.
    /// \returns the widths by the glyph name (thousandths of the text space unit); empty for an
    ///          input without such lines
    static std::map<QByteArray, PDFReal> parseWidths(const QByteArray& afmData);
};

}   // namespace pdf

#endif // PDFSTANDARDFONTMETRICS_H
