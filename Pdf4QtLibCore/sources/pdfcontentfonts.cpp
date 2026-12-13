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
// (zadani_jadro.md 4.7). A fallback font is an embedded subset of the TrueType face of a system
// font (a Type 0 font, pdfcontentfontembedding.h, contract 2), or - for a face, which cannot be
// embedded - a Type 3 font (ISO 32000-2, 9.6.4): /FontMatrix [0.001 0 0 0.001 0 0], the glyph
// procedures "w 0 d0" and the outline filled by the nonzero winding number rule, /Encoding with
// /Differences, /ToUnicode, a /FontDescriptor (required for a Type 3 font in Tagged PDF, ISO
// 32000-2, 9.8.1). The outlines come from a system font as in PDFEditorFallbackFontManager; a font,
// which forbids embedding (fsType), is skipped.

#include "pdfcontentfonts.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfontembedding.h"
#include "pdfcontentstreamtext.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontentundostack.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdftruetypesubsetter.h"

#include <QFont>
#include <QPainterPath>
#include <QRawFont>

#include <algorithm>
#include <cmath>
#include <set>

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

    /// Stage E7 (contract 3): a source of a request - its own system font (the index 0, the substitute) or the font
    /// k of the cascade (the index k + 1) - as the embedding sees it
    struct Source
    {
        bool isAsked = false;           ///< The embedding was decided (isSourceEmbeddable)
        bool isEmbeddable = false;      ///< With isAsked: the source is embeddable; false is for good
        QByteArray key;                 ///< With isEmbeddable: the key of its face, when it was decided (getFaceKey)
    };

    /// Stage E7 (contract 3, "what stays in memory"): what is known of a face by its key - refused for good, or
    /// accepted; the face with its tables while somebody holds it (a font of the session, a snapshot, the caller)
    struct Face
    {
        bool isRefused = false;
        std::weak_ptr<const PDFContentEmbeddedFace> face;
    };

    /// Stage E7 (contract 3): one embedded font of a request - one source, at most MAXIMUM_EMBEDDED_CODES CIDs
    struct EmbeddedFont
    {
        size_t source = 0;                              ///< The source of the glyphs (Source)
        PDFContentEmbeddedFontPointer value;            ///< The face and the characters so far; a new value, when it changes
        std::vector<PDFObjectReference> versions;       ///< In the order of their creation
        std::vector<PDFReal> widths;                    ///< The width of each CID (index CID - 1) in /W of the newest version
        mutable std::map<quint16, PDFContentPath> paths;    ///< The outline of a glyph of the face by its index (getGlyphPath)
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
        std::map<size_t, Source> sources;                       ///< Stage E7: the sources asked by the embedding, by their index
        std::vector<EmbeddedFont> embeddedFonts;                ///< Stage E7: the embedded fonts of the request
        std::map<char32_t, std::pair<size_t, size_t>> embeddedCodes;    ///< Stage E7: code point -> embedded font index, CID - 1
    };

    /// A version of a font
    struct Version
    {
        QByteArray familyKey;
        size_t fontIndex = 0;       ///< Of Family::fonts, with isEmbedded of Family::embeddedFonts
        size_t glyphCount = 0;
        PDFFontPointer font;
        PDFObject object;           ///< The font dictionary given to the session (a number given again by the session names another object)
        size_t undoPosition = 0;    ///< The position of the undo stack, at which it was made (isPending)
        bool isEmbedded = false;    ///< Stage E7: a version of an embedded font (contract 3)
        PDFContentEmbeddedFontReferences references;    ///< With isEmbedded: its six objects
        PDFContentEmbeddedFontObjects objects;          ///< With isEmbedded: the six objects given to the session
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

    // ---- stage E7 (contract 3) ----

    /// The first source of the family, which has the glyph of the code point (one glyph, not the glyph 0), with
    /// that glyph: the substitute when it is permitted, then the permitted fonts of the cascade in their order - the
    /// order of extractGlyph. No value, when none has it.
    std::optional<std::pair<size_t, quint32>> findSource(Family& family, char32_t codePoint);

    /// The raw font of a source (the index of Source); nullptr for an index, which names no font
    const QRawFont* getSourceRawFont(const Family& family, size_t source) const;

    /// The source is embeddable (contract 3, "two kinds of fallback fonts"): decided once per family and source - the
    /// tables of its face are read for the decision and given back by \p face (nullptr: they are released, when
    /// nobody else holds them); the answer of a face is kept by its key, its tables are not
    bool isSourceEmbeddable(Family& family, size_t source, PDFContentEmbeddedFacePointer* face);

    /// The face of an embeddable source with its tables for a font of the session: the face a font of the session
    /// holds already, else its tables read again. nullptr, and the source is not embeddable for good from then on, when
    /// the face read again has another key than at the decision or is refused, or when MAXIMUM_EMBEDDED_FACES faces are
    /// in use by fonts of the session.
    PDFContentEmbeddedFacePointer getSourceFace(Family& family, size_t source);

    /// The key of the face of a raw font: its "head" and "maxp" tables
    static QByteArray getFaceKey(const QRawFont& rawFont);

    /// The system draws a glyph of the raw font of a request otherwise than its face has it (contract 2, "the
    /// synthesized style", the geometry): the glyph of "H", else the first glyph with an outline of the glyphs 1 ... 64,
    /// compared by PDFContentFontEmbedding::isShapeDifferent. false, when the face has no such glyph.
    static bool isShapeSynthesized(const QRawFont& rawFont, const PDFContentEmbeddedFace& face);

    /// The face of a key: the one somebody holds, else the tables of the raw font read (and the key refused for good,
    /// when createFace refuses them)
    PDFContentEmbeddedFacePointer readFace(const QRawFont& rawFont, const QByteArray& key);

    /// The faces held by the embedded fonts of the session (distinct): the face of a font, which has a version the
    /// session has, or which got CIDs in the running call (eraseDeadVersions lets the face of every other font go)
    std::set<const PDFContentEmbeddedFace*> getFacesInUse() const;

    /// The face of an embedded font for a new version of it: the face its value holds, else - the font had no version
    /// left, so its value let the face go - the face of its source taken again by getSourceFace (the same key; nullptr,
    /// when the source is not embeddable any more), given to the font as a NEW value with the same CIDs
    PDFContentEmbeddedFacePointer getFontFace(Family& family, size_t fontIndex);

    /// MAXIMUM_EMBEDDED_FACES faces are in use, and the face of the raw font is none of them (it would be one more)
    bool isOverFaceLimit(const QRawFont& rawFont) const;

    // ---- the versions of both kinds ----

    /// The reference names a version of the font \p fontIndex of the family \p familyKey of the kind \p isEmbedded
    bool isVersionOf(PDFObjectReference reference, const QByteArray& familyKey, size_t fontIndex, bool isEmbedded) const;

    /// The newest version of a font, which the session keeps (isVersionAlive) and which has every character of the
    /// font (\p glyphCount); an invalid reference, when there is none
    PDFObjectReference getCompleteVersion(const PDFContentEditSession* session, const QByteArray& familyKey, size_t fontIndex, bool isEmbedded, size_t glyphCount) const;

    /// Stores a new version: an entry, which has the same reference (a version, whose objects the session has dropped
    /// with its refused command, and whose number it has given again), is erased first with its reference in the list
    /// of its font - a reference is a version of one font only
    void storeVersion(PDFObjectReference reference, Version version);

    /// Erases every version, whose objects the session does not have any more: such objects never come back (an object
    /// enters the session only by addNewObject, the number of a dropped object is given again only to another object).
    /// A version, which is only pending by the undo position, stays (Redo takes it back).
    void eraseDeadVersions(const PDFContentEditSession* session);

    /// The versions of the font of a version (of either kind); nullptr when the family or the font is unknown
    std::vector<PDFObjectReference>* getFontVersions(const Version& version);

    /// A new version of an embedded font as six new objects of the session (all CIDs of the font so far); an invalid
    /// reference, when createObjects gives no value or the session gives other references than the planned ones -
    /// then nothing is left in the session
    PDFObjectReference createEmbeddedVersion(PDFContentEditSession* session, const QByteArray& familyKey, size_t fontIndex);

    /// The versions of the font of a version (of either kind); nullptr when the family or the font is unknown
    const std::vector<PDFObjectReference>* getFontVersions(const Version& version) const;

    /// The outline of a glyph of a raw font in the glyph space of a fallback font (1000 units per em at the pixel size
    /// 1000, the y axis up): the conversion of the Type 3 glyphs and of getGlyphPath of the embedded fonts
    static PDFContentPath getGlyphOutline(const QRawFont& font, quint32 glyphIndex);

    /// The widths of the CIDs 1 ... count in /W of a descendant font (0 for a CID it does not list)
    static std::vector<PDFReal> readWidths(const PDFObject& descendant, size_t count);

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
    /// merged into the step k - 1 at the position k too: then it is taken as undone, while a later step is undone,
    /// which only makes one more version - the snapshot of a write does not ask this, getEmbeddedFonts); while steps
    /// are undone (canRedo), those at the position and above are undone.
    static bool isPending(const PDFContentEditSession* session, size_t position)
    {
        const PDFContentUndoStack* undoStack = session ? session->getUndoStack() : nullptr;
        return undoStack && undoStack->canRedo() && position >= undoStack->getPosition();
    }

    /// The session has the font object of a version (as it was given to it), and the next push keeps it
    bool isVersionAlive(const PDFContentEditSession* session, PDFObjectReference reference) const
    {
        auto it = versions.find(reference);
        return it != versions.end() && isVersionObjectsAlive(session, reference) && !isPending(session, it->second.undoPosition);
    }

    /// The session has every object of a version as it was given to it - whatever the undo position says
    bool isVersionObjectsAlive(const PDFContentEditSession* session, PDFObjectReference reference) const
    {
        auto it = versions.find(reference);
        if (it == versions.end() || !isAlive(session, reference, it->second.object))
        {
            return false;
        }

        // Stage E7: an embedded version is six objects - the session drops them together, but each is tested
        const Version& version = it->second;
        if (version.isEmbedded)
        {
            const PDFContentEmbeddedFontReferences& references = version.references;
            const PDFContentEmbeddedFontObjects& objects = version.objects;
            return isAlive(session, references.descendant, objects.descendant) && isAlive(session, references.descriptor, objects.descriptor) &&
                   isAlive(session, references.fontFile, objects.fontFile) && isAlive(session, references.cidToGidMap, objects.cidToGidMap) &&
                   isAlive(session, references.toUnicode, objects.toUnicode);
        }
        return true;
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

    /// Stage E7: the faces by the key "head" + "maxp" of their raw font (getFaceKey) - the answer kept, the tables only
    /// while somebody holds the face; at most MAXIMUM_EMBEDDED_FACES of them in use by fonts of the session
    std::map<QByteArray, Face> faces;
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

        // /FontFamily is written as UTF-8 (by createVersion and by the embedded fonts, contract 5): the bytes are read
        // as UTF-8, when they are valid UTF-8, else as Latin-1
        QString familyName = QString::fromUtf8(family);
        if (familyName.toUtf8() != family)
        {
            familyName = QString::fromLatin1(family);
        }

        font = QFont(familyName);
        font.setWeight(QFont::Weight(qBound(1, int(descriptor->fontWeight), 1000)));
        font.setItalic(descriptor->isItalic());
        font.setStyleHint(descriptor->isFixedPitch() ? QFont::Monospace : descriptor->isSerif() ? QFont::Serif : QFont::SansSerif);
        name = familyName;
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

    const QList<QPointF> advances = font.advancesForGlyphIndexes({ indices.front() });

    glyph->codePoint = codePoint;
    glyph->name = getGlyphName(codePoint);
    glyph->path = getGlyphOutline(font, indices.front());
    glyph->advance = advances.size() == 1 ? advances.front().x() : font.averageCharWidth();
    if (!std::isfinite(glyph->advance))
    {
        glyph->advance = 0.0;
    }
    return true;
}

PDFContentPath PDFContentFontProvider::Impl::getGlyphOutline(const QRawFont& font, quint32 glyphIndex)
{
    // Qt has the y axis down, the glyph space of PDF up
    const QPainterPath painterPath = QTransform(1, 0, 0, -1, 0, 0).map(font.pathForGlyph(glyphIndex));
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
    return path;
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

std::optional<std::pair<size_t, quint32>> PDFContentFontProvider::Impl::findSource(Family& family, char32_t codePoint)
{
    // The test of extractGlyph: exactly one glyph for the code point alone, not the glyph 0
    const QString text = QString::fromUcs4(&codePoint, 1);
    if (family.isSubstitutePermitted)
    {
        const QList<quint32> indices = family.substitute.glyphIndexesForString(text);
        if (indices.size() == 1 && indices.front() != 0)
        {
            return std::make_pair(size_t(0), indices.front());
        }
    }

    const std::vector<std::pair<QRawFont, bool>>& fonts = getCascade();
    for (size_t i = 0; i < fonts.size(); ++i)
    {
        if (!fonts[i].second)
        {
            continue;
        }

        const QList<quint32> indices = fonts[i].first.glyphIndexesForString(text);
        if (indices.size() == 1 && indices.front() != 0)
        {
            return std::make_pair(i + 1, indices.front());
        }
    }

    return std::nullopt;
}

const QRawFont* PDFContentFontProvider::Impl::getSourceRawFont(const Family& family, size_t source) const
{
    if (source == 0)
    {
        return &family.substitute;
    }
    return source - 1 < cascade.size() ? &cascade[source - 1].first : nullptr;
}

QByteArray PDFContentFontProvider::Impl::getFaceKey(const QRawFont& rawFont)
{
    return rawFont.fontTable("head") + rawFont.fontTable("maxp");
}

bool PDFContentFontProvider::Impl::isShapeSynthesized(const QRawFont& rawFont, const PDFContentEmbeddedFace& face)
{
    PDFTrueTypeGlyphMetrics metrics;
    quint32 glyph = 0;
    const QList<quint32> indices = rawFont.glyphIndexesForString(QStringLiteral("H"));
    if (indices.size() == 1 && indices.front() != 0 && indices.front() <= 0xFFFF &&
        PDFTrueTypeSubsetter::readGlyphMetrics(face.tables, quint16(indices.front()), &metrics) == PDFTrueTypeSubsetError::None && metrics.hasOutline)
    {
        glyph = indices.front();
    }

    // Bound: 64 glyphs read (a refused index ends the search: the face has no more glyphs)
    for (quint16 index = 1; glyph == 0 && index <= 64; ++index)
    {
        const PDFTrueTypeSubsetError error = PDFTrueTypeSubsetter::readGlyphMetrics(face.tables, index, &metrics);
        if (error != PDFTrueTypeSubsetError::None)
        {
            break;
        }
        if (metrics.hasOutline)
        {
            glyph = index;
        }
    }

    if (glyph == 0)
    {
        return false;
    }

    const QList<QPointF> advances = rawFont.advancesForGlyphIndexes({ glyph });
    // The tight box of the drawn outline (the extrema of its curves): the control points of a quadratic segment drawn
    // as a cubic one lie inside the box of the points of the glyph, but not inside the box of its curve
    const QRectF box = rawFont.pathForGlyph(glyph).boundingRect();
    return PDFContentFontEmbedding::isShapeDifferent(metrics, face.info.unitsPerEm, rawFont.pixelSize(), advances.size() == 1 ? advances.front().x() : 0.0, box);
}

PDFContentEmbeddedFacePointer PDFContentFontProvider::Impl::readFace(const QRawFont& rawFont, const QByteArray& key)
{
    Face& entry = faces[key];
    if (entry.isRefused)
    {
        return PDFContentEmbeddedFacePointer();
    }

    PDFContentEmbeddedFacePointer face = entry.face.lock();
    if (face)
    {
        return face;
    }

    PDFTrueTypeTables tables;
    for (const QByteArray& tag : PDFTrueTypeSubsetter::getTableTags())
    {
        QByteArray table = rawFont.fontTable(tag.constData());
        if (!table.isEmpty())
        {
            tables[tag] = std::move(table);
        }
    }

    face = PDFContentFontEmbedding::createFace(std::move(tables), rawFont.familyName(), nullptr);
    if (!face)
    {
        entry.isRefused = true;
        return face;
    }

    entry.face = face;
    return face;
}

std::set<const PDFContentEmbeddedFace*> PDFContentFontProvider::Impl::getFacesInUse() const
{
    std::set<const PDFContentEmbeddedFace*> result;
    for (const auto& item : families)
    {
        for (const EmbeddedFont& font : item.second.embeddedFonts)
        {
            if (font.value && font.value->face)
            {
                result.insert(font.value->face.get());
            }
        }
    }
    return result;
}

PDFContentEmbeddedFacePointer PDFContentFontProvider::Impl::getFontFace(Family& family, size_t fontIndex)
{
    EmbeddedFont& font = family.embeddedFonts[fontIndex];
    if (font.value && font.value->face)
    {
        return font.value->face;
    }

    PDFContentEmbeddedFacePointer face = getSourceFace(family, font.source);
    if (face)
    {
        // A new value: a snapshot, which holds the old one, keeps it as it is
        auto value = std::make_shared<PDFContentEmbeddedFont>();
        value->face = face;
        if (font.value)
        {
            value->glyphs = font.value->glyphs;
        }
        font.value = std::move(value);
    }
    return face;
}

bool PDFContentFontProvider::Impl::isOverFaceLimit(const QRawFont& rawFont) const
{
    const std::set<const PDFContentEmbeddedFace*> facesInUse = getFacesInUse();
    if (facesInUse.size() < MAXIMUM_EMBEDDED_FACES)
    {
        return false;
    }

    auto it = faces.find(getFaceKey(rawFont));
    const PDFContentEmbeddedFacePointer face = it != faces.end() ? it->second.face.lock() : PDFContentEmbeddedFacePointer();
    return !face || !facesInUse.count(face.get());
}

bool PDFContentFontProvider::Impl::isSourceEmbeddable(Family& family, size_t source, PDFContentEmbeddedFacePointer* face)
{
    Source& state = family.sources[source];
    if (state.isAsked)
    {
        return state.isEmbeddable;
    }
    state.isAsked = true;

    // Only a permitted system font is a source (isPermitted: a font file, fsType)
    const QRawFont* rawFont = getSourceRawFont(family, source);
    const bool isPermittedSource = rawFont && (source == 0 ? family.isSubstitutePermitted : cascade[source - 1].second);
    if (!isPermittedSource)
    {
        return false;
    }

    // The face by the key of its raw font: its tables are read for the decision (createFace), the answer is kept by
    // the key; the tables are kept only by the one, who holds the face
    const QByteArray key = getFaceKey(*rawFont);
    PDFContentEmbeddedFacePointer readFaceResult = readFace(*rawFont, key);

    // The style of the own system font of the request must not be synthesized (owner's decision 3): by the flags of the
    // face, and by the geometry - what the raw font draws of a glyph against the glyph of the face. The fonts of the
    // cascade are asked for with the regular style.
    if (readFaceResult && source == 0 &&
        (PDFContentFontEmbedding::isStyleSynthesized(rawFont->weight(), rawFont->style() != QFont::StyleNormal, readFaceResult->info) ||
         isShapeSynthesized(*rawFont, *readFaceResult)))
    {
        readFaceResult.reset();
    }

    state.isEmbeddable = readFaceResult != nullptr;
    state.key = state.isEmbeddable ? key : QByteArray();
    if (face)
    {
        *face = std::move(readFaceResult);
    }
    return state.isEmbeddable;
}

PDFContentEmbeddedFacePointer PDFContentFontProvider::Impl::getSourceFace(Family& family, size_t source)
{
    PDFContentEmbeddedFacePointer face;
    if (!isSourceEmbeddable(family, source, &face))
    {
        return PDFContentEmbeddedFacePointer();
    }

    Source& state = family.sources[source];
    const QRawFont* rawFont = getSourceRawFont(family, source);
    if (!face)
    {
        // Decided earlier: the face a font holds, else its tables read again - the same face, or the source is not
        // embeddable from then on (the font file has changed)
        if (!rawFont || getFaceKey(*rawFont) != state.key)
        {
            state.isEmbeddable = false;
            return PDFContentEmbeddedFacePointer();
        }
        face = readFace(*rawFont, state.key);
    }

    // At most MAXIMUM_EMBEDDED_FACES faces in use by the fonts of the session; a face, which would be one more at a
    // character, stays out for the session (its characters went to Type 3 fonts - as before the fixes). isEmbeddable
    // asks the limit without deciding it (isOverFaceLimit): a face in use is let go with the last version of its fonts.
    const std::set<const PDFContentEmbeddedFace*> facesInUse = getFacesInUse();
    if (!face || (!facesInUse.count(face.get()) && facesInUse.size() >= MAXIMUM_EMBEDDED_FACES))
    {
        state.isEmbeddable = false;
        return PDFContentEmbeddedFacePointer();
    }
    return face;
}

std::vector<PDFReal> PDFContentFontProvider::Impl::readWidths(const PDFObject& descendant, size_t count)
{
    // The /W of createObjects: pairs of a first CID and an array of widths (contract 2)
    std::vector<PDFReal> widths(count, 0.0);
    const PDFObject& widthsObject = descendant.isDictionary() ? descendant.getDictionary()->get("W") : PDFObject();
    if (!widthsObject.isArray())
    {
        return widths;
    }

    const PDFArray* array = widthsObject.getArray();
    for (size_t i = 0; i + 1 < array->getCount(); i += 2)
    {
        const PDFObject& first = array->getItem(i);
        const PDFObject& run = array->getItem(i + 1);
        if (!first.isInt() || !run.isArray() || first.getInteger() < 1)
        {
            continue;
        }

        const PDFArray* runArray = run.getArray();
        for (size_t j = 0; j < runArray->getCount(); ++j)
        {
            const PDFInteger cid = first.getInteger() + PDFInteger(j);
            const PDFObject& width = runArray->getItem(j);
            if (cid >= 1 && size_t(cid) <= count && (width.isInt() || width.isReal()))
            {
                widths[size_t(cid) - 1] = width.isInt() ? PDFReal(width.getInteger()) : width.getReal();
            }
        }
    }
    return widths;
}

PDFObjectReference PDFContentFontProvider::Impl::createEmbeddedVersion(PDFContentEditSession* session, const QByteArray& familyKey, size_t fontIndex)
{
    Family& family = families.at(familyKey);
    EmbeddedFont& font = family.embeddedFonts[fontIndex];
    if (!font.value || !font.value->face || font.value->glyphs.empty())
    {
        return PDFObjectReference();
    }

    // The six references: the next six object numbers of the session, the font object last
    const PDFInteger first = session->getNextNewObjectNumber();
    PDFContentEmbeddedFontReferences references;
    references.fontFile = PDFObjectReference(first, PDFContentEditSession::NEW_OBJECT_GENERATION);
    references.cidToGidMap = PDFObjectReference(first + 1, PDFContentEditSession::NEW_OBJECT_GENERATION);
    references.toUnicode = PDFObjectReference(first + 2, PDFContentEditSession::NEW_OBJECT_GENERATION);
    references.descriptor = PDFObjectReference(first + 3, PDFContentEditSession::NEW_OBJECT_GENERATION);
    references.descendant = PDFObjectReference(first + 4, PDFContentEditSession::NEW_OBJECT_GENERATION);
    references.font = PDFObjectReference(first + 5, PDFContentEditSession::NEW_OBJECT_GENERATION);

    std::vector<quint16> cids;
    cids.reserve(font.value->glyphs.size());
    for (size_t i = 0; i < font.value->glyphs.size(); ++i)
    {
        cids.push_back(quint16(i + 1));
    }

    const std::optional<PDFContentEmbeddedFontObjects> objects = PDFContentFontEmbedding::createObjects(*font.value, cids, references);
    if (!objects)
    {
        return PDFObjectReference();
    }

    // Added in this order; a reference the session gives otherwise than planned drops everything added
    const std::pair<PDFObjectReference, const PDFObject*> items[] = { { references.fontFile, &objects->fontFile },
                                                                      { references.cidToGidMap, &objects->cidToGidMap },
                                                                      { references.toUnicode, &objects->toUnicode },
                                                                      { references.descriptor, &objects->descriptor },
                                                                      { references.descendant, &objects->descendant },
                                                                      { references.font, &objects->font } };
    std::vector<PDFObjectReference> added;
    for (const auto& item : items)
    {
        const PDFObjectReference reference = session->addNewObject(*item.second);
        added.push_back(reference);
        if (!(reference == item.first))
        {
            for (const PDFObjectReference addedReference : added)
            {
                session->removeNewObject(addedReference);
            }
            return PDFObjectReference();
        }
    }

    Version version;
    version.familyKey = familyKey;
    version.fontIndex = fontIndex;
    version.glyphCount = font.value->glyphs.size();
    version.object = objects->font;
    version.undoPosition = getUndoPosition(session);
    version.isEmbedded = true;
    version.references = references;
    version.objects = *objects;
    try
    {
        const QByteArray fontId = "PDF4QT-fallback-" + QByteArray::number(references.font.objectNumber) + "-" + QByteArray::number(references.font.generation);
        version.font = PDFFont::createFont(PDFContentFontEmbedding::createDirectFontObject(*objects), fontId, document);
    }
    catch (const PDFException&)
    {
        version.font.reset();
    }

    if (!version.font)
    {
        // A version, whose font cannot be read, is not stored: nothing is left in the session (the caller gives the
        // characters to the Type 3 fonts)
        for (const auto& item : items)
        {
            session->removeNewObject(item.first);
        }
        return PDFObjectReference();
    }

    font.widths = readWidths(objects->descendant, version.glyphCount);
    storeVersion(references.font, std::move(version));
    return references.font;
}

std::vector<PDFObjectReference>* PDFContentFontProvider::Impl::getFontVersions(const Version& version)
{
    auto familyIt = families.find(version.familyKey);
    if (familyIt == families.end())
    {
        return nullptr;
    }

    Family& family = familyIt->second;
    if (version.isEmbedded)
    {
        return version.fontIndex < family.embeddedFonts.size() ? &family.embeddedFonts[version.fontIndex].versions : nullptr;
    }
    return version.fontIndex < family.fonts.size() ? &family.fonts[version.fontIndex].versions : nullptr;
}

bool PDFContentFontProvider::Impl::isVersionOf(PDFObjectReference reference, const QByteArray& familyKey, size_t fontIndex, bool isEmbedded) const
{
    auto it = versions.find(reference);
    return it != versions.end() && it->second.familyKey == familyKey && it->second.fontIndex == fontIndex && it->second.isEmbedded == isEmbedded;
}

PDFObjectReference PDFContentFontProvider::Impl::getCompleteVersion(const PDFContentEditSession* session, const QByteArray& familyKey, size_t fontIndex, bool isEmbedded, size_t glyphCount) const
{
    auto familyIt = families.find(familyKey);
    if (familyIt == families.end())
    {
        return PDFObjectReference();
    }

    const Family& family = familyIt->second;
    const std::vector<PDFObjectReference>* fontVersions = nullptr;
    if (isEmbedded)
    {
        fontVersions = fontIndex < family.embeddedFonts.size() ? &family.embeddedFonts[fontIndex].versions : nullptr;
    }
    else
    {
        fontVersions = fontIndex < family.fonts.size() ? &family.fonts[fontIndex].versions : nullptr;
    }
    if (!fontVersions)
    {
        return PDFObjectReference();
    }

    // The newest version the session keeps; it has the characters of the font, when its glyph count is theirs (the
    // versions of a font are made with growing glyph counts)
    for (auto it = fontVersions->rbegin(); it != fontVersions->rend(); ++it)
    {
        if (isVersionOf(*it, familyKey, fontIndex, isEmbedded) && isVersionAlive(session, *it))
        {
            return versions.at(*it).glyphCount == glyphCount ? *it : PDFObjectReference();
        }
    }
    return PDFObjectReference();
}

void PDFContentFontProvider::Impl::storeVersion(PDFObjectReference reference, Version version)
{
    auto it = versions.find(reference);
    if (it != versions.end())
    {
        if (std::vector<PDFObjectReference>* oldList = getFontVersions(it->second))
        {
            oldList->erase(std::remove(oldList->begin(), oldList->end(), reference), oldList->end());
        }
        versions.erase(it);
    }

    if (std::vector<PDFObjectReference>* list = getFontVersions(version))
    {
        list->push_back(reference);
    }
    versions.emplace(reference, std::move(version));
}

void PDFContentFontProvider::Impl::eraseDeadVersions(const PDFContentEditSession* session)
{
    for (auto it = versions.begin(); it != versions.end();)
    {
        if (isVersionObjectsAlive(session, it->first))
        {
            ++it;
            continue;
        }

        if (std::vector<PDFObjectReference>* list = getFontVersions(it->second))
        {
            list->erase(std::remove(list->begin(), list->end(), it->first), list->end());
        }
        it = versions.erase(it);
    }

    // An embedded font without any version the session has lets its face go (contract 3, "what stays in memory"): a NEW
    // value with the same CIDs and no face - a snapshot, which holds the old value, keeps its face; the face is taken
    // again by getFontFace, when the font gets its next version. Bound: the embedded fonts of the provider.
    for (auto& item : families)
    {
        for (EmbeddedFont& font : item.second.embeddedFonts)
        {
            if (font.versions.empty() && font.value && font.value->face)
            {
                auto value = std::make_shared<PDFContentEmbeddedFont>();
                value->glyphs = font.value->glyphs;
                font.value = std::move(value);
            }
        }
    }
}

const std::vector<PDFObjectReference>* PDFContentFontProvider::Impl::getFontVersions(const Version& version) const
{
    auto familyIt = families.find(version.familyKey);
    if (familyIt == families.end())
    {
        return nullptr;
    }

    const Family& family = familyIt->second;
    if (version.isEmbedded)
    {
        return version.fontIndex < family.embeddedFonts.size() ? &family.embeddedFonts[version.fontIndex].versions : nullptr;
    }
    return version.fontIndex < family.fonts.size() ? &family.fonts[version.fontIndex].versions : nullptr;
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

    storeVersion(reference, std::move(version));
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

    // The versions, whose objects the session has dropped for good, are forgotten first (their numbers may be given
    // again to the objects of this call)
    m_impl->eraseDeadVersions(session);

    const QByteArray key = request.getKey();
    Impl::Family& family = m_impl->getFamily(request);
    std::set<size_t> touched;
    std::vector<std::optional<std::pair<size_t, size_t>>> assignments(codePoints.size());

    // A glyph of a Type 3 font: the next code of the newest font of the request (the fonts of both kinds of the
    // request together are bounded by MAXIMUM_FONTS_OF_REQUEST)
    auto addType3Glyph = [&family, &touched](Impl::Glyph&& glyph) -> std::optional<std::pair<size_t, size_t>>
    {
        if (family.fonts.empty() || family.fonts.back().glyphs.size() >= size_t(LAST_CODE - FIRST_CODE + 1))
        {
            if (family.fonts.size() + family.embeddedFonts.size() >= MAXIMUM_FONTS_OF_REQUEST)
            {
                return std::nullopt;
            }
            family.fonts.emplace_back();
        }

        const size_t fontIndex = family.fonts.size() - 1;
        const char32_t codePoint = glyph.codePoint;
        family.fonts[fontIndex].glyphs.push_back(std::move(glyph));
        const std::pair<size_t, size_t> assignment(fontIndex, family.fonts[fontIndex].glyphs.size() - 1);
        family.codes[codePoint] = assignment;
        touched.insert(fontIndex);
        return assignment;
    };

    // Stage E7 (contract 3): the characters of the embedded fonts (font index, CID - 1); the characters of the fonts
    // extended by this call (the glyphs before the call are its first ones)
    std::vector<std::optional<std::pair<size_t, size_t>>> embeddedAssignments(codePoints.size());
    std::map<size_t, size_t> embeddedCountsBefore;
    std::map<size_t, std::vector<PDFContentEmbeddedGlyph>> embeddedGlyphs;

    for (size_t i = 0; i < codePoints.size(); ++i)
    {
        // A code point of a request is in one font for good
        const char32_t codePoint = codePoints[i];
        auto it = family.codes.find(codePoint);
        if (it != family.codes.end())
        {
            assignments[i] = it->second;
            continue;
        }

        auto embeddedIt = family.embeddedCodes.find(codePoint);
        if (embeddedIt != family.embeddedCodes.end())
        {
            embeddedAssignments[i] = embeddedIt->second;
            continue;
        }

        // The first source, which has the glyph; no source: reported (not encoded), never an empty glyph
        const std::optional<std::pair<size_t, quint32>> source = m_impl->findSource(family, codePoint);
        const QRawFont* rawFont = source ? m_impl->getSourceRawFont(family, source->first) : nullptr;
        if (!rawFont)
        {
            continue;
        }

        // The newest embedded font of the source holds the face of the source (or takes it again, when it had no
        // version left); a source without a font asks for it
        std::optional<size_t> fontIndex;
        for (size_t index = family.embeddedFonts.size(); index > 0; --index)
        {
            if (family.embeddedFonts[index - 1].source == source->first)
            {
                fontIndex = index - 1;
                break;
            }
        }

        PDFContentEmbeddedFacePointer face;
        if (!fontIndex)
        {
            face = m_impl->getSourceFace(family, source->first);
        }
        else if (family.sources[source->first].isEmbeddable)
        {
            face = m_impl->getFontFace(family, *fontIndex);
        }

        if (face)
        {
            // The newest embedded font of the source, or a new one when it is full
            auto getGlyphCount = [&family, &embeddedGlyphs](size_t index)
            {
                auto glyphsIt = embeddedGlyphs.find(index);
                return glyphsIt != embeddedGlyphs.end() ? glyphsIt->second.size() : family.embeddedFonts[index].value->glyphs.size();
            };

            if (!fontIndex || getGlyphCount(*fontIndex) >= size_t(MAXIMUM_EMBEDDED_CODES))
            {
                if (family.fonts.size() + family.embeddedFonts.size() >= MAXIMUM_FONTS_OF_REQUEST)
                {
                    continue;
                }

                Impl::EmbeddedFont font;
                font.source = source->first;
                auto value = std::make_shared<PDFContentEmbeddedFont>();
                value->face = face;
                font.value = std::move(value);
                family.embeddedFonts.push_back(std::move(font));
                fontIndex = family.embeddedFonts.size() - 1;
            }

            auto glyphsIt = embeddedGlyphs.find(*fontIndex);
            if (glyphsIt == embeddedGlyphs.end())
            {
                const std::vector<PDFContentEmbeddedGlyph>& glyphs = family.embeddedFonts[*fontIndex].value->glyphs;
                embeddedCountsBefore[*fontIndex] = glyphs.size();
                glyphsIt = embeddedGlyphs.emplace(*fontIndex, glyphs).first;
            }

            glyphsIt->second.push_back(PDFContentEmbeddedGlyph{ codePoint, quint16(source->second) });
            const std::pair<size_t, size_t> assignment(*fontIndex, glyphsIt->second.size() - 1);
            family.embeddedCodes[codePoint] = assignment;
            embeddedAssignments[i] = assignment;
            continue;
        }

        Impl::Glyph glyph;
        if (m_impl->extractGlyph(*rawFont, codePoint, &glyph))
        {
            assignments[i] = addType3Glyph(std::move(glyph));
        }
    }

    // Stage E7: the embedded fonts get their new characters (a new value each) and one new version each; a font,
    // whose newest version the session has dropped, gets one again. A version, which cannot be made, ends the
    // embedding of its source for good: the characters new in this call go to the Type 3 fonts in this call, and so
    // do the characters the font had before, when the session has no version of them any more.
    for (auto& item : embeddedGlyphs)
    {
        Impl::EmbeddedFont& font = family.embeddedFonts[item.first];
        auto value = std::make_shared<PDFContentEmbeddedFont>();
        value->face = font.value->face;
        value->glyphs = std::move(item.second);
        font.value = std::move(value);
    }

    std::map<size_t, PDFObjectReference> embeddedReferences;
    for (const auto& assignment : embeddedAssignments)
    {
        if (!assignment || embeddedReferences.count(assignment->first))
        {
            continue;
        }

        const size_t fontIndex = assignment->first;
        Impl::EmbeddedFont& font = family.embeddedFonts[fontIndex];
        const bool isExtended = embeddedCountsBefore.count(fontIndex) > 0;
        PDFObjectReference reference = !isExtended ? m_impl->getCompleteVersion(session, key, fontIndex, true, font.value->glyphs.size()) : PDFObjectReference();
        if (!reference.isValid() && m_impl->getFontFace(family, fontIndex))
        {
            // A font, which had no version left, has taken its face again (getFontFace); no face: taken back below
            reference = m_impl->createEmbeddedVersion(session, key, fontIndex);
        }

        if (!reference.isValid())
        {
            Impl::Source& source = family.sources[font.source];
            source.isAsked = true;
            source.isEmbeddable = false;

            if (isExtended)
            {
                // Only the CIDs given in this call are taken back
                const size_t countBefore = embeddedCountsBefore[fontIndex];
                std::vector<PDFContentEmbeddedGlyph> glyphs = font.value->glyphs;
                for (size_t index = countBefore; index < glyphs.size(); ++index)
                {
                    family.embeddedCodes.erase(glyphs[index].codePoint);
                }
                glyphs.resize(countBefore);

                auto value = std::make_shared<PDFContentEmbeddedFont>();
                value->face = font.value->face;
                value->glyphs = std::move(glyphs);
                font.value = std::move(value);
            }

            // The characters the font had before keep the version they were written with, when the session keeps it;
            // else they are taken back too
            reference = m_impl->getCompleteVersion(session, key, fontIndex, true, font.value->glyphs.size());
        }
        embeddedReferences[fontIndex] = reference;
    }

    for (size_t i = 0; i < codePoints.size(); ++i)
    {
        if (!embeddedAssignments[i])
        {
            continue;
        }

        const size_t embeddedFontIndex = embeddedAssignments[i]->first;
        const Impl::EmbeddedFont& embeddedFont = family.embeddedFonts[embeddedFontIndex];
        if (embeddedReferences[embeddedFontIndex].isValid() && embeddedAssignments[i]->second < embeddedFont.value->glyphs.size())
        {
            continue;
        }

        // A character taken back: a Type 3 glyph of its source (once, also when it is in the call twice); the code
        // point leaves the embedded fonts (its CID stays in its font, and is never given to another code point)
        const size_t source = embeddedFont.source;
        embeddedAssignments[i].reset();
        family.embeddedCodes.erase(codePoints[i]);

        auto it = family.codes.find(codePoints[i]);
        if (it != family.codes.end())
        {
            assignments[i] = it->second;
            continue;
        }

        const QRawFont* rawFont = m_impl->getSourceRawFont(family, source);
        Impl::Glyph glyph;
        if (rawFont && m_impl->extractGlyph(*rawFont, codePoints[i], &glyph))
        {
            assignments[i] = addType3Glyph(std::move(glyph));
        }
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
        PDFObjectReference reference = !touched.count(fontIndex) ? m_impl->getCompleteVersion(session, key, fontIndex, false, font.glyphs.size()) : PDFObjectReference();
        if (!reference.isValid())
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
        if (versionIt == m_impl->versions.end() || !versionIt->second.font || glyphIndex >= versionIt->second.glyphCount)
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

    // Stage E7: the characters of the embedded fonts - the CID as two bytes, the high-order one first, and the width
    // of /W x 0.001 (contract 2, "the widths")
    for (size_t i = 0; i < codePoints.size(); ++i)
    {
        if (!embeddedAssignments[i])
        {
            continue;
        }

        const auto [fontIndex, glyphIndex] = *embeddedAssignments[i];
        const PDFObjectReference reference = embeddedReferences[fontIndex];
        auto versionIt = m_impl->versions.find(reference);
        const Impl::EmbeddedFont& font = family.embeddedFonts[fontIndex];
        if (versionIt == m_impl->versions.end() || !versionIt->second.font || glyphIndex >= versionIt->second.glyphCount || glyphIndex >= font.widths.size())
        {
            continue;
        }

        const size_t cid = glyphIndex + 1;
        PDFContentFallbackGlyph& glyph = result[i];
        glyph.isEncoded = true;
        glyph.isEmbedded = true;
        glyph.font = reference;
        glyph.fontPointer = versionIt->second.font;
        glyph.code = QByteArray(1, char((cid >> 8) & 0xFF)) + QByteArray(1, char(cid & 0xFF));
        glyph.width = font.widths[glyphIndex] * 0.001;
    }

    return result;
}

bool PDFContentFontProvider::hasGlyph(char32_t codePoint, const PDFContentFontRequest& request)
{
    Impl::Family& family = m_impl->getFamily(request);
    if (family.codes.count(codePoint) || family.embeddedCodes.count(codePoint))
    {
        return true;
    }
    return m_impl->findSource(family, codePoint).has_value();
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
    const std::vector<PDFObjectReference>* fontVersions = m_impl->getFontVersions(version);
    if (!fontVersions)
    {
        return reference;
    }

    // The newest version, which still exists, has every code of the older ones (both kinds: a code never changes
    // its glyph in a later version of its font) - a version of the same font only
    const std::vector<PDFObjectReference>& versions = *fontVersions;
    for (auto versionIt = versions.rbegin(); versionIt != versions.rend(); ++versionIt)
    {
        if (m_impl->isVersionOf(*versionIt, version.familyKey, version.fontIndex, version.isEmbedded) && m_impl->isVersionAlive(session, *versionIt))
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
    if (it != m_impl->versions.end() && it->second.isEmbedded)
    {
        // Stage E7: the CID 1 ... the glyph count of the version - the outline of its glyph in the face of its source,
        // converted as the Type 3 glyphs are (kept per glyph)
        auto familyIt = m_impl->families.find(it->second.familyKey);
        if (code < 1 || code > it->second.glyphCount || familyIt == m_impl->families.end() || it->second.fontIndex >= familyIt->second.embeddedFonts.size())
        {
            return std::nullopt;
        }

        const Impl::EmbeddedFont& embeddedFont = familyIt->second.embeddedFonts[it->second.fontIndex];
        const QRawFont* rawFont = m_impl->getSourceRawFont(familyIt->second, embeddedFont.source);
        if (!rawFont || !embeddedFont.value || code > embeddedFont.value->glyphs.size())
        {
            return std::nullopt;
        }

        const quint16 sourceGlyph = embeddedFont.value->glyphs[code - 1].sourceGlyph;
        auto pathIt = embeddedFont.paths.find(sourceGlyph);
        if (pathIt == embeddedFont.paths.end())
        {
            pathIt = embeddedFont.paths.emplace(sourceGlyph, Impl::getGlyphOutline(*rawFont, sourceGlyph)).first;
        }
        return pathIt->second;
    }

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
        // The Type 3 versions only (the document writer tests them by their /CharProcs); the embedded versions are
        // given by getEmbeddedFonts
        if (item.second.isEmbedded || !m_impl->isVersionAlive(session, item.first))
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

// ---- additions of stage E7 (contract 3 of pdfcontentfonts.h) ----

bool PDFContentFontProvider::isEmbeddable(const PDFContentFontRequest& request)
{
    // The own system font of the request: permitted (a font file, fsType), its face accepted, its style not
    // synthesized - decided once per request (isSourceEmbeddable keeps the answer with the family, the tables read for
    // it are released here, when no font of the session holds the face)
    Impl::Family& family = m_impl->getFamily(request);
    if (!family.isSubstitutePermitted)
    {
        return false;
    }

    // MAXIMUM_EMBEDDED_FACES faces in use, and the face of the request is none of them: its first character would be
    // Type 3 - false now, without deciding the source (a face in use is let go with the last version of its fonts) and
    // without reading its tables
    if (m_impl->isOverFaceLimit(family.substitute))
    {
        return false;
    }
    return m_impl->isSourceEmbeddable(family, 0, nullptr);
}

void PDFContentFontProvider::forgetDroppedVersions(const PDFContentEditSession* session)
{
    if (session)
    {
        m_impl->eraseDeadVersions(session);
    }
}

size_t PDFContentFontProvider::getFaceWithTablesCount() const
{
    size_t count = 0;
    for (const auto& item : m_impl->faces)
    {
        count += item.second.face.expired() ? 0 : 1;
    }
    return count;
}

size_t PDFContentFontProvider::getVersionCount() const
{
    return m_impl->versions.size();
}

bool PDFContentFontProvider::isEmbeddedFont(PDFObjectReference reference) const
{
    auto it = m_impl->versions.find(reference);
    return it != m_impl->versions.end() && it->second.isEmbedded;
}

std::map<PDFObjectReference, std::shared_ptr<const PDFContentEmbeddedFontVersion>> PDFContentFontProvider::getEmbeddedFonts(const PDFContentEditSession* session) const
{
    // Lookups only (every snapshot calls it): the current value of each font, one pointer for all of its versions.
    // Every version, whose objects the session has, whatever the undo position says: a version made by a command, which
    // was merged into the step before it, counts as pending while a later step is undone (isPending), but the content
    // names it - the writer must reduce it (contract 4)
    std::map<PDFObjectReference, std::shared_ptr<const PDFContentEmbeddedFontVersion>> result;
    for (const auto& item : m_impl->versions)
    {
        const Impl::Version& version = item.second;
        if (!version.isEmbedded || !m_impl->isVersionObjectsAlive(session, item.first))
        {
            continue;
        }

        auto familyIt = m_impl->families.find(version.familyKey);
        if (familyIt == m_impl->families.end() || version.fontIndex >= familyIt->second.embeddedFonts.size())
        {
            continue;
        }

        auto embeddedVersion = std::make_shared<PDFContentEmbeddedFontVersion>();
        embeddedVersion->font = familyIt->second.embeddedFonts[version.fontIndex].value;
        embeddedVersion->glyphCount = version.glyphCount;
        embeddedVersion->references = version.references;
        result[item.first] = std::move(embeddedVersion);
    }
    return result;
}

}   // namespace pdf
