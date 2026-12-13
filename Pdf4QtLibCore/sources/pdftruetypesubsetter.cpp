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

// The subset of a font with TrueType outlines (contract 1 of pdftruetypesubsetter.h). The formats are written from
// the OpenType specification 1.9.1 and Apple's TrueType Reference Manual; no code of another library is copied or
// translated here.
//
// A font file is data from outside. Every number of a table is read by the functions getU16 / getI16 / getU32 /
// isInside of PDFTrueTypeSubsetterHelper, which compare the offset and the size with the size of the table in 64-bit
// arithmetic; no other code of this file indexes a table. A range of bytes is copied by appendRange only, after its
// offsets were checked.

#include "pdftruetypesubsetter.h"

#include <QtGlobal>

#include <algorithm>
#include <utility>
#include <vector>

namespace pdf
{

/// Private helpers of PDFTrueTypeSubsetter (contract 1 of pdftruetypesubsetter.h)
class PDFTrueTypeSubsetterHelper
{
public:
    PDFTrueTypeSubsetterHelper() = delete;

    // The flags of a component record of a composite glyph
    static constexpr quint16 ARG_1_AND_2_ARE_WORDS = 0x0001;
    static constexpr quint16 WE_HAVE_A_SCALE = 0x0008;
    static constexpr quint16 MORE_COMPONENTS = 0x0020;
    static constexpr quint16 WE_HAVE_AN_X_AND_Y_SCALE = 0x0040;
    static constexpr quint16 WE_HAVE_A_TWO_BY_TWO = 0x0080;
    static constexpr quint16 WE_HAVE_INSTRUCTIONS = 0x0100;

    // The lengths of the heads of the tables read and written
    static constexpr qint64 HEAD_SIZE = 54;
    static constexpr qint64 HHEA_SIZE = 36;
    static constexpr qint64 MAXP_SIZE = 32;
    static constexpr qint64 GLYPH_HEADER_SIZE = 10;

    /// The longest "glyf", whose offsets the format 0 of "loca" (u16, offset / 2) can hold
    static constexpr qint64 MAXIMUM_SHORT_LOCA_GLYF_SIZE = 131070;

    /// The states of a glyph in the walk over the components
    static constexpr quint8 STATE_NEW = 0;
    static constexpr quint8 STATE_ON_PATH = 1;
    static constexpr quint8 STATE_DONE = 2;

    /// The tables of a face, which passed the checks 1 - 5, and the numbers of their heads
    struct Face
    {
        const QByteArray* head = nullptr;
        const QByteArray* hhea = nullptr;
        const QByteArray* maxp = nullptr;
        const QByteArray* hmtx = nullptr;
        const QByteArray* loca = nullptr;
        const QByteArray* glyf = nullptr;
        const QByteArray* cvt = nullptr;
        const QByteArray* fpgm = nullptr;
        const QByteArray* prep = nullptr;
        const QByteArray* os2 = nullptr;
        quint16 numGlyphs = 0;
        quint16 numberOfHMetrics = 0;
        bool isLongLoca = false;
    };

    /// True, when the bytes [offset, offset + size) lie inside of the data (64-bit arithmetic: no overflow)
    static bool isInside(const QByteArray& data, qint64 offset, qint64 size)
    {
        return offset >= 0 && size >= 0 && offset <= qint64(data.size()) - size;
    }

    /// The byte at an offset; 0 outside of the data
    static quint8 getU8(const QByteArray& data, qint64 offset)
    {
        if (!isInside(data, offset, 1))
        {
            return 0;
        }
        return quint8(data.constData()[offset]);
    }

    /// The big-endian u16 at an offset; 0 outside of the data
    static quint16 getU16(const QByteArray& data, qint64 offset)
    {
        if (!isInside(data, offset, 2))
        {
            return 0;
        }
        const uchar* bytes = reinterpret_cast<const uchar*>(data.constData()) + offset;
        return quint16((quint16(bytes[0]) << 8) | quint16(bytes[1]));
    }

    /// The big-endian i16 at an offset; 0 outside of the data
    static qint16 getI16(const QByteArray& data, qint64 offset)
    {
        return qint16(getU16(data, offset));
    }

    /// The big-endian u32 at an offset; 0 outside of the data
    static quint32 getU32(const QByteArray& data, qint64 offset)
    {
        if (!isInside(data, offset, 4))
        {
            return 0;
        }
        const uchar* bytes = reinterpret_cast<const uchar*>(data.constData()) + offset;
        return (quint32(bytes[0]) << 24) | (quint32(bytes[1]) << 16) | (quint32(bytes[2]) << 8) | quint32(bytes[3]);
    }

    /// Writes a big-endian u16 at an offset of data being written (nothing outside of it)
    static void setU16(QByteArray* data, qint64 offset, quint16 value)
    {
        if (isInside(*data, offset, 2))
        {
            char* bytes = data->data() + offset;
            bytes[0] = char((value >> 8) & 0xFF);
            bytes[1] = char(value & 0xFF);
        }
    }

    /// Writes a big-endian u32 at an offset of data being written (nothing outside of it)
    static void setU32(QByteArray* data, qint64 offset, quint32 value)
    {
        if (isInside(*data, offset, 4))
        {
            char* bytes = data->data() + offset;
            bytes[0] = char((value >> 24) & 0xFF);
            bytes[1] = char((value >> 16) & 0xFF);
            bytes[2] = char((value >> 8) & 0xFF);
            bytes[3] = char(value & 0xFF);
        }
    }

    static void appendU16(QByteArray* data, quint16 value)
    {
        data->append(char((value >> 8) & 0xFF));
        data->append(char(value & 0xFF));
    }

    static void appendU32(QByteArray* data, quint32 value)
    {
        data->append(char((value >> 24) & 0xFF));
        data->append(char((value >> 16) & 0xFF));
        data->append(char((value >> 8) & 0xFF));
        data->append(char(value & 0xFF));
    }

    /// Appends the bytes [offset, offset + length) of a table, whose offsets were checked before; a range not
    /// inside of the table (a broken invariant) appends only the part inside of it, never a byte past the table
    static void appendRange(QByteArray* target, const QByteArray& table, qint64 offset, qint64 length)
    {
        Q_ASSERT(isInside(table, offset, length));
        const qint64 begin = std::clamp(offset, qint64(0), qint64(table.size()));
        const qint64 end = std::clamp(offset + std::max(length, qint64(0)), begin, qint64(table.size()));
        target->append(table.constData() + begin, qsizetype(end - begin));
    }

    /// The length padded with zeros to a multiple of four
    static qint64 getPaddedLength(qint64 length)
    {
        return (length + 3) / 4 * 4;
    }

    /// Pads the data with zero bytes to a multiple of \p alignment
    static void pad(QByteArray* data, qint64 alignment)
    {
        while (qint64(data->size()) % alignment != 0)
        {
            data->append('\0');
        }
    }

    /// The checksum of a table: the sum of its u32 words (the table padded with zeros) modulo 2^32
    static quint32 getChecksum(const QByteArray& data)
    {
        quint32 sum = 0;
        for (qint64 offset = 0; offset < qint64(data.size()); offset += 4)
        {
            quint32 word = 0;
            for (qint64 i = 0; i < 4; ++i)
            {
                const qint64 position = offset + i;
                const quint32 byte = position < qint64(data.size()) ? quint32(quint8(data.constData()[position])) : 0u;
                word = (word << 8) | byte;
            }
            sum += word;
        }
        return sum;
    }

    /// The table of a tag; nullptr, when the face has none (missing or empty)
    static const QByteArray* getTable(const PDFTrueTypeTables& tables, const char* tag)
    {
        const auto it = tables.find(QByteArray(tag));
        if (it == tables.cend() || it->second.isEmpty())
        {
            return nullptr;
        }
        return &it->second;
    }

    /// True, when "loca" of the format 0 holds the offsets of a "glyf" of this length
    static bool isShortLoca(qint64 glyfSize)
    {
        return glyfSize <= MAXIMUM_SHORT_LOCA_GLYF_SIZE;
    }

    /// The checks 1 - 5 of the contract, in their order; \p face is filled, when the face is not refused
    static PDFTrueTypeSubsetError readFace(const PDFTrueTypeTables& tables, Face* face);

    /// The range of a glyph in "glyf" (check 8, the range): the offsets of "loca" ascending, inside of "glyf", and
    /// the length 0 or at least the header of a glyph
    static PDFTrueTypeSubsetError getGlyphRange(const Face& face, quint16 glyph, qint64* start, qint64* end);

    /// The component records of a glyph of a checked range (check 8, a composite glyph): every record, the count and
    /// the instructions inside of the glyph, every index below numGlyphs, at most MAXIMUM_COMPONENTS records.
    /// \param components The indices of the components in the order of the records (a simple glyph or a glyph
    ///        without an outline has none)
    /// \param indexOffsets The offsets of their glyphIndex fields from the start of the glyph (may be nullptr)
    /// \returns false for an invalid glyph
    static bool readComponents(const Face& face, qint64 start, qint64 end, std::vector<quint16>* components, std::vector<qint64>* indexOffsets);

    /// The walk over a glyph and its components (the checks 8 - 10). The glyph is checked whole, then marked as on
    /// the current path, then its components are taken in the order of their records: the depth first, then the
    /// path, then a component not done before is walked; then the height of the component (done before or just now)
    /// is tested - depth + 1 + its height above MAXIMUM_COMPONENT_DEPTH is CompositeTooDeep. A glyph checked adds its
    /// padded length to \p glyfSize (above MAXIMUM_SUBSET_SIZE: SubsetTooLarge at once), a glyph done gets its height
    /// in \p heights (the longest chain of components below it; a glyph without components 0) and is appended to
    /// \p visited. The recursion is at most MAXIMUM_COMPONENT_DEPTH + 1 frames deep.
    static PDFTrueTypeSubsetError visitGlyph(const Face& face, quint16 glyph, int depth, std::vector<quint8>* states, std::vector<quint8>* heights, std::vector<quint16>* visited, qint64* glyfSize);

    /// The advance and the left side bearing of a glyph below numGlyphs, as "hmtx" of a checked face gives them
    static void getMetrics(const Face& face, quint16 glyph, quint16* advance, qint16* leftSideBearing);

    /// The rank of a record of "name" by its platform, encoding and language: 1 (a) the best ... 4 (d); 0 = not used
    static int getNameClass(quint16 platform, quint16 encoding, quint16 language);

    /// The name of a nameID: the first record of the best class (contract 1, "name"); empty, when there is none
    static QString readName(const QByteArray& name, quint16 nameId);

    /// The values of the optional tables "OS/2", "post", "name"
    static void readOptionalValues(const PDFTrueTypeTables& tables, PDFTrueTypeFaceInfo* info);
};

PDFTrueTypeSubsetError PDFTrueTypeSubsetterHelper::readFace(const PDFTrueTypeTables& tables, Face* face)
{
    // 1 - TrueType outlines
    if (!getTable(tables, "glyf"))
    {
        return PDFTrueTypeSubsetError::NoGlyphOutlines;
    }

    // 2 - a variable font
    if (getTable(tables, "fvar"))
    {
        return PDFTrueTypeSubsetError::VariableFont;
    }

    // 3 - the size of every table read
    for (const QByteArray& tag : PDFTrueTypeSubsetter::getTableTags())
    {
        const QByteArray* table = getTable(tables, tag.constData());
        if (!table)
        {
            continue;
        }

        // The tables copied as they are into every subset have the small limit
        const bool isCopied = tag == "cvt " || tag == "fpgm" || tag == "prep" || tag == "OS/2";
        const qsizetype limit = isCopied ? PDFTrueTypeSubsetter::MAXIMUM_HINTING_TABLE_SIZE : PDFTrueTypeSubsetter::MAXIMUM_TABLE_SIZE;
        if (table->size() > limit)
        {
            return PDFTrueTypeSubsetError::TableTooLarge;
        }
    }

    // 4 - the tables needed
    Face result;
    result.head = getTable(tables, "head");
    result.hhea = getTable(tables, "hhea");
    result.maxp = getTable(tables, "maxp");
    result.hmtx = getTable(tables, "hmtx");
    result.loca = getTable(tables, "loca");
    result.glyf = getTable(tables, "glyf");
    result.cvt = getTable(tables, "cvt ");
    result.fpgm = getTable(tables, "fpgm");
    result.prep = getTable(tables, "prep");
    result.os2 = getTable(tables, "OS/2");
    if (!result.head || !result.hhea || !result.maxp || !result.hmtx || !result.loca)
    {
        return PDFTrueTypeSubsetError::MissingTable;
    }

    // 5 - the heads of the tables: "head", "maxp", "hhea", then the sizes of "hmtx" and "loca"
    const QByteArray& head = *result.head;
    if (head.size() < HEAD_SIZE)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }
    if (getU32(head, 12) != 0x5F0F3CF5u)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }
    const quint16 unitsPerEm = getU16(head, 18);
    if (unitsPerEm < 16 || unitsPerEm > 16384)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }
    const qint16 indexToLocFormat = getI16(head, 50);
    if (indexToLocFormat != 0 && indexToLocFormat != 1)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }
    result.isLongLoca = indexToLocFormat == 1;

    const QByteArray& maxp = *result.maxp;
    if (maxp.size() < MAXP_SIZE)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }
    if (getU32(maxp, 0) != 0x00010000u)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }
    result.numGlyphs = getU16(maxp, 4);
    if (result.numGlyphs < 1)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }

    const QByteArray& hhea = *result.hhea;
    if (hhea.size() < HHEA_SIZE)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }
    result.numberOfHMetrics = getU16(hhea, 34);
    if (result.numberOfHMetrics < 1 || result.numberOfHMetrics > result.numGlyphs)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }

    const qint64 hmtxSize = 4 * qint64(result.numberOfHMetrics) + 2 * (qint64(result.numGlyphs) - qint64(result.numberOfHMetrics));
    if (qint64(result.hmtx->size()) < hmtxSize)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }

    const qint64 locaSize = (qint64(result.numGlyphs) + 1) * (result.isLongLoca ? 4 : 2);
    if (qint64(result.loca->size()) < locaSize)
    {
        return PDFTrueTypeSubsetError::InvalidTable;
    }

    *face = result;
    return PDFTrueTypeSubsetError::None;
}

PDFTrueTypeSubsetError PDFTrueTypeSubsetterHelper::getGlyphRange(const Face& face, quint16 glyph, qint64* start, qint64* end)
{
    // "loca" holds numGlyphs + 1 entries (check 5) and glyph < numGlyphs: both entries lie inside of it
    const QByteArray& loca = *face.loca;
    qint64 glyphStart = 0;
    qint64 glyphEnd = 0;
    if (face.isLongLoca)
    {
        glyphStart = qint64(getU32(loca, 4 * qint64(glyph)));
        glyphEnd = qint64(getU32(loca, 4 * qint64(glyph) + 4));
    }
    else
    {
        glyphStart = 2 * qint64(getU16(loca, 2 * qint64(glyph)));
        glyphEnd = 2 * qint64(getU16(loca, 2 * qint64(glyph) + 2));
    }

    if (glyphStart > glyphEnd || glyphEnd > qint64(face.glyf->size()))
    {
        return PDFTrueTypeSubsetError::InvalidGlyph;
    }

    const qint64 length = glyphEnd - glyphStart;
    if (length > 0 && length < GLYPH_HEADER_SIZE)
    {
        return PDFTrueTypeSubsetError::InvalidGlyph;
    }

    *start = glyphStart;
    *end = glyphEnd;
    return PDFTrueTypeSubsetError::None;
}

bool PDFTrueTypeSubsetterHelper::readComponents(const Face& face, qint64 start, qint64 end, std::vector<quint16>* components, std::vector<qint64>* indexOffsets)
{
    // The range was checked by getGlyphRange: inside of "glyf", the length 0 (no outline) or at least the header
    const QByteArray& glyf = *face.glyf;
    if (end == start)
    {
        return true;
    }

    const qint16 numberOfContours = getI16(glyf, start);
    if (numberOfContours >= 0)
    {
        // A simple glyph is copied as it is and not read further
        return true;
    }

    // A composite glyph: the records from the offset 10, each inside of [start, end)
    qint64 position = start + GLYPH_HEADER_SIZE;
    quint16 flags = 0;
    int records = 0;
    do
    {
        if (records >= PDFTrueTypeSubsetter::MAXIMUM_COMPONENTS)
        {
            return false;
        }
        ++records;

        if (position + 4 > end)
        {
            return false;
        }
        flags = getU16(glyf, position);
        const quint16 component = getU16(glyf, position + 2);
        if (component >= face.numGlyphs)
        {
            return false;
        }
        components->push_back(component);
        if (indexOffsets)
        {
            indexOffsets->push_back(position + 2 - start);
        }
        position += 4;

        position += (flags & ARG_1_AND_2_ARE_WORDS) ? 4 : 2;
        if (flags & WE_HAVE_A_SCALE)
        {
            position += 2;
        }
        else if (flags & WE_HAVE_AN_X_AND_Y_SCALE)
        {
            position += 4;
        }
        else if (flags & WE_HAVE_A_TWO_BY_TWO)
        {
            position += 8;
        }

        if (position > end)
        {
            return false;
        }
    }
    while (flags & MORE_COMPONENTS);

    // The instructions behind the last record
    if (flags & WE_HAVE_INSTRUCTIONS)
    {
        if (position + 2 > end)
        {
            return false;
        }
        const qint64 count = qint64(getU16(glyf, position));
        position += 2;
        if (position + count > end)
        {
            return false;
        }
    }

    return true;
}

PDFTrueTypeSubsetError PDFTrueTypeSubsetterHelper::visitGlyph(const Face& face, quint16 glyph, int depth, std::vector<quint8>* states, std::vector<quint8>* heights, std::vector<quint16>* visited, qint64* glyfSize)
{
    // The glyph whole first: its range, its records, the count and the instructions
    qint64 start = 0;
    qint64 end = 0;
    const PDFTrueTypeSubsetError rangeError = getGlyphRange(face, glyph, &start, &end);
    if (rangeError != PDFTrueTypeSubsetError::None)
    {
        return rangeError;
    }

    std::vector<quint16> components;
    if (!readComponents(face, start, end, &components, nullptr))
    {
        return PDFTrueTypeSubsetError::InvalidGlyph;
    }

    // Check 11 already here for "glyf" alone: the ranges of a damaged "loca" may overlap (a descending entry between
    // two glyphs, which are not asked for), so the glyphs of a small font may add up to more than the file allowed.
    // The walk stops at once - its work stays bounded by MAXIMUM_SUBSET_SIZE, not by numGlyphs x the size of "glyf".
    *glyfSize += getPaddedLength(end - start);
    if (*glyfSize > PDFTrueTypeSubsetter::MAXIMUM_SUBSET_SIZE)
    {
        return PDFTrueTypeSubsetError::SubsetTooLarge;
    }

    // The depth of a refusal is a property of the glyph, not of the walk: a component done before counts with its
    // height (the longest chain below it), so a set is refused exactly when one of its glyphs is
    (*states)[glyph] = STATE_ON_PATH;
    int height = 0;
    for (const quint16 component : components)
    {
        // The bound of the recursion
        if (depth + 1 > PDFTrueTypeSubsetter::MAXIMUM_COMPONENT_DEPTH)
        {
            return PDFTrueTypeSubsetError::CompositeTooDeep;
        }

        const quint8 state = (*states)[component];
        if (state == STATE_ON_PATH)
        {
            return PDFTrueTypeSubsetError::CompositeCycle;
        }
        if (state == STATE_NEW)
        {
            const PDFTrueTypeSubsetError error = visitGlyph(face, component, depth + 1, states, heights, visited, glyfSize);
            if (error != PDFTrueTypeSubsetError::None)
            {
                return error;
            }
        }

        // The component is done now (before or just above): the chain below it counts at this depth
        const int componentHeight = int((*heights)[component]);
        if (depth + 1 + componentHeight > PDFTrueTypeSubsetter::MAXIMUM_COMPONENT_DEPTH)
        {
            return PDFTrueTypeSubsetError::CompositeTooDeep;
        }
        height = std::max(height, componentHeight + 1);
    }

    // A glyph done is at most MAXIMUM_COMPONENT_DEPTH high (the test above): it fits in a byte
    (*heights)[glyph] = quint8(height);
    (*states)[glyph] = STATE_DONE;
    visited->push_back(glyph);
    return PDFTrueTypeSubsetError::None;
}

void PDFTrueTypeSubsetterHelper::getMetrics(const Face& face, quint16 glyph, quint16* advance, qint16* leftSideBearing)
{
    // "hmtx" holds the records and the trailing bearings of numGlyphs glyphs (check 5)
    const QByteArray& hmtx = *face.hmtx;
    const qint64 longMetrics = qint64(face.numberOfHMetrics);
    if (qint64(glyph) < longMetrics)
    {
        *advance = getU16(hmtx, 4 * qint64(glyph));
        *leftSideBearing = getI16(hmtx, 4 * qint64(glyph) + 2);
    }
    else
    {
        *advance = getU16(hmtx, 4 * (longMetrics - 1));
        *leftSideBearing = getI16(hmtx, 4 * longMetrics + 2 * (qint64(glyph) - longMetrics));
    }
}

int PDFTrueTypeSubsetterHelper::getNameClass(quint16 platform, quint16 encoding, quint16 language)
{
    if (platform == 3 && encoding == 1 && language == 0x0409)
    {
        return 1;
    }
    if (platform == 3 && (encoding == 1 || encoding == 10))
    {
        return 2;
    }
    if (platform == 0)
    {
        return 3;
    }
    if (platform == 1 && encoding == 0)
    {
        return 4;
    }
    return 0;
}

QString PDFTrueTypeSubsetterHelper::readName(const QByteArray& name, quint16 nameId)
{
    if (!isInside(name, 0, 6))
    {
        return QString();
    }

    const quint16 format = getU16(name, 0);
    const quint16 count = getU16(name, 2);
    const qint64 stringOffset = qint64(getU16(name, 4));
    if (format > 1 || count > PDFTrueTypeSubsetter::MAXIMUM_NAME_RECORDS)
    {
        return QString();
    }

    // At most MAXIMUM_NAME_RECORDS records, each of them looked at once; the first record of the best class wins
    QString result;
    int resultClass = 0;
    for (qint64 i = 0; i < qint64(count); ++i)
    {
        const qint64 record = 6 + 12 * i;
        if (!isInside(name, record, 12))
        {
            continue;
        }

        if (getU16(name, record + 6) != nameId)
        {
            continue;
        }

        const int nameClass = getNameClass(getU16(name, record), getU16(name, record + 2), getU16(name, record + 4));
        if (nameClass == 0 || (resultClass != 0 && nameClass >= resultClass))
        {
            continue;
        }

        const qint64 length = qint64(getU16(name, record + 8));
        const qint64 start = stringOffset + qint64(getU16(name, record + 10));
        const bool isUtf16 = nameClass != 4;
        if (!isInside(name, start, length) || length > PDFTrueTypeSubsetter::MAXIMUM_NAME_LENGTH || (isUtf16 && length % 2 != 0))
        {
            continue;
        }

        QString text;
        if (isUtf16)
        {
            // UTF-16BE: the code units one by one (a surrogate pair stays a pair)
            for (qint64 offset = 0; offset < length; offset += 2)
            {
                text.append(QChar(getU16(name, start + offset)));
            }
        }
        else
        {
            // Macintosh: one byte per character, ASCII only
            for (qint64 offset = 0; offset < length; ++offset)
            {
                const quint8 byte = getU8(name, start + offset);
                text.append((byte < 0x20 || byte > 0x7E) ? QLatin1Char('?') : QLatin1Char(char(byte)));
            }
        }

        result = text;
        resultClass = nameClass;
    }

    return result;
}

void PDFTrueTypeSubsetterHelper::readOptionalValues(const PDFTrueTypeTables& tables, PDFTrueTypeFaceInfo* info)
{
    // "OS/2": each field only, when the table is long enough for it
    if (const QByteArray* os2 = getTable(tables, "OS/2"))
    {
        if (isInside(*os2, 4, 2))
        {
            info->weightClass = getU16(*os2, 4);
        }
        if (isInside(*os2, 8, 2))
        {
            info->fsType = getU16(*os2, 8);
        }
        if (isInside(*os2, 30, 2))
        {
            info->familyClass = getI16(*os2, 30);
        }
        if (isInside(*os2, 62, 2))
        {
            info->fsSelection = getU16(*os2, 62);
        }
        if (isInside(*os2, 0, 2) && getU16(*os2, 0) >= 2 && isInside(*os2, 88, 2))
        {
            info->hasCapHeight = true;
            info->capHeight = getI16(*os2, 88);
        }
    }

    // "post": the italic angle (16.16) and the fixed pitch, when the table has its first 16 bytes
    if (const QByteArray* post = getTable(tables, "post"))
    {
        if (isInside(*post, 0, 16))
        {
            info->italicAngle = double(qint32(getU32(*post, 4))) / 65536.0;
            info->isFixedPitch = getU32(*post, 12) != 0;
        }
    }

    // "name": the PostScript name and the family
    if (const QByteArray* name = getTable(tables, "name"))
    {
        info->postScriptName = readName(*name, 6);
        info->familyName = readName(*name, 1);
    }
}

std::vector<QByteArray> PDFTrueTypeSubsetter::getTableTags()
{
    return { QByteArrayLiteral("head"), QByteArrayLiteral("hhea"), QByteArrayLiteral("maxp"), QByteArrayLiteral("hmtx"), QByteArrayLiteral("loca"),
             QByteArrayLiteral("glyf"), QByteArrayLiteral("cvt "), QByteArrayLiteral("fpgm"), QByteArrayLiteral("prep"), QByteArrayLiteral("OS/2"),
             QByteArrayLiteral("post"), QByteArrayLiteral("name"), QByteArrayLiteral("fvar") };
}

PDFTrueTypeSubsetError PDFTrueTypeSubsetter::readFaceInfo(const PDFTrueTypeTables& tables, PDFTrueTypeFaceInfo* info)
{
    using Helper = PDFTrueTypeSubsetterHelper;

    Helper::Face face;
    const PDFTrueTypeSubsetError error = Helper::readFace(tables, &face);
    if (error != PDFTrueTypeSubsetError::None)
    {
        return error;
    }

    PDFTrueTypeFaceInfo result;
    const QByteArray& head = *face.head;
    result.unitsPerEm = Helper::getU16(head, 18);
    result.xMin = Helper::getI16(head, 36);
    result.yMin = Helper::getI16(head, 38);
    result.xMax = Helper::getI16(head, 40);
    result.yMax = Helper::getI16(head, 42);
    result.macStyle = Helper::getU16(head, 44);
    result.numGlyphs = face.numGlyphs;
    result.ascender = Helper::getI16(*face.hhea, 4);
    result.descender = Helper::getI16(*face.hhea, 6);
    Helper::readOptionalValues(tables, &result);

    *info = std::move(result);
    return PDFTrueTypeSubsetError::None;
}

PDFTrueTypeSubsetError PDFTrueTypeSubsetter::createSubset(const PDFTrueTypeTables& tables, const std::vector<quint16>& glyphs, PDFTrueTypeSubset* subset)
{
    using Helper = PDFTrueTypeSubsetterHelper;

    // The checks 1 - 5
    Helper::Face face;
    const PDFTrueTypeSubsetError faceError = Helper::readFace(tables, &face);
    if (faceError != PDFTrueTypeSubsetError::None)
    {
        return faceError;
    }

    // 6 - the length of the list, before anything of it is read
    if (glyphs.size() > MAXIMUM_WANTED_GLYPHS)
    {
        return PDFTrueTypeSubsetError::TooManyGlyphs;
    }

    // 7 - every index of the list (at most MAXIMUM_WANTED_GLYPHS)
    for (const quint16 glyph : glyphs)
    {
        if (glyph >= face.numGlyphs)
        {
            return PDFTrueTypeSubsetError::InvalidGlyphIndex;
        }
    }

    // 8 - 10 - the walk: the glyph 0, then the wanted glyphs ascending by their index, each once. One visited set for
    // the whole call: a glyph is read at most once, so the walk reads at most numGlyphs glyphs.
    std::vector<quint16> roots = glyphs;
    roots.push_back(0);
    std::sort(roots.begin(), roots.end());
    roots.erase(std::unique(roots.begin(), roots.end()), roots.end());

    std::vector<quint8> states(size_t(face.numGlyphs), Helper::STATE_NEW);
    std::vector<quint8> heights(size_t(face.numGlyphs), 0);
    std::vector<quint16> visited;
    qint64 glyfSize = 0;
    for (const quint16 root : roots)
    {
        // A root done before as a component: its height was tested at a depth of at least 1, so it holds at 0 too
        if (states[root] == Helper::STATE_DONE)
        {
            continue;
        }

        const PDFTrueTypeSubsetError error = Helper::visitGlyph(face, root, 0, &states, &heights, &visited, &glyfSize);
        if (error != PDFTrueTypeSubsetError::None)
        {
            return error;
        }
    }

    // 11 - the length of the file, before anything large is allocated
    const qint64 count = qint64(visited.size());
    const bool isShortLoca = Helper::isShortLoca(glyfSize);
    const qint64 locaSize = (count + 1) * (isShortLoca ? 2 : 4);
    qint64 tableCount = 6;
    qint64 fileSize = glyfSize + Helper::getPaddedLength(locaSize) + 4 * count + Helper::getPaddedLength(Helper::HEAD_SIZE) +
                      Helper::getPaddedLength(Helper::HHEA_SIZE) + Helper::getPaddedLength(Helper::MAXP_SIZE);
    for (const QByteArray* table : { face.os2, face.cvt, face.fpgm, face.prep })
    {
        if (table)
        {
            ++tableCount;
            fileSize += Helper::getPaddedLength(qint64(table->size()));
        }
    }
    fileSize += 12 + 16 * tableCount;
    if (fileSize > MAXIMUM_SUBSET_SIZE)
    {
        return PDFTrueTypeSubsetError::SubsetTooLarge;
    }

    // The glyphs of the subset ascending by their source index; the subset index of a glyph is its position
    PDFTrueTypeSubset result;
    std::sort(visited.begin(), visited.end());
    result.sourceGlyphs = visited;

    // "glyf" and "loca": every glyph with its components renumbered, padded to four; "hmtx" and the advances
    QByteArray glyf;
    glyf.reserve(qsizetype(glyfSize));
    QByteArray loca;
    loca.reserve(qsizetype(locaSize));
    QByteArray hmtx;
    hmtx.reserve(qsizetype(4 * count));
    std::vector<qint64> offsets;
    offsets.reserve(size_t(count + 1));
    for (const quint16 glyph : result.sourceGlyphs)
    {
        qint64 start = 0;
        qint64 end = 0;
        const PDFTrueTypeSubsetError rangeError = Helper::getGlyphRange(face, glyph, &start, &end);
        Q_ASSERT(rangeError == PDFTrueTypeSubsetError::None);
        Q_UNUSED(rangeError);

        offsets.push_back(qint64(glyf.size()));
        const qint64 glyphOffset = qint64(glyf.size());
        Helper::appendRange(&glyf, *face.glyf, start, end - start);

        std::vector<quint16> components;
        std::vector<qint64> indexOffsets;
        const bool isValid = Helper::readComponents(face, start, end, &components, &indexOffsets);
        Q_ASSERT(isValid);
        Q_UNUSED(isValid);
        for (size_t i = 0; i < components.size() && i < indexOffsets.size(); ++i)
        {
            const auto it = std::lower_bound(result.sourceGlyphs.cbegin(), result.sourceGlyphs.cend(), components[i]);
            Q_ASSERT(it != result.sourceGlyphs.cend() && *it == components[i]);
            const quint16 subsetIndex = quint16(it - result.sourceGlyphs.cbegin());
            Helper::setU16(&glyf, glyphOffset + indexOffsets[i], subsetIndex);
        }
        Helper::pad(&glyf, 4);

        quint16 advance = 0;
        qint16 leftSideBearing = 0;
        Helper::getMetrics(face, glyph, &advance, &leftSideBearing);
        Helper::appendU16(&hmtx, advance);
        Helper::appendU16(&hmtx, quint16(leftSideBearing));
        result.advances.push_back(advance);
    }
    offsets.push_back(qint64(glyf.size()));

    const bool isWrittenShortLoca = Helper::isShortLoca(qint64(glyf.size()));
    for (const qint64 offset : offsets)
    {
        if (isWrittenShortLoca)
        {
            Helper::appendU16(&loca, quint16(offset / 2));
        }
        else
        {
            Helper::appendU32(&loca, quint32(offset));
        }
    }

    // "head", "hhea", "maxp": the heads of the source with the numbers of the subset
    QByteArray head;
    Helper::appendRange(&head, *face.head, 0, Helper::HEAD_SIZE);
    Helper::setU32(&head, 8, 0);
    Helper::setU16(&head, 50, quint16(isWrittenShortLoca ? 0 : 1));

    QByteArray hhea;
    Helper::appendRange(&hhea, *face.hhea, 0, Helper::HHEA_SIZE);
    Helper::setU16(&hhea, 34, quint16(count));

    QByteArray maxp;
    Helper::appendRange(&maxp, *face.maxp, 0, Helper::MAXP_SIZE);
    Helper::setU16(&maxp, 4, quint16(count));

    // The tables ascending by their tag as bytes ("OS/2" first: 'O' 0x4F is below every lowercase letter)
    std::vector<std::pair<QByteArray, QByteArray>> written;
    if (face.os2)
    {
        written.emplace_back(QByteArrayLiteral("OS/2"), *face.os2);
    }
    if (face.cvt)
    {
        written.emplace_back(QByteArrayLiteral("cvt "), *face.cvt);
    }
    if (face.fpgm)
    {
        written.emplace_back(QByteArrayLiteral("fpgm"), *face.fpgm);
    }
    written.emplace_back(QByteArrayLiteral("glyf"), std::move(glyf));
    written.emplace_back(QByteArrayLiteral("head"), std::move(head));
    written.emplace_back(QByteArrayLiteral("hhea"), std::move(hhea));
    written.emplace_back(QByteArrayLiteral("hmtx"), std::move(hmtx));
    written.emplace_back(QByteArrayLiteral("loca"), std::move(loca));
    written.emplace_back(QByteArrayLiteral("maxp"), std::move(maxp));
    if (face.prep)
    {
        written.emplace_back(QByteArrayLiteral("prep"), *face.prep);
    }

    // The offset table
    const quint16 numTables = quint16(written.size());
    quint16 power = 1;
    quint16 exponent = 0;
    while (power * 2 <= numTables)
    {
        power = quint16(power * 2);
        ++exponent;
    }

    QByteArray file;
    file.reserve(qsizetype(fileSize));
    Helper::appendU32(&file, 0x00010000u);
    Helper::appendU16(&file, numTables);
    Helper::appendU16(&file, quint16(16 * power));
    Helper::appendU16(&file, exponent);
    Helper::appendU16(&file, quint16(16 * numTables - 16 * power));

    // The records, then the tables in their order, each at a multiple of four and padded with zeros
    QByteArray body;
    qint64 offset = 12 + 16 * qint64(numTables);
    qint64 headOffset = -1;
    for (auto& table : written)
    {
        const qint64 length = qint64(table.second.size());
        Helper::pad(&table.second, 4);
        if (table.first == "head")
        {
            headOffset = offset;
        }

        file.append(table.first);
        Helper::appendU32(&file, Helper::getChecksum(table.second));
        Helper::appendU32(&file, quint32(offset));
        Helper::appendU32(&file, quint32(length));
        body.append(table.second);
        offset += qint64(table.second.size());
    }
    file.append(body);
    Q_ASSERT(qint64(file.size()) == fileSize);

    // checkSumAdjustment: the words of the finished file sum up to 0xB1B0AFBA
    Helper::setU32(&file, headOffset + 8, quint32(0xB1B0AFBAu - Helper::getChecksum(file)));

    result.fontFile = std::move(file);
    *subset = std::move(result);
    return PDFTrueTypeSubsetError::None;
}

PDFTrueTypeSubsetError PDFTrueTypeSubsetter::readGlyphMetrics(const PDFTrueTypeTables& tables, quint16 glyph, PDFTrueTypeGlyphMetrics* metrics)
{
    using Helper = PDFTrueTypeSubsetterHelper;

    // The checks 1 - 5
    Helper::Face face;
    const PDFTrueTypeSubsetError faceError = Helper::readFace(tables, &face);
    if (faceError != PDFTrueTypeSubsetError::None)
    {
        return faceError;
    }

    // 7 - the index
    if (glyph >= face.numGlyphs)
    {
        return PDFTrueTypeSubsetError::InvalidGlyphIndex;
    }

    // 8 - the range of the glyph: inside of "glyf", the length 0 or at least the glyph header
    qint64 start = 0;
    qint64 end = 0;
    const PDFTrueTypeSubsetError rangeError = Helper::getGlyphRange(face, glyph, &start, &end);
    if (rangeError != PDFTrueTypeSubsetError::None)
    {
        return rangeError;
    }

    PDFTrueTypeGlyphMetrics result;
    qint16 leftSideBearing = 0;
    Helper::getMetrics(face, glyph, &result.advance, &leftSideBearing);
    if (end > start)
    {
        // The header lies inside of the glyph (getGlyphRange: the length is at least GLYPH_HEADER_SIZE)
        const QByteArray& glyf = *face.glyf;
        result.hasOutline = true;
        result.xMin = Helper::getI16(glyf, start + 2);
        result.yMin = Helper::getI16(glyf, start + 4);
        result.xMax = Helper::getI16(glyf, start + 6);
        result.yMax = Helper::getI16(glyf, start + 8);
    }

    *metrics = result;
    return PDFTrueTypeSubsetError::None;
}

const char* PDFTrueTypeSubsetter::getErrorName(PDFTrueTypeSubsetError error)
{
    switch (error)
    {
        case PDFTrueTypeSubsetError::None:
            return "None";
        case PDFTrueTypeSubsetError::NoGlyphOutlines:
            return "NoGlyphOutlines";
        case PDFTrueTypeSubsetError::VariableFont:
            return "VariableFont";
        case PDFTrueTypeSubsetError::TableTooLarge:
            return "TableTooLarge";
        case PDFTrueTypeSubsetError::MissingTable:
            return "MissingTable";
        case PDFTrueTypeSubsetError::InvalidTable:
            return "InvalidTable";
        case PDFTrueTypeSubsetError::TooManyGlyphs:
            return "TooManyGlyphs";
        case PDFTrueTypeSubsetError::InvalidGlyphIndex:
            return "InvalidGlyphIndex";
        case PDFTrueTypeSubsetError::InvalidGlyph:
            return "InvalidGlyph";
        case PDFTrueTypeSubsetError::CompositeCycle:
            return "CompositeCycle";
        case PDFTrueTypeSubsetError::CompositeTooDeep:
            return "CompositeTooDeep";
        case PDFTrueTypeSubsetError::SubsetTooLarge:
            return "SubsetTooLarge";
    }
    return "";
}

}   // namespace pdf
