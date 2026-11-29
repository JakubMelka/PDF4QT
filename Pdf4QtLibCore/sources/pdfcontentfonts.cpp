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

// Edit Content, stage E2, package P21 (the core of the text): the fallback fonts of a session
// (zadani_jadro.md 4.7). A fallback font is a Type 3 font (ISO 32000-2, 9.6.4): /FontMatrix
// [0.001 0 0 0.001 0 0], the glyph procedures "w 0 d0" and the outline filled by the nonzero
// winding number rule, /Encoding with /Differences, /ToUnicode, a /FontDescriptor (required for
// a Type 3 font in Tagged PDF, ISO 32000-2, 9.8.1). The outlines come from a system font as in
// PDFEditorFallbackFontManager; a font, which forbids embedding (fsType), is skipped.

#include "pdfcontentfonts.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstreamtext.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"

#include <QFont>
#include <QPainterPath>
#include <QRawFont>

#include <algorithm>
#include <cmath>

namespace pdf
{

QByteArray PDFContentFontRequest::getKey() const
{
    if (!family.isEmpty())
    {
        return "family:" + family.toUtf8() + (isBold ? ":bold" : ":regular") + (isItalic ? ":italic" : ":upright");
    }

    return similarToFont ? "font:" + similarToFont->getFontId() : QByteArrayLiteral("default");
}

class PDFContentFontProvider::Impl
{
public:
    /// A glyph of a fallback font
    struct Glyph
    {
        char32_t codePoint = 0;
        QByteArray name;
        PDFContentPath path;    ///< In the glyph space: 1000 units per em, the y axis up
        PDFReal advance = 0.0;  ///< In the glyph space
    };

    /// One font of a request (up to 223 glyphs) with its versions
    struct Font
    {
        std::vector<Glyph> glyphs;                      ///< The glyph of the code FIRST_CODE + index
        std::vector<PDFObjectReference> versions;       ///< In the order of their creation
        std::vector<PDFObjectReference> streams;        ///< The glyph procedure of each glyph (a new object of the session), shared by the versions
        std::vector<PDFObject> streamObjects;           ///< The objects of \p streams (a number given again by the session names another object)
        std::vector<size_t> streamPositions;            ///< The position of the undo stack, at which each stream was made (isPending)
    };

    /// The fonts of one request
    struct Family
    {
        QRawFont substitute;
        bool isSubstitutePermitted = false;
        QString name;                                   ///< For the font descriptor
        PDFContentFontRequest request;                  ///< The request of the family
        std::vector<Font> fonts;
        std::map<char32_t, std::pair<size_t, size_t>> codes;    ///< Code point -> font index, glyph index
    };

    /// A version of a font
    struct Version
    {
        QByteArray familyKey;
        size_t fontIndex = 0;
        size_t glyphCount = 0;
        PDFFontPointer font;
        PDFObject object;           ///< The font dictionary given to the session (a number given again by the session names another object)
        size_t undoPosition = 0;    ///< The position of the undo stack, at which it was made (isPending)
    };

    explicit Impl(const PDFDocument* document) :
        document(document)
    {

    }

    Family& getFamily(const PDFContentFontRequest& request);

    /// The glyph of a code point from the substitute of the family, else from the cascade (only
    /// fonts, which permit embedding); no value, when none has it
    std::optional<Glyph> extractGlyph(Family& family, char32_t codePoint);

    /// Extracts a glyph from one font, which is a system font (isSystemFont); false, when it does not have it
    bool extractGlyph(const QRawFont& font, char32_t codePoint, Glyph* glyph);

    /// A new version of a font as new objects of the session
    PDFObjectReference createVersion(PDFContentEditSession* session, const QByteArray& familyKey, size_t fontIndex);

    const std::vector<std::pair<QRawFont, bool>>& getCascade();

    /// The raw font is a font of the system: a font file is behind it. A QFont, which the platform cannot resolve
    /// to a font (a machine or a container without fonts, Qt offscreen without a font folder), gets the box engine
    /// of Qt: its raw font is "valid", but its glyphs are invented boxes (QFontEngineBox "has" every character - never
    /// a glyph of a fallback font: step 3 of typing) and QRawFont::familyName reads a family it does not have (an
    /// access violation). The list of the families tells nothing about that (the fontconfig database of Qt always
    /// registers "Serif", "Sans Serif" and "Monospace" without a file), so the font itself is asked, the same way on
    /// every platform: the engine of a font file gives its sfnt tables (FreeType for TrueType, OpenType with CFF and
    /// a collection; DirectWrite, GDI and Core Text too), the box engine gives none ("head" is required in every
    /// TrueType and OpenType file). An engine of a font file has its family (initFontDef of QFontDatabase).
    /// A Type 1 file has no sfnt table and counts as no font (its outlines are not taken). The answer is asked once
    /// per font - for the substitute of a family when the family is made and for a font of the cascade when the
    /// cascade is loaded - never per glyph (R9-17).
    static bool isSystemFont(const QRawFont& font)
    {
        return font.isValid() && !font.fontTable("head").isEmpty();
    }

    /// A system font, whose outlines may be embedded as a subset (fsType, zadani_overeni.md S-68; R9-18)
    static bool isPermitted(const QRawFont& font, bool isFontSystemFont)
    {
        if (!isFontSystemFont)
        {
            return false;
        }
        const QByteArray os2Table = font.fontTable("OS/2");
        return PDFContentFontProvider::isEmbeddingPermitted(os2Table) && PDFContentFontProvider::isSubsettingPermitted(os2Table);
    }

    /// The object of a provisional reference is still the one given to the session: the session drops the objects
    /// of a refused command and gives their numbers again (the identity of the shared data is compared)
    static bool isAlive(const PDFContentEditSession* session, PDFObjectReference reference, const PDFObject& object)
    {
        if (!session)
        {
            return true;
        }

        const PDFObject current = session->getNewObject(reference);
        if (current.isNull() || current.getType() != object.getType())
        {
            return false;
        }
        if (object.isStream())
        {
            return current.getStream() == object.getStream();
        }
        if (object.isDictionary())
        {
            return current.getDictionary() == object.getDictionary();
        }
        return current == object;
    }

    /// The position of the undo stack of the session (0 without a session)
    static size_t getUndoPosition(const PDFContentEditSession* session)
    {
        const PDFContentUndoStack* undoStack = session ? session->getUndoStack() : nullptr;
        return undoStack ? undoStack->getPosition() : 0;
    }

    /// An object made at the position \p position of the undo stack may belong to an undone step: the next push of the
    /// session drops the new objects of the undone steps (PDFContentUndoStack::takeDroppedNewObjects), so a version or
    /// a stream of the running command must not name it. A step at the index k was made at the position k (a command
    /// merged into the step k - 1 at the position k too: then it is taken as undone, which only makes one more
    /// version); while steps are undone (canRedo), those at the position and above are undone.
    static bool isPending(const PDFContentEditSession* session, size_t position)
    {
        const PDFContentUndoStack* undoStack = session ? session->getUndoStack() : nullptr;
        return undoStack && undoStack->canRedo() && position >= undoStack->getPosition();
    }

    /// The session has the font object of a version (as it was given to it), and the next push keeps it
    bool isVersionAlive(const PDFContentEditSession* session, PDFObjectReference reference) const
    {
        auto it = versions.find(reference);
        return it != versions.end() && isAlive(session, reference, it->second.object) && !isPending(session, it->second.undoPosition);
    }

    static QByteArray getGlyphName(char32_t codePoint)
    {
        if (codePoint <= 0xFFFF)
        {
            return QStringLiteral("uni%1").arg(uint(codePoint), 4, 16, QChar(u'0')).toUpper().toLatin1();
        }
        return ("u" + QStringLiteral("%1").arg(uint(codePoint), 0, 16).toUpper()).toLatin1();
    }

    static QByteArray createToUnicode(const std::vector<Glyph>& glyphs);

    const PDFDocument* document = nullptr;
    std::map<QByteArray, Family> families;
    std::map<PDFObjectReference, Version> versions;
    std::vector<std::pair<QRawFont, bool>> cascade;
    bool isCascadeLoaded = false;
};

PDFContentFontProvider::Impl::Family& PDFContentFontProvider::Impl::getFamily(const PDFContentFontRequest& request)
{
    const QByteArray key = request.getKey();
    auto it = families.find(key);
    if (it != families.end())
    {
        return it->second;
    }

    QFont font;
    QString name;
    if (!request.family.isEmpty())
    {
        font = QFont(request.family);
        font.setBold(request.isBold);
        font.setItalic(request.isItalic);
        name = request.family;
    }
    else if (request.similarToFont)
    {
        const FontDescriptor* descriptor = request.similarToFont->getFontDescriptor();
        QByteArray family = descriptor->fontFamily;
        if (family.isEmpty())
        {
            family = descriptor->fontName;
            if (family.size() > 7 && family[6] == '+')
            {
                family = family.mid(7);
            }
        }

        font = QFont(QString::fromLatin1(family));
        font.setWeight(QFont::Weight(qBound(1, int(descriptor->fontWeight), 1000)));
        font.setItalic(descriptor->isItalic());
        font.setStyleHint(descriptor->isFixedPitch() ? QFont::Monospace : descriptor->isSerif() ? QFont::Serif : QFont::SansSerif);
        name = QString::fromLatin1(family);
    }

    font.setPixelSize(1000);

    Family family;
    family.request = request;
    family.substitute = QRawFont::fromFont(font);
    const bool isSubstituteSystemFont = isSystemFont(family.substitute);
    family.isSubstitutePermitted = isPermitted(family.substitute, isSubstituteSystemFont);

    // A QFont without a font behind it gives no system font (isSystemFont), whose family must not be read: the family
    // has no substitute then (on a platform without any font the cascade is empty too, and every character is a glyph
    // "without a font", step 3)
    family.name = !name.isEmpty() ? name : (isSubstituteSystemFont ? family.substitute.familyName() : QString());
    return families.emplace(key, std::move(family)).first->second;
}

const std::vector<std::pair<QRawFont, bool>>& PDFContentFontProvider::Impl::getCascade()
{
    if (!isCascadeLoaded)
    {
        isCascadeLoaded = true;
        // The default font of the system, then families of wide coverage of Windows and of Linux
        // (a family, which does not exist, resolves to some other font: the cascade only tries it)
        for (QFont font : { QFont(), QFont(QStringLiteral("Segoe UI")), QFont(QStringLiteral("Arial")), QFont(QStringLiteral("Segoe UI Symbol")),
                            QFont(QStringLiteral("Segoe UI Emoji")), QFont(QStringLiteral("DejaVu Sans")), QFont(QStringLiteral("Noto Sans")),
                            QFont(QStringLiteral("Liberation Sans")) })
        {
            font.setPixelSize(1000);
            QRawFont rawFont = QRawFont::fromFont(font);
            if (isSystemFont(rawFont))
            {
                const bool isFontPermitted = isPermitted(rawFont, true);
                cascade.emplace_back(std::move(rawFont), isFontPermitted);
            }
        }
    }
    return cascade;
}

bool PDFContentFontProvider::Impl::extractGlyph(const QRawFont& font, char32_t codePoint, Glyph* glyph)
{
    // The font is a system font: the callers give only a permitted substitute or a font of the cascade (both asked
    // isSystemFont once per font, not here for every glyph)
    const QString text = QString::fromUcs4(&codePoint, 1);
    const QList<quint32> indices = font.glyphIndexesForString(text);
    if (indices.size() != 1 || indices.front() == 0)
    {
        return false;
    }

    // Qt has the y axis down, the glyph space of PDF up
    const QPainterPath painterPath = QTransform(1, 0, 0, -1, 0, 0).map(font.pathForGlyph(indices.front()));
    PDFContentPath path;
    bool hasSubpath = false;
    for (int i = 0; i < painterPath.elementCount(); ++i)
    {
        const QPainterPath::Element element = painterPath.elementAt(i);
        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                if (hasSubpath)
                {
                    path.close();
                }
                path.moveTo(QPointF(element.x, element.y));
                hasSubpath = true;
                break;

            case QPainterPath::LineToElement:
                path.lineTo(QPointF(element.x, element.y));
                break;

            case QPainterPath::CurveToElement:
                if (i + 2 < painterPath.elementCount())
                {
                    const QPainterPath::Element control = painterPath.elementAt(i + 1);
                    const QPainterPath::Element end = painterPath.elementAt(i + 2);
                    path.curveTo(QPointF(element.x, element.y), QPointF(control.x, control.y), QPointF(end.x, end.y));
                    i += 2;
                }
                break;

            case QPainterPath::CurveToDataElement:
                break;
        }
    }
    if (hasSubpath)
    {
        path.close();
    }

    const QList<QPointF> advances = font.advancesForGlyphIndexes({ indices.front() });

    glyph->codePoint = codePoint;
    glyph->name = getGlyphName(codePoint);
    glyph->path = std::move(path);
    glyph->advance = advances.size() == 1 ? advances.front().x() : font.averageCharWidth();
    if (!std::isfinite(glyph->advance))
    {
        glyph->advance = 0.0;
    }
    return true;
}

std::optional<PDFContentFontProvider::Impl::Glyph> PDFContentFontProvider::Impl::extractGlyph(Family& family, char32_t codePoint)
{
    Glyph glyph;
    if (family.isSubstitutePermitted && extractGlyph(family.substitute, codePoint, &glyph))
    {
        return glyph;
    }

    for (const auto& item : getCascade())
    {
        if (item.second && extractGlyph(item.first, codePoint, &glyph))
        {
            return glyph;
        }
    }

    return std::nullopt;
}

QByteArray PDFContentFontProvider::Impl::createToUnicode(const std::vector<Glyph>& glyphs)
{
    // ISO 32000-2, 9.10.3: a CMap with one-byte codes and bfchar entries of UTF-16BE values
    QByteArray data;
    data.append("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n");
    data.append("/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n");
    data.append("/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n");
    data.append("1 begincodespacerange\n<00> <FF>\nendcodespacerange\n");

    constexpr size_t SECTION = 100;
    for (size_t first = 0; first < glyphs.size(); first += SECTION)
    {
        const size_t count = std::min(SECTION, glyphs.size() - first);
        data.append(QByteArray::number(qulonglong(count)) + " beginbfchar\n");
        for (size_t i = first; i < first + count; ++i)
        {
            const QString text = QString::fromUcs4(&glyphs[i].codePoint, 1);
            QByteArray value;
            for (const QChar character : text)
            {
                value.append(char((character.unicode() >> 8) & 0xFF));
                value.append(char(character.unicode() & 0xFF));
            }
            const int code = PDFContentFontProvider::FIRST_CODE + int(i);
            data.append("<" + QByteArray::number(code, 16).rightJustified(2, '0').toUpper() + "> <" + value.toHex().toUpper() + ">\n");
        }
        data.append("endbfchar\n");
    }

    data.append("endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
    return data;
}

PDFObjectReference PDFContentFontProvider::Impl::createVersion(PDFContentEditSession* session, const QByteArray& familyKey, size_t fontIndex)
{
    Family& family = families.at(familyKey);
    Font& font = family.fonts[fontIndex];
    const std::vector<Glyph>& glyphs = font.glyphs;
    if (glyphs.empty())
    {
        return PDFObjectReference();
    }

    // The box of the outlines in the glyph space
    QRectF box;
    for (const Glyph& glyph : glyphs)
    {
        const QRectF glyphBox = glyph.path.getBoundingBox();
        if (!glyphBox.isNull())
        {
            box = box.isNull() ? glyphBox : box.united(glyphBox);
        }
    }
    if (box.isNull())
    {
        box = QRectF(0.0, 0.0, 1000.0, 1000.0);
    }

    auto createRealArray = [](std::initializer_list<PDFReal> values)
    {
        PDFArrayBuilder array;
        for (const PDFReal value : values)
        {
            array.appendItem(PDFObject::createReal(value));
        }
        return PDFObject::createArray(std::move(array));
    };

    PDFArrayBuilder widths;
    PDFArrayBuilder differences;
    differences.appendItem(PDFObject::createInteger(FIRST_CODE));
    PDFDictionaryBuilder charProcs;             // the references of the glyph procedures (the object of the session)
    PDFDictionaryBuilder directCharProcs;       // the streams themselves (the font read by the library)

    // R9-16: the versions of a font share the glyph procedures; a version adds the streams of its new glyphs only.
    // A stream, which the session does not have any more (the objects of a refused command, of an undone command
    // dropped by a push), is made again, and so is a stream, which may belong to an undone step (isPending: the push
    // of the running command drops it).
    const size_t undoPosition = getUndoPosition(session);
    font.streams.resize(glyphs.size());
    font.streamObjects.resize(glyphs.size());
    font.streamPositions.resize(glyphs.size());

    for (size_t i = 0; i < glyphs.size(); ++i)
    {
        const Glyph& glyph = glyphs[i];
        widths.appendItem(PDFObject::createReal(glyph.advance));
        differences.appendItem(PDFObject::createName(glyph.name));

        const bool isShared = font.streams[i].isValid() && isAlive(session, font.streams[i], font.streamObjects[i]) && !isPending(session, font.streamPositions[i]);
        if (!isShared)
        {
            QString errorText;
            QByteArray content = PDFContentStreamText::formatNumber(glyph.advance) + " 0 d0\n";
            if (!glyph.path.isEmpty())
            {
                const QByteArray pathText = PDFContentStreamWriter::writePath(glyph.path, &errorText);
                if (errorText.isEmpty())
                {
                    content.append(pathText);
                    content.append("\nf\n");
                }
            }

            PDFDictionaryBuilder streamDictionary;
            streamDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
            font.streamObjects[i] = PDFObject::createStream(PDFStream(streamDictionary, QByteArray(content)));
            font.streams[i] = session->addNewObject(font.streamObjects[i]);
            font.streamPositions[i] = undoPosition;
        }

        charProcs.setEntry(PDFInplaceOrMemoryString(glyph.name), PDFObject::createReference(font.streams[i]));
        directCharProcs.setEntry(PDFInplaceOrMemoryString(glyph.name), font.streamObjects[i]);
    }

    const QByteArray toUnicodeData = createToUnicode(glyphs);
    PDFDictionaryBuilder toUnicodeDictionary;
    toUnicodeDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(toUnicodeData.size()));
    const PDFObject toUnicode = PDFObject::createStream(PDFStream(toUnicodeDictionary, QByteArray(toUnicodeData)));
    const PDFObjectReference toUnicodeReference = session->addNewObject(toUnicode);

    QByteArray fontName = family.name.toLatin1();
    fontName.replace(' ', "");
    if (fontName.isEmpty())
    {
        fontName = "Fallback";
    }
    fontName = QByteArray(FONT_NAME_TAG) + fontName;

    PDFDictionaryBuilder descriptor;
    descriptor.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("FontDescriptor"));
    descriptor.setEntry(PDFInplaceOrMemoryString("FontName"), PDFObject::createName(fontName));
    descriptor.setEntry(PDFInplaceOrMemoryString("FontFamily"), PDFObject::createString(family.name.toUtf8()));
    descriptor.setEntry(PDFInplaceOrMemoryString("Flags"), PDFObject::createInteger(4));
    descriptor.setEntry(PDFInplaceOrMemoryString("ItalicAngle"), PDFObject::createInteger(0));
    descriptor.setEntry(PDFInplaceOrMemoryString("Ascent"), PDFObject::createReal(box.bottom()));
    descriptor.setEntry(PDFInplaceOrMemoryString("Descent"), PDFObject::createReal(box.top()));
    descriptor.setEntry(PDFInplaceOrMemoryString("FontBBox"), createRealArray({ box.left(), box.top(), box.right(), box.bottom() }));

    PDFDictionaryBuilder encoding;
    encoding.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Encoding"));
    encoding.setEntry(PDFInplaceOrMemoryString("Differences"), PDFObject::createArray(std::move(differences)));

    auto createFontDictionary = [&](PDFObject charProcsObject, PDFObject toUnicodeObject)
    {
        PDFDictionaryBuilder dictionary;
        dictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        dictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Type3"));
        dictionary.setEntry(PDFInplaceOrMemoryString("FontBBox"), createRealArray({ box.left(), box.top(), box.right(), box.bottom() }));
        dictionary.setEntry(PDFInplaceOrMemoryString("FontMatrix"), createRealArray({ 0.001, 0.0, 0.0, 0.001, 0.0, 0.0 }));
        dictionary.setEntry(PDFInplaceOrMemoryString("FirstChar"), PDFObject::createInteger(FIRST_CODE));
        dictionary.setEntry(PDFInplaceOrMemoryString("LastChar"), PDFObject::createInteger(FIRST_CODE + PDFInteger(glyphs.size()) - 1));
        dictionary.setEntry(PDFInplaceOrMemoryString("Widths"), PDFObject::createArray(PDFArrayBuilder(widths)));
        dictionary.setEntry(PDFInplaceOrMemoryString("Encoding"), PDFObject::createDictionary(PDFDictionaryBuilder(encoding)));
        dictionary.setEntry(PDFInplaceOrMemoryString("CharProcs"), std::move(charProcsObject));
        dictionary.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(PDFDictionaryBuilder()));
        dictionary.setEntry(PDFInplaceOrMemoryString("FontDescriptor"), PDFObject::createDictionary(PDFDictionaryBuilder(descriptor)));
        dictionary.setEntry(PDFInplaceOrMemoryString("ToUnicode"), std::move(toUnicodeObject));
        return PDFObject::createDictionary(std::move(dictionary));
    };

    const PDFObject fontObject = createFontDictionary(PDFObject::createDictionary(std::move(charProcs)), PDFObject::createReference(toUnicodeReference));
    const PDFObject directObject = createFontDictionary(PDFObject::createDictionary(std::move(directCharProcs)), toUnicode);
    const PDFObjectReference reference = session->addNewObject(fontObject);

    Version version;
    version.familyKey = familyKey;
    version.fontIndex = fontIndex;
    version.glyphCount = glyphs.size();
    version.object = fontObject;
    version.undoPosition = undoPosition;
    try
    {
        const QByteArray fontId = "PDF4QT-fallback-" + QByteArray::number(reference.objectNumber) + "-" + QByteArray::number(reference.generation);
        version.font = PDFFont::createFont(directObject, fontId, document);
    }
    catch (const PDFException&)
    {
        version.font.reset();
    }

    versions[reference] = std::move(version);
    font.versions.push_back(reference);
    return reference;
}

PDFContentFontProvider::PDFContentFontProvider(const PDFDocument* document) :
    m_impl(std::make_unique<Impl>(document))
{

}

PDFContentFontProvider::~PDFContentFontProvider() = default;

std::vector<PDFContentFallbackGlyph> PDFContentFontProvider::encode(PDFContentEditSession* session, const std::u32string& codePoints, const PDFContentFontRequest& request)
{
    std::vector<PDFContentFallbackGlyph> result(codePoints.size());
    for (size_t i = 0; i < codePoints.size(); ++i)
    {
        result[i].codePoint = codePoints[i];
    }

    if (!session || codePoints.size() > MAXIMUM_CODE_POINTS_OF_CALL)
    {
        return result;
    }

    const QByteArray key = request.getKey();
    Impl::Family& family = m_impl->getFamily(request);
    std::set<size_t> touched;
    std::vector<std::optional<std::pair<size_t, size_t>>> assignments(codePoints.size());

    for (size_t i = 0; i < codePoints.size(); ++i)
    {
        const char32_t codePoint = codePoints[i];
        auto it = family.codes.find(codePoint);
        if (it != family.codes.end())
        {
            assignments[i] = it->second;
            continue;
        }

        std::optional<Impl::Glyph> glyph = m_impl->extractGlyph(family, codePoint);
        if (!glyph)
        {
            // No font has it: reported (not encoded), never an empty glyph
            continue;
        }

        if (family.fonts.empty() || family.fonts.back().glyphs.size() >= size_t(LAST_CODE - FIRST_CODE + 1))
        {
            if (family.fonts.size() >= MAXIMUM_FONTS_OF_REQUEST)
            {
                continue;
            }
            family.fonts.emplace_back();
        }

        const size_t fontIndex = family.fonts.size() - 1;
        family.fonts[fontIndex].glyphs.push_back(std::move(*glyph));
        const std::pair<size_t, size_t> assignment(fontIndex, family.fonts[fontIndex].glyphs.size() - 1);
        family.codes[codePoint] = assignment;
        assignments[i] = assignment;
        touched.insert(fontIndex);
    }

    // A font, which got glyphs, gets a new version; a font, whose newest version the session has
    // dropped (a refused or a forgotten command), gets one again
    std::map<size_t, PDFObjectReference> fontReferences;
    for (const auto& assignment : assignments)
    {
        if (!assignment || fontReferences.count(assignment->first))
        {
            continue;
        }

        const size_t fontIndex = assignment->first;
        const Impl::Font& font = family.fonts[fontIndex];
        PDFObjectReference reference;
        if (!touched.count(fontIndex) && !font.versions.empty() && m_impl->isVersionAlive(session, font.versions.back()))
        {
            reference = font.versions.back();
        }
        else
        {
            reference = m_impl->createVersion(session, key, fontIndex);
        }
        fontReferences[fontIndex] = reference;
    }

    for (size_t i = 0; i < codePoints.size(); ++i)
    {
        if (!assignments[i])
        {
            continue;
        }

        const auto [fontIndex, glyphIndex] = *assignments[i];
        const PDFObjectReference reference = fontReferences[fontIndex];
        auto versionIt = m_impl->versions.find(reference);
        if (versionIt == m_impl->versions.end() || !versionIt->second.font)
        {
            continue;
        }

        PDFContentFallbackGlyph& glyph = result[i];
        glyph.isEncoded = true;
        glyph.font = reference;
        glyph.fontPointer = versionIt->second.font;
        glyph.code = QByteArray(1, char(FIRST_CODE + int(glyphIndex)));
        glyph.width = family.fonts[fontIndex].glyphs[glyphIndex].advance * 0.001;
    }

    return result;
}

bool PDFContentFontProvider::hasGlyph(char32_t codePoint, const PDFContentFontRequest& request)
{
    Impl::Family& family = m_impl->getFamily(request);
    if (family.codes.count(codePoint))
    {
        return true;
    }
    return m_impl->extractGlyph(family, codePoint).has_value();
}

bool PDFContentFontProvider::isFallbackFont(PDFObjectReference reference) const
{
    return m_impl->versions.count(reference) > 0;
}

PDFObjectReference PDFContentFontProvider::getLatestFont(const PDFContentEditSession* session, PDFObjectReference reference) const
{
    auto it = m_impl->versions.find(reference);
    if (it == m_impl->versions.end())
    {
        return reference;
    }

    const Impl::Version& version = it->second;
    auto familyIt = m_impl->families.find(version.familyKey);
    if (familyIt == m_impl->families.end() || version.fontIndex >= familyIt->second.fonts.size())
    {
        return reference;
    }

    // The newest version, which still exists, has every code of the older ones
    const std::vector<PDFObjectReference>& versions = familyIt->second.fonts[version.fontIndex].versions;
    for (auto versionIt = versions.rbegin(); versionIt != versions.rend(); ++versionIt)
    {
        if (m_impl->isVersionAlive(session, *versionIt))
        {
            auto newer = m_impl->versions.find(*versionIt);
            if (newer != m_impl->versions.end() && newer->second.glyphCount >= version.glyphCount)
            {
                return *versionIt;
            }
        }
    }

    return m_impl->isVersionAlive(session, reference) ? reference : PDFObjectReference();
}

PDFFontPointer PDFContentFontProvider::getFont(PDFObjectReference reference) const
{
    auto it = m_impl->versions.find(reference);
    return it != m_impl->versions.end() ? it->second.font : PDFFontPointer();
}

std::optional<PDFContentPath> PDFContentFontProvider::getGlyphPath(PDFObjectReference font, unsigned int code) const
{
    auto it = m_impl->versions.find(font);
    if (it == m_impl->versions.end() || code < unsigned(FIRST_CODE))
    {
        return std::nullopt;
    }

    const size_t index = code - unsigned(FIRST_CODE);
    auto familyIt = m_impl->families.find(it->second.familyKey);
    if (index >= it->second.glyphCount || familyIt == m_impl->families.end() || it->second.fontIndex >= familyIt->second.fonts.size())
    {
        return std::nullopt;
    }

    return familyIt->second.fonts[it->second.fontIndex].glyphs[index].path;
}

std::optional<PDFContentFontRequest> PDFContentFontProvider::getRequest(PDFObjectReference font) const
{
    auto it = m_impl->versions.find(font);
    if (it == m_impl->versions.end())
    {
        return std::nullopt;
    }

    auto familyIt = m_impl->families.find(it->second.familyKey);
    return familyIt != m_impl->families.end() ? std::optional<PDFContentFontRequest>(familyIt->second.request) : std::nullopt;
}

bool PDFContentFontProvider::isEmbeddingPermitted(const QByteArray& os2Table)
{
    // OpenType specification, OS/2 table: fsType is the uint16 at the offset 8
    if (os2Table.size() < 10)
    {
        return true;
    }

    const quint16 fsType = quint16((quint16(quint8(os2Table[8])) << 8) | quint16(quint8(os2Table[9])));
    return (fsType & 0x0002) == 0 && (fsType & 0x0200) == 0;
}

bool PDFContentFontProvider::isSubsettingPermitted(const QByteArray& os2Table)
{
    // OpenType specification, OS/2 table, fsType bit 8 (0x0100): "No subsetting"
    if (os2Table.size() < 10)
    {
        return true;
    }

    const quint16 fsType = quint16((quint16(quint8(os2Table[8])) << 8) | quint16(quint8(os2Table[9])));
    return (fsType & 0x0100) == 0;
}

std::map<PDFObjectReference, PDFObjectReference> PDFContentFontProvider::getVersionMap(const PDFContentEditSession* session) const
{
    std::map<PDFObjectReference, PDFObjectReference> result;
    for (const auto& item : m_impl->versions)
    {
        if (!m_impl->isVersionAlive(session, item.first))
        {
            continue;
        }

        const PDFObjectReference latest = getLatestFont(session, item.first);
        if (latest.isValid() && latest != item.first)
        {
            result[item.first] = latest;
        }
    }
    return result;
}

}   // namespace pdf
