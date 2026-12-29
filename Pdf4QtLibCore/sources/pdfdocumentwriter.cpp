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

#include "pdfdocumentwriter.h"
#include "pdfdocumentreader.h"
#include "pdfconstants.h"
#include "pdfobjectutils.h"
#include "pdfvisitor.h"
#include "pdfparser.h"

#include <QFile>
#include <QBuffer>
#include <QLocale>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>

#include "pdfdbgheap.h"

namespace pdf
{

/// The version and the extension of a file, which the encryption needs (B98)
class PDFDocumentWriterEncryptionHelper
{
public:
    PDFDocumentWriterEncryptionHelper() = delete;

    /// The password callback of a reading of the writer (R6-1 of the plan of step 6 of phase 2):
    /// the writer knows no password, so it refuses - an empty std::function would be called by
    /// the security handler of a file with an open password (std::bad_function_call)
    static QString refusePassword(bool* ok)
    {
        *ok = false;
        return QString();
    }

    /// The handler of one write: a copy of the handler of the document, which knows the
    /// document-level metadata stream of the written file (/EncryptMetadata false leaves only it
    /// unencrypted, ISO 32000-2 Table 20) - the reader of the file decides by the same rule
    /// (PDFSecurityHandler::setDocumentMetadataReference). The handler of the document is shared
    /// and never changed.
    static PDFSecurityHandlerPointer createWriteHandler(const PDFSecurityHandler* handler, std::optional<PDFObjectReference> documentMetadata)
    {
        PDFSecurityHandlerPointer writeHandler(handler->clone());
        writeHandler->setDocumentMetadataReference(documentMetadata);
        return writeHandler;
    }

    /// The document-level metadata stream of a document, whose catalog is written as an object of
    /// its own (not in an object stream): the reader reads it before the decryption
    static std::optional<PDFObjectReference> getWrittenDocumentMetadata(const PDFDocument* document)
    {
        return PDFSecurityHandler::findDocumentMetadataReference(document->getStorage().getObject(document->getTrailerDictionary()->get("Root")));
    }

    /// True, if the developer extension /ADBE (ISO 32000-2, 7.12.3: a dictionary, or in PDF 2.0
    /// an array of them) is of /BaseVersion /1.7 and of the level at least \p level
    static bool hasAdbeExtension(const PDFObjectStorage& storage, const PDFObject& adbe, int level)
    {
        const PDFObject& value = storage.getObject(adbe);
        if (value.isArray())
        {
            for (size_t i = 0; i < value.getArray()->getCount(); ++i)
            {
                if (hasAdbeExtensionDictionary(storage, value.getArray()->getItem(i), level))
                {
                    return true;
                }
            }
            return false;
        }
        return hasAdbeExtensionDictionary(storage, value, level);
    }

    /// The catalog with the extension /ADBE of the level (7.12.3), a null object, when the catalog
    /// has it already or the document has no catalog object
    /// \param document Document
    /// \param level Level of the extension
    /// \param catalogReference The object of the catalog
    static PDFObject getCatalogWithExtension(const PDFDocument* document, int level, PDFObjectReference* catalogReference)
    {
        const PDFObjectStorage& storage = document->getStorage();
        const PDFDictionary* trailer = document->getTrailerDictionary();
        const PDFObject root = trailer ? trailer->get("Root") : PDFObject();
        const PDFDictionary* catalog = root.isReference() ? storage.getDictionaryFromObject(root) : nullptr;
        if (!catalog)
        {
            return PDFObject();
        }

        const PDFDictionary* extensions = storage.getDictionaryFromObject(catalog->get("Extensions"));
        if (extensions && hasAdbeExtension(storage, extensions->get("ADBE"), level))
        {
            return PDFObject();
        }

        // The other extensions stay; an extension /ADBE of a lower level is replaced (the levels
        // are cumulative)
        PDFDictionaryBuilder adbe;
        adbe.addEntry(PDFInplaceOrMemoryString("BaseVersion"), PDFObject::createName(QByteArray("1.7")));
        adbe.addEntry(PDFInplaceOrMemoryString("ExtensionLevel"), PDFObject::createInteger(level));

        PDFDictionaryBuilder newExtensions = PDFObjectUtils::copyDictionary(&storage, catalog->get("Extensions"));
        newExtensions.setEntry(PDFInplaceOrMemoryString("ADBE"), PDFObject::createDictionary(std::move(adbe)));

        PDFDictionaryBuilder newCatalog(*catalog);
        newCatalog.setEntry(PDFInplaceOrMemoryString("Extensions"), PDFObject::createDictionary(std::move(newExtensions)));
        *catalogReference = root.getReference();
        return PDFObject::createDictionary(std::move(newCatalog));
    }

private:
    static bool hasAdbeExtensionDictionary(const PDFObjectStorage& storage, const PDFObject& object, int level)
    {
        const PDFDictionary* dictionary = storage.getDictionaryFromObject(object);
        if (!dictionary)
        {
            return false;
        }
        const PDFObject& baseVersion = storage.getObject(dictionary->get("BaseVersion"));
        const PDFObject& extensionLevel = storage.getObject(dictionary->get("ExtensionLevel"));
        return baseVersion.isName() && baseVersion.getString() == "1.7" && extensionLevel.isInt() && extensionLevel.getInteger() >= level;
    }
};

class PDFWriteObjectVisitor : public PDFAbstractVisitor
{
public:
    explicit PDFWriteObjectVisitor(QIODevice* device) :
        m_device(device)
    {

    }

    virtual void visitNull() override;
    virtual void visitBool(bool value) override;
    virtual void visitInt(PDFInteger value) override;
    virtual void visitReal(PDFReal value) override;
    virtual void visitString(PDFStringRef string) override;
    virtual void visitName(PDFStringRef name) override;
    virtual void visitArray(const PDFArray* array) override;
    virtual void visitDictionary(const PDFDictionary* dictionary) override;
    virtual void visitStream(const PDFStream* stream) override;
    virtual void visitReference(const PDFObjectReference reference) override;

private:
    void writeName(const QByteArray& string);

    QIODevice* m_device;
};

void PDFWriteObjectVisitor::visitNull()
{
    m_device->write("null ");
}

void PDFWriteObjectVisitor::visitBool(bool value)
{
    if (value)
    {
        m_device->write("true ");
    }
    else
    {
        m_device->write("false ");
    }
}

void PDFWriteObjectVisitor::visitInt(PDFInteger value)
{
    m_device->write(QString::number(value).toLatin1());
    m_device->write(" ");
}

void PDFWriteObjectVisitor::visitReal(PDFReal value)
{
    // The value is never rounded. PDF 1.7 specification, appendix C, Table C.1, gives 5 significant
    // decimal digits of the fractional part as an approximate limit of typical readers, not as
    // a format of a file (Acrobat 6 reads IEEE single, down to 1.175e-38).
    m_device->write(PDFDocumentWriter::getRealNumberText(value));
    m_device->write(" ");
}

void PDFWriteObjectVisitor::visitString(PDFStringRef string)
{
    // PDF Reference 1.7, 3.2.3: an end-of-line marker in a literal string is read as a line feed,
    // whether it was CR, LF or both. A CR written as it is changes the value for a conforming
    // reader: a value of a form, /ID, /O and /U of the encryption or an encrypted string.
    QByteArray data = string.getString();
    if (data.indexOf('(') != -1 ||
        data.indexOf(')') != -1 ||
        data.indexOf('\\') != -1 ||
        data.indexOf('\r') != -1)
    {
        m_device->write("<");
        m_device->write(data.toHex());
        m_device->write(">");
    }
    else
    {
        m_device->write("(");
        m_device->write(data);
        m_device->write(")");
    }

    m_device->write(" ");
}

void PDFWriteObjectVisitor::writeName(const QByteArray& string)
{
    m_device->write("/");

    for (const char character : string)
    {
        // ISO 32000-2, 7.3.5: the number sign itself is a character of a name only as #23
        if (PDFLexicalAnalyzer::isRegular(character) && character != '#')
        {
            m_device->write(&character, 1);
        }
        else
        {
            m_device->write("#");
            m_device->write(QByteArray(&character, 1).toHex());
        }
    }

    m_device->write(" ");
}

void PDFWriteObjectVisitor::visitName(PDFStringRef name)
{
    writeName(name.getString());
}

void PDFWriteObjectVisitor::visitArray(const PDFArray* array)
{
    m_device->write("[ ");
    acceptArray(array);
    m_device->write("] ");
}

void PDFWriteObjectVisitor::visitDictionary(const PDFDictionary* dictionary)
{
    m_device->write("<< ");

    // B121 (plan of step 6 of phase 2): /Contents of a signature dictionary is always a hexadecimal
    // string (ISO 32000-2, Table 255: "a hexadecimal string ... the space reserved"): the signer finds
    // the reserved space and /ByteRange excludes exactly the string with its angle brackets, a short
    // value without a special byte (a small ECDSA signature, a reservation of zeros) would else be a
    // literal string the signer cannot find
    const bool isSignatureDictionary = PDFSecurityHandler::isSignatureDictionary(dictionary);

    for (size_t i = 0, count = dictionary->getCount(); i < count; ++i)
    {
        writeName(dictionary->getKey(i).getString());

        const PDFObject& value = dictionary->getValue(i);
        if (isSignatureDictionary && value.isString() && dictionary->getKey(i).getString() == "Contents")
        {
            m_device->write("<");
            m_device->write(value.getString().toHex());
            m_device->write("> ");
            continue;
        }

        value.accept(this);
    }

    m_device->write(">> ");
}

void PDFWriteObjectVisitor::visitStream(const PDFStream* stream)
{
    // ISO 32000-2, Table 5: /Length is required and it is the number of the bytes between stream and
    // endstream. A stream without it (or with a wrong one) makes the whole file damaged for the readers,
    // so it is written by the content, whatever the author of the stream has set. A reference is kept.
    const PDFDictionary* dictionary = stream->getDictionary();
    const PDFInteger contentLength = stream->getContent()->size();
    const PDFObject& lengthObject = dictionary->get("Length");
    if (lengthObject.isReference() || (lengthObject.isInt() && lengthObject.getInteger() == contentLength))
    {
        visitDictionary(dictionary);
    }
    else
    {
        PDFDictionaryBuilder dictionaryWithLength(*dictionary);
        dictionaryWithLength.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(contentLength));
        PDFObject::createDictionary(std::move(dictionaryWithLength)).accept(this);
    }

    m_device->write("stream");
    m_device->write("\x0D\x0A");
    m_device->write(*stream->getContent());
    m_device->write("\x0D\x0A");
    m_device->write("endstream");
    m_device->write("\x0D\x0A");
}

void PDFWriteObjectVisitor::visitReference(const PDFObjectReference reference)
{
    visitInt(reference.objectNumber);
    visitInt(reference.generation);
    m_device->write("R ");
}

PDFOperationResult PDFDocumentWriter::write(const QString& fileName, const PDFDocument* document, bool safeWrite)
{
    Q_ASSERT(document);

    const PDFObjectStorage& storage = document->getStorage();
    if (!storage.getSecurityHandler()->isEncryptionAllowed())
    {
        return tr("Writing of encrypted documents is not supported.");
    }

    if (safeWrite)
    {
        QSaveFile file(fileName);
        file.setDirectWriteFallback(true);

        if (file.open(QFile::WriteOnly | QFile::Truncate))
        {
            PDFOperationResult result = write(&file, document);
            if (result)
            {
                if (!file.commit())
                {
                    return tr("File '%1' can't be opened for writing. %2").arg(fileName, file.errorString());
                }
            }
            else
            {
                file.cancelWriting();
            }
            return result;
        }
        else
        {
            return tr("File '%1' can't be opened for writing. %2").arg(fileName, file.errorString());
        }
    }
    else
    {
        QFile file(fileName);

        if (file.open(QFile::WriteOnly | QFile::Truncate))
        {
            PDFOperationResult result = write(&file, document);
            file.close();

            if (!result)
            {
                // If some error occured, then remove invalid file
                file.remove();
            }

            return result;
        }
        else
        {
            return tr("File '%1' can't be opened for writing. %2").arg(fileName, file.errorString());
        }
    }
}

PDFOperationResult PDFDocumentWriter::write(QIODevice* device, const PDFDocument* document)
{
    if (!device->isWritable())
    {
        return tr("Device is not writable.");
    }

    const PDFObjectStorage& storage = document->getStorage();
    const PDFObjectStorage::PDFObjects& objects = storage.getObjects();
    const size_t objectCount = objects.size();
    const bool isEncrypted = storage.getSecurityHandler()->getMode() != EncryptionMode::None;
    if (!storage.getSecurityHandler()->isEncryptionAllowed())
    {
        return tr("Writing of encrypted documents is not supported.");
    }

    // Every object is written as an object of its own: the object streams of the file, which was read,
    // would only carry the old copies, also of the objects deleted meanwhile
    const std::vector<bool> isLeftOut = PDFObjectUtils::getLeftOutObjects(storage);

    // Write header: the version the encryption needs (B98, R5-16 - never lowered, never raised to
    // 2.0; below 2.0 an encryption of V 5 declares the extension /ADBE in the catalog)
    PDFVersion version = document->getInfo()->version.isValid() ? document->getInfo()->version : PDFVersion::getFallback();
    const EncryptionVersion encryptionVersion = getEncryptionVersion(document);
    if (encryptionVersion.minimumVersion.isValid() && version < encryptionVersion.minimumVersion)
    {
        version = encryptionVersion.minimumVersion;
    }

    PDFObjectReference catalogReference;
    PDFObject catalogWithExtension;
    if (encryptionVersion.adbeExtensionLevel > 0 && version < PDFVersion(2, 0))
    {
        catalogWithExtension = PDFDocumentWriterEncryptionHelper::getCatalogWithExtension(document, encryptionVersion.adbeExtensionLevel, &catalogReference);
    }

    device->write(QString("%PDF-%1.%2").arg(version.major).arg(version.minor).toLatin1());
    writeCRLF(device);
    device->write("% PDF producer: ");
    device->write(PDF_LIBRARY_NAME);
    writeCRLF(device);
    writeCRLF(device);
    writeCRLF(device);

    PDFObjectReference encryptObjectReference;
    PDFObject encryptObject = document->getTrailerDictionary()->get("Encrypt");
    if (encryptObject.isReference())
    {
        encryptObjectReference = encryptObject.getReference();
    }

    // Every object is written as an object of its own, the catalog too: the reader knows the
    // document-level metadata stream before the decryption
    PDFSecurityHandlerPointer writeHandler;
    if (isEncrypted)
    {
        writeHandler = PDFDocumentWriterEncryptionHelper::createWriteHandler(storage.getSecurityHandler(), PDFDocumentWriterEncryptionHelper::getWrittenDocumentMetadata(document));
    }

    // Write objects
    std::vector<PDFInteger> offsets(objectCount, -1);
    for (size_t i = 0; i < objectCount; ++i)
    {
        const PDFObjectStorage::Entry& entry = objects[i];
        if (entry.object.isNull() || (!isLeftOut.empty() && isLeftOut[i]))
        {
            continue;
        }

        // Jakub Melka: we must mark actual position of object
        offsets[i] = device->pos();

        if (isEncrypted)
        {
            PDFObjectReference reference(i, entry.generation);
            const bool isCatalogWithExtension = !catalogWithExtension.isNull() && reference == catalogReference;
            PDFObject objectToWrite = isCatalogWithExtension ? catalogWithExtension : entry.object;

            if (reference != encryptObjectReference)
            {
                objectToWrite = writeHandler->encryptObject(objectToWrite, reference);
            }

            PDFWriteObjectVisitor visitor(device);
            writeObjectHeader(device, reference);
            objectToWrite.accept(&visitor);
            writeObjectFooter(device);
        }
        else
        {
            PDFWriteObjectVisitor visitor(device);
            writeObjectHeader(device, PDFObjectReference(i, entry.generation));
            entry.object.accept(&visitor);
            writeObjectFooter(device);
        }
    }

    // Write cross-reference table
    PDFInteger xrefOffset = device->pos();
    device->write("xref");
    writeCRLF(device);
    device->write(QString("0 %1").arg(objectCount).toLatin1());
    writeCRLF(device);

    for (size_t i = 0; i < objectCount; ++i)
    {
        const PDFObjectStorage::Entry& entry = objects[i];
        PDFInteger generation = entry.generation;

        if (i == 0)
        {
            generation = 65535;
        }

        PDFInteger offset = offsets[i];
        const bool isFree = offset == -1;
        if (isFree)
        {
            offset = 0;
        }

        QString offsetString = QString::number(offset).rightJustified(10, QChar('0'), true);
        QString generationString = QString::number(generation).rightJustified(5, QChar('0'), true);

        device->write(offsetString.toLatin1());
        device->write(" ");
        device->write(generationString.toLatin1());
        device->write(" ");
        device->write(isFree ? "f" : "n");
        writeCRLF(device);
    }

    // Jakub Melka: Adjust trailer dictionary, to be really dictionary, not a stream
    PDFDictionaryBuilder trailerDictionary(*document->getTrailerDictionary());
    PDFDictionaryBuilder newTrailerDictionary;

    // PDF Reference 1.7, Table 3.13: Size is the number of the entries of the table written
    // above, objects numbered beyond it are missing for a reader. The trailer of the storage
    // may be older (an object added by the image optimizer is not told to it).
    newTrailerDictionary.addEntry(PDFInplaceOrMemoryString("Size"), PDFObject::createInteger(PDFInteger(objectCount)));

    for (const char* entry : { "Root", "Encrypt", "Info", "ID"})
    {
        PDFObject object = trailerDictionary.get(entry);
        if (!object.isNull())
        {
            newTrailerDictionary.addEntry(PDFInplaceOrMemoryString(entry), qMove(object));
        }
    }

    PDFObject trailerDictionaryObject = PDFObject::createDictionary(qMove(newTrailerDictionary));

    device->write("trailer");
    writeCRLF(device);
    PDFWriteObjectVisitor trailerVisitor(device);
    trailerDictionaryObject.accept(&trailerVisitor);
    writeCRLF(device);
    device->write("startxref");
    writeCRLF(device);
    device->write(QString::number(xrefOffset).toLatin1());
    writeCRLF(device);

    // Write footer
    device->write("%%EOF");

    return true;
}

PDFDocumentWriter::EncryptionVersion PDFDocumentWriter::getEncryptionVersion(const PDFDocument* document)
{
    EncryptionVersion result;
    const PDFSecurityHandler* handler = document ? document->getStorage().getSecurityHandler() : nullptr;
    if (!handler || handler->getMode() == EncryptionMode::None)
    {
        return result;
    }

    const PDFObjectStorage& storage = document->getStorage();
    const PDFDictionary* trailer = document->getTrailerDictionary();
    const PDFDictionary* encrypt = trailer ? storage.getDictionaryFromObject(trailer->get("Encrypt")) : nullptr;

    switch (handler->getVersion())
    {
        case 1:
            result.minimumVersion = PDFVersion(1, 1);
            break;

        case 2:
        case 3:
            // RC4 longer than 40 bits (ISO 32000-2, Table 20: V 2 is PDF 1.4)
            result.minimumVersion = PDFVersion(1, 4);
            break;

        case 4:
        {
            // Crypt filters (PDF 1.5), AESV2 (PDF 1.6, Table 25)
            result.minimumVersion = PDFVersion(1, 5);
            const PDFDictionary* cryptFilters = encrypt ? storage.getDictionaryFromObject(encrypt->get("CF")) : nullptr;
            for (size_t i = 0; cryptFilters && i < cryptFilters->getCount(); ++i)
            {
                const PDFDictionary* cryptFilter = storage.getDictionaryFromObject(cryptFilters->getValue(i));
                const PDFObject& method = cryptFilter ? storage.getObject(cryptFilter->get("CFM")) : PDFObject();
                if (method.isName() && method.getString() == "AESV2")
                {
                    result.minimumVersion = PDFVersion(1, 6);
                }
            }
            break;
        }

        default:
        {
            // AESV3 (V 5): PDF 2.0, or PDF 1.7 with the extension of Adobe - level 8 for revision 6
            // and the public-key handler, level 3 for the deprecated revision 5
            const PDFStandardSecurityHandler* standardHandler = dynamic_cast<const PDFStandardSecurityHandler*>(handler);
            result.minimumVersion = PDFVersion(1, 7);
            result.adbeExtensionLevel = (standardHandler && standardHandler->getRevision() == 5) ? 3 : 8;
            break;
        }
    }

    return result;
}

bool PDFDocumentWriter::hasSameEncryption(const PDFDocument* document, const PDFDocument* original)
{
    auto getEncryptDictionary = [](const PDFDocument* item) -> PDFObject
    {
        const PDFDictionary* trailer = item->getTrailerDictionary();
        return trailer ? item->getStorage().getObject(trailer->get("Encrypt")) : PDFObject();
    };

    const PDFSecurityHandler* handler = document->getStorage().getSecurityHandler();
    const PDFSecurityHandler* originalHandler = original->getStorage().getSecurityHandler();
    const EncryptionMode mode = handler ? handler->getMode() : EncryptionMode::None;
    const EncryptionMode originalMode = originalHandler ? originalHandler->getMode() : EncryptionMode::None;
    return mode == originalMode && getEncryptDictionary(document) == getEncryptDictionary(original);
}

bool PDFDocumentWriter::findLastCrossReferenceSection(const QByteArray& data, PDFInteger& offset, bool& isCrossReferenceStream)
{
    const qsizetype startXrefPosition = data.lastIndexOf("startxref");
    if (startXrefPosition < 0)
    {
        return false;
    }

    auto isWhitespace = [](char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == '\f' || c == '\0'; };

    qsizetype position = startXrefPosition + qsizetype(std::strlen("startxref"));
    while (position < data.size() && isWhitespace(data[position]))
    {
        ++position;
    }

    PDFInteger parsedOffset = 0;
    qsizetype digitCount = 0;
    while (position < data.size() && data[position] >= '0' && data[position] <= '9')
    {
        parsedOffset = parsedOffset * 10 + (data[position] - '0');
        ++position;
        ++digitCount;
    }

    if (digitCount == 0 || parsedOffset < 0 || parsedOffset >= data.size())
    {
        return false;
    }

    // The section is either a classic table starting with the 'xref' keyword,
    // or a cross-reference stream, which is an indirect object.
    qsizetype sectionPosition = parsedOffset;
    while (sectionPosition < data.size() && isWhitespace(data[sectionPosition]))
    {
        ++sectionPosition;
    }

    if (data.mid(sectionPosition, 4) == "xref")
    {
        isCrossReferenceStream = false;
    }
    else if (sectionPosition < data.size() && data[sectionPosition] >= '0' && data[sectionPosition] <= '9')
    {
        isCrossReferenceStream = true;
    }
    else
    {
        return false;
    }

    offset = parsedOffset;
    return true;
}

PDFOperationResult PDFDocumentWriter::writeIncrementalUpdate(QIODevice* device, const QByteArray& originalData, const PDFDocument* document)
{
    if (!device->isWritable())
    {
        return tr("Device is not writable.");
    }

    // The original document is parsed again from its data, because the document
    // being written can be derived from an edited version of it - the objects are
    // compared with what is really stored in the data.
    // Its objects must be what the cross-reference table of the file says, an update goes by the
    // table; the end of file mark is no part of that (it can be missing in a signed file, which
    // the application has opened, only the table is needed here).
    // R6-1: the writer has no password - a file with an open password is read back by a clone of the
    // authenticated handler of the document, when the document has the encryption of the file
    // (PDFSecurityHandler::isSameEncryption); otherwise it cannot be read back here (an empty callback
    // would crash in the security handler) and the update is refused with the reason
    PDFDocumentReader reader(nullptr, &PDFDocumentWriterEncryptionHelper::refusePassword, true, false);
    reader.setAuthenticatedSecurityHandler(document->getStorage().getSecurityHandler());
    const PDFDocument originalDocument = reader.readFromBuffer(originalData);
    if (reader.getReadingResult() == PDFDocumentReader::Result::Canceled)
    {
        return tr("The original document is protected by an open password, so it cannot be updated incrementally.");
    }
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK || reader.isDocumentRestored())
    {
        return tr("Original document cannot be read, so it cannot be updated incrementally.");
    }

    PDFInteger previousXrefOffset = -1;
    bool previousXrefIsStream = false;
    if (!findLastCrossReferenceSection(originalData, previousXrefOffset, previousXrefIsStream))
    {
        return tr("Cross-reference section of the original document was not found, so it cannot be updated incrementally.");
    }

    const PDFObjectStorage& storage = document->getStorage();
    const PDFObjectStorage::PDFObjects& objects = storage.getObjects();
    const PDFObjectStorage::PDFObjects& originalObjects = originalDocument.getStorage().getObjects();
    const bool isEncrypted = storage.getSecurityHandler()->getMode() != EncryptionMode::None;
    if (!storage.getSecurityHandler()->isEncryptionAllowed())
    {
        return tr("Writing of encrypted documents is not supported.");
    }

    // B80: an update cannot change the encryption - the objects of the old revisions stay
    // encrypted by the old key (or in the clear) under the new /Encrypt, the file could not be read
    if (!hasSameEncryption(document, &originalDocument))
    {
        return tr("The encryption of the document has changed, so it cannot be updated incrementally. The whole file has to be written.");
    }

    // Only the objects, which differ from the original document, are written.
    // A removed object is written as null, because a free entry in the update
    // would be overridden by the older occupied entry of the original document.
    // An object, which a whole write has left out of the original data, is not brought back: the
    // document in the memory still has it (saved whole, then signed).
    std::optional<std::vector<bool>> isLeftOut;
    std::vector<size_t> changedObjects;
    for (size_t i = 1; i < objects.size(); ++i)
    {
        const bool isNewObject = i >= originalObjects.size();

        // An update drops nothing of the file structure: the cross-reference sections of the
        // original still lead into its object streams, an object stream a whole write has
        // dropped stays in the file. Another object under its number (the object list
        // shrunk by the optimizer) would take the objects in it away from the file.
        if (!isNewObject && objects[i] != originalObjects[i] && PDFObjectUtils::isObjectStream(originalObjects[i].object))
        {
            if (objects[i].object.isNull())
            {
                continue;
            }
            return tr("The objects of the document have been renumbered, so it cannot be updated incrementally.");
        }

        if (isNewObject ? !objects[i].object.isNull() : objects[i] != originalObjects[i])
        {
            if (!objects[i].object.isNull() && (isNewObject || originalObjects[i].object.isNull()))
            {
                if (!isLeftOut)
                {
                    isLeftOut = PDFObjectUtils::getLeftOutObjects(storage);
                }
                if (!isLeftOut->empty() && (*isLeftOut)[i])
                {
                    continue;
                }
            }
            changedObjects.push_back(i);
        }
    }

    PDFObjectReference encryptObjectReference;
    PDFObject encryptObject = document->getTrailerDictionary()->get("Encrypt");
    if (encryptObject.isReference())
    {
        encryptObjectReference = encryptObject.getReference();
    }

    // The document-level metadata stream, as the reader of the updated file sees it (/EncryptMetadata
    // false, Table 20): the catalog of the original, which the update does not write, stays where it
    // is (perhaps in an object stream) - the reader decides as it did for the original. Another
    // catalog is written in the update as an object of its own, so the reader knows it.
    PDFSecurityHandlerPointer writeHandler;
    if (isEncrypted)
    {
        const PDFObject& root = document->getTrailerDictionary()->get("Root");
        const PDFObject& originalRoot = originalDocument.getTrailerDictionary()->get("Root");
        const bool isCatalogObject = root.isReference() && root.getReference().objectNumber > 0 && static_cast<size_t>(root.getReference().objectNumber) < objects.size() &&
                                     !objects[root.getReference().objectNumber].object.isNull();
        const size_t catalogNumber = isCatalogObject ? static_cast<size_t>(root.getReference().objectNumber) : 0;
        const bool isCatalogWritten = isCatalogObject && std::binary_search(changedObjects.cbegin(), changedObjects.cend(), catalogNumber);
        const bool isOriginalCatalog = isCatalogObject && !isCatalogWritten && originalRoot.isReference() && originalRoot.getReference() == root.getReference();

        std::optional<PDFObjectReference> documentMetadata;
        if (isOriginalCatalog)
        {
            documentMetadata = originalDocument.getStorage().getSecurityHandler()->getDocumentMetadataReference();
        }
        else
        {
            if (isCatalogObject && !isCatalogWritten)
            {
                changedObjects.insert(std::lower_bound(changedObjects.begin(), changedObjects.end(), catalogNumber), catalogNumber);
            }
            documentMetadata = PDFDocumentWriterEncryptionHelper::getWrittenDocumentMetadata(document);
        }
        writeHandler = PDFDocumentWriterEncryptionHelper::createWriteHandler(storage.getSecurityHandler(), documentMetadata);

        // The decision changed (the catalog left its object stream, or its /Metadata is another
        // stream): a metadata stream of the original, which the reader of the updated file treats
        // otherwise than the reader of the original did, is written again in the update by the new
        // rule - an unencrypted page XMP of the rule of /Type would be decrypted to garbage
        const PDFSecurityHandler* originalHandler = originalDocument.getStorage().getSecurityHandler();
        if (originalHandler->getDocumentMetadataReference() != documentMetadata)
        {
            for (size_t i = 1; i < originalObjects.size() && i < objects.size(); ++i)
            {
                const PDFObject& originalObject = originalObjects[i].object;
                if (!originalObject.isStream() || objects[i].object.isNull() || std::binary_search(changedObjects.cbegin(), changedObjects.cend(), i))
                {
                    continue;
                }

                const PDFObjectReference reference(PDFInteger(i), originalObjects[i].generation);
                const PDFDictionary* streamDictionary = originalObject.getStream()->getDictionary();
                if (originalHandler->isUnencryptedMetadataStream(reference, streamDictionary) != writeHandler->isUnencryptedMetadataStream(reference, streamDictionary))
                {
                    changedObjects.insert(std::lower_bound(changedObjects.begin(), changedObjects.end(), i), i);
                }
            }
        }
    }

    // The update is appended after the original data, so the offsets written
    // into the cross-reference section are the positions in the device.
    device->write(originalData);
    if (!originalData.endsWith('\n') && !originalData.endsWith('\r'))
    {
        writeCRLF(device);
    }

    std::map<size_t, PDFInteger> offsets;
    for (const size_t i : changedObjects)
    {
        const PDFObjectStorage::Entry& entry = objects[i];
        const PDFObjectReference reference(PDFInteger(i), entry.generation);
        offsets[i] = device->pos();

        PDFObject objectToWrite = entry.object;
        if (isEncrypted && reference != encryptObjectReference)
        {
            objectToWrite = writeHandler->encryptObject(objectToWrite, reference);
        }

        PDFWriteObjectVisitor visitor(device);
        writeObjectHeader(device, reference);
        objectToWrite.accept(&visitor);
        writeObjectFooter(device);
    }

    // Entries of the trailer, which is either a classic trailer dictionary, or
    // the dictionary of the cross-reference stream - depending on the format of
    // the last cross-reference section of the original document. Mixing the
    // formats is not allowed by the specification.
    PDFInteger size = qMax<PDFInteger>(PDFInteger(objects.size()), PDFInteger(originalObjects.size()));
    PDFDictionaryBuilder trailerDictionary;
    auto addTrailerEntries = [&]()
    {
        for (const char* entry : { "Root", "Encrypt", "Info", "ID" })
        {
            PDFObject object = document->getTrailerDictionary()->get(entry);
            if (!object.isNull())
            {
                trailerDictionary.addEntry(PDFInplaceOrMemoryString(entry), qMove(object));
            }
        }
        trailerDictionary.addEntry(PDFInplaceOrMemoryString("Prev"), PDFObject::createInteger(previousXrefOffset));
    };

    // Groups consecutive object numbers into subsections
    auto getSubsections = [](const std::vector<size_t>& objectNumbers) -> std::vector<std::pair<size_t, size_t>>
    {
        std::vector<std::pair<size_t, size_t>> subsections;
        for (const size_t objectNumber : objectNumbers)
        {
            if (!subsections.empty() && subsections.back().first + subsections.back().second == objectNumber)
            {
                ++subsections.back().second;
            }
            else
            {
                subsections.emplace_back(objectNumber, 1);
            }
        }
        return subsections;
    };

    const PDFInteger xrefOffset = device->pos();

    if (!previousXrefIsStream)
    {
        device->write("xref");
        writeCRLF(device);

        for (const auto& [firstObjectNumber, count] : getSubsections(changedObjects))
        {
            device->write(QString("%1 %2").arg(firstObjectNumber).arg(count).toLatin1());
            writeCRLF(device);

            for (size_t i = firstObjectNumber; i < firstObjectNumber + count; ++i)
            {
                device->write(QString::number(offsets[i]).rightJustified(10, QChar('0'), true).toLatin1());
                device->write(" ");
                device->write(QString::number(objects[i].generation).rightJustified(5, QChar('0'), true).toLatin1());
                device->write(" n");
                writeCRLF(device);
            }
        }

        trailerDictionary.addEntry(PDFInplaceOrMemoryString("Size"), PDFObject::createInteger(size));
        addTrailerEntries();

        device->write("trailer");
        writeCRLF(device);
        PDFWriteObjectVisitor trailerVisitor(device);
        PDFObject::createDictionary(qMove(trailerDictionary)).accept(&trailerVisitor);
        writeCRLF(device);
    }
    else
    {
        // The cross-reference stream is an object itself and it contains its own entry
        const size_t xrefStreamObjectNumber = size_t(size);
        ++size;

        std::vector<size_t> entries = changedObjects;
        entries.push_back(xrefStreamObjectNumber);
        offsets[xrefStreamObjectNumber] = xrefOffset;

        PDFArrayBuilder indexArray;
        QByteArray data;
        for (const auto& [firstObjectNumber, count] : getSubsections(entries))
        {
            indexArray.appendItem(PDFObject::createInteger(PDFInteger(firstObjectNumber)));
            indexArray.appendItem(PDFObject::createInteger(PDFInteger(count)));

            for (size_t i = firstObjectNumber; i < firstObjectNumber + count; ++i)
            {
                // Field widths are 1 byte for the type, 8 bytes for the offset and 2 bytes for the generation
                const PDFInteger generation = i == xrefStreamObjectNumber ? 0 : objects[i].generation;
                data.append(char(1));
                for (int shift = 56; shift >= 0; shift -= 8)
                {
                    data.append(char((quint64(offsets[i]) >> shift) & 0xFF));
                }
                data.append(char((generation >> 8) & 0xFF));
                data.append(char(generation & 0xFF));
            }
        }

        PDFArrayBuilder widthArray;
        widthArray.appendItem(PDFObject::createInteger(1));
        widthArray.appendItem(PDFObject::createInteger(8));
        widthArray.appendItem(PDFObject::createInteger(2));

        trailerDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XRef"));
        trailerDictionary.addEntry(PDFInplaceOrMemoryString("Size"), PDFObject::createInteger(size));
        trailerDictionary.addEntry(PDFInplaceOrMemoryString("W"), PDFObject::createArray(qMove(widthArray)));
        trailerDictionary.addEntry(PDFInplaceOrMemoryString("Index"), PDFObject::createArray(qMove(indexArray)));
        addTrailerEntries();
        trailerDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));

        PDFWriteObjectVisitor visitor(device);
        writeObjectHeader(device, PDFObjectReference(PDFInteger(xrefStreamObjectNumber), 0));
        PDFObject::createStream(PDFStream(qMove(trailerDictionary), qMove(data))).accept(&visitor);
        writeObjectFooter(device);
    }

    device->write("startxref");
    writeCRLF(device);
    device->write(QString::number(xrefOffset).toLatin1());
    writeCRLF(device);
    device->write("%%EOF");
    writeCRLF(device);

    return true;
}

void PDFDocumentWriter::writeCRLF(QIODevice* device)
{
    device->write("\x0D\x0A");
}

void PDFDocumentWriter::writeObjectHeader(QIODevice* device, PDFObjectReference reference)
{
    QString objectHeader = QString("%1 %2 obj").arg(QString::number(reference.objectNumber), QString::number(reference.generation));
    device->write(objectHeader.toLatin1());
    writeCRLF(device);
}

void PDFDocumentWriter::writeObjectFooter(QIODevice* device)
{
    device->write("endobj");
    writeCRLF(device);
}

class PDFSizeCounterIODevice : public QIODevice
{
public:
    explicit PDFSizeCounterIODevice(QObject* parent) :
        QIODevice(parent)
    {

    }

    virtual bool isSequential() const override;
    virtual bool open(OpenMode mode) override;
    virtual void close() override;
    virtual qint64 pos() const override;
    virtual qint64 size() const override;
    virtual bool seek(qint64 pos) override;
    virtual bool atEnd() const override;
    virtual bool reset() override;
    virtual qint64 bytesAvailable() const override;
    virtual qint64 bytesToWrite() const override;
    virtual bool canReadLine() const override;
    virtual bool waitForReadyRead(int msecs) override;
    virtual bool waitForBytesWritten(int msecs) override;

protected:
    virtual qint64 readData(char* data, qint64 maxlen) override;
    virtual qint64 readLineData(char* data, qint64 maxlen) override;
    virtual qint64 writeData(const char* data, qint64 len) override;

private:
    OpenMode m_openMode = NotOpen;
    qint64 m_fileSize = 0;
};

bool PDFSizeCounterIODevice::isSequential() const
{
    return true;
}

bool PDFSizeCounterIODevice::open(OpenMode mode)
{
    if (m_openMode == NotOpen)
    {
        setOpenMode(mode);
        return true;
    }
    else
    {
        return false;
    }
}

void PDFSizeCounterIODevice::close()
{
    setOpenMode(NotOpen);
}

qint64 PDFSizeCounterIODevice::pos() const
{
    return m_fileSize;
}

qint64 PDFSizeCounterIODevice::size() const
{
    return m_fileSize;
}

bool PDFSizeCounterIODevice::seek(qint64 pos)
{
    Q_UNUSED(pos);

    return false;
}

bool PDFSizeCounterIODevice::atEnd() const
{
    return true;
}

bool PDFSizeCounterIODevice::reset()
{
    return false;
}

qint64 PDFSizeCounterIODevice::bytesAvailable() const
{
    return 0;
}

qint64 PDFSizeCounterIODevice::bytesToWrite() const
{
    return 0;
}

bool PDFSizeCounterIODevice::canReadLine() const
{
    return false;
}

bool PDFSizeCounterIODevice::waitForReadyRead(int msecs)
{
    Q_UNUSED(msecs);

    return false;
}

bool PDFSizeCounterIODevice::waitForBytesWritten(int msecs)
{
    Q_UNUSED(msecs);

    return false;
}

qint64 PDFSizeCounterIODevice::readData(char* data, qint64 maxlen)
{
    Q_UNUSED(data);
    Q_UNUSED(maxlen);

    return 0;
}

qint64 PDFSizeCounterIODevice::readLineData(char* data, qint64 maxlen)
{
    Q_UNUSED(data);
    Q_UNUSED(maxlen);

    return 0;
}

qint64 PDFSizeCounterIODevice::writeData(const char* data, qint64 len)
{
    Q_UNUSED(data);

    m_fileSize += len;
    return len;
}

qint64 PDFDocumentWriter::getDocumentFileSize(const PDFDocument* document)
{
    PDFSizeCounterIODevice device(nullptr);
    PDFDocumentWriter writer(nullptr);

    device.open(QIODevice::WriteOnly);

    if (writer.write(&device, document))
    {
        device.close();
        return device.pos();
    }

    device.close();
    return -1;
}

qint64 PDFDocumentWriter::getObjectSize(const PDFDocument* document, PDFObjectReference reference)
{
    const PDFObject& object = document->getObjectByReference(reference);

    if (object.isNull())
    {
        return 0;
    }

    PDFSizeCounterIODevice device(nullptr);

    device.open(QIODevice::WriteOnly);

    PDFWriteObjectVisitor visitor(&device);
    writeObjectHeader(&device, reference);
    object.accept(&visitor);
    writeObjectFooter(&device);

    device.close();
    return device.pos();
}

QByteArray PDFDocumentWriter::getRealNumberText(PDFReal value)
{
    if (std::isnan(value))
    {
        return QByteArrayLiteral("0.0");
    }

    if (std::isinf(value))
    {
        value = std::copysign(PDFReal(std::numeric_limits<float>::max()), value);
    }

    if (value == 0.0)
    {
        // Qt writes no sign of a negative zero
        return std::signbit(value) ? QByteArrayLiteral("-0.0") : QByteArrayLiteral("0.0");
    }

    QByteArray text = QByteArray::number(value, 'f', QLocale::FloatingPointShortest);
    if (!text.contains('.'))
    {
        text.append(".0");
    }

    return text;
}

QByteArray PDFDocumentWriter::getSerializedObject(const PDFObject& object)
{
    QBuffer buffer;

    if (buffer.open(QBuffer::WriteOnly))
    {
        PDFWriteObjectVisitor visitor(&buffer);
        object.accept(&visitor);

        buffer.close();
    }

    return buffer.data();
}

}   // namespace pdf
