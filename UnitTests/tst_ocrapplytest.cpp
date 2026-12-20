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

// Recognize Text, stage O2: the plan of a write (PDFOCRApplyPlanner) and the run of the core tool
// through the shell (PDFDocumentToolOcr::executePlan) - the apply of the text layer and its
// removal. The rows build their documents and results by hand; no row needs an engine (an
// export-only engine is a test factory of the row) and none reads a file.

#include "pdfconstants.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfform.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfprogress.h"

#include <QtTest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

#include <algorithm>
#include <atomic>
#include <memory>
#include <set>

using namespace pdf;

/// An operation control, which counts how often it is asked and says "canceled" from the given
/// question on (0 = never)
class OCRApplyCountingControl : public PDFOperationControl
{
public:
    explicit OCRApplyCountingControl(int cancelAt) : m_cancelAt(cancelAt) { }

    virtual bool isOperationCanceled() const override
    {
        const int question = m_questions.fetch_add(1) + 1;
        return m_cancelAt > 0 && question >= m_cancelAt;
    }

    int getQuestions() const { return m_questions.load(); }

private:
    int m_cancelAt = 0;
    mutable std::atomic<int> m_questions = { 0 };
};

/// A sink of a progress, which counts its parts and steps (any thread)
class OCRApplyCountingSink : public PDFProgressSink
{
public:
    virtual void start(size_t stepCount, ProgressStartupInfo startupInfo) override
    {
        Q_UNUSED(startupInfo);
        m_count = int(stepCount);
        ++m_starts;
    }

    virtual void step() override { ++m_steps; }
    virtual void finish() override { ++m_finishes; }

    int getCount() const { return m_count; }
    int getStarts() const { return m_starts; }
    int getSteps() const { return m_steps; }
    int getFinishes() const { return m_finishes; }

private:
    std::atomic<int> m_count = 0;
    std::atomic<int> m_starts = 0;
    std::atomic<int> m_steps = 0;
    std::atomic<int> m_finishes = 0;
};

/// A sink of a progress, which gives the plan up while the run works, after the first check of the run:
/// when the run starts its count, or (\p atEnd) when the run ends its phases - after the run has passed
/// its check before the outcome is filled
class OCRApplyAbandoningSink : public PDFProgressSink
{
public:
    explicit OCRApplyAbandoningSink(PDFOCRApplyOutcomePointer outcome, bool atEnd = false) : m_outcome(std::move(outcome)), m_atEnd(atEnd) { }

    virtual void start(size_t stepCount, ProgressStartupInfo startupInfo) override
    {
        Q_UNUSED(stepCount);
        Q_UNUSED(startupInfo);
        if (!m_atEnd)
        {
            m_outcome->abandon();
        }
        ++m_starts;
    }

    virtual void finishPhases() override
    {
        if (m_atEnd)
        {
            m_outcome->abandon();
        }
        ++m_ends;
    }

    virtual void step() override { }
    virtual void finish() override { }

    int getStarts() const { return m_starts; }
    int getEnds() const { return m_ends; }

private:
    PDFOCRApplyOutcomePointer m_outcome;
    bool m_atEnd = false;
    int m_starts = 0;
    int m_ends = 0;
};

/// An engine whose results can only be exported (PDFOCREngineCapabilities::isExportOnly)
class OCRApplyExportOnlyEngineFactory : public PDFOCRTestEngineFactory
{
public:
    static constexpr const char* EXPORT_ONLY_IDENTIFIER = "test-export-only";

    virtual QString getIdentifier() const override { return QLatin1String(EXPORT_ONLY_IDENTIFIER); }

    virtual PDFOCREngineCapabilities getCapabilities() const override
    {
        PDFOCREngineCapabilities capabilities = PDFOCRTestEngineFactory::getCapabilities();
        capabilities.isExportOnly = true;
        return capabilities;
    }
};

class OCRApplyTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    // The planner
    void plannerPagesByTheRule();
    void plannerOutdatedResultsNotWritten();
    void plannerAllResultsWhenNoCheckedPageIsWritable();
    void plannerOwnLayerWithoutText();
    void plannerOnlyReviewedWords();
    void plannerGates();
    void plannerRemovalPages();
    void plannerPlanOfOneRun();

    // The run of the tool
    void toolWritesThePlannedPages();
    void toolWrittenFingerprintsMatchTheState();
    void toolNewRevisionBeforeTheRunWritesNothing();
    void toolPageChangedBeforeTheRunIsNotWritten();
    void toolCancelLeavesTheDocumentUnchanged();
    void toolLosslessCompressionFingerprint();
    void toolLossyCompressionData();
    void toolSameLayerIsNothingToWrite();
    void toolSignedDocument();
    void toolCertifiedDocument();
    void toolConformanceAndTagged();
    void toolWithoutCopyContentNoRecognizedText();
    void toolRemovesTheLayer();

    // The fixes after the reviews R10a / R10b and the items K1
    void stateRemovalKeepsResultsWritable();
    void stateFailedRecordAfterApply();
    void toolWriteProgress();
    void toolFailedPage();
    void toolAbandonedPlanWritesNothing();

    // The fixes after the control review R10c
    void stateRemovalKeepsChangedResults();
    void toolAbandonedWhileWriting();
    void toolWriteProgressBeforeTheValidation();
    void plannerExcludedPages();

private:
    /// \p document with one more content stream at the end of the contents of the page (a stamp of
    /// another program: a filled square); the text layer from PDF4QT of the page stays
    static PDFDocumentPointer addStamp(const PDFDocumentPointer& document, PDFInteger pageIndex);

    /// A document of \p count pages whose page \p brokenPage has content with a lexical error (an
    /// unterminated literal string, ISO 32000-2, 7.3.4.2) - no isolation of the writer can balance it
    static PDFDocumentPointer createDocumentWithLexicalError(int count, PDFInteger brokenPage);

    /// A document of pages with one image each (200 x 100 points); equal seeds give equal pages.
    /// \p imageSide is the side of the square image; \p isFlat makes the image one color (it
    /// compresses by Flate).
    static PDFDocumentPointer createDocument(const std::vector<int>& pageSeeds, int imageSide = 8, bool isFlat = false);

    /// The document with a signature field with a value on page 1; \p certificationLevel > 0 makes
    /// it the certification signature (/Perms /DocMDP, ISO 32000-2, 12.8.2.2) with /P of the level
    static PDFDocumentPointer createSignedDocument(const PDFDocumentPointer& document, int certificationLevel);

    /// The document declaring PDF/A-2b in its metadata (ISO 32000-2, 14.3.2) and marked as tagged (14.7.1)
    static PDFDocumentPointer createConformingTaggedDocument(const PDFDocumentPointer& document);

    static PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);

    /// The state holds \p document with the facts read from it (or \p facts)
    static void setUp(PDFOCRDocumentState* state, const PDFDocumentPointer& document);
    static void setUp(PDFOCRDocumentState* state, const PDFDocumentPointer& document, const PDFOCRDocumentFacts& facts);

    /// A result Done of the page of \p document (its real fingerprint) with the words
    static PDFOCRPageResult createResult(const PDFDocument* document, PDFInteger pageIndex, const std::vector<std::pair<QString, QRectF>>& words);

    /// The two words of a page ("Hello world")
    static std::vector<std::pair<QString, QRectF>> getWords();

    /// Sets the result of the page into the state; \returns it was taken
    static bool setResult(PDFOCRDocumentState* state, PDFOCRPageResult result);

    /// The run of the plan through the shell's way (PDFDocumentTool::run, the parameter of its kind)
    static PDFDocumentToolResult run(const PDFOCRToolPlan& plan, const PDFDocumentPointer& document, const PDFOperationControl* control = nullptr);

    /// "page:reason" of the skipped pages (pages from 1)
    static QStringList describe(const std::vector<PDFOCRApplySkippedPage>& skipped);

    static QString getFact(const PDFDocumentToolResult& result, const QString& id);

    /// Every text the result shows or gives to an assistant
    static QString getAllTexts(const PDFDocumentToolResult& result);

    /// The written document of a result
    static PDFDocumentPointer getOutput(const PDFDocumentToolResult& result);

    /// The text of the own layer of the page ("" without a layer)
    static QString getLayerText(const PDFDocument* document, PDFInteger pageIndex);

    std::shared_ptr<OCRApplyExportOnlyEngineFactory> m_exportOnlyEngine;
};

void OCRApplyTest::initTestCase()
{
    // The numbers of the facts follow the default locale (O17): the rows read English numbers
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    m_exportOnlyEngine = std::make_shared<OCRApplyExportOnlyEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(m_exportOnlyEngine);
}

void OCRApplyTest::cleanupTestCase()
{
    PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(OCRApplyExportOnlyEngineFactory::EXPORT_ONLY_IDENTIFIER));
}

PDFDocumentPointer OCRApplyTest::createDocument(const std::vector<int>& pageSeeds, int imageSide, bool isFlat)
{
    PDFDocumentBuilder builder;
    for (const int seed : pageSeeds)
    {
        const QSizeF pageSize(200, 100);
        const PDFObjectReference pageReference = builder.appendPage(QRectF(QPointF(0, 0), pageSize));

        // Uncompressed RGB samples
        QByteArray samples(qsizetype(imageSide) * imageSide * 3, Qt::Uninitialized);
        quint32 state = quint32(seed) * 2654435761u + 12345u;
        for (qsizetype i = 0; i < samples.size(); ++i)
        {
            state = state * 1664525u + 1013904223u;
            samples[i] = isFlat ? char(seed) : char(state >> 24);
        }

        PDFDictionaryBuilder imageDictionary;
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(imageSide));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(imageSide));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("ColorSpace"), PDFObject::createName("DeviceRGB"));
        imageDictionary.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(8));
        imageDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(samples.size()));
        const PDFObjectReference imageReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(imageDictionary), std::move(samples))));

        QByteArray content = QStringLiteral("q %1 0 0 %2 0 0 cm /Im1 Do Q").arg(pageSize.width()).arg(pageSize.height()).toLatin1();
        PDFDictionaryBuilder contentDictionary;
        contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));

        PDFDictionaryBuilder xobjects;
        xobjects.addEntry(PDFInplaceOrMemoryString("Im1"), PDFObject::createReference(imageReference));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));
        PDFDictionaryBuilder page;
        page.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
        page.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
        builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(page)));
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRApplyTest::createSignedDocument(const PDFDocumentPointer& document, int certificationLevel)
{
    PDFDocumentBuilder builder(document.data());
    const PDFObjectReference pageReference = document->getCatalog()->getPage(0)->getPageReference();

    // The signature dictionary (12.8.1); a certification refers to the transform method DocMDP
    PDFDictionaryBuilder signature;
    signature.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Sig"));
    signature.addEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("Adobe.PPKLite"));
    signature.addEntry(PDFInplaceOrMemoryString("SubFilter"), PDFObject::createName("adbe.pkcs7.detached"));
    PDFArrayBuilder byteRange;
    for (int i = 0; i < 4; ++i)
    {
        byteRange.appendItem(PDFObject::createInteger(0));
    }
    signature.addEntry(PDFInplaceOrMemoryString("ByteRange"), PDFObject::createArray(std::move(byteRange)));
    signature.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createString(QByteArray(1, '\0')));
    if (certificationLevel > 0)
    {
        PDFDictionaryBuilder transformParameters;
        transformParameters.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("TransformParams"));
        transformParameters.addEntry(PDFInplaceOrMemoryString("P"), PDFObject::createInteger(certificationLevel));
        transformParameters.addEntry(PDFInplaceOrMemoryString("V"), PDFObject::createName("1.2"));
        PDFDictionaryBuilder reference;
        reference.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("SigRef"));
        reference.addEntry(PDFInplaceOrMemoryString("TransformMethod"), PDFObject::createName("DocMDP"));
        reference.addEntry(PDFInplaceOrMemoryString("TransformParams"), PDFObject::createDictionary(std::move(transformParameters)));
        PDFArrayBuilder references;
        references.appendItem(PDFObject::createDictionary(std::move(reference)));
        signature.addEntry(PDFInplaceOrMemoryString("Reference"), PDFObject::createArray(std::move(references)));
    }
    const PDFObjectReference signatureReference = builder.addObject(PDFObject::createDictionary(std::move(signature)));

    // The signature field with its widget on page 1 (12.7.5.5)
    PDFDictionaryBuilder field;
    field.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Annot"));
    field.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Widget"));
    field.addEntry(PDFInplaceOrMemoryString("FT"), PDFObject::createName("Sig"));
    field.addEntry(PDFInplaceOrMemoryString("T"), PDFObject::createString("signature"));
    PDFArrayBuilder rectangle;
    for (int i = 0; i < 4; ++i)
    {
        rectangle.appendItem(PDFObject::createInteger(0));
    }
    field.addEntry(PDFInplaceOrMemoryString("Rect"), PDFObject::createArray(std::move(rectangle)));
    field.addEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(pageReference));
    field.addEntry(PDFInplaceOrMemoryString("V"), PDFObject::createReference(signatureReference));
    const PDFObjectReference fieldReference = builder.addObject(PDFObject::createDictionary(std::move(field)));

    PDFArrayBuilder annotations;
    annotations.appendItem(PDFObject::createReference(fieldReference));
    PDFDictionaryBuilder pageUpdate;
    pageUpdate.addEntry(PDFInplaceOrMemoryString("Annots"), PDFObject::createArray(std::move(annotations)));
    builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageUpdate)));

    PDFArrayBuilder fields;
    fields.appendItem(PDFObject::createReference(fieldReference));
    PDFDictionaryBuilder form;
    form.addEntry(PDFInplaceOrMemoryString("Fields"), PDFObject::createArray(std::move(fields)));
    form.addEntry(PDFInplaceOrMemoryString("SigFlags"), PDFObject::createInteger(3));
    PDFDictionaryBuilder catalogUpdate;
    catalogUpdate.addEntry(PDFInplaceOrMemoryString("AcroForm"), PDFObject::createDictionary(std::move(form)));
    if (certificationLevel > 0)
    {
        PDFDictionaryBuilder permissions;
        permissions.addEntry(PDFInplaceOrMemoryString("DocMDP"), PDFObject::createReference(signatureReference));
        catalogUpdate.addEntry(PDFInplaceOrMemoryString("Perms"), PDFObject::createDictionary(std::move(permissions)));
    }
    builder.mergeTo(builder.getCatalogReference(), PDFObject::createDictionary(std::move(catalogUpdate)));
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRApplyTest::createConformingTaggedDocument(const PDFDocumentPointer& document)
{
    PDFDocumentBuilder builder(document.data());
    builder.setCatalogMetadata("<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?><x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                               "<rdf:Description rdf:about=\"\" xmlns:pdfaid=\"http://www.aiim.org/pdfa/ns/id/\" pdfaid:part=\"2\" pdfaid:conformance=\"B\"/>"
                               "</rdf:RDF></x:xmpmeta><?xpacket end=\"w\"?>");

    PDFDictionaryBuilder markInfo;
    markInfo.addEntry(PDFInplaceOrMemoryString("Marked"), PDFObject::createBool(true));
    PDFDictionaryBuilder catalogUpdate;
    catalogUpdate.addEntry(PDFInplaceOrMemoryString("MarkInfo"), PDFObject::createDictionary(std::move(markInfo)));
    builder.mergeTo(builder.getCatalogReference(), PDFObject::createDictionary(std::move(catalogUpdate)));
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFOCRRevisionEnvironmentPointer OCRApplyTest::createEnvironment(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return PDFOCRRevisionEnvironment::create(settings);
}

void OCRApplyTest::setUp(PDFOCRDocumentState* state, const PDFDocumentPointer& document)
{
    setUp(state, document, PDFOCRDocumentFacts::create(document.data(), QString()));
}

void OCRApplyTest::setUp(PDFOCRDocumentState* state, const PDFDocumentPointer& document, const PDFOCRDocumentFacts& facts)
{
    state->setRevision(createEnvironment(document), facts);
}

std::vector<std::pair<QString, QRectF>> OCRApplyTest::getWords()
{
    return { { QStringLiteral("Hello"), QRectF(20, 40, 60, 20) }, { QStringLiteral("world"), QRectF(90, 40, 50, 20) } };
}

PDFOCRPageResult OCRApplyTest::createResult(const PDFDocument* document, PDFInteger pageIndex, const std::vector<std::pair<QString, QRectF>>& words)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = words.empty() ? PDFOCRPageState::NoText : PDFOCRPageState::Done;
    result.pageFingerprint = PDFOCRPagePreparer::computePageFingerprint(document, pageIndex);
    result.provenance.engineId = QLatin1String(PDFOCRTestEngineFactory::IDENTIFIER);
    result.provenance.engineVersion = QStringLiteral("1.0");
    result.generation = 1;

    if (!words.empty())
    {
        PDFOCRBlock block;
        block.id = result.allocateId();
        PDFOCRLine line;
        line.id = result.allocateId();
        for (const auto& [text, rectangle] : words)
        {
            PDFOCRWord word;
            word.id = result.allocateId();
            word.text = text;
            word.originalText = text;
            word.quad = PDFOCRQuad::fromRect(rectangle);
            word.confidence = PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
            line.words.push_back(std::move(word));
        }
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
        block.updateGeometryFromLines();
        result.blocks.push_back(std::move(block));
    }
    return result;
}

bool OCRApplyTest::setResult(PDFOCRDocumentState* state, PDFOCRPageResult result)
{
    return state->setPageResult(state->getRevision(), std::move(result));
}

PDFDocumentToolResult OCRApplyTest::run(const PDFOCRToolPlan& plan, const PDFDocumentPointer& document, const PDFOperationControl* control)
{
    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    input.fileName = QStringLiteral("Scan.pdf");
    context.documents.push_back(input);

    QVariantMap parameters;
    parameters.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(plan.kind));
    return PDFDocumentToolOcr(plan).run(context, parameters, control, nullptr);
}

QStringList OCRApplyTest::describe(const std::vector<PDFOCRApplySkippedPage>& skipped)
{
    QStringList items;
    for (const PDFOCRApplySkippedPage& page : skipped)
    {
        items << QStringLiteral("%1:%2").arg(page.pageIndex + 1).arg(PDFOCRApplyPlanner::getSkipReasonText(page.reason));
    }
    return items;
}

QString OCRApplyTest::getFact(const PDFDocumentToolResult& result, const QString& id)
{
    for (const PDFDocumentToolFact& fact : result.facts)
    {
        if (fact.id == id)
        {
            return fact.value;
        }
    }
    return QString();
}

QString OCRApplyTest::getAllTexts(const PDFDocumentToolResult& result)
{
    QStringList texts;
    texts << result.message;
    for (const PDFDocumentToolFact& fact : result.facts)
    {
        texts << fact.title << fact.value;
    }
    for (const PDFDocumentToolStep& step : result.steps)
    {
        texts << step.text;
    }
    texts << QString::fromUtf8(QJsonDocument(result.toJson()).toJson());
    return texts.join(QChar('\n'));
}

PDFDocumentPointer OCRApplyTest::getOutput(const PDFDocumentToolResult& result)
{
    return result.documents.empty() ? PDFDocumentPointer() : result.documents.front().document;
}

QString OCRApplyTest::getLayerText(const PDFDocument* document, PDFInteger pageIndex)
{
    const std::optional<PDFOCRPageResult> layer = PDFOCRTextLayerWriter::readLayer(document, pageIndex);
    return layer ? layer->getText() : QString();
}

// -------------------------------------------------------------------------
// The planner
// -------------------------------------------------------------------------

void OCRApplyTest::plannerPagesByTheRule()
{
    // One page of each kind, all checked (pages from 1):
    //  1 written; 2 in the job; 3 no result; 4 failed; 5 skipped over its text; 6 skipped for
    //  another reason; 7 outdated (Stale); 8 for review only; 9 of an export-only engine;
    // 10 invalid geometry; 11 no text
    const PDFDocumentPointer document = createDocument({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    const quint64 revision = state.getRevision();

    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    PDFOCRPageResult failed = createResult(document.data(), 3, { });
    failed.state = PDFOCRPageState::Error;
    QVERIFY(setResult(&state, failed));
    PDFOCRPageAnalysis visibleText;
    visibleText.contentClass = PDFOCRPageContentClass::VisibleText;
    visibleText.hasVisibleText = true;
    QVERIFY(state.setPageAnalysis(revision, 4, visibleText));
    PDFOCRPageResult skippedText = createResult(document.data(), 4, { });
    skippedText.state = PDFOCRPageState::Skipped;
    QVERIFY(setResult(&state, skippedText));
    PDFOCRPageResult skipped = createResult(document.data(), 5, { });
    skipped.state = PDFOCRPageState::Skipped;
    QVERIFY(setResult(&state, skipped));
    PDFOCRPageResult stale = createResult(document.data(), 6, getWords());
    stale.state = PDFOCRPageState::Stale;
    QVERIFY(setResult(&state, stale));
    PDFOCRPageResult reviewOnly = createResult(document.data(), 7, getWords());
    reviewOnly.reviewOnly = true;
    QVERIFY(setResult(&state, reviewOnly));
    PDFOCRPageResult exportOnly = createResult(document.data(), 8, getWords());
    exportOnly.provenance.engineId = QLatin1String(OCRApplyExportOnlyEngineFactory::EXPORT_ONLY_IDENTIFIER);
    QVERIFY(setResult(&state, exportOnly));
    PDFOCRPageResult invalid = createResult(document.data(), 9, getWords());
    invalid.getWords()[0]->quad = PDFOCRQuad::fromRect(QRectF(2e7, 2e7, 10, 10));
    QVERIFY(setResult(&state, invalid));
    QVERIFY(setResult(&state, createResult(document.data(), 10, { })));
    QVERIFY(state.setPagesInWork(revision, { 1 }));

    std::set<PDFInteger> all;
    for (PDFInteger i = 0; i < 11; ++i)
    {
        all.insert(i);
    }
    state.setCheckedPages(all);

    const PDFOCRApplyRequest request;
    QCOMPARE(PDFOCRApplyPlanner::getPagesToWrite(&state, request), std::vector<PDFInteger>({ 0 }));

    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, request);
    QVERIFY2(forecast.outcome.isDone(), qPrintable(forecast.outcome.reason));
    QVERIFY(forecast.gates.isEmpty());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0 }));
    QVERIFY(!forecast.usedAllResults);
    QCOMPARE(forecast.requestedPageCount, 11);
    using R = PDFOCRApplySkipReason;
    const std::vector<PDFOCRApplySkippedPage> expected = { { 1, R::InWork }, { 2, R::NotRecognized }, { 3, R::Failed }, { 4, R::ExistingText }, { 5, R::Skipped },
                                                           { 6, R::Outdated }, { 7, R::ReviewOnly }, { 8, R::ExportOnlyEngine }, { 9, R::InvalidResult }, { 10, R::NoText } };
    QCOMPARE(describe(forecast.skipped), describe(expected));
    QCOMPARE(forecast.skippedPages, std::vector<PDFInteger>({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 }));

    // The counts of the words of the written page (two words, none reviewed)
    QCOMPARE(forecast.wordCount, 2);
    QCOMPARE(forecast.writtenWordCount, 2);
    QCOMPARE(forecast.unreviewedWordCount, 2);
    QCOMPARE(forecast.replacedLayerCount, 0);

    // A page left out of the check is not part of the request at all
    state.setPageChecked(3, false);
    QCOMPARE(PDFOCRApplyPlanner::forecast(&state, request).requestedPageCount, 10);
}

void OCRApplyTest::plannerOutdatedResultsNotWritten()
{
    // The results of revision 1 wait for the fingerprints of revision 2: unknown (Pending) or
    // different (Changed) is never written, equal is
    const PDFDocumentPointer first = createDocument({ 1, 2, 3 });
    const PDFDocumentPointer second = createDocument({ 1, 20, 3 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, first);
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(setResult(&state, createResult(first.data(), i, getWords())));
    }
    state.setCheckedPages({ 0, 1, 2 });
    QCOMPARE(PDFOCRApplyPlanner::getPagesToWrite(&state, PDFOCRApplyRequest()), std::vector<PDFInteger>({ 0, 1, 2 }));

    setUp(&state, second);
    state.setCheckedPages({ 0, 1, 2 });
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Pending);
    QVERIFY(PDFOCRApplyPlanner::getPagesToWrite(&state, PDFOCRApplyRequest()).empty());

    // The pass delivers the fingerprints: pages 1 and 3 have their content, page 2 another one
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(state.setPageFingerprint(state.getRevision(), i, PDFOCRPagePreparer::computePageFingerprint(second.data(), i)));
    }
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);

    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(describe(forecast.skipped), QStringList({ QStringLiteral("2:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::Outdated)) }));
}

void OCRApplyTest::plannerAllResultsWhenNoCheckedPageIsWritable()
{
    // Frame 89: pages 3 and 4 checked without a result - all pages with a result are written
    const PDFDocumentPointer document = createDocument({ 1, 2, 3, 4 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 3, { })));
    state.setCheckedPages({ 2, 3 });

    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QVERIFY(forecast.outcome.isDone());
    QVERIFY(forecast.usedAllResults);
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(forecast.requestedPageCount, 3);
    QCOMPARE(describe(forecast.skipped), QStringList({ QStringLiteral("4:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::NoText)) }));

    // A checked page with a writable result: only the checked pages
    state.setCheckedPages({ 1, 2 });
    const PDFOCRApplyForecast checked = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QVERIFY(!checked.usedAllResults);
    QCOMPARE(checked.pagesToWrite, std::vector<PDFInteger>({ 1 }));
    QCOMPARE(describe(checked.skipped), QStringList({ QStringLiteral("3:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::NotRecognized)) }));

    // No writable result anywhere: nothing to write, the reasons are those of the checked pages
    PDFOCRDocumentState empty(nullptr);
    setUp(&empty, document);
    QVERIFY(setResult(&empty, createResult(document.data(), 3, { })));
    empty.setCheckedPages({ 2 });
    const PDFOCRApplyForecast nothing = PDFOCRApplyPlanner::forecast(&empty, PDFOCRApplyRequest());
    QCOMPARE(nothing.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(nothing.outcome.reason, PDFOCRApplyPlanner::getNothingToWriteText());
    QVERIFY(!nothing.usedAllResults);
    QCOMPARE(nothing.skippedPages, std::vector<PDFInteger>({ 2 }));
}

void OCRApplyTest::plannerOwnLayerWithoutText()
{
    // A result without a word: written only over a text layer from PDF4QT (the writer removes the
    // obsolete layer, AT-18)
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, { })));
    QVERIFY(setResult(&state, createResult(document.data(), 1, { })));
    PDFOCRPageAnalysis ownLayer;
    ownLayer.hasOwnOCRLayer = true;
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, ownLayer));
    state.setCheckedPages({ 0, 1 });

    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0 }));
    QCOMPARE(forecast.replacedLayerCount, 1);
    QCOMPARE(describe(forecast.skipped), QStringList({ QStringLiteral("2:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::NoText)) }));
}

void OCRApplyTest::plannerOnlyReviewedWords()
{
    // Stage O2 reviews nothing: with "only reviewed words" no page has a word to write
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });

    PDFOCRApplyRequest request;
    request.onlyReviewedWords = true;
    PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, request);
    QCOMPARE(forecast.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(forecast.outcome.reason, PDFOCRApplyPlanner::getNoReviewedWordText());
    QVERIFY(forecast.pagesToWrite.empty());
    QCOMPARE(describe(forecast.skipped), QStringList({ QStringLiteral("1:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::NoReviewedWord)) }));
    QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, request).kind, PDFOCRToolPlan::Kind::None);

    // One confirmed word: the page is written with that one word
    PDFOCRPageResult reviewed = createResult(document.data(), 1, getWords());
    reviewed.getWords()[1]->reviewState = PDFOCRReviewState::Confirmed;
    QVERIFY(setResult(&state, reviewed));
    state.setCheckedPages({ 0, 1 });
    forecast = PDFOCRApplyPlanner::forecast(&state, request);
    QVERIFY(forecast.outcome.isDone());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 1 }));
    QCOMPARE(forecast.wordCount, 2);
    QCOMPARE(forecast.writtenWordCount, 1);

    // Without the option both pages are written
    QCOMPARE(PDFOCRApplyPlanner::getPagesToWrite(&state, PDFOCRApplyRequest()), std::vector<PDFInteger>({ 0, 1 }));
}

void OCRApplyTest::plannerGates()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    const PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), QString());
    QVERIFY(facts.canModify);

    // No revision held (and no state)
    PDFOCRDocumentState noRevision(nullptr);
    QCOMPARE(PDFOCRApplyPlanner::forecast(&noRevision, PDFOCRApplyRequest()).outcome.reason, PDFOCRApplyPlanner::getNoDocumentText());
    QCOMPARE(PDFOCRApplyPlanner::forecast(nullptr, PDFOCRApplyRequest()).outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(PDFOCRApplyPlanner::createPlan(nullptr, PDFOCRApplyRequest()).kind, PDFOCRToolPlan::Kind::None);

    // The state of one revision with a writable result; \p change makes the facts
    auto forecastOf = [&document](const PDFOCRDocumentFacts& stateFacts, const PDFOCRApplyRequest& request)
    {
        PDFOCRDocumentState state(nullptr);
        setUp(&state, document, stateFacts);
        setResult(&state, createResult(document.data(), 0, getWords()));
        PDFOCRPageAnalysis ownLayer;
        ownLayer.hasOwnOCRLayer = true;
        state.setPageAnalysis(state.getRevision(), 0, ownLayer);
        state.setCheckedPages({ 0 });
        return std::make_pair(PDFOCRApplyPlanner::forecast(&state, request), PDFOCRApplyPlanner::createPlan(&state, request).kind);
    };

    PDFOCRApplyRequest apply;
    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;

    // An ordinary document: both kinds can run
    QVERIFY(forecastOf(facts, apply).first.outcome.isDone());
    QCOMPARE(forecastOf(facts, apply).second, PDFOCRToolPlan::Kind::Apply);
    QCOMPARE(forecastOf(facts, removal).second, PDFOCRToolPlan::Kind::RemoveLayer);

    // ISO 32000-2, Table 22, bit 4 (R10a-1, owner 2026-11-08): no change of the document is a FACT, no
    // gate - both kinds are planned, the run of the shell asks for the owner password
    PDFOCRDocumentFacts restricted = facts;
    restricted.canModify = false;
    QVERIFY(forecastOf(restricted, apply).first.outcome.isDone());
    QVERIFY(forecastOf(restricted, apply).first.isModifyPermissionMissing);
    QCOMPARE(forecastOf(restricted, apply).second, PDFOCRToolPlan::Kind::Apply);
    QVERIFY(forecastOf(restricted, removal).first.outcome.isDone());
    QVERIFY(forecastOf(restricted, removal).first.isModifyPermissionMissing);
    QCOMPARE(forecastOf(restricted, removal).second, PDFOCRToolPlan::Kind::RemoveLayer);
    QVERIFY(!forecastOf(facts, apply).first.isModifyPermissionMissing);

    // The certification stays a gate (with the missing permission too)
    PDFOCRDocumentFacts locked = restricted;
    locked.certificationPermissions = PDFOCRApplyProcessor::CertificationPermissions::NoChanges;
    QCOMPARE(forecastOf(locked, apply).first.gates, QStringList({ PDFOCRApplyPlanner::getCertifiedNoChangesText() }));
    QCOMPARE(forecastOf(locked, apply).second, PDFOCRToolPlan::Kind::None);
    QCOMPARE(forecastOf(locked, removal).first.outcome.reason, PDFOCRApplyPlanner::getCertifiedRemovalText());

    // Table 257: /P 1 permits no change - export only (frames 114, 115); /P 2 and 3 are written
    // (as a copy); the removal is refused for every level (frame 105)
    PDFOCRDocumentFacts certified = facts;
    certified.certificationPermissions = PDFOCRApplyProcessor::CertificationPermissions::NoChanges;
    QCOMPARE(forecastOf(certified, apply).first.outcome.reason, PDFOCRApplyPlanner::getCertifiedNoChangesText());
    QCOMPARE(forecastOf(certified, removal).first.outcome.reason, PDFOCRApplyPlanner::getCertifiedRemovalText());
    for (const PDFOCRApplyProcessor::CertificationPermissions level : { PDFOCRApplyProcessor::CertificationPermissions::FormFilling, PDFOCRApplyProcessor::CertificationPermissions::FormFillingAndAnnotations })
    {
        certified.certificationPermissions = level;
        QVERIFY(forecastOf(certified, apply).first.outcome.isDone());
        QCOMPARE(forecastOf(certified, removal).first.outcome.reason, PDFOCRApplyPlanner::getCertifiedRemovalText());
        QCOMPARE(forecastOf(certified, removal).second, PDFOCRToolPlan::Kind::None);
    }

    // Owner decision E is the rule of the one home of the compression (getWriteCompression, the row
    // plannerPlanOfOneRun): the request has no compression of its own any more (R10a-3)

    // A request without a kind plans nothing
    PDFOCRApplyRequest none;
    none.kind = PDFOCRToolPlan::Kind::None;
    QCOMPARE(forecastOf(facts, none).first.outcome.reason, PDFOCRApplyPlanner::getNothingToWriteText());
    QCOMPARE(forecastOf(facts, none).second, PDFOCRToolPlan::Kind::None);
}

void OCRApplyTest::plannerRemovalPages()
{
    // Pages 1 - 4 checked: 1 has the layer by its analysis, 2 has an analysis without it, 3 is not
    // analyzed (tried), 4 is in the job; page 5 has the layer but is not checked
    const PDFDocumentPointer document = createDocument({ 1, 2, 3, 4, 5 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    const quint64 revision = state.getRevision();
    PDFOCRPageAnalysis ownLayer;
    ownLayer.hasOwnOCRLayer = true;
    QVERIFY(state.setPageAnalysis(revision, 0, ownLayer));
    QVERIFY(state.setPageAnalysis(revision, 1, PDFOCRPageAnalysis()));
    QVERIFY(state.setPageAnalysis(revision, 3, ownLayer));
    QVERIFY(state.setPageAnalysis(revision, 4, ownLayer));
    QVERIFY(state.setPagesInWork(revision, { 3 }));
    state.setCheckedPages({ 0, 1, 2, 3 });

    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, removal);
    QVERIFY(forecast.outcome.isDone());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(describe(forecast.skipped), QStringList({ QStringLiteral("2:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::NoOwnLayer)),
                                                       QStringLiteral("4:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::InWork)) }));
    QVERIFY(!forecast.usedAllResults);

    // A removal never takes the unchecked pages (not even those with a result, which an apply
    // takes when no checked page is written): only page 2 checked has nothing to remove
    QVERIFY(setResult(&state, createResult(document.data(), 4, getWords())));
    state.setCheckedPages({ 1 });
    const PDFOCRApplyForecast nothing = PDFOCRApplyPlanner::forecast(&state, removal);
    QCOMPARE(nothing.outcome.reason, PDFOCRApplyPlanner::getNoLayerToRemoveText());
    QVERIFY(nothing.pagesToWrite.empty());
    QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, removal).kind, PDFOCRToolPlan::Kind::None);
}

void OCRApplyTest::plannerPlanOfOneRun()
{
    // The plan of the held revision: kind, ticket, an empty outcome and the work for the processor
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 2, getWords())));
    const QByteArray fingerprint = PDFOCRPagePreparer::computePageFingerprint(document.data(), 2);
    QVERIFY(state.setPageFingerprint(state.getRevision(), 2, fingerprint));
    state.setCheckedPages({ 0, 1, 2 });

    // R10a-3, one home: the compression and "Keep the review data" of a write are the configuration's
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.keepReviewDataInDocument = true;
    configuration.compression.mode = PDFOCRCompressionMode::Lossless;
    state.getSession()->setConfiguration(configuration);
    PDFOCRApplyRequest request;
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, request);
    QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::Apply);
    QVERIFY(plan.ticket.isOfDocument(document.data()));
    QCOMPARE(plan.ticket.revision, state.getRevision());
    QVERIFY(plan.outcome);
    QVERIFY(!plan.outcome->getWrittenFingerprints(nullptr));

    const PDFOCRApplyWork* work = std::any_cast<PDFOCRApplyWork>(&plan.work);
    QVERIFY(work);
    QCOMPARE(work->processorPlan.getPages(), std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(work->processorPlan.outputMode, PDFOCRApplyProcessor::OutputMode::ModifyDocument);
    QVERIFY(work->processorPlan.writerOptions.keepReviewData);
    QVERIFY(work->keepReviewData);
    QVERIFY(!work->processorPlan.writerOptions.onlyReviewed);
    QCOMPARE(work->processorPlan.compression.mode, PDFOCRCompressionMode::Lossless);
    QCOMPARE(work->compression.mode, PDFOCRCompressionMode::Lossless);

    // Stage O4 (the gate of a lossy compression): a lossy mode of the configuration is never written
    // as it is without the confirmation of the preview - no plan is made (the forecast refuses it);
    // confirmed for the pages to write, the plan writes it. The rule of a write without a
    // confirmation (getWriteCompression, the headless run) still gives Off.
    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        PDFOCRConfiguration lossy = configuration;
        lossy.compression.mode = mode;
        QCOMPARE(PDFOCRApplyPlanner::getWriteCompression(lossy).mode, PDFOCRCompressionMode::Off);
        state.getSession()->setConfiguration(lossy);
        QCOMPARE(PDFOCRApplyPlanner::forecast(&state, request).outcome.reason, PDFOCRApplyPlanner::getCompressionNotConfirmedText());
        QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, request).kind, PDFOCRToolPlan::Kind::None);

        QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, request, lossy.compression, nullptr).isDone());
        const PDFOCRToolPlan lossyPlan = PDFOCRApplyPlanner::createPlan(&state, request);
        QCOMPARE(lossyPlan.kind, PDFOCRToolPlan::Kind::Apply);
        QCOMPARE(std::any_cast<PDFOCRApplyWork>(&lossyPlan.work)->compression.mode, mode);
        QCOMPARE(std::any_cast<PDFOCRApplyWork>(&lossyPlan.work)->processorPlan.compression.mode, mode);
        PDFOCRApplyPlanner::clearCompressionConfirmation(&state);
    }
    state.getSession()->setConfiguration(configuration);

    // The fingerprint the state knows goes with the plan; the other is computed by the run
    QCOMPARE(work->processorPlan.knownFingerprints.size(), size_t(1));
    QCOMPARE(work->processorPlan.knownFingerprints.at(2), fingerprint);
    QCOMPARE(work->forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(work->facts, state.getFacts());

    // A document declaring PDF/A is written by the copy rules (the declaration is removed)
    const PDFDocumentPointer conforming = createConformingTaggedDocument(document);
    PDFOCRDocumentState conformingState(nullptr);
    setUp(&conformingState, conforming);
    QVERIFY(!conformingState.getFacts().conformanceDeclarations.isEmpty());
    QVERIFY(setResult(&conformingState, createResult(conforming.data(), 0, getWords())));
    conformingState.setCheckedPages({ 0 });
    const PDFOCRToolPlan conformingPlan = PDFOCRApplyPlanner::createPlan(&conformingState, PDFOCRApplyRequest());
    const PDFOCRApplyWork* conformingWork = std::any_cast<PDFOCRApplyWork>(&conformingPlan.work);
    QVERIFY(conformingWork);
    QCOMPARE(conformingWork->processorPlan.outputMode, PDFOCRApplyProcessor::OutputMode::CreateCopy);
    QVERIFY(conformingWork->processorPlan.removeConformance);
    QVERIFY(conformingWork->processorPlan.writerOptions.markAsArtifact);

    // The plan of a removal names the pages; its run writes the fingerprints of the changed pages
    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRToolPlan removalPlan = PDFOCRApplyPlanner::createPlan(&state, removal);
    QCOMPARE(removalPlan.kind, PDFOCRToolPlan::Kind::RemoveLayer);
    QCOMPARE(std::any_cast<PDFOCRApplyWork>(&removalPlan.work)->forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 1, 2 }));
}

// -------------------------------------------------------------------------
// The run of the tool
// -------------------------------------------------------------------------

void OCRApplyTest::toolWritesThePlannedPages()
{
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    state.setCheckedPages({ 0, 1, 2 });

    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    const PDFDocumentToolResult result = run(plan, document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    // One changed document: the layer of pages 1 and 2 (ISO 32000-2, 9.3.6: invisible text),
    // bound to the page (14.5); page 3 is as it was
    QCOMPARE(result.documents.size(), size_t(1));
    QCOMPARE(result.documents.front().kind, PDFDocumentToolOutputDocument::Kind::Changed);
    QCOMPARE(result.documents.front().suggestedFileName, QStringLiteral("Scan_OCR.pdf"));
    const PDFDocumentPointer output = getOutput(result);
    for (PDFInteger i = 0; i < 2; ++i)
    {
        const PDFOCRTextLayerWriter::LayerInfo info = PDFOCRTextLayerWriter::readLayerInfo(output.data(), i);
        QVERIFY(info.isPresent && info.fingerprintMatches);
        QCOMPARE(getLayerText(output.data(), i), QStringLiteral("Hello world"));
    }
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(output.data(), 2).isPresent);
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(document.data(), 0).isPresent);

    // The facts of frame 87: pages, words, still to review, compression; the page not written
    QCOMPARE(getFact(result, QStringLiteral("words")), QStringLiteral("4"));
    QCOMPARE(getFact(result, QStringLiteral("compression")), PDFOCRCompressionSettings::getModeName(PDFOCRCompressionMode::Off));
    QCOMPARE(getFact(result, QStringLiteral("notWritten")), QStringLiteral("3: %1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::NotRecognized)));
    QVERIFY(getFact(result, QStringLiteral("pages")).startsWith(QStringLiteral("2 of 3 ")));
    QCOMPARE(result.data.value(QStringLiteral("writtenPages")).toArray(), QJsonArray({ 1, 2 }));
    QCOMPARE(result.data.value(QStringLiteral("writtenWords")).toInt(), 4);
    QCOMPARE(result.data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("incremental-save"));
    QCOMPARE(result.data.value(QStringLiteral("certified")).toBool(true), false);

    // The written fingerprints are those of the pages in the written document
    std::map<PDFInteger, QByteArray> fingerprints;
    QVERIFY(plan.outcome->getWrittenFingerprints(&fingerprints));
    QCOMPARE(fingerprints.size(), size_t(2));
    for (const auto& [pageIndex, fingerprint] : fingerprints)
    {
        QCOMPARE(fingerprint, PDFOCRPagePreparer::computePageFingerprint(output.data(), pageIndex));
    }
}

void OCRApplyTest::toolWrittenFingerprintsMatchTheState()
{
    // The page binds the written pages again by the fingerprints of the outcome: the results are
    // Matching and applied in the revision of the written document
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    state.setCheckedPages({ 0, 1 });
    QVERIFY(state.hasUnappliedResults());

    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    const PDFDocumentToolResult result = run(plan, document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));

    std::map<PDFInteger, QByteArray> fingerprints;
    QVERIFY(plan.outcome->getWrittenFingerprints(&fingerprints));
    const PDFOCRRevisionChange change = state.setAppliedRevision(createEnvironment(getOutput(result)), PDFOCRDocumentFacts::create(getOutput(result).data(), QString()), fingerprints);
    QCOMPARE(change.appliedPages, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    for (PDFInteger i = 0; i < 2; ++i)
    {
        QCOMPARE(state.getResultMatch(i), PDFOCRDocumentState::ResultMatch::Matching);
    }
    QVERIFY(!state.hasUnappliedResults());
    QVERIFY(!state.refusesOutsideChanges());

    // The pass of the new revision agrees: the written pages keep their results
    for (PDFInteger i = 0; i < 2; ++i)
    {
        QVERIFY(state.setPageFingerprint(state.getRevision(), i, PDFOCRPagePreparer::computePageFingerprint(getOutput(result).data(), i)));
        QCOMPARE(state.getResultMatch(i), PDFOCRDocumentState::ResultMatch::Matching);
    }
}

void OCRApplyTest::toolNewRevisionBeforeTheRunWritesNothing()
{
    // The tab got a new version between the plan and the run: the run of the new document is refused
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::Apply);

    const PDFDocumentPointer newVersion = createDocument({ 10, 2 });
    setUp(&state, newVersion);
    QVERIFY(!state.checkPlanTicket(plan.ticket, nullptr));

    const PDFDocumentToolResult result = run(plan, newVersion);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, PDFOCRDocumentState::getStalePlanText());
    QVERIFY(result.documents.empty());
    QVERIFY(!plan.outcome->getWrittenFingerprints(nullptr));
}

void OCRApplyTest::toolPageChangedBeforeTheRunIsNotWritten()
{
    // The results of pages 1 and 2 say another content than the pages have (no fingerprint was
    // known to the state, so the plan takes them): the run verifies every page again and writes
    // only page 1 - a result that became stale is never written
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    PDFOCRPageResult changed = createResult(document.data(), 1, getWords());
    changed.pageFingerprint = QByteArrayLiteral("another content");
    QVERIFY(setResult(&state, changed));
    state.setCheckedPages({ 0, 1 });

    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QCOMPARE(std::any_cast<PDFOCRApplyWork>(&plan.work)->forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 1 }));
    const PDFDocumentToolResult result = run(plan, document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(getOutput(result).data(), 0).isPresent);
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(getOutput(result).data(), 1).isPresent);
    QCOMPARE(getFact(result, QStringLiteral("notWritten")), QStringLiteral("2: %1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::Outdated)));

    // Every planned page changed: nothing is written, the document stays
    PDFOCRDocumentState allChanged(nullptr);
    setUp(&allChanged, document);
    QVERIFY(setResult(&allChanged, changed));
    allChanged.setCheckedPages({ 1 });
    const PDFOCRToolPlan stalePlan = PDFOCRApplyPlanner::createPlan(&allChanged, PDFOCRApplyRequest());
    const PDFDocumentToolResult failed = run(stalePlan, document);
    QCOMPARE(failed.status, PDFDocumentToolResultStatus::Failed);
    QVERIFY(failed.documents.empty());
    QVERIFY(!stalePlan.outcome->getWrittenFingerprints(nullptr));
}

void OCRApplyTest::toolCancelLeavesTheDocumentUnchanged()
{
    // A stop at any question of the run (with the lossless compression, which asks most) ends as
    // Stopped: no document, no fingerprints, the document of the run as it was
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 }, 64, true);
    const QByteArray before = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(setResult(&state, createResult(document.data(), i, getWords())));
    }
    state.setCheckedPages({ 0, 1, 2 });
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.compression.mode = PDFOCRCompressionMode::Lossless;
    state.getSession()->setConfiguration(configuration);
    PDFOCRApplyRequest request;

    OCRApplyCountingControl uncanceled(0);
    const PDFDocumentToolResult complete = run(PDFOCRApplyPlanner::createPlan(&state, request), document, &uncanceled);
    QVERIFY2(complete.isSuccess(), qPrintable(complete.message));
    const int questions = uncanceled.getQuestions();
    QVERIFY(questions >= 3);

    // The last question is PDFDocumentTool::run's own after the tool has returned: the result is
    // Stopped, the tab gets nothing, so the page never reads the outcome the tool filled
    for (int cancelAt = 1; cancelAt <= questions; ++cancelAt)
    {
        const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, request);
        OCRApplyCountingControl control(cancelAt);
        const PDFDocumentToolResult result = run(plan, document, &control);
        QCOMPARE(result.status, PDFDocumentToolResultStatus::Stopped);
        QVERIFY(result.documents.empty());
        if (cancelAt < questions)
        {
            QVERIFY(!plan.outcome->getWrittenFingerprints(nullptr));
        }
    }

    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(document.data(), 0).isPresent);
    QCOMPARE(PDFOCRPagePreparer::computePageFingerprint(document.data(), 0), before);
}

void OCRApplyTest::toolLosslessCompressionFingerprint()
{
    // Lossless: the flat image of the page is encoded by Flate (smaller, the same pixels); the
    // page fingerprint covers the image stream, so the written page has a new fingerprint - the
    // one the outcome reports, and the layer is bound to it
    const PDFDocumentPointer document = createDocument({ 1, 2 }, 64, true);
    const QByteArray before = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.compression.mode = PDFOCRCompressionMode::Lossless;
    state.getSession()->setConfiguration(configuration);
    PDFOCRApplyRequest request;

    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, request);
    const PDFDocumentToolResult result = run(plan, document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocumentPointer output = getOutput(result);

    std::map<PDFInteger, QByteArray> fingerprints;
    QVERIFY(plan.outcome->getWrittenFingerprints(&fingerprints));
    QVERIFY(fingerprints.at(0) != before);
    QCOMPARE(fingerprints.at(0), PDFOCRPagePreparer::computePageFingerprint(output.data(), 0));
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(output.data(), 0).fingerprintMatches);

    // The image is Flate now; the saved project no longer matches (frame 88)
    const PDFDictionary* resources = output->getDictionaryFromObject(output->getCatalog()->getPage(0)->getResources());
    const PDFDictionary* xobjects = output->getDictionaryFromObject(resources->get("XObject"));
    const PDFObject& image = output->getObject(xobjects->get("Im1"));
    QCOMPARE(output->getObject(image.getStream()->getDictionary()->get("Filter")).getString(), QByteArrayLiteral("FlateDecode"));
    QCOMPARE(getFact(result, QStringLiteral("compression")), PDFOCRCompressionSettings::getModeName(PDFOCRCompressionMode::Lossless));
    QVERIFY(std::any_of(result.steps.cbegin(), result.steps.cend(), [](const PDFDocumentToolStep& step) { return step.iconName == QStringLiteral("ocr-project") && step.state == PDFDocumentToolStep::State::Warning; }));
    QCOMPARE(result.data.value(QStringLiteral("compression")).toString(), QStringLiteral("lossless"));
}

void OCRApplyTest::toolLossyCompressionData()
{
    // Stage O4 (B4): the data of the result say the compression the write USED - a lossy mode only after the preview
    // confirmed it for the pages written; without the confirmation nothing is written lossy (the gate of the forecast)
    const PDFDocumentPointer document = createDocument({ 1 }, 64, true);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.compression.mode = PDFOCRCompressionMode::BitonalTextScans;
    state.getSession()->setConfiguration(configuration);
    PDFOCRApplyRequest request;

    // Not confirmed: no write (an assistant can never confirm a preview, so its runs never write lossy)
    QCOMPARE(PDFOCRApplyPlanner::forecast(&state, request).outcome.reason, PDFOCRApplyPlanner::getCompressionNotConfirmedText());
    QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, request).kind, PDFOCRToolPlan::Kind::None);

    // Confirmed for the page: the write uses the lossy mode, the data say which
    int pageCount = 0;
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, request, configuration.compression, &pageCount).isDone());
    QCOMPARE(pageCount, 1);
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, request);
    const PDFDocumentToolResult result = run(plan, document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("compression")).toString(), QStringLiteral("bitonal-text-scans"));
    QCOMPARE(getFact(result, QStringLiteral("compression")), PDFOCRCompressionSettings::getModeName(PDFOCRCompressionMode::BitonalTextScans));
}

void OCRApplyTest::toolSameLayerIsNothingToWrite()
{
    // Frame 90: the document has this very layer already - nothing is changed, no fingerprints
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });
    const PDFOCRToolPlan first = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    const PDFDocumentToolResult written = run(first, document);
    QVERIFY2(written.isSuccess(), qPrintable(written.message));

    std::map<PDFInteger, QByteArray> fingerprints;
    QVERIFY(first.outcome->getWrittenFingerprints(&fingerprints));
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    state.setAppliedRevision(createEnvironment(getOutput(written)), PDFOCRDocumentFacts::create(getOutput(written).data(), QString()), fingerprints);
    PDFOCRPageAnalysis ownLayer;
    ownLayer.hasOwnOCRLayer = true;
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, ownLayer));

    const PDFOCRToolPlan second = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QCOMPARE(second.kind, PDFOCRToolPlan::Kind::Apply);
    const PDFDocumentToolResult again = run(second, getOutput(written));
    QCOMPARE(again.status, PDFDocumentToolResultStatus::NothingToDo);
    QVERIFY2(again.message.contains(QStringLiteral("already has this text layer")), qPrintable(again.message));
    QVERIFY(again.documents.empty());
    QVERIFY(!second.outcome->getWrittenFingerprints(nullptr));
}

void OCRApplyTest::toolSignedDocument()
{
    // Frame 91: a signed document (not certified) is written; the shell saves it incrementally
    // (ISO 32000-2, 7.5.6) - the result says so and keeps the signature
    const PDFDocumentPointer document = createSignedDocument(createDocument({ 1 }), 0);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(state.getFacts().hasSignatures);
    QCOMPARE(state.getFacts().certificationPermissions, PDFOCRApplyProcessor::CertificationPermissions::NotCertified);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });

    const PDFDocumentToolResult result = run(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()), document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("signatureCount")).toInt(), 1);
    QCOMPARE(result.data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("incremental-save"));
    QVERIFY(!result.data.value(QStringLiteral("certificationRemoved")).toBool());
    QVERIFY(std::any_of(result.steps.cbegin(), result.steps.cend(), [](const PDFDocumentToolStep& step) { return step.state == PDFDocumentToolStep::State::Warning && step.text.contains(QStringLiteral("signed")); }));
    QCOMPARE(PDFForm::getSignatureCount(getOutput(result).data()), 1);
}

void OCRApplyTest::toolCertifiedDocument()
{
    // Frame 92: certified with /P 2 (ISO 32000-2, 12.8.2.2, Table 257) - no level allows a change of
    // the content of a page, so the result carries no certification and is a copy only; the layer
    // stays bound to its page after the removal of the signature value
    const PDFDocumentPointer document = createSignedDocument(createDocument({ 1 }), 2);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QCOMPARE(state.getFacts().certificationPermissions, PDFOCRApplyProcessor::CertificationPermissions::FormFilling);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });

    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    const PDFDocumentToolResult result = run(plan, document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QVERIFY(result.data.value(QStringLiteral("certified")).toBool());
    QVERIFY(result.data.value(QStringLiteral("certificationRemoved")).toBool());
    QCOMPARE(result.data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("lost-copy-only"));

    const PDFDocumentPointer output = getOutput(result);
    QCOMPARE(PDFDocMDPPermissions::getLevel(output.data()), PDFDocMDPPermissions::Level::NotCertified);
    QCOMPARE(PDFDocMDPPermissions::getLevel(document.data()), PDFDocMDPPermissions::Level::FormFilling);
    const PDFOCRTextLayerWriter::LayerInfo info = PDFOCRTextLayerWriter::readLayerInfo(output.data(), 0);
    QVERIFY(info.isPresent && info.fingerprintMatches);
    QCOMPARE(getLayerText(output.data(), 0), QStringLiteral("Hello world"));

    std::map<PDFInteger, QByteArray> fingerprints;
    QVERIFY(plan.outcome->getWrittenFingerprints(&fingerprints));
    QCOMPARE(fingerprints.at(0), PDFOCRPagePreparer::computePageFingerprint(output.data(), 0));

    // /P 1: the planner refuses (frames 114, 115), and a plan made around it is refused by the
    // processor - the document is never changed
    const PDFDocumentPointer locked = createSignedDocument(createDocument({ 1 }), 1);
    PDFOCRDocumentState lockedState(nullptr);
    setUp(&lockedState, locked);
    QVERIFY(setResult(&lockedState, createResult(locked.data(), 0, getWords())));
    lockedState.setCheckedPages({ 0 });
    QCOMPARE(PDFOCRApplyPlanner::forecast(&lockedState, PDFOCRApplyRequest()).outcome.reason, PDFOCRApplyPlanner::getCertifiedNoChangesText());

    PDFOCRToolPlan forged = plan;
    forged.ticket = lockedState.createPlanTicket();
    forged.outcome = std::make_shared<PDFOCRApplyOutcome>();
    PDFOCRApplyWork forgedWork = *std::any_cast<PDFOCRApplyWork>(&plan.work);
    forgedWork.facts = lockedState.getFacts();
    forged.work = forgedWork;
    const PDFDocumentToolResult refused = run(forged, locked);
    QCOMPARE(refused.status, PDFDocumentToolResultStatus::Failed);
    QVERIFY(refused.documents.empty());
    QVERIFY(!forged.outcome->getWrittenFingerprints(nullptr));
}

void OCRApplyTest::toolConformanceAndTagged()
{
    // Frame 93: PDF/A is not kept by a document with a new text layer - the result does not
    // declare it (ISO 32000-2, 14.3.2), says so, and a tagged document gets an artifact layer (14.8.2.2)
    const PDFDocumentPointer document = createConformingTaggedDocument(createDocument({ 1 }));
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(state.getFacts().isTagged);
    QCOMPARE(state.getFacts().conformanceDeclarations.size(), 1);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });

    const PDFDocumentToolResult result = run(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()), document);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocumentPointer output = getOutput(result);
    QVERIFY(PDFOCRPagePreparer::hasConformanceDeclaration(document.data(), nullptr));
    QVERIFY(!PDFOCRPagePreparer::hasConformanceDeclaration(output.data(), nullptr));
    QCOMPARE(result.data.value(QStringLiteral("conformanceRemoved")).toArray().size(), 1);
    QVERIFY(!getFact(result, QStringLiteral("conformance")).isEmpty());
    QVERIFY(std::any_of(result.steps.cbegin(), result.steps.cend(), [](const PDFDocumentToolStep& step) { return step.state == PDFDocumentToolStep::State::Warning && step.text.contains(QStringLiteral("ordinary PDF")); }));
    QVERIFY(!getFact(result, QStringLiteral("tagged")).isEmpty());
    QCOMPARE(result.documents.front().flags, PDFModifiedDocument::ModificationFlags(PDFModifiedDocument::Reset));
    QCOMPARE(getLayerText(output.data(), 0), QStringLiteral("Hello world"));
}

void OCRApplyTest::toolWithoutCopyContentNoRecognizedText()
{
    // Decision D: without CopyContent (ISO 32000-2, Table 22, bit 5) no recognized word leaves the
    // document through the result - not in a note of the writer, not in an error
    const PDFDocumentPointer document = createDocument({ 1 });

    // A note of the writer quotes a word: "Wide" is drawn with an extreme horizontal scaling
    std::vector<std::pair<QString, QRectF>> words = getWords();
    words.emplace_back(QStringLiteral("Wide"), QRectF(5, 80, 190, 5));
    for (const bool canCopyContent : { true, false })
    {
        PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), QString());
        facts.canCopyContent = canCopyContent;
        PDFOCRDocumentState state(nullptr);
        setUp(&state, document, facts);
        QVERIFY(setResult(&state, createResult(document.data(), 0, words)));
        state.setCheckedPages({ 0 });

        const PDFDocumentToolResult result = run(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()), document);
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QCOMPARE(getAllTexts(result).contains(QStringLiteral("Wide")), canCopyContent);
        QVERIFY(!getAllTexts(result).contains(QStringLiteral("Hello")));
        QCOMPARE(getLayerText(getOutput(result).data(), 0), QStringLiteral("Hello world Wide"));
    }

    // The error of the writer quotes the word over the existing text of the page
    for (const bool canCopyContent : { true, false })
    {
        PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), QString());
        facts.canCopyContent = canCopyContent;
        PDFOCRDocumentState state(nullptr);
        setUp(&state, document, facts);
        PDFOCRPageAnalysis analysis;
        analysis.textRectangles.push_back(QRectF(15, 35, 70, 30));
        QVERIFY(state.setPageAnalysis(state.getRevision(), 0, analysis));
        QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
        state.setCheckedPages({ 0 });

        const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
        const PDFDocumentToolResult result = run(plan, document);
        QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
        QVERIFY(result.documents.empty());
        QCOMPARE(getAllTexts(result).contains(QStringLiteral("Hello")), canCopyContent);
        QVERIFY(!plan.outcome->getWrittenFingerprints(nullptr));
    }
}

void OCRApplyTest::toolRemovesTheLayer()
{
    // Frames 112, 113: the layer written by an apply is removed again; the page is the page before
    // the apply (its fingerprint leaves out only the verified streams of the own layer). A checked
    // page without the layer is counted, it is no error.
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    state.setCheckedPages({ 0, 1 });
    const PDFDocumentToolResult written = run(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()), document);
    QVERIFY2(written.isSuccess(), qPrintable(written.message));
    const PDFDocumentPointer withLayer = getOutput(written);

    // The revision of the written document: page 1 has the layer by its analysis, page 3 is not
    // analyzed (tried, it has none)
    PDFOCRDocumentState removalState(nullptr);
    setUp(&removalState, withLayer);
    PDFOCRPageAnalysis ownLayer;
    ownLayer.hasOwnOCRLayer = true;
    QVERIFY(removalState.setPageAnalysis(removalState.getRevision(), 0, ownLayer));

    // The result of page 1 matches its page (R10c-1: only such a result is bound again)
    QVERIFY(setResult(&removalState, createResult(withLayer.data(), 0, getWords())));
    QVERIFY(removalState.setPageFingerprint(removalState.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(withLayer.data(), 0)));
    QCOMPARE(removalState.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    removalState.setCheckedPages({ 0, 2 });
    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&removalState, removal);
    QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::RemoveLayer);

    const PDFDocumentToolResult result = run(plan, withLayer);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocumentPointer output = getOutput(result);
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(output.data(), 0).isPresent);
    QVERIFY(getLayerText(output.data(), 0).isEmpty());
    QCOMPARE(PDFOCRPagePreparer::computePageFingerprint(output.data(), 0), PDFOCRPagePreparer::computePageFingerprint(document.data(), 0));

    // Page 2 was not checked: its layer stays
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(output.data(), 1).fingerprintMatches);

    QCOMPARE(getFact(result, QStringLiteral("pages")), QStringLiteral("1"));
    QCOMPARE(getFact(result, QStringLiteral("notChanged")), QStringLiteral("3: %1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::NoOwnLayer)));
    QCOMPARE(result.data.value(QStringLiteral("removedPages")).toArray(), QJsonArray({ 1 }));
    QCOMPARE(result.documents.front().suggestedFileName, QStringLiteral("Scan.pdf"));

    // A removal reports the fingerprints of the pages it changed (R10a-5): the page of the result is
    // the page before the apply again
    std::map<PDFInteger, QByteArray> removedFingerprints;
    QVERIFY(plan.outcome->getWrittenFingerprints(&removedFingerprints));
    QCOMPARE(removedFingerprints.size(), size_t(1));
    QCOMPARE(removedFingerprints.at(0), PDFOCRPagePreparer::computePageFingerprint(document.data(), 0));

    // Only pages without the layer: nothing to remove, nothing changed
    removalState.setCheckedPages({ 2 });
    const PDFOCRToolPlan nothingPlan = PDFOCRApplyPlanner::createPlan(&removalState, removal);
    const PDFDocumentToolResult nothing = run(nothingPlan, withLayer);
    QCOMPARE(nothing.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(nothing.message, PDFOCRApplyPlanner::getNoLayerToRemoveText());
    QVERIFY(nothing.documents.empty());
    QVERIFY(!nothingPlan.outcome->getWrittenFingerprints(nullptr));
}

PDFDocumentPointer OCRApplyTest::createDocumentWithLexicalError(int count, PDFInteger brokenPage)
{
    std::vector<int> seeds;
    for (int i = 0; i < count; ++i)
    {
        seeds.push_back(i + 1);
    }
    const PDFDocumentPointer document = createDocument(seeds);
    PDFDocumentBuilder builder(document.data());

    // The image of the page and a literal string, which never ends (7.3.4.2)
    const QByteArray content("q 200 0 0 100 0 0 cm /Im1 Do Q (never ends");
    PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
    const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(content))));
    PDFDictionaryBuilder page;
    page.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
    builder.mergeTo(document->getCatalog()->getPage(size_t(brokenPage))->getPageReference(), PDFObject::createDictionary(std::move(page)));
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

void OCRApplyTest::stateRemovalKeepsResultsWritable()
{
    // R10a-5: Apply (Keep) and Remove Layer (Keep) - the results of the removed pages are bound to
    // the content they were recognized on again: Matching, writable, NOT applied
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    state.setCheckedPages({ 0, 1 });

    // The apply, its revision
    const PDFOCRToolPlan applyPlan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    const PDFDocumentToolResult written = run(applyPlan, document);
    QVERIFY2(written.isSuccess(), qPrintable(written.message));
    std::map<PDFInteger, QByteArray> writtenFingerprints;
    QVERIFY(applyPlan.outcome->getWrittenFingerprints(&writtenFingerprints));
    const PDFDocumentPointer withLayer = getOutput(written);
    state.setAppliedRevision(createEnvironment(withLayer), PDFOCRDocumentFacts::create(withLayer.data(), QString()), writtenFingerprints);
    QVERIFY(!state.hasUnappliedResults());

    // The removal of the layer of page 1, its revision
    PDFOCRPageAnalysis ownLayer;
    ownLayer.hasOwnOCRLayer = true;
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, ownLayer));
    state.setCheckedPages({ 0 });
    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRToolPlan removalPlan = PDFOCRApplyPlanner::createPlan(&state, removal);
    QCOMPARE(removalPlan.kind, PDFOCRToolPlan::Kind::RemoveLayer);
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    const PDFDocumentToolResult removed = run(removalPlan, withLayer);
    QVERIFY2(removed.isSuccess(), qPrintable(removed.message));
    std::map<PDFInteger, QByteArray> changedFingerprints;
    QVERIFY(removalPlan.outcome->getWrittenFingerprints(&changedFingerprints));
    const PDFDocumentPointer withoutLayer = getOutput(removed);
    state.setRemovedRevision(createEnvironment(withoutLayer), PDFOCRDocumentFacts::create(withoutLayer.data(), QString()), changedFingerprints);
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);

    // Page 1 matches its content (the content of the recognition), is not applied and can be written
    // again; the page pass of the new revision agrees
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QVERIFY(state.hasUnappliedResults());
    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(withoutLayer.data(), 0)));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getSession()->getPage(0)->state, PDFOCRPageState::Done);
    state.setCheckedPages({ 0 });
    QCOMPARE(PDFOCRApplyPlanner::getPagesToWrite(&state, PDFOCRApplyRequest()), std::vector<PDFInteger>({ 0 }));

    // Page 2 keeps its layer (its content is the written one): when every page matches, the results
    // are still not all in the document - the result of page 1 is not (the removal is no apply)
    state.setPageFingerprint(state.getRevision(), 1, PDFOCRPagePreparer::computePageFingerprint(withoutLayer.data(), 1));
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Matching);
    QVERIFY(state.hasUnappliedResults());
    QVERIFY(state.refusesOutsideChanges());
}

void OCRApplyTest::stateFailedRecordAfterApply()
{
    // Old finding 1: after an apply only a record that can be written makes the results unapplied -
    // a page that failed, was canceled or skipped asks nothing at leaving and defers no reload
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    const PDFDocumentToolResult written = run(plan, document);
    QVERIFY2(written.isSuccess(), qPrintable(written.message));
    std::map<PDFInteger, QByteArray> fingerprints;
    QVERIFY(plan.outcome->getWrittenFingerprints(&fingerprints));
    state.setAppliedRevision(createEnvironment(getOutput(written)), PDFOCRDocumentFacts::create(getOutput(written).data(), QString()), fingerprints);
    QVERIFY(!state.hasUnappliedResults());
    QVERIFY(!state.refusesOutsideChanges());

    for (const PDFOCRPageState pageState : { PDFOCRPageState::Error, PDFOCRPageState::Canceled, PDFOCRPageState::Skipped })
    {
        PDFOCRPageResult record;
        record.pageIndex = 1;
        record.state = pageState;
        QVERIFY(state.setPageResult(state.getRevision(), record));
        QVERIFY(!state.hasUnappliedResults());
        QVERIFY(!state.refusesOutsideChanges());
    }

    // A result that can be written is not in the document
    QVERIFY(state.setPageResult(state.getRevision(), createResult(getOutput(written).data(), 2, getWords())));
    QVERIFY(state.hasUnappliedResults());
}

void OCRApplyTest::toolWriteProgress()
{
    // K1, frame 86: the write counts its pages ("page 31 of 43") - one part of a step per written page,
    // counted in the outcome too (the page of the tool reads it)
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(setResult(&state, createResult(document.data(), i, getWords())));
    }
    state.setCheckedPages({ 0, 1, 2 });
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QCOMPARE(plan.outcome->getWrittenPageCount(), 0);

    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    input.fileName = QStringLiteral("Scan.pdf");
    context.documents.push_back(input);
    QVariantMap parameters;
    parameters.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(plan.kind));
    OCRApplyCountingSink sink;
    const PDFDocumentToolResult result = PDFDocumentToolOcr(plan).run(context, parameters, nullptr, &sink);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(sink.getCount(), 3);
    QCOMPARE(sink.getSteps(), 3);
    QVERIFY(sink.getFinishes() >= 1);
    QCOMPARE(plan.outcome->getWrittenPageCount(), 3);
    QCOMPARE(plan.outcome->getPageCount(), 3);

    // R10c-4: with the compression the count goes through the compression too - still one step per page
    {
        const PDFDocumentPointer flat = createDocument({ 1, 2, 3 }, 64, true);
        PDFOCRDocumentState losslessState(nullptr);
        setUp(&losslessState, flat);
        for (PDFInteger i = 0; i < 3; ++i)
        {
            QVERIFY(setResult(&losslessState, createResult(flat.data(), i, getWords())));
        }
        losslessState.setCheckedPages({ 0, 1, 2 });
        PDFOCRConfiguration configuration = losslessState.getSession()->getConfiguration();
        configuration.compression.mode = PDFOCRCompressionMode::Lossless;
        losslessState.getSession()->setConfiguration(configuration);
        const PDFOCRToolPlan losslessPlan = PDFOCRApplyPlanner::createPlan(&losslessState, PDFOCRApplyRequest());
        PDFDocumentToolContext losslessContext;
        PDFDocumentToolInputDocument losslessInput;
        losslessInput.document = flat;
        losslessInput.fileName = QStringLiteral("Scan.pdf");
        losslessContext.documents.push_back(losslessInput);
        OCRApplyCountingSink losslessSink;
        const PDFDocumentToolResult losslessResult = PDFDocumentToolOcr(losslessPlan).run(losslessContext, parameters, nullptr, &losslessSink);
        QVERIFY2(losslessResult.isSuccess(), qPrintable(losslessResult.message));
        QCOMPARE(losslessResult.data.value(QStringLiteral("compression")).toString(), QStringLiteral("lossless"));
        QCOMPARE(losslessSink.getCount(), 3);
        QCOMPARE(losslessSink.getSteps(), 3);
        QCOMPARE(losslessPlan.outcome->getWrittenPageCount(), 3);
    }

    // The old callers of the processor without a progress write the same
    const PDFOCRApplyWork* work = std::any_cast<PDFOCRApplyWork>(&plan.work);
    const PDFOCRApplyProcessor::Result direct = PDFOCRApplyProcessor::execute(work->facts.createContext(document.data()), work->processorPlan, nullptr);
    QVERIFY(direct.isSuccess());
    QCOMPARE(direct.report.writtenPages, std::vector<PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(direct.failedPageIndex, PDFInteger(-1));
}

void OCRApplyTest::toolFailedPage()
{
    // K1, frame 94: the written layer of page 2 fails its validation (its content has a lexical error
    // no isolation balances): the result names the page, the processor its index; without the page the
    // write goes through
    const PDFDocumentPointer document = createDocumentWithLexicalError(3, 1);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(setResult(&state, createResult(document.data(), i, getWords())));
    }
    state.setCheckedPages({ 0, 1, 2 });
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    const PDFDocumentToolResult failed = run(plan, document);
    QCOMPARE(failed.status, PDFDocumentToolResultStatus::Failed);
    QVERIFY(failed.documents.empty());
    QCOMPARE(failed.data.value(QLatin1String(PDFDocumentToolOcr::DATA_FAILED_PAGE)).toInteger(), qint64(2));
    QVERIFY(!plan.outcome->getWrittenFingerprints(nullptr));

    const PDFOCRApplyWork* work = std::any_cast<PDFOCRApplyWork>(&plan.work);
    const PDFOCRApplyProcessor::Result direct = PDFOCRApplyProcessor::execute(work->facts.createContext(document.data()), work->processorPlan, nullptr);
    QVERIFY(!direct.isSuccess());
    QCOMPARE(direct.failedPageIndex, PDFInteger(1));

    // R10c-8, frame 94: the detail of the validation in a field of its own - here the content of the page after the
    // write is not valid (the lexical error), the parser says why; the message of the result is not the detail
    QVERIFY2(direct.errorMessage.startsWith(QStringLiteral("The content of the page 2 is not valid after writing the text layer: ")), qPrintable(direct.errorMessage));
    QCOMPARE(direct.failedPageDetail, direct.errorMessage);
    QCOMPARE(failed.data.value(QLatin1String(PDFDocumentToolOcr::DATA_FAILED_DETAIL)).toString(), direct.failedPageDetail);
    QVERIFY(failed.message != direct.failedPageDetail);

    // Uncheck Page 2 and Retry: the plan again without it writes the other pages
    state.setPageChecked(1, false);
    const PDFDocumentToolResult retried = run(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()), document);
    QVERIFY2(retried.isSuccess(), qPrintable(retried.message));
    QCOMPARE(retried.data.value(QStringLiteral("writtenPages")).toArray(), QJsonArray({ 1, 3 }));
}

void OCRApplyTest::toolAbandonedPlanWritesNothing()
{
    // R10a-17: the page gave the plan up (the shell's run started while the tool was busy): the run
    // writes nothing
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    state.setCheckedPages({ 0 });
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QVERIFY(!plan.outcome->isAbandoned());
    plan.outcome->abandon();
    QVERIFY(plan.outcome->isAbandoned());
    const PDFDocumentToolResult result = run(plan, document);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(result.message, PDFDocumentToolOcr::getAbandonedPlanText());
    QVERIFY(result.documents.empty());
    QVERIFY(!plan.outcome->getWrittenFingerprints(nullptr));
}

PDFDocumentPointer OCRApplyTest::addStamp(const PDFDocumentPointer& document, PDFInteger pageIndex)
{
    PDFDocumentBuilder builder(document.data());
    const QByteArray content("q 0 0 1 rg 10 10 20 20 re f Q");
    PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
    const PDFObjectReference stampReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(content))));

    // The contents of the page (ISO 32000-2, 7.7.3.3, Table 31: an array of streams) and the stamp
    PDFArrayBuilder contents;
    for (const PDFObjectReference reference : PDFOCRTextLayerWriter::getPageContentReferences(document.data(), pageIndex))
    {
        contents.appendItem(PDFObject::createReference(reference));
    }
    contents.appendItem(PDFObject::createReference(stampReference));
    PDFDictionaryBuilder page;
    page.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createArray(std::move(contents)));
    builder.mergeTo(document->getCatalog()->getPage(size_t(pageIndex))->getPageReference(), PDFObject::createDictionary(std::move(page)));
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

void OCRApplyTest::stateRemovalKeepsChangedResults()
{
    // R10c-1: Apply (Keep); another program stamps page 1 and keeps its text layer (the tab reloads);
    // Remove Layer (Keep) of pages 1 and 2. The result of page 1 was recognized on the content
    // before the stamp: it stays Changed and is never written over the stamped page. The result of
    // page 2 matched its page: it matches the content without the layer (R10a-5).
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    state.setCheckedPages({ 0, 1 });
    const PDFOCRToolPlan applyPlan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    const PDFDocumentToolResult written = run(applyPlan, document);
    QVERIFY2(written.isSuccess(), qPrintable(written.message));
    std::map<PDFInteger, QByteArray> writtenFingerprints;
    QVERIFY(applyPlan.outcome->getWrittenFingerprints(&writtenFingerprints));
    const PDFDocumentPointer withLayer = getOutput(written);
    state.setAppliedRevision(createEnvironment(withLayer), PDFOCRDocumentFacts::create(withLayer.data(), QString()), writtenFingerprints);

    // The stamp: the layer of page 1 is still there, the content of the page is another one
    const PDFDocumentPointer stamped = addStamp(withLayer, 0);
    QVERIFY(PDFOCRTextLayerWriter::readLayerInfo(stamped.data(), 0).isPresent);
    QVERIFY(PDFOCRPagePreparer::computePageFingerprint(stamped.data(), 0) != PDFOCRPagePreparer::computePageFingerprint(withLayer.data(), 0));
    setUp(&state, stamped);
    for (PDFInteger i = 0; i < 2; ++i)
    {
        QVERIFY(state.setPageFingerprint(state.getRevision(), i, PDFOCRPagePreparer::computePageFingerprint(stamped.data(), i)));
    }
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Matching);

    // The removal of the layers of both pages
    PDFOCRPageAnalysis ownLayer;
    ownLayer.hasOwnOCRLayer = true;
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, ownLayer));
    QVERIFY(state.setPageAnalysis(state.getRevision(), 1, ownLayer));
    state.setCheckedPages({ 0, 1 });
    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRToolPlan removalPlan = PDFOCRApplyPlanner::createPlan(&state, removal);
    QCOMPARE(removalPlan.kind, PDFOCRToolPlan::Kind::RemoveLayer);
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    const PDFDocumentToolResult removed = run(removalPlan, stamped);
    QVERIFY2(removed.isSuccess(), qPrintable(removed.message));
    QCOMPARE(removed.data.value(QStringLiteral("removedPages")).toArray(), QJsonArray({ 1, 2 }));
    const PDFDocumentPointer withoutLayer = getOutput(removed);
    QVERIFY(!PDFOCRTextLayerWriter::readLayerInfo(withoutLayer.data(), 0).isPresent);

    // Only the page whose result matched is bound to its content without the layer
    std::map<PDFInteger, QByteArray> changedFingerprints;
    QVERIFY(removalPlan.outcome->getWrittenFingerprints(&changedFingerprints));
    QCOMPARE(changedFingerprints.size(), size_t(1));
    QCOMPARE(changedFingerprints.at(1), PDFOCRPagePreparer::computePageFingerprint(document.data(), 1));
    state.setRemovedRevision(createEnvironment(withoutLayer), PDFOCRDocumentFacts::create(withoutLayer.data(), QString()), changedFingerprints);
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(state.getResultMatch(0) != PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Matching);

    // The page pass of the new revision: page 1 is the stamped content without the layer - Changed
    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(withoutLayer.data(), 0)));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);

    // "Apply to PDF" of both pages writes page 2 only; page 1 is outdated
    state.setCheckedPages({ 0, 1 });
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 1 }));
    QCOMPARE(describe(forecast.skipped), QStringList({ QStringLiteral("1:%1").arg(PDFOCRApplyPlanner::getSkipReasonText(PDFOCRApplySkipReason::Outdated)) }));
    const PDFDocumentToolResult rewritten = run(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()), withoutLayer);
    QVERIFY2(rewritten.isSuccess(), qPrintable(rewritten.message));
    QCOMPARE(rewritten.data.value(QStringLiteral("writtenPages")).toArray(), QJsonArray({ 2 }));
    QVERIFY(getLayerText(getOutput(rewritten).data(), 0).isEmpty());
}

void OCRApplyTest::toolAbandonedWhileWriting()
{
    // R10c-7: the page gives the plan up after the run passed its first check (the shell's run had
    // started while the tool was busy) - the apply and the removal return no document and leave
    // the outcome empty: nothing is applied
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    QVERIFY(setResult(&state, createResult(document.data(), 0, getWords())));
    QVERIFY(setResult(&state, createResult(document.data(), 1, getWords())));
    state.setCheckedPages({ 0, 1 });

    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    input.fileName = QStringLiteral("Scan.pdf");
    context.documents.push_back(input);

    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::Apply);
    QVariantMap parameters;
    parameters.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(plan.kind));
    OCRApplyAbandoningSink sink(plan.outcome);
    const PDFDocumentToolResult result = PDFDocumentToolOcr(plan).run(context, parameters, nullptr, &sink);
    QVERIFY(sink.getStarts() > 0);
    QVERIFY(plan.outcome->isAbandoned());
    QCOMPARE(result.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(result.message, PDFDocumentToolOcr::getAbandonedPlanText());
    QVERIFY(result.documents.empty());
    QVERIFY(!plan.outcome->getWrittenFingerprints(nullptr));

    // Given up when the run ends its phases (after its check before the outcome): the run returns no document - the
    // page, which reads the outcome only with a document of the run, applies nothing
    const PDFOCRToolPlan latePlan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    OCRApplyAbandoningSink lateSink(latePlan.outcome, true);
    const PDFDocumentToolResult late = PDFDocumentToolOcr(latePlan).run(context, parameters, nullptr, &lateSink);
    QVERIFY(lateSink.getEnds() > 0);
    QVERIFY(latePlan.outcome->isAbandoned());
    QCOMPARE(late.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(late.message, PDFDocumentToolOcr::getAbandonedPlanText());
    QVERIFY(late.documents.empty());

    // The removal of the layer written by an ordinary apply
    const PDFDocumentToolResult written = run(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()), document);
    QVERIFY2(written.isSuccess(), qPrintable(written.message));
    const PDFDocumentPointer withLayer = getOutput(written);
    PDFOCRDocumentState removalState(nullptr);
    setUp(&removalState, withLayer);
    QVERIFY(setResult(&removalState, createResult(withLayer.data(), 0, getWords())));
    QVERIFY(removalState.setPageFingerprint(removalState.getRevision(), 0, PDFOCRPagePreparer::computePageFingerprint(withLayer.data(), 0)));
    removalState.setCheckedPages({ 0 });
    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRToolPlan removalPlan = PDFOCRApplyPlanner::createPlan(&removalState, removal);
    QCOMPARE(removalPlan.kind, PDFOCRToolPlan::Kind::RemoveLayer);

    PDFDocumentToolContext removalContext;
    input.document = withLayer;
    removalContext.documents.push_back(input);
    QVariantMap removalParameters;
    removalParameters.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(removalPlan.kind));
    OCRApplyAbandoningSink removalSink(removalPlan.outcome);
    const PDFDocumentToolResult removed = PDFDocumentToolOcr(removalPlan).run(removalContext, removalParameters, nullptr, &removalSink);
    QVERIFY(removalSink.getStarts() > 0);
    QCOMPARE(removed.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(removed.message, PDFDocumentToolOcr::getAbandonedPlanText());
    QVERIFY(removed.documents.empty());
    QVERIFY(!removalPlan.outcome->getWrittenFingerprints(nullptr));
}

void OCRApplyTest::toolWriteProgressBeforeTheValidation()
{
    // R10c-4: the count moves while the pages are written, not only in the validation at the end. Page 1 of three
    // fails the validation, the first page the validation checks: every step the run made was made while the
    // layers were written. Two per-page passes without the compression (the writer, the validation), each a half of
    // a page: the three written pages are one and a half pages - one step.
    const PDFDocumentPointer document = createDocumentWithLexicalError(3, 0);
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(setResult(&state, createResult(document.data(), i, getWords())));
    }
    state.setCheckedPages({ 0, 1, 2 });
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());

    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    input.fileName = QStringLiteral("Scan.pdf");
    context.documents.push_back(input);
    QVariantMap parameters;
    parameters.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(plan.kind));
    OCRApplyCountingSink sink;
    const PDFDocumentToolResult result = PDFDocumentToolOcr(plan).run(context, parameters, nullptr, &sink);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.data.value(QLatin1String(PDFDocumentToolOcr::DATA_FAILED_PAGE)).toInteger(), qint64(1));
    QCOMPARE(sink.getCount(), 3);
    QCOMPARE(sink.getSteps(), 1);
    QCOMPARE(plan.outcome->getPageCount(), 3);
    QCOMPARE(plan.outcome->getWrittenPageCount(), 1);
}

void OCRApplyTest::plannerExcludedPages()
{
    // R10c-2: an excluded page is never written - neither checked nor when every page with a result is taken (frame 89)
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    PDFOCRDocumentState state(nullptr);
    setUp(&state, document);
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(setResult(&state, createResult(document.data(), i, getWords())));
    }

    // Pages 1 and 2 checked, page 2 excluded: page 1
    state.setCheckedPages({ 0, 1 });
    PDFOCRApplyRequest request;
    request.excludedPages = { 1 };
    PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, request);
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0 }));
    QVERIFY(!forecast.usedAllResults);
    QCOMPARE(forecast.requestedPageCount, 1);

    // Only page 2 checked and excluded: every other page with a result (frame 89)
    state.setCheckedPages({ 1 });
    forecast = PDFOCRApplyPlanner::forecast(&state, request);
    QVERIFY(forecast.outcome.isDone());
    QVERIFY(forecast.usedAllResults);
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 2 }));
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, request);
    QCOMPARE(std::any_cast<PDFOCRApplyWork>(&plan.work)->processorPlan.getPages(), std::vector<PDFInteger>({ 0, 2 }));

    // Nothing checked, every page with a result excluded: nothing to write
    state.setCheckedPages({ });
    request.excludedPages = { 0, 1, 2 };
    forecast = PDFOCRApplyPlanner::forecast(&state, request);
    QCOMPARE(forecast.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(forecast.outcome.reason, PDFOCRApplyPlanner::getNothingToWriteText());
    QVERIFY(forecast.pagesToWrite.empty());
    QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, request).kind, PDFOCRToolPlan::Kind::None);
}

QTEST_MAIN(OCRApplyTest)

#include "tst_ocrapplytest.moc"
