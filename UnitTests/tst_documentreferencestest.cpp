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

#include "pdfcatalog.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentpageoperations.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool.h"
#include "pdfdocumentwriter.h"
#include "pdfobjectutils.h"
#include "pdfoptimizer.h"
#include "pdfparser.h"
#include "pdfsecurityhandler.h"

#include <QBuffer>
#include <QtTest>

#include <algorithm>
#include <limits>
#include <map>
#include <vector>

#include "pdfdbgheap.h"

// References of a document, which lead nowhere or to a foreign object (SECURITY_TODO, items 70, 74, 30), and the
// objects deleted from a document, which must not stay in a file written whole (items 122, 131). The files are
// written by the test, so every number in them is known; an output is searched with every stream decoded.

using namespace pdf;

/// A file of numbered objects: some of them in an object stream, a cross-reference stream (ISO 32000-2, 7.5.7 and
/// 7.5.8), or a damaged file, whose objects are found only in its bytes
class ReferencesTestFile
{
public:
    static constexpr const char* PASSWORD = "user";

    /// An object by its text (a dictionary, an array, a stream by stream())
    void set(int number, const QByteArray& text) { m_objects[number] = text; }

    /// An object in the object stream; the same number can be also an object of its own (an old copy)
    void setInObjectStream(int number, const QByteArray& text) { m_streamObjects[number] = text; }

    void setTrailerEntries(const QByteArray& entries) { m_trailerEntries = entries; }

    /// The file is encrypted (AES-256, the password PASSWORD)
    void setEncrypted() { m_isEncrypted = true; }

    /// The start of the cross-reference section is wrong: only the permissive reading opens the file
    void setDamaged() { m_isDamaged = true; }

    static QByteArray stream(const QByteArray& content, const QByteArray& entries = QByteArray())
    {
        return "<< /Length " + QByteArray::number(content.size()) + " " + entries + " >>\nstream\n" + content + "\nendstream";
    }

    int getObjectStreamNumber() const
    {
        int number = 0;
        for (const std::map<int, QByteArray>* objects : { &m_objects, &m_streamObjects })
        {
            number = qMax(number, !objects->empty() ? objects->rbegin()->first : 0);
        }
        return number + 1;
    }

    QByteArray write() const
    {
        const int objectStreamNumber = getObjectStreamNumber();
        const int encryptNumber = objectStreamNumber + 1;
        const int crossReferenceNumber = objectStreamNumber + 2;

        const QByteArray id("0123456789ABCDEF");
        PDFSecurityHandlerPointer handler;
        if (m_isEncrypted)
        {
            PDFSecurityHandlerFactory::SecuritySettings settings;
            settings.algorithm = PDFSecurityHandlerFactory::AES_256;
            settings.userPassword = PASSWORD;
            settings.ownerPassword = "owner";
            settings.id = id;
            handler = PDFSecurityHandlerFactory::createSecurityHandler(settings);
        }

        std::map<int, QByteArray> objects = m_objects;
        if (!m_streamObjects.empty())
        {
            QByteArray pairs;
            QByteArray content;
            for (const auto& [number, text] : m_streamObjects)
            {
                pairs += QByteArray::number(number) + " " + QByteArray::number(content.size()) + " ";
                content += text + "\n";
            }
            objects[objectStreamNumber] = stream(pairs + content, "/Type /ObjStm /N " + QByteArray::number(int(m_streamObjects.size())) + " /First " + QByteArray::number(pairs.size()));
        }

        QByteArray data("%PDF-1.7\n");
        std::vector<qint64> offsets(size_t(crossReferenceNumber) + 1, -1);
        for (const auto& [number, text] : objects)
        {
            offsets[size_t(number)] = data.size();
            const QByteArray written = handler ? PDFDocumentWriter::getSerializedObject(handler->encryptObject(parse(text), PDFObjectReference(number, 0))) : text;
            data += QByteArray::number(number) + " 0 obj\n" + written + "\nendobj\n";
        }

        QByteArray trailer = "/Root 1 0 R " + m_trailerEntries;
        if (handler)
        {
            offsets[size_t(encryptNumber)] = data.size();
            data += QByteArray::number(encryptNumber) + " 0 obj\n" + PDFDocumentWriter::getSerializedObject(handler->createEncryptionDictionaryObject()) + "\nendobj\n";
            trailer += " /Encrypt " + QByteArray::number(encryptNumber) + " 0 R /ID [<" + id.toHex() + "> <" + id.toHex() + ">]";
        }
        if (m_isDamaged)
        {
            return data + "trailer\n<< " + trailer + " >>\nstartxref\n999999\n%%EOF\n";
        }

        offsets[size_t(crossReferenceNumber)] = data.size();
        QByteArray rows;
        for (int i = 0; i <= crossReferenceNumber; ++i)
        {
            const auto it = m_streamObjects.find(i);
            const bool isInObjectStream = it != m_streamObjects.cend() && !m_objects.count(i);
            const bool isUsed = offsets[size_t(i)] >= 0;
            const quint32 second = isInObjectStream ? quint32(objectStreamNumber) : (isUsed ? quint32(offsets[size_t(i)]) : 0);
            const int third = isInObjectStream ? int(std::distance(m_streamObjects.cbegin(), it)) : (isUsed ? 0 : 0xFFFF);
            rows.append(char(isInObjectStream ? 2 : (isUsed ? 1 : 0)));
            for (int shift = 24; shift >= 0; shift -= 8)
            {
                rows.append(char((second >> shift) & 0xFF));
            }
            rows.append(char((third >> 8) & 0xFF));
            rows.append(char(third & 0xFF));
        }
        const QByteArray entries = "/Type /XRef /Size " + QByteArray::number(crossReferenceNumber + 1) + " /W [1 4 2] " + trailer;
        data += QByteArray::number(crossReferenceNumber) + " 0 obj\n" + stream(rows, entries) + "\nendobj\n";
        return data + "startxref\n" + QByteArray::number(offsets[size_t(crossReferenceNumber)]) + "\n%%EOF\n";
    }

    static PDFObject parse(const QByteArray& text)
    {
        PDFParsingContext context([](PDFParsingContext*, PDFObjectReference) { return PDFObject(); });
        PDFParser parser(text, &context, PDFParser::AllowStreams);
        return parser.getObject();
    }

private:
    std::map<int, QByteArray> m_objects;
    std::map<int, QByteArray> m_streamObjects;
    QByteArray m_trailerEntries;
    bool m_isEncrypted = false;
    bool m_isDamaged = false;
};

class DocumentReferencesTest : public QObject
{
    Q_OBJECT

private slots:
    void setObjectOfForeignReference_data();
    void setObjectOfForeignReference();
    void documentInformation_data();
    void documentInformation();
    void metadataOfForeignReference_data();
    void metadataOfForeignReference();
    void parentTreeOfMissingReference();
    void newObjectsAvoidDanglingReferences_data();
    void newObjectsAvoidDanglingReferences();
    void shrinkedStorageAvoidsDanglingReferences();
    void removedAnnotationKeepsForeignPopup_data();
    void removedAnnotationKeepsForeignPopup();
    void removedAnnotationOfDirectItems();
    void removedAnnotationOfWrongType_data();
    void removedAnnotationOfWrongType();
    void deletedCommentIsNotWritten_data();
    void deletedCommentIsNotWritten();
    void deletedCommentIsNotWrittenAfterShrinking();
    void removedPageIsNotWritten_data();
    void removedPageIsNotWritten();
    void damagedFileKeepsUnreadObjects_data();
    void damagedFileKeepsUnreadObjects();
    void unfoundObjectKeepsObjectStream();
    void incrementalUpdateBringsNothingBack();
    void incrementalUpdateOfDeletedComment();

private:
    static PDFDocument read(const QByteArray& data, bool permissive = false, PDFDocumentReader::Result* result = nullptr);
    static QByteArray write(const PDFDocument& document);

    /// Everything, what is in the bytes of the file: its text and all its streams decoded
    static QByteArray getUnpacked(const QByteArray& data);

    /// The objects 1 to 4: the catalog, the page tree, a page, its content; the comment 5 with its popup 6
    /// and its appearance 8, the comment 7 with its appearance 9, both appearances use the form 10
    static ReferencesTestFile createFileWithComments(bool isInObjectStream);

    /// The numbers of the objects in the bytes
    static std::vector<int> getObjectNumbers(const QByteArray& data);
};

PDFDocument DocumentReferencesTest::read(const QByteArray& data, bool permissive, PDFDocumentReader::Result* result)
{
    bool isAsked = false;
    auto getPassword = [&isAsked](bool* ok)
    {
        *ok = !isAsked;
        isAsked = true;
        return QString(ReferencesTestFile::PASSWORD);
    };
    PDFDocumentReader reader(nullptr, getPassword, permissive, false);
    PDFDocument document = reader.readFromBuffer(data);
    if (result)
    {
        *result = reader.getReadingResult();
    }
    else if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        qWarning() << "The document cannot be read:" << reader.getErrorMessage();
    }
    return document;
}

QByteArray DocumentReferencesTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    const PDFOperationResult result = PDFDocumentWriter(nullptr).write(&buffer, &document);
    return result ? buffer.data() : QByteArray();
}

QByteArray DocumentReferencesTest::getUnpacked(const QByteArray& data)
{
    QByteArray unpacked = data;
    const PDFDocument document = read(data);
    for (const PDFObjectStorage::Entry& entry : document.getStorage().getObjects())
    {
        unpacked += PDFDocumentWriter::getSerializedObject(entry.object);
        if (entry.object.isStream())
        {
            unpacked += document.getDecodedStream(entry.object.getStream());
        }
    }
    return unpacked;
}

ReferencesTestFile DocumentReferencesTest::createFileWithComments(bool isInObjectStream)
{
    ReferencesTestFile file;
    const std::map<int, QByteArray> objects = {
        { 1, "<< /Type /Catalog /Pages 2 0 R >>" },
        { 2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>" },
        { 3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R /Annots [5 0 R 6 0 R 7 0 R] >>" },
        { 5, "<< /Type /Annot /Subtype /FreeText /Rect [0 0 50 50] /Contents (DELETED-COMMENT) /P 3 0 R /Popup 6 0 R /AP << /N 8 0 R >> >>" },
        { 6, "<< /Type /Annot /Subtype /Popup /Rect [0 0 50 50] /Contents (DELETED-POPUP) /Parent 5 0 R >>" },
        { 7, "<< /Type /Annot /Subtype /FreeText /Rect [0 0 50 50] /Contents (KEPT-COMMENT) /P 3 0 R /AP << /N 9 0 R >> >>" }
    };
    for (const auto& [number, text] : objects)
    {
        if (isInObjectStream)
        {
            file.setInObjectStream(number, text);
        }
        else
        {
            file.set(number, text);
        }
    }

    const QByteArray form = "/Type /XObject /Subtype /Form /BBox [0 0 50 50]";
    file.set(4, ReferencesTestFile::stream("(PAGE-CONTENT) Tj"));
    file.set(8, ReferencesTestFile::stream("(DELETED-APPEARANCE) Tj", form + " /Resources << /XObject << /S 10 0 R >> >>"));
    file.set(9, ReferencesTestFile::stream("(KEPT-APPEARANCE) Tj", form + " /Resources << /XObject << /S 10 0 R >> >>"));
    file.set(10, ReferencesTestFile::stream("(SHARED-FORM) Tj", form));
    return file;
}

std::vector<int> DocumentReferencesTest::getObjectNumbers(const QByteArray& data)
{
    std::vector<int> numbers;
    static const QRegularExpression expression(QStringLiteral("(?:^|[\\r\\n])(\\d+) \\d+ obj"));
    QRegularExpressionMatchIterator it = expression.globalMatch(QString::fromLatin1(data));
    while (it.hasNext())
    {
        numbers.push_back(it.next().captured(1).toInt());
    }
    return numbers;
}

void DocumentReferencesTest::setObjectOfForeignReference_data()
{
    QTest::addColumn<PDFInteger>("objectNumber");
    QTest::addColumn<PDFInteger>("generation");
    QTest::addColumn<bool>("isSet");

    QTest::newRow("object") << PDFInteger(1) << PDFInteger(0) << true;
    QTest::newRow("last-object") << PDFInteger(3) << PDFInteger(0) << true;
    QTest::newRow("empty-entry") << PDFInteger(2) << PDFInteger(0) << true;

    // A free entry has no object, which another generation would mean (7.5.4)
    QTest::newRow("empty-entry-other-generation") << PDFInteger(2) << PDFInteger(5) << true;
    QTest::newRow("other-generation") << PDFInteger(1) << PDFInteger(1) << false;

    // 7.5.4: the entry 0 is the head of the list of the free entries
    QTest::newRow("zero") << PDFInteger(0) << PDFInteger(0) << false;
    QTest::newRow("behind-the-end") << PDFInteger(4) << PDFInteger(0) << false;
    QTest::newRow("far") << PDFInteger(500000) << PDFInteger(0) << false;
    QTest::newRow("largest") << std::numeric_limits<PDFInteger>::max() << PDFInteger(0) << false;
    QTest::newRow("negative") << PDFInteger(-1) << PDFInteger(0) << false;
}

void DocumentReferencesTest::setObjectOfForeignReference()
{
    QFETCH(PDFInteger, objectNumber);
    QFETCH(PDFInteger, generation);
    QFETCH(bool, isSet);

    PDFObjectStorage storage;
    storage.addObject(PDFObject());
    storage.addObject(PDFObject::createInteger(1));
    storage.addObject(PDFObject());
    storage.addObject(PDFObject::createInteger(3));
    const PDFObjectStorage original = storage;

    const PDFObjectReference reference(objectNumber, generation);
    QCOMPARE(storage.setObject(reference, PDFObject::createInteger(42)), isSet);
    QCOMPARE(storage.getObjects().size(), original.getObjects().size());
    if (isSet)
    {
        QCOMPARE(storage.getObjectByReference(reference).getInteger(), PDFInteger(42));
    }
    else
    {
        QVERIFY(storage == original);
    }
}

void DocumentReferencesTest::documentInformation_data()
{
    QTest::addColumn<QByteArray>("information");
    QTest::addColumn<QString>("title");
    QTest::addColumn<bool>("isObjectKept");

    // The objects of the file are 1 to 10, the object 11 is the information
    QTest::newRow("object") << QByteArray("/Info 11 0 R") << QStringLiteral("TITLE") << true;
    QTest::newRow("none") << QByteArray() << QString() << false;
    QTest::newRow("far") << QByteArray("/Info 500000 0 R") << QString() << false;

    // The number of the first new object of the document (the cross-reference stream is the object 14)
    QTest::newRow("next-number") << QByteArray("/Info 15 0 R") << QString() << false;
    QTest::newRow("free-entry") << QByteArray("/Info 13 0 R") << QString() << false;
    QTest::newRow("page-of-other-generation") << QByteArray("/Info 3 7 R") << QString() << false;
    QTest::newRow("stream-of-the-page") << QByteArray("/Info 4 0 R") << QString() << false;

    // Table 15 asks for a reference, the reader takes a direct dictionary: nothing of it is lost
    QTest::newRow("direct") << QByteArray("/Info << /Title (TITLE) >>") << QStringLiteral("TITLE") << false;
}

void DocumentReferencesTest::documentInformation()
{
    QFETCH(QByteArray, information);
    QFETCH(QString, title);
    QFETCH(bool, isObjectKept);

    ReferencesTestFile file = createFileWithComments(false);
    file.set(11, "<< /Title (TITLE) >>");
    file.setTrailerEntries(information);
    const PDFDocument document = read(file.write());
    QCOMPARE(document.getStorage().getObjects().size(), size_t(15));
    QCOMPARE(document.getInfo()->title, title);

    // Every edit ends by build: it writes /ModDate and /Producer into the information
    const PDFDocument built = PDFDocumentBuilder(&document).build();
    const PDFObject& reference = built.getTrailerDictionary()->get("Info");
    QVERIFY(reference.isReference());
    QCOMPARE(reference.getReference() == PDFObjectReference(11, 0), isObjectKept);
    QVERIFY(built.getObject(reference).isDictionary());
    QVERIFY(built.getStorage().getObjects().size() <= size_t(17));

    // The objects of the document are as they were
    for (int number = 1; number <= 10; ++number)
    {
        const PDFObjectReference object(number, 0);
        QCOMPARE(built.getObjectByReference(object), document.getObjectByReference(object));
    }

    const PDFDocument reopened = read(write(built));
    QCOMPARE(reopened.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(reopened.getInfo()->title, title);
    QVERIFY(!reopened.getInfo()->producer.isEmpty());
    QVERIFY(reopened.getInfo()->modifiedDate.isValid());

    // The next edit finds it
    const PDFDocument second = PDFDocumentBuilder(&reopened).build();
    QCOMPARE(second.getTrailerDictionary()->get("Info"), reopened.getTrailerDictionary()->get("Info"));
}

void DocumentReferencesTest::metadataOfForeignReference_data()
{
    QTest::addColumn<QByteArray>("metadata");

    QTest::newRow("stream") << QByteArray("11 0 R");
    QTest::newRow("far") << QByteArray("500000 0 R");
    QTest::newRow("next-number") << QByteArray("15 0 R");
    QTest::newRow("page") << QByteArray("3 0 R");
    QTest::newRow("page-of-other-generation") << QByteArray("3 7 R");
}

void DocumentReferencesTest::metadataOfForeignReference()
{
    QFETCH(QByteArray, metadata);

    ReferencesTestFile file = createFileWithComments(false);
    file.set(1, "<< /Type /Catalog /Pages 2 0 R /Metadata " + metadata + " >>");
    file.set(11, ReferencesTestFile::stream("OLD-XMP", "/Type /Metadata /Subtype /XML"));
    const PDFDocument document = read(file.write());

    PDFDocumentBuilder builder(&document);
    builder.setCatalogMetadata("NEW-XMP");
    const PDFDocument reopened = read(write(builder.build()));

    QCOMPARE(reopened.getCatalog()->getPageCount(), size_t(1));
    const PDFDictionary* catalog = reopened.getDictionaryFromObject(reopened.getTrailerDictionary()->get("Root"));
    const PDFObject& stream = reopened.getObject(catalog->get("Metadata"));
    QVERIFY(stream.isStream());
    QCOMPARE(reopened.getDecodedStream(stream.getStream()), QByteArray("NEW-XMP"));

    // The metadata have one stream only, when the document had one
    QCOMPARE(catalog->get("Metadata").getReference() == PDFObjectReference(11, 0), metadata == "11 0 R");
}

void DocumentReferencesTest::parentTreeOfMissingReference()
{
    // /ParentTree leads nowhere: the new element of a tagged document gets a tree, to which the root leads
    ReferencesTestFile file = createFileWithComments(false);
    file.set(1, "<< /Type /Catalog /Pages 2 0 R /StructTreeRoot 11 0 R /MarkInfo << /Marked true >> >>");
    file.set(11, "<< /Type /StructTreeRoot /K 12 0 R /ParentTree 900 0 R >>");
    file.set(12, "<< /Type /StructElem /S /Document /P 11 0 R >>");
    const PDFDocument document = read(file.write());

    PDFDocumentBuilder builder(&document);
    builder.addObjectStructureElement(PDFObjectReference(7, 0), PDFObjectReference(3, 0), "Annot");
    const PDFDocument reopened = read(write(builder.build()));
    const PDFDictionary* root = reopened.getDictionaryFromObject(PDFObject::createReference(PDFObjectReference(11, 0)));
    QVERIFY(root);
    const PDFDictionary* parentTree = reopened.getDictionaryFromObject(root->get("ParentTree"));
    QVERIFY(parentTree);
    QCOMPARE(reopened.getObject(parentTree->get("Nums")).getArray()->getCount(), size_t(2));
}

void DocumentReferencesTest::newObjectsAvoidDanglingReferences_data()
{
    QTest::addColumn<bool>("isDamaged");
    QTest::newRow("file") << false;
    QTest::newRow("damaged-file") << true;
}

void DocumentReferencesTest::newObjectsAvoidDanglingReferences()
{
    QFETCH(bool, isDamaged);

    // ISO 32000-2, 7.3.10: a reference to an undefined object is the null object. The numbers follow the last
    // object of the file; the largest one must not make the document large.
    ReferencesTestFile file = createFileWithComments(false);
    if (isDamaged)
    {
        file.setDamaged();
    }
    const int size = isDamaged ? 12 : 15;
    const std::vector<PDFInteger> dangling = { size, size + 1, size + 3, 2000000000 };
    QByteArray array;
    for (const PDFInteger number : dangling)
    {
        array += " " + QByteArray::number(number) + " 0 R";
    }
    file.set(11, "<< /Dangling [" + array + " ] >>");

    PDFDocument document = read(file.write(), isDamaged);
    QCOMPARE(document.getStorage().getObjects().size(), size_t(size));

    // Two edits, each has a builder of its own; the second one continues in a written document
    std::vector<PDFObjectReference> added;
    for (int i = 0; i < 2; ++i)
    {
        PDFDocumentBuilder builder(&document);
        added.push_back(builder.addObject(ReferencesTestFile::parse("<< /New " + QByteArray::number(i) + " >>")));
        document = builder.build();
        for (const PDFInteger number : dangling)
        {
            QVERIFY(document.getObjectByReference(PDFObjectReference(number, 0)).isNull());
        }
        document = read(write(document));
    }

    for (int i = 0; i < 2; ++i)
    {
        const PDFDictionary* dictionary = document.getDictionaryFromObject(PDFObject::createReference(added[size_t(i)]));
        QVERIFY(dictionary);
        QCOMPARE(dictionary->get("New").getInteger(), PDFInteger(i));
    }
    for (const PDFInteger number : dangling)
    {
        QVERIFY(document.getObjectByReference(PDFObjectReference(number, 0)).isNull());
    }

    // Two objects, the information and three numbers, which stay empty
    QCOMPARE(document.getStorage().getObjects().size(), size_t(size + 6));
}

void DocumentReferencesTest::shrinkedStorageAvoidsDanglingReferences()
{
    // The entry 20 is empty and the object 11 names it; the object list is shortened below it, then
    // new objects reach the number
    ReferencesTestFile file = createFileWithComments(false);
    file.set(11, "<< /Dangling [ 20 0 R ] >>");
    file.set(30, "null");
    PDFDocument document = read(file.write());
    QCOMPARE(document.getStorage().getObjects().size(), size_t(34));

    PDFObjectStorage storage = document.getStorage();
    PDFObjectUtils::removeFileStructureObjects(storage);
    document = PDFDocument(std::move(storage), PDFVersion(1, 7), QByteArray());

    PDFOptimizer optimizer(PDFOptimizer::ShrinkObjectStorage, nullptr);
    optimizer.setDocument(&document);
    optimizer.optimize();
    document = optimizer.takeOptimizedDocument();
    QVERIFY(document.getStorage().getObjects().size() <= size_t(13));

    PDFDocumentBuilder builder(&document);
    for (int i = 0; i < 15; ++i)
    {
        builder.addObject(PDFObject::createInteger(i));
    }
    QVERIFY(builder.getStorage()->getObjects().size() > size_t(21));
    QVERIFY(builder.getObjectByReference(PDFObjectReference(20, 0)).isNull());
}

void DocumentReferencesTest::removedAnnotationKeepsForeignPopup_data()
{
    QTest::addColumn<QByteArray>("popup");
    QTest::addColumn<bool>("isRemoved");

    QTest::newRow("own") << QByteArray("6 0 R") << true;
    QTest::newRow("own-without-parent") << QByteArray("11 0 R") << true;
    QTest::newRow("catalog") << QByteArray("1 0 R") << false;
    QTest::newRow("pages") << QByteArray("2 0 R") << false;
    QTest::newRow("page") << QByteArray("3 0 R") << false;
    QTest::newRow("content") << QByteArray("4 0 R") << false;
    QTest::newRow("comment") << QByteArray("7 0 R") << false;
    QTest::newRow("popup-of-other-comment") << QByteArray("12 0 R") << false;
    QTest::newRow("page-called-popup") << QByteArray("13 0 R") << false;
    QTest::newRow("far") << QByteArray("99999999 0 R") << false;
    QTest::newRow("other-generation") << QByteArray("7 3 R") << false;
}

void DocumentReferencesTest::removedAnnotationKeepsForeignPopup()
{
    QFETCH(QByteArray, popup);
    QFETCH(bool, isRemoved);

    ReferencesTestFile file = createFileWithComments(false);
    file.set(2, "<< /Type /Pages /Kids [3 0 R 13 0 R] /Count 2 >>");
    file.set(5, "<< /Type /Annot /Subtype /Text /Rect [0 0 50 50] /Contents (DELETED-COMMENT) /Popup " + popup + " >>");
    file.set(11, "<< /Subtype /Popup /Rect [0 0 50 50] >>");
    file.set(12, "<< /Type /Annot /Subtype /Popup /Rect [0 0 50 50] /Parent 7 0 R >>");
    file.set(13, "<< /Type /Page /Subtype /Popup /MediaBox [0 0 200 200] >>");
    const PDFDocument document = read(file.write());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));

    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    const PDFDocument built = builder.build();

    const PDFObjectReference popupReference = ReferencesTestFile::parse(popup).isReference() ? ReferencesTestFile::parse(popup).getReference() : PDFObjectReference();
    for (int number = 1; number <= 13; ++number)
    {
        const PDFObjectReference reference(number, 0);
        const bool isObjectRemoved = number == 5 || (isRemoved && reference == popupReference);
        QCOMPARE(built.getObjectByReference(reference).isNull(), isObjectRemoved);
    }

    const PDFDocument reopened = read(write(built));
    QCOMPARE(reopened.getCatalog()->getPageCount(), size_t(2));
    const std::vector<PDFObjectReference>& annotations = reopened.getCatalog()->getPage(0)->getAnnotations();
    QVERIFY(std::find(annotations.cbegin(), annotations.cend(), PDFObjectReference(5, 0)) == annotations.cend());
    QVERIFY(std::find(annotations.cbegin(), annotations.cend(), PDFObjectReference(7, 0)) != annotations.cend());
}

void DocumentReferencesTest::removedAnnotationOfDirectItems()
{
    // Table 31: /Annots is an array of annotation dictionaries, an item of a real file can be direct.
    // The reply (12.5.6.2, /IRT) and its popup go with the annotation, also a direct reply.
    ReferencesTestFile file = createFileWithComments(false);
    file.set(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Annots 11 0 R >>");
    file.set(11, "[ << /Type /Annot /Subtype /Link /Rect [0 0 9 9] /Contents (DIRECT) >> 5 0 R 6 0 R 7 0 R 12 0 R "
                 "<< /Type /Annot /Subtype /Text /Rect [0 0 9 9] /Contents (DIRECT-REPLY) /IRT 12 0 R /Popup 13 0 R /AP << /N 14 0 R >> >> ]");
    file.set(12, "<< /Type /Annot /Subtype /Text /Rect [0 0 9 9] /Contents (REPLY) /IRT 5 0 R >>");
    file.set(13, "<< /Type /Annot /Subtype /Popup /Rect [0 0 9 9] >>");
    file.set(14, ReferencesTestFile::stream("(DIRECT-REPLY-APPEARANCE) Tj", "/Type /XObject /Subtype /Form /BBox [0 0 9 9]"));
    const PDFDocument document = read(file.write());

    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    const QByteArray data = write(builder.build());
    const PDFDocument reopened = read(data);

    // The reply is gone with everything, what only it used, and its text, which was in the old array
    QVERIFY(!getUnpacked(data).contains("DIRECT-REPLY"));
    for (const int number : { 5, 6, 12, 13, 14 })
    {
        QVERIFY(reopened.getObjectByReference(PDFObjectReference(number, 0)).isNull());
    }
    const PDFDictionary* page = reopened.getDictionaryFromObject(PDFObject::createReference(PDFObjectReference(3, 0)));
    const PDFObject& annotations = reopened.getObject(page->get("Annots"));
    QVERIFY(annotations.isArray());
    QCOMPARE(annotations.getArray()->getCount(), size_t(2));
    QCOMPARE(reopened.getDictionaryFromObject(annotations.getArray()->getItem(0))->get("Contents").getString(), QByteArray("DIRECT"));
    QCOMPARE(annotations.getArray()->getItem(1).getReference(), PDFObjectReference(7, 0));
}

void DocumentReferencesTest::removedAnnotationOfWrongType_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<bool>("isRemoved");

    // Table 166: /Type is Annot, if present. A viewer shows the annotation by its /Subtype whatever /Type is.
    QTest::newRow("annot") << QByteArray("/Annot") << true;
    QTest::newRow("misspelled") << QByteArray("/Annotation") << true;
    QTest::newRow("no-name") << QByteArray("(Annot)") << true;

    // The nodes of the page tree and the catalog are never removed as an annotation (item 30)
    QTest::newRow("page") << QByteArray("/Page") << false;
    QTest::newRow("pages") << QByteArray("/Pages") << false;
    QTest::newRow("catalog") << QByteArray("/Catalog") << false;
}

void DocumentReferencesTest::removedAnnotationOfWrongType()
{
    QFETCH(QByteArray, type);
    QFETCH(bool, isRemoved);

    ReferencesTestFile file = createFileWithComments(false);
    file.set(5, "<< /Type " + type + " /Subtype /FreeText /Rect [0 0 50 50] /Contents (DELETED-COMMENT) /P 3 0 R /Popup 6 0 R /AP << /N 8 0 R >> >>");
    const PDFDocument document = read(file.write());

    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    const PDFDocument built = builder.build();
    QCOMPARE(built.getObjectByReference(PDFObjectReference(5, 0)).isNull(), isRemoved);

    // The page does not list it in any case
    const QByteArray data = write(built);
    const PDFDocument reopened = read(data);
    const std::vector<PDFObjectReference>& annotations = reopened.getCatalog()->getPage(0)->getAnnotations();
    QVERIFY(std::find(annotations.cbegin(), annotations.cend(), PDFObjectReference(5, 0)) == annotations.cend());
    QCOMPARE(getUnpacked(data).contains("DELETED"), !isRemoved);
}

void DocumentReferencesTest::deletedCommentIsNotWritten_data()
{
    QTest::addColumn<bool>("isInObjectStream");
    QTest::addColumn<bool>("isEncrypted");
    QTest::addColumn<bool>("isDamaged");
    QTest::addColumn<QByteArray>("unrelated");

    // The catalog lies in the object stream too; the object 11 names an object, which the file never had, or the deleted comment
    QTest::newRow("objects") << false << false << false << QByteArray();
    QTest::newRow("object-stream") << true << false << false << QByteArray();
    QTest::newRow("object-stream-dangling-reference") << true << false << false << QByteArray("900 0 R");
    QTest::newRow("object-stream-reference-to-comment") << true << false << false << QByteArray("5 0 R");
    QTest::newRow("encrypted") << true << true << false << QByteArray();
    QTest::newRow("encrypted-dangling-reference") << true << true << false << QByteArray("900 0 R");

    // The objects of a damaged file are read of its bytes: here all of them, the object stream has old copies
    QTest::newRow("damaged") << false << false << true << QByteArray("900 0 R");
    QTest::newRow("damaged-reference-to-comment") << false << false << true << QByteArray("5 0 R");
    QTest::newRow("damaged-encrypted") << false << true << true << QByteArray("5 0 R");
}

void DocumentReferencesTest::deletedCommentIsNotWritten()
{
    QFETCH(bool, isInObjectStream);
    QFETCH(bool, isEncrypted);
    QFETCH(bool, isDamaged);
    QFETCH(QByteArray, unrelated);

    ReferencesTestFile file = createFileWithComments(isInObjectStream);
    if (!unrelated.isEmpty())
    {
        file.set(11, "<< /Unrelated " + unrelated + " >>");
    }
    if (isEncrypted)
    {
        file.setEncrypted();
    }
    if (isDamaged)
    {
        file.setInObjectStream(5, "<< /Type /Annot /Subtype /FreeText /Contents (DELETED-OLD-COPY) >>");
        file.setInObjectStream(7, "<< /Type /Annot /Subtype /FreeText /Contents (KEPT-OLD-COPY) >>");
        file.setDamaged();
    }

    const PDFDocument document = read(file.write(), isDamaged);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QVERIFY(document.getObjectByReference(PDFObjectReference(5, 0)).isDictionary());

    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    const PDFDocument built = builder.build();

    // Save As and every tool write whole by the writer; the tools, which write a new file, make their document before
    const PDFDocument wholeFile = PDFDocumentTool::createWholeFileDocument(PDFObjectStorage(built.getStorage()), &document);
    for (const PDFDocument* writtenDocument : { &built, &wholeFile })
    {
        const QByteArray data = write(*writtenDocument);
        const QByteArray unpacked = getUnpacked(data);
        QVERIFY(!unpacked.contains("DELETED"));
        QVERIFY(!unpacked.contains("/ObjStm"));
        QVERIFY(!unpacked.contains("/Type /XRef"));
        for (const char* kept : { "KEPT-COMMENT", "KEPT-APPEARANCE", "SHARED-FORM", "PAGE-CONTENT" })
        {
            QVERIFY2(unpacked.contains(kept), kept);
        }

        const PDFDocument reopened = read(data);
        QCOMPARE(reopened.getStorage().getSecurityHandler()->getMode() != EncryptionMode::None, isEncrypted);
        QCOMPARE(reopened.getCatalog()->getPageCount(), size_t(1));
        QCOMPARE(reopened.getCatalog()->getPage(0)->getAnnotations(), std::vector<PDFObjectReference>({ PDFObjectReference(7, 0) }));
        QCOMPARE(reopened.getObjectByReference(PDFObjectReference(7, 0)), built.getObjectByReference(PDFObjectReference(7, 0)));
    }
}

void DocumentReferencesTest::deletedCommentIsNotWrittenAfterShrinking()
{
    // The appearance of the deleted comment is the last object of the list: Optimize Structure with the only step
    // "Shrink object storage" gives it the number of an empty entry
    ReferencesTestFile file = createFileWithComments(false);
    file.set(5, "<< /Type /Annot /Subtype /FreeText /Rect [0 0 50 50] /Contents (DELETED-COMMENT) /P 3 0 R /Popup 6 0 R /AP << /N 20 0 R >> >>");
    file.set(8, "null");
    file.set(20, ReferencesTestFile::stream("(DELETED-APPEARANCE) Tj", "/Type /XObject /Subtype /Form /BBox [0 0 50 50]"));
    const PDFDocument document = read(file.write());

    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    const PDFDocument built = builder.build();

    PDFOptimizer optimizer(PDFOptimizer::ShrinkObjectStorage, nullptr);
    optimizer.setDocument(&built);
    optimizer.optimize();
    const PDFDocument shrinked = optimizer.takeOptimizedDocument();
    QVERIFY(shrinked.getStorage().getObjects().size() < size_t(20));

    const QByteArray data = write(shrinked);
    const QByteArray unpacked = getUnpacked(data);
    QVERIFY(!unpacked.contains("DELETED"));
    for (const char* kept : { "KEPT-COMMENT", "KEPT-APPEARANCE", "SHARED-FORM", "PAGE-CONTENT" })
    {
        QVERIFY2(unpacked.contains(kept), kept);
    }
    QCOMPARE(read(data).getCatalog()->getPageCount(), size_t(1));
}

void DocumentReferencesTest::removedPageIsNotWritten_data()
{
    QTest::addColumn<bool>("isDangling");
    QTest::newRow("object-stream") << false;
    QTest::newRow("dangling-reference") << true;
}

void DocumentReferencesTest::removedPageIsNotWritten()
{
    QFETCH(bool, isDangling);

    // The second page with a comment and with the only widget of a filled text field (12.7.5.3)
    ReferencesTestFile file = createFileWithComments(true);
    file.setInObjectStream(1, "<< /Type /Catalog /Pages 2 0 R /AcroForm 11 0 R >>");
    file.setInObjectStream(2, "<< /Type /Pages /Kids [3 0 R 12 0 R] /Count 2 >>");
    file.setInObjectStream(11, "<< /Fields [14 0 R] >>");
    file.setInObjectStream(12, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Annots [13 0 R 14 0 R] >>");
    file.setInObjectStream(13, "<< /Type /Annot /Subtype /Text /Rect [0 0 9 9] /Contents (REMOVED-COMMENT) >>");
    file.setInObjectStream(14, "<< /Type /Annot /Subtype /Widget /Rect [0 0 9 9] /FT /Tx /T (REMOVED-FIELD) /V (REMOVED-VALUE) /P 12 0 R >>");
    if (isDangling)
    {
        file.setInObjectStream(15, "<< /Unrelated 900 0 R >>");
    }
    const PDFDocument document = read(file.write());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));

    const PDFDocument removed = PDFDocumentPageOperations::removePages(&document, { 1 }, nullptr, nullptr);
    const QByteArray data = write(removed);
    const QByteArray unpacked = getUnpacked(data);
    QVERIFY(!unpacked.contains("REMOVED"));
    QVERIFY(unpacked.contains("KEPT-COMMENT"));
    QCOMPARE(read(data).getCatalog()->getPageCount(), size_t(1));
}

void DocumentReferencesTest::damagedFileKeepsUnreadObjects_data()
{
    QTest::addColumn<bool>("isCommentDeleted");
    QTest::newRow("unchanged") << false;
    QTest::newRow("comment-deleted") << true;
}

void DocumentReferencesTest::damagedFileKeepsUnreadObjects()
{
    QFETCH(bool, isCommentDeleted);

    // The permissive reading does not unpack the object stream: the annotation 11 of the page and the font 12,
    // which only the annotation names, are only there
    ReferencesTestFile file = createFileWithComments(false);
    file.set(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R /Annots [5 0 R 6 0 R 7 0 R 11 0 R] >>");
    file.setInObjectStream(11, "<< /Type /Annot /Subtype /Text /Rect [0 0 9 9] /Contents (ONLY-COPY) /Font 12 0 R >>");
    file.setInObjectStream(12, "<< /Note (ONLY-COPY-BEHIND-IT) >>");
    file.setDamaged();
    const int objectStream = file.getObjectStreamNumber();
    const PDFDocument document = read(file.write(), true);
    QVERIFY(document.getObjectByReference(PDFObjectReference(11, 0)).isNull());

    PDFDocumentBuilder builder(&document);
    if (isCommentDeleted)
    {
        builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    }
    const PDFDocument built = builder.build();
    const PDFDocument wholeFile = PDFDocumentTool::createWholeFileDocument(PDFObjectStorage(built.getStorage()), &document);
    for (const PDFDocument* writtenDocument : { &built, &wholeFile })
    {
        const PDFDocument reopened = read(write(*writtenDocument));
        const PDFObject& container = reopened.getObjectByReference(PDFObjectReference(objectStream, 0));
        QVERIFY(PDFObjectUtils::isObjectStream(container));
        const QByteArray content = reopened.getDecodedStream(container.getStream());
        QVERIFY(content.contains("ONLY-COPY)"));
        QVERIFY(content.contains("ONLY-COPY-BEHIND-IT"));
        QCOMPARE(getUnpacked(write(*writtenDocument)).contains("DELETED"), !isCommentDeleted);
    }
}

void DocumentReferencesTest::unfoundObjectKeepsObjectStream()
{
    // The table says, that the object 11 is in the object stream 12, but it is in the object stream 13, to which
    // the table does not lead: the file is damaged, its object is null and its only copy is not dropped
    ReferencesTestFile file = createFileWithComments(false);
    file.setInObjectStream(11, "<< /Placeholder 1 >>");
    file.set(3, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 4 0 R /Annots [5 0 R 7 0 R 11 0 R] >>");
    file.set(12, ReferencesTestFile::stream("11 0 << /Contents (ONLY-COPY) >>", "/Type /ObjStm /N 1 /First 5"));
    QByteArray data = file.write();
    QVERIFY(data.contains("11 0 << /Placeholder 1 >>"));
    data.replace("11 0 << /Placeholder 1 >>", "10 0 << /Placeholder 1 >>");

    const PDFDocument document = read(data);
    QVERIFY(document.getObjectByReference(PDFObjectReference(11, 0)).isNull());
    QVERIFY(getUnpacked(write(PDFDocumentBuilder(&document).build())).contains("ONLY-COPY"));
}

void DocumentReferencesTest::incrementalUpdateBringsNothingBack()
{
    // A document is changed and saved whole, then an update is written to the saved file (a signature): the document in
    // the memory still has the object streams of the file, which was opened
    ReferencesTestFile file = createFileWithComments(true);
    const PDFDocument document = read(file.write());
    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    const PDFDocument built = builder.build();
    const QByteArray saved = write(built);

    PDFDocumentBuilder signedBuilder(&built);
    const PDFObjectReference added = signedBuilder.addObject(PDFObject::createDictionary(PDFDictionaryBuilder()));
    PDFDictionaryBuilder catalog(*signedBuilder.getDictionaryFromObject(signedBuilder.getObjectByReference(PDFObjectReference(1, 0))));
    catalog.setEntry(PDFInplaceOrMemoryString("Added"), PDFObject::createReference(added));
    signedBuilder.setObject(PDFObjectReference(1, 0), PDFObject::createDictionary(std::move(catalog)));
    const PDFDocument changed(PDFObjectStorage(*signedBuilder.getStorage()), built.getInfo()->version, QByteArray());

    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    QVERIFY(PDFDocumentWriter(nullptr).writeIncrementalUpdate(&buffer, saved, &changed));
    const QByteArray updated = buffer.data();
    QVERIFY(updated.startsWith(saved));
    QCOMPARE(getObjectNumbers(updated.mid(saved.size())), std::vector<int>({ 1, int(added.objectNumber) }));
    QVERIFY(!getUnpacked(updated).contains("DELETED"));
}

void DocumentReferencesTest::incrementalUpdateOfDeletedComment()
{
    // An update of the file, which was opened, stays as it was: the original bytes and the changed objects,
    // the object streams of the original are no change
    ReferencesTestFile file = createFileWithComments(true);
    file.setInObjectStream(11, "<< /Title (TITLE) >>");
    file.setTrailerEntries("/Info 11 0 R");
    const QByteArray original = file.write();
    const PDFDocument document = read(original);
    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(PDFObjectReference(3, 0), PDFObjectReference(5, 0));
    const PDFDocument built = builder.build();

    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    QVERIFY(PDFDocumentWriter(nullptr).writeIncrementalUpdate(&buffer, original, &built));
    const QByteArray updated = buffer.data();
    QVERIFY(updated.startsWith(original));

    // The page, the comment and its popup, the information, the new cross-reference stream
    QCOMPARE(getObjectNumbers(updated.mid(original.size())), std::vector<int>({ 3, 5, 6, 11, 15 }));
    const PDFDocument reopened = read(updated);
    QVERIFY(reopened.getObjectByReference(PDFObjectReference(5, 0)).isNull());
    QVERIFY(reopened.getObjectByReference(PDFObjectReference(8, 0)).isStream());
}

QTEST_GUILESS_MAIN(DocumentReferencesTest)

#include "tst_documentreferencestest.moc"
