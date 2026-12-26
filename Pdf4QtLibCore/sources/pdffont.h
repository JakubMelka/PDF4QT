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

#ifndef PDFFONT_H
#define PDFFONT_H

#include "pdfglobal.h"
#include "pdfencoding.h"
#include "pdfobject.h"

#include <QFont>
#include <QMutex>
#include <QTransform>
#include <QPainterPath>
#include <QSharedPointer>

#include <set>
#include <vector>
#include <mutex>
#include <optional>
#include <functional>
#include <unordered_map>

class QPainterPath;

namespace pdf
{
class PDFDocument;
class PDFModifiedDocument;
class PDFRenderErrorReporter;
class PDFFontCMap;

using CID = unsigned int;
using GID = unsigned int;

using GlyphIndices = std::array<GID, 256>;
using GlyphNames = std::array<QByteArray, 256>;

enum class TextRenderingMode
{
    Fill = 0,
    Stroke = 1,
    FillStroke = 2,
    Invisible = 3,
    FillClip = 4,
    StrokeClip = 5,
    FillStrokeClip = 6,
    Clip = 7
};

class ITreeFactory
{
public:
    virtual ~ITreeFactory() = default;

    virtual void pushItem(QStringList texts) = 0;
    virtual void addItem(QStringList texts) = 0;
    virtual void popItem() = 0;
};

/// Outline of a glyph of a realized font. The outline is immutable - it is created,
/// when the glyph is loaded, and it is never changed. It consists of plain data only,
/// it holds no object with shared or lazily evaluated data (such as a painter path,
/// whose functions marked as const store bounding rectangles and data of the paint
/// engine into the data, which can be shared with other painter paths). So a single
/// outline can be read by more threads at once. Painter path is not shared - each
/// user creates its own painter path from the outline, see function \createPath.
class PDF4QTLIBCORESHARED_EXPORT PDFGlyphOutline
{
public:
    explicit PDFGlyphOutline() = default;

    /// Creates the outline from a painter path. Path is not stored
    /// in the outline, only its elements are copied.
    /// \param path Path
    explicit PDFGlyphOutline(const QPainterPath& path);

    /// Returns true, if the outline has nothing to paint (the same
    /// condition, as for the empty painter path).
    bool isEmpty() const { return m_isEmpty; }

    /// Returns the bounding rectangle of the outline (in the coordinate system
    /// of the outline). Rectangle is computed, when the outline is created.
    const QRectF& getBoundingRect() const { return m_boundingRect; }

    /// Returns the identifier of the outline. Each outline created from a painter path
    /// gets its own identifier, which is never used again (also when the outline does
    /// not exist anymore), so it can be a key of data created from the outline - unlike
    /// the address of the outline. Copies of the outline have the same shape and the same
    /// identifier. Outline created without a path has the identifier zero.
    quint64 getId() const { return m_id; }

    /// Creates a new painter path with the outline transformed by the matrix.
    /// Created path shares no data with the outline, or with other paths created
    /// by this function, so it can be freely used by the calling thread.
    /// \param matrix Transformation of the outline
    QPainterPath createPath(const QTransform& matrix) const;

private:
    std::vector<QPainterPath::Element> m_elements;
    QRectF m_boundingRect;
    quint64 m_id = 0;
    Qt::FillRule m_fillRule = Qt::OddEvenFill;
    bool m_isEmpty = true;
};

/// Item of the text sequence (either single character, or advance)
struct TextSequenceItem
{
    inline explicit TextSequenceItem() = default;
    inline explicit TextSequenceItem(const PDFGlyphOutline* glyph, QChar character, PDFReal advance, CID cid) : glyph(glyph), character(character), textCharacter(character), advance(advance), cid(cid) { }
    inline explicit TextSequenceItem(PDFReal advance) : character(), advance(advance) { }
    inline explicit TextSequenceItem(const QByteArray* characterContentStream, QChar character, PDFReal advance, uint cid) : characterContentStream(characterContentStream), character(character), textCharacter(character), advance(advance), cid(cid) { }

    inline bool isContentStream() const { return characterContentStream; }
    inline bool isCharacter() const { return glyph; }
    inline bool isAdvance() const { return advance != 0.0; }
    inline bool isNull() const { return !isCharacter() && !isAdvance(); }

    /// Outline of the glyph. It is owned by the realized font, which created the text
    /// sequence, so the font must be alive, while this pointer is used. Outline is
    /// shared by all threads, which use the font.
    const PDFGlyphOutline* glyph = nullptr;
    const QByteArray* characterContentStream = nullptr;

    /// Character of the code by /ToUnicode, else by the encoding of the font. It is also a key
    /// of the glyph: the real text drawing paints the glyph of this character and
    /// PDFFont::encodeCharacter turns it back to the code. For the text of the page use
    /// \p textCharacter.
    QChar character;

    /// Character of the code for the text of the page (the text layout, the extracted text).
    /// It is \p character, except for a code with a glyph name of /Differences (or of the built-in
    /// encoding of a font program), which the encoding does not know as a whole, but which
    /// the Adobe Glyph List Specification maps (one.oldstyle is 1, uni0041.smcp is A): such a
    /// name is no key of a glyph, it only says the text - PDFSimpleFont::getTextUnicode,
    /// PDFType3Font::getTextUnicode. One code unit as \p character: a text of more code units
    /// is given by PDFFont::getEncodingText only (such a code has no character here, or the
    /// ligature of the names f_f, f_i, f_f_i, f_f_l).
    QChar textCharacter;

    PDFReal advance = 0;
    CID cid = 0;

    /// Character code read from the string of the text showing operator (ISO 32000-2, 9.4.3): the
    /// bytes of the code as a big-endian number (the byte itself in a simple and in a Type 3 font,
    /// the code matched by the CMap in a Type 0 font). It is not the CID.
    unsigned int code = 0;

    /// Number of bytes of the string, which form \p code (1 in a simple and in a Type 3 font, 1 to 4 in
    /// a Type 0 font). Zero for an item, which comes from no character code: a number of the array
    /// of the operator TJ.
    unsigned int codeLength = 0;

    /// The word spacing applies to this item (ISO 32000-2, 9.3.3): the single-byte character code 32,
    /// never a code of more bytes, whatever its Unicode value or its low byte is
    inline bool isWordSpace() const { return codeLength == 1 && code == 32; }
};

struct TextSequence
{
    std::vector<TextSequenceItem> items;
};

constexpr bool isTextRenderingModeFilled(TextRenderingMode mode)
{
    switch (mode)
    {
        case TextRenderingMode::Fill:
        case TextRenderingMode::FillClip:
        case TextRenderingMode::FillStroke:
        case TextRenderingMode::FillStrokeClip:
            return true;

        default:
            return false;
    }
}

constexpr bool isTextRenderingModeStroked(TextRenderingMode mode)
{
    switch (mode)
    {
        case TextRenderingMode::Stroke:
        case TextRenderingMode::FillStroke:
        case TextRenderingMode::StrokeClip:
        case TextRenderingMode::FillStrokeClip:
            return true;

        default:
            return false;
    }
}

constexpr bool isTextRenderingModeClipped(TextRenderingMode mode)
{
    switch (mode)
    {
        case TextRenderingMode::Clip:
        case TextRenderingMode::FillClip:
        case TextRenderingMode::StrokeClip:
        case TextRenderingMode::FillStrokeClip:
            return true;

        default:
            return false;
    }
}

enum class FontType
{
    Invalid,
    Type0,
    Type1,
    MMType1,
    TrueType,
    Type3
};

/// Standard Type1 fonts
enum class StandardFontType
{
    Invalid,
    TimesRoman,
    TimesRomanBold,
    TimesRomanItalics,
    TimesRomanBoldItalics,
    Helvetica,
    HelveticaBold,
    HelveticaOblique,
    HelveticaBoldOblique,
    Courier,
    CourierBold,
    CourierOblique,
    CourierBoldOblique,
    Symbol,
    ZapfDingbats
};

/// Returns builtin encoding for the standard font
static constexpr PDFEncoding::Encoding getEncodingForStandardFont(StandardFontType standardFont)
{
    switch (standardFont)
    {
        case StandardFontType::Symbol:
            return PDFEncoding::Encoding::Symbol;

        case StandardFontType::ZapfDingbats:
            return PDFEncoding::Encoding::ZapfDingbats;

        default:
            return PDFEncoding::Encoding::Standard;
    }
}

struct PDF4QTLIBCORESHARED_EXPORT CIDSystemInfo
{
    QByteArray registry;
    QByteArray ordering;
    int supplement = 0;
};

struct PDF4QTLIBCORESHARED_EXPORT FontDescriptor
{
    bool isEmbedded() const { return !fontFile.isEmpty() || !fontFile2.isEmpty() || !fontFile3.isEmpty(); }

    /// Returns embedded font data, or nullptr, if font is not embedded
    const QByteArray* getEmbeddedFontData() const;

    bool isFixedPitch() const { return flags & 1 << 0; }
    bool isSerif() const { return flags & 1 << 1; }
    bool isSymbolic() const { return flags & 1 << 2; }
    bool isScript() const { return flags & 1 << 3; }
    bool isNonSymbolic() const { return flags & 1 << 5; }
    bool isItalic() const { return flags & 1 << 6; }
    bool isAllCap() const { return flags & 1 << 16; }
    bool isSmallCap() const { return flags & 1 << 17; }
    bool isForceBold() const { return flags & 1 << 18; }

    QByteArray fontName;
    QByteArray fontFamily;
    QFont::Stretch fontStretch = QFont::AnyStretch;
    PDFReal fontWeight = 400.0;
    PDFInteger flags = 0;
    QRectF boundingBox;
    PDFReal italicAngle = 0.0;
    PDFReal ascent = 0.0;
    PDFReal descent = 0.0;
    PDFReal leading = 0.0;
    PDFReal capHeight = 0.0;
    PDFReal xHeight = 0.0;
    PDFReal stemV = 0.0;
    PDFReal stemH = 0.0;
    PDFReal avgWidth = 0.0;
    PDFReal maxWidth = 0.0;
    PDFReal missingWidth = 0.0;

    /// Byte array with Type 1 font program (embedded font)
    QByteArray fontFile;

    /// Byte array with TrueType font program (embedded font)
    QByteArray fontFile2;

    /// Byte array with font program, whose format is defined by the Subtype array
    /// in the font dictionary.
    QByteArray fontFile3;

    /// Character set
    QByteArray charset;
};

class PDFFont;

using PDFFontPointer = QSharedPointer<PDFFont>;

/// Texts of the character codes of a simple or of a Type 3 font by the glyph names of its
/// encoding (Adobe Glyph List Specification, section 2). Plain data, which PDFFont::createFont
/// fills and nobody changes afterwards.
struct PDFFontEncodingTexts
{
    /// Character of each code for the text of the page (TextSequenceItem::textCharacter),
    /// a null character = none
    encoding::EncodingTable characters = { };

    /// Texts of the codes, whose glyph name maps to more than one UTF-16 code unit
    /// (PDFFont::getEncodingText)
    std::map<unsigned int, QString> texts;
};

class PDFRealizedFont;
class IRealizedFontImpl;

using PDFRealizedFontPointer = QSharedPointer<PDFRealizedFont>;

struct CharacterInfo
{
    GID gid = 0;
    QChar character;
};
using CharacterInfos = std::vector<CharacterInfo>;

/// Font, which has fixed pixel size. It is programmed as PIMPL, because we need
/// to remove FreeType types from the interface (so we do not include FreeType in the interface).
class PDF4QTLIBCORESHARED_EXPORT PDFRealizedFont
{
public:
    ~PDFRealizedFont();

    /// Fills the text sequence by interpreting byte array according font data and
    /// produces glyphs for the font.
    /// \param byteArray Array of bytes to be interpreted
    /// \param textSequence Text sequence to be filled
    /// \param reporter Error reporter
    void fillTextSequence(const QByteArray& byteArray, TextSequence& textSequence, PDFRenderErrorReporter* reporter);

    /// Return true, if we have horizontal writing system
    bool isHorizontalWritingSystem() const;

    /// Adds information about the font into tree item
    void dumpFontToTreeItem(ITreeFactory* treeFactory) const;

    /// Returns postscript name of the font
    QString getPostScriptName() const;

    /// Returns character info
    CharacterInfos getCharacterInfos() const;

    /// Creates new realized font from the standard font. If font can't be created,
    /// then exception is thrown.
    static PDFRealizedFontPointer createRealizedFont(PDFFontPointer font, PDFReal pixelSize, PDFRenderErrorReporter* reporter);

private:
    /// Constructs new realized font
    explicit PDFRealizedFont(IRealizedFontImpl* impl) : m_impl(impl) { }

    IRealizedFontImpl* m_impl;
};

struct PDFEncodedText
{
    QByteArray encodedText;
    QString errorString;
    bool isValid = false;
};

/// Base  class representing font in the PDF file
class PDF4QTLIBCORESHARED_EXPORT PDFFont
{
public:
    explicit PDFFont(CIDSystemInfo CIDSystemInfo, QByteArray fontId, FontDescriptor fontDescriptor);
    virtual ~PDFFont() = default;

    /// Returns the font type
    virtual FontType getFontType() const = 0;

    /// Returns ToUnicode mapping (or nullptr, if font has no mapping to unicode)
    virtual const PDFFontCMap* getToUnicode() const { return nullptr; }

    /// Text of a character code by /ToUnicode of the font (ISO 32000-2, 9.10.3): one or more UTF-16
    /// code units - a character, a surrogate pair of a character outside of the basic multilingual
    /// plane or a sequence of characters (a ligature). Empty, when the font has no /ToUnicode or the
    /// code is not mapped by it: the encoding of a simple font, a predefined CMap or a character
    /// collection is not asked here (unlike the character of a text sequence). The result does
    /// not depend on the realized font, the function is safe for more threads.
    /// \param code Character code (TextSequenceItem::code)
    /// \param codeLength Number of bytes of the code (TextSequenceItem::codeLength), 0 = any
    virtual QString getToUnicodeText(unsigned int code, unsigned int codeLength) const;

    /// Text of a character code by the encoding of a simple or of a Type 3 font; /ToUnicode is not
    /// asked here (the text of a code is the one of getToUnicodeText and, when that is empty,
    /// this one - ISO 32000-2, 9.10.2). A code with a glyph name of /Differences has the character
    /// string of the name by the Adobe Glyph List Specification, section 2
    /// (PDFNameToUnicode::getUnicodeTextForName): one or more UTF-16 code units - one.oldstyle
    /// is "1", f_i is "fi", u1F600 is a surrogate pair. Another code of a simple font has the
    /// character of its base encoding. Empty: no text - a name, which maps to nothing (.notdef,
    /// a made-up name), a code without a name in a Type 3 font, every code of a Type 0 font, and
    /// a text longer than MAXIMUM_ENCODING_TEXT_LENGTH. The text layout and the extracted text
    /// have one character per glyph (TextSequenceItem::textCharacter), only this function gives
    /// a text of more code units. The result does not depend on the realized font, the function
    /// is safe for more threads.
    /// \param code Character code (TextSequenceItem::code)
    /// \param codeLength Number of bytes of the code (TextSequenceItem::codeLength), 0 = any
    virtual QString getEncodingText(unsigned int code, unsigned int codeLength) const;

    /// The longest text of one character code by its glyph name, in UTF-16 code units (a limit
    /// against a hostile name, not a limit of a standard - as
    /// PDFFontCMap::MAXIMUM_TO_UNICODE_TEXT_LENGTH): a name of a longer text gives no text
    static constexpr qsizetype MAXIMUM_ENCODING_TEXT_LENGTH = 256;

    /// Returns cmap for font character encoding
    virtual const PDFFontCMap* getCMap() const { return nullptr; }

    /// Returns font descriptor
    const FontDescriptor* getFontDescriptor() const { return &m_fontDescriptor; }

    /// Returns CID system info
    const CIDSystemInfo* getCIDSystemInfo() const { return &m_CIDSystemInfo; }

    /// Adds information about the font into tree item
    virtual void dumpFontToTreeItem(ITreeFactory* treeFactory) const { Q_UNUSED(treeFactory); }

    /// Creates font from the object. If font can't be created, exception is thrown.
    /// \param object Font dictionary
    /// \param fontId Font ID
    /// \param document Document
    static PDFFontPointer createFont(const PDFObject& object, QByteArray fontId, const PDFDocument* document);

    /// Tries to read font descriptor from the object
    /// \param fontDescriptorObject Font descriptor dictionary
    /// \param document Document
    static FontDescriptor readFontDescriptor(const PDFObject& fontDescriptorObject, const PDFDocument* document);

    /// Tries to read CID SystemInfo from the object
    /// \param cidSystemInfoObject CID System Info dictionary
    /// \param document Document
    static CIDSystemInfo readCIDSystemInfo(const PDFObject& cidSystemInfoObject, const PDFDocument* document);

    /// Returns font id from the font dictionary
    QByteArray getFontId() const;

    /// Encodes text into font encoding. Text is processed by unicode code points,
    /// characters, which cannot be encoded, are reported in the error string.
    PDFEncodedText encodeText(const QString& text) const;

    /// Encodes a single unicode code point into font encoding. Returns empty
    /// byte array, if the code point cannot be encoded by this font.
    virtual QByteArray encodeCharacter(char32_t codePoint) const = 0;

protected:
    CIDSystemInfo m_CIDSystemInfo;
    FontDescriptor m_fontDescriptor;
    QByteArray m_fontId;
};

/// Simple font, see PDF reference 1.7, chapter 5.5. Simple fonts have encoding table,
/// which maps single-byte character to the glyph in the font.
class PDF4QTLIBCORESHARED_EXPORT PDFSimpleFont : public PDFFont
{
    using BaseClass = PDFFont;

public:
    explicit PDFSimpleFont(CIDSystemInfo cidSystemInfo,
                           QByteArray fontId,
                           FontDescriptor fontDescriptor,
                           QByteArray name,
                           QByteArray baseFont,
                           PDFInteger firstChar,
                           PDFInteger lastChar,
                           std::vector<PDFReal> widths,
                           PDFEncoding::Encoding encodingType,
                           encoding::EncodingTable encoding,
                           encoding::EncodingTable toUnicode,
                           bool hasToUnicode,
                           StandardFontType standardFontType,
                           GlyphIndices glyphIndices,
                           GlyphNames glyphNames);
    virtual ~PDFSimpleFont() override = default;

    PDFEncoding::Encoding getEncodingType() const { return m_encodingType; }
    const encoding::EncodingTable* getEncoding() const { return &m_encoding; }
    const GlyphIndices* getGlyphIndices() const { return &m_glyphIndices; }
    const GlyphNames* getGlyphNames() const { return &m_glyphNames; }

    /// Character of the code by /ToUnicode, else by the encoding table (getEncoding). It is
    /// the character of TextSequenceItem::character and a key of the glyph: where the glyph
    /// of a code is found by its character (a font, which is not embedded, a "cmap" of
    /// a TrueType font, the real text drawing), it is found by this one, and encodeCharacter
    /// turns it back to the code. For the text of the page use getTextUnicode (the two differ
    /// only in an embedded font).
    QChar getUnicode(CID cid) const;

    /// Character of the code for the text of the page (TextSequenceItem::textCharacter):
    /// /ToUnicode, else the glyph name of /Differences mapped by the Adobe Glyph List
    /// Specification (getEncodingText, when it has one code unit), else the encoding table. It
    /// differs from getUnicode for a name of an embedded font, which the encoding table does
    /// not know as a whole: one.oldstyle is 1 here and no character there (the glyph of the
    /// code is the one named one.oldstyle of the font program, never the glyph of the
    /// character 1). In a font, which is not embedded, the two are the same: its substitute is
    /// asked by characters, so the character 1 is the key of the glyph too. A name, whose
    /// text has more code
    /// units, has no character here - but the ligature of the glyph list of the library for
    /// the whole names f_f, f_i, f_f_i and f_f_l (their texts are "ff", "fi", "ffi", "ffl").
    QChar getTextUnicode(CID cid) const;

    /// Returns the glyph advance (or zero, if glyph advance is invalid): the item of /Widths, a
    /// number (ISO 32000-2, 9.6.2.1, Table 109 - a real number is a width as well as an integer)
    PDFReal getGlyphAdvance(size_t index) const;

    /// The font dictionary has a width for the character code: the code is inside of /FirstChar
    /// ... /LastChar and /Widths has an item for it - the condition, under which getGlyphAdvance
    /// returns the item (a width 0 of the dictionary is a width). False = the dictionary gives
    /// no width for the code: /MissingWidth of the font descriptor applies, when the font has
    /// one (ISO 32000-2, 9.8.1, Table 120; getFontDescriptor()->missingWidth).
    bool hasGlyphAdvance(size_t index) const
    {
        const size_t min = static_cast<size_t>(m_firstChar);
        const size_t max = static_cast<size_t>(m_lastChar);
        return index >= min && index <= max && index - min < m_widths.size();
    }

    /// /FirstChar and /LastChar of the font dictionary (the code of the first item of /Widths
    /// and the last code, which may have one)
    PDFInteger getFirstChar() const { return m_firstChar; }
    PDFInteger getLastChar() const { return m_lastChar; }

    /// Returns the assigned standard font (or invalid, if font is not standard)
    StandardFontType getStandardFontType() const { return m_standardFontType; }

    virtual QByteArray encodeCharacter(char32_t codePoint) const override;

    virtual void dumpFontToTreeItem(ITreeFactory* treeFactory) const override;

    virtual QString getToUnicodeText(unsigned int code, unsigned int codeLength) const override;

    /// Sets the mapping read from /ToUnicode of the font dictionary (createFont). The font keeps
    /// it only for getToUnicodeText: the characters of the font come from the table given to the
    /// constructor as before, and getToUnicode of a simple font stays nullptr (Document Report
    /// reads it as "no mapping of its own").
    void setToUnicodeTextMap(PDFFontCMap toUnicodeTextMap);

    virtual QString getEncodingText(unsigned int code, unsigned int codeLength) const override;

    /// Sets the texts of the codes by the glyph names (createFont). Without them the texts are
    /// the characters of the encoding table given to the constructor.
    void setEncodingTexts(PDFFontEncodingTexts encodingTexts);

    /// The encoding the glyph names of the codes without a name of /Differences come from (ISO 32000-2,
    /// 9.6.5.1): the encoding named by /Encoding or by its /BaseEncoding, else the encoding of the
    /// standard font (set by createFont). Invalid, when createFont did not set it (the built-in
    /// encoding of a font program, a font not made by createFont). PDFStandardFontMetrics takes the
    /// glyph name of such a code from the name table of this encoding (PDFEncoding::getLatinGlyphName).
    PDFEncoding::Encoding getBaseEncodingType() const { return m_baseEncodingType; }

    /// The glyph name of the code (getGlyphNames) is a name of /Differences
    bool isDifferencesGlyphName(size_t code) const { return code < m_isDifferencesGlyphName.size() && m_isDifferencesGlyphName[code]; }

    /// Sets the base encoding and the codes with a name of /Differences (createFont)
    void setBaseEncoding(PDFEncoding::Encoding baseEncodingType, const std::array<bool, 256>& isDifferencesGlyphName);

protected:
    QByteArray m_name;
    QByteArray m_baseFont;
    PDFInteger m_firstChar;
    PDFInteger m_lastChar;
    std::vector<PDFReal> m_widths;
    PDFEncoding::Encoding m_encodingType;
    encoding::EncodingTable m_encoding;
    encoding::EncodingTable m_toUnicode;
    bool m_hasToUnicode;
    GlyphIndices m_glyphIndices;
    GlyphNames m_glyphNames;
    StandardFontType m_standardFontType; ///< Type of the standard font (or invalid, if it is not a standard font)
    QSharedPointer<const PDFFontCMap> m_toUnicodeTextMap; ///< /ToUnicode of the font dictionary for getToUnicodeText, nullptr = none; immutable after createFont
    QSharedPointer<const PDFFontEncodingTexts> m_encodingTexts; ///< Texts of the codes by the glyph names, nullptr = the characters of m_encoding; immutable after createFont
    PDFEncoding::Encoding m_baseEncodingType = PDFEncoding::Encoding::Invalid; ///< The encoding /Differences are laid on (getBaseEncodingType); immutable after createFont
    std::array<bool, 256> m_isDifferencesGlyphName = { }; ///< The codes, whose glyph name is a name of /Differences; immutable after createFont
};

class PDFType1Font : public PDFSimpleFont
{
    using BaseClass = PDFSimpleFont;

public:
    explicit PDFType1Font(FontType fontType,
                          QByteArray fontId,
                          CIDSystemInfo cidSystemInfo,
                          FontDescriptor fontDescriptor,
                          QByteArray name,
                          QByteArray baseFont,
                          PDFInteger firstChar,
                          PDFInteger lastChar,
                          std::vector<PDFReal> widths,
                          PDFEncoding::Encoding encodingType,
                          encoding::EncodingTable encoding,
                          encoding::EncodingTable toUnicode,
                          bool hasToUnicode,
                          StandardFontType standardFontType,
                          GlyphIndices glyphIndices,
                          GlyphNames glyphNames);
    virtual ~PDFType1Font() override = default;

    virtual FontType getFontType() const override;
    virtual void dumpFontToTreeItem(ITreeFactory* treeFactory) const override;

private:
    FontType m_fontType;
};

class PDF4QTLIBCORESHARED_EXPORT PDFTrueTypeFont : public PDFSimpleFont
{
public:
    using PDFSimpleFont::PDFSimpleFont;

    virtual FontType getFontType() const override;
};

/// Font cache which caches both fonts, and realized fonts. Cache has individual limit
/// for fonts, and realized fonts.
class PDF4QTLIBCORESHARED_EXPORT PDFFontCache
{
public:
    inline explicit PDFFontCache(size_t fontCacheLimit, size_t realizedFontCacheLimit) :
        m_fontCacheLimit(fontCacheLimit),
        m_realizedFontCacheLimit(realizedFontCacheLimit),
        m_document(nullptr)
    {

    }

    ~PDFFontCache();

    /// Substitute font usable for "real text" drawing (e.g. QPainter::drawText) of a PDF font
    struct TextDrawingFontInfo
    {
        QFont font;
        bool isUsable = false;
    };

    /// Retrieves a substitute font usable for "real text" drawing (e.g. QPainter::drawText)
    /// of the given PDF font. If font's embedded program can be registered as an application
    /// font, then this exact font is used (best fidelity); otherwise a system font is
    /// substituted using descriptor hints (family, weight, stretch, italic, serif/fixed pitch).
    /// If no usable font could be obtained (e.g. Type 3 font), returned info has isUsable set
    /// to false and caller must fall back to path-based glyph painting.
    /// \param font PDF font
    /// \param reporter Error reporter (used to report inexact font substitution)
    const TextDrawingFontInfo* getFontForTextDrawing(const PDFFontPointer& font, PDFRenderErrorReporter* reporter) const;

    /// Sets the document to the cache. Whole cache is cleared,
    /// if it is needed.
    /// \param document Document to be setted
    void setDocument(const PDFModifiedDocument& document);

    /// Retrieves font from the cache. If font can't be accessed or created,
    /// then exception is thrown.
    /// \param fontObject Font object
    /// \param fontId Font identification in resource dictionary
    PDFFontPointer getFont(const PDFObject& fontObject, const QByteArray& fontId) const;

    /// Retrieves realized font from the cache. If realized font can't be accessed or created,
    /// then exception is thrown.
    /// \param font Font, which should be realized
    /// \param size Size of the font (in pixels)
    /// \param reporter Error reporter
    PDFRealizedFontPointer getRealizedFont(const PDFFontPointer& font, PDFReal size, PDFRenderErrorReporter* reporter) const;

    /// Sets or unsets font shrinking (i.e. font can be deleted from the cache). In multithreading environment,
    /// font deletion is not thread safe. For this reason, disable font deletion by calling this function.
    /// First parameter, \p source determines which object enables cache shrinking (so some objects can
    /// enable shrinking, while some objects will disable it). Only if all objects enables cache shrinking,
    /// then cache can shrink.
    /// \param source Source object
    /// \param enabled Enable or disable cache shrinking
    void setCacheShrinkEnabled(const void* source, bool enabled);

    /// Set font cache limits
    void setCacheLimits(std::size_t fontCacheLimit, std::size_t instancedFontCacheLimit);

    /// If shrinking is enabled, then erase font, if cache limit is exceeded.
    void shrink();

    /// Returns the number of the realized fonts held by the cache
    size_t getRealizedFontCount() const;

private:
    /// Unregisters all application fonts registered for text drawing (via
    /// QFontDatabase::addApplicationFontFromData) and clears the id list.
    void clearTextDrawingApplicationFonts();

    size_t m_fontCacheLimit;
    size_t m_realizedFontCacheLimit;
    mutable QMutex m_mutex;
    const PDFDocument* m_document;
    mutable std::map<PDFObjectReference, PDFFontPointer> m_fontCache;
    mutable std::map<std::pair<PDFFontPointer, PDFReal>, PDFRealizedFontPointer> m_realizedFontCache;
    mutable std::set<const void*> m_fontCacheShrinkDisabledObjects;
    mutable std::map<PDFFontPointer, TextDrawingFontInfo> m_textDrawingFontCache;
    mutable std::vector<int> m_textDrawingApplicationFontIds;
};

/// Disables the shrinking of the font caches for its lifetime and enables it again,
/// whatever happens (for example, while the pages are processed concurrently)
class PDFFontCacheShrinkGuard
{
public:
    /// \param fontCache Font cache
    /// \param source Source object, which disables the shrinking
    explicit PDFFontCacheShrinkGuard(PDFFontCache* fontCache, const void* source = nullptr) :
        PDFFontCacheShrinkGuard(std::vector<PDFFontCache*>{ fontCache }, source)
    {

    }

    /// \param fontCaches Font caches
    /// \param source Source object, which disables the shrinking
    explicit PDFFontCacheShrinkGuard(std::vector<PDFFontCache*> fontCaches, const void* source = nullptr) :
        m_fontCaches(std::move(fontCaches)),
        m_source(source)
    {
        for (PDFFontCache* fontCache : m_fontCaches)
        {
            fontCache->setCacheShrinkEnabled(m_source, false);
        }
    }

    ~PDFFontCacheShrinkGuard()
    {
        for (PDFFontCache* fontCache : m_fontCaches)
        {
            fontCache->setCacheShrinkEnabled(m_source, true);
        }
    }

    PDFFontCacheShrinkGuard(const PDFFontCacheShrinkGuard&) = delete;
    PDFFontCacheShrinkGuard& operator=(const PDFFontCacheShrinkGuard&) = delete;

private:
    std::vector<PDFFontCache*> m_fontCaches;
    const void* m_source;
};

/// Performs mapping from CID to GID (even identity mapping, if byte array is empty)
class PDFCIDtoGIDMapper
{
public:
    explicit inline PDFCIDtoGIDMapper(QByteArray&& mapping) : m_mapping(qMove(mapping)) { }

    /// Maps CID to GID (glyph identifier). Nullopt means no valid mapping exists.
    std::optional<GID> tryMap(CID cid) const
    {
        if (m_mapping.isEmpty())
        {
            // This means identity mapping
            return cid;
        }
        else if ((2 * cid + 1) < CID(m_mapping.size()))
        {
            return (GID(static_cast<unsigned char>(m_mapping[2 * cid])) << 8) + GID(static_cast<unsigned char>(m_mapping[2 * cid + 1]));
        }

        // This should occur only in case of bad (damaged) PDF file - because in this case,
        // encoding is missing.
        return std::nullopt;
    }

    /// Maps GID to CID (inverse mapping)
    CID unmap(GID gid) const
    {
        if (m_mapping.isEmpty())
        {
            // This means identity mapping
            return gid;
        }
        else
        {
            CID lastCid = CID(m_mapping.size() / 2);
            for (CID i = 0; i < lastCid; ++i)
            {
                if (tryMap(i) == gid)
                {
                    return i;
                }
            }
        }

        // This should occur only in case of bad (damaged) PDF file - because in this case,
        // encoding is missing. Return invalid character index.
        return 0;
    }

private:
    QByteArray m_mapping;
};

/// Represents a font CMAP (mapping of CIDs)
class PDF4QTLIBCORESHARED_EXPORT PDFFontCMap
{
public:
    explicit PDFFontCMap() = default;

    struct MappedCode
    {
        /// CID produced by applying this CMap to the original PDF character code.
        /// This value is used with CIDFont metrics and CIDToGIDMap.
        CID cid = 0;

        /// Original PDF character code read from the content stream before CMap
        /// translation. This is not generally a CID. ToUnicode CMaps map this
        /// value, and predefined UCS2 CMaps can also treat it as Unicode.
        unsigned int code = 0;

        /// Number of bytes consumed from the content stream to form code.
        /// This preserves variable-width CMap information and distinguishes
        /// equal numeric code values that came from different code lengths.
        unsigned int byteCount = 0;
    };

    /// Returns true, if the map maps anything: a code to a CID or to a character (an entry), or
    /// a code to a text of more code units (a ToUnicode CMap, getToUnicodeText). The encoding
    /// CMap of a Type 0 font needs codes: hasCodeEntries.
    bool isValid() const { return !m_entries.empty() || !m_textEntries.empty(); }

    /// Returns true, if the map has an entry of a code (cidrange, cidchar, a bfrange or a bfchar
    /// of one code unit): only such a map divides a string into codes (interpretWithCode), a map of
    /// texts of more code units only decodes no code (its longest code length is 0)
    bool hasCodeEntries() const { return !m_entries.empty(); }

    /// Returns true, if vertical writing mode is on
    bool isVertical() const { return m_vertical; }

    /// Creates mapping from name (name must be one of predefined names)
    static PDFFontCMap createFromName(const QByteArray& name);

    /// Creates mapping from data (data must be a byte array containing the CMap)
    static PDFFontCMap createFromData(const QByteArray& data);

    /// Serializes the CMap to the byte array
    QByteArray serialize() const;

    /// Deserializes the CMap from the byte array
    static PDFFontCMap deserialize(const QByteArray& byteArray);

    /// Converts byte array to array of CIDs
    std::vector<CID> interpret(const QByteArray& byteArray) const;

    /// Converts byte array to mapped CIDs with original character codes
    std::vector<MappedCode> interpretWithCode(const QByteArray& byteArray) const;

    /// Encodes character to byte array
    QByteArray encode(CID cid) const;

    /// Converts CID to QChar, use only on ToUnicode CMaps
    QChar getToUnicode(CID cid) const;

    /// Converts character code with a known byte length to QChar, use only on ToUnicode CMaps
    QChar getToUnicode(CID cid, unsigned int byteCount) const;

    /// Text of a character code, use only on ToUnicode CMaps (ISO 32000-2, 9.10.3: the destination of
    /// bfchar and bfrange is a string of UTF-16BE, so one code can map to more code units - a
    /// surrogate pair or a sequence of characters). getToUnicode gives a null character for such
    /// a code (it is kept so), this function gives its whole text; for a code mapped to one code
    /// unit it gives that character. Empty, when the code is not mapped.
    /// \param code Character code
    /// \param byteCount Number of bytes of the code, 0 = any
    QString getToUnicodeText(unsigned int code, unsigned int byteCount) const;

    /// Limits of the texts of more code units of one ToUnicode CMap (a hostile map; not limits of
    /// the standard): the longest text in code units (a longer destination is not mapped) and
    /// the number of the texts (the destinations over it are not mapped)
    static constexpr qsizetype MAXIMUM_TO_UNICODE_TEXT_LENGTH = 256;
    static constexpr size_t MAXIMUM_TO_UNICODE_TEXT_COUNT = 65536;

    /// Converts QChar to CID, use only on ToUnicode CMaps
    CID getFromUnicode(QChar character) const;

    /// Converts original character code to Unicode for Unicode predefined CMaps
    QChar getUnicodeFromCode(unsigned int code) const;

    /// Returns maximal byte count of a character code
    unsigned int getMaxKeyLength() const { return m_maxKeyLength; }

    /// Returns true, if original character codes are unicode encoded
    bool isUnicodeEncoded() const { return m_unicodeEncoded; }

    /// Calls the callback for every mapping (code, byteCount, cid). Enumeration
    /// of a single entry is clamped to avoid enumerating pathologically huge ranges.
    void enumerate(const std::function<void(unsigned int, unsigned int, CID)>& callback) const;

    /// Returns true, if the character code with given byte count is matched by some entry,
    /// i.e. it would be successfully decoded by interpretWithCode.
    bool containsCode(unsigned int code, unsigned int byteCount) const;

private:

    struct Entry
    {
        constexpr explicit inline Entry() = default;
        constexpr explicit inline Entry(unsigned int from, unsigned int to, unsigned int byteCount, CID cid) : from(from), to(to), byteCount(byteCount), cid(cid) { }

        unsigned int from = 0;
        unsigned int to = 0;
        unsigned int byteCount = 0;
        CID cid = 0;

        // Can merge from other CID entry?
        bool canMerge(const Entry& other) const
        {
            const bool sameBytes = byteCount == other.byteCount;
            const bool compatibleRange = (to + 1) == other.from;
            const bool compatibleCID = (cid + to + 1) - from == other.cid;
            return sameBytes && compatibleRange && compatibleCID;
        }

        inline constexpr Entry merge(const Entry& other) const
        {
            return Entry(from, other.to, byteCount, cid);
        }

        inline constexpr bool operator<(const Entry& other) const
        {
            return std::tie(byteCount, from) < std::tie(other.byteCount, other.from);
        }
    };

    using Entries = std::vector<Entry>;

    /// Text of more code units of one code of a ToUnicode CMap (getToUnicodeText)
    struct TextEntry
    {
        unsigned int code = 0;
        unsigned int byteCount = 0;
        QString text;

        inline bool operator<(const TextEntry& other) const
        {
            return std::tie(byteCount, code) < std::tie(other.byteCount, other.code);
        }
    };

    using TextEntries = std::vector<TextEntry>;

    explicit PDFFontCMap(Entries&& entries, bool vertical, bool unicodeEncoded);

    /// Optimizes the entries - merges entries, which can be merged. This function
    /// requires, that entries are sorted.
    static Entries optimize(const Entries& entries);

    /// Codes of one byte count, whose first entry in the order of m_entries (the entry, which
    /// a scan of m_entries finds first) is one and the same entry
    struct EntryLookupPiece
    {
        unsigned int byteCount = 0;     ///< Byte count of the codes; 0 in m_anyByteCountLookup
        unsigned int from = 0;          ///< First code
        unsigned int to = 0;            ///< Last code
        size_t entryIndex = 0;          ///< Index of the entry in m_entries
    };

    /// Pieces sorted by the byte count and the first code, the pieces of one byte count do not overlap
    using EntryLookup = std::vector<EntryLookupPiece>;

    /// Builds m_entryLookup, m_anyByteCountLookup and m_textEntryCodeOrder from the entries and
    /// the texts. It is called, when they are complete (createFromData, deserialize), never
    /// later: the map is immutable data shared by threads.
    void initializeLookup();

    /// Appends the pieces of the entries of a group to the lookup
    /// \param entries Entries
    /// \param group Indices of the entries of the group, sorted by their first code
    /// \param byteCount Byte count of the pieces
    /// \param lookup Lookup
    static void appendEntryLookupPieces(const Entries& entries, const std::vector<size_t>& group, unsigned int byteCount, EntryLookup& lookup);

    /// The first entry in the order of m_entries, which maps the code; nullptr = none
    /// \param lookup m_entryLookup (a byte count), or m_anyByteCountLookup (the byte count 0)
    const Entry* findEntry(const EntryLookup& lookup, unsigned int byteCount, unsigned int code) const;

    Entries m_entries;
    TextEntries m_textEntries; ///< Sorted, at most MAXIMUM_TO_UNICODE_TEXT_COUNT
    EntryLookup m_entryLookup; ///< The entries of each byte count (getToUnicode with a byte count)
    EntryLookup m_anyByteCountLookup; ///< The entries of all byte counts (getToUnicode with the byte count 0)
    std::vector<size_t> m_textEntryCodeOrder; ///< Indices of m_textEntries sorted by the code, of one code in their order (getToUnicodeText with the byte count 0)
    unsigned int m_maxKeyLength = 0;
    bool m_vertical = false;
    bool m_unicodeEncoded = false;
};

class PDF4QTLIBCORESHARED_EXPORT PDFType3Font : public PDFFont
{
public:
    explicit PDFType3Font(FontDescriptor fontDescriptor,
                          QByteArray fontId,
                          int firstCharacterIndex,
                          int lastCharacterIndex,
                          QTransform fontMatrix,
                          std::map<int, QByteArray>&& characterContentStreams,
                          std::vector<double>&& widths,
                          const PDFObject& resources,
                          PDFFontCMap toUnicode);

    virtual FontType getFontType() const override;
    virtual void dumpFontToTreeItem(ITreeFactory* treeFactory) const override;
    virtual const PDFFontCMap* getToUnicode() const override { return &m_toUnicode; }

    /// Returns width of the character. If character doesn't exist, then zero is returned.
    double getWidth(int characterIndex) const;

    /// The font dictionary has a width for the character: the code is inside of /FirstChar ...
    /// /LastChar and /Widths has an item for it - the condition, under which getWidth returns
    /// the item (a width 0 of the dictionary is a width)
    bool hasWidth(int characterIndex) const
    {
        return characterIndex >= m_firstCharacterIndex && characterIndex <= m_lastCharacterIndex &&
               static_cast<size_t>(characterIndex - m_firstCharacterIndex) < m_widths.size();
    }

    /// Return content stream for the character. If character doesn't exist, then nullptr
    /// is returned.
    const QByteArray* getContentStream(int characterIndex) const;

    const QTransform& getFontMatrix() const { return m_fontMatrix; }
    const PDFObject& getResources() const { return m_resources; }
    const std::map<int, QByteArray>& getContentStreams() const { return m_characterContentStreams; }

    /// Returns unicode character for given character index. If unicode mapping is not
    /// present, empty (null) character is returned.
    QChar getUnicode(int characterIndex) const { return m_toUnicode.getToUnicode(characterIndex); }

    /// Character of the code for the text of the page (TextSequenceItem::textCharacter):
    /// /ToUnicode (getUnicode), else the glyph name of /Differences mapped by the Adobe Glyph
    /// List Specification (getEncodingText, when it has one code unit; for a text of more code
    /// units none, or the ligature of the glyph list of the library for the whole names f_f, f_i,
    /// f_f_i and f_f_l). getUnicode stays the character of TextSequenceItem::character, which
    /// encodeCharacter turns back to the code.
    QChar getTextUnicode(int characterIndex) const;

    virtual QString getEncodingText(unsigned int code, unsigned int codeLength) const override;

    /// Sets the texts of the codes by the glyph names of /Differences (createFont)
    void setEncodingTexts(PDFFontEncodingTexts encodingTexts);

    virtual QByteArray encodeCharacter(char32_t codePoint) const override;

private:
    int m_firstCharacterIndex;
    int m_lastCharacterIndex;
    QTransform m_fontMatrix;
    std::map<int, QByteArray> m_characterContentStreams;
    std::vector<double> m_widths;
    PDFObject m_resources;
    PDFFontCMap m_toUnicode;
    QSharedPointer<const PDFFontEncodingTexts> m_encodingTexts; ///< Texts of the codes by the glyph names, nullptr = none; immutable after createFont
};

/// Composite font (CID-keyed font)
class PDF4QTLIBCORESHARED_EXPORT PDFType0Font : public PDFFont
{
public:
    explicit inline PDFType0Font(CIDSystemInfo cidSystemInfo,
                                 QByteArray fontId,
                                 FontDescriptor fontDescriptor,
                                 PDFFontCMap cmap,
                                 PDFFontCMap toUnicode,
                                 PDFCIDtoGIDMapper mapper,
                                 PDFReal defaultAdvance,
                                 std::unordered_map<CID, PDFReal> advances) :
        PDFFont(qMove(cidSystemInfo), qMove(fontId), qMove(fontDescriptor)),
        m_cmap(qMove(cmap)),
        m_toUnicode(qMove(toUnicode)),
        m_mapper(qMove(mapper)),
        m_defaultAdvance(defaultAdvance),
        m_advances(qMove(advances))
    {

    }

    virtual ~PDFType0Font() = default;

    virtual FontType getFontType() const override { return FontType::Type0; }
    virtual const PDFFontCMap* getToUnicode() const override { return &m_toUnicode; }

    virtual const PDFFontCMap* getCMap() const override { return &m_cmap; }
    const PDFCIDtoGIDMapper* getCIDtoGIDMapper() const { return &m_mapper; }

    /// Returns the glyph advance, if it can be obtained, or zero, if it cannot
    /// be obtained or error occurs.
    /// \param cid CID of the glyph
    PDFReal getGlyphAdvance(CID cid) const;

    /// The CID has a width of its own in /W of the CIDFont (/W2 of a font of the vertical
    /// writing mode); false = getGlyphAdvance gives the default width (a width 0 of /W is a width)
    bool hasExplicitGlyphAdvance(CID cid) const { return m_advances.find(cid) != m_advances.cend(); }

    /// The default width of the CIDs without a width of their own: /DW of the CIDFont, 1000
    /// when it is missing (ISO 32000-2, 9.7.4.1, Table 115); the vertical displacement of /DW2
    /// for a font of the vertical writing mode
    PDFReal getDefaultGlyphAdvance() const { return m_defaultAdvance; }

    /// Returns unicode character of the CID, which is obtained from the CID to unicode
    /// mapping of the predefined Adobe character collection of this font (Adobe-Japan1,
    /// Adobe-GB1, ...). Returns null character, if the font does not use a predefined
    /// character collection, or if the CID is not mapped. This mapping is used only when
    /// the font has no ToUnicode CMap - for a non-embedded font, it is also the only way
    /// to find the glyph in the substituted system font, because the CID is not a valid
    /// glyph index there.
    /// \param cid CID of the glyph
    QChar getUnicodeFromCID(CID cid) const;

    virtual QByteArray encodeCharacter(char32_t codePoint) const override;

private:
    /// Builds the reverse (unicode to character code bytes) map. The map mirrors
    /// the forward decoding in PDFRealizedFontImpl::fillTextSequence, so any
    /// character produced by decoding is guaranteed to be encodable back.
    void buildEncodeMap() const;

    PDFFontCMap m_cmap;
    PDFFontCMap m_toUnicode;
    PDFCIDtoGIDMapper m_mapper;
    PDFReal m_defaultAdvance;
    std::unordered_map<CID, PDFReal> m_advances;

    mutable std::once_flag m_encodeMapFlag;
    mutable std::unordered_map<char32_t, QByteArray> m_encodeMap;

    mutable std::once_flag m_cidToUnicodeFlag;
    mutable const std::unordered_map<CID, char16_t>* m_cidToUnicode = nullptr;
};

/// Repository with predefined CMaps
class PDF4QTLIBCORESHARED_EXPORT PDFFontCMapRepository
{
public:
    /// Returns instance of CMAP repository
    static PDFFontCMapRepository* getInstance();

    /// Adds CMAP to the repository
    void add(const QByteArray& key, QByteArray value) { m_cmaps[key] = qMove(value); }

    /// Clears the repository
    void clear() { m_cmaps.clear(); }

    /// Saves the repository content to the file
    void saveToFile(const QString& fileName) const;

    /// Loads the repository content from the file
    bool loadFromFile(const QString& fileName);

private:
    explicit PDFFontCMapRepository();

    /// Storage for predefined cmaps
    std::map<QByteArray, QByteArray> m_cmaps;
};

class PDF4QTLIBCORESHARED_EXPORT PDFSystemFont
{
public:
    static QByteArray getFontData(const QByteArray& fontName);
};

}   // namespace pdf

#endif // PDFFONT_H
