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

// Edit Content, stage E2, fix package FX5: the self-contained fragment of the clipboard.
//
// The copy (create) does not write any rule of its own: it runs the copy command of the core
// (PDFContentCommandFactory::createCopy) in a session of a scratch document - the source
// document with one blank page more -, into which the current version of the source container
// is installed, and takes the content the stream writer writes for that page. So the fragment
// has exactly what a copy onto a page with the default state has (R-2, R-4, the tags, the
// layers). The paste (place) builds a document of the fragment alone, whose object numbers are
// the references the objects will have in the target session, and the copy command copies its
// objects from that container (PDFContentPasteCommand of pdfcontentcommands.cpp).

#include "pdfcontentfragment.h"

#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfcontentbinary.h"
#include "pdfcontentcommandengine.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfragmenttranslator.h"
#include "pdfcontentresources.h"
#include "pdfcontentstreamtext.h"
#include "pdfcontentstreamwriter.h"
#include "pdfcontenttreebuilder.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfparser.h"
#include "pdfresourcewalk.h"
#include "pdfsecurityhandler.h"
#include "pdfutils.h"

#include <QCryptographicHash>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <utility>

namespace pdf
{

// ---------------------------------------------------------------- the bytes

/// The layout of the bytes of a fragment (big-endian):
///  - the magic "PDF4QTFR", the version (quint32, PDFContentFragment::FORMAT_VERSION), the number
///    of the records (quint32, at most MAXIMUM_RECORDS), then each record as its tag (quint32),
///    its length (quint64) and its bytes. Each record of the version 1 is required once; a record
///    of an unknown tag is skipped (a later version may add one):
///  - 'INFO' the identifier of the document (quint32 length and the bytes), the page (qint64),
///    the box (four doubles: left, top, width, height);
///  - 'OBJS' the number of the objects (quint32), then each object: its source reference (qint64
///    number, qint64 generation; 0 0 = none) and its value;
///  - 'RSRC' the number of the resources (quint32), then each: the category (quint8, the order of
///    PDFContentResourceCategory), the name (quint32 length and the bytes), the value;
///  - 'CONT' the content stream (the whole record);
///  - 'WRAP' the number of the objects of the content (quint32), then one byte (0 or 1) each.
/// A value is its type (quint8) and: 0 null; 1 a boolean (quint8 0 or 1); 2 an integer (qint64);
/// 3 a real number (a finite double); 4 a string and 5 a name (quint32 length and the bytes); 6 an
/// array (quint32 count and the values); 7 a dictionary (quint32 count, then each key as quint32
/// length and bytes, each key once, and its value); 8 a stream (a dictionary as 7 without its type
/// byte, then the data as quint32 length and the bytes; only as the value of an object); 9 a
/// reference (quint32, the local number of an object).
class PDFContentFragmentFormat
{
public:
    PDFContentFragmentFormat() = delete;

    static constexpr const char MAGIC[] = "PDF4QTFR";
    static constexpr qsizetype MAGIC_SIZE = 8;
    static constexpr quint32 MAXIMUM_RECORDS = 16;

    static constexpr quint32 TAG_INFO = 0x494E464F;         ///< 'INFO'
    static constexpr quint32 TAG_OBJECTS = 0x4F424A53;      ///< 'OBJS'
    static constexpr quint32 TAG_RESOURCES = 0x52535243;    ///< 'RSRC'
    static constexpr quint32 TAG_CONTENT = 0x434F4E54;      ///< 'CONT'
    static constexpr quint32 TAG_WRAPS = 0x57524150;        ///< 'WRAP'

    static constexpr quint8 TYPE_NULL = 0;
    static constexpr quint8 TYPE_BOOL = 1;
    static constexpr quint8 TYPE_INTEGER = 2;
    static constexpr quint8 TYPE_REAL = 3;
    static constexpr quint8 TYPE_STRING = 4;
    static constexpr quint8 TYPE_NAME = 5;
    static constexpr quint8 TYPE_ARRAY = 6;
    static constexpr quint8 TYPE_DICTIONARY = 7;
    static constexpr quint8 TYPE_STREAM = 8;
    static constexpr quint8 TYPE_REFERENCE = 9;

    /// The fewest bytes of an object of OBJS (the reference and a null), of a resource of RSRC (the
    /// category, an empty name and a null), of an entry of a dictionary (an empty key and a null)
    static constexpr qsizetype MINIMUM_OBJECT_SIZE = 17;
    static constexpr qsizetype MINIMUM_RESOURCE_SIZE = 6;
    static constexpr qsizetype MINIMUM_ENTRY_SIZE = 5;

    /// The generation of the objects of the document of a fragment, which are not objects of the
    /// fragment (its page, its page tree, its catalog, its content stream): no reference of the
    /// session has it (the document objects of a session do not reach it in practice, and the key of
    /// the page is checked against the session)
    static constexpr PDFInteger STRUCTURE_GENERATION = 65534;
};

/// The writer of the bytes (big-endian): the values of the format on the core writer
class PDFContentFragmentWriter : public PDFContentBinaryWriter
{
public:
    /// A value; the recursion follows the nesting of the value, which validate bounds by
    /// PDFContentFragment::MAXIMUM_DEPTH (create makes no deeper value)
    void appendValue(const PDFObject& value)
    {
        using F = PDFContentFragmentFormat;

        switch (value.getType())
        {
            case PDFObject::Type::Null:
                appendU8(F::TYPE_NULL);
                break;

            case PDFObject::Type::Bool:
                appendU8(F::TYPE_BOOL);
                appendU8(value.getBool() ? 1 : 0);
                break;

            case PDFObject::Type::Int:
                appendU8(F::TYPE_INTEGER);
                appendI64(value.getInteger());
                break;

            case PDFObject::Type::Real:
                appendU8(F::TYPE_REAL);
                appendDouble(value.getReal());
                break;

            case PDFObject::Type::String:
                appendU8(F::TYPE_STRING);
                appendBytes(value.getString());
                break;

            case PDFObject::Type::Name:
                appendU8(F::TYPE_NAME);
                appendBytes(value.getString());
                break;

            case PDFObject::Type::Array:
            {
                const PDFArray* array = value.getArray();
                appendU8(F::TYPE_ARRAY);
                appendU32(quint32(array->getCount()));
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    appendValue(array->getItem(i));
                }
                break;
            }

            case PDFObject::Type::Dictionary:
                appendU8(F::TYPE_DICTIONARY);
                appendDictionary(value.getDictionary());
                break;

            case PDFObject::Type::Stream:
            {
                const PDFStream* stream = value.getStream();
                appendU8(F::TYPE_STREAM);
                appendDictionary(stream->getDictionary());
                appendBytes(*stream->getContent());
                break;
            }

            case PDFObject::Type::Reference:
                appendU8(F::TYPE_REFERENCE);
                appendU32(quint32(value.getReference().objectNumber));
                break;

            default:
                appendU8(F::TYPE_NULL);
                break;
        }
    }

    void appendDictionary(const PDFDictionary* dictionary)
    {
        appendU32(quint32(dictionary->getCount()));
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            appendBytes(dictionary->getKey(i).getString());
            appendValue(dictionary->getValue(i));
        }
    }
};

/// The reader of the bytes: the values of the format on the core reader, which checks the bytes
/// left first in every read (hostile input)
class PDFContentFragmentReader : public PDFContentBinaryReader
{
public:
    using PDFContentBinaryReader::PDFContentBinaryReader;

    /// A value (see PDFContentFragmentFormat). Before the vector of an array or of a dictionary is
    /// reserved, its count is checked against the bytes left (each item takes a byte at least) and
    /// against the values left of \p valueCount (PDFContentFragment::MAXIMUM_VALUES); the recursion
    /// ends at PDFContentFragment::MAXIMUM_DEPTH.
    /// \param isObjectValue The value of an object: a stream is allowed only there
    /// \param valueCount The values read so far, of the whole fragment
    bool readValue(int depth, bool isObjectValue, size_t* valueCount, PDFObject* value)
    {
        using F = PDFContentFragmentFormat;

        if (depth > PDFContentFragment::MAXIMUM_DEPTH || *valueCount >= PDFContentFragment::MAXIMUM_VALUES)
        {
            return false;
        }
        ++*valueCount;

        quint8 type = 0;
        if (!readU8(&type))
        {
            return false;
        }

        switch (type)
        {
            case F::TYPE_NULL:
                *value = PDFObject();
                return true;

            case F::TYPE_BOOL:
            {
                quint8 boolean = 0;
                if (!readU8(&boolean) || boolean > 1)
                {
                    return false;
                }
                *value = PDFObject::createBool(boolean == 1);
                return true;
            }

            case F::TYPE_INTEGER:
            {
                qint64 integer = 0;
                if (!readI64(&integer))
                {
                    return false;
                }
                *value = PDFObject::createInteger(integer);
                return true;
            }

            case F::TYPE_REAL:
            {
                double real = 0.0;
                if (!readDouble(&real) || !std::isfinite(real))
                {
                    return false;
                }
                *value = PDFObject::createReal(real);
                return true;
            }

            case F::TYPE_STRING:
            case F::TYPE_NAME:
            {
                QByteArray bytes;
                if (!readBytes(&bytes, getRemaining()))
                {
                    return false;
                }
                *value = type == F::TYPE_STRING ? PDFObject::createString(std::move(bytes)) : PDFObject::createName(std::move(bytes));
                return true;
            }

            case F::TYPE_ARRAY:
            {
                quint32 count = 0;
                if (!readU32(&count) || qsizetype(count) > getRemaining() || size_t(count) > PDFContentFragment::MAXIMUM_VALUES - *valueCount)
                {
                    return false;
                }

                PDFArrayBuilder array;
                array.reserve(count);
                for (quint32 i = 0; i < count; ++i)
                {
                    PDFObject item;
                    if (!readValue(depth + 1, false, valueCount, &item))
                    {
                        return false;
                    }
                    array.appendItem(std::move(item));
                }
                *value = PDFObject::createArray(std::move(array));
                return true;
            }

            case F::TYPE_DICTIONARY:
            {
                PDFDictionaryBuilder dictionary;
                if (!readDictionary(depth, valueCount, &dictionary))
                {
                    return false;
                }
                *value = PDFObject::createDictionary(std::move(dictionary));
                return true;
            }

            case F::TYPE_STREAM:
            {
                PDFDictionaryBuilder dictionary;
                QByteArray data;
                if (!isObjectValue || !readDictionary(depth, valueCount, &dictionary) || !readBytes(&data, getRemaining()))
                {
                    return false;
                }
                *value = PDFObject::createStream(PDFStream(std::move(dictionary), std::move(data)));
                return true;
            }

            case F::TYPE_REFERENCE:
            {
                quint32 number = 0;
                if (!readU32(&number) || number == 0)
                {
                    return false;
                }
                *value = PDFObject::createReference(PDFObjectReference(PDFInteger(number), 0));
                return true;
            }

            default:
                return false;
        }
    }

    /// The entries of a dictionary: the count is checked as the count of an array (an entry takes
    /// five bytes at least); a key given twice refuses the value
    bool readDictionary(int depth, size_t* valueCount, PDFDictionaryBuilder* dictionary)
    {
        using F = PDFContentFragmentFormat;

        quint32 count = 0;
        if (!readU32(&count) || qsizetype(count) > getRemaining() / F::MINIMUM_ENTRY_SIZE || size_t(count) > PDFContentFragment::MAXIMUM_VALUES - *valueCount)
        {
            return false;
        }

        dictionary->reserve(count);
        std::set<QByteArray> keys;
        for (quint32 i = 0; i < count; ++i)
        {
            QByteArray key;
            PDFObject item;
            if (!readBytes(&key, getRemaining()) || !keys.insert(key).second || !readValue(depth + 1, false, valueCount, &item))
            {
                return false;
            }
            dictionary->addEntry(PDFInplaceOrMemoryString(std::move(key)), std::move(item));
        }
        return true;
    }
};

// ---------------------------------------------------------------- the copy (create)

/// The names a content stream names (FX9, R11-8): the scan of the tree builder for the reserved names (every name token,
/// the data of an inline image skipped behind white space, EI and white space or the end, as the processor reads it)
class PDFContentFragmentNames
{
public:
    PDFContentFragmentNames() = delete;

    /// The most names of one copied object
    static constexpr size_t MAXIMUM_NAMES = 100000;

    /// Adds the names of a content to \p names; false, when they are more than MAXIMUM_NAMES. The work is one pass over
    /// the bytes (the search of EI goes forward only).
    static bool scan(const QByteArray& content, std::set<QByteArray>* names)
    {
        return PDFContentStreamText::scanNames(content, [names](const QByteArray& name)
        {
            names->insert(name);
            return names->size() <= MAXIMUM_NAMES;
        });
    }
};

/// The command, which installs a version of a container into the scratch session of create: the
/// copy command reads its source from the session. Executed once on a session, which ends with
/// create; its revert is never called (nothing undoes in that session).
class PDFContentFragmentInstallCommand : public PDFContentCommand
{
public:
    explicit PDFContentFragmentInstallCommand(PDFContentContainerPointer container) : m_container(std::move(container)) { }

    virtual bool apply(PDFContentEditSession* session, QString* errorText) override
    {
        Q_UNUSED(errorText);
        session->setContainer(m_container);

        PDFContentChange change;
        change.containers.push_back(m_container->getKey());
        setChange(std::move(change));
        return true;
    }

    virtual void revert(PDFContentEditSession* session) override { Q_UNUSED(session); }
    virtual QString getText() const override { return QString(); }
    virtual PDFInteger getPageIndex() const override { return -1; }
    virtual QByteArray getType() const override { return QByteArrayLiteral("fragment_install"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

private:
    PDFContentContainerPointer m_container;
};

/// The deep copy of the resource objects of create: one map source reference -> local number for
/// the whole copy (a cycle and an object shared by two paths are copied once), the references to
/// copy in a list, not by recursion (a chain of references costs no stack); the recursion follows
/// only the nesting of a value, up to PDFContentFragment::MAXIMUM_DEPTH. Bounded by
/// MAXIMUM_OBJECTS objects, MAXIMUM_VALUES values and MAXIMUM_DATA_SIZE bytes (each value counts
/// 16 bytes, a string and the data of a stream their length).
class PDFContentFragmentCopier
{
public:
    explicit PDFContentFragmentCopier(const PDFDocument* document, const PDFContentEditSession* session) :
        m_document(document),
        m_session(session)
    {

    }

    /// The copy of the value of a resource entry
    bool copyResource(const PDFObject& value, PDFObject* result) { return copyValue(value, 0, false, result); }

    /// FX12 B.20: the forms and the cells of tiling patterns, which the session has changed, by the references of
    /// their streams: such a stream is copied with the content the stream writer writes from the container (the
    /// writer of the document writer) and its resources, not as the document has it
    void setChangedContainers(std::map<PDFObjectReference, PDFContentContainerPointer> containers) { m_changedContainers = std::move(containers); }

    /// Copies the objects the copied values name, until no one is left
    bool finish()
    {
        while (!m_pending.empty())
        {
            const PDFObjectReference reference = m_pending.back();
            m_pending.pop_back();

            const size_t index = m_locals.at(reference) - 1;
            PDFObject source = dereference(reference);
            auto itChanged = m_changedContainers.find(reference);
            if (itChanged != m_changedContainers.end() && !createChangedStream(*itChanged->second, source, &source))
            {
                return false;
            }

            PDFObject value;
            if (!copyValue(source, 0, true, &value))
            {
                return false;
            }
            m_objects[index].value = std::move(value);
        }
        return true;
    }

    std::vector<PDFContentFragment::Object> takeObjects() { return std::move(m_objects); }
    const QString& getErrorText() const { return m_errorText; }

private:
    PDFObject dereference(PDFObjectReference reference) const
    {
        // FX12 A.1: through the session - its replaced objects (the font with a changed Unicode value of a glyph for
        // all pages), its new objects (the reserved generation), else the document. The scratch session of create
        // has the replaced objects of the source session in its document (create sets them), so a copy carries the
        // objects as the source session has them. A value (shared data): valid after the session changes.
        return m_session->getObjectByReference(reference);
    }

    bool fail(const QString& text)
    {
        m_errorText = text;
        return false;
    }

    /// The stream of a changed form or pattern cell: its dictionary without the entries of the stored data (the
    /// written content is not encoded), the content of the stream writer, the resources of the written container
    /// (with the names the writer added) - when the stream had its own /Resources or a name was added; a stream
    /// without resources of its own keeps taking them from the place drawing it
    bool createChangedStream(const PDFContentContainer& container, const PDFObject& original, PDFObject* result)
    {
        if (!original.isStream())
        {
            return fail(PDFContentFragment::tr("A resource of the objects cannot be read, so they cannot be copied."));
        }

        const PDFContentStreamWriteResult written = PDFContentStreamWriter::write(container);
        if (!written.isSuccess())
        {
            return fail(written.errors.front().text);
        }

        const PDFDictionary* dictionary = original.getStream()->getDictionary();
        const bool hasResources = !dictionary->get("Resources").isNull() || written.resources.isChanged();
        PDFDictionaryBuilder builder;
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const QByteArray key = dictionary->getKey(i).getString();
            const bool isDataKey = key == "Length" || key == "Filter" || key == "DecodeParms" || key == "F" || key == "FFilter" || key == "FDecodeParms" || key == "DL";
            if (isDataKey || (key == "Resources" && hasResources))
            {
                continue;
            }
            builder.addEntry(dictionary->getKey(i), dictionary->getValue(i));
        }

        if (hasResources)
        {
            PDFDictionaryBuilder resources;
            for (const PDFContentResourceCategory category : PDFContentResources::getCategories())
            {
                const std::vector<PDFContentResources::Entry>& entries = written.resources.getEntries(category);
                if (entries.empty())
                {
                    continue;
                }

                PDFDictionaryBuilder entriesBuilder;
                for (const PDFContentResources::Entry& entry : entries)
                {
                    entriesBuilder.addEntry(PDFInplaceOrMemoryString(entry.name), entry.object);
                }
                resources.addEntry(PDFInplaceOrMemoryString(PDFContentResources::getCategoryKey(category)), PDFObject::createDictionary(std::move(entriesBuilder)));
            }
            builder.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
        }

        builder.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(PDFInteger(written.content.size())));
        *result = PDFObject::createStream(PDFStream(std::move(builder), QByteArray(written.content)));
        return true;
    }

    bool copyValue(const PDFObject& value, int depth, bool isObjectValue, PDFObject* result)
    {
        if (depth > PDFContentFragment::MAXIMUM_DEPTH)
        {
            return fail(PDFContentFragment::tr("The objects use resources, which are nested too deep to copy them."));
        }

        m_size += 16;
        if (++m_valueCount > PDFContentFragment::MAXIMUM_VALUES || m_size > PDFContentFragment::MAXIMUM_DATA_SIZE)
        {
            return fail(PDFContentFragment::tr("The objects are too large to copy them at once."));
        }

        switch (value.getType())
        {
            case PDFObject::Type::Null:
            case PDFObject::Type::Bool:
            case PDFObject::Type::Int:
                *result = value;
                return true;

            case PDFObject::Type::Real:
                if (!std::isfinite(value.getReal()))
                {
                    return fail(PDFContentFragment::tr("A resource of the objects has a number, which is not finite, so they cannot be copied."));
                }
                *result = value;
                return true;

            case PDFObject::Type::String:
            case PDFObject::Type::Name:
                m_size += value.getString().size();
                *result = value;
                return true;

            case PDFObject::Type::Array:
            {
                const PDFArray* array = value.getArray();
                PDFArrayBuilder builder;
                builder.reserve(array->getCount());
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    PDFObject item;
                    if (!copyValue(array->getItem(i), depth + 1, false, &item))
                    {
                        return false;
                    }
                    builder.appendItem(std::move(item));
                }
                *result = PDFObject::createArray(std::move(builder));
                return true;
            }

            case PDFObject::Type::Dictionary:
            {
                // R11-8: a Type 3 font carries the resources its glyph procedures name
                PDFDictionaryBuilder builder;
                const std::optional<std::set<QByteArray>> names = getType3Names(value.getDictionary());
                if (!copyDictionary(value.getDictionary(), depth, false, names ? &*names : nullptr, &builder))
                {
                    return false;
                }
                *result = PDFObject::createDictionary(std::move(builder));
                return true;
            }

            case PDFObject::Type::Stream:
            {
                // A stream is an indirect object (ISO 32000-2, 7.3.8)
                if (!isObjectValue)
                {
                    return fail(PDFContentFragment::tr("A resource of the objects cannot be read, so they cannot be copied."));
                }

                // R11-8: a form XObject and a tiling pattern carry the resources their content names
                const PDFStream* stream = value.getStream();
                PDFDictionaryBuilder builder;
                const std::optional<std::set<QByteArray>> names = isContentStream(stream->getDictionary()) ? getContentNames({ stream }) : std::nullopt;
                if (!copyDictionary(stream->getDictionary(), depth, true, names ? &*names : nullptr, &builder))
                {
                    return false;
                }

                m_size += stream->getContent()->size();
                if (m_size > PDFContentFragment::MAXIMUM_DATA_SIZE)
                {
                    return fail(PDFContentFragment::tr("The objects are too large to copy them at once."));
                }
                *result = PDFObject::createStream(PDFStream(std::move(builder), QByteArray(*stream->getContent())));
                return true;
            }

            case PDFObject::Type::Reference:
            {
                PDFInteger local = 0;
                if (!getLocal(value.getReference(), &local))
                {
                    return false;
                }
                *result = PDFObject::createReference(PDFObjectReference(local, 0));
                return true;
            }

            default:
                return fail(PDFContentFragment::tr("A resource of the objects cannot be read, so they cannot be copied."));
        }
    }

    /// The entries of a dictionary. A copied object loses its place in the structure tree (the copy
    /// has no tag: zadani_gui.md 4.22; ISO 32000-2, 14.7.5.4) and its metadata and private data of
    /// applications (R11-8: /Metadata, /PieceInfo, /LastModified - optional everywhere, 14.3.2,
    /// 14.5). \p names: the names the content of the object names (a form, a tiling pattern, the
    /// glyph procedures of a Type 3 font) - its /Resources is copied with those entries only
    /// (R11-8); nullptr: as it is.
    bool copyDictionary(const PDFDictionary* dictionary, int depth, bool isStream, const std::set<QByteArray>* names, PDFDictionaryBuilder* builder)
    {
        Q_UNUSED(isStream);
        builder->reserve(dictionary->getCount());
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const QByteArray key = dictionary->getKey(i).getString();
            if (key == "StructParent" || key == "StructParents" || key == "Metadata" || key == "PieceInfo" || key == "LastModified")
            {
                continue;
            }

            m_size += key.size();
            PDFObject item;
            const PDFObject value = names && key == "Resources" ? getUsedResources(dictionary->getValue(i), *names) : dictionary->getValue(i);
            if (!copyValue(value, depth + 1, false, &item))
            {
                return false;
            }
            builder->addEntry(PDFInplaceOrMemoryString(key), std::move(item));
        }
        return true;
    }

    /// A value through its reference (one level: the dictionaries of the resources)
    PDFObject getDirect(const PDFObject& value) const
    {
        return value.isReference() ? dereference(value.getReference()) : value;
    }

    /// The object draws by a content stream of its own: a form XObject or a tiling pattern (ISO 32000-2, 8.10.1, 8.7.3.1)
    static bool isContentStream(const PDFDictionary* dictionary)
    {
        const PDFObject& subtype = dictionary->get("Subtype");
        const PDFObject& patternType = dictionary->get("PatternType");
        return (subtype.isName() && subtype.getString() == "Form") || (patternType.isInt() && patternType.getInteger() == 1);
    }

    /// The names of a Type 3 font (the names of its glyph procedures, 9.6.4); no value for another dictionary or when
    /// they cannot be read
    std::optional<std::set<QByteArray>> getType3Names(const PDFDictionary* dictionary) const
    {
        const PDFObject& subtype = dictionary->get("Subtype");
        if (!subtype.isName() || subtype.getString() != "Type3" || !dictionary->hasKey("Resources"))
        {
            return std::nullopt;
        }

        const PDFObject charProcs = getDirect(dictionary->get("CharProcs"));
        if (!charProcs.isDictionary())
        {
            return std::nullopt;
        }
        std::vector<PDFObject> procedures;
        const PDFDictionary* procedureDictionary = charProcs.getDictionary();
        for (size_t i = 0; i < procedureDictionary->getCount() && i < PDFContentFragment::MAXIMUM_OBJECTS; ++i)
        {
            procedures.push_back(getDirect(procedureDictionary->getValue(i)));
        }

        std::vector<const PDFStream*> streams;
        for (const PDFObject& procedure : procedures)
        {
            if (procedure.isStream())
            {
                streams.push_back(procedure.getStream());
            }
        }
        if (procedureDictionary->getCount() > PDFContentFragment::MAXIMUM_OBJECTS)
        {
            return std::nullopt;
        }
        return getContentNames(streams);
    }

    /// Every name of the content streams (a name token anywhere - a superset of the resource names the content uses;
    /// the data of an inline image skipped as the processor skips it). No value, when there are more than
    /// MAXIMUM_NAMES names or more than MAXIMUM_CONTENT_SIZE decoded bytes: the resources are copied as they are then.
    std::optional<std::set<QByteArray>> getContentNames(const std::vector<const PDFStream*>& streams) const
    {
        std::set<QByteArray> names;
        qsizetype size = 0;
        for (const PDFStream* stream : streams)
        {
            const QByteArray content = m_document->getDecodedStream(stream);
            size += content.size();
            if (size > PDFContentFragment::MAXIMUM_DATA_SIZE || !PDFContentFragmentNames::scan(content, &names))
            {
                return std::nullopt;
            }
        }
        return names;
    }

    /// The resources of an object with the entries of the names only (a direct dictionary; the category dictionaries
    /// direct too); a value, which is no dictionary, as it is
    PDFObject getUsedResources(const PDFObject& resources, const std::set<QByteArray>& names) const
    {
        const PDFObject resourcesObject = getDirect(resources);
        if (!resourcesObject.isDictionary())
        {
            return resources;
        }

        static constexpr const char* CATEGORIES[] = { "ExtGState", "ColorSpace", "Pattern", "Shading", "XObject", "Font", "Properties" };
        const PDFDictionary* dictionary = resourcesObject.getDictionary();
        PDFDictionaryBuilder result;
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const QByteArray key = dictionary->getKey(i).getString();
            const bool isCategory = std::find_if(std::cbegin(CATEGORIES), std::cend(CATEGORIES), [&key](const char* category) { return key == category; }) != std::cend(CATEGORIES);
            const PDFObject category = isCategory ? getDirect(dictionary->getValue(i)) : PDFObject();
            if (!category.isDictionary())
            {
                // /ProcSet and the keys of other versions stay as they are
                result.addEntry(PDFInplaceOrMemoryString(key), dictionary->getValue(i));
                continue;
            }

            // R12-7: DefaultGray, DefaultRGB and DefaultCMYK of /ColorSpace are used without being named: a color of a
            // device space selected by the content is painted in them (ISO 32000-2, 8.6.5.6), so they always stay (their
            // values, with what they reach, are copied as every other entry)
            const bool isColorSpace = key == "ColorSpace";
            PDFDictionaryBuilder used;
            const PDFDictionary* categoryDictionary = category.getDictionary();
            for (size_t j = 0; j < categoryDictionary->getCount(); ++j)
            {
                const QByteArray name = categoryDictionary->getKey(j).getString();
                const bool isDefaultColorSpace = isColorSpace && (name == "DefaultGray" || name == "DefaultRGB" || name == "DefaultCMYK");
                if (names.count(name) || isDefaultColorSpace)
                {
                    used.addEntry(categoryDictionary->getKey(j), categoryDictionary->getValue(j));
                }
            }
            result.addEntry(PDFInplaceOrMemoryString(key), PDFObject::createDictionary(std::move(used)));
        }
        return PDFObject::createDictionary(std::move(result));
    }

    /// The local number of a source reference: the one it has, else a new one (at most
    /// MAXIMUM_OBJECTS), whose object is copied by finish
    bool getLocal(PDFObjectReference reference, PDFInteger* local)
    {
        auto it = m_locals.find(reference);
        if (it != m_locals.end())
        {
            *local = PDFInteger(it->second);
            return true;
        }

        if (m_objects.size() >= PDFContentFragment::MAXIMUM_OBJECTS)
        {
            return fail(PDFContentFragment::tr("The objects use more than %Ln resource object(s), so they cannot be copied at once.", nullptr, int(PDFContentFragment::MAXIMUM_OBJECTS)));
        }

        m_objects.push_back(PDFContentFragment::Object{ PDFObject(), reference });
        m_locals[reference] = m_objects.size();
        m_pending.push_back(reference);
        *local = PDFInteger(m_objects.size());
        return true;
    }

    const PDFDocument* m_document = nullptr;
    const PDFContentEditSession* m_session = nullptr;
    std::map<PDFObjectReference, size_t> m_locals;              ///< Source reference -> local number (the visited set)
    std::vector<PDFObjectReference> m_pending;                  ///< Copied references, whose objects are not copied yet
    std::vector<PDFContentFragment::Object> m_objects;
    size_t m_valueCount = 0;
    qsizetype m_size = 0;
    QString m_errorText;
    std::map<PDFObjectReference, PDFContentContainerPointer> m_changedContainers;   ///< setChangedContainers
};

// ---------------------------------------------------------------- helpers

/// The parts of create, read, validate and place
class PDFContentFragmentHelper
{
public:
    PDFContentFragmentHelper() = delete;

    static QString getDamagedText()
    {
        return PDFContentFragment::tr("The copied content is damaged or was written by a newer version of PDF4QT.");
    }

    static std::optional<PDFContentFragment> refuse(QString* errorText, const QString& text)
    {
        if (errorText)
        {
            *errorText = text;
        }
        return std::nullopt;
    }

    static bool fail(QString* errorText, const QString& text)
    {
        if (errorText)
        {
            *errorText = text;
        }
        return false;
    }

    /// The resource dictionary a form or a pattern cell without /Resources of its own is read with (fix wave E4,
    /// R23-1; ISO 32000-2, 7.8.3, NOTES.txt 7.8.3): the merged resources of the content drawing it, which the tree
    /// builder kept (PDFContentContainer::getInheritedResources), else the resources of the page it was built for
    /// (getInheritedResourcesPageIndex); a null object for a page and for a container with /Resources of its own
    static PDFObject getInheritedResourceDictionary(const PDFContentEditSession* session, const PDFContentContainer& container)
    {
        if (container.getInheritedResourcesPageIndex() < 0)
        {
            return PDFObject();
        }
        if (container.getInheritedResources().isDictionary())
        {
            return container.getInheritedResources();
        }

        const PDFCatalog* catalog = session->getDocument()->getCatalog();
        const size_t pageIndex = size_t(container.getInheritedResourcesPageIndex());
        const PDFPage* page = (catalog && pageIndex < catalog->getPageCount()) ? catalog->getPage(pageIndex) : nullptr;
        return page ? session->getObject(page->getResources()) : PDFObject();
    }

    /// The value of a name of a category in a resource dictionary (as it stands there: a reference stays one); a null
    /// object, when it is not defined
    static PDFObject getResourceEntry(const PDFContentEditSession* session, const PDFObject& resources, PDFContentResourceCategory category, const QByteArray& name)
    {
        const PDFObject resourceObject = session->getObject(resources);
        const PDFDictionary* resourceDictionary = resourceObject.isDictionary() ? resourceObject.getDictionary() : nullptr;
        const PDFObject categoryObject = resourceDictionary ? session->getObject(resourceDictionary->get(PDFContentResources::getCategoryKey(category))) : PDFObject();
        return categoryObject.isDictionary() ? categoryObject.getDictionary()->get(name) : PDFObject();
    }

    /// The resource is content, which takes its names from the content drawing it: a form XObject, a tiling pattern or
    /// a Type 3 font without /Resources of its own (ISO 32000-2, Table 93, Table 75, Table 110; NOTES.txt 7.8.3)
    static bool isWithoutOwnResources(const PDFContentEditSession* session, PDFContentResourceCategory category, const PDFObject& value)
    {
        const PDFObject object = session->getObject(value);
        const PDFDictionary* dictionary = object.isStream() ? object.getStream()->getDictionary() : (object.isDictionary() ? object.getDictionary() : nullptr);
        if (!dictionary || dictionary->hasKey("Resources"))
        {
            return false;
        }

        const PDFObject subtype = session->getObject(dictionary->get("Subtype"));
        switch (category)
        {
            case PDFContentResourceCategory::XObject:
                return object.isStream() && subtype.isName() && subtype.getString() == "Form";

            case PDFContentResourceCategory::Pattern:
            {
                const PDFObject patternType = session->getObject(dictionary->get("PatternType"));
                return object.isStream() && patternType.isInt() && patternType.getInteger() == 1;
            }

            case PDFContentResourceCategory::Font:
                return subtype.isName() && subtype.getString() == "Type3";

            default:
                return false;
        }
    }

    /// R25-3: the places, which draw a form or a pattern cell without /Resources of its own, give every name of
    /// \p taken the object the new form takes for it (the resources the container was built with; ISO 32000-2,
    /// 7.8.3, NOTES.txt 7.8.3: a name from the content drawing it, a name that content lacks from the page). The
    /// places are found by PDFResourceWalk over every page of the document of the session (one visited set, its depth
    /// limit and budget): the owners with resources of their own, which draw the container - directly or through
    /// content without resources of its own (walked up with one visited set) -, and for a name such an owner does not
    /// define every page, which reaches it (one walk up from all of them together: more pages than needed, never
    /// fewer). An empty text, when every place agrees (also when no page draws the container); else the refusal.
    static QString checkTakenResources(const PDFContentEditSession* session, const PDFContentContainerKey& key, const std::map<PDFContentResourceName, PDFObject>& taken)
    {
        if (taken.empty() || (key.kind != PDFContentContainerKey::Kind::Form && key.kind != PDFContentContainerKey::Kind::PatternCell))
        {
            return QString();
        }

        const PDFDocumentPointer document = session->getDocumentWithReplacedObjects();
        const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
        if (!catalog)
        {
            return QString();
        }

        std::vector<PDFInteger> pageIndices(catalog->getPageCount());
        for (size_t i = 0; i < pageIndices.size(); ++i)
        {
            pageIndices[i] = PDFInteger(i);
        }
        const PDFResourceWalkResult walk = PDFResourceWalk::walk(document.data(), pageIndices, PDFResourceWalk::Options(), nullptr);
        if (walk.isLimitReached || walk.isCanceled)
        {
            return PDFTranslationContext::tr("The form has no resources of its own and the document has too many nested resources to find every place, which draws it: a transparency group of its objects cannot be made.");
        }

        const PDFResourceOwnerKind kind = key.kind == PDFContentContainerKey::Kind::Form ? PDFResourceOwnerKind::Form : PDFResourceOwnerKind::Pattern;
        const size_t nodeCount = walk.nodes.size();
        size_t target = nodeCount;
        std::vector<std::vector<size_t>> parents(nodeCount);
        for (size_t i = 0; i < nodeCount; ++i)
        {
            if (walk.nodes[i].kind == kind && walk.nodes[i].reference == key.reference)
            {
                target = i;
            }
            for (const size_t child : walk.nodes[i].children)
            {
                if (child < nodeCount)
                {
                    parents[child].push_back(i);
                }
            }
        }
        if (target == nodeCount)
        {
            return QString();
        }

        auto getEntry = [&document](const PDFObject& resources, const PDFContentResourceName& name)
        {
            const PDFObject resourceObject = document->getObject(resources);
            const PDFDictionary* resourceDictionary = resourceObject.isDictionary() ? resourceObject.getDictionary() : nullptr;
            const PDFObject categoryObject = resourceDictionary ? document->getObject(resourceDictionary->get(PDFContentResources::getCategoryKey(name.category))) : PDFObject();
            return categoryObject.isDictionary() ? categoryObject.getDictionary()->get(name.name) : PDFObject();
        };
        auto isSame = [&document](const PDFObject& left, const PDFObject& right)
        {
            return left == right || document->getObject(left) == document->getObject(right);
        };
        const QString refusal = PDFTranslationContext::tr("The form has no resources of its own and the places, which draw it, give its objects different resources: a transparency group of them would change the look of another place.");

        // The owners with resources of their own drawing the container (a page is one, also without /Resources)
        std::vector<bool> visited(nodeCount, false);
        std::vector<size_t> queue = { target };
        visited[target] = true;
        std::vector<size_t> lackingPlaces;
        std::set<PDFContentResourceName> lackedNames;
        while (!queue.empty())
        {
            const size_t current = queue.back();
            queue.pop_back();
            for (const size_t parent : parents[current])
            {
                if (visited[parent])
                {
                    continue;
                }
                visited[parent] = true;

                const PDFResourceWalkNode& node = walk.nodes[parent];
                if (node.kind != PDFResourceOwnerKind::Page && node.resources.isNull())
                {
                    queue.push_back(parent);
                    continue;
                }

                bool isLacking = false;
                for (const auto& [name, object] : taken)
                {
                    const PDFObject placeObject = getEntry(node.resources, name);
                    if (placeObject.isNull() && node.kind != PDFResourceOwnerKind::Page)
                    {
                        isLacking = true;
                        lackedNames.insert(name);
                    }
                    else if (!isSame(placeObject, object))
                    {
                        return refusal;
                    }
                }
                if (isLacking)
                {
                    lackingPlaces.push_back(parent);
                }
            }
        }

        // The pages reaching an owner, which lacks a name: one walk up from all of them
        std::vector<bool> reached(nodeCount, false);
        queue = lackingPlaces;
        for (const size_t place : lackingPlaces)
        {
            reached[place] = true;
        }
        while (!queue.empty())
        {
            const size_t current = queue.back();
            queue.pop_back();
            const PDFResourceWalkNode& node = walk.nodes[current];
            if (node.kind == PDFResourceOwnerKind::Page)
            {
                for (const PDFContentResourceName& name : lackedNames)
                {
                    if (!isSame(getEntry(node.resources, name), taken.at(name)))
                    {
                        return refusal;
                    }
                }
                continue;
            }
            for (const size_t parent : parents[current])
            {
                if (!reached[parent])
                {
                    reached[parent] = true;
                    queue.push_back(parent);
                }
            }
        }
        return QString();
    }

    /// R11-12: a box of finite numbers, not negative in size, whose corners are within MAXIMUM_BOX_COORDINATE (the
    /// right and the other vertical edge are checked as the sums of the position and the size)
    static bool isBoxValid(const QRectF& box)
    {
        const PDFReal limit = PDFContentFragment::MAXIMUM_BOX_COORDINATE;
        for (const qreal value : { box.left(), box.top(), box.width(), box.height() })
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }
        return box.width() >= 0.0 && box.height() >= 0.0 && std::abs(box.left()) <= limit && std::abs(box.top()) <= limit &&
               std::abs(box.left() + box.width()) <= limit && std::abs(box.top() + box.height()) <= limit;
    }

    /// A value of the data is valid: nested at most MAXIMUM_DEPTH levels, every reference a local
    /// one of an object (1 ... \p objectCount, the generation 0), real numbers finite, a stream only
    /// as the value of an object; the values of the whole fragment counted in \p valueCount
    static bool checkValue(const PDFObject& value, size_t objectCount, int depth, bool isObjectValue, size_t* valueCount)
    {
        if (depth > PDFContentFragment::MAXIMUM_DEPTH || ++*valueCount > PDFContentFragment::MAXIMUM_VALUES)
        {
            return false;
        }

        switch (value.getType())
        {
            case PDFObject::Type::Null:
            case PDFObject::Type::Bool:
            case PDFObject::Type::Int:
            case PDFObject::Type::String:
            case PDFObject::Type::Name:
                return true;

            case PDFObject::Type::Real:
                return std::isfinite(value.getReal());

            case PDFObject::Type::Array:
            {
                const PDFArray* array = value.getArray();
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    if (!checkValue(array->getItem(i), objectCount, depth + 1, false, valueCount))
                    {
                        return false;
                    }
                }
                return true;
            }

            case PDFObject::Type::Dictionary:
                return checkDictionary(value.getDictionary(), objectCount, depth, valueCount);

            case PDFObject::Type::Stream:
                return isObjectValue && checkDictionary(value.getStream()->getDictionary(), objectCount, depth, valueCount);

            case PDFObject::Type::Reference:
            {
                const PDFObjectReference reference = value.getReference();
                return reference.generation == 0 && reference.objectNumber >= 1 && reference.objectNumber <= PDFInteger(objectCount);
            }

            default:
                return false;
        }
    }

    static bool checkDictionary(const PDFDictionary* dictionary, size_t objectCount, int depth, size_t* valueCount)
    {
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            if (!checkValue(dictionary->getValue(i), objectCount, depth + 1, false, valueCount))
            {
                return false;
            }
        }
        return true;
    }

    /// The local numbers a value names (with repetitions); the recursion follows the nesting of a
    /// valid value (MAXIMUM_DEPTH)
    static void collectReferences(const PDFObject& value, std::vector<PDFInteger>* references)
    {
        switch (value.getType())
        {
            case PDFObject::Type::Array:
            {
                const PDFArray* array = value.getArray();
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    collectReferences(array->getItem(i), references);
                }
                break;
            }

            case PDFObject::Type::Dictionary:
            case PDFObject::Type::Stream:
            {
                const PDFDictionary* dictionary = value.isDictionary() ? value.getDictionary() : value.getStream()->getDictionary();
                for (size_t i = 0; i < dictionary->getCount(); ++i)
                {
                    collectReferences(dictionary->getValue(i), references);
                }
                break;
            }

            case PDFObject::Type::Reference:
                references->push_back(value.getReference().objectNumber);
                break;

            default:
                break;
        }
    }

    /// The value with each local reference i replaced by \p references [i - 1] (a reference, which
    /// is not valid, becomes null); the recursion follows the nesting of a valid value
    static PDFObject translate(const PDFObject& value, const std::vector<PDFObjectReference>& references)
    {
        // CLF: the body moved into PDFContentFragmentTranslator (pdfcontentfragmenttranslator.h), unchanged
        return PDFContentFragmentTranslator(references).translate(value);
    }

    /// An optional content group or membership dictionary (ISO 32000-2, 8.11.2: /Type /OCG, /OCMD)
    static bool isLayerDictionary(const PDFObject& value)
    {
        if (!value.isDictionary())
        {
            return false;
        }
        const PDFObject& type = value.getDictionary()->get("Type");
        return type.isName() && (type.getString() == "OCG" || type.getString() == "OCMD");
    }

    /// A membership dictionary without groups: it has no effect on the visibility of the content
    /// (ISO 32000-2, 8.11.2.2, Table 99, /OCGs: "If this entry is not present ... the membership
    /// dictionary shall have no effect on the visibility of any content")
    static PDFObject createNeutralMembership()
    {
        PDFDictionaryBuilder builder;
        builder.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("OCMD"));
        return PDFObject::createDictionary(std::move(builder));
    }

    /// A new object of a paste: a layer, which is not reused, is neutral; a stream gets /Length of
    /// its data (a length of the source may be an indirect reference or a wrong number)
    static PDFObject prepareNewObject(const PDFObject& value)
    {
        if (isLayerDictionary(value))
        {
            return createNeutralMembership();
        }

        if (value.isStream())
        {
            const PDFStream* stream = value.getStream();
            PDFDictionaryBuilder builder(*stream->getDictionary());
            builder.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(stream->getContent()->size()));
            return PDFObject::createStream(PDFStream(std::move(builder), QByteArray(*stream->getContent())));
        }

        return value;
    }

    /// The objects reachable from the resources: one walk with one visited set over the local
    /// numbers (a cycle and an object reached by two paths are entered once), a list instead of a
    /// recursion over the references; each object is entered once, so the walk costs the values of
    /// the objects. \p edges gets the local numbers each reachable object names.
    static std::vector<bool> getReachable(const PDFContentFragment::Data& data, std::vector<std::vector<PDFInteger>>* edges)
    {
        const size_t count = data.objects.size();
        std::vector<bool> visited(count, false);
        edges->assign(count, std::vector<PDFInteger>());

        std::vector<PDFInteger> pending;
        for (const PDFContentFragment::Resource& resource : data.resources)
        {
            collectReferences(resource.value, &pending);
        }

        while (!pending.empty())
        {
            const PDFInteger number = pending.back();
            pending.pop_back();

            const size_t index = size_t(number - 1);
            if (visited[index])
            {
                continue;
            }
            visited[index] = true;

            collectReferences(data.objects[index].value, &(*edges)[index]);
            pending.insert(pending.end(), (*edges)[index].cbegin(), (*edges)[index].cend());
        }

        return visited;
    }

    /// The object of a source reference in the target: a new object of the session or an object of
    /// its document (null, when there is none)
    static PDFObject getTargetObject(const PDFContentEditSession* session, PDFObjectReference reference)
    {
        // FX12 A.1: an object the session replaces (its table of replaced objects) is compared as the session has it;
        // the session returns a value (shared data), which stays valid when the table changes later
        if (!reference.isValid())
        {
            return PDFObject();
        }
        return session->getObjectByReference(reference);
    }

    /// Takes away the reuse of every object, which names an object, which is not reused (the
    /// reverse edges from a list: each object is taken once, the work is bounded by the edges)
    static void closeReuse(const std::vector<std::vector<PDFInteger>>& edges, const std::vector<bool>& reachable, std::vector<bool>* reused)
    {
        const size_t count = edges.size();
        std::vector<std::vector<size_t>> referencedBy(count);
        for (size_t i = 0; i < count; ++i)
        {
            for (const PDFInteger number : edges[i])
            {
                referencedBy[size_t(number - 1)].push_back(i);
            }
        }

        std::vector<size_t> pending;
        for (size_t i = 0; i < count; ++i)
        {
            if (reachable[i] && !(*reused)[i])
            {
                pending.push_back(i);
            }
        }

        while (!pending.empty())
        {
            const size_t index = pending.back();
            pending.pop_back();
            for (const size_t user : referencedBy[index])
            {
                if ((*reused)[user])
                {
                    (*reused)[user] = false;
                    pending.push_back(user);
                }
            }
        }
    }

    /// The reuse of objects in the same document (see PDFContentFragment): a reachable object with a
    /// source reference, whose object in the target equals the fragment object translated by the
    /// source references; then the closure (closeReuse). FX9 (R11-7): the document of the fragment
    /// numbers its objects by their local numbers, so a reused number never clashes with the
    /// provisional number of a new object (a layer stays a layer).
    static std::vector<bool> getReused(const PDFContentEditSession* session, const PDFContentFragment::Data& data,
                                       const std::vector<std::vector<PDFInteger>>& edges, const std::vector<bool>& reachable)
    {
        const size_t count = data.objects.size();
        std::vector<bool> reused(count, false);

        std::vector<PDFObjectReference> sources(count);
        for (size_t i = 0; i < count; ++i)
        {
            sources[i] = data.objects[i].source;
        }

        for (size_t i = 0; i < count; ++i)
        {
            if (!reachable[i] || !sources[i].isValid())
            {
                continue;
            }

            const PDFObject target = getTargetObject(session, sources[i]);
            reused[i] = !target.isNull() && translate(data.objects[i].value, sources) == target;
        }
        closeReuse(edges, reachable, &reused);
        return reused;
    }
};

// CLF (FX12 A.7 form half): PDFContentFragmentTranslator moved into pdfcontentfragmenttranslator.h (the session gives
// the container of a pasted form its references by it too)

// ---------------------------------------------------------------- PDFContentFragment

std::optional<PDFContentFragment> PDFContentFragment::create(PDFContentEditSession* session, const std::vector<PDFContentNodeReference>& nodes, const QRectF& box, QString* errorText)
{
    return create(session, nodes, box, QTransform(), nullptr, errorText);
}

std::optional<PDFContentFragment> PDFContentFragment::create(PDFContentEditSession* session, const std::vector<PDFContentNodeReference>& nodes, const QRectF& box,
                                                             const QTransform& containerToPage, QByteArray* bytes, QString* errorText)
{
    using H = PDFContentFragmentHelper;

    if (!session || !session->getDocument() || nodes.empty())
    {
        return H::refuse(errorText, tr("There is no object to copy."));
    }
    if (nodes.size() > MAXIMUM_TOP_OBJECTS)
    {
        return H::refuse(errorText, tr("More than %Ln object(s) cannot be copied at once.", nullptr, int(MAXIMUM_TOP_OBJECTS)));
    }

    const PDFContentContainerKey key = nodes.front().container;
    for (const PDFContentNodeReference& node : nodes)
    {
        if (node.container != key)
        {
            return H::refuse(errorText, tr("The objects to copy are not of one content."));
        }
    }

    const PDFContentContainerPointer source = session->getContainer(key);
    if (!source)
    {
        return H::refuse(errorText, tr("The content of the objects is not loaded."));
    }

    if (!PDFGeometryUtils::isRegularMatrix(containerToPage))
    {
        return H::refuse(errorText, tr("The objects cannot be copied: the matrix of their content to the page cannot be inverted."));
    }

    // The scratch document (R11-11): the objects of the source document at their numbers (one copy of the table, so
    // every reference of the container is valid there) with a page tree of its own - two blank pages: the first holds
    // the version of the source container, the second gets the copy. The catalog of the source is not parsed.
    const PDFDocument* document = session->getDocument();
    PDFDocumentPointer scratchDocument;
    try
    {
        PDFObjectStorage storage(document->getStorage());

        // FX12 A.1: the objects of the document the session replaces, as the session has them (the copied content and
        // the copied resources read them so; a replaced new object goes with the new objects below)
        for (const PDFObjectReference& reference : session->getReplacedReferences())
        {
            if (reference.generation != PDFContentEditSession::NEW_OBJECT_GENERATION)
            {
                storage.setObject(reference, session->getReplacedObject(reference));
            }
        }

        const PDFObjectReference pagesReference = storage.addObject(PDFObject());
        std::vector<PDFObjectReference> pageReferences;
        for (int i = 0; i < 2; ++i)
        {
            PDFArrayBuilder mediaBox;
            for (const PDFReal value : { 0.0, 0.0, 612.0, 792.0 })
            {
                mediaBox.appendItem(PDFObject::createReal(value));
            }
            PDFDictionaryBuilder page;
            page.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Page"));
            page.addEntry(PDFInplaceOrMemoryString("Parent"), PDFObject::createReference(pagesReference));
            page.addEntry(PDFInplaceOrMemoryString("MediaBox"), PDFObject::createArray(std::move(mediaBox)));
            page.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(PDFDictionaryBuilder()));
            pageReferences.push_back(storage.addObject(PDFObject::createDictionary(std::move(page))));
        }

        PDFArrayBuilder kids;
        for (const PDFObjectReference& reference : pageReferences)
        {
            kids.appendItem(PDFObject::createReference(reference));
        }
        PDFDictionaryBuilder pages;
        pages.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Pages"));
        pages.addEntry(PDFInplaceOrMemoryString("Kids"), PDFObject::createArray(std::move(kids)));
        pages.addEntry(PDFInplaceOrMemoryString("Count"), PDFObject::createInteger(2));
        storage.setObject(pagesReference, PDFObject::createDictionary(std::move(pages)));

        PDFDictionaryBuilder catalog;
        catalog.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Catalog"));
        catalog.addEntry(PDFInplaceOrMemoryString("Pages"), PDFObject::createReference(pagesReference));
        const PDFObjectReference catalogReference = storage.addObject(PDFObject::createDictionary(std::move(catalog)));

        PDFDictionaryBuilder trailer;
        trailer.addEntry(PDFInplaceOrMemoryString("Root"), PDFObject::createReference(catalogReference));
        trailer.addEntry(PDFInplaceOrMemoryString("Size"), PDFObject::createInteger(PDFInteger(storage.getObjects().size())));
        storage.updateTrailerDictionary(PDFObject::createDictionary(std::move(trailer)));
        scratchDocument = PDFDocumentPointer(new PDFDocument(std::move(storage), document->getInfo()->version, QByteArray()));
    }
    catch (const PDFException&)
    {
        scratchDocument.reset();
    }

    if (!scratchDocument || scratchDocument->getCatalog()->getPageCount() != 2)
    {
        return H::refuse(errorText, tr("The objects cannot be copied: the page tree of the document cannot be read."));
    }
    const PDFInteger pageCount = 2;

    PDFContentEditSession scratch(scratchDocument, PDFCMSPointer(), nullptr);

    // CLF2 (RC3-2): the scratch session writes the copy, it never draws it - no form of a new object (a pasted form of
    // the source session) is built here
    scratch.setNewFormLoadingEnabled(false);

    // The new objects of the session at the same provisional references (a dropped one as null):
    // the container and its overrides name them. The loop runs once per new object of the session.
    for (PDFInteger number = 1; number < session->getNextNewObjectNumber(); ++number)
    {
        const PDFObjectReference reference(number, PDFContentEditSession::NEW_OBJECT_GENERATION);
        if (scratch.addNewObject(session->getObjectByReference(reference)) != reference)
        {
            return H::refuse(errorText, tr("The objects cannot be copied: the page tree of the document cannot be read."));
        }
    }

    // R11-3: the version of the source container is installed as the content of the first page - a form or a pattern
    // cell becomes a page there: its default space is the space of its nodes (the builder gives a form the identity
    // matrix at its beginning), and the values it takes from the place of its use are the values it was built with
    // (known values of a page, not the unknown inherited values of a form, which R-2 refuses to move)
    QString text;
    const PDFContentContainerKey holderKey = scratch.getPageKey(0);
    const PDFContentContainerKey blankKey = scratch.getPageKey(pageCount - 1);
    PDFContentContainer::Data holderData = source->getData();
    holderData.key = holderKey;
    holderData.matrix = QTransform();
    holderData.inheritedResourcesPageIndex = -1;
    holderData.inheritedResources = PDFObject();
    const PDFContentContainerPointer holder = std::make_shared<const PDFContentContainer>(std::move(holderData));
    std::vector<PDFContentNodeReference> holderNodes;
    holderNodes.reserve(nodes.size());
    for (const PDFContentNodeReference& node : nodes)
    {
        holderNodes.push_back(PDFContentNodeReference{ holderKey, node.node });
    }

    if (!scratch.execute(std::make_shared<PDFContentFragmentInstallCommand>(holder), &text) || !scratch.loadContainer(blankKey, nullptr, &text))
    {
        return H::refuse(errorText, text);
    }

    // The copy of the core onto the blank page: its state is the default one; moved into the default space of the page
    const PDFContentContainerPointer blank = scratch.getContainer(blankKey);
    if (!blank || !blank->getRoot() || !scratch.execute(PDFContentCommandFactory::createCopy(holderNodes, PDFContentNodeReference{ blankKey, blank->getRoot()->getId() }, -1, containerToPage), &text))
    {
        return H::refuse(errorText, text.isEmpty() ? tr("The objects cannot be copied.") : text);
    }

    const PDFContentContainerPointer copied = scratch.getContainer(blankKey);
    const PDFContentStreamWriteResult written = PDFContentStreamWriter::write(*copied);
    if (!written.isSuccess())
    {
        return H::refuse(errorText, written.errors.front().text);
    }

    Data data;
    data.documentIdentifier = getDocumentIdentifier(document);
    data.pageIndex = key.kind == PDFContentContainerKey::Kind::Page ? key.pageIndex : -1;
    data.box = box;
    data.content = written.content;

    // The objects of the content: the children of the root, which are no state runs
    for (const PDFContentNodePointer& child : copied->getRoot()->getChildren())
    {
        if (child->getKind() != PDFContentNodeKind::StateRun)
        {
            data.wraps.push_back(child->getOverride() && PDFContentNode::isWrappableKind(child->getKind()) && !child->hasClipEffect());
        }
    }

    // The resources the content names: those the operations of the page name (the copy added
    // them, R-4), and the ones the writer added for the overrides (ExtGState, patterns)
    std::set<PDFContentResourceName> usedNames;
    const PDFContentOperationList& operations = copied->getOperations();
    for (size_t i = 0; i < operations.getCount(); ++i)
    {
        for (const PDFContentResourceName& name : operations.getOperation(i).getResourceNames())
        {
            usedNames.insert(name);
        }
    }

    PDFContentFragmentCopier copier(scratchDocument.data(), &scratch);

    // FX12 B.20: a form or a pattern cell changed in the session is copied as the canvas shows it (one pass over the
    // loaded containers)
    std::map<PDFObjectReference, PDFContentContainerPointer> changedContainers;
    for (const PDFContentContainerKey& containerKey : session->getContainerKeys())
    {
        const PDFContentContainerPointer container = containerKey.kind != PDFContentContainerKey::Kind::Page ? session->getContainer(containerKey) : PDFContentContainerPointer();
        if (container && containerKey.reference.isValid() && !container->isUnchanged())
        {
            changedContainers[containerKey.reference] = container;
        }
    }
    copier.setChangedContainers(std::move(changedContainers));

    for (const PDFContentResourceCategory category : PDFContentResources::getCategories())
    {
        for (const PDFContentResources::Entry& entry : written.resources.getEntries(category))
        {
            if (entry.isOriginal && !usedNames.count(PDFContentResourceName{ category, entry.name }))
            {
                continue;
            }

            Resource resource;
            resource.category = category;
            resource.name = entry.name;
            if (data.resources.size() >= MAXIMUM_RESOURCES || !copier.copyResource(entry.object, &resource.value))
            {
                return H::refuse(errorText, data.resources.size() >= MAXIMUM_RESOURCES ? tr("The objects are too large to copy them at once.") : copier.getErrorText());
            }
            data.resources.push_back(std::move(resource));
        }
    }

    if (!copier.finish())
    {
        return H::refuse(errorText, copier.getErrorText());
    }
    data.objects = copier.takeObjects();

    PDFContentFragment fragment(std::move(data));
    QString validationText;
    if (!fragment.validate(&validationText))
    {
        return H::refuse(errorText, tr("The objects cannot be copied: they are too large or they have no content."));
    }
    QByteArray fragmentBytes = fragment.write();
    if (fragmentBytes.size() > MAXIMUM_DATA_SIZE)
    {
        return H::refuse(errorText, tr("The objects are too large to copy them at once."));
    }
    if (bytes)
    {
        *bytes = std::move(fragmentBytes);
    }

    return fragment;
}

std::optional<PDFContentFragment::FormContent> PDFContentFragment::createFormContent(PDFContentEditSession* session, const std::vector<PDFContentNodeReference>& nodes, QString* errorText)
{
    using Work = PDFContentCommandWork;

    QString text;
    auto refuse = [errorText, &text]() -> std::optional<FormContent>
    {
        if (errorText)
        {
            *errorText = text;
        }
        return std::nullopt;
    };

    if (!session || nodes.empty())
    {
        return refuse();
    }

    // A private editor of the container as the session has it: the nodes get the state of the beginning of the
    // container there (R-2 by the engine), nothing of it reaches the session
    Work work(session);
    Work::Container* container = nullptr;
    std::vector<PDFContentNodeId> topIds;
    topIds.reserve(nodes.size());
    for (const PDFContentNodeReference& reference : nodes)
    {
        if (reference.container != nodes.front().container)
        {
            return refuse();
        }

        const PDFContentNodePointer node = work.getNode(reference, &container, &text);
        if (!node)
        {
            return refuse();
        }

        // The state the content of the new form begins with: the beginning of the container. In a form or a pattern
        // cell every property of it is the unknown one of the use (isSourceForm, isTargetForm), and both states are
        // of the same container: a property the node inherits is "the same unknown value" and stays unset, a
        // property the container has set is baked (PDFContentCommandHelper::getDifference).
        const PDFContentContainer::Data& containerData = container->editor->getContainerData();
        const Work::State target{ containerData.initialState, containerData.initialSymbolicState };
        const Work::State source{ node->getState(), node->getSymbolicState() };
        if (!source.isValid() || !target.isValid())
        {
            text = PDFTranslationContext::tr("The graphics state behind the object is not known.");
            return refuse();
        }

        PDFContentNodeId topId;
        if (!work.placeNode(container, reference.node, source, target, container->isForm, true, container->editor->getOperations(), &topId, &text))
        {
            return refuse();
        }
        topIds.push_back(topId);
    }

    // The nodes as they are now, and the resources their operations name
    const PDFContentOperationList& operations = container->editor->getOperations();
    std::vector<PDFContentNodePointer> children;
    std::set<PDFContentResourceName> usedNames;
    children.reserve(topIds.size());
    for (const PDFContentNodeId topId : topIds)
    {
        const PDFContentNodePointer top = container->editor->getNode(topId);
        if (!top)
        {
            return refuse();
        }

        for (const size_t index : Work::getOperationIndices(top))
        {
            if (index >= operations.getCount())
            {
                continue;
            }
            for (const PDFContentResourceName& name : operations.getOperation(index).getResourceNames())
            {
                usedNames.insert(name);
            }
        }
        children.push_back(top);
    }

    // The resources of the written content: the entries of those names only, each with the value the container
    // has. The stream writer adds what the overrides need to them (and gives an object, which is among them
    // already, its name), so the result holds exactly what the content names.
    //  Fix wave E4, R23-1: the names are looked up where the container really takes them from. A form or a pattern
    // cell without /Resources of its own (ISO 32000-2, Table 93: optional) is read with the resources of the content
    // drawing it, else with those of its page (7.8.3; NOTES.txt 7.8.3) - the editor's resources of such a container
    // hold only the names a command added. The group form has /Resources of its own, which are the only ones its
    // content is read with, so a name not defined by the container's own resources is taken from those. A container
    // with /Resources of its own uses them alone (7.8.3): a name it does not define stays undefined. And when a moved
    // form, tiling pattern or Type 3 font has no /Resources of its own, it took ITS names from the container too
    // (NOTES.txt 7.8.3: the content drawing it first): the group gets every entry the container is read with.
    const PDFContentResources& containerResources = container->editor->getResources();
    const PDFObject inheritedResources = PDFContentFragmentHelper::getInheritedResourceDictionary(session, *container->source);
    std::map<PDFContentResourceCategory, PDFDictionaryBuilder> categories;
    std::set<PDFContentResourceName> addedNames;
    std::map<PDFContentResourceName, PDFObject> takenNames;     // Taken from the inherited resources (R25-3)
    bool isEveryNameNeeded = false;
    for (const PDFContentResourceName& name : usedNames)
    {
        PDFObject object = containerResources.getObject(name.category, name.name);
        if (object.isNull())
        {
            object = PDFContentFragmentHelper::getResourceEntry(session, inheritedResources, name.category, name.name);
            if (!object.isNull())
            {
                takenNames.emplace(name, object);
            }
        }
        if (!object.isNull())
        {
            categories[name.category].addEntry(PDFInplaceOrMemoryString(name.name), object);
            addedNames.insert(name);
            isEveryNameNeeded = isEveryNameNeeded || PDFContentFragmentHelper::isWithoutOwnResources(session, name.category, object);
        }
    }

    if (isEveryNameNeeded)
    {
        for (const PDFContentResourceCategory category : PDFContentResources::getCategories())
        {
            for (const PDFContentResources::Entry& entry : containerResources.getEntries(category))
            {
                if (!entry.object.isNull() && addedNames.insert(PDFContentResourceName{ category, entry.name }).second)
                {
                    categories[category].addEntry(PDFInplaceOrMemoryString(entry.name), entry.object);
                }
            }

            const PDFObject resourceObject = session->getObject(inheritedResources);
            const PDFDictionary* resourceDictionary = resourceObject.isDictionary() ? resourceObject.getDictionary() : nullptr;
            const PDFObject categoryObject = resourceDictionary ? session->getObject(resourceDictionary->get(PDFContentResources::getCategoryKey(category))) : PDFObject();
            const PDFDictionary* categoryDictionary = categoryObject.isDictionary() ? categoryObject.getDictionary() : nullptr;
            for (size_t i = 0; categoryDictionary && i < categoryDictionary->getCount(); ++i)
            {
                const QByteArray key = categoryDictionary->getKey(i).getString();
                if (!categoryDictionary->getValue(i).isNull() && addedNames.insert(PDFContentResourceName{ category, key }).second)
                {
                    categories[category].addEntry(PDFInplaceOrMemoryString(key), categoryDictionary->getValue(i));
                    takenNames.emplace(PDFContentResourceName{ category, key }, categoryDictionary->getValue(i));
                }
            }
        }
    }

    // R25-3: the new form keeps the taken names by value - every place drawing the container must give them the same
    // objects, else another page would change its look silently (contract 9 of pdfcontentgroups.h, /Resources)
    text = PDFContentFragmentHelper::checkTakenResources(session, container->source->getKey(), takenNames);
    if (!text.isEmpty())
    {
        return refuse();
    }

    PDFDictionaryBuilder resourcesBuilder;
    for (auto& item : categories)
    {
        resourcesBuilder.addEntry(PDFInplaceOrMemoryString(PDFContentResources::getCategoryKey(item.first)), PDFObject::createDictionary(std::move(item.second)));
    }

    // A container of the nodes alone (the root, the states and the operations of the source; an immutable value,
    // which nobody else sees) for the stream writer
    PDFContentContainer::Data data = container->editor->getContainerData();
    data.operations = operations;
    data.resources = PDFContentResources::read(session->getDocument(), PDFObject::createDictionary(std::move(resourcesBuilder)), operations);
    PDFContentNode::Data rootData = container->source->getRoot()->getData();
    data.root = std::make_shared<const PDFContentNode>(std::move(rootData), std::move(children));
    data.isReadOnly = false;

    const PDFContentContainer written(std::move(data));
    PDFContentStreamWriteResult result = PDFContentStreamWriter::write(written);
    if (!result.isSuccess())
    {
        text = result.errors.front().text;
        return refuse();
    }

    // The writer ends every content with the bytes behind the last operation of the source (comments, white
    // space; PDFContentOperationList::getTail - "nothing is written after the tail"): they are no part of the nodes
    FormContent content;
    content.content = std::move(result.content);
    const QByteArray& tail = operations.getTail();
    if (!tail.isEmpty() && content.content.endsWith(tail))
    {
        content.content.chop(tail.size());
    }

    for (const PDFContentResourceCategory category : PDFContentResources::getCategories())
    {
        for (const PDFContentResources::Entry& entry : result.resources.getEntries(category))
        {
            Resource resource;
            resource.category = category;
            resource.name = entry.name;
            resource.value = entry.object;
            content.resources.push_back(std::move(resource));
        }
    }

    return content;
}

QByteArray PDFContentFragment::write() const
{
    using F = PDFContentFragmentFormat;

    PDFContentFragmentWriter info;
    info.appendBytes(m_data.documentIdentifier);
    info.appendI64(m_data.pageIndex);
    info.appendDouble(m_data.box.left());
    info.appendDouble(m_data.box.top());
    info.appendDouble(m_data.box.width());
    info.appendDouble(m_data.box.height());

    PDFContentFragmentWriter objects;
    objects.appendU32(quint32(m_data.objects.size()));
    for (const Object& object : m_data.objects)
    {
        objects.appendI64(object.source.isValid() ? object.source.objectNumber : 0);
        objects.appendI64(object.source.isValid() ? object.source.generation : 0);
        objects.appendValue(object.value);
    }

    PDFContentFragmentWriter resources;
    resources.appendU32(quint32(m_data.resources.size()));
    for (const Resource& resource : m_data.resources)
    {
        resources.appendU8(quint8(resource.category));
        resources.appendBytes(resource.name);
        resources.appendValue(resource.value);
    }

    PDFContentFragmentWriter wraps;
    wraps.appendU32(quint32(m_data.wraps.size()));
    for (const bool isWrap : m_data.wraps)
    {
        wraps.appendU8(isWrap ? 1 : 0);
    }

    PDFContentFragmentWriter body;
    body.appendU32(FORMAT_VERSION);
    body.appendU32(5);
    body.appendRecord(F::TAG_INFO, info.getData());
    body.appendRecord(F::TAG_OBJECTS, objects.getData());
    body.appendRecord(F::TAG_RESOURCES, resources.getData());
    body.appendRecord(F::TAG_CONTENT, m_data.content);
    body.appendRecord(F::TAG_WRAPS, wraps.getData());

    QByteArray result(F::MAGIC, F::MAGIC_SIZE);
    result.append(body.getData());
    return result;
}

std::optional<PDFContentFragment> PDFContentFragment::read(const QByteArray& bytes, QString* errorText)
{
    return read(bytes, errorText, nullptr);
}

std::optional<PDFContentFragment> PDFContentFragment::read(const QByteArray& bytes, QString* errorText, bool* isNewerVersion)
{
    using F = PDFContentFragmentFormat;
    using H = PDFContentFragmentHelper;

    if (isNewerVersion)
    {
        *isNewerVersion = false;
    }
    if (bytes.size() > MAXIMUM_DATA_SIZE)
    {
        return H::refuse(errorText, tr("The copied content is larger than the tool reads."));
    }
    if (bytes.size() < F::MAGIC_SIZE || std::memcmp(bytes.constData(), F::MAGIC, F::MAGIC_SIZE) != 0)
    {
        return H::refuse(errorText, H::getDamagedText());
    }

    PDFContentFragmentReader reader(bytes.constData() + F::MAGIC_SIZE, bytes.size() - F::MAGIC_SIZE);
    quint32 version = 0;
    quint32 recordCount = 0;
    if (reader.readU32(&version) && version > FORMAT_VERSION)
    {
        // R11-17: a later version is no damage - the caller may use what the clipboard has beside it
        if (isNewerVersion)
        {
            *isNewerVersion = true;
        }
        return H::refuse(errorText, tr("The copied content was written by a newer version of PDF4QT."));
    }
    if (version != FORMAT_VERSION || !reader.readU32(&recordCount) || recordCount > F::MAXIMUM_RECORDS)
    {
        return H::refuse(errorText, H::getDamagedText());
    }

    // At most MAXIMUM_RECORDS records, each checked against the bytes left before it is read
    Data data;
    size_t valueCount = 0;
    std::set<quint32> tags;
    for (quint32 record = 0; record < recordCount; ++record)
    {
        quint32 tag = 0;
        quint64 length = 0;
        PDFContentFragmentReader part(nullptr, 0);
        if (!reader.readU32(&tag) || !reader.readU64(&length) || !reader.readPart(length, &part))
        {
            return H::refuse(errorText, H::getDamagedText());
        }

        bool isValid = true;
        switch (tag)
        {
            case F::TAG_INFO:
            {
                qint64 pageIndex = 0;
                double values[4] = { };
                isValid = part.readBytes(&data.documentIdentifier, MAXIMUM_IDENTIFIER_SIZE) && part.readI64(&pageIndex);
                for (double& value : values)
                {
                    isValid = isValid && part.readDouble(&value);
                }
                data.pageIndex = pageIndex;
                data.box = QRectF(values[0], values[1], values[2], values[3]);
                isValid = isValid && part.isAtEnd();
                break;
            }

            case F::TAG_OBJECTS:
            {
                // The count against its limit and against the bytes of the record (an object takes
                // MINIMUM_OBJECT_SIZE bytes at least) before the vector is reserved
                quint32 count = 0;
                isValid = part.readU32(&count) && size_t(count) <= MAXIMUM_OBJECTS && qsizetype(count) <= part.getRemaining() / F::MINIMUM_OBJECT_SIZE;
                if (isValid)
                {
                    data.objects.reserve(count);
                }
                for (quint32 i = 0; i < count && isValid; ++i)
                {
                    qint64 number = 0;
                    qint64 generation = 0;
                    Object object;
                    isValid = part.readI64(&number) && part.readI64(&generation) && number >= 0 && number <= std::numeric_limits<int>::max() &&
                              generation >= 0 && generation <= 65535 && (number > 0 || generation == 0) && part.readValue(0, true, &valueCount, &object.value);
                    object.source = PDFObjectReference(number, generation);
                    data.objects.push_back(std::move(object));
                }
                isValid = isValid && part.isAtEnd();
                break;
            }

            case F::TAG_RESOURCES:
            {
                quint32 count = 0;
                isValid = part.readU32(&count) && size_t(count) <= MAXIMUM_RESOURCES && qsizetype(count) <= part.getRemaining() / F::MINIMUM_RESOURCE_SIZE;
                if (isValid)
                {
                    data.resources.reserve(count);
                }
                for (quint32 i = 0; i < count && isValid; ++i)
                {
                    quint8 category = 0;
                    Resource resource;
                    isValid = part.readU8(&category) && category <= quint8(PDFContentResourceCategory::Properties) &&
                              part.readBytes(&resource.name, part.getRemaining()) && part.readValue(0, false, &valueCount, &resource.value);
                    resource.category = PDFContentResourceCategory(category);
                    data.resources.push_back(std::move(resource));
                }
                isValid = isValid && part.isAtEnd();
                break;
            }

            case F::TAG_CONTENT:
                data.content = part.readRest();
                break;

            case F::TAG_WRAPS:
            {
                quint32 count = 0;
                isValid = part.readU32(&count) && size_t(count) <= MAXIMUM_TOP_OBJECTS && qsizetype(count) == part.getRemaining();
                if (isValid)
                {
                    data.wraps.reserve(count);
                }
                for (quint32 i = 0; i < count && isValid; ++i)
                {
                    quint8 flag = 0;
                    isValid = part.readU8(&flag) && flag <= 1;
                    data.wraps.push_back(flag == 1);
                }
                break;
            }

            default:
                // A record of a later version
                continue;
        }

        if (!isValid || !tags.insert(tag).second)
        {
            return H::refuse(errorText, H::getDamagedText());
        }
    }

    if (!reader.isAtEnd() || tags.size() != 5)
    {
        return H::refuse(errorText, H::getDamagedText());
    }

    PDFContentFragment fragment(std::move(data));
    if (!fragment.validate(errorText))
    {
        return std::nullopt;
    }

    if (errorText)
    {
        errorText->clear();
    }
    return fragment;
}

bool PDFContentFragment::validate(QString* errorText) const
{
    using H = PDFContentFragmentHelper;

    const Data& data = m_data;
    if (data.documentIdentifier.size() > MAXIMUM_IDENTIFIER_SIZE || data.pageIndex < -1 || data.pageIndex > std::numeric_limits<int>::max() ||
        !H::isBoxValid(data.box) || data.content.isEmpty() || data.content.size() > MAXIMUM_DATA_SIZE ||
        data.objects.size() > MAXIMUM_OBJECTS || data.resources.size() > MAXIMUM_RESOURCES || data.wraps.empty() || data.wraps.size() > MAXIMUM_TOP_OBJECTS)
    {
        return H::fail(errorText, H::getDamagedText());
    }

    // Each value once, nested at most MAXIMUM_DEPTH levels, at most MAXIMUM_VALUES together
    size_t valueCount = 0;
    for (const Object& object : data.objects)
    {
        const bool isSourceValid = (object.source.objectNumber == 0 && object.source.generation == 0) ||
                                   (object.source.objectNumber > 0 && object.source.objectNumber <= std::numeric_limits<int>::max() && object.source.generation >= 0 && object.source.generation <= 65535);
        if (!isSourceValid || !H::checkValue(object.value, data.objects.size(), 0, true, &valueCount))
        {
            return H::fail(errorText, H::getDamagedText());
        }
    }

    std::set<PDFContentResourceName> names;
    for (const Resource& resource : data.resources)
    {
        const int category = int(resource.category);
        if (category < 0 || category > int(PDFContentResourceCategory::Properties) || resource.name.isEmpty() ||
            !names.insert(PDFContentResourceName{ resource.category, resource.name }).second ||
            !H::checkValue(resource.value, data.objects.size(), 0, false, &valueCount))
        {
            return H::fail(errorText, H::getDamagedText());
        }
    }

    return true;
}

QByteArray PDFContentFragment::getDocumentIdentifier(const PDFDocument* document)
{
    if (!document)
    {
        return QByteArray();
    }

    PDFContentFragmentWriter input;
    const QByteArray idPart = document->getIdPart(0);
    const QByteArray sourceHash = document->getSourceDataHash();
    if (!idPart.isEmpty() || !sourceHash.isEmpty())
    {
        input.appendBytes(QByteArrayLiteral("document"));
        input.appendBytes(idPart);
        input.appendBytes(sourceHash);
    }
    else
    {
        // A random value of the process (a function-local static: created once, thread-safe), so
        // the address never leaves the process
        static const QByteArray salt = []()
        {
            QByteArray value(16, Qt::Uninitialized);
            QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(value.data()), 4);
            return value;
        }();

        input.appendBytes(QByteArrayLiteral("instance"));
        input.appendBytes(salt);
        input.appendU64(quint64(quintptr(document)));
    }

    return QCryptographicHash::hash(input.getData(), QCryptographicHash::Sha256);
}

bool PDFContentFragment::place(PDFContentEditSession* session, const PDFContentFragment& fragment, PDFContentContainerPointer* container, std::vector<PDFContentNodeId>* nodes, QString* errorText)
{
    using F = PDFContentFragmentFormat;
    using H = PDFContentFragmentHelper;

    *container = nullptr;
    nodes->clear();

    if (!session || !session->getDocument())
    {
        return H::fail(errorText, tr("There is no session to paste into."));
    }

    QString text;
    if (!fragment.validate(&text))
    {
        return H::fail(errorText, text);
    }

    const Data& data = fragment.getData();
    const size_t count = data.objects.size();

    // What the resources reach (garbage of the data is not added), and what is reused
    std::vector<std::vector<PDFInteger>> edges;
    const std::vector<bool> reachable = H::getReachable(data, &edges);
    const bool isSameDocument = !data.documentIdentifier.isEmpty() && data.documentIdentifier == getDocumentIdentifier(session->getDocument());
    const std::vector<bool> reused = isSameDocument ? H::getReused(session, data, edges, reachable) : std::vector<bool>(count, false);

    // The final references: a reused object keeps its source, a new one the next provisional
    // reference of the session (checked by addNewObject below)
    const PDFInteger base = session->getNextNewObjectNumber();
    std::vector<PDFObjectReference> references(count);
    PDFInteger next = base;
    for (size_t i = 0; i < count; ++i)
    {
        if (!reachable[i])
        {
            continue;
        }
        references[i] = reused[i] ? data.objects[i].source : PDFObjectReference(next++, PDFContentEditSession::NEW_OBJECT_GENERATION);
    }

    // R11-7, R11-13: the objects of the document of the fragment by their local numbers (the object i is (i, 0), the
    // values keep their local references): a table of the size of the fragment, and a reused number never clashes with
    // a provisional one. The container built from it gets the final references afterwards (PDFContentFragmentTranslator).
    const PDFInteger contentNumber = PDFInteger(count) + 1;
    const PDFInteger pageNumber = PDFInteger(count) + 2;
    const PDFInteger pagesNumber = PDFInteger(count) + 3;
    const PDFInteger catalogNumber = PDFInteger(count) + 4;
    PDFObjectStorage::PDFObjects objects(size_t(catalogNumber + 1));
    std::vector<PDFObjectReference> localReferences(count);
    for (size_t i = 0; i < count; ++i)
    {
        localReferences[i] = PDFObjectReference(PDFInteger(i) + 1, 0);
    }

    for (size_t i = 0; i < count; ++i)
    {
        if (!reachable[i])
        {
            continue;
        }

        if (reused[i])
        {
            objects[i + 1] = PDFObjectStorage::Entry(0, data.objects[i].value);
            continue;
        }

        const PDFObject newObject = H::prepareNewObject(H::translate(data.objects[i].value, references));
        if (session->addNewObject(newObject) != references[i])
        {
            return H::fail(errorText, H::getDamagedText());
        }
        objects[i + 1] = PDFObjectStorage::Entry(0, H::prepareNewObject(data.objects[i].value));
    }

    // The resources of the page: a layer, which is a direct value, and is not of this document, is
    // neutral as an object is
    std::map<PDFContentResourceCategory, PDFDictionaryBuilder> categories;
    for (const Resource& resource : data.resources)
    {
        PDFObject value = H::translate(resource.value, localReferences);
        if (!isSameDocument && H::isLayerDictionary(value))
        {
            value = H::createNeutralMembership();
        }
        categories[resource.category].addEntry(PDFInplaceOrMemoryString(resource.name), std::move(value));
    }

    PDFDictionaryBuilder resources;
    for (auto& item : categories)
    {
        resources.addEntry(PDFInplaceOrMemoryString(PDFContentResources::getCategoryKey(item.first)), PDFObject::createDictionary(std::move(item.second)));
    }

    const PDFObjectReference contentReference(contentNumber, F::STRUCTURE_GENERATION);
    const PDFObjectReference pageReference(pageNumber, F::STRUCTURE_GENERATION);
    const PDFObjectReference pagesReference(pagesNumber, F::STRUCTURE_GENERATION);
    const PDFObjectReference catalogReference(catalogNumber, F::STRUCTURE_GENERATION);

    PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.content.size()));
    objects[size_t(contentNumber)] = PDFObjectStorage::Entry(F::STRUCTURE_GENERATION, PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(data.content))));

    const QRectF mediaBox = data.box.isValid() ? data.box.united(QRectF(0, 0, 1, 1)) : QRectF(0, 0, 612, 792);
    PDFArrayBuilder mediaBoxArray;
    for (const PDFReal value : { mediaBox.left(), mediaBox.top(), mediaBox.right(), mediaBox.bottom() })
    {
        mediaBoxArray.appendItem(PDFObject::createReal(value));
    }

    PDFDictionaryBuilder page;
    page.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Page"));
    page.addEntry(PDFInplaceOrMemoryString("Parent"), PDFObject::createReference(pagesReference));
    page.addEntry(PDFInplaceOrMemoryString("MediaBox"), PDFObject::createArray(std::move(mediaBoxArray)));
    page.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
    page.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
    objects[size_t(pageNumber)] = PDFObjectStorage::Entry(F::STRUCTURE_GENERATION, PDFObject::createDictionary(std::move(page)));

    PDFArrayBuilder kids;
    kids.appendItem(PDFObject::createReference(pageReference));
    PDFDictionaryBuilder pages;
    pages.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Pages"));
    pages.addEntry(PDFInplaceOrMemoryString("Kids"), PDFObject::createArray(std::move(kids)));
    pages.addEntry(PDFInplaceOrMemoryString("Count"), PDFObject::createInteger(1));
    objects[size_t(pagesNumber)] = PDFObjectStorage::Entry(F::STRUCTURE_GENERATION, PDFObject::createDictionary(std::move(pages)));

    PDFDictionaryBuilder catalog;
    catalog.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Catalog"));
    catalog.addEntry(PDFInplaceOrMemoryString("Pages"), PDFObject::createReference(pagesReference));
    objects[size_t(catalogNumber)] = PDFObjectStorage::Entry(F::STRUCTURE_GENERATION, PDFObject::createDictionary(std::move(catalog)));

    PDFDictionaryBuilder trailer;
    trailer.addEntry(PDFInplaceOrMemoryString("Root"), PDFObject::createReference(catalogReference));
    trailer.addEntry(PDFInplaceOrMemoryString("Size"), PDFObject::createInteger(catalogNumber + 1));

    std::unique_ptr<PDFDocument> fragmentDocument;
    try
    {
        PDFObjectStorage storage(std::move(objects), PDFObject::createDictionary(std::move(trailer)), PDFSecurityHandlerPointer(new PDFNoneSecurityHandler()));
        fragmentDocument = std::make_unique<PDFDocument>(std::move(storage), PDFVersion(2, 0), QByteArray());
    }
    catch (const PDFException&)
    {
        fragmentDocument.reset();
    }

    const PDFContentContainerKey key = PDFContentContainerKey::createPage(0, pageReference);
    if (!fragmentDocument || fragmentDocument->getCatalog()->getPageCount() != 1 || fragmentDocument->getCatalog()->getPage(0)->getPageReference() != pageReference ||
        session->getPageKey(0) == key)
    {
        return H::fail(errorText, H::getDamagedText());
    }

    // The tree of the content (the fonts and the color spaces are taken by the container, which
    // co-owns them: the document of the fragment and the caches end with this function)
    PDFFontCache fontCache(64, 256);
    fontCache.setDocument(PDFModifiedDocument(fragmentDocument.get(), nullptr));
    fontCache.setCacheShrinkEnabled(&fontCache, false);
    PDFICCProfileCache iccProfileCache;
    iccProfileCache.setDocument(fragmentDocument.get());
    PDFCMSGeneric cms;

    PDFContentBuildContext context;
    context.fontCache = &fontCache;
    context.iccProfileCache = &iccProfileCache;
    context.cms = &cms;

    const PDFContentBuildResult result = PDFContentTreeBuilder::build(fragmentDocument.get(), key, nullptr, context, PDFContentBuildOptions(), nullptr, nullptr);
    if (!result.container || result.container->isReadOnly() || !result.container->getRoot())
    {
        return H::fail(errorText, H::getDamagedText());
    }

    // A fragment of create has a content the builder reads whole; a refused operator stays (the
    // source had it), anything else is a damaged fragment
    for (const PDFContentIssue& issue : result.container->getIssues())
    {
        if (issue.kind != PDFContentIssue::Kind::OperatorFailed)
        {
            return H::fail(errorText, H::getDamagedText());
        }
    }

    // The objects of the content: one per flag; a wrap gives its one object (its state runs are
    // in the state of that object)
    size_t objectIndex = 0;
    for (const PDFContentNodePointer& child : result.container->getRoot()->getChildren())
    {
        if (child->getKind() == PDFContentNodeKind::StateRun)
        {
            continue;
        }

        if (objectIndex >= data.wraps.size() || child->getKind() == PDFContentNodeKind::Opaque)
        {
            return H::fail(errorText, H::getDamagedText());
        }

        PDFContentNodePointer object = child;
        if (data.wraps[objectIndex])
        {
            object = nullptr;
            bool isWrap = child->getKind() == PDFContentNodeKind::Group && child->getData().saveDepth == 1;
            for (const PDFContentNodePointer& part : isWrap ? child->getChildren() : std::vector<PDFContentNodePointer>())
            {
                if (part->getKind() == PDFContentNodeKind::StateRun)
                {
                    continue;
                }
                isWrap = isWrap && !object && PDFContentNode::isWrappableKind(part->getKind()) && !part->hasClipEffect();
                object = part;
            }

            if (!isWrap || !object)
            {
                return H::fail(errorText, H::getDamagedText());
            }
        }

        nodes->push_back(object->getId());
        ++objectIndex;
    }

    if (objectIndex != data.wraps.size())
    {
        nodes->clear();
        return H::fail(errorText, H::getDamagedText());
    }

    // The references of the target session in the container, which the copy takes its objects from
    PDFContentFragmentTranslator translator(references);
    *container = translator.translate(*result.container, fragmentDocument.get());
    return true;
}

}   // namespace pdf
