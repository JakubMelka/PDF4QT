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

// Edit Content: the font objects of an embedded subset of a TrueType font and what the document writer writes of them
// (the contracts 2, 4 and 5 of pdfcontentfontembedding.h). The standard: ISO 32000-2, 9.6.3, 9.7.4 (Table 115), 9.7.5.2,
// 9.7.6 (Table 119), 9.8 (Tables 120, 121), 9.9.1 (Table 125), 9.9.2, 9.10.3.

#include "pdfcontentfontembedding.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstate.h"
#include "pdfcontenttextlayout.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfobjectutils.h"
#include "pdfstreamfilters.h"

#include <QCryptographicHash>

#include <algorithm>
#include <cmath>
#include <set>

namespace pdf
{

/// The private functions of PDFContentFontEmbedding (static members only)
class PDFContentFontEmbeddingHelper
{
public:
    PDFContentFontEmbeddingHelper() = delete;

    /// A value of the font in thousandths of the em: v x 1000 / unitsPerEm (0 for unitsPerEm 0)
    static double scale(double value, quint16 unitsPerEm)
    {
        return unitsPerEm != 0 ? value * 1000.0 / double(unitsPerEm) : 0.0;
    }

    /// Rounded to the nearest integer, a half away from zero (std::round)
    static PDFInteger round(double value)
    {
        return PDFInteger(std::round(value));
    }

    /// The characters of a name of a font, which are kept in /BaseFont and /FontName: A - Z, a - z, 0 - 9, "-", "_",
    /// "."; at most 63 of them (contract 2, "the name")
    static QByteArray getPlainName(const QString& name)
    {
        QByteArray result;
        for (const QChar character : name)
        {
            const char16_t value = character.unicode();
            const bool isKept = (value >= u'A' && value <= u'Z') || (value >= u'a' && value <= u'z') || (value >= u'0' && value <= u'9') ||
                                value == u'-' || value == u'_' || value == u'.';
            if (isKept)
            {
                result.append(char(value));
                if (result.size() == 63)
                {
                    break;
                }
            }
        }
        return result;
    }

    /// A number of a font object: an integer object, when the value is a whole number, which fits, else a real one
    static PDFObject createNumber(PDFReal value)
    {
        if (std::isfinite(value) && std::floor(value) == value && std::abs(value) < 1.0e15)
        {
            return PDFObject::createInteger(PDFInteger(value));
        }
        return PDFObject::createReal(value);
    }

    /// A stream compressed by the flate filter (ISO 32000-2, 7.4.4); \p length1 adds /Length1 (Table 125)
    static PDFObject createCompressedStream(const QByteArray& data, bool isLength1)
    {
        QByteArray compressed = PDFFlateDecodeFilter::compress(data);
        PDFDictionaryBuilder dictionary;
        dictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(PDFInteger(compressed.size())));
        if (isLength1)
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("Length1"), PDFObject::createInteger(PDFInteger(data.size())));
        }
        dictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
        return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(compressed)));
    }

    /// A code point as UTF-16BE in uppercase hexadecimal digits: four, or eight for a surrogate pair
    static QByteArray getUtf16Hex(char32_t codePoint)
    {
        const QString text = QString::fromUcs4(&codePoint, 1);
        QByteArray value;
        for (const QChar character : text)
        {
            value.append(char((character.unicode() >> 8) & 0xFF));
            value.append(char(character.unicode() & 0xFF));
        }
        return value.toHex().toUpper();
    }

    /// The text of /ToUnicode (contract 2): the CIDs ascending, at most 100 per section, every line ended by one LF
    static QByteArray createToUnicode(const PDFContentEmbeddedFont& font, const std::vector<quint16>& cids)
    {
        QByteArray data;
        data.append("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n");
        data.append("/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n");
        data.append("/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n");
        data.append("1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n");

        constexpr size_t SECTION = 100;
        for (size_t first = 0; first < cids.size(); first += SECTION)
        {
            const size_t count = std::min(SECTION, cids.size() - first);
            data.append(QByteArray::number(qulonglong(count)) + " beginbfchar\n");
            for (size_t i = first; i < first + count; ++i)
            {
                const quint16 cid = cids[i];
                const QByteArray code = QByteArray::number(uint(cid), 16).rightJustified(4, '0').toUpper();
                data.append("<" + code + "> <" + getUtf16Hex(font.glyphs[cid - 1].codePoint) + ">\n");
            }
            data.append("endbfchar\n");
        }

        data.append("endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
        return data;
    }

    /// The font descriptor (contract 2, "the descriptor"; Tables 120 and 121)
    static PDFObject createDescriptor(const PDFContentEmbeddedFace& face, const QByteArray& name, PDFObjectReference fontFile)
    {
        const PDFTrueTypeFaceInfo& info = face.info;
        const quint16 unitsPerEm = info.unitsPerEm;

        PDFInteger flags = 4;
        if (info.isFixedPitch)
        {
            flags += 1;
        }
        const int familyClass = (int(info.familyClass) >> 8) & 0xFF;
        if (familyClass == 1 || familyClass == 2 || familyClass == 3 || familyClass == 4 || familyClass == 5 || familyClass == 7)
        {
            flags += 2;
        }
        if (familyClass == 10)
        {
            flags += 8;
        }
        if ((info.macStyle & 0x0002) != 0 || (info.fsSelection & 0x0001) != 0 || (info.fsSelection & 0x0200) != 0 || info.italicAngle != 0.0)
        {
            flags += 64;
        }

        const PDFInteger ascent = round(scale(info.ascender, unitsPerEm));
        PDFInteger descent = round(scale(info.descender, unitsPerEm));
        if (descent >= 0)
        {
            // Table 120: "The value shall be a negative number" - the lowest point of the glyphs ("head"), at least
            // one unit below the base line
            descent = std::min(PDFInteger(std::floor(scale(info.yMin, unitsPerEm))), PDFInteger(-1));
        }
        const PDFInteger capHeight = info.hasCapHeight ? round(scale(info.capHeight, unitsPerEm)) : ascent;

        PDFInteger stemV = 0;
        if (info.weightClass != 0)
        {
            const int weight = std::clamp(int(info.weightClass), 1, 1000);
            stemV = round(10.0 + 220.0 * double(weight - 50) / 900.0);
        }

        PDFArrayBuilder box;
        box.appendItem(PDFObject::createInteger(PDFInteger(std::floor(scale(info.xMin, unitsPerEm)))));
        box.appendItem(PDFObject::createInteger(PDFInteger(std::floor(scale(info.yMin, unitsPerEm)))));
        box.appendItem(PDFObject::createInteger(PDFInteger(std::ceil(scale(info.xMax, unitsPerEm)))));
        box.appendItem(PDFObject::createInteger(PDFInteger(std::ceil(scale(info.yMax, unitsPerEm)))));

        PDFDictionaryBuilder descriptor;
        descriptor.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("FontDescriptor"));
        descriptor.setEntry(PDFInplaceOrMemoryString("FontName"), PDFObject::createName(name));
        if (!face.familyName.isEmpty())
        {
            descriptor.setEntry(PDFInplaceOrMemoryString("FontFamily"), PDFObject::createString(face.familyName.toUtf8()));
        }
        if (info.weightClass != 0)
        {
            const int weight = std::min(std::max(int(info.weightClass), 100), 900);
            descriptor.setEntry(PDFInplaceOrMemoryString("FontWeight"), PDFObject::createInteger(PDFInteger(((weight + 50) / 100) * 100)));
        }
        descriptor.setEntry(PDFInplaceOrMemoryString("Flags"), PDFObject::createInteger(flags));
        descriptor.setEntry(PDFInplaceOrMemoryString("FontBBox"), PDFObject::createArray(std::move(box)));
        descriptor.setEntry(PDFInplaceOrMemoryString("ItalicAngle"), PDFObject::createReal(info.italicAngle));
        descriptor.setEntry(PDFInplaceOrMemoryString("Ascent"), PDFObject::createInteger(ascent));
        descriptor.setEntry(PDFInplaceOrMemoryString("Descent"), PDFObject::createInteger(descent));
        descriptor.setEntry(PDFInplaceOrMemoryString("CapHeight"), PDFObject::createInteger(capHeight));
        descriptor.setEntry(PDFInplaceOrMemoryString("StemV"), PDFObject::createInteger(stemV));
        descriptor.setEntry(PDFInplaceOrMemoryString("FontFile2"), PDFObject::createReference(fontFile));
        return PDFObject::createDictionary(std::move(descriptor));
    }

    /// A dictionary object with one entry set to another value (null, when the object is no dictionary)
    static PDFObject withEntry(const PDFObject& object, const char* key, PDFObject value)
    {
        if (!object.isDictionary())
        {
            return PDFObject();
        }
        PDFDictionaryBuilder dictionary(*object.getDictionary());
        dictionary.setEntry(PDFInplaceOrMemoryString(key), std::move(value));
        return PDFObject::createDictionary(std::move(dictionary));
    }

    /// The CIDs used by the TextShow nodes of the containers per font (by the reference of the font object of each
    /// version, \p fontOfVersion), and the fonts shown without text items (all their CIDs are used). Every node of
    /// every tree once (one visited set, an explicit stack: no recursion).
    static void collectUsedCids(const std::vector<PDFContentContainerPointer>& containers,
                                const std::map<PDFObjectReference, const PDFContentEmbeddedFont*>& fontOfVersion,
                                std::map<const PDFContentEmbeddedFont*, std::set<quint16>>* used,
                                std::set<const PDFContentEmbeddedFont*>* usedWhole)
    {
        std::set<const PDFContentNode*> visited;
        std::vector<const PDFContentNode*> stack;
        for (const PDFContentContainerPointer& container : containers)
        {
            if (container && container->getRoot())
            {
                stack.push_back(container->getRoot().get());
            }
        }

        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back();
            stack.pop_back();
            if (!node || !visited.insert(node).second)
            {
                continue;
            }

            for (const PDFContentNodePointer& child : node->getChildren())
            {
                stack.push_back(child.get());
            }

            if (node->getKind() != PDFContentNodeKind::TextShow || !node->getSymbolicState())
            {
                continue;
            }

            const PDFObject& fontObject = node->getSymbolicState()->getSource(PDFContentStateProperty::Font).object;
            if (!fontObject.isReference())
            {
                continue;
            }

            auto it = fontOfVersion.find(fontObject.getReference());
            if (it == fontOfVersion.cend())
            {
                continue;
            }

            const std::vector<PDFContentTextItem>& items = node->getData().textItems;
            if (items.empty())
            {
                // A show of the font without its items (PDFContentBuildOptions::layoutText off): nobody knows its
                // codes, so every CID of the font is used
                usedWhole->insert(it->second);
                continue;
            }

            std::set<quint16>& cids = (*used)[it->second];
            for (const PDFContentTextItem& item : items)
            {
                if (item.kind == PDFContentTextItem::Kind::Glyph && item.cid >= 1 && item.cid <= 0xFFFF)
                {
                    cids.insert(quint16(item.cid));
                }
            }
        }
    }
};

PDFContentEmbeddedFacePointer PDFContentFontEmbedding::createFace(PDFTrueTypeTables tables, const QString& familyName, PDFTrueTypeSubsetError* error)
{
    PDFTrueTypeFaceInfo info;
    const PDFTrueTypeSubsetError result = PDFTrueTypeSubsetter::readFaceInfo(tables, &info);
    if (error)
    {
        *error = result;
    }
    if (result != PDFTrueTypeSubsetError::None)
    {
        return PDFContentEmbeddedFacePointer();
    }

    auto face = std::make_shared<PDFContentEmbeddedFace>();
    face->tables = std::move(tables);
    face->info = std::move(info);
    face->familyName = familyName;
    return face;
}

bool PDFContentFontEmbedding::isStyleSynthesized(int weight, bool isSlanted, const PDFTrueTypeFaceInfo& info)
{
    // Contract 2, "the synthesized style": the raw font of the request against the tables of the same face
    const bool isFaceBold = (info.macStyle & 0x0001) != 0 || info.weightClass >= 600 || (info.fsSelection & 0x0020) != 0;
    const bool isFaceItalic = (info.macStyle & 0x0002) != 0 || (info.fsSelection & 0x0001) != 0 || (info.fsSelection & 0x0200) != 0;
    return (weight >= 600 && !isFaceBold) || (isSlanted && !isFaceItalic);
}

bool PDFContentFontEmbedding::isShapeDifferent(const PDFTrueTypeGlyphMetrics& metrics, quint16 unitsPerEm, PDFReal pixelSize, PDFReal advance, const QRectF& box)
{
    // Contract 2, "the synthesized style": both in thousandths of the em, the y axis up
    if (unitsPerEm == 0 || !(pixelSize > 0.0) || !std::isfinite(advance))
    {
        return false;
    }

    const PDFReal faceScale = 1000.0 / PDFReal(unitsPerEm);
    const PDFReal rawScale = 1000.0 / pixelSize;

    // The advance: two-sided (an emboldened glyph is wider)
    if (!(std::abs(PDFReal(metrics.advance) * faceScale - advance * rawScale) <= SHAPE_TOLERANCE))
    {
        return true;
    }

    if (!metrics.hasOutline)
    {
        // No outline in the face: the system draws none either, or another shape
        return !box.isNull();
    }

    // The box: one-sided - the tight box of the drawn curve lies inside the box of the points of the glyph, whatever
    // convention the header box follows (the box of all points, or of the curve); only a side OUTSIDE of the header box
    // by more than the tolerance is another shape (an emboldened or a slanted outline reaches out of it)
    auto isOutside = [](PDFReal outside) { return !(outside <= SHAPE_TOLERANCE); };
    return isOutside(PDFReal(metrics.xMin) * faceScale - box.left() * rawScale) || isOutside(box.right() * rawScale - PDFReal(metrics.xMax) * faceScale) ||
           isOutside(PDFReal(metrics.yMin) * faceScale + box.bottom() * rawScale) || isOutside(-box.top() * rawScale - PDFReal(metrics.yMax) * faceScale);
}

QByteArray PDFContentFontEmbedding::getSubsetTag(const QByteArray& fontFile)
{
    // Contract 2, "the name": the first six bytes of the SHA-256 of the program, each modulo 26 as a letter
    const QByteArray digest = QCryptographicHash::hash(fontFile, QCryptographicHash::Sha256);
    QByteArray tag;
    for (int i = 0; i < 6; ++i)
    {
        tag.append(char('A' + quint8(digest[i]) % 26));
    }
    return tag;
}

PDFReal PDFContentFontEmbedding::getWidth(quint16 advance, quint16 unitsPerEm)
{
    // Contract 2, "the widths": exact, not rounded
    return unitsPerEm != 0 ? 1000.0 * PDFReal(advance) / PDFReal(unitsPerEm) : 0.0;
}

std::optional<PDFContentEmbeddedFontObjects> PDFContentFontEmbedding::createObjects(const PDFContentEmbeddedFont& font, const std::vector<quint16>& cids, const PDFContentEmbeddedFontReferences& references)
{
    using Helper = PDFContentFontEmbeddingHelper;

    // The list: at least one CID, each from 1 to the count of the glyphs of the font, each once (at most 65535 by
    // the type of a CID)
    if (cids.empty() || !font.face)
    {
        return std::nullopt;
    }

    std::vector<quint16> sortedCids = cids;
    std::sort(sortedCids.begin(), sortedCids.end());
    if (sortedCids.front() == 0 || size_t(sortedCids.back()) > font.glyphs.size() || std::adjacent_find(sortedCids.begin(), sortedCids.end()) != sortedCids.end())
    {
        return std::nullopt;
    }

    const PDFContentEmbeddedFace& face = *font.face;
    std::vector<quint16> glyphs;
    glyphs.reserve(sortedCids.size());
    for (const quint16 cid : sortedCids)
    {
        glyphs.push_back(font.glyphs[cid - 1].sourceGlyph);
    }

    PDFTrueTypeSubset subset;
    if (PDFTrueTypeSubsetter::createSubset(face.tables, glyphs, &subset) != PDFTrueTypeSubsetError::None || subset.fontFile.isEmpty() ||
        subset.advances.size() != subset.sourceGlyphs.size() || subset.sourceGlyphs.empty() || subset.sourceGlyphs.front() != 0)
    {
        return std::nullopt;
    }

    // The subset index of the glyph of each CID (contract 1, "the numbering": sourceGlyphs ascending)
    std::vector<quint16> subsetIndices;
    subsetIndices.reserve(sortedCids.size());
    for (const quint16 glyph : glyphs)
    {
        auto it = std::lower_bound(subset.sourceGlyphs.cbegin(), subset.sourceGlyphs.cend(), glyph);
        if (it == subset.sourceGlyphs.cend() || *it != glyph)
        {
            return std::nullopt;
        }
        subsetIndices.push_back(quint16(it - subset.sourceGlyphs.cbegin()));
    }

    // The name (9.6.3, 9.9.2): the tag of the program, "+", the PostScript name
    QByteArray plainName = Helper::getPlainName(face.info.postScriptName);
    if (plainName.isEmpty())
    {
        plainName = Helper::getPlainName(face.familyName);
    }
    if (plainName.isEmpty())
    {
        plainName = "Font";
    }
    const QByteArray name = getSubsetTag(subset.fontFile) + "+" + plainName;

    try
    {
        PDFContentEmbeddedFontObjects objects;
        objects.fontFile = Helper::createCompressedStream(subset.fontFile, true);

        // /CIDToGIDMap: two bytes per CID from 0 to the largest one, the subset index of the glyph, 0 for the others
        QByteArray cidToGidMap(2 * (qsizetype(sortedCids.back()) + 1), '\0');
        for (size_t i = 0; i < sortedCids.size(); ++i)
        {
            const qsizetype offset = 2 * qsizetype(sortedCids[i]);
            cidToGidMap[offset] = char((subsetIndices[i] >> 8) & 0xFF);
            cidToGidMap[offset + 1] = char(subsetIndices[i] & 0xFF);
        }
        objects.cidToGidMap = Helper::createCompressedStream(cidToGidMap, false);
        objects.toUnicode = Helper::createCompressedStream(Helper::createToUnicode(font, sortedCids), false);
        objects.descriptor = Helper::createDescriptor(face, name, references.fontFile);

        // /W: runs of consecutive CIDs, the exact advances of the program
        PDFArrayBuilder widths;
        size_t i = 0;
        while (i < sortedCids.size())
        {
            PDFArrayBuilder run;
            size_t j = i;
            do
            {
                run.appendItem(Helper::createNumber(getWidth(subset.advances[subsetIndices[j]], face.info.unitsPerEm)));
                ++j;
            } while (j < sortedCids.size() && sortedCids[j] == sortedCids[j - 1] + 1);

            widths.appendItem(PDFObject::createInteger(PDFInteger(sortedCids[i])));
            widths.appendItem(PDFObject::createArray(std::move(run)));
            i = j;
        }

        PDFDictionaryBuilder systemInfo;
        systemInfo.setEntry(PDFInplaceOrMemoryString("Registry"), PDFObject::createString("Adobe"));
        systemInfo.setEntry(PDFInplaceOrMemoryString("Ordering"), PDFObject::createString("Identity"));
        systemInfo.setEntry(PDFInplaceOrMemoryString("Supplement"), PDFObject::createInteger(0));

        PDFDictionaryBuilder descendant;
        descendant.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        descendant.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("CIDFontType2"));
        descendant.setEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName(name));
        descendant.setEntry(PDFInplaceOrMemoryString("CIDSystemInfo"), PDFObject::createDictionary(std::move(systemInfo)));
        descendant.setEntry(PDFInplaceOrMemoryString("FontDescriptor"), PDFObject::createReference(references.descriptor));
        // /DW (Table 115, a number): the width of the glyph 0 - the glyph of the CID 0 and of every CID the object does
        // not have (/CIDToGIDMap maps them to 0), so their width agrees with the program too (9.7.4.3)
        descendant.setEntry(PDFInplaceOrMemoryString("DW"), Helper::createNumber(getWidth(subset.advances.front(), face.info.unitsPerEm)));
        descendant.setEntry(PDFInplaceOrMemoryString("W"), PDFObject::createArray(std::move(widths)));
        descendant.setEntry(PDFInplaceOrMemoryString("CIDToGIDMap"), PDFObject::createReference(references.cidToGidMap));
        objects.descendant = PDFObject::createDictionary(std::move(descendant));

        PDFArrayBuilder descendantFonts;
        descendantFonts.appendItem(PDFObject::createReference(references.descendant));

        PDFDictionaryBuilder fontDictionary;
        fontDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Type0"));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName(name));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("Encoding"), PDFObject::createName("Identity-H"));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("DescendantFonts"), PDFObject::createArray(std::move(descendantFonts)));
        fontDictionary.setEntry(PDFInplaceOrMemoryString("ToUnicode"), PDFObject::createReference(references.toUnicode));
        objects.font = PDFObject::createDictionary(std::move(fontDictionary));
        return objects;
    }
    catch (const PDFException&)
    {
        // The compression failed: no font
        return std::nullopt;
    }
}

PDFObject PDFContentFontEmbedding::createDirectFontObject(const PDFContentEmbeddedFontObjects& objects)
{
    using Helper = PDFContentFontEmbeddingHelper;

    const PDFObject descriptor = Helper::withEntry(objects.descriptor, "FontFile2", objects.fontFile);
    PDFObject descendant = Helper::withEntry(objects.descendant, "FontDescriptor", descriptor);
    descendant = Helper::withEntry(descendant, "CIDToGIDMap", objects.cidToGidMap);
    if (descriptor.isNull() || descendant.isNull())
    {
        return PDFObject();
    }

    PDFArrayBuilder descendantFonts;
    descendantFonts.appendItem(descendant);
    const PDFObject font = Helper::withEntry(objects.font, "DescendantFonts", PDFObject::createArray(std::move(descendantFonts)));
    return Helper::withEntry(font, "ToUnicode", objects.toUnicode);
}

bool PDFContentFontEmbedding::isEmbeddedFont(const PDFFont* font)
{
    if (!font || font->getFontType() != FontType::Type0)
    {
        return false;
    }

    const FontDescriptor* descriptor = font->getFontDescriptor();
    if (!descriptor || descriptor->fontFile2.isEmpty())
    {
        return false;
    }

    // Six uppercase letters, a plus sign and a name; the letters are the tag of the program of the font itself
    const QByteArray& name = descriptor->fontName;
    if (name.size() < 8 || name[6] != '+')
    {
        return false;
    }
    for (int i = 0; i < 6; ++i)
    {
        if (name[i] < 'A' || name[i] > 'Z')
        {
            return false;
        }
    }
    return name.left(6) == getSubsetTag(descriptor->fontFile2);
}

PDFContentEmbeddedFontWrite PDFContentFontEmbedding::prepareWrite(const PDFContentEditSnapshot& snapshot, const std::vector<PDFContentContainerPointer>& containers)
{
    using Helper = PDFContentFontEmbeddingHelper;

    PDFContentEmbeddedFontWrite result;
    if (snapshot.embeddedFonts.empty())
    {
        return result;
    }

    // The versions of each font (the same PDFContentEmbeddedFontVersion::font pointer), and the six objects of every
    // version of every font
    std::map<const PDFContentEmbeddedFont*, std::vector<const PDFContentEmbeddedFontVersion*>> fonts;
    std::map<PDFObjectReference, const PDFContentEmbeddedFont*> fontOfVersion;
    std::set<PDFObjectReference> versionObjects;
    for (const auto& item : snapshot.embeddedFonts)
    {
        const PDFContentEmbeddedFontVersion* version = item.second.get();
        if (!version || !version->font || !(version->references.font == item.first) || !snapshot.newObjects.count(item.first))
        {
            continue;
        }

        fonts[version->font.get()].push_back(version);
        fontOfVersion[item.first] = version->font.get();
        const PDFContentEmbeddedFontReferences& references = version->references;
        for (const PDFObjectReference reference : { references.font, references.descendant, references.descriptor, references.fontFile, references.cidToGidMap, references.toUnicode })
        {
            versionObjects.insert(reference);
        }
    }
    if (fonts.empty())
    {
        return result;
    }

    // c) PINNED: the references of every other new object and of every replaced object (each once)
    std::set<PDFObjectReference> referenced;
    for (const auto& item : snapshot.newObjects)
    {
        if (!versionObjects.count(item.first))
        {
            const std::set<PDFObjectReference> references = PDFObjectUtils::getDirectReferences(item.second);
            referenced.insert(references.cbegin(), references.cend());
        }
    }
    for (const auto& item : snapshot.replacedObjects)
    {
        const std::set<PDFObjectReference> references = PDFObjectUtils::getDirectReferences(item.second.object);
        referenced.insert(references.cbegin(), references.cend());
    }

    // b) USED: the CIDs of the TextShow nodes of the written containers
    std::map<const PDFContentEmbeddedFont*, std::set<quint16>> used;
    std::set<const PDFContentEmbeddedFont*> usedWhole;
    Helper::collectUsedCids(containers, fontOfVersion, &used, &usedWhole);

    for (const auto& item : fonts)
    {
        const PDFContentEmbeddedFont* font = item.first;
        const std::vector<const PDFContentEmbeddedFontVersion*>& versions = item.second;

        // a) the newest version: the largest glyph count, of equal ones the larger object number of its font object
        const PDFContentEmbeddedFontVersion* newest = versions.front();
        bool isPinned = false;
        for (const PDFContentEmbeddedFontVersion* version : versions)
        {
            if (version->glyphCount > newest->glyphCount ||
                (version->glyphCount == newest->glyphCount && version->references.font.objectNumber > newest->references.font.objectNumber))
            {
                newest = version;
            }
            isPinned = isPinned || referenced.count(version->references.font);
        }
        for (const PDFContentEmbeddedFontVersion* version : versions)
        {
            if (version != newest)
            {
                result.versions[version->references.font] = newest->references.font;
            }
        }

        // d) not pinned and used: the six objects of the newest version with the used CIDs only
        if (isPinned)
        {
            continue;
        }

        std::vector<quint16> cids;
        const size_t glyphCount = std::min(newest->glyphCount, font->glyphs.size());
        if (usedWhole.count(font))
        {
            for (size_t cid = 1; cid <= glyphCount && cid <= 0xFFFF; ++cid)
            {
                cids.push_back(quint16(cid));
            }
        }
        else
        {
            auto usedIt = used.find(font);
            if (usedIt != used.cend())
            {
                for (const quint16 cid : usedIt->second)
                {
                    if (cid <= glyphCount)
                    {
                        cids.push_back(cid);
                    }
                }
            }
        }
        if (cids.empty())
        {
            continue;
        }

        // e) no value: the font stays as the session has it
        const PDFContentEmbeddedFontReferences& references = newest->references;
        const std::optional<PDFContentEmbeddedFontObjects> objects = createObjects(*font, cids, references);
        if (!objects)
        {
            continue;
        }

        if (!result.isChanged)
        {
            result.newObjects = snapshot.newObjects;
            result.isChanged = true;
        }

        const std::pair<PDFObjectReference, const PDFObject*> replacements[] = { { references.font, &objects->font },
                                                                                { references.descendant, &objects->descendant },
                                                                                { references.descriptor, &objects->descriptor },
                                                                                { references.fontFile, &objects->fontFile },
                                                                                { references.cidToGidMap, &objects->cidToGidMap },
                                                                                { references.toUnicode, &objects->toUnicode } };
        for (const auto& replacement : replacements)
        {
            auto it = result.newObjects.find(replacement.first);
            if (it != result.newObjects.end())
            {
                it->second = *replacement.second;
            }
        }
    }

    return result;
}

}   // namespace pdf
