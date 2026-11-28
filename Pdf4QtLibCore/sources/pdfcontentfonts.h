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

// Edit Content, stage E2, package P21 (the core of the text). Plan: zadani_jadro.md 4.7 (the
// fallback fonts: PDFContentFontProvider, an extension of PDFEditorFallbackFontManager, one
// provider per session and per run, fonts shared between pages as indirect objects, fsType
// of the system font, a glyph, which no font has, is reported, never made empty), zadani.md QE.1
// (new and fallback text is a Type 3 font until stage E7), zadani_overeni.md S-68.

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
    PDFObjectReference font;        ///< The provisional reference of the Type 3 font (a new object of the session, PDFContentEditSession::addNewObject)
    PDFFontPointer fontPointer;     ///< The font read from that object (PDFFont::createFont): its widths, encoding and /ToUnicode are those of the object
    QByteArray code;                ///< The character code: one byte, PDFContentFontProvider::FIRST_CODE ... LAST_CODE (never 32: no word spacing applies to it)
    PDFReal width = 0.0;            ///< w0 in text space units for the font size 1 (the item of /Widths x the matrix 0.001 of the font)
};

/// The fallback fonts of one session (zadani_jadro.md 4.7): Type 3 fonts, whose glyph procedures
/// are the outlines of a system font (the extraction of PDFEditorFallbackFontManager), made for
/// the characters, which the font of a text cannot write.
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

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

}   // namespace pdf

#endif // PDFCONTENTFONTS_H
