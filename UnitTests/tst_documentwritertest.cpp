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

#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfsecurityhandler.h"

#include <QtTest>
#include <QBuffer>

using namespace pdf;

class DocumentWriterTest : public QObject
{
    Q_OBJECT

private slots:
    void objectStreamValidation();
    void streamLengthInObjectStream_data();
    void streamLengthInObjectStream();
    void incrementalUpdateOfClassicTable();
    void incrementalUpdateOfCrossReferenceStream();
    void incrementalUpdateRejectsUnreadableOriginal();
    void namesWithNumberSignRoundTrip();

private:
    static QByteArray write(const PDFDocument& document);
    static QByteArray writeIncrementalUpdate(const QByteArray& original, const PDFDocument& document);
    static PDFDocument read(const QByteArray& data);

    /// Builds a small document whose only cross-reference section is a stream,
    /// which the writer of the library never produces itself
    static QByteArray createCrossReferenceStreamDocument();
};

QByteArray DocumentWriterTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    PDFDocumentWriter(nullptr).write(&buffer, &document);
    return buffer.data();
}

QByteArray DocumentWriterTest::writeIncrementalUpdate(const QByteArray& original, const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    if (!PDFDocumentWriter(nullptr).writeIncrementalUpdate(&buffer, original, &document))
    {
        return QByteArray();
    }
    return buffer.data();
}

PDFDocument DocumentWriterTest::read(const QByteArray& data)
{
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    return reader.readFromBuffer(data);
}

QByteArray DocumentWriterTest::createCrossReferenceStreamDocument()
{
    QByteArray data("%PDF-1.5\n");
    std::vector<qsizetype> offsets = { 0 };

    auto addObject = [&](const QByteArray& object)
    {
        offsets.push_back(data.size());
        data.append(object);
    };

    addObject("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    addObject("2 0 obj\n<< /Type /Pages /Kids [ 3 0 R ] /Count 1 >>\nendobj\n");
    addObject("3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 300 400 ] >>\nendobj\n");

    // The cross-reference stream refers to itself, so its offset is the current size
    const qsizetype xrefOffset = data.size();
    offsets.push_back(xrefOffset);

    QByteArray entries;
    for (size_t i = 0; i < offsets.size(); ++i)
    {
        const quint32 offset = quint32(offsets[i]);
        entries.append(char(i == 0 ? 0 : 1));
        entries.append(char((offset >> 24) & 0xFF));
        entries.append(char((offset >> 16) & 0xFF));
        entries.append(char((offset >> 8) & 0xFF));
        entries.append(char(offset & 0xFF));
        entries.append(char(i == 0 ? 0xFF : 0));
        entries.append(char(i == 0 ? 0xFF : 0));
    }

    data.append("4 0 obj\n<< /Type /XRef /Size 5 /W [ 1 4 2 ] /Root 1 0 R /Length " + QByteArray::number(entries.size()) + " >>\nstream\n");
    data.append(entries);
    data.append("\nendstream\nendobj\n");
    data.append("startxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n");
    return data;
}


void DocumentWriterTest::objectStreamValidation()
{
    auto makeDocument = [](PDFInteger count, PDFInteger first, PDFInteger relativeOffset)
    {
        QByteArray data("%PDF-1.5\n");
        std::array<qsizetype, 7> offsets{};
        auto addObject = [&](int number, const QByteArray& body)
        {
            offsets[number] = data.size();
            data += QByteArray::number(number) + " 0 obj\n" + body + "\nendobj\n";
        };
        addObject(1, "<< /Type /Catalog /Pages 2 0 R >>");
        addObject(2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        addObject(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 400] >>");
        const QByteArray content = "4 " + QByteArray::number(relativeOffset) + " /VeryLongCompressedObjectName";
        addObject(5, "<< /Type /ObjStm /N " + QByteArray::number(count) + " /First " + QByteArray::number(first) +
                     " /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");
        offsets[6] = data.size();
        QByteArray entries;
        for (int i = 0; i < int(offsets.size()); ++i)
        {
            const quint32 offset = i == 4 ? 5 : quint32(offsets[i]);
            entries.append(char(i == 0 ? 0 : i == 4 ? 2 : 1));
            for (int shift : { 24, 16, 8, 0 })
            {
                entries.append(char((offset >> shift) & 0xFF));
            }
            entries.append(char(i == 0 ? 0xFF : 0));
            entries.append(char(i == 0 ? 0xFF : 0));
        }
        addObject(6, "<< /Type /XRef /Size 7 /W [1 4 2] /Root 1 0 R /Length " + QByteArray::number(entries.size()) +
                     " >>\nstream\n" + entries + "\nendstream");
        data += "startxref\n" + QByteArray::number(offsets[6]) + "\n%%EOF\n";
        return data;
    };

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument valid = reader.readFromBuffer(makeDocument(1, 4, 0));
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QCOMPARE(valid.getObjectByReference(PDFObjectReference(4, 0)).getString(), QByteArray("VeryLongCompressedObjectName"));

    const std::array<std::array<PDFInteger, 3>, 7> invalidHeaders = {{
        { -1, 4, 0 }, { PDF_INTEGER_MAX, 4, 0 }, { 1, -1, 0 },
        { 1, PDF_INTEGER_MAX, 0 }, { 1, 4, -1 }, { 1, 4, PDF_INTEGER_MAX }, { 2, 4, 0 }
    }};
    for (const auto& header : invalidHeaders)
    {
        PDFDocumentReader invalidReader(nullptr, nullptr, false, false);
        invalidReader.readFromBuffer(makeDocument(header[0], header[1], header[2]));
        QCOMPARE(invalidReader.getReadingResult(), PDFDocumentReader::Result::Failed);
        QVERIFY(!invalidReader.getErrorMessage().isEmpty());
    }
}

void DocumentWriterTest::streamLengthInObjectStream_data()
{
    QTest::addColumn<int>("algorithm");

    QTest::newRow("not encrypted") << int(PDFSecurityHandlerFactory::None);
    QTest::newRow("RC4") << int(PDFSecurityHandlerFactory::RC4);
    QTest::newRow("AES-128") << int(PDFSecurityHandlerFactory::AES_128);
    QTest::newRow("AES-256") << int(PDFSecurityHandlerFactory::AES_256);
}

void DocumentWriterTest::streamLengthInObjectStream()
{
    // Issue #440: Ghostscript stores the lengths of the streams in the object streams
    QFETCH(int, algorithm);

    const QByteArray content("0 0 100 100 re f");
    const QByteArray id("0123456789ABCDEF");
    const bool isEncrypted = algorithm != PDFSecurityHandlerFactory::None;

    PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = static_cast<PDFSecurityHandlerFactory::Algorithm>(algorithm);
    settings.userPassword = "user";
    settings.ownerPassword = "owner";
    settings.id = id;
    const PDFSecurityHandlerPointer securityHandler = PDFSecurityHandlerFactory::createSecurityHandler(settings);
    QVERIFY(securityHandler);

    auto encrypt = [&](const QByteArray& data, PDFObjectReference reference)
    {
        if (!isEncrypted)
        {
            return data;
        }

        PDFDictionaryBuilder dictionary;
        dictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
        const PDFObject stream = PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(data)));
        return QByteArray(*securityHandler->encryptObject(stream, reference).getStream()->getContent());
    };

    auto makeDocument = [&](const QByteArray& lengthObject)
    {
        // Object 7 is the length of the content stream 4, it is stored in the object stream 5
        constexpr int OBJECT_COUNT = 9;
        constexpr int XREF_OBJECT = 8;
        constexpr int ENCRYPT_OBJECT = 6;
        std::array<qsizetype, OBJECT_COUNT> offsets{};

        QByteArray data("%PDF-1.7\n");
        auto addObject = [&](int number, const QByteArray& body)
        {
            offsets[number] = data.size();
            data += QByteArray::number(number) + " 0 obj\n" + body + "\nendobj\n";
        };

        const QByteArray objectStreamContent = encrypt("7 0 " + lengthObject, PDFObjectReference(5, 0));
        addObject(1, "<< /Type /Catalog /Pages 2 0 R >>");
        addObject(2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        addObject(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 400] /Contents 4 0 R >>");
        addObject(4, "<< /Length 7 0 R >>\nstream\n" + encrypt(content, PDFObjectReference(4, 0)) + "\nendstream");
        addObject(5, "<< /Type /ObjStm /N 1 /First 4 /Length " + QByteArray::number(objectStreamContent.size()) +
                     " >>\nstream\n" + objectStreamContent + "\nendstream");
        addObject(ENCRYPT_OBJECT, isEncrypted ? PDFDocumentWriter::getSerializedObject(securityHandler->createEncryptionDictionaryObject()) : QByteArray("null"));

        offsets[XREF_OBJECT] = data.size();
        QByteArray entries;
        for (int i = 0; i < OBJECT_COUNT; ++i)
        {
            const bool isFree = i == 0;
            const bool isInObjectStream = i == 7;
            const quint32 value = isInObjectStream ? 5 : quint32(offsets[i]);
            entries.append(char(isFree ? 0 : isInObjectStream ? 2 : 1));
            for (int shift : { 24, 16, 8, 0 })
            {
                entries.append(char((value >> shift) & 0xFF));
            }
            entries.append(2, char(isFree ? 0xFF : 0));
        }
        addObject(XREF_OBJECT, "<< /Type /XRef /Size " + QByteArray::number(OBJECT_COUNT) + " /W [1 4 2] /Root 1 0 R" +
                               " /ID [<" + id.toHex() + "> <" + id.toHex() + ">]" + (isEncrypted ? " /Encrypt 6 0 R" : "") +
                               " /Length " + QByteArray::number(entries.size()) + " >>\nstream\n" + entries + "\nendstream");
        data += "startxref\n" + QByteArray::number(offsets[XREF_OBJECT]) + "\n%%EOF\n";
        return data;
    };

    auto getPassword = [](bool* ok) { *ok = true; return QString("user"); };
    const QByteArray length = QByteArray::number(encrypt(content, PDFObjectReference(4, 0)).size());

    for (bool permissive : { false, true })
    {
        PDFDocumentReader reader(nullptr, getPassword, permissive, false);
        const PDFDocument document = reader.readFromBuffer(makeDocument(length));
        QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));
        QVERIFY2(reader.getWarnings().isEmpty(), qPrintable(reader.getWarnings().join('\n')));
        QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));

        const PDFObject& contents = document.getObject(document.getCatalog()->getPage(0)->getContents());
        QVERIFY(contents.isStream());
        QCOMPARE(document.getDecodedStream(contents.getStream()), content);
    }

    // Invalid length in the object stream is an error, the rest of the document is read in the permissive mode
    PDFDocumentReader strictReader(nullptr, getPassword, false, false);
    strictReader.readFromBuffer(makeDocument("/NotNumber"));
    QCOMPARE(strictReader.getReadingResult(), PDFDocumentReader::Result::Failed);
    QVERIFY(!strictReader.getErrorMessage().isEmpty());

    PDFDocumentReader permissiveReader(nullptr, getPassword, true, false);
    const PDFDocument damagedDocument = permissiveReader.readFromBuffer(makeDocument("/NotNumber"));
    QCOMPARE(permissiveReader.getReadingResult(), PDFDocumentReader::Result::OK);
    QCOMPARE(permissiveReader.getWarnings().size(), 1);
    QCOMPARE(damagedDocument.getCatalog()->getPageCount(), size_t(1));
    QVERIFY(damagedDocument.getObjectByReference(PDFObjectReference(4, 0)).isNull());
}

void DocumentWriterTest::incrementalUpdateOfClassicTable()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 400));
    const PDFObjectReference removed = builder.addObject(PDFObject::createInteger(42));
    const PDFObjectReference kept = builder.addObject(PDFObject::createInteger(43));
    const QByteArray original = write(builder.build());
    QVERIFY(original.contains("xref"));

    const PDFDocument originalDocument = read(original);
    PDFDocumentBuilder update(&originalDocument);
    update.setObject(removed, PDFObject());
    const PDFObjectReference added = update.addObject(PDFObject::createInteger(44));
    update.setPageRotation(page, PageRotation::Rotate90);
    const PDFDocument updatedDocument = update.build();

    const QByteArray updated = writeIncrementalUpdate(original, updatedDocument);
    QVERIFY(!updated.isEmpty());

    // The original bytes are untouched and the update is a classic table with a link to the previous section
    QVERIFY(updated.startsWith(original));
    const QByteArray appended = updated.mid(original.size());
    QVERIFY(appended.startsWith("\r\n") || original.endsWith('\n'));
    QVERIFY(appended.contains("xref"));
    QVERIFY(appended.contains("/Prev"));
    QVERIFY(!appended.contains("/Type /XRef"));

    // Only the changed objects are written: the removed one as null, the kept one not at all
    QVERIFY(appended.contains(QByteArray::number(removed.objectNumber) + " 0 obj\r\nnull"));
    QVERIFY(!appended.contains(QByteArray::number(kept.objectNumber) + " 0 obj"));
    QVERIFY(appended.contains(QByteArray::number(added.objectNumber) + " 0 obj"));

    const PDFDocument document = read(updated);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getCatalog()->getPage(0)->getPageRotation(), PageRotation::Rotate90);
    QVERIFY(document.getObjectByReference(removed).isNull());
    QCOMPARE(document.getObjectByReference(kept).getInteger(), PDFInteger(43));
    QCOMPARE(document.getObjectByReference(added).getInteger(), PDFInteger(44));
    QCOMPARE(document.getStorage().getObjects().size(), updatedDocument.getStorage().getObjects().size());
}

void DocumentWriterTest::incrementalUpdateOfCrossReferenceStream()
{
    const QByteArray original = createCrossReferenceStreamDocument();
    const PDFDocument originalDocument = read(original);
    QCOMPARE(originalDocument.getCatalog()->getPageCount(), size_t(1));

    PDFDocumentBuilder update(&originalDocument);
    update.appendPage(QRectF(0, 0, 300, 400));
    const QByteArray updated = writeIncrementalUpdate(original, update.build());
    QVERIFY(!updated.isEmpty());

    // A document using cross-reference streams must be updated by a cross-reference stream
    QVERIFY(updated.startsWith(original));
    const QByteArray appended = updated.mid(original.size());
    QVERIFY(!appended.contains("\r\nxref"));
    QVERIFY(!appended.contains("trailer"));
    QVERIFY(appended.contains("/Type /XRef"));
    QVERIFY(appended.contains("/Prev"));

    const PDFDocument document = read(updated);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));
}

void DocumentWriterTest::incrementalUpdateRejectsUnreadableOriginal()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 300, 400));
    const PDFDocument document = builder.build();

    QVERIFY(writeIncrementalUpdate(QByteArray("this is not a document"), document).isEmpty());
    QVERIFY(writeIncrementalUpdate(QByteArray(), document).isEmpty());
}

QTEST_APPLESS_MAIN(DocumentWriterTest)

void DocumentWriterTest::namesWithNumberSignRoundTrip()
{
    // ISO 32000-2, 7.3.5: "#" in a name introduces two hexadecimal digits, so the number sign
    // itself is written as #23. A name "A#GB" written as it is makes the file unreadable (found
    // by ECMA-363 4th Edition.pdf of UnitTestsDocumentToolCorpus); a space is escaped as before.
    const QList<QByteArray> names = { "A#GB", "#", "A##", "A#20B", "A B" };

    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 100, 100));
    std::vector<pdf::PDFObjectReference> references;
    for (const QByteArray& name : names)
    {
        references.push_back(builder.addObject(pdf::PDFObject::createName(name)));
    }
    const pdf::PDFDocument document = builder.build();

    QByteArray data;
    QBuffer buffer(&data);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(bool(writer.write(&buffer, &document)));
    QVERIFY2(data.contains("/A#23GB"), "The number sign of a name is written as #23");

    const auto refusePassword = [](bool* ok)
    {
        *ok = false;
        return QString();
    };
    pdf::PDFDocumentReader reader(nullptr, refusePassword, false, false);
    const pdf::PDFDocument readDocument = reader.readFromBuffer(data);
    QVERIFY2(reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    for (int i = 0; i < names.size(); ++i)
    {
        const pdf::PDFObject& object = readDocument.getObjectByReference(references[size_t(i)]);
        QVERIFY(object.isName());
        QCOMPARE(object.getString(), names[i]);
    }
}

#include "tst_documentwritertest.moc"
