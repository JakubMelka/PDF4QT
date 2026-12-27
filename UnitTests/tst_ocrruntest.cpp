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

// The parts of the tool Recognize Text built by the package RUN of stage O2: the planning of a run
// (a pure function of hand-written input), the language list, the background pass over the pages
// and the run over the runtime. The recognition rows use the test engine of the core; no row
// reads a file outside of its temporary folder and none needs a real engine.

#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfocrapplyplan.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrexport.h"
#include "pdfocrheadlessrun.h"
#include "pdfocrlanguages.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrpagepass.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrparts.h"
#include "pdfocrproject.h"
#include "pdfocrregionedits.h"
#include "pdfocrrerun.h"
#include "pdfocrreviewedits.h"
#include "pdfocrrun.h"
#include "pdfocrrunplanner.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"
#include "pdfocrtextlayerwriter.h"
#include "testocrengine.h"

#include <QtTest>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QMutex>
#include <QPainter>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>

using namespace pdf;

/// The test engine under the identifier of the engine with managed models: the planning and the
/// preparation check the models of the runtime for it, the recognition is the test engine's
class OCRRunManagedEngineFactory : public pdftest::TestOcrEngineFactory
{
public:
    virtual QString getIdentifier() const override { return QStringLiteral("tesseract"); }
    virtual bool usesManagedModels() const override { return true; }
};

/// What a row records of the activity of the state at each change of the phase
struct OCRRunActivityLog
{
    std::vector<PDFOCRActivity> activities;
};

class OCRRunTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    // The planning (a pure function)
    void plannerRefusals();
    void plannerRefusalOfAKeptPlan();
    void plannerRegionConflicts();
    void plannerExistingText_data();
    void plannerExistingText();
    void plannerCorrectedPages();
    void plannerReviewOnlyInheritance();
    void plannerTooLarge();
    void plannerLanguageUnion();
    void plannerExportOnly();
    void plannerInputFromState();
    void plannerModelsOfRuntime();

    // The language list
    void languageList();
    void languageListWithoutManagedModels();

    // The page pass
    void passFactsAndFingerprints();
    void passVisibleFirst();
    void passThumbnails();
    void passNewRevision();
    void passOwnLayer();
    void passOwnLayerBesideUnappliedResults();
    void passSelections();
    void passEstimate();
    void passSkew();
    void passDocumentFingerprintRule();

    // The run
    void runRecognizesPages();
    void runAnalyzesFirst();
    void runAnalysisSkipsEverything();
    void runRefusals();
    void runStopDuringRecognition();
    void runStopKeepsPreviousResults();
    void runStopDuringPreparation();
    void runPageError();
    void runMissingModel();
    void runAbandon();
    void runNewRevision();
    void runRuntimeEnd_data();
    void runRuntimeEnd();

    // The fixes after the reviews R10a / R10b
    void runPagesOfTheRun();
    void runPlanIsTheJob();
    void runGenerationInSlot();
    void runDroppedWorkDoesNotWait();
    void runProgressWithEarlyFailures();
    void runJobDisconnected();
    void canvasPreprocessingChanged();
    void passThumbnailBytes();

    // The fixes after the control review R10c
    void runRestoredPages();
    void runRegionsOfTheStart();

    // A large document
    void twoThousandPages();

    // Stage O3, package RERUN: the worker count of the progress and the rerun of a word, a line and a
    // corrected page
    void runProgressWorkerCount();
    void rerunWordReplacesTheWord();
    void rerunRegionReplacesItsBlocks();
    void rerunRegionTakesTheTextItCovers();
    void rerunRegionChangedAfterTheRerun();
    void rerunRegionKeepsTheReadingOrder();
    void rerunRegionCutsALine();
    void rerunLineKeepCurrent();
    void rerunNothingFound();
    void rerunRefusals();
    void rerunMissingModel();
    void rerunStop();
    void rerunCancelEmitsOnlyTheState();
    void rerunNewRevision();
    void rerunTextChangedBeforeTheChoice();
    void rerunComparePages();
    void rerunCompareFunction();
    void rerunCompareBounds();

    // The fixes after the reviews R11a / R11b (stage O3, FX11a)
    void rerunPageReplaceUndoesTheFlag();
    void runPagesInWorkFromTheStart();
    void rerunAreaOfTheBox();
    void rerunLostReviewsOfAPage();
    void rerunRuntimeShutDown();
    void rerunLineAboveTheBound();
    void runDropsOlderCandidates();
    void rerunComparePageWithoutStart();

    // The fixes after the review R11c (stage O3, FX11c)
    void finalPlanReleasesSkippedPages();

    // Stage O6 (package BATCHCORE): finding F-2 of stage O4 (SECURITY_TODO 108)
    void runPerspectiveOfAProject();
    void rerunPerspectiveOfAProject();
    void canvasPerspectiveOfAProject();
    void startsRefusedUnderAnImport();

private:
    /// Corners of a perspective on the page of createDocument that pass validatePerspective but fail J-3
    static PDFOCRQuad createTooLargePerspective();

    /// One page of \p count pages has a result of one line of \p texts (words 25 wide, 30 apart, in
    /// the page of createDocument)
    static PDFOCRPageResult createLineResult(PDFInteger pageIndex, const QStringList& texts);

    /// The id of the first word of the text on the page (0 = none)
    static int findWordId(const PDFOCRDocumentState& state, PDFInteger pageIndex, const QString& text);

    /// The texts of the words of the page in the reading order
    static QStringList getWordTexts(const PDFOCRDocumentState& state, PDFInteger pageIndex);

    /// The handler of the test engine for the rerun rows: the layout SingleWord answers \p wordText,
    /// SingleLine \p lineText (an empty text: no word), anything else "recognized line"; the
    /// configurations the engine saw are recorded. Waits like setHandler (m_allowed).
    void setRerunHandler(const QString& wordText, const QString& lineText);

    /// R12c-1: a page of ONE block (regionId -1) of the lines of \p lines, line i at y 5 + 18 i (12 pt high),
    /// the words of a line at x 5, 45, 85, ... (30 pt wide); then the region \p regionRect added, rerun and
    /// accepted. \returns the id of the region (0 = a step failed)
    int rerunRegionOverOneBlock(PDFOCRDocumentState& state, PDFOCRRuntime* runtime, const std::vector<QStringList>& lines, const QRectF& regionRect);

    /// The configurations the engine saw since setRerunHandler
    std::vector<PDFOCRConfiguration> getSeenConfigurations();

    /// The time limit of a wait, scaled by PDF4QT_TEST_TIMEOUT_FACTOR
    static int timeout(int milliseconds = 30000);

    /// A document of pages with one small image each; equal seeds = equal pages
    static PDFDocumentPointer createDocument(const std::vector<int>& pageSeeds, QSizeF pageSize = QSizeF(200, 100), int imageSide = 8);

    /// A document of \p count pages with images of different content
    static PDFDocumentPointer createDocument(int count, QSizeF pageSize = QSizeF(200, 100), int imageSide = 8);

    /// A document of one page with the image (scaled to the page)
    static PDFDocumentPointer createImageDocument(const QImage& image, QSizeF pageSize);

    /// A document of \p count pages, whose page \p brokenPage has a content stream, which cannot be
    /// decoded (Flate over bytes that are no zlib data: ISO 32000-2, 7.4.4 - the decoder throws)
    static PDFDocumentPointer createDocumentWithBrokenPage(int count, PDFInteger brokenPage);

    /// Occupies every thread of the global pool until \p release is set: a task started meanwhile waits
    /// in the queue of the pool. \returns all threads are occupied
    static bool blockGlobalPool(std::atomic<bool>* release, std::atomic<int>* blocked);

    /// The document written into bytes and read back
    static PDFDocumentPointer roundTrip(const PDFDocument& document);

    /// The document with an own text layer on the page (one word)
    static PDFDocumentPointer addOwnLayer(const PDFDocument& document, PDFInteger pageIndex, const QString& text);

    static PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);

    /// A result of the page bound to the fingerprint, with one word
    static PDFOCRPageResult createResult(PDFInteger pageIndex, const QByteArray& fingerprint, const QString& text, double confidence = 95.0);

    /// A valid input of a plan: a ticket, the test engine, the language "eng"
    static PDFOCRRunPlanInput createValidInput();

    /// One analyzed page of a plan input
    static PDFOCRRunPageInput createPage(PDFInteger pageIndex, PDFOCRPageContentClass contentClass);

    /// The configuration of the recognition rows: the test engine, one worker, 150 DPI
    static PDFOCRConfiguration createConfiguration(int workerCount = 1);

    /// The runtime of a test (its model folders in the temporary folder)
    std::unique_ptr<PDFOCRRuntime> createRuntime(const QString& name);

    /// The state of a document with the configuration of the recognition rows
    static void setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document, int workerCount = 1);

    /// The page pass to its end
    bool runPass(PDFOCRDocumentState& state);

    /// The plan of all pages of the state (with the runtime)
    static PDFOCRRunPlan createPlan(PDFOCRDocumentState& state, const PDFOCRRuntime* runtime, const PDFOCRRunPolicy& policy = PDFOCRRunPolicy());

    /// Records the activity at each change of the phase
    static void logActivities(PDFOCRDocumentState& state, OCRRunActivityLog& log, QObject* context);

    /// The handler of the test engine: a recognition passes when its number (in the order of
    /// entering) is below m_allowed, otherwise it waits for the gate, a stop or the limit. A
    /// language "err" in the configuration of the page makes it an error of the page.
    void setHandler();

    std::shared_ptr<pdftest::TestOcrEngineFactory> m_testEngine;
    QTemporaryDir m_temporaryDirectory;
    std::atomic<int> m_entered = { 0 };
    std::atomic<int> m_left = { 0 };
    std::atomic<int> m_allowed = { 1000000 };
    QMutex m_seenMutex;
    std::vector<PDFOCRConfiguration> m_seenConfigurations;
};

int OCRRunTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void OCRRunTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    m_testEngine = std::make_shared<pdftest::TestOcrEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);
}

void OCRRunTest::cleanupTestCase()
{
    PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
}

void OCRRunTest::init()
{
    m_entered = 0;
    m_left = 0;
    m_allowed = 1000000;
    m_testEngine->setMaximumImageSize(QSize());
    setHandler();
}

void OCRRunTest::setHandler()
{
    m_testEngine->setRecognitionDelay(0);
    m_testEngine->setHandler([this](const PDFOCRRecognitionInput& input, const PDFOperationControl* control)
    {
        const int number = m_entered.fetch_add(1);

        // Bounded: allowed, stopped, or the limit of the test
        QElapsedTimer timer;
        timer.start();
        while (number >= m_allowed.load() && !PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < timeout())
        {
            QThread::msleep(2);
        }

        PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        if (PDFOperationControl::isOperationCanceled(control))
        {
            // The contract of an engine: a stopped recognition says so
            output.canceled = true;
        }
        else if (input.configuration.languages.contains(QStringLiteral("err")))
        {
            output.error = PDFOCRError::create(PDFOCRErrorCode::InvalidEngineOutput, QStringLiteral("Damaged image data"), QStringLiteral("recognition"));
        }
        else
        {
            PDFOCRRawBlock block;
            block.rect = QRectF(0, 0, 50, 10);
            PDFOCRRawLine line;
            line.rect = QRectF(0, 0, 50, 10);
            line.text = QStringLiteral("recognized line");
            block.lines.push_back(line);
            output.blocks.push_back(block);
        }
        ++m_left;
        return output;
    });
}

PDFDocumentPointer OCRRunTest::createDocument(const std::vector<int>& pageSeeds, QSizeF pageSize, int imageSide)
{
    PDFDocumentBuilder builder;
    for (const int seed : pageSeeds)
    {
        const PDFObjectReference pageReference = builder.appendPage(QRectF(QPointF(0, 0), pageSize));

        // Uncompressed RGB samples of a simple generator: the seed decides the content
        QByteArray samples(qsizetype(imageSide) * imageSide * 3, Qt::Uninitialized);
        quint32 state = quint32(seed) * 2654435761u + 12345u;
        for (qsizetype i = 0; i < samples.size(); ++i)
        {
            state = state * 1664525u + 1013904223u;
            samples[i] = char(state >> 24);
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

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Contents");
        factory << contentReference;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Resources");
        factory.beginDictionary();
        factory.beginDictionaryItem("XObject");
        factory.beginDictionary();
        factory.beginDictionaryItem("Im1");
        factory << imageReference;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(pageReference, factory.takeObject());
    }
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRRunTest::createDocument(int count, QSizeF pageSize, int imageSide)
{
    std::vector<int> seeds;
    for (int i = 0; i < count; ++i)
    {
        seeds.push_back(i + 1);
    }
    return createDocument(seeds, pageSize, imageSide);
}

PDFDocumentPointer OCRRunTest::createImageDocument(const QImage& image, QSizeF pageSize)
{
    const QImage rgb = image.convertToFormat(QImage::Format_RGB888);
    QByteArray samples;
    samples.reserve(qsizetype(rgb.width()) * rgb.height() * 3);
    for (int y = 0; y < rgb.height(); ++y)
    {
        samples.append(reinterpret_cast<const char*>(rgb.constScanLine(y)), rgb.width() * 3);
    }

    PDFDocumentBuilder builder;
    const PDFObjectReference pageReference = builder.appendPage(QRectF(QPointF(0, 0), pageSize));

    PDFDictionaryBuilder imageDictionary;
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(rgb.width()));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(rgb.height()));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("ColorSpace"), PDFObject::createName("DeviceRGB"));
    imageDictionary.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(8));
    imageDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(samples.size()));
    const PDFObjectReference imageReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(imageDictionary), std::move(samples))));

    QByteArray content = QStringLiteral("q %1 0 0 %2 0 0 cm /Im1 Do Q").arg(pageSize.width()).arg(pageSize.height()).toLatin1();
    PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
    const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Contents");
    factory << contentReference;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Resources");
    factory.beginDictionary();
    factory.beginDictionaryItem("XObject");
    factory.beginDictionary();
    factory.beginDictionaryItem("Im1");
    factory << imageReference;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(pageReference, factory.takeObject());
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFDocumentPointer OCRRunTest::createDocumentWithBrokenPage(int count, PDFInteger brokenPage)
{
    const PDFDocumentPointer document = createDocument(count);
    PDFDocumentBuilder builder(document.data());

    // The content of the page replaced by a stream, whose filter FlateDecode gets bytes that are not
    // zlib data (7.4.4): decoding it fails with an exception
    const QByteArray garbage("this is not zlib data at all");
    PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(garbage.size()));
    contentDictionary.addEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
    const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), QByteArray(garbage))));

    PDFDictionaryBuilder page;
    page.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
    builder.mergeTo(document->getCatalog()->getPage(size_t(brokenPage))->getPageReference(), PDFObject::createDictionary(std::move(page)));
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

bool OCRRunTest::blockGlobalPool(std::atomic<bool>* release, std::atomic<int>* blocked)
{
    QThreadPool* pool = QThreadPool::globalInstance();
    const int threads = pool->maxThreadCount();
    for (int i = 0; i < threads; ++i)
    {
        pool->start([release, blocked]()
        {
            ++(*blocked);
            QElapsedTimer timer;
            timer.start();
            while (!release->load() && timer.elapsed() < timeout())
            {
                QThread::msleep(1);
            }
        });
    }

    QElapsedTimer timer;
    timer.start();
    while (blocked->load() < threads && timer.elapsed() < timeout())
    {
        QThread::msleep(1);
    }
    return blocked->load() == threads;
}

PDFDocumentPointer OCRRunTest::roundTrip(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::ReadWrite);
    PDFDocumentWriter(nullptr).write(&buffer, &document);
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    return PDFDocumentPointer(new PDFDocument(reader.readFromBuffer(buffer.data())));
}

PDFDocumentPointer OCRRunTest::addOwnLayer(const PDFDocument& document, PDFInteger pageIndex, const QString& text)
{
    PDFOCRPageResult result = createResult(pageIndex, QByteArray(), text);
    result.provenance.engineId = QStringLiteral("test");
    result.provenance.engineVersion = QStringLiteral("1.0");

    PDFDocumentModifier modifier(&document);
    PDFOCRTextLayerWriter::PageRequest request;
    request.pageIndex = pageIndex;
    request.result = result;
    request.layerId = QStringLiteral("layer-%1").arg(pageIndex);
    const PDFOCRTextLayerWriter::Report report = PDFOCRTextLayerWriter::apply(modifier.getBuilder(), &document, { request }, PDFOCRTextLayerWriter::Options());
    if (report.error || !report.isModified())
    {
        return nullptr;
    }

    modifier.markPageContentsChanged();
    modifier.markReset();
    if (!modifier.finalize())
    {
        return nullptr;
    }
    return roundTrip(*modifier.getDocument());
}

PDFOCRRevisionEnvironmentPointer OCRRunTest::createEnvironment(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return PDFOCRRevisionEnvironment::create(settings);
}

PDFOCRPageResult OCRRunTest::createResult(PDFInteger pageIndex, const QByteArray& fingerprint, const QString& text, double confidence)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.pageFingerprint = fingerprint;
    result.state = PDFOCRPageState::Done;
    result.generation = 1;

    PDFOCRBlock block;
    block.id = result.allocateId();
    PDFOCRLine line;
    line.id = result.allocateId();
    PDFOCRWord word;
    word.id = result.allocateId();
    word.originalText = text;
    word.text = text;
    word.quad = PDFOCRQuad::fromRect(QRectF(20, 20, 60, 20));
    word.confidence = PDFOCRConfidence::fromRaw(confidence, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
    line.words.push_back(word);
    line.updateGeometryFromWords();
    block.lines.push_back(line);
    block.updateGeometryFromLines();
    result.blocks.push_back(block);
    return result;
}

PDFOCRRunPlanInput OCRRunTest::createValidInput()
{
    PDFOCRRunPlanInput input;
    input.ticket.revision = 1;
    input.ticket.document = PDFDocumentPointer(new PDFDocument());
    input.configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    input.configuration.languages = { QStringLiteral("eng") };
    input.isEngineAvailable = true;
    input.usesManagedModels = false;
    input.maximumRasterPixels = PDFOCRPagePreparer::DefaultMaximumPixels;
    return input;
}

PDFOCRRunPageInput OCRRunTest::createPage(PDFInteger pageIndex, PDFOCRPageContentClass contentClass)
{
    PDFOCRRunPageInput page;
    page.pageIndex = pageIndex;
    page.isAnalyzed = true;
    page.analysis.contentClass = contentClass;
    page.analysis.hasImages = contentClass == PDFOCRPageContentClass::Image || contentClass == PDFOCRPageContentClass::Mixed;
    page.analysis.hasVisibleText = contentClass == PDFOCRPageContentClass::VisibleText;
    page.analysis.hasInvisibleText = contentClass == PDFOCRPageContentClass::InvisibleText;
    page.effectiveConfiguration.dpi = 300.0;
    page.effectiveConfiguration.languages = { QStringLiteral("eng") };
    page.pageSize = QSizeF(595, 842);
    return page;
}

PDFOCRConfiguration OCRRunTest::createConfiguration(int workerCount)
{
    PDFOCRConfiguration configuration;
    configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = workerCount;
    configuration.detectBlankPages = false;
    configuration.dpi = PDFOCRConfiguration::MinimumDpi;
    return configuration;
}

std::unique_ptr<PDFOCRRuntime> OCRRunTest::createRuntime(const QString& name)
{
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    QSignalSpy spy(runtime.get(), &PDFOCRRuntime::modelsRefreshed);
    runtime->setModelDirectories(m_temporaryDirectory.filePath(name + QStringLiteral("-user")), m_temporaryDirectory.filePath(name + QStringLiteral("-built-in")));
    spy.wait(timeout());
    return runtime;
}

void OCRRunTest::setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document, int workerCount)
{
    state.getSession()->setConfiguration(createConfiguration(workerCount));
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
}

bool OCRRunTest::runPass(PDFOCRDocumentState& state)
{
    PDFOCRPagePass pass(&state, nullptr);
    QSignalSpy finishedSpy(&pass, &PDFOCRPagePass::finished);
    if (!pass.start().isDone())
    {
        return false;
    }
    return finishedSpy.wait(timeout()) && state.getPageAnalyses().size() == size_t(state.getPageCount());
}

PDFOCRRunPlan OCRRunTest::createPlan(PDFOCRDocumentState& state, const PDFOCRRuntime* runtime, const PDFOCRRunPolicy& policy)
{
    std::vector<PDFInteger> pages;
    for (PDFInteger pageIndex = 0; pageIndex < state.getPageCount(); ++pageIndex)
    {
        pages.push_back(pageIndex);
    }
    return PDFOCRRunPlanner::plan(PDFOCRRunPlanner::createInput(&state, pages, policy, runtime));
}

void OCRRunTest::logActivities(PDFOCRDocumentState& state, OCRRunActivityLog& log, QObject* context)
{
    PDFOCRDocumentState* statePointer = &state;
    QObject::connect(&state, &PDFOCRDocumentState::phaseChanged, context, [statePointer, &log]() { log.activities.push_back(statePointer->getActivity()); });
}

// -------------------------------------------------------------------------
// The planning
// -------------------------------------------------------------------------

void OCRRunTest::plannerRefusalOfAKeptPlan()
{
    // The page of the tool keeps its plan and plans changed pages again one by one (PDFAppOcrWorkspace): the refusal
    // comes from the fields of the plan by the rule of plan() - the first reason in the order of the planner
    PDFOCRRunPlan plan;
    QCOMPARE(PDFOCRRunPlanner::getRefusal(plan), QStringLiteral("The tool has no document."));

    plan.ticket = createValidInput().ticket;
    QCOMPARE(PDFOCRRunPlanner::getRefusal(plan), QStringLiteral("No page is checked."));

    PDFOCRRunPagePlan page;
    page.pageIndex = 0;
    page.outcome = PDFOCRRunPagePlan::Outcome::NeedsAnalysis;
    plan.pages = { page, page };
    plan.unanalyzedCount = 2;
    QCOMPARE(PDFOCRRunPlanner::getRefusal(plan), QStringLiteral("2 page(s) are not analyzed yet."));

    plan.unanalyzedCount = 0;
    plan.skipCount = 2;
    QCOMPARE(PDFOCRRunPlanner::getRefusal(plan), QStringLiteral("There is no page to recognize: every checked page is skipped."));

    plan.recognizeCount = 1;
    QVERIFY(PDFOCRRunPlanner::getRefusal(plan).isEmpty());

    // A conflict of regions before the pages, an error before the conflict
    plan.regionConflicts.emplace_back(0, QStringLiteral("conflict"));
    QCOMPARE(PDFOCRRunPlanner::getRefusal(plan), QStringLiteral("conflict"));
    plan.errors << QStringLiteral("error");
    QCOMPARE(PDFOCRRunPlanner::getRefusal(plan), QStringLiteral("error"));

    // plan() sets the same
    PDFOCRRunPlanInput input = createValidInput();
    input.pages.push_back(createPage(0, PDFOCRPageContentClass::VisibleText));
    const PDFOCRRunPlan planned = PDFOCRRunPlanner::plan(input);
    QCOMPARE(planned.refusal, PDFOCRRunPlanner::getRefusal(planned));
    QVERIFY(!planned.refusal.isEmpty());
}

void OCRRunTest::plannerRefusals()
{
    // A valid input plans its page
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(plan.canStart());
        QVERIFY(plan.refusal.isEmpty());
        QCOMPARE(plan.recognizeCount, 1);
        QCOMPARE(plan.pages.front().outcome, PDFOCRRunPagePlan::Outcome::Recognize);
    }

    // No ticket: nothing planned on no revision starts
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.ticket = PDFOCRPlanTicket();
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(!plan.canStart());
        QVERIFY(!plan.canStartAfterAnalysis());
        QCOMPARE(plan.refusal, QStringLiteral("The tool has no document."));
    }

    // No engine (frame convert-ocr-no-engine): its status text, with the reason of the engine
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.isEngineAvailable = false;
        input.engineUnavailableReason = QStringLiteral("Not built.");
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(!plan.canStart());
        QCOMPARE(plan.errors.front(), QStringLiteral("No OCR engine in this installation. Not built."));
        QCOMPARE(plan.refusal, plan.errors.front());
    }

    // No language (frame convert-ocr-menus-languages-none): the error of the configuration
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.configuration.languages.clear();
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(!plan.canStart());
        QVERIFY(plan.errors.contains(QStringLiteral("At least one language must be selected.")));
    }

    // A parameter the engine does not declare is refused (REC-03)
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.configuration.engineParameters.insert(QStringLiteral("undeclared"), 1);
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(!plan.canStart());
        QCOMPARE(plan.errors.size(), 1);
    }

    // Missing models (frame convert-ocr-missing-models): refused, never downloaded; not checked
    // without a known list
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.configuration.languages = { QStringLiteral("ces"), QStringLiteral("eng") };
        input.usesManagedModels = true;
        input.isModelListKnown = true;
        input.usableLanguages = { QStringLiteral("eng") };
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
        PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(!plan.canStart());
        QCOMPARE(plan.missingLanguages, QStringList({ QStringLiteral("ces") }));
        QCOMPARE(plan.errors.size(), 1);
        QVERIFY(plan.errors.front().contains(QStringLiteral(": ces.")));

        input.isModelListKnown = false;
        plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(plan.canStart());
        QVERIFY(plan.missingLanguages.isEmpty());

        // An engine without managed models has no models to miss
        input.isModelListKnown = true;
        input.usesManagedModels = false;
        plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(plan.canStart());
    }

    // No page
    {
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(createValidInput());
        QVERIFY(!plan.canStart());
        QVERIFY(!plan.canStartAfterAnalysis());
        QCOMPARE(plan.refusal, QStringLiteral("No page is checked."));
    }

    // Pages not analyzed yet: the run analyzes them, a start now is not possible
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
        PDFOCRRunPageInput page = createPage(1, PDFOCRPageContentClass::Unknown);
        page.isAnalyzed = false;
        input.pages.push_back(page);
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(!plan.canStart());
        QVERIFY(plan.canStartAfterAnalysis());
        QCOMPARE(plan.unanalyzedCount, 1);
        QCOMPARE(plan.pages.back().outcome, PDFOCRRunPagePlan::Outcome::NeedsAnalysis);
        QCOMPARE(plan.refusal, QStringLiteral("1 page(s) are not analyzed yet."));
    }

    // Nothing to do: every page is skipped
    {
        PDFOCRRunPlanInput input = createValidInput();
        input.pages.push_back(createPage(0, PDFOCRPageContentClass::VisibleText));
        const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
        QVERIFY(!plan.canStart());
        QVERIFY(!plan.canStartAfterAnalysis());
        QCOMPARE(plan.skipCount, 1);
        QCOMPARE(plan.refusal, QStringLiteral("There is no page to recognize: every checked page is skipped."));
    }
}

void OCRRunTest::plannerRegionConflicts()
{
    auto region = [](int id, const QString& name, QRectF rect, const QStringList& languages)
    {
        PDFOCRRegion result;
        result.id = id;
        result.name = name;
        result.type = PDFOCRRegionType::Recognize;
        result.rect = rect;
        result.configuration.languages = languages;
        return result;
    };

    // Overlapping inclusive regions with different settings stop the run (RG07): the region A
    // reaches past the region B, so A and C overlap although B lies between them by the left edge
    PDFOCRRunPlanInput input = createValidInput();
    PDFOCRRunPageInput page = createPage(2, PDFOCRPageContentClass::Image);
    page.regions.push_back(region(1, QStringLiteral("Text block"), QRectF(0, 0, 100, 50), { QStringLiteral("eng") }));
    page.regions.push_back(region(2, QStringLiteral("Small"), QRectF(10, 60, 10, 10), { QStringLiteral("eng") }));
    page.regions.push_back(region(3, QStringLiteral("Paragraph"), QRectF(50, 10, 10, 10), { QStringLiteral("deu") }));
    input.pages.push_back(page);
    PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QVERIFY(!plan.canStart());
    QCOMPARE(plan.regionConflicts.size(), size_t(1));
    QCOMPARE(plan.regionConflicts.front().first, PDFInteger(2));
    QCOMPARE(plan.regionConflicts.front().second, QString::fromUtf8("Page 3: the regions \xE2\x80\x9CText block\xE2\x80\x9D and \xE2\x80\x9CParagraph\xE2\x80\x9D overlap and have different settings."));
    QCOMPARE(plan.refusal, plan.regionConflicts.front().second);

    // The same settings, an excluded region, regions which only touch: no conflict
    input.pages.front().regions[2].configuration.languages = { QStringLiteral("eng") };
    plan = PDFOCRRunPlanner::plan(input);
    QVERIFY(plan.regionConflicts.empty());

    input.pages.front().regions[2].configuration.languages = { QStringLiteral("deu") };
    input.pages.front().regions[2].type = PDFOCRRegionType::Exclude;
    plan = PDFOCRRunPlanner::plan(input);
    QVERIFY(plan.regionConflicts.empty());

    input.pages.front().regions[2].type = PDFOCRRegionType::Recognize;
    input.pages.front().regions[2].rect = QRectF(100, 0, 10, 10);
    plan = PDFOCRRunPlanner::plan(input);
    QVERIFY(plan.regionConflicts.empty());
    QVERIFY(plan.canStart());
}

void OCRRunTest::plannerExistingText_data()
{
    QTest::addColumn<int>("contentClass");
    QTest::addColumn<bool>("hasOwnLayer");
    QTest::addColumn<bool>("hasTextRectangles");
    QTest::addColumn<int>("textPolicy");
    QTest::addColumn<int>("mixedPolicy");
    QTest::addColumn<int>("region");             // 0 none, 1 inclusive beside the text, 2 inclusive over the text
    QTest::addColumn<int>("outcome");
    QTest::addColumn<int>("skipReason");
    QTest::addColumn<bool>("isReviewOnly");
    QTest::addColumn<bool>("isTextMasked");

    using C = PDFOCRPageContentClass;
    using T = PDFOCRExistingTextPolicy;
    using M = PDFOCRRunPolicy::MixedPages;
    using O = PDFOCRRunPagePlan::Outcome;
    using S = PDFOCRRunPagePlan::SkipReason;

    // The rules of the specification (chapter 6.2) and of the inventory (5.3), the skip labels of
    // the frames convert-ocr-pages-filter, -replace-layer, -drawn-regions, -menus-mixed
    QTest::newRow("scan") << int(C::Image) << false << false << int(T::OnlyPagesWithoutText) << int(M::Skip) << 0 << int(O::Recognize) << int(S::None) << false << false;
    QTest::newRow("empty page") << int(C::Empty) << false << false << int(T::OnlyPagesWithoutText) << int(M::Skip) << 0 << int(O::Recognize) << int(S::None) << false << false;
    QTest::newRow("visible text") << int(C::VisibleText) << false << true << int(T::OnlyPagesWithoutText) << int(M::Skip) << 0 << int(O::Skip) << int(S::VisibleText) << false << false;
    QTest::newRow("foreign invisible text") << int(C::InvisibleText) << false << true << int(T::OnlyPagesWithoutText) << int(M::Skip) << 0 << int(O::Skip) << int(S::VisibleText) << false << false;
    QTest::newRow("own layer") << int(C::Image) << true << false << int(T::OnlyPagesWithoutText) << int(M::Skip) << 0 << int(O::Skip) << int(S::OwnLayer) << false << false;
    QTest::newRow("own layer replaced") << int(C::Image) << true << false << int(T::ReplaceOwnLayer) << int(M::Skip) << 0 << int(O::Recognize) << int(S::None) << false << false;
    QTest::newRow("visible text, replace own layer") << int(C::VisibleText) << false << true << int(T::ReplaceOwnLayer) << int(M::Skip) << 0 << int(O::Skip) << int(S::VisibleText) << false << false;
    QTest::newRow("mixed, skip") << int(C::Mixed) << false << true << int(T::OnlyPagesWithoutText) << int(M::Skip) << 0 << int(O::Skip) << int(S::MixedContent) << false << false;
    QTest::newRow("mixed, review only") << int(C::Mixed) << false << true << int(T::OnlyPagesWithoutText) << int(M::ReviewOnly) << 0 << int(O::Recognize) << int(S::None) << true << false;
    QTest::newRow("mixed, masked") << int(C::Mixed) << false << true << int(T::OnlyPagesWithoutText) << int(M::MaskExistingText) << 0 << int(O::Recognize) << int(S::None) << false << true;
    QTest::newRow("mixed without text rectangles, mask") << int(C::Mixed) << false << false << int(T::OnlyPagesWithoutText) << int(M::MaskExistingText) << 0 << int(O::Skip) << int(S::MixedContent) << false << false;
    QTest::newRow("ambiguous, skip") << int(C::Ambiguous) << false << false << int(T::OnlyPagesWithoutText) << int(M::Skip) << 0 << int(O::Skip) << int(S::NeedsDecision) << false << false;
    QTest::newRow("visible text, export only") << int(C::VisibleText) << false << true << int(T::ReviewOnly) << int(M::Skip) << 0 << int(O::Recognize) << int(S::None) << true << false;
    QTest::newRow("visible text, drawn regions, none drawn") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::Skip) << 0 << int(O::Skip) << int(S::NeedsDecision) << false << false;
    QTest::newRow("visible text, drawn region beside the text") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::Skip) << 1 << int(O::Recognize) << int(S::None) << false << false;
    QTest::newRow("region over the text, skip") << int(C::Image) << false << true << int(T::OnlyPagesWithoutText) << int(M::Skip) << 2 << int(O::Skip) << int(S::NeedsDecision) << false << false;
    QTest::newRow("region over the text, review only") << int(C::Image) << false << true << int(T::OnlyPagesWithoutText) << int(M::ReviewOnly) << 2 << int(O::Recognize) << int(S::None) << true << false;

    // Frame convert-ocr-drawn-regions (19, "Recognize only the drawn regions"): a region over the existing text is
    // recognized for export only, whatever the policy of the mixed pages says ("Page 4: its region covers the existing
    // text, so it is recognized for export only"); a region beside the text is recognized and written; a page without
    // regions needs the decision of the mixed pages (a page of visible text cannot be masked)
    QTest::newRow("drawn regions, region over the text, skip") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::Skip) << 2 << int(O::Recognize) << int(S::None) << true << false;
    QTest::newRow("drawn regions, region over the text, review only") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::ReviewOnly) << 2 << int(O::Recognize) << int(S::None) << true << false;
    QTest::newRow("drawn regions, region over the text, mask") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::MaskExistingText) << 2 << int(O::Recognize) << int(S::None) << true << false;
    QTest::newRow("drawn regions, region over the text of a mixed page, mask") << int(C::Mixed) << false << true << int(T::AddInRegions) << int(M::MaskExistingText) << 2 << int(O::Recognize) << int(S::None) << true << false;
    QTest::newRow("drawn regions, region beside the text, review only") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::ReviewOnly) << 1 << int(O::Recognize) << int(S::None) << false << false;
    QTest::newRow("drawn regions, region beside the text, mask") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::MaskExistingText) << 1 << int(O::Recognize) << int(S::None) << false << false;
    QTest::newRow("drawn regions, none drawn, review only") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::ReviewOnly) << 0 << int(O::Recognize) << int(S::None) << true << false;
    QTest::newRow("drawn regions, none drawn, mask") << int(C::VisibleText) << false << true << int(T::AddInRegions) << int(M::MaskExistingText) << 0 << int(O::Skip) << int(S::NeedsDecision) << false << false;
    QTest::newRow("drawn regions, scan without text, region") << int(C::Image) << false << false << int(T::AddInRegions) << int(M::Skip) << 2 << int(O::Recognize) << int(S::None) << false << false;
}

void OCRRunTest::plannerExistingText()
{
    QFETCH(int, contentClass);
    QFETCH(bool, hasOwnLayer);
    QFETCH(bool, hasTextRectangles);
    QFETCH(int, textPolicy);
    QFETCH(int, mixedPolicy);
    QFETCH(int, region);
    QFETCH(int, outcome);
    QFETCH(int, skipReason);
    QFETCH(bool, isReviewOnly);
    QFETCH(bool, isTextMasked);

    PDFOCRRunPlanInput input = createValidInput();
    input.configuration.existingTextPolicy = PDFOCRExistingTextPolicy(textPolicy);
    input.policy.mixedPages = PDFOCRRunPolicy::MixedPages(mixedPolicy);

    PDFOCRRunPageInput page = createPage(0, PDFOCRPageContentClass(contentClass));
    page.analysis.hasOwnOCRLayer = hasOwnLayer;
    if (hasTextRectangles)
    {
        page.analysis.textRectangles.push_back(QRectF(100, 100, 200, 20));
    }
    if (region > 0)
    {
        PDFOCRRegion drawnRegion;
        drawnRegion.id = 1;
        drawnRegion.type = PDFOCRRegionType::Recognize;
        drawnRegion.rect = region == 1 ? QRectF(100, 400, 200, 100) : QRectF(90, 90, 100, 40);
        page.regions.push_back(drawnRegion);
    }
    input.pages.push_back(page);

    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages.size(), size_t(1));
    const PDFOCRRunPagePlan& pagePlan = plan.pages.front();
    QCOMPARE(int(pagePlan.outcome), outcome);
    QCOMPARE(int(pagePlan.skipReason), skipReason);
    QCOMPARE(pagePlan.isReviewOnly, isReviewOnly);
    QCOMPARE(pagePlan.isTextMasked, isTextMasked);
    QCOMPARE(pagePlan.skipText.isEmpty(), outcome != int(PDFOCRRunPagePlan::Outcome::Skip));
    QCOMPARE(plan.recognizeCount + plan.skipCount, 1);

    // The fact of the detail of the row of frame 19 ("Region over the text · export only"): a region over a text of the
    // page under "Recognize only the drawn regions" (the scan without text rectangles has none)
    QCOMPARE(pagePlan.isRegionOverText, textPolicy == int(PDFOCRExistingTextPolicy::AddInRegions) && region == 2 && hasTextRectangles);
}

void OCRRunTest::plannerCorrectedPages()
{
    // Manual corrections are never replaced silently (RN08): kept, or compared (stage O3)
    PDFOCRRunPlanInput input = createValidInput();
    PDFOCRRunPageInput page = createPage(0, PDFOCRPageContentClass::Image);
    page.hasResult = true;
    page.hasManualCorrections = true;
    input.pages.push_back(page);
    input.pages.push_back(createPage(1, PDFOCRPageContentClass::Image));

    PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages[0].outcome, PDFOCRRunPagePlan::Outcome::Skip);
    QCOMPARE(plan.pages[0].skipReason, PDFOCRRunPagePlan::SkipReason::ManualCorrections);
    QCOMPARE(plan.pages[1].outcome, PDFOCRRunPagePlan::Outcome::Recognize);
    QCOMPARE(plan.recognizeCount, 1);

    input.policy.correctedPages = PDFOCRRunPolicy::CorrectedPages::Compare;
    plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages[0].outcome, PDFOCRRunPagePlan::Outcome::Recognize);
    QVERIFY(plan.pages[0].isCompared);
    QVERIFY(!plan.pages[1].isCompared);
    QCOMPARE(plan.recognizeCount, 2);
}

void OCRRunTest::plannerReviewOnlyInheritance()
{
    // RN07: the flag of the previous result is inherited, unless the page is writable now
    PDFOCRRunPlanInput input = createValidInput();
    PDFOCRRunPageInput scan = createPage(0, PDFOCRPageContentClass::Image);
    scan.wasReviewOnly = true;
    input.pages.push_back(scan);

    // A page with visible text recognized in its drawn region stays for review only
    input.configuration.existingTextPolicy = PDFOCRExistingTextPolicy::AddInRegions;
    PDFOCRRunPageInput text = createPage(1, PDFOCRPageContentClass::VisibleText);
    text.analysis.textRectangles.push_back(QRectF(100, 100, 200, 20));
    text.wasReviewOnly = true;
    PDFOCRRegion region;
    region.id = 1;
    region.type = PDFOCRRegionType::Recognize;
    region.rect = QRectF(100, 400, 200, 100);
    text.regions.push_back(region);
    input.pages.push_back(text);

    // Without the previous flag it is writable
    PDFOCRRunPageInput fresh = text;
    fresh.pageIndex = 2;
    fresh.wasReviewOnly = false;
    input.pages.push_back(fresh);

    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.recognizeCount, 3);
    QVERIFY(!plan.pages[0].isReviewOnly);
    QVERIFY(plan.pages[1].isReviewOnly);
    QVERIFY(!plan.pages[2].isReviewOnly);
}

void OCRRunTest::plannerTooLarge()
{
    // RN10 with the limits of ARCH-02. A page of 2000 x 2000 pt (27.78 in) at 600 DPI has
    // 277.8 MP > 80 MP: floor(sqrt(80 000 000 / 771.6 in^2)) = 321 DPI, a raster of 8917 x 8917 =
    // 79 512 889 pixels, which fits.
    // One default of "Reduce resolution of large pages": the one of the settings, frame 29 "on"
    // (R10a-14)
    QCOMPARE(PDFOCRRunPolicy().allowReducedResolution, PDFOCRSettings::DEFAULT_REDUCE_LARGE_PAGES);
    QVERIFY(PDFOCRRunPolicy().allowReducedResolution);

    PDFOCRRunPlanInput input = createValidInput();
    input.policy.allowReducedResolution = false;
    PDFOCRRunPageInput page = createPage(0, PDFOCRPageContentClass::Image);
    page.pageSize = QSizeF(2000, 2000);
    page.effectiveConfiguration.dpi = 600.0;
    input.pages.push_back(page);

    PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages[0].outcome, PDFOCRRunPagePlan::Outcome::Skip);
    QCOMPARE(plan.pages[0].skipReason, PDFOCRRunPagePlan::SkipReason::TooLarge);
    QCOMPARE(plan.pages[0].requestedDpi, 600.0);
    QCOMPARE(plan.pages[0].usedDpi, 321.0);
    QVERIFY(!plan.canStart());

    input.policy.allowReducedResolution = true;
    plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages[0].outcome, PDFOCRRunPagePlan::Outcome::Recognize);
    QVERIFY(plan.pages[0].isResolutionReduced);
    QCOMPARE(plan.pages[0].usedDpi, 321.0);

    // The same arithmetic as the preparer has for a real page of that size
    const PDFDocumentPointer document = createDocument({ 1 }, QSizeF(2000, 2000));
    QCOMPARE(PDFOCRRunPlanner::getLimitedDpi(QSizeF(2000, 2000), 1.0, 600.0, PDFOCRPagePreparer::DefaultMaximumPixels, 0),
             PDFOCRPagePreparer::getLimitedDpi(document->getCatalog()->getPage(0), 600.0, PDFOCRPagePreparer::DefaultMaximumPixels, 0));

    // The image size of the engine: a page of 720 pt with the user unit 2 is 20 in, at most 4000
    // pixels a side = 200 DPI
    input.capabilities.maximumImageSize = QSize(4000, 4000);
    input.pages[0].pageSize = QSizeF(720, 720);
    input.pages[0].userUnit = 2.0;
    input.pages[0].effectiveConfiguration.dpi = 300.0;
    plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages[0].outcome, PDFOCRRunPagePlan::Outcome::Recognize);
    QCOMPARE(plan.pages[0].usedDpi, 200.0);

    // A page, which no resolution fits (100 pixels a side for 200 in = 0.5 DPI), is skipped also
    // with the consent
    input.capabilities.maximumImageSize = QSize(100, 100);
    input.pages[0].pageSize = QSizeF(14400, 14400);
    input.pages[0].userUnit = 1.0;
    plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages[0].outcome, PDFOCRRunPagePlan::Outcome::Skip);
    QCOMPARE(plan.pages[0].skipReason, PDFOCRRunPagePlan::SkipReason::TooLarge);

    // A page that fits keeps its resolution
    input.capabilities.maximumImageSize = QSize();
    input.pages[0].pageSize = QSizeF(595, 842);
    plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.pages[0].usedDpi, 300.0);
    QVERIFY(!plan.pages[0].isResolutionReduced);
}

void OCRRunTest::plannerLanguageUnion()
{
    // RN03: the common languages, then those of the pages and the regions in order; a skipped
    // page adds none
    PDFOCRRunPlanInput input = createValidInput();
    input.configuration.languages = { QStringLiteral("ces"), QStringLiteral("eng") };

    PDFOCRRunPageInput first = createPage(0, PDFOCRPageContentClass::Image);
    first.effectiveConfiguration.languages = { QStringLiteral("deu"), QStringLiteral("ces") };
    input.pages.push_back(first);

    PDFOCRRunPageInput second = createPage(1, PDFOCRPageContentClass::Image);
    PDFOCRRegion region;
    region.id = 1;
    region.type = PDFOCRRegionType::Recognize;
    region.rect = QRectF(0, 0, 10, 10);
    region.configuration.languages = { QStringLiteral("fra") };
    second.regions.push_back(region);
    input.pages.push_back(second);

    PDFOCRRunPageInput skipped = createPage(2, PDFOCRPageContentClass::VisibleText);
    skipped.effectiveConfiguration.languages = { QStringLiteral("ita") };
    input.pages.push_back(skipped);

    PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.languages, QStringList({ QStringLiteral("ces"), QStringLiteral("eng"), QStringLiteral("deu"), QStringLiteral("fra") }));
    QVERIFY(plan.canStart());

    // One model set: at most 32 languages for the whole run
    for (int i = 0; i < 31; ++i)
    {
        input.pages[1].regions[0].configuration.languages << QStringLiteral("l%1").arg(i, 2, 10, QChar('0'));
    }
    plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.languages.size(), 35);
    QVERIFY(!plan.canStart());
    QCOMPARE(plan.errors.size(), 1);
}

void OCRRunTest::plannerExportOnly()
{
    // A document certified without permitted changes (frames convert-ocr-certified-no-changes*):
    // the run is allowed, the plan says that its results are for export only
    PDFOCRRunPlanInput input = createValidInput();
    input.isExportOnly = true;
    input.pages.push_back(createPage(0, PDFOCRPageContentClass::Image));
    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QVERIFY(plan.canStart());
    QVERIFY(plan.isExportOnly);
}

void OCRRunTest::plannerInputFromState()
{
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    PDFOCRDocumentFacts facts;
    facts.certificationPermissions = PDFOCRApplyProcessor::CertificationPermissions::NoChanges;
    state.getSession()->setConfiguration(createConfiguration());
    state.setRevision(createEnvironment(document), facts);
    const quint64 revision = state.getRevision();

    PDFOCRPageAnalysis analysis;
    analysis.contentClass = PDFOCRPageContentClass::Image;
    QVERIFY(state.setPageAnalysis(revision, 0, analysis));
    QVERIFY(state.setPageAnalysis(revision, 1, analysis));

    // Page 1: a result with a confirmed word (a manual correction), recognized for review only
    PDFOCRPageResult result = createResult(1, QByteArray("fingerprint"), QStringLiteral("word"));
    result.blocks.front().lines.front().words.front().reviewState = PDFOCRReviewState::Confirmed;
    result.reviewOnly = true;
    QVERIFY(state.setPageResult(revision, result));

    // Page 2: its own resolution
    PDFOCRPageOverride pageOverride;
    pageOverride.dpi = 400.0;
    state.getSession()->setPageOverride(2, pageOverride);

    // The pages ascending and once; a page outside of the document is left out
    const PDFOCRRunPlanInput input = PDFOCRRunPlanner::createInput(&state, { 2, 0, 0, 5, 1 }, PDFOCRRunPolicy());
    QVERIFY(input.ticket.isValid());
    QCOMPARE(input.ticket.revision, revision);
    QCOMPARE(input.pages.size(), size_t(3));
    QCOMPARE(input.pages[0].pageIndex, PDFInteger(0));
    QCOMPARE(input.pages[1].pageIndex, PDFInteger(1));
    QCOMPARE(input.pages[2].pageIndex, PDFInteger(2));
    QVERIFY(input.pages[0].isAnalyzed);
    QVERIFY(!input.pages[2].isAnalyzed);
    QCOMPARE(input.pages[0].pageSize, QSizeF(200, 100));
    QVERIFY(input.pages[1].hasResult);
    QVERIFY(input.pages[1].hasManualCorrections);
    QVERIFY(input.pages[1].wasReviewOnly);
    QVERIFY(!input.pages[0].hasManualCorrections);
    QCOMPARE(input.pages[2].effectiveConfiguration.dpi, 400.0);
    QCOMPARE(input.pages[0].effectiveConfiguration.dpi, PDFOCRConfiguration::MinimumDpi);
    QVERIFY(input.isExportOnly);
    QCOMPARE(input.maximumRasterPixels, PDFOCRPagePreparer::DefaultMaximumPixels);

    // The engine of the configuration from the registry: the test engine, without managed models
    QVERIFY(input.isEngineAvailable);
    QVERIFY(!input.usesManagedModels);
    QVERIFY(!input.isModelListKnown);

    // An engine, which is not registered
    PDFOCRConfiguration configuration = createConfiguration();
    configuration.engineId = QStringLiteral("not-registered");
    state.getSession()->setConfiguration(configuration);
    const PDFOCRRunPlanInput other = PDFOCRRunPlanner::createInput(&state, { 0 }, PDFOCRRunPolicy());
    QVERIFY(!other.isEngineAvailable);
    QCOMPARE(other.engineUnavailableReason, QStringLiteral("OCR engine 'not-registered' is not available."));

    // Without a state: an input that cannot be planned
    QVERIFY(!PDFOCRRunPlanner::createInput(nullptr, { 0 }, PDFOCRRunPolicy()).ticket.isValid());
}

void OCRRunTest::plannerModelsOfRuntime()
{
    // An engine with managed models: the usable languages of the runtime's list (one built-in
    // model "ces" of the profile Fast in the folders of the row)
    std::shared_ptr<OCRRunManagedEngineFactory> managed = std::make_shared<OCRRunManagedEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(managed);
    auto unregister = qScopeGuard([]() { PDFOCREngineRegistry::getInstance()->unregisterFactory(QStringLiteral("tesseract")); });

    const QString builtInDirectory = m_temporaryDirectory.filePath(QStringLiteral("planner-models-built-in"));
    QVERIFY(QDir().mkpath(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata")));
    QFile model(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/ces.traineddata"));
    QVERIFY(model.open(QFile::WriteOnly));
    model.write("model");
    model.close();

    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("planner-models"));
    QVERIFY(runtime->isModelListReady());

    const PDFDocumentPointer document = createDocument(1);
    PDFOCRDocumentState state(nullptr);
    PDFOCRConfiguration configuration = createConfiguration();
    configuration.engineId = QStringLiteral("tesseract");
    configuration.languages = { QStringLiteral("ces"), QStringLiteral("eng") };
    state.getSession()->setConfiguration(configuration);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    PDFOCRPageAnalysis analysis;
    analysis.contentClass = PDFOCRPageContentClass::Image;
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, analysis));

    const PDFOCRRunPlanInput input = PDFOCRRunPlanner::createInput(&state, { 0 }, PDFOCRRunPolicy(), runtime.get());
    QVERIFY(input.usesManagedModels);
    QVERIFY(input.isModelListKnown);
    QVERIFY(input.usableLanguages.contains(QStringLiteral("ces")));
    QVERIFY(!input.usableLanguages.contains(QStringLiteral("eng")));

    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(input);
    QCOMPARE(plan.missingLanguages, QStringList({ QStringLiteral("eng") }));
    QVERIFY(!plan.canStart());

    // Without the runtime the models are not checked here
    QVERIFY(!PDFOCRRunPlanner::createInput(&state, { 0 }, PDFOCRRunPolicy()).isModelListKnown);
}

// -------------------------------------------------------------------------
// The language list
// -------------------------------------------------------------------------

void OCRRunTest::languageList()
{
    std::shared_ptr<OCRRunManagedEngineFactory> managed = std::make_shared<OCRRunManagedEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(managed);
    auto unregister = qScopeGuard([]() { PDFOCREngineRegistry::getInstance()->unregisterFactory(QStringLiteral("tesseract")); });

    // A catalog of the row: four languages of Fast, orientation data, one language of Standard;
    // "ces" and "eng" are built in
    PDFOCRCatalog catalog;
    catalog.version = 1;
    catalog.engineId = QStringLiteral("tesseract");
    auto addEntry = [&catalog](const QString& language, const QString& name, PDFOCRModelProfile profile, qint64 size)
    {
        PDFOCRCatalogEntry entry;
        entry.id = QStringLiteral("tesseract/%1/%2").arg(PDFOCRConfiguration::getProfileIdentifier(profile), language);
        entry.engineId = QStringLiteral("tesseract");
        entry.language = language;
        entry.name = name;
        entry.profile = profile;
        entry.family = language;
        entry.fileName = language + QStringLiteral(".traineddata");
        entry.size = size;
        catalog.entries.push_back(entry);
    };
    addEntry(QStringLiteral("ces"), QStringLiteral("Czech"), PDFOCRModelProfile::Fast, 100);
    addEntry(QStringLiteral("eng"), QStringLiteral("English"), PDFOCRModelProfile::Fast, 200);
    addEntry(QStringLiteral("deu"), QStringLiteral("German"), PDFOCRModelProfile::Fast, 300);
    addEntry(QStringLiteral("slk"), QStringLiteral("Slovak"), PDFOCRModelProfile::Fast, 400);
    addEntry(QStringLiteral("afr"), QStringLiteral("Afrikaans"), PDFOCRModelProfile::Fast, 500);
    addEntry(QStringLiteral("osd"), QStringLiteral("Orientation"), PDFOCRModelProfile::Fast, 600);
    addEntry(QStringLiteral("fra"), QStringLiteral("French"), PDFOCRModelProfile::Standard, 700);

    const QString builtInDirectory = m_temporaryDirectory.filePath(QStringLiteral("languages-built-in"));
    QVERIFY(QDir().mkpath(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata")));
    for (const QString& language : { QStringLiteral("ces"), QStringLiteral("eng") })
    {
        QFile model(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/") + language + QStringLiteral(".traineddata"));
        QVERIFY(model.open(QFile::WriteOnly));
        model.write("model");
    }

    PDFOCRModelManager manager(nullptr);
    manager.setCatalog(catalog);
    manager.setUserDirectory(m_temporaryDirectory.filePath(QStringLiteral("languages-user")));
    manager.setBuiltInDirectory(builtInDirectory);
    manager.refresh();
    manager.setModelHidden(QStringLiteral("tesseract/fast/deu"), true);

    // Checked first in their order (also one the list does not know), then the others by name;
    // the hidden German, the orientation data and the other profile are left out
    PDFOCRConfiguration configuration;
    configuration.engineId = QStringLiteral("tesseract");
    configuration.profile = PDFOCRModelProfile::Fast;
    configuration.languages = { QStringLiteral("eng"), QStringLiteral("xyz"), QStringLiteral("ces") };
    PDFOCRLanguageListData data = PDFOCRLanguageList::create(&manager, configuration);
    QVERIFY(data.outcome.isDone());
    QVERIFY(data.hasManagedModels);
    QCOMPARE(data.engineId, QStringLiteral("tesseract"));

    QStringList codes;
    for (const PDFOCRLanguageEntry& entry : data.languages)
    {
        codes << entry.modelId;
    }
    QCOMPARE(codes, QStringList({ QStringLiteral("eng"), QStringLiteral("xyz"), QStringLiteral("ces"), QStringLiteral("afr"), QStringLiteral("slk") }));

    const PDFOCRLanguageEntry& english = data.languages[0];
    QCOMPARE(english.name, QStringLiteral("English"));
    QVERIFY(english.isSelected);
    QVERIFY(english.isInstalled);
    QVERIFY(english.isBuiltIn);
    QCOMPARE(english.size, qint64(200));

    const PDFOCRLanguageEntry& unknown = data.languages[1];
    QCOMPARE(unknown.name, QStringLiteral("xyz"));
    QVERIFY(unknown.isSelected);
    QVERIFY(!unknown.isInstalled);

    const PDFOCRLanguageEntry& slovak = data.languages[4];
    QCOMPARE(slovak.name, QStringLiteral("Slovak"));
    QVERIFY(!slovak.isSelected);
    QVERIFY(!slovak.isInstalled);
    QVERIFY(!slovak.isBuiltIn);
    QCOMPARE(slovak.size, qint64(400));

    QCOMPARE(data.missingModels, QStringList({ QStringLiteral("tesseract/fast/xyz") }));

    // A hidden language that is checked stays in the list
    configuration.languages = { QStringLiteral("deu") };
    data = PDFOCRLanguageList::create(&manager, configuration);
    QCOMPARE(data.languages.front().modelId, QStringLiteral("deu"));
    QCOMPARE(data.languages.front().name, QStringLiteral("German"));
    QCOMPARE(data.missingModels, QStringList({ QStringLiteral("tesseract/fast/deu") }));

    // Another profile: only its languages
    configuration.profile = PDFOCRModelProfile::Standard;
    configuration.languages = { QStringLiteral("fra") };
    data = PDFOCRLanguageList::create(&manager, configuration);
    QCOMPARE(data.languages.size(), size_t(1));
    QCOMPARE(data.languages.front().name, QStringLiteral("French"));
    QVERIFY(!data.languages.front().isInstalled);
}

void OCRRunTest::languageListWithoutManagedModels()
{
    PDFOCRModelManager manager(nullptr);
    PDFOCRConfiguration configuration;
    configuration.languages = { QStringLiteral("eng") };

    // The test engine determines its languages itself: no list, no manager
    configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    PDFOCRLanguageListData data = PDFOCRLanguageList::create(&manager, configuration);
    QVERIFY(data.outcome.isDone());
    QVERIFY(!data.hasManagedModels);
    QVERIFY(data.languages.empty());
    QVERIFY(data.missingModels.isEmpty());

    // An engine, which is not registered
    configuration.engineId = QStringLiteral("not-registered");
    data = PDFOCRLanguageList::create(&manager, configuration);
    QVERIFY(!data.hasManagedModels);
    QVERIFY(data.languages.empty());
}

// -------------------------------------------------------------------------
// The page pass
// -------------------------------------------------------------------------

void OCRRunTest::passFactsAndFingerprints()
{
    // Pages 0 and 2 have the same content
    const PDFDocumentPointer document = createDocument({ 1, 2, 1 });
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    PDFOCRPagePass pass(&state, nullptr);
    QSignalSpy readySpy(&pass, &PDFOCRPagePass::pageReady);
    QSignalSpy finishedSpy(&pass, &PDFOCRPagePass::finished);
    QSignalSpy documentSpy(&pass, &PDFOCRPagePass::documentFingerprintReady);

    QVERIFY(!pass.getPageFacts(1).isAnalyzed);
    QVERIFY(pass.start().isDone());
    QVERIFY(pass.isRunning());
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(finishedSpy.count(), 1);
    QVERIFY(!pass.isRunning());
    QCOMPARE(pass.getVisitedPages(), PDFInteger(3));

    // Each page once
    std::set<qint64> ready;
    for (const QList<QVariant>& arguments : readySpy)
    {
        QVERIFY(ready.insert(arguments.front().toLongLong()).second);
    }
    QCOMPARE(ready, std::set<qint64>({ 0, 1, 2 }));

    // An image only is the class Image (INPUT-02); the fingerprint of the content: equal pages equal
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(state.getPageAnalysis(pageIndex));
        QCOMPARE(state.getPageAnalysis(pageIndex)->contentClass, PDFOCRPageContentClass::Image);
        QCOMPARE(state.getPageFingerprint(pageIndex), PDFOCRPagePreparer::computePageFingerprint(document.data(), pageIndex));
        const PDFOCRPageFacts facts = pass.getPageFacts(pageIndex);
        QVERIFY(facts.isAnalyzed);
        QCOMPARE(facts.contentClass, PDFOCRPageContentClass::Image);
        QVERIFY(facts.pageLabel.isEmpty());
        QVERIFY(!facts.hasOwnLayer);
        QVERIFY(!facts.hasResult);
    }
    QCOMPARE(state.getPageFingerprint(0), state.getPageFingerprint(2));
    QVERIFY(state.getPageFingerprint(0) != state.getPageFingerprint(1));

    // A document of at most 200 pages has its fingerprint at the end of the pass
    QCOMPARE(state.getDocumentFingerprint(), PDFOCRPagePreparer::computeDocumentFingerprint(document.data()));
    QCOMPARE(documentSpy.count(), 1);

    // A start after the end visits nothing again and reports nothing
    QVERIFY(pass.start().isDone());
    QVERIFY(!pass.isRunning());
    QCoreApplication::processEvents();
    QCOMPARE(readySpy.count(), 3);
    QCOMPARE(finishedSpy.count(), 1);

    // Facts of a page with a result: its words, its words to review, its state
    PDFOCRPageResult result = createResult(1, state.getPageFingerprint(1), QStringLiteral("text"), 40.0);
    QVERIFY(state.setPageResult(state.getRevision(), result));
    const PDFOCRPageFacts facts = pass.getPageFacts(1);
    QVERIFY(facts.hasResult);
    QCOMPARE(facts.state, PDFOCRPageState::Done);
    QCOMPARE(facts.wordCount, 1);
    QCOMPARE(facts.reviewWordCount, 1);
    QVERIFY(!facts.isCorrected);

    // A page without text although not empty (frame convert-ocr-page-no-text)
    PDFOCRPageResult noText;
    noText.pageIndex = 2;
    noText.pageFingerprint = state.getPageFingerprint(2);
    noText.state = PDFOCRPageState::NoText;
    QVERIFY(state.setPageResult(state.getRevision(), noText));
    QVERIFY(pass.getPageFacts(2).isEmptyResultOfNonEmptyPage);
    QVERIFY(!pass.getPageFacts(1).isEmptyResultOfNonEmptyPage);

    // Without a document the pass refuses
    PDFOCRDocumentState empty(nullptr);
    PDFOCRPagePass emptyPass(&empty, nullptr);
    QCOMPARE(emptyPass.start().status, PDFOCRPartStatus::Refused);
}

void OCRRunTest::passVisibleFirst()
{
    // The visible pages first (40 and 41), then from the first visible page outwards, the lower
    // page of a distance first (the order of the contract)
    const PDFInteger pageCount = 64;
    const PDFDocumentPointer document = createDocument(int(pageCount));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    PDFOCRPagePass pass(&state, nullptr);
    QSignalSpy readySpy(&pass, &PDFOCRPagePass::pageReady);
    QSignalSpy finishedSpy(&pass, &PDFOCRPagePass::finished);
    pass.setVisiblePages({ 40, 41 }, QSize());
    QVERIFY(pass.start().isDone());
    QVERIFY(finishedSpy.wait(timeout()));

    std::vector<qint64> expected = { 40, 41 };
    for (PDFInteger distance = 0; distance < pageCount; ++distance)
    {
        for (const PDFInteger pageIndex : { PDFInteger(40) - distance, PDFInteger(40) + distance })
        {
            if (pageIndex >= 0 && pageIndex < pageCount && std::find(expected.cbegin(), expected.cend(), pageIndex) == expected.cend())
            {
                expected.push_back(pageIndex);
            }
        }
    }

    std::vector<qint64> order;
    for (const QList<QVariant>& arguments : readySpy)
    {
        order.push_back(arguments.front().toLongLong());
    }
    QCOMPARE(order, expected);

    // No work of the pass is alive at its end
    QTRY_COMPARE_WITH_TIMEOUT(pass.getLiveWorks(), 0, timeout());
}

void OCRRunTest::passThumbnails()
{
    // More pages than the cache holds
    const PDFInteger pageCount = 300;
    const PDFDocumentPointer document = createDocument(int(pageCount));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    PDFOCRPagePass pass(&state, nullptr);
    QSignalSpy thumbnailSpy(&pass, &PDFOCRPagePass::thumbnailReady);

    // Thumbnails of the visible pages only, without a pass: a page of 200 x 100 pt fits into
    // 32 x 44 pixels at 11.52 DPI = 32 x 16 pixels
    std::vector<PDFInteger> visible;
    for (PDFInteger pageIndex = 0; pageIndex < 10; ++pageIndex)
    {
        visible.push_back(pageIndex);
    }
    pass.setVisiblePages(visible, QSize(32, 44));
    QTRY_COMPARE_WITH_TIMEOUT(thumbnailSpy.count(), 10, timeout());
    for (const PDFInteger pageIndex : visible)
    {
        QCOMPARE(pass.getThumbnail(pageIndex).size(), QSize(32, 16));
    }
    QVERIFY(pass.getThumbnail(10).isNull());
    QCOMPARE(pass.getVisitedPages(), PDFInteger(0));
    QVERIFY(!pass.isRunning());

    // Another size: computed again
    pass.setVisiblePages(visible, QSize(64, 88));
    QTRY_COMPARE_WITH_TIMEOUT(thumbnailSpy.count(), 20, timeout());
    QCOMPARE(pass.getThumbnail(0).size(), QSize(64, 32));

    // The view scrolls over all pages: at most MAXIMUM_THUMBNAILS images, the visible ones kept,
    // the oldest dropped
    for (PDFInteger first = 10; first < pageCount; first += 10)
    {
        visible.clear();
        for (PDFInteger pageIndex = first; pageIndex < first + 10; ++pageIndex)
        {
            visible.push_back(pageIndex);
        }
        const int count = int(thumbnailSpy.count());
        pass.setVisiblePages(visible, QSize(64, 88));
        QTRY_COMPARE_WITH_TIMEOUT(int(thumbnailSpy.count()), count + 10, timeout());
        QVERIFY(pass.getThumbnailCount() <= PDFOCRPagePass::MAXIMUM_THUMBNAILS);
    }
    QCOMPARE(pass.getThumbnailCount(), PDFOCRPagePass::MAXIMUM_THUMBNAILS);
    QVERIFY(!pass.getThumbnail(pageCount - 1).isNull());
    QVERIFY(pass.getThumbnail(0).isNull());

    // A new revision drops the thumbnails of the old pages
    state.setRevision(createEnvironment(createDocument(3)), PDFOCRDocumentFacts());
    QCOMPARE(pass.getThumbnailCount(), 0);
}

void OCRRunTest::passNewRevision()
{
    // A new revision in the middle of the pass (R10c-10): nothing of the old revision reaches the
    // state afterwards - no delivery after the switch is a page of the old revision - and the work of
    // the new revision waits for the canceled old one: the live works, sampled at every turn of the
    // event loop until the end, are never two
    const PDFDocumentPointer first = createDocument(200);
    const PDFDocumentPointer second = createDocument({ 501, 502, 503 });
    PDFOCRDocumentState state(nullptr);
    setDocument(state, first);
    std::vector<QByteArray> secondFingerprints;
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        secondFingerprints.push_back(PDFOCRPagePreparer::computePageFingerprint(second.data(), pageIndex));
    }

    PDFOCRPagePass pass(&state, nullptr);
    QSignalSpy finishedSpy(&pass, &PDFOCRPagePass::finished);

    int pagesOfFirst = 0;
    bool isSwitched = false;
    int deliveriesOfFirstAfterSwitch = 0;
    int maximumLiveWorks = 0;
    std::vector<qint64> pagesAfterSwitch;
    QObject context;
    PDFOCRDocumentState* statePointer = &state;
    connect(&pass, &PDFOCRPagePass::pageReady, &context, [&, statePointer](qint64 pageIndex)
    {
        if (isSwitched)
        {
            // A page of the new revision has its fingerprint of the second document
            pagesAfterSwitch.push_back(pageIndex);
            if (pageIndex < 0 || pageIndex >= 3 || statePointer->getPageFingerprint(pageIndex) != secondFingerprints[size_t(pageIndex)])
            {
                ++deliveriesOfFirstAfterSwitch;
            }
            return;
        }

        if (++pagesOfFirst == 32)
        {
            // The next work of the old revision has just been started: canceled now, it still
            // runs, and the work of the new revision waits for it (never two alive)
            isSwitched = true;
            statePointer->setRevision(createEnvironment(second), PDFOCRDocumentFacts());
            maximumLiveWorks = qMax(maximumLiveWorks, pass.getLiveWorks());
        }
    });
    QTimer sampler;
    sampler.setInterval(0);
    connect(&sampler, &QTimer::timeout, &context, [&]() { maximumLiveWorks = qMax(maximumLiveWorks, pass.getLiveWorks()); });
    sampler.start();

    QVERIFY(pass.start().isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    sampler.stop();
    QVERIFY(isSwitched);
    QCOMPARE(pagesOfFirst, 32);
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(deliveriesOfFirstAfterSwitch, 0);
    QVERIFY(maximumLiveWorks <= 1);

    // Only the pages of the second revision, with their own fingerprints
    std::sort(pagesAfterSwitch.begin(), pagesAfterSwitch.end());
    QCOMPARE(pagesAfterSwitch, std::vector<qint64>({ 0, 1, 2 }));
    QCOMPARE(state.getPageAnalyses().size(), size_t(3));
    QCOMPARE(state.getPageFingerprints().size(), size_t(3));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QCOMPARE(state.getPageFingerprint(pageIndex), PDFOCRPagePreparer::computePageFingerprint(second.data(), pageIndex));
    }
    QTRY_COMPARE_WITH_TIMEOUT(pass.getLiveWorks(), 0, timeout());
}

void OCRRunTest::passOwnLayer()
{
    // A document with the own text layer on page 0, reopened (frame convert-ocr-reopened)
    const PDFDocumentPointer original = createDocument(2);
    const PDFDocumentPointer document = addOwnLayer(*original, 0, QStringLiteral("layered"));
    QVERIFY(document);

    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        state.getSession()->setDirty(false);
        QVERIFY(runPass(state));

        // The layer is the result of the page: read from the document, so nothing is unsaved or
        // unapplied
        const PDFOCRPageResult* result = state.getSession()->getPage(0);
        QVERIFY(result);
        QVERIFY(result->hasResult());
        QCOMPARE(result->getText().trimmed(), QStringLiteral("layered"));
        QVERIFY(!state.hasUnappliedResults());
        QVERIFY(!state.refusesOutsideChanges());
        QVERIFY(!state.getSession()->isDirty());
        QVERIFY(state.getPageAnalysis(0)->hasOwnOCRLayer);
        QVERIFY(!state.getSession()->getPage(1));

        const PDFOCRPagePassData* data = state.getRevisionData<PDFOCRPagePassData>(state.getRevision());
        QVERIFY(data);
        QCOMPARE(data->loadedLayers, std::set<PDFInteger>({ 0 }));
    }

    // The page is in a job: the layer is not offered
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(state.setPagesInWork(state.getRevision(), { 0 }));
        QVERIFY(runPass(state));
        QVERIFY(!state.getSession()->getPage(0));
    }

    // The session has a result of the page: it has the priority
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(state.setPageResult(state.getRevision(), createResult(0, PDFOCRPagePreparer::computePageFingerprint(document.data(), 0), QStringLiteral("session"))));
        QVERIFY(runPass(state));
        QCOMPARE(state.getSession()->getPage(0)->getText().trimmed(), QStringLiteral("session"));
        QVERIFY(state.hasUnappliedResults());
    }
}

void OCRRunTest::passOwnLayerBesideUnappliedResults()
{
    // Stage O4 (the unsaved work): the own layer read back is whole in the document - also when another page has a
    // result that is not applied (then markResultsApplied must not run: it would say the other result is applied)
    const PDFDocumentPointer original = createDocument(2);
    const PDFDocumentPointer document = addOwnLayer(*original, 0, QStringLiteral("layered"));
    QVERIFY(document);

    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(state.setPageResult(state.getRevision(), createResult(1, PDFOCRPagePreparer::computePageFingerprint(document.data(), 1), QStringLiteral("session"))));
    QVERIFY(state.isPageWorkUnsaved(1));
    QVERIFY(runPass(state));

    QCOMPARE(state.getSession()->getPage(0)->getText().trimmed(), QStringLiteral("layered"));
    QVERIFY(!state.isPageWorkUnsaved(0));
    QVERIFY(state.isPageWorkUnsaved(1));
    QVERIFY(state.hasUnsavedWork());
    QVERIFY(state.hasUnappliedResults());
}

void OCRRunTest::passSelections()
{
    // The rules of Check Pages (PG08): without text = no own layer and the class Image or Empty;
    // errors = Error or Canceled; to review = a result with words to review
    const PDFDocumentPointer document = createDocument(5);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    const quint64 revision = state.getRevision();

    auto analysis = [](PDFOCRPageContentClass contentClass, bool hasOwnLayer)
    {
        PDFOCRPageAnalysis result;
        result.contentClass = contentClass;
        result.hasOwnOCRLayer = hasOwnLayer;
        return result;
    };
    QVERIFY(state.setPageAnalysis(revision, 0, analysis(PDFOCRPageContentClass::Image, false)));
    QVERIFY(state.setPageAnalysis(revision, 1, analysis(PDFOCRPageContentClass::Empty, false)));
    QVERIFY(state.setPageAnalysis(revision, 2, analysis(PDFOCRPageContentClass::VisibleText, false)));
    QVERIFY(state.setPageAnalysis(revision, 3, analysis(PDFOCRPageContentClass::Image, true)));
    QVERIFY(state.setPageAnalysis(revision, 4, analysis(PDFOCRPageContentClass::Mixed, false)));

    PDFOCRPageResult error;
    error.pageIndex = 0;
    error.state = PDFOCRPageState::Error;
    QVERIFY(state.setPageResult(revision, error));
    PDFOCRPageResult canceled;
    canceled.pageIndex = 1;
    canceled.state = PDFOCRPageState::Canceled;
    QVERIFY(state.setPageResult(revision, canceled));
    QVERIFY(state.setPageResult(revision, createResult(2, QByteArray("2"), QStringLiteral("low"), 30.0)));
    QVERIFY(state.setPageResult(revision, createResult(3, QByteArray("3"), QStringLiteral("high"), 99.0)));

    PDFOCRPagePass pass(&state, nullptr);
    QCOMPARE(pass.select(PDFOCRPagePass::Selection::WithoutText), std::set<PDFInteger>({ 0, 1 }));
    QCOMPARE(pass.select(PDFOCRPagePass::Selection::WithOwnLayer), std::set<PDFInteger>({ 3 }));
    QCOMPARE(pass.select(PDFOCRPagePass::Selection::WithErrors), std::set<PDFInteger>({ 0, 1 }));
    QCOMPARE(pass.select(PDFOCRPagePass::Selection::ToReview), std::set<PDFInteger>({ 2 }));
}

void OCRRunTest::passEstimate()
{
    // At the effective resolution (PG10, PG12): pages of 144 x 72 pt (2 x 1 in); at 300 DPI
    // 600 x 300 pixels; page 1 at 600 DPI is limited by the image side 1000 of the engine to
    // 500 DPI = 1000 x 500 pixels (too large)
    m_testEngine->setMaximumImageSize(QSize(1000, 1000));
    const PDFDocumentPointer document = createDocument(2, QSizeF(144, 72));
    PDFOCRDocumentState state(nullptr);
    PDFOCRConfiguration configuration = createConfiguration();
    configuration.dpi = 300.0;
    state.getSession()->setConfiguration(configuration);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());

    PDFOCRPageOverride pageOverride;
    pageOverride.dpi = 600.0;
    state.getSession()->setPageOverride(1, pageOverride);

    PDFOCRPagePass pass(&state, nullptr);
    PDFOCRWorkEstimate estimate = pass.estimate({ 0 });
    QCOMPARE(estimate.megapixels, 0.18);
    QCOMPARE(estimate.rasterBytes, qint64(720000));
    QCOMPARE(estimate.tooLargePages, 0);

    estimate = pass.estimate({ 0, 1, 7 });
    QCOMPARE(estimate.megapixels, 0.68);
    QCOMPARE(estimate.rasterBytes, qint64(2720000));
    QCOMPARE(estimate.tooLargePages, 1);
}

void OCRRunTest::passSkew()
{
    // A scan of text lines rotated by 2 degrees clockwise (the sense of QTransform::rotate in the
    // image; frame convert-ocr-skewed), on a page of 8 x 6 in rasterized at 100 DPI; and the same
    // lines straight
    auto createScan = [](double angle)
    {
        QImage image(800, 600, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.translate(400, 300);
        painter.rotate(angle);
        painter.translate(-400, -300);
        for (int y = 60; y < 560; y += 24)
        {
            for (int x = 80; x < 720; x += 40)
            {
                painter.fillRect(QRect(x, y, 30, 8), Qt::black);
            }
        }
        painter.end();
        return image;
    };

    for (const double angle : { 2.0, 0.0 })
    {
        const PDFDocumentPointer document = createImageDocument(createScan(angle), QSizeF(576, 432));
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);

        PDFOCRPagePass pass(&state, nullptr);
        QSignalSpy finishedSpy(&pass, &PDFOCRPagePass::finished);
        QVERIFY(pass.start().isDone());
        QVERIFY(finishedSpy.wait(timeout()));

        // The skewed page has its angle (the estimate steps by 0.25 degree); the straight one has
        // no skew to report
        const PDFOCRPageFacts facts = pass.getPageFacts(0);
        if (angle != 0.0)
        {
            QVERIFY(facts.skewAngle.has_value());
            QVERIFY2(qAbs(*facts.skewAngle - angle) <= 0.25, qPrintable(QString::number(*facts.skewAngle)));
        }
        else
        {
            QVERIFY(!facts.skewAngle.has_value());
        }
    }
}

void OCRRunTest::passDocumentFingerprintRule()
{
    // The owner's rule: above 200 pages only when needed
    const PDFDocumentPointer document = createDocument(201, QSizeF(72, 36), 2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    PDFOCRPagePass pass(&state, nullptr);
    QSignalSpy finishedSpy(&pass, &PDFOCRPagePass::finished);
    QSignalSpy documentSpy(&pass, &PDFOCRPagePass::documentFingerprintReady);
    QVERIFY(pass.start().isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    QCoreApplication::processEvents();
    QVERIFY(state.getDocumentFingerprint().isEmpty());
    QCOMPARE(documentSpy.count(), 0);

    // Asked for: from the fingerprints of the pages, at once
    pass.requestDocumentFingerprint();
    QCOMPARE(documentSpy.count(), 1);
    QCOMPARE(state.getDocumentFingerprint(), PDFOCRPagePreparer::computeDocumentFingerprint(document.data()));

    // Asked for before the pass: computed at its end
    PDFOCRDocumentState other(nullptr);
    setDocument(other, document);
    PDFOCRPagePass otherPass(&other, nullptr);
    QSignalSpy otherSpy(&otherPass, &PDFOCRPagePass::documentFingerprintReady);
    otherPass.requestDocumentFingerprint();
    QVERIFY(otherPass.isRunning());
    QVERIFY(otherSpy.wait(timeout()));
    QCOMPARE(other.getDocumentFingerprint(), state.getDocumentFingerprint());
}

// -------------------------------------------------------------------------
// The run
// -------------------------------------------------------------------------

void OCRRunTest::runRecognizesPages()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-pages"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    // Export only (the policy ReviewOnly): every result is stamped
    PDFOCRConfiguration configuration = createConfiguration();
    configuration.existingTextPolicy = PDFOCRExistingTextPolicy::ReviewOnly;
    state.getSession()->setConfiguration(configuration);

    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QVERIFY(plan.canStart());
    QCOMPARE(plan.recognizeCount, 3);

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy pageSpy(&run, &PDFOCRRun::pageFinished);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    OCRRunActivityLog log;
    QObject context;
    logActivities(state, log, &context);

    std::set<PDFInteger> pagesInWorkAtStart;
    PDFOCRDocumentState* statePointer = &state;
    connect(&state, &PDFOCRDocumentState::pagesInWorkChanged, &context, [&, statePointer]()
    {
        if (pagesInWorkAtStart.empty())
        {
            pagesInWorkAtStart = statePointer->getPagesInWork();
        }
    });

    QVERIFY(run.start(plan).isDone());
    QVERIFY(run.isRunning());

    // The lease of the preparation counts at once: no model management from the first moment
    QVERIFY(runtime->getActiveRecognitionCount() >= 1);
    QVERIFY(!runtime->isModelManagementAllowed());
    QVERIFY(run.getProgress().isPreparing);
    QCOMPARE(run.getProgress().totalPages, 3);

    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(finishedSpy.count(), 1);
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QVERIFY(report.outcome.isDone());
    QCOMPARE(report.summary.donePages, 3);
    QCOMPARE(report.keptResults, 0);

    // The transitions of the design: Preparing -> Recognizing -> None
    QCOMPARE(log.activities, std::vector<PDFOCRActivity>({ PDFOCRActivity::Preparing, PDFOCRActivity::Recognizing, PDFOCRActivity::None }));
    QCOMPARE(pagesInWorkAtStart, std::set<PDFInteger>({ 0, 1, 2 }));
    QVERIFY(state.getPagesInWork().empty());
    QCOMPARE(state.getPhase(), PDFOCRPhase::Result);

    std::set<qint64> finishedPages;
    for (const QList<QVariant>& arguments : pageSpy)
    {
        finishedPages.insert(arguments.front().toLongLong());
    }
    QCOMPARE(finishedPages, std::set<qint64>({ 0, 1, 2 }));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        const PDFOCRPageResult* result = state.getSession()->getPage(pageIndex);
        QVERIFY(result);
        QCOMPARE(result->state, PDFOCRPageState::Done);
        QVERIFY(result->reviewOnly);
        QCOMPARE(result->pageFingerprint, state.getPageFingerprint(pageIndex));
        QVERIFY(result->getText().contains(QStringLiteral("recognized")));
    }

    QVERIFY(!run.isRunning());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QCOMPARE(run.getLiveWorks(), 0);
}

void OCRRunTest::runAnalyzesFirst()
{
    // No pass ran: the preparation analyzes the pages, plans again and recognizes (frame
    // convert-ocr-preparing, "checking the pages")
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-analyzes"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QVERIFY(!plan.canStart());
    QVERIFY(plan.canStartAfterAnalysis());
    QCOMPARE(plan.unanalyzedCount, 3);

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(plan).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    QVERIFY(finishedSpy.front().front().value<PDFOCRRunReport>().outcome.isDone());
    QCOMPARE(state.getPageAnalyses().size(), size_t(3));
    QCOMPARE(state.getPageFingerprints().size(), size_t(3));
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1, 2 }));
}

void OCRRunTest::runAnalysisSkipsEverything()
{
    // After the analysis no page is left to recognize (the own layer is skipped): the run ends
    // Refused with the reason of the plan, the page is marked Skipped with its reason (RN09)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-skips"));
    const PDFDocumentPointer document = addOwnLayer(*createDocument(1), 0, QStringLiteral("layer"));
    QVERIFY(document);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QVERIFY(plan.canStartAfterAnalysis());

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(plan).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(report.outcome.reason, QStringLiteral("There is no page to recognize: every checked page is skipped."));
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QCOMPARE(runtime->getJobCount(), 0);

    const PDFOCRPageResult* result = state.getSession()->getPage(0);
    QVERIFY(result);
    QCOMPARE(result->state, PDFOCRPageState::Skipped);
    QCOMPARE(result->skipReason, QStringLiteral("Page already has an own OCR layer. Use the mode replacing the own layer."));

    const PDFOCRRunData* data = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    QVERIFY(data);
    QCOMPARE(data->skippedPages.size(), size_t(1));
    QCOMPARE(data->skippedPages.front().skipReason, PDFOCRRunPagePlan::SkipReason::OwnLayer);
}

void OCRRunTest::runRefusals()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-refusals"));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    // A plan of another revision (the stale text of the state)
    const PDFOCRRunPlan stalePlan = createPlan(state, runtime.get());
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    PDFOCRPartOutcome outcome = run.start(stalePlan);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRDocumentState::getStalePlanText());
    QVERIFY(!run.isRunning());
    QVERIFY(runPass(state));

    // A plan, which cannot start: its reason
    PDFOCRConfiguration configuration = createConfiguration();
    configuration.languages.clear();
    state.getSession()->setConfiguration(configuration);
    outcome = run.start(createPlan(state, runtime.get()));
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, QStringLiteral("At least one language must be selected."));
    state.getSession()->setConfiguration(createConfiguration());

    // The tool writes into the document: no start
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    outcome = run.start(createPlan(state, runtime.get()));
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(state.getActivity(), PDFOCRActivity::Applying);
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // A second start while one runs
    m_allowed = 0;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    outcome = run.start(createPlan(state, runtime.get()));
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, QStringLiteral("A recognition is already running."));
    m_allowed = 1000000;
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(finishedSpy.count(), 1);

    // Nothing was started by a refusal
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());

    // Without a runtime, or after its end
    PDFOCRRun withoutRuntime(&state, nullptr, nullptr);
    QCOMPARE(withoutRuntime.start(createPlan(state, runtime.get())).status, PDFOCRPartStatus::Refused);
    runtime->shutdown();
    outcome = run.start(createPlan(state, runtime.get()));
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
}

void OCRRunTest::runStopDuringRecognition()
{
    // Two pages pass the engine, the third waits; Stop: the finished pages stay (frames 52 - 53)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-stop"));
    const PDFDocumentPointer document = createDocument(4);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document, 1);
    QVERIFY(runPass(state));

    m_allowed = 2;
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy pageSpy(&run, &PDFOCRRun::pageFinished);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    OCRRunActivityLog log;
    QObject context;
    logActivities(state, log, &context);

    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(int(pageSpy.count()), 2, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 3, timeout());
    QCOMPARE(run.getProgress().finishedPages, 2);
    QCOMPARE(run.getProgress().totalPages, 4);

    run.stop();
    QCOMPARE(state.getActivity(), PDFOCRActivity::Stopping);
    QVERIFY(run.getProgress().isStopping);
    QVERIFY(run.isRunning());

    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(report.summary.donePages, 2);
    QCOMPARE(report.summary.canceledPages, 2);
    QCOMPARE(log.activities, std::vector<PDFOCRActivity>({ PDFOCRActivity::Preparing, PDFOCRActivity::Recognizing, PDFOCRActivity::Stopping, PDFOCRActivity::None }));

    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1 }));
    QCOMPARE(state.getSession()->getPage(2)->state, PDFOCRPageState::Canceled);
    QCOMPARE(state.getSession()->getPage(3)->state, PDFOCRPageState::Canceled);
    QVERIFY(state.getPagesInWork().empty());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
}

void OCRRunTest::runStopKeepsPreviousResults()
{
    // A repeated recognition stopped: the previous results of the pages not recognized again are
    // kept (JOB-05, frame convert-ocr-stopped-again)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-kept"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document, 1);
    QVERIFY(runPass(state));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        QVERIFY(state.setPageResult(state.getRevision(), createResult(pageIndex, state.getPageFingerprint(pageIndex), QStringLiteral("previous"))));
    }

    m_allowed = 1;
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy pageSpy(&run, &PDFOCRRun::pageFinished);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(int(pageSpy.count()), 1, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 2, timeout());

    // A page with a result keeps it and its state while it is in work; a finished page leaves the
    // work at once (the review of stage O3 may edit it while the others are recognized)
    QVERIFY(state.isPageInWork(1));
    QVERIFY(state.isPageInWork(2));
    QVERIFY(!state.isPageInWork(0));
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Done);

    run.stop();
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(report.keptResults, 2);
    QCOMPARE(state.getSession()->getPage(0)->getText().trimmed(), QStringLiteral("recognized line"));
    QCOMPARE(state.getSession()->getPage(1)->getText().trimmed(), QStringLiteral("previous"));
    QCOMPARE(state.getSession()->getPage(2)->getText().trimmed(), QStringLiteral("previous"));
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1, 2 }));
}

void OCRRunTest::runStopDuringPreparation()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-preparation"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    // No pass: the preparation has work. Stopped before its result arrives (no event in between):
    // the run ends at once, nothing was recognized
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    OCRRunActivityLog log;
    QObject context;
    logActivities(state, log, &context);

    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(runtime->getActiveRecognitionCount() >= 1);
    run.stop();
    QCOMPARE(finishedSpy.count(), 1);
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(report.outcome.reason, QStringLiteral("The recognition was not started."));
    QVERIFY(!run.isRunning());
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QCOMPARE(log.activities, std::vector<PDFOCRActivity>({ PDFOCRActivity::Preparing, PDFOCRActivity::None }));

    // The lease of the canceled preparation lasts until its data die, then the management of the
    // models is allowed again; the canceled work delivers nothing
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QVERIFY(runtime->isModelManagementAllowed());
    QCOMPARE(runtime->getJobCount(), 0);
    QVERIFY(state.getPageAnalyses().empty());

    // A start right after a stop: the second preparation waits for the canceled one (never two
    // alive), then the run ends normally
    finishedSpy.clear();
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    run.stop();
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    int maximumLiveWorks = run.getLiveWorks();
    QElapsedTimer timer;
    timer.start();
    while (finishedSpy.count() < 2 && timer.elapsed() < timeout())
    {
        maximumLiveWorks = qMax(maximumLiveWorks, run.getLiveWorks());
        QCoreApplication::processEvents();
    }
    QCOMPARE(finishedSpy.count(), 2);
    QVERIFY(maximumLiveWorks <= 1);
    QVERIFY(finishedSpy.back().front().value<PDFOCRRunReport>().outcome.isDone());
    QCOMPARE(state.getResultPages().size(), size_t(3));

    // The work of the preparation holds its lease while it has not returned, also after the event
    // loop ran: the work cannot return here - every thread of the global pool is busy, the work waits
    // in the queue of the pool (R10a-11: the condition the assertion needs, not a time)
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    PDFOCRDocumentState large(nullptr);
    setDocument(large, createDocument(200, QSizeF(72, 36), 2));
    PDFOCRRun largeRun(&large, runtime.get(), nullptr);
    QSignalSpy largeSpy(&largeRun, &PDFOCRRun::finished);
    std::atomic<bool> release = false;
    std::atomic<int> blocked = 0;
    auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
    QVERIFY(blockGlobalPool(&release, &blocked));
    QVERIFY(largeRun.start(createPlan(large, runtime.get())).isDone());
    QCoreApplication::processEvents();
    QVERIFY(largeRun.getProgress().isPreparing);
    QVERIFY(runtime->getActiveRecognitionCount() >= 1);
    QVERIFY(!runtime->isModelManagementAllowed());
    release = true;
    QVERIFY(largeSpy.wait(timeout()));
}

void OCRRunTest::runPageError()
{
    // One page fails (its language "err" makes the engine fail): an error of the page, the run is
    // Done with the count of the failed pages (frame convert-ocr-done-errors)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-error"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    PDFOCRPageOverride pageOverride;
    pageOverride.languages = QStringList({ QStringLiteral("err") });
    state.getSession()->setPageOverride(1, pageOverride);

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    int failedPages = 0;
    QObject context;
    PDFOCRRun* runPointer = &run;
    connect(&run, &PDFOCRRun::pageFinished, &context, [&failedPages, runPointer]() { failedPages = runPointer->getProgress().failedPages; });

    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QVERIFY(report.outcome.isDone());
    QCOMPARE(report.summary.errorPages, 1);
    QCOMPARE(report.summary.donePages, 2);
    QCOMPARE(failedPages, 1);

    const PDFOCRPageResult* failed = state.getSession()->getPage(1);
    QCOMPARE(failed->state, PDFOCRPageState::Error);
    QVERIFY(failed->error.isError());
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 2 }));

    // The facts of the page carry the error (the row of the page list)
    PDFOCRPagePass pass(&state, nullptr);
    QVERIFY(pass.getPageFacts(1).error.isError());
    QCOMPARE(pass.select(PDFOCRPagePass::Selection::WithErrors), std::set<PDFInteger>({ 1 }));
}

void OCRRunTest::runMissingModel()
{
    // A model removed between the plan and the run (the list was read before): the resolution of
    // the preparation fails, nothing is downloaded, nothing recognized (frame convert-ocr-run-error)
    std::shared_ptr<OCRRunManagedEngineFactory> managed = std::make_shared<OCRRunManagedEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(managed);
    auto unregister = qScopeGuard([]() { PDFOCREngineRegistry::getInstance()->unregisterFactory(QStringLiteral("tesseract")); });

    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-missing"));
    const PDFDocumentPointer document = createDocument(1);
    PDFOCRDocumentState state(nullptr);
    PDFOCRConfiguration configuration = createConfiguration();
    configuration.engineId = QStringLiteral("tesseract");
    configuration.languages = { QStringLiteral("ces") };
    state.getSession()->setConfiguration(configuration);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QVERIFY(runPass(state));

    // Planned without the list of the models (not checked there)
    const PDFOCRRunPlan plan = createPlan(state, nullptr);
    QVERIFY(plan.canStart());

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(plan).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QCOMPARE(report.summary.criticalError.code, PDFOCRErrorCode::MissingModel);
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QCOMPARE(runtime->getJobCount(), 0);
    QVERIFY(state.getResultPages().empty());
    QCOMPARE(m_entered.load(), 0);
}

void OCRRunTest::runAbandon()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-abandon"));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);

    // Without a run nothing happens
    run.abandon();
    QCOMPARE(finishedSpy.count(), 0);

    // Page 1 failed before: it waits as Pending in the run and gets its state back
    PDFOCRPageResult failed;
    failed.pageIndex = 1;
    failed.state = PDFOCRPageState::Error;
    QVERIFY(state.setPageResult(state.getRevision(), failed));

    // While the job runs: Canceled once, the job released, its late results reach nobody
    m_allowed = 0;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Pending);
    run.abandon();
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Error);
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.front().front().value<PDFOCRRunReport>().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(!run.isRunning());
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(state.getPagesInWork().empty());

    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QCoreApplication::processEvents();
    QCOMPARE(finishedSpy.count(), 1);
    QVERIFY(state.getResultPages().empty());
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Error);

    // While it is prepared
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    run.abandon();
    QCOMPARE(finishedSpy.count(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QVERIFY(state.getResultPages().empty());
}

void OCRRunTest::runNewRevision()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-revision"));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);

    // During the job: the run gives itself up, nothing of the old revision reaches the state
    m_allowed = 0;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    state.setRevision(createEnvironment(createDocument(2)), PDFOCRDocumentFacts());
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.front().front().value<PDFOCRRunReport>().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(!run.isRunning());
    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QCoreApplication::processEvents();
    QVERIFY(state.getResultPages().empty());
    QVERIFY(state.getSession()->getPages().empty());

    // During the preparation
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    state.setRevision(createEnvironment(createDocument(2)), PDFOCRDocumentFacts());
    QCOMPARE(finishedSpy.count(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QCOMPARE(runtime->getJobCount(), 0);
    QVERIFY(state.getPageAnalyses().empty());

    // R10a-6: a page, which failed before, waits as Pending in the job; a new revision abandons the
    // run and the page gets its state back (Pending means nothing outside of a run)
    QVERIFY(runPass(state));
    PDFOCRPageResult failed;
    failed.pageIndex = 1;
    failed.state = PDFOCRPageState::Error;
    QVERIFY(state.setPageResult(state.getRevision(), failed));
    m_entered = 0;
    m_allowed = 0;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Pending);
    state.setRevision(createEnvironment(createDocument(2)), PDFOCRDocumentFacts());
    QCOMPARE(finishedSpy.count(), 3);
    QVERIFY(state.getSession()->getPage(1));
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Error);
    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
}

void OCRRunTest::runPagesOfTheRun()
{
    // R10a-4 / R10b-2: the pages of the run and its skipped pages are the run's (PDFOCRRunData): the
    // started plan at the start, the final plan after the analysis - a page the final plan skipped
    // is never a page of the run
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-pages-data"));
    const PDFDocumentPointer document = addOwnLayer(*createDocument(3), 1, QStringLiteral("layer"));
    QVERIFY(document);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QCOMPARE(plan.unanalyzedCount, 3);
    QVERIFY(run.start(plan).isDone());
    const PDFOCRRunData* data = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    QVERIFY(data);
    QCOMPARE(data->pages, std::vector<PDFInteger>({ 0, 1, 2 }));
    QVERIFY(data->skippedPages.empty());

    QVERIFY(finishedSpy.wait(timeout()));
    QVERIFY(finishedSpy.front().front().value<PDFOCRRunReport>().outcome.isDone());
    data = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    QCOMPARE(data->pages, std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(data->skippedPages.size(), size_t(1));
    QCOMPARE(data->skippedPages.front().pageIndex, PDFInteger(1));
    QCOMPARE(data->skippedPages.front().skipReason, PDFOCRRunPagePlan::SkipReason::OwnLayer);

    // A run of chosen pages (every page analyzed now): its own pages, the skips of before are gone
    const PDFOCRRunPlan chosen = PDFOCRRunPlanner::plan(PDFOCRRunPlanner::createInput(&state, { 2 }, PDFOCRRunPolicy(), runtime.get()));
    QVERIFY(chosen.canStart());
    QVERIFY(run.start(chosen).isDone());
    data = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    QCOMPARE(data->pages, std::vector<PDFInteger>({ 2 }));
    QVERIFY(data->skippedPages.empty());
    QVERIFY(finishedSpy.wait(timeout()));

    // A plan without pages to analyze (the pass ran) is the final plan at once: its pages and its
    // skipped page are the run's from the start, and the skipped page is marked (RN09)
    PDFOCRDocumentState analyzed(nullptr);
    setDocument(analyzed, document);
    QVERIFY(runPass(analyzed));
    const PDFOCRRunPlan all = createPlan(analyzed, runtime.get());
    QCOMPARE(all.unanalyzedCount, 0);

    // The pass has read the own layer of page 1 back as its result: without it the skip is marked
    analyzed.getSession()->clearPageResult(1);
    QVERIFY(!analyzed.getSession()->getPage(1) || !analyzed.getSession()->getPage(1)->hasResult());
    QVERIFY(!analyzed.getSession()->getPage(1) || analyzed.getSession()->getPage(1)->state != PDFOCRPageState::Skipped);
    PDFOCRRun analyzedRun(&analyzed, runtime.get(), nullptr);
    QSignalSpy analyzedSpy(&analyzedRun, &PDFOCRRun::finished);
    QVERIFY(analyzedRun.start(all).isDone());
    data = analyzed.getRevisionData<PDFOCRRunData>(analyzed.getRevision());
    QVERIFY(data);
    QCOMPARE(data->pages, std::vector<PDFInteger>({ 0, 2 }));
    QCOMPARE(data->skippedPages.size(), size_t(1));
    QVERIFY(analyzed.getSession()->getPage(1));
    QCOMPARE(analyzed.getSession()->getPage(1)->state, PDFOCRPageState::Skipped);
    QVERIFY(analyzedSpy.wait(timeout()));
}

void OCRRunTest::runPlanIsTheJob()
{
    // R10a-2 (W03): the job is the plan that was started. The settings change while the pages are
    // analyzed (the language "err" makes the test engine fail a page): the run neither plans again
    // nor recognizes with them
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-plan-job"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QCOMPARE(plan.unanalyzedCount, 3);
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(plan).isDone());

    PDFOCRConfiguration changed = createConfiguration();
    changed.languages = { QStringLiteral("err") };
    state.getSession()->setConfiguration(changed);
    PDFOCRPageOverride pageOverride;
    pageOverride.languages = QStringList({ QStringLiteral("err") });
    state.getSession()->setPageOverride(1, pageOverride);

    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QVERIFY(report.outcome.isDone());
    QCOMPARE(report.summary.donePages, 3);
    QCOMPARE(report.summary.errorPages, 0);
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1, 2 }));
}

void OCRRunTest::runGenerationInSlot()
{
    // R10a-7: a slot of the state stops the run and starts another one on the same revision. The frame
    // of the old run ends there: nothing more of the old preparation reaches the state before the
    // event loop runs again (a marker posted by the slot comes before the work of the new run)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-generation"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QCOMPARE(plan.unanalyzedCount, 3);
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);

    bool isRestarted = false;
    bool isMarkerReached = false;
    int lateChanges = 0;
    QObject context;
    PDFOCRRun* runPointer = &run;
    connect(&state, &PDFOCRDocumentState::pageChanged, &context, [&, runPointer]()
    {
        if (!isRestarted)
        {
            isRestarted = true;
            runPointer->stop();
            QVERIFY(runPointer->start(plan).isDone());
            QMetaObject::invokeMethod(&context, [&isMarkerReached]() { isMarkerReached = true; }, Qt::QueuedConnection);
        }
        else if (!isMarkerReached)
        {
            ++lateChanges;
        }
    });

    QVERIFY(run.start(plan).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(int(finishedSpy.count()), 2, timeout());
    QVERIFY(isRestarted);
    QCOMPARE(lateChanges, 0);
    QCOMPARE(finishedSpy.at(0).front().value<PDFOCRRunReport>().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(finishedSpy.at(1).front().value<PDFOCRRunReport>().outcome.isDone());
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1, 2 }));
}

void OCRRunTest::runDroppedWorkDoesNotWait()
{
    // R10a-8: a work counts as alive until its captured data die - also a work the pool dropped
    // before it ran. Every thread of the global pool is busy, a start queues the work, a stop
    // cancels it, the pool drops it: the next start does not wait for it for ever.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-dropped"));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    std::atomic<bool> release = false;
    std::atomic<int> blocked = 0;
    auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
    QVERIFY(blockGlobalPool(&release, &blocked));

    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QCOMPARE(run.getLiveWorks(), 1);
    run.stop();
    QThreadPool::globalInstance()->clear();
    QCOMPARE(run.getLiveWorks(), 0);

    // The pass: the same
    PDFOCRDocumentState passState(nullptr);
    setDocument(passState, createDocument(2));
    PDFOCRPagePass pass(&passState, nullptr);
    QVERIFY(pass.start().isDone());
    QCOMPARE(pass.getLiveWorks(), 1);
    pass.cancel();
    QThreadPool::globalInstance()->clear();
    QCOMPARE(pass.getLiveWorks(), 0);

    release = true;
    QThreadPool::globalInstance()->waitForDone();

    // The next starts go on
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(int(finishedSpy.count()), 2, timeout());
    QVERIFY(finishedSpy.back().front().value<PDFOCRRunReport>().outcome.isDone());
    QSignalSpy passSpy(&pass, &PDFOCRPagePass::finished);
    QVERIFY(pass.start().isDone());
    QVERIFY(passSpy.wait(timeout()));
}

void OCRRunTest::runProgressWithEarlyFailures()
{
    // R10a-15: a page, whose content cannot be read, analyzed by the preparation of the run - its
    // error is the reason of the failed analysis (the one the page pass has for it), not a generic
    // text. R10a-10: the progress is the failed pages plus the count of the job (the workers count a
    // page before its result reaches the GUI thread); the remaining time from the job's numbers.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-early-failures"));
    const PDFDocumentPointer document = createDocumentWithBrokenPage(5, 0);

    // The reason the page pass gives for the page (another state of the same document)
    PDFOCRDocumentState passState(nullptr);
    setDocument(passState, document);
    QVERIFY(runPass(passState));
    const PDFOCRPagePassData* passData = passState.getRevisionData<PDFOCRPagePassData>(passState.getRevision());
    QVERIFY(passData && passData->errors.count(0));
    const QString reason = passData->errors.at(0).message;
    QVERIFY(!reason.isEmpty());

    // (a) Not analyzed before the run: the preparation analyzes the page, its error goes where the pass
    // keeps it (the facts of the page, the page list)
    {
        PDFOCRDocumentState unanalyzed(nullptr);
        setDocument(unanalyzed, document, 1);
        PDFOCRRun unanalyzedRun(&unanalyzed, runtime.get(), nullptr);
        QSignalSpy unanalyzedSpy(&unanalyzedRun, &PDFOCRRun::finished);
        QVERIFY(unanalyzedRun.start(createPlan(unanalyzed, runtime.get())).isDone());
        QVERIFY(unanalyzedSpy.wait(timeout()));
        PDFOCRPagePass facts(&unanalyzed, nullptr);
        QCOMPARE(facts.getPageFacts(0).error.message, reason);
    }

    // (b) The page was analyzed as a scan, its fingerprint is not known: the preparation computes it,
    // it fails - the page fails before the job with the reason of the failure
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document, 1);
    QVERIFY(runPass(state));
    PDFOCRPageAnalysis scan;
    scan.contentClass = PDFOCRPageContentClass::Image;
    scan.hasImages = true;
    scan.imageCount = 1;
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, scan));
    QVERIFY(state.getPageFingerprint(0).isEmpty());

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy pageSpy(&run, &PDFOCRRun::pageFinished);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    m_entered = 0;
    m_allowed = 0;
    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QCOMPARE(plan.recognizeCount, 5);
    QVERIFY(run.start(plan).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    const PDFOCRPageResult* failed = state.getSession()->getPage(0);
    QVERIFY(failed);
    QCOMPARE(failed->state, PDFOCRPageState::Error);
    QCOMPARE(failed->error.message, reason);
    QCOMPARE(run.getProgress().totalPages, 5);
    QCOMPARE(run.getProgress().finishedPages, 1);

    // Two pages pass the engine; their results wait in the queue of the GUI thread (no event loop):
    // the progress counts them already
    m_allowed = 2;
    QElapsedTimer timer;
    timer.start();
    while (run.getProgress().finishedPages < 3 && timer.elapsed() < timeout())
    {
        QThread::msleep(2);
    }
    QCOMPARE(run.getProgress().finishedPages, 3);
    QCOMPARE(run.getProgress().failedPages, 1);

    // Delivered: two pages of the job are fewer than REMAINING_ESTIMATE_PAGES - no estimate yet (the
    // page that failed before the job is no work of the job)
    QTRY_COMPARE_WITH_TIMEOUT(int(pageSpy.count()), 2, timeout());
    QCOMPARE(run.getProgress().finishedPages, 3);
    QCOMPARE(run.getProgress().remainingMilliseconds, qint64(-1));

    m_allowed = 1000000;
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 1, 2, 3, 4 }));
}

void OCRRunTest::runJobDisconnected()
{
    // The answer to the question of the review R10a: the run is no receiver of its job any more once
    // it has abandoned it or the job has finished (QObject::disconnect finds nothing to disconnect)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-disconnected"));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    m_allowed = 0;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(runtime->getJobCount(), 1);
    QPointer<PDFOCRRuntimeJob> job = runtime->findChildren<PDFOCRRuntimeJob*>().value(0);
    QVERIFY(job);
    run.abandon();
    QVERIFY(job);
    QVERIFY(!QObject::disconnect(job.data(), nullptr, &run, nullptr));
    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());

    // A job that finished
    bool isDisconnectedAtEnd = false;
    bool isJobAliveAtEnd = false;
    QPointer<PDFOCRRuntimeJob> finishedJob;
    QObject context;
    PDFOCRRuntime* runtimePointer = runtime.get();
    PDFOCRRun* runPointer = &run;
    connect(&run, &PDFOCRRun::pageFinished, &context, [&finishedJob, runtimePointer]()
    {
        if (!finishedJob)
        {
            finishedJob = runtimePointer->findChildren<PDFOCRRuntimeJob*>().value(0);
        }
    });
    connect(&run, &PDFOCRRun::finished, &context, [&, runPointer]()
    {
        isJobAliveAtEnd = finishedJob;
        isDisconnectedAtEnd = finishedJob && !QObject::disconnect(finishedJob.data(), nullptr, runPointer, nullptr);
    });
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(int(finishedSpy.count()), 2, timeout());
    QVERIFY(isJobAliveAtEnd);
    QVERIFY(isDisconnectedAtEnd);
}

void OCRRunTest::canvasPreprocessingChanged()
{
    // R10a-16: the working image of a result says whether the preprocessing of now differs from the one
    // the recognition recorded (PDFOCRPageGeometry::pipeline); the caption names the settings of now then
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("canvas-preprocessing"));
    const PDFDocumentPointer document = createDocument(1, QSizeF(200, 100), 8);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    QVERIFY(state.getSession()->getPage(0)->hasResult());

    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy imageSpy(&images, &PDFOCRCanvasImages::imageReady);
    auto requestImage = [&images, &imageSpy](PDFOCRCanvasImageRequest::Kind kind)
    {
        const int count = int(imageSpy.count());
        PDFOCRCanvasImageRequest request;
        request.pageIndex = 0;
        request.kind = kind;
        request.maximumSize = QSize(100, 100);
        return images.request(request).isDone() && QTest::qWaitFor([&imageSpy, count]() { return imageSpy.count() > count; }, timeout());
    };

    // The settings of the recognition: the same preprocessing
    QVERIFY(requestImage(PDFOCRCanvasImageRequest::Kind::Working));
    QCOMPARE(images.getImage().caption, PDFOCRCanvasImage::Caption::LastRecognition);
    QVERIFY(!images.getImage().isPreprocessingChanged);

    // Inverted now: the image is made with the inversion the recognition did not do
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.preprocessing.invert = true;
    state.getSession()->setConfiguration(configuration);
    QVERIFY(requestImage(PDFOCRCanvasImageRequest::Kind::Working));
    QCOMPARE(images.getImage().caption, PDFOCRCanvasImage::Caption::LastRecognition);
    QVERIFY(images.getImage().isPreprocessingChanged);

    // A manual rotation of now differs from the rotation of the recognition too
    configuration.preprocessing.invert = false;
    configuration.preprocessing.rotation = 90;
    state.getSession()->setConfiguration(configuration);
    QVERIFY(requestImage(PDFOCRCanvasImageRequest::Kind::Working));
    QVERIFY(images.getImage().isPreprocessingChanged);

    // The original has no preprocessing
    QVERIFY(requestImage(PDFOCRCanvasImageRequest::Kind::Original));
    QVERIFY(!images.getImage().isPreprocessingChanged);
}

void OCRRunTest::passThumbnailBytes()
{
    // R10a-12: the cache of the thumbnails is bounded by bytes too. 24 visible pages of 1024 x 1024
    // points ask thumbnails of 1024 x 1024 pixels (72 DPI, 4 MiB each): the count bound (256) would
    // keep all 96 MiB; the bytes bound keeps MAXIMUM_THUMBNAIL_BYTES - the first 16 visible pages
    const PDFDocumentPointer document = createDocument(24, QSizeF(1024, 1024), 4);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    PDFOCRPagePass pass(&state, nullptr);

    const QSize size(1024, 1024);
    const int limit = int(PDFOCRPagePass::MAXIMUM_THUMBNAIL_BYTES / (qint64(1024) * 1024 * 4));
    QCOMPARE(PDFOCRPagePass::getThumbnailPageLimit(size), limit);
    QCOMPARE(limit, 16);

    std::vector<PDFInteger> visible;
    for (PDFInteger pageIndex = 0; pageIndex < 24; ++pageIndex)
    {
        visible.push_back(pageIndex);
    }
    QSignalSpy thumbnailSpy(&pass, &PDFOCRPagePass::thumbnailReady);
    pass.setVisiblePages(visible, size);
    QTRY_VERIFY_WITH_TIMEOUT(!pass.getThumbnail(limit - 1).isNull() && pass.getLiveWorks() == 0 && !pass.isRunning(), timeout());
    QCoreApplication::processEvents();
    QTRY_COMPARE_WITH_TIMEOUT(pass.getLiveWorks(), 0, timeout());

    // Only the thumbnails the cache keeps are made (the peak of the batch, the header): one per page
    // of the first 16 visible pages, none for the pages behind them
    std::set<PDFInteger> thumbnailPages;
    for (const QList<QVariant>& arguments : std::as_const(thumbnailSpy))
    {
        thumbnailPages.insert(arguments.at(0).toLongLong());
    }
    QCOMPARE(thumbnailSpy.count(), limit);
    QCOMPARE(int(thumbnailPages.size()), limit);
    QCOMPARE(*thumbnailPages.rbegin(), PDFInteger(limit - 1));

    QVERIFY2(pass.getThumbnailCount() <= limit, qPrintable(QString::number(pass.getThumbnailCount())));
    QVERIFY(pass.getThumbnailBytes() <= PDFOCRPagePass::MAXIMUM_THUMBNAIL_BYTES);
    for (PDFInteger pageIndex = 0; pageIndex < limit; ++pageIndex)
    {
        QCOMPARE(pass.getThumbnail(pageIndex).size(), size);
    }

    // The view scrolls to the other 8 pages: their thumbnails come, the least recently used go - the bytes stay
    // bounded although the count (24) is far below MAXIMUM_THUMBNAILS
    visible.clear();
    for (PDFInteger pageIndex = 16; pageIndex < 24; ++pageIndex)
    {
        visible.push_back(pageIndex);
    }
    pass.setVisiblePages(visible, size);
    QTRY_VERIFY_WITH_TIMEOUT(!pass.getThumbnail(23).isNull() && pass.getLiveWorks() == 0, timeout());
    QVERIFY(pass.getThumbnailBytes() <= PDFOCRPagePass::MAXIMUM_THUMBNAIL_BYTES);
    QVERIFY(pass.getThumbnailCount() <= limit);
    for (PDFInteger pageIndex = 16; pageIndex < 24; ++pageIndex)
    {
        QCOMPARE(pass.getThumbnail(pageIndex).size(), size);
    }
}

void OCRRunTest::runRuntimeEnd_data()
{
    QTest::addColumn<int>("phase");      // 0 preparing, 1 recognizing, 2 stopping, 3 the runtime destroyed while recognizing
    QTest::newRow("preparing") << 0;
    QTest::newRow("recognizing") << 1;
    QTest::newRow("stopping") << 2;
    QTest::newRow("runtime destroyed") << 3;
}

void OCRRunTest::runRuntimeEnd()
{
    // The end of the application with a run in each phase: the run ends Failed once, the state is
    // left without an activity
    QFETCH(int, phase);

    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-end-%1").arg(phase));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    m_allowed = 0;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());

    if (phase > 0)
    {
        QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
        QCOMPARE(state.getActivity(), PDFOCRActivity::Recognizing);
    }
    if (phase == 2)
    {
        run.stop();
        QCOMPARE(state.getActivity(), PDFOCRActivity::Stopping);
    }

    if (phase == 3)
    {
        runtime.reset();
    }
    else
    {
        runtime->shutdown();
    }

    QTRY_COMPARE_WITH_TIMEOUT(int(finishedSpy.count()), 1, timeout());
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Failed);
    QCOMPARE(report.outcome.reason, PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    QVERIFY(!run.isRunning());
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(state.getPagesInWork().empty());

    m_allowed = 1000000;
    QCoreApplication::processEvents();
    QCOMPARE(finishedSpy.count(), 1);
}

// -------------------------------------------------------------------------
// A large document
// -------------------------------------------------------------------------

void OCRRunTest::twoThousandPages()
{
    // A document of 2 000 small pages written into the folder of the row and read back. Bounds
    // asserted: at most MAXIMUM_THUMBNAILS thumbnails, at most one live work of the pass and of
    // the run, one job, one analysis, one fingerprint and one result per page; a stop in the
    // middle leaves nothing running.
    const PDFInteger pageCount = 2000;
    const QString fileName = m_temporaryDirectory.filePath(QStringLiteral("two-thousand.pdf"));
    {
        const PDFDocumentPointer generated = createDocument(int(pageCount), QSizeF(72, 36), 4);
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        QVERIFY(bool(PDFDocumentWriter(nullptr).write(&file, generated.data())));
    }
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocumentPointer document(new PDFDocument(reader.readFromBuffer(file.readAll())));
    QCOMPARE(PDFInteger(document->getCatalog()->getPageCount()), pageCount);

    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("two-thousand"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document, PDFOCRConfiguration::getDefaultWorkerCount());

    // The pass with the visible pages 1000 - 1009
    PDFOCRPagePass pass(&state, nullptr);
    QSignalSpy finishedSpy(&pass, &PDFOCRPagePass::finished);
    std::vector<qint64> order;
    int maximumPassWorksAtDelivery = 0;
    QObject context;
    PDFOCRPagePass* passPointer = &pass;
    connect(&pass, &PDFOCRPagePass::pageReady, &context, [&order, &maximumPassWorksAtDelivery, passPointer](qint64 pageIndex)
    {
        // At a delivery: the delivered work is gone, at most its successor lives (the case of two
        // live works - a canceled one and a new one - is asserted by runStopDuringPreparation and
        // runDroppedWorkDoesNotWait)
        order.push_back(pageIndex);
        maximumPassWorksAtDelivery = qMax(maximumPassWorksAtDelivery, passPointer->getLiveWorks());
    });

    std::vector<PDFInteger> visible;
    for (PDFInteger pageIndex = 1000; pageIndex < 1010; ++pageIndex)
    {
        visible.push_back(pageIndex);
    }
    pass.setVisiblePages(visible, QSize(32, 44));
    QVERIFY(pass.start().isDone());
    QVERIFY(finishedSpy.wait(timeout(120000)));
    QCOMPARE(order.size(), size_t(pageCount));
    QCOMPARE(std::set<qint64>(order.cbegin(), order.cbegin() + 10), std::set<qint64>(visible.cbegin(), visible.cend()));
    QCOMPARE(state.getPageAnalyses().size(), size_t(pageCount));
    QCOMPARE(state.getPageFingerprints().size(), size_t(pageCount));
    QVERIFY(maximumPassWorksAtDelivery <= 1);
    QVERIFY(state.getDocumentFingerprint().isEmpty());

    // The view scrolls over every page
    QSignalSpy thumbnailSpy(&pass, &PDFOCRPagePass::thumbnailReady);
    for (PDFInteger first = 0; first < pageCount; first += 50)
    {
        visible.clear();
        for (PDFInteger pageIndex = first; pageIndex < first + 50; ++pageIndex)
        {
            visible.push_back(pageIndex);
        }
        pass.setVisiblePages(visible, QSize(32, 44));
        QTRY_VERIFY_WITH_TIMEOUT(!pass.getThumbnail(first + 49).isNull() && !pass.getThumbnail(first).isNull(), timeout());
        QVERIFY(pass.getThumbnailCount() <= PDFOCRPagePass::MAXIMUM_THUMBNAILS);
    }
    QCOMPARE(pass.getThumbnailCount(), PDFOCRPagePass::MAXIMUM_THUMBNAILS);

    // The plan of every page: linear, every page to recognize
    const PDFOCRRunPlan plan = createPlan(state, runtime.get());
    QVERIFY(plan.canStart());
    QCOMPARE(plan.recognizeCount, int(pageCount));

    // The run of every page
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy runSpy(&run, &PDFOCRRun::finished);
    int maximumJobs = 0;
    int maximumRunWorksDuringJob = 0;
    PDFOCRRun* runPointer = &run;
    PDFOCRRuntime* runtimePointer = runtime.get();
    connect(&run, &PDFOCRRun::pageFinished, &context, [&maximumJobs, &maximumRunWorksDuringJob, runPointer, runtimePointer]()
    {
        // During the job no preparation work lives any more (both works have returned before it started)
        maximumJobs = qMax(maximumJobs, runtimePointer->getJobCount());
        maximumRunWorksDuringJob = qMax(maximumRunWorksDuringJob, runPointer->getLiveWorks());
    });
    QVERIFY(run.start(plan).isDone());
    QVERIFY(runSpy.wait(timeout(120000)));
    QVERIFY(runSpy.front().front().value<PDFOCRRunReport>().outcome.isDone());
    QCOMPARE(state.getResultPages().size(), size_t(pageCount));
    QCOMPARE(maximumJobs, 1);
    QCOMPARE(maximumRunWorksDuringJob, 0);

    // Again, stopped in the middle by the gate of the handler (R10a-11): the recognitions from the
    // 150th on wait, the stop comes when one waits - the waiting pages are canceled whatever the
    // number of the workers. The previous results stay, nothing runs afterwards.
    m_entered = 0;
    m_allowed = 150;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() > 150, timeout(120000));
    run.stop();
    QVERIFY(runSpy.wait(timeout(120000)));
    m_allowed = 1000000;
    const PDFOCRRunReport report = runSpy.back().front().value<PDFOCRRunReport>();
    QCOMPARE(report.outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(report.summary.donePages + report.summary.noTextPages + report.summary.canceledPages + report.summary.errorPages, int(pageCount));
    QCOMPARE(report.keptResults, report.summary.canceledPages + report.summary.errorPages);
    QVERIFY(report.summary.canceledPages > 0);
    QCOMPARE(state.getResultPages().size(), size_t(pageCount));

    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QVERIFY(!run.isRunning());
    QVERIFY(!pass.isRunning());
    QTRY_COMPARE_WITH_TIMEOUT(pass.getLiveWorks(), 0, timeout());
    QCOMPARE(run.getLiveWorks(), 0);
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
}

void OCRRunTest::runRestoredPages()
{
    // R10c-6: page 3 has an Error of an earlier run. A run over the three pages ends while page 2 is in the engine
    // (one worker) - page 3 is never reached and gets its Error back: the run data name it, it is no result of the
    // run (the card counts no failure of it, "Recognize Remaining" includes it)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-restored"));
    const PDFDocumentPointer document = createDocument(3);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document, 1);
    QVERIFY(runPass(state));
    PDFOCRPageResult failed;
    failed.pageIndex = 2;
    failed.state = PDFOCRPageState::Error;
    failed.pageFingerprint = state.getPageFingerprint(2);
    failed.error = PDFOCRError::create(PDFOCRErrorCode::InvalidEngineOutput, QStringLiteral("Damaged image data"), QStringLiteral("recognition"));
    QVERIFY(state.setPageResult(state.getRevision(), failed));

    m_allowed = 1;
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy pageSpy(&run, &PDFOCRRun::pageFinished);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QCOMPARE(state.getRevisionData<PDFOCRRunData>(state.getRevision())->pages, std::vector<PDFInteger>({ 0, 1, 2 }));
    QTRY_COMPARE_WITH_TIMEOUT(int(pageSpy.count()), 1, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 2, timeout());
    QCOMPARE(state.getSession()->getPage(2)->state, PDFOCRPageState::Pending);

    // The run ends without the deliveries of its job (the owner gives it up on the held revision)
    run.abandon();
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(state.getSession()->getPage(2)->state, PDFOCRPageState::Error);
    const PDFOCRRunData* data = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    QVERIFY(data);
    QCOMPARE(data->restoredPages, std::vector<PDFInteger>({ 2 }));
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());

    // The next run forgets them
    m_allowed = 1000000;
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(state.getRevisionData<PDFOCRRunData>(state.getRevision())->restoredPages.empty());
    QVERIFY(finishedSpy.wait(timeout()));
    QVERIFY(state.getRevisionData<PDFOCRRunData>(state.getRevision())->restoredPages.empty());
    QCOMPARE(state.getSession()->getPage(2)->state, PDFOCRPageState::Done);
}

void OCRRunTest::runRegionsOfTheStart()
{
    // R10c-14: the regions of the planned pages are part of the snapshot of start() as the configurations are. A
    // region with the language "err" (the test engine fails a recognition of it) reaches the job when it was there at
    // the start; added after start() it does not.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-regions"));
    const PDFDocumentPointer document = createDocument(1);
    PDFOCRRegion region;
    region.type = PDFOCRRegionType::Recognize;
    region.rect = QRectF(0, 0, 100, 100);
    region.configuration.languages = QStringList({ QStringLiteral("err") });

    // Before the start: the page fails by its region
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(runPass(state));
        QVERIFY(state.getSession()->addRegion(0, region) > 0);
        const PDFOCRRunPlan plan = createPlan(state, runtime.get());
        QVERIFY2(plan.canStart(), qPrintable(plan.refusal));
        PDFOCRRun run(&state, runtime.get(), nullptr);
        QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
        QVERIFY(run.start(plan).isDone());
        QVERIFY(finishedSpy.wait(timeout()));
        QCOMPARE(state.getSession()->getPage(0)->state, PDFOCRPageState::Error);
    }

    // After the start, while the run prepares off the thread (the page is analyzed first, so the job starts from the
    // event loop): the job recognizes the page as it was planned
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        const PDFOCRRunPlan plan = createPlan(state, runtime.get());
        QCOMPARE(plan.unanalyzedCount, 1);
        PDFOCRRun run(&state, runtime.get(), nullptr);
        QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
        QVERIFY(run.start(plan).isDone());
        QCOMPARE(state.getActivity(), PDFOCRActivity::Preparing);
        QCOMPARE(runtime->getJobCount(), 0);
        QVERIFY(state.getSession()->addRegion(0, region) > 0);
        QVERIFY(finishedSpy.wait(timeout()));
        QVERIFY(finishedSpy.front().front().value<PDFOCRRunReport>().outcome.isDone());
        QCOMPARE(state.getSession()->getPage(0)->state, PDFOCRPageState::Done);
    }

    // The plan after the analysis takes the regions of the start too (package EXPORT of stage O4): two overlapping
    // regions of different settings stop a run (RG07), but drawn by a direct call of the session while the run prepares
    // they are no regions of the run - the plan made after the analysis does not see them, the page is recognized
    {
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        const PDFOCRRunPlan plan = createPlan(state, runtime.get());
        QCOMPARE(plan.unanalyzedCount, 1);
        PDFOCRRun run(&state, runtime.get(), nullptr);
        QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
        QVERIFY(run.start(plan).isDone());
        QCOMPARE(state.getActivity(), PDFOCRActivity::Preparing);

        PDFOCRRegion first;
        first.type = PDFOCRRegionType::Recognize;
        first.rect = QRectF(0, 0, 100, 100);
        first.configuration.languages = QStringList({ QStringLiteral("eng") });
        PDFOCRRegion second = first;
        second.rect = QRectF(50, 50, 100, 100);
        second.configuration.languages = QStringList({ QStringLiteral("deu") });
        QVERIFY(state.getSession()->addRegion(0, first) > 0);
        QVERIFY(state.getSession()->addRegion(0, second) > 0);

        // The regions of the session planned now are a conflict (the row would pass for nothing without it)
        QCOMPARE(createPlan(state, runtime.get()).regionConflicts.size(), size_t(1));

        QVERIFY(finishedSpy.wait(timeout()));
        const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
        QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
        QCOMPARE(state.getSession()->getPage(0)->state, PDFOCRPageState::Done);
    }
}

// -------------------------------------------------------------------------
// Stage O3, package RERUN
// -------------------------------------------------------------------------

PDFOCRPageResult OCRRunTest::createLineResult(PDFInteger pageIndex, const QStringList& texts)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = PDFOCRPageState::Done;
    result.generation = 1;
    result.provenance.engineId = QStringLiteral("test");

    PDFOCRBlock block;
    block.id = result.allocateId();
    PDFOCRLine line;
    line.id = result.allocateId();
    qreal x = 5.0;
    for (const QString& text : texts)
    {
        PDFOCRWord word;
        word.id = result.allocateId();
        word.text = text;
        word.originalText = text;
        word.quad = PDFOCRQuad::fromRect(QRectF(x, 40.0, 25.0, 15.0));
        word.confidence = PDFOCRConfidence::fromRaw(60.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
        line.words.push_back(std::move(word));
        x += 30.0;
    }
    line.updateGeometryFromWords();
    block.lines.push_back(std::move(line));
    block.updateGeometryFromLines();
    result.blocks.push_back(std::move(block));
    return result;
}

int OCRRunTest::findWordId(const PDFOCRDocumentState& state, PDFInteger pageIndex, const QString& text)
{
    const PDFOCRPageResult* page = state.getSession()->getPage(pageIndex);
    if (page)
    {
        for (const PDFOCRWord* word : page->getWords())
        {
            if (word->text == text)
            {
                return word->id;
            }
        }
    }
    return 0;
}

QStringList OCRRunTest::getWordTexts(const PDFOCRDocumentState& state, PDFInteger pageIndex)
{
    QStringList texts;
    if (const PDFOCRPageResult* page = state.getSession()->getPage(pageIndex))
    {
        for (const PDFOCRWord* word : page->getWords())
        {
            texts << word->text;
        }
    }
    return texts;
}

void OCRRunTest::setRerunHandler(const QString& wordText, const QString& lineText)
{
    {
        QMutexLocker lock(&m_seenMutex);
        m_seenConfigurations.clear();
    }

    m_testEngine->setHandler([this, wordText, lineText](const PDFOCRRecognitionInput& input, const PDFOperationControl* control)
    {
        const int number = m_entered.fetch_add(1);
        {
            QMutexLocker lock(&m_seenMutex);
            m_seenConfigurations.push_back(input.configuration);
        }

        // Bounded: allowed, stopped, or the limit of the test
        QElapsedTimer timer;
        timer.start();
        while (number >= m_allowed.load() && !PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < timeout())
        {
            QThread::msleep(2);
        }

        PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        if (PDFOperationControl::isOperationCanceled(control))
        {
            output.canceled = true;
            ++m_left;
            return output;
        }

        QString text = QStringLiteral("recognized line");
        if (input.configuration.layout == PDFOCRLayout::SingleWord)
        {
            text = wordText;
        }
        else if (input.configuration.layout == PDFOCRLayout::SingleLine)
        {
            text = lineText;
        }

        const QStringList words = text.split(QChar(' '), Qt::SkipEmptyParts);
        if (!words.isEmpty())
        {
            // The words side by side in the recognized rectangle (engine space)
            const QRectF area = input.region.isValid() ? QRectF(input.region) : QRectF(QPointF(0, 0), QSizeF(input.image.size()));
            const qreal width = area.width() / words.size();
            PDFOCRRawBlock block;
            block.rect = area;
            PDFOCRRawLine line;
            line.rect = area;
            line.text = text;
            for (int i = 0; i < words.size(); ++i)
            {
                PDFOCRRawWord word;
                word.text = words[i];
                word.rect = QRectF(area.left() + i * width, area.top(), qMax<qreal>(1.0, width - 1.0), area.height());
                word.rawConfidence = 90.0;
                line.words.push_back(word);
            }
            block.lines.push_back(line);
            output.blocks.push_back(block);
        }
        ++m_left;
        return output;
    });
}

std::vector<PDFOCRConfiguration> OCRRunTest::getSeenConfigurations()
{
    QMutexLocker lock(&m_seenMutex);
    return m_seenConfigurations;
}

void OCRRunTest::runProgressWorkerCount()
{
    // Frame 50 ("with 2 workers"): the workers the job really uses reach the progress of the job and
    // of the run while it runs. JOB-09: no more workers than pages - three configured, two pages.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-workers"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2), 3);
    QVERIFY(runPass(state));

    m_allowed = 0;
    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);

    // Nothing runs: no worker
    QCOMPARE(run.getProgress().workerCount, 0);

    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 2, timeout());
    QCOMPARE(run.getProgress().workerCount, 2);
    QCOMPARE(run.getProgress().activePages.size(), size_t(2));

    m_allowed = 1000000;
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(finishedSpy.front().front().value<PDFOCRRunReport>().summary.workerCount, 2);

    // One worker for one page, the progress of the job itself
    PDFOCRDocumentState single(nullptr);
    setDocument(single, createDocument(1), 3);
    QVERIFY(runPass(single));
    m_entered = 0;
    m_allowed = 0;
    PDFOCRRun singleRun(&single, runtime.get(), nullptr);
    QSignalSpy singleSpy(&singleRun, &PDFOCRRun::finished);
    QVERIFY(singleRun.start(createPlan(single, runtime.get())).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(singleRun.getProgress().workerCount, 1);
    m_allowed = 1000000;
    QVERIFY(singleSpy.wait(timeout()));
}

void OCRRunTest::rerunWordReplacesTheWord()
{
    // Frames 77 / 78: the area of the word recognized again in one job of one worker with the layout
    // of one word; the candidate is shown with the current text; Replace is ONE undo step and the new
    // word names the old one as its predecessor (the cursor of the review follows by it)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-word"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1), 4);
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("summarizes"), QStringLiteral("how"), QStringLiteral("the"),
                                                                           QStringLiteral("market"), QStringLiteral("deve1oped"), QStringLiteral("during") })));
    const int target = findWordId(state, 0, QStringLiteral("deve1oped"));
    QVERIFY(target > 0);
    setRerunHandler(QStringLiteral("developed"), QStringLiteral("unused"));

    // The session detects the orientation and blank pages: the rerun of one word does neither
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.preprocessing.autoOrientation = true;
    configuration.detectBlankPages = true;
    state.getSession()->setConfiguration(configuration);

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    OCRRunActivityLog log;
    QObject context;
    logActivities(state, log, &context);

    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).isDone());

    // While it runs: the activity Recognizing (no Preparing), the page in work, its edits refused
    // with the reason, a second rerun refused
    QVERIFY(rerun.isRunning());
    QCOMPARE(state.getActivity(), PDFOCRActivity::Recognizing);
    QVERIFY(state.isPageInWork(0));
    QCOMPARE(PDFOCRReviewEdits(&state).getPageEditRefusal(0), PDFOCRPageEditRefusal::InWork);
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).status, PDFOCRPartStatus::Refused);
    QVERIFY(!rerun.hasCandidate());

    QVERIFY(readySpy.wait(timeout()));
    QCOMPARE(readySpy.count(), 1);
    QVERIFY(!rerun.isRunning());
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(state.getPagesInWork().empty());
    QCOMPARE(log.activities, std::vector<PDFOCRActivity>({ PDFOCRActivity::Recognizing, PDFOCRActivity::None }));
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());

    // The engine saw one recognition of one word, without the orientation and the blank page detection
    const std::vector<PDFOCRConfiguration> seen = getSeenConfigurations();
    QCOMPARE(seen.size(), size_t(1));
    QCOMPARE(seen.front().layout, PDFOCRLayout::SingleWord);
    QVERIFY(!seen.front().preprocessing.autoOrientation);
    QVERIFY(!seen.front().detectBlankPages);
    QCOMPARE(seen.front().workerCount, 1);

    // The candidate: the word and its line, one changed word
    QVERIFY(rerun.hasCandidate());
    const PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QVERIFY(candidate.outcome.isDone());
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::Found);
    QCOMPARE(candidate.revision, state.getRevision());
    QCOMPARE(candidate.currentText, QStringLiteral("deve1oped"));
    QCOMPARE(candidate.newText, QStringLiteral("developed"));
    QCOMPARE(candidate.blockNumber, 1);
    QCOMPARE(candidate.lineNumber, 1);
    QCOMPARE(candidate.comparison.changedWords, 1);
    QCOMPARE(candidate.comparison.lostCorrections, 0);
    QCOMPARE(candidate.comparison.lines.size(), size_t(1));
    const PDFOCRRerunLineDifference& line = candidate.comparison.lines.front();
    QCOMPARE(line.current.size(), size_t(6));
    QCOMPARE(line.recognized.size(), size_t(6));
    QVERIFY(line.current[4].isChanged);
    QVERIFY(line.recognized[4].isChanged);
    QCOMPARE(line.recognized[4].text, QStringLiteral("developed"));
    QVERIFY(!line.current[3].isChanged);

    // The session was not changed by the rerun
    PDFOCRSession* session = state.getSession();
    QVERIFY(!session->canUndo());
    QCOMPARE(findWordId(state, 0, QStringLiteral("deve1oped")), target);

    // Replace: one undo step, the predecessor named
    QVERIFY(rerun.applyCandidate(true).isDone());
    QVERIFY(!rerun.hasCandidate());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("summarizes"), QStringLiteral("how"), QStringLiteral("the"), QStringLiteral("market"),
                                                   QStringLiteral("developed"), QStringLiteral("during") }));
    const PDFOCRWord* replaced = session->getPage(0)->findWord(findWordId(state, 0, QStringLiteral("developed")));
    QVERIFY(replaced);
    QCOMPARE(replaced->predecessorIds, std::vector<int>({ target }));
    QVERIFY(session->canUndo());
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0 }));
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(findWordId(state, 0, QStringLiteral("deve1oped")), target);

    // The candidate was used: nothing waits any more
    QCOMPARE(rerun.applyCandidate(true).status, PDFOCRPartStatus::Refused);
    QCOMPARE(rerun.applyCandidate(true).reason, PDFOCRRerun::getNoCandidateText());
}

void OCRRunTest::rerunRegionReplacesItsBlocks()
{
    // Stage O4, frames 25 / 62 / 69: "Recognize the region again" recognizes the rectangle of the region with the
    // layout of the page (not one word or line), the region itself the one recognized region of the job; the
    // candidate compares the words of the blocks that name the region; Replace is ONE undo step that replaces
    // exactly those blocks, in their place - a block outside of the region stays
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-region"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1), 4);

    PDFOCRPageResult result = createLineResult(0, { QStringLiteral("old"), QStringLiteral("text") });
    PDFOCRRegion region;
    region.id = 5;
    region.type = PDFOCRRegionType::Recognize;
    region.name = QStringLiteral("Text block");
    region.rect = QRectF(0.0, 30.0, 400.0, 40.0);   // wider than the page (200 x 100): the area is clipped by it
    result.regions.push_back(region);
    result.blocks.front().regionId = region.id;

    // A second block without a region (another line of the page, below the region: R12a-4 takes the words of a
    // block of the whole page whose center lies inside the region)
    PDFOCRPageResult other = createLineResult(0, { QStringLiteral("keep") });
    PDFOCRBlock otherBlock = other.blocks.front();
    otherBlock.regionId = -1;
    otherBlock.lines.front().words.front().quad = PDFOCRQuad::fromRect(QRectF(5.0, 80.0, 25.0, 15.0));
    otherBlock.lines.front().updateGeometryFromWords();
    otherBlock.updateGeometryFromLines();
    result.blocks.push_back(otherBlock);
    result.assignIdentifiers();
    QVERIFY(state.setPageResult(state.getRevision(), result));
    setRerunHandler(QStringLiteral("unused word"), QStringLiteral("unused line"));

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, 0, region.id }).isDone());
    QVERIFY(rerun.isRunning());
    QCOMPARE(state.getActivity(), PDFOCRActivity::Recognizing);
    QVERIFY(state.isPageInWork(0));
    QCOMPARE(rerun.getRunningArea(), QRectF(0.0, 30.0, 200.0, 40.0));

    QVERIFY(readySpy.wait(timeout()));
    QCOMPARE(readySpy.count(), 1);
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());

    // The engine saw one recognition with the layout of the page, one worker
    const std::vector<PDFOCRConfiguration> seen = getSeenConfigurations();
    QCOMPARE(seen.size(), size_t(1));
    QCOMPARE(seen.front().layout, state.getSession()->getConfiguration().layout);
    QCOMPARE(seen.front().workerCount, 1);

    // The candidate: the text of the region (not of the block outside of it) against the new text
    QVERIFY(rerun.hasCandidate());
    const PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::Found);
    QCOMPARE(candidate.target.kind, PDFOCRRerunTarget::Kind::Region);
    QCOMPARE(candidate.currentText, QStringLiteral("old text"));
    QCOMPARE(candidate.newText, QStringLiteral("recognized line"));
    QCOMPARE(candidate.comparison.changedWords, 2);

    // Replace: the blocks of the region in their place, the other block kept; one undo step
    PDFOCRSession* session = state.getSession();
    QVERIFY(!session->canUndo());
    QVERIFY(rerun.applyCandidate(true).isDone());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("recognized"), QStringLiteral("line"), QStringLiteral("keep") }));
    for (const PDFOCRBlock& block : session->getPage(0)->blocks)
    {
        const bool isNew = block.lines.front().words.front().text != QStringLiteral("keep");
        QCOMPARE(block.regionId, isNew ? region.id : -1);
    }
    QVERIFY(session->canUndo());
    session->undo();
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("old"), QStringLiteral("text"), QStringLiteral("keep") }));
    QVERIFY(!session->canUndo());
}

void OCRRunTest::rerunRegionTakesTheTextItCovers()
{
    // R12a-4: a region drawn over text recognized without regions (every block -1). The words of the region are the
    // words whose box center lies in it (PDFOCRSession::isWordOfRegion): the candidate shows them, the accept
    // replaces exactly them - never the text twice; a block only partly inside keeps its other line; a word whose
    // center lies outside stays even when its box reaches into the region
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-region-covers"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1), 4);

    // Block 1 (-1): the line "old text" at y 40 - 55 (inside) and the line "below" at y 80 - 95 (outside)
    PDFOCRPageResult result = createLineResult(0, { QStringLiteral("old"), QStringLiteral("text") });
    PDFOCRLine belowLine = createLineResult(0, { QStringLiteral("below") }).blocks.front().lines.front();
    belowLine.words.front().quad = PDFOCRQuad::fromRect(QRectF(5.0, 80.0, 25.0, 15.0));
    belowLine.updateGeometryFromWords();
    result.blocks.front().lines.push_back(belowLine);
    result.blocks.front().updateGeometryFromLines();

    // Block 2 (-1): "edge" at y 62 - 77, its center (69.5) inside the region that ends at 70; "reach" at y 66 - 81,
    // its center (73.5) outside although its box reaches into the region
    PDFOCRPageResult second = createLineResult(0, { QStringLiteral("edge"), QStringLiteral("reach") });
    second.blocks.front().lines.front().words[0].quad = PDFOCRQuad::fromRect(QRectF(5.0, 62.0, 25.0, 15.0));
    second.blocks.front().lines.front().words[1].quad = PDFOCRQuad::fromRect(QRectF(35.0, 66.0, 25.0, 15.0));
    second.blocks.front().lines.front().updateGeometryFromWords();
    second.blocks.front().updateGeometryFromLines();
    result.blocks.push_back(second.blocks.front());
    for (PDFOCRBlock& block : result.blocks)
    {
        block.regionId = -1;
    }
    result.assignIdentifiers();
    QVERIFY(state.setPageResult(state.getRevision(), result));

    // The region drawn after the recognition (y 30 - 70)
    PDFOCRRegion region;
    region.type = PDFOCRRegionType::Recognize;
    region.rect = QRectF(0.0, 30.0, 200.0, 40.0);
    int regionId = 0;
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(0, region, &regionId).isDone());
    setRerunHandler(QStringLiteral("unused word"), QStringLiteral("unused line"));

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, 0, regionId }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());

    // The candidate compares the old text the region covers (not "nothing")
    const PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::Found);
    QCOMPARE(candidate.currentText, QStringLiteral("old text\nedge"));
    QCOMPARE(candidate.newText, QStringLiteral("recognized line"));

    // Accept: the covered words are replaced once, the rest of the page stays in its order
    QVERIFY(rerun.applyCandidate(true).isDone());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("recognized"), QStringLiteral("line"), QStringLiteral("below"), QStringLiteral("reach") }));
    const PDFOCRPageResult* page = state.getSession()->getPage(0);
    QCOMPARE(page->blocks.size(), size_t(3));
    QCOMPARE(page->blocks[0].regionId, regionId);
    QCOMPARE(page->blocks[1].regionId, -1);
    QCOMPARE(page->blocks[1].lines.size(), size_t(1));
    QCOMPARE(page->blocks[1].lines.front().getText(), QStringLiteral("below"));
    QCOMPARE(page->blocks[1].quad.boundingRect(), QRectF(5.0, 80.0, 25.0, 15.0));
    QCOMPARE(page->blocks[2].lines.front().getText(), QStringLiteral("reach"));

    // One undo step brings the page back
    state.getSession()->undo();
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("old"), QStringLiteral("text"), QStringLiteral("below"), QStringLiteral("edge"), QStringLiteral("reach") }));
}

void OCRRunTest::rerunRegionChangedAfterTheRerun()
{
    // R12a-11: the candidate keeps the region as it was recognized - moved, resized or with other settings
    // before the choice, the accept is refused with the reason and the current text stays
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-region-changed"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1), 4);
    PDFOCRPageResult result = createLineResult(0, { QStringLiteral("old"), QStringLiteral("text") });
    result.blocks.front().regionId = -1;
    QVERIFY(state.setPageResult(state.getRevision(), result));

    PDFOCRRegion region;
    region.type = PDFOCRRegionType::Recognize;
    region.rect = QRectF(0.0, 30.0, 200.0, 40.0);
    int regionId = 0;
    QVERIFY(PDFOCRRegionEdits(&state).addRegion(0, region, &regionId).isDone());
    setRerunHandler(QStringLiteral("unused word"), QStringLiteral("unused line"));

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    const auto rerunOnce = [&]() -> bool
    {
        QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
        const bool isDone = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, 0, regionId }).isDone() && readySpy.wait(timeout()) && rerun.hasCandidate();
        return QTest::qWaitFor([&runtime]() { return runtime->getJobCount() == 0; }, timeout()) && isDone;
    };

    // Moved to another place
    QVERIFY(rerunOnce());
    PDFOCRRegion moved = state.getSession()->getPage(0)->regions.front();
    moved.rect = QRectF(0.0, 0.0, 200.0, 30.0);
    QVERIFY(PDFOCRRegionEdits(&state).changeRegion(0, moved).isDone());
    PDFOCRPartOutcome outcome = rerun.applyCandidate(true);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRerun::getRegionChangedText());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("old"), QStringLiteral("text") }));

    // Other settings of the same rectangle
    QVERIFY(rerunOnce());
    PDFOCRRegion languages = state.getSession()->getPage(0)->regions.front();
    languages.configuration.languages = { QStringLiteral("deu") };
    QVERIFY(PDFOCRRegionEdits(&state).changeRegion(0, languages).isDone());
    outcome = rerun.applyCandidate(true);
    QCOMPARE(outcome.reason, PDFOCRRerun::getRegionChangedText());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("old"), QStringLiteral("text") }));

    // The region back over the text and recognized as it is: the accept is done
    PDFOCRRegion back = state.getSession()->getPage(0)->regions.front();
    back.rect = region.rect;
    back.configuration = PDFOCRRegionOverride();
    QVERIFY(PDFOCRRegionEdits(&state).changeRegion(0, back).isDone());
    QVERIFY(rerunOnce());
    QVERIFY(rerun.applyCandidate(true).isDone());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("recognized"), QStringLiteral("line") }));
}

int OCRRunTest::rerunRegionOverOneBlock(PDFOCRDocumentState& state, PDFOCRRuntime* runtime, const std::vector<QStringList>& lines, const QRectF& regionRect)
{
    PDFOCRPageResult result = createLineResult(0, { QStringLiteral("unused") });
    PDFOCRBlock& block = result.blocks.front();
    block.lines.clear();
    block.regionId = -1;
    for (size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex)
    {
        PDFOCRLine line;
        line.id = result.allocateId();
        for (int wordIndex = 0; wordIndex < lines[lineIndex].size(); ++wordIndex)
        {
            PDFOCRWord word;
            word.id = result.allocateId();
            word.text = lines[lineIndex][wordIndex];
            word.originalText = word.text;
            word.quad = PDFOCRQuad::fromRect(QRectF(5.0 + 40.0 * wordIndex, 5.0 + 18.0 * qreal(lineIndex), 30.0, 12.0));
            word.confidence = PDFOCRConfidence::fromRaw(60.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
            line.words.push_back(std::move(word));
        }
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
    }
    block.updateGeometryFromLines();
    if (!state.setPageResult(state.getRevision(), result))
    {
        return 0;
    }

    // A kept word with a mark of the review: the last word of the page is confirmed
    const PDFOCRPageResult* page = state.getSession()->getPage(0);
    if (!page || !state.getSession()->setWordReviewState(0, page->blocks.front().lines.back().words.back().id, PDFOCRReviewState::Confirmed))
    {
        return 0;
    }

    PDFOCRRegion region;
    region.type = PDFOCRRegionType::Recognize;
    region.rect = regionRect;
    int regionId = 0;
    if (!PDFOCRRegionEdits(&state).addRegion(0, region, &regionId).isDone())
    {
        return 0;
    }
    setRerunHandler(QStringLiteral("unused word"), QStringLiteral("unused line"));

    PDFOCRRerun rerun(&state, runtime, nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    const bool isApplied = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, 0, regionId }).isDone() && readySpy.wait(timeout()) &&
                           QTest::qWaitFor([runtime]() { return runtime->getJobCount() == 0; }, timeout()) && rerun.applyCandidate(true).isDone();
    return isApplied ? regionId : 0;
}

void OCRRunTest::rerunRegionKeepsTheReadingOrder()
{
    // R12c-1: one block of the whole page with five lines L1 - L5, a region drawn over line 3 only (line 3 is y 41 - 53,
    // its center 47 inside y 38 - 56; lines 2 and 4 have their centers at 29 and 65, outside) and recognized again
    // ("recognized line" of the test engine). The block is split at the region: L1 L2 stay before the new block, L4 L5
    // follow it - the text of the page, the TXT export (its text), the hOCR export and the order of the blocks (the
    // tree of the tab Review lists the blocks in this order) read L1 L2 L3' L4 L5. The kept words keep their ids and
    // the mark of the review; the whole change is one undo step.
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-region-order"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1), 4);
    const std::vector<QStringList> lines = { { QStringLiteral("one"), QStringLiteral("first") }, { QStringLiteral("two"), QStringLiteral("second") },
                                             { QStringLiteral("three"), QStringLiteral("third") }, { QStringLiteral("four"), QStringLiteral("fourth") },
                                             { QStringLiteral("five"), QStringLiteral("fifth") } };
    const int regionId = rerunRegionOverOneBlock(state, runtime.get(), lines, QRectF(0.0, 38.0, 200.0, 18.0));
    QVERIFY(regionId != 0);

    const PDFOCRPageResult* page = state.getSession()->getPage(0);
    QVERIFY(page);
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("one"), QStringLiteral("first"), QStringLiteral("two"), QStringLiteral("second"),
                                                   QStringLiteral("recognized"), QStringLiteral("line"),
                                                   QStringLiteral("four"), QStringLiteral("fourth"), QStringLiteral("five"), QStringLiteral("fifth") }));
    QCOMPARE(page->blocks.size(), size_t(3));
    QCOMPARE(page->blocks[0].regionId, -1);
    QCOMPARE(page->blocks[0].lines.size(), size_t(2));
    QCOMPARE(page->blocks[0].quad.boundingRect(), QRectF(5.0, 5.0, 70.0, 30.0));
    QCOMPARE(page->blocks[1].regionId, regionId);
    QCOMPARE(page->blocks[2].regionId, -1);
    QCOMPARE(page->blocks[2].lines.size(), size_t(2));
    QCOMPARE(page->blocks[2].quad.boundingRect(), QRectF(5.0, 59.0, 70.0, 30.0));
    QVERIFY(page->blocks[0].id != page->blocks[2].id);

    // The text of the page and of the TXT export (one text): the blocks are paragraphs in the reading order
    const QString expectedText = QStringLiteral("one first\ntwo second\n\nrecognized line\n\nfour fourth\nfive fifth");
    QCOMPARE(PDFOCRTextExporter::getPageText(*page, PDFOCRTextExporter::Options()), expectedText);

    // The hOCR export writes the words in the same order
    PDFOCRStructuredExporter::Options hocr;
    hocr.format = PDFOCRStructuredExporter::Format::Hocr;
    const QString exported = QString::fromUtf8(PDFOCRStructuredExporter::exportPages(state.getEnvironment()->getDocument(), { page }, hocr, nullptr));
    const qsizetype second = exported.indexOf(QStringLiteral(">second<"));
    const qsizetype recognized = exported.indexOf(QStringLiteral(">recognized<"));
    const qsizetype four = exported.indexOf(QStringLiteral(">four<"));
    QVERIFY2(second > 0 && recognized > second && four > recognized, qPrintable(exported));

    // The kept words: their ids and the mark (the confirmed last word) are those of before the change
    const std::vector<const PDFOCRWord*> words = page->getWords();
    std::map<QString, int> idsAfter;
    for (const PDFOCRWord* word : words)
    {
        idsAfter[word->text] = word->id;
    }
    QCOMPARE(words.back()->text, QStringLiteral("fifth"));
    QCOMPARE(words.back()->reviewState, PDFOCRReviewState::Confirmed);

    // One undo step: one block of five lines again, with the same ids of the kept words
    state.getSession()->undo();
    page = state.getSession()->getPage(0);
    QVERIFY(page);
    QCOMPARE(page->blocks.size(), size_t(1));
    QCOMPARE(page->blocks.front().lines.size(), size_t(5));
    for (const PDFOCRWord* word : page->getWords())
    {
        if (idsAfter.count(word->text))
        {
            QCOMPARE(idsAfter.at(word->text), word->id);
        }
    }
}

void OCRRunTest::rerunRegionCutsALine()
{
    // R12c-1: the region covers a part of ONE line (line 2: "alpha beta gamma" at x 5 - 35, 45 - 75, 85 - 115; the region
    // x 40 - 80 holds only the center 60 of "beta"). The block is split at "beta": "one first" and "alpha" stay in the
    // first block (line 2 keeps its id with "alpha"), the new text follows, then "gamma" in a new line (a new id) of a
    // block with line 3 - the words read in the order of the line: alpha, the new text, gamma
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-region-cut"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1), 4);
    const std::vector<QStringList> lines = { { QStringLiteral("one"), QStringLiteral("first") },
                                             { QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("gamma") },
                                             { QStringLiteral("three"), QStringLiteral("third") } };
    const int regionId = rerunRegionOverOneBlock(state, runtime.get(), lines, QRectF(40.0, 20.0, 40.0, 20.0));
    QVERIFY(regionId != 0);

    const PDFOCRPageResult* page = state.getSession()->getPage(0);
    QVERIFY(page);
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("one"), QStringLiteral("first"), QStringLiteral("alpha"),
                                                   QStringLiteral("recognized"), QStringLiteral("line"),
                                                   QStringLiteral("gamma"), QStringLiteral("three"), QStringLiteral("third") }));
    QCOMPARE(page->blocks.size(), size_t(3));
    QCOMPARE(page->blocks[0].lines.size(), size_t(2));
    QCOMPARE(page->blocks[0].lines[1].getText(), QStringLiteral("alpha"));
    QCOMPARE(page->blocks[0].lines[1].quad.boundingRect(), QRectF(5.0, 23.0, 30.0, 12.0));
    QCOMPARE(page->blocks[1].regionId, regionId);
    QCOMPARE(page->blocks[2].lines.size(), size_t(2));
    QCOMPARE(page->blocks[2].lines[0].getText(), QStringLiteral("gamma"));
    QCOMPARE(page->blocks[2].lines[0].quad.boundingRect(), QRectF(85.0, 23.0, 30.0, 12.0));
    QVERIFY(page->blocks[2].lines[0].id != page->blocks[0].lines[1].id);
    QCOMPARE(PDFOCRTextExporter::getPageText(*page, PDFOCRTextExporter::Options()), QStringLiteral("one first\nalpha\n\nrecognized line\n\ngamma\nthree third"));
}

void OCRRunTest::rerunLineKeepCurrent()
{
    // A line recognized again (the layout of one line) and the user keeps the current text: nothing
    // changes, no undo step; the next rerun of the line replaces it
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-line"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(runPass(state));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("the"), QStringLiteral("rnarket"), QStringLiteral("grew") })));
    PDFOCRSession* session = state.getSession();
    const int lineId = session->getPage(0)->blocks.front().lines.front().id;
    const std::vector<int> oldIds = { findWordId(state, 0, QStringLiteral("the")), findWordId(state, 0, QStringLiteral("rnarket")), findWordId(state, 0, QStringLiteral("grew")) };
    setRerunHandler(QStringLiteral("unused"), QStringLiteral("the market grew fast"));

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Line, 0, lineId }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QCOMPARE(getSeenConfigurations().front().layout, PDFOCRLayout::SingleLine);

    PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::Found);
    QCOMPARE(candidate.currentText, QStringLiteral("the rnarket grew"));
    QCOMPARE(candidate.newText, QStringLiteral("the market grew fast"));

    // "rnarket" -> "market" and "fast" added: two changed words
    QCOMPARE(candidate.comparison.changedWords, 2);
    QCOMPARE(candidate.comparison.lines.size(), size_t(1));
    QCOMPARE(candidate.comparison.lines.front().recognized.back().text, QStringLiteral("fast"));
    QVERIFY(candidate.comparison.lines.front().recognized.back().isChanged);

    QVERIFY(rerun.applyCandidate(false).isDone());
    QVERIFY(!rerun.hasCandidate());
    QVERIFY(!session->canUndo());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("the"), QStringLiteral("rnarket"), QStringLiteral("grew") }));

    // Again, Replace: the words of the line, each naming the old words of the line
    readySpy.clear();
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Line, 0, lineId }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QVERIFY(rerun.applyCandidate(true).isDone());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("grew"), QStringLiteral("fast") }));
    for (const PDFOCRWord* word : session->getPage(0)->getWords())
    {
        QCOMPARE(word->predecessorIds, oldIds);
    }
    QCOMPARE(session->getUndoText(), PDFTranslationContext::tr("Recognize line again"));
}

void OCRRunTest::rerunNothingFound()
{
    // Frame 79: the engine finds nothing in the area - nothing to choose, the previous text is kept
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-nothing"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("deve1oped") })));
    const int target = findWordId(state, 0, QStringLiteral("deve1oped"));
    setRerunHandler(QString(), QString());

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).isDone());
    QVERIFY(readySpy.wait(timeout()));

    const PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QVERIFY(candidate.outcome.isDone());
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::NothingFound);
    QCOMPARE(candidate.currentText, QStringLiteral("deve1oped"));
    QVERIFY(!rerun.hasCandidate());
    QCOMPARE(rerun.applyCandidate(true).status, PDFOCRPartStatus::Refused);
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("deve1oped") }));
    QVERIFY(!state.getSession()->canUndo());
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
}

void OCRRunTest::rerunRefusals()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-refusals"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("word") })));
    const int target = findWordId(state, 0, QStringLiteral("word"));
    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);

    // No target, a page without a result (the reason of the guard), a word that is not there
    QCOMPARE(rerun.start(PDFOCRRerunTarget()).status, PDFOCRPartStatus::Refused);
    const PDFOCRPartOutcome noResult = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 1, target });
    QCOMPARE(noResult.status, PDFOCRPartStatus::Refused);
    QCOMPARE(noResult.reason, PDFOCRReviewEdits(&state).getPageEditGuard(1).reason);
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target + 1000 }).status, PDFOCRPartStatus::Refused);
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Line, 0, target + 1000 }).status, PDFOCRPartStatus::Refused);

    // A region (stage O4): one the page does not have, an excluded one (it is never recognized)
    const PDFOCRPartOutcome region = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, 0, 1 });
    QCOMPARE(region.status, PDFOCRPartStatus::Refused);
    QCOMPARE(region.reason, PDFOCRRerun::getNoRegionText());
    PDFOCRRegion excluded;
    excluded.type = PDFOCRRegionType::Exclude;
    excluded.rect = QRectF(10, 10, 100, 100);
    const int excludedId = state.getSession()->addRegion(0, excluded);
    QVERIFY(excludedId > 0);
    const PDFOCRPartOutcome excludedRegion = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, 0, excludedId });
    QCOMPARE(excludedRegion.status, PDFOCRPartStatus::Refused);
    QCOMPARE(excludedRegion.reason, PDFOCRRerun::getExcludedRegionText());

    // A corrected page without a candidate of a run
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 0, 0 }).reason, PDFOCRRerun::getNoPageCandidateText(0));

    // The page in the job of a run: the reason of the guard
    QVERIFY(state.setPagesInWork(state.getRevision(), { 0 }));
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QVERIFY(state.setPagesInWork(state.getRevision(), {}));

    // Another activity than None (a run prepares): the transition is not taken
    QVERIFY(state.setActivity(PDFOCRActivity::Preparing));
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).reason, PDFOCRRerun::getBusyText());
    QCOMPARE(state.getActivity(), PDFOCRActivity::Preparing);
    QVERIFY(state.setActivity(PDFOCRActivity::None));

    // Nothing started, nothing reported, no candidate
    QCoreApplication::processEvents();
    QCOMPARE(readySpy.count(), 0);
    QVERIFY(!rerun.isRunning());
    QVERIFY(!rerun.hasCandidate());
    QCOMPARE(rerun.getCandidate().outcome.reason, PDFOCRRerun::getNoCandidateText());
    QCOMPARE(runtime->getJobCount(), 0);
    QVERIFY(state.getPagesInWork().empty());

    // The runtime gone: refused
    runtime->shutdown();
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).status, PDFOCRPartStatus::Refused);
}

void OCRRunTest::rerunMissingModel()
{
    // The models of the session's configuration are resolved, never downloaded: a missing model ends
    // the rerun Failed with its reason, nothing is recognized
    std::shared_ptr<OCRRunManagedEngineFactory> managed = std::make_shared<OCRRunManagedEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(managed);
    auto unregister = qScopeGuard([]() { PDFOCREngineRegistry::getInstance()->unregisterFactory(QStringLiteral("tesseract")); });

    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-missing"));
    PDFOCRDocumentState state(nullptr);
    PDFOCRConfiguration configuration = createConfiguration();
    configuration.engineId = QStringLiteral("tesseract");
    configuration.languages = { QStringLiteral("ces") };
    state.getSession()->setConfiguration(configuration);
    state.setRevision(createEnvironment(createDocument(1)), PDFOCRDocumentFacts());
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("word") })));

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("word")) }).isDone());
    QVERIFY(runtime->getActiveRecognitionCount() >= 1);
    QVERIFY(readySpy.wait(timeout()));

    const PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::Failed);
    QCOMPARE(candidate.outcome.status, PDFOCRPartStatus::Failed);

    // The reason is the one of the resolution of the models (the same resolution, done here again)
    const PDFOCRModelManager::ResolveData resolved = runtime->getModelManager()->createResolveTask(configuration.engineId, configuration.languages, configuration.profile)();
    QCOMPARE(resolved.error.code, PDFOCRErrorCode::MissingModel);
    QCOMPARE(candidate.outcome.reason, resolved.error.message);
    QCOMPARE(m_entered.load(), 0);
    QCOMPARE(runtime->getJobCount(), 0);
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(state.getPagesInWork().empty());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
}

void OCRRunTest::rerunStop()
{
    // Stop while the engine works: the activity Stopping, then the end Canceled, once; the text stays
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-stop"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(runPass(state));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("deve1oped") })));
    setRerunHandler(QStringLiteral("developed"), QString());
    m_allowed = 0;

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    OCRRunActivityLog log;
    QObject context;
    logActivities(state, log, &context);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("deve1oped")) }).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    rerun.stop();
    QCOMPARE(state.getActivity(), PDFOCRActivity::Stopping);
    QVERIFY(rerun.isRunning());
    QVERIFY(readySpy.wait(timeout()));
    QCOMPARE(readySpy.count(), 1);

    const PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QCOMPARE(candidate.outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::Failed);
    QCOMPARE(log.activities, std::vector<PDFOCRActivity>({ PDFOCRActivity::Recognizing, PDFOCRActivity::Stopping, PDFOCRActivity::None }));
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("deve1oped") }));
    QVERIFY(state.getPagesInWork().empty());

    // Stopped before its job started (the work of the preparation runs): it ends at once
    readySpy.clear();
    PDFOCRDocumentState fresh(nullptr);
    setDocument(fresh, createDocument(1));
    QVERIFY(fresh.setPageResult(fresh.getRevision(), createLineResult(0, { QStringLiteral("word") })));
    PDFOCRRerun freshRerun(&fresh, runtime.get(), nullptr);
    QSignalSpy freshSpy(&freshRerun, &PDFOCRRerun::candidateReady);
    QVERIFY(freshRerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(fresh, 0, QStringLiteral("word")) }).isDone());
    freshRerun.stop();
    QCOMPARE(freshSpy.count(), 1);
    QCOMPARE(freshRerun.getCandidate().outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(fresh.getActivity(), PDFOCRActivity::None);
    QVERIFY(fresh.getPagesInWork().empty());
}

void OCRRunTest::rerunCancelEmitsOnlyTheState()
{
    // The retire of the tool (PDFAppOcrWorkspace::shutDown): cancel() releases the job, gives the
    // state back and waits for nothing - the engine is still inside the page. It emits no signal of
    // the rerun; the state's signals of the end ARE emitted, synchronously (R11a-19: the contract)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-cancel"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(runPass(state));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("deve1oped") })));
    setRerunHandler(QStringLiteral("developed"), QString());
    m_allowed = 0;

    std::unique_ptr<PDFOCRRerun> rerun = std::make_unique<PDFOCRRerun>(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(rerun.get(), &PDFOCRRerun::candidateReady);
    QVERIFY(rerun->start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("deve1oped")) }).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    QSignalSpy inWorkSpy(&state, &PDFOCRDocumentState::pagesInWorkChanged);
    QSignalSpy phaseSpy(&state, &PDFOCRDocumentState::phaseChanged);
    rerun->cancel();
    QVERIFY(!rerun->isRunning());
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(state.getPagesInWork().empty());
    QCOMPARE(readySpy.count(), 0);
    QCOMPARE(inWorkSpy.count(), 1);
    QCOMPARE(phaseSpy.count(), 1);

    // The job ends by itself (it was asked to stop) and is deleted by the runtime; nothing reaches the rerun
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QCOMPARE(readySpy.count(), 0);
    QVERIFY(!rerun->hasCandidate());

    // Deleted before the state, as the workspace does
    rerun.reset();
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("deve1oped") }));
}

void OCRRunTest::rerunNewRevision()
{
    // A new revision while the rerun runs: the rerun ends Canceled with the reason, once; its job is
    // released; nothing lands in the new revision
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-revision"));
    const PDFDocumentPointer document = createDocument(1);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("deve1oped") })));
    setRerunHandler(QStringLiteral("developed"), QString());
    m_allowed = 0;

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("deve1oped")) }).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QCOMPARE(readySpy.count(), 1);
    QVERIFY(!rerun.isRunning());
    QCOMPARE(rerun.getCandidate().outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(rerun.getCandidate().outcome.reason, PDFOCRRerun::getRevisionChangedText());
    QVERIFY(!rerun.hasCandidate());
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);

    m_allowed = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
    QCOMPARE(readySpy.count(), 1);
    QVERIFY(!state.getRevisionData<PDFOCRRerunData>(state.getRevision())->hasCandidate);
}

void OCRRunTest::rerunTextChangedBeforeTheChoice()
{
    // The user changes the word after the comparison was made (the rerun has ended, the page can be
    // edited): Replace refuses with the reason, the current text stays, the candidate is gone
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-changed"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("deve1oped") })));
    const int target = findWordId(state, 0, QStringLiteral("deve1oped"));
    setRerunHandler(QStringLiteral("developed"), QString());

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QVERIFY(rerun.hasCandidate());

    QVERIFY(state.getSession()->setWordText(0, target, QStringLiteral("devel0ped")));
    const PDFOCRPartOutcome outcome = rerun.applyCandidate(true);
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRRerun::getTextChangedText());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("devel0ped") }));
    QVERIFY(!rerun.hasCandidate());

    // A page that cannot be edited at the choice (a run publishes it in work): the reason of the guard
    readySpy.clear();
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QVERIFY(state.setPagesInWork(state.getRevision(), { 0 }));
    const PDFOCRPartOutcome inWork = rerun.applyCandidate(true);
    QCOMPARE(inWork.reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("devel0ped") }));
}

void OCRRunTest::rerunComparePages()
{
    // Frames 47 / 80: the run with the policy Compare left a new result of each corrected page; the
    // pages are compared one after another (the caller starts the next one), each decided by the
    // user: Replace is one undo step, Keep Current drops the new result
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-compare"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(3));
    QVERIFY(runPass(state));
    for (PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        PDFOCRPageResult result = createLineResult(pageIndex, { QStringLiteral("summarizes"), QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") });
        result.pageFingerprint = state.getPageFingerprint(pageIndex);
        QVERIFY(state.setPageResult(state.getRevision(), std::move(result)));
    }

    // A correction by hand on page 0 (its word "market" was "rnarket")
    PDFOCRSession* session = state.getSession();
    QVERIFY(session->setWordText(0, findWordId(state, 0, QStringLiteral("market")), QStringLiteral("market2")));
    session->clearHistory();

    // The candidates of the run (as PDFOCRRun keeps them for the compared pages)
    PDFOCRRunData* runData = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    QVERIFY(runData);
    runData->candidates[0] = createLineResult(0, { QStringLiteral("summarizes"), QStringLiteral("the"), QStringLiteral("rnarket"), QStringLiteral("developed") });
    runData->candidates[2] = createLineResult(2, { QStringLiteral("summarizes"), QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("developed") });
    runData->candidates[0].pageFingerprint = state.getPageFingerprint(0);
    runData->candidates[2].pageFingerprint = state.getPageFingerprint(2);

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QCOMPARE(rerun.getComparePages(), std::vector<PDFInteger>({ 0, 2 }));

    // Page 1 has no candidate
    QCOMPARE(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 1, 0 }).status, PDFOCRPartStatus::Refused);

    // Page 0: delivered from the event loop, never inside start(); no job, no activity
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 0, 0 }).isDone());
    QCOMPARE(readySpy.count(), 0);
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(!state.isPageInWork(0));
    QVERIFY(readySpy.wait(timeout()));
    QCOMPARE(runtime->getJobCount(), 0);

    PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QCOMPARE(candidate.result, PDFOCRRerunCandidate::Result::Found);
    QCOMPARE(candidate.target.kind, PDFOCRRerunTarget::Kind::Page);
    QCOMPARE(candidate.currentText, QStringLiteral("summarizes the market2 deve1oped"));
    QCOMPARE(candidate.newText, QStringLiteral("summarizes the rnarket developed"));
    QCOMPARE(candidate.comparison.changedWords, 2);
    QCOMPARE(candidate.comparison.lostCorrections, 1);
    QCOMPARE(candidate.comparison.lines.size(), size_t(1));
    QCOMPARE(candidate.comparison.lines.front().blockNumber, 1);
    QCOMPARE(candidate.comparison.lines.front().lineNumber, 1);
    QVERIFY(candidate.comparison.lines.front().current[2].isCorrected);
    QVERIFY(!candidate.comparison.lines.front().current[3].isCorrected);

    // Replace: one undo step, the next page
    QVERIFY(rerun.applyCandidate(true).isDone());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("summarizes"), QStringLiteral("the"), QStringLiteral("rnarket"), QStringLiteral("developed") }));
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0 }));
    QCOMPARE(rerun.getComparePages(), std::vector<PDFInteger>({ 2 }));

    // Page 2: Keep Current - its candidate is dropped, its text stays
    readySpy.clear();
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 2, 0 }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QCOMPARE(rerun.getCandidate().comparison.changedWords, 1);
    QCOMPARE(rerun.getCandidate().comparison.lostCorrections, 0);
    QVERIFY(rerun.applyCandidate(false).isDone());
    QCOMPARE(getWordTexts(state, 2), QStringList({ QStringLiteral("summarizes"), QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") }));
    QVERIFY(rerun.getComparePages().empty());

    // A page candidate without text: nothing to choose, dropped, the current text kept
    runData = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    PDFOCRPageResult empty;
    empty.pageIndex = 1;
    empty.state = PDFOCRPageState::NoText;
    runData->candidates[1] = empty;
    readySpy.clear();
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 1, 0 }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QCOMPARE(rerun.getCandidate().result, PDFOCRRerunCandidate::Result::NothingFound);
    QVERIFY(rerun.getComparePages().empty());
    QCOMPARE(getWordTexts(state, 1).size(), qsizetype(4));
}

void OCRRunTest::rerunCompareFunction()
{
    // Frame 80: "Block 3, line 1" market (corrected by hand) -> rnarket, deve1oped -> developed;
    // "Block 4, line 2" Nordic -> Nordlc: 3 words, 1 manual correction would be lost
    const std::vector<PDFOCRRerunCompareWord> current = {
        { QStringLiteral("summarizes"), 3, 1, false }, { QStringLiteral("how"), 3, 1, false }, { QStringLiteral("the"), 3, 1, false },
        { QStringLiteral("market"), 3, 1, true }, { QStringLiteral("deve1oped"), 3, 1, false }, { QStringLiteral("during"), 3, 1, false },
        { QStringLiteral("the"), 3, 1, false }, { QStringLiteral("year"), 3, 1, false },
        { QStringLiteral("contracts"), 4, 1, false }, { QStringLiteral("in"), 4, 2, false }, { QStringLiteral("the"), 4, 2, false },
        { QStringLiteral("Nordic"), 4, 2, false }, { QStringLiteral("countries"), 4, 2, false } };
    const std::vector<QString> recognized = { QStringLiteral("summarizes"), QStringLiteral("how"), QStringLiteral("the"), QStringLiteral("rnarket"),
                                              QStringLiteral("developed"), QStringLiteral("during"), QStringLiteral("the"), QStringLiteral("year"),
                                              QStringLiteral("contracts"), QStringLiteral("in"), QStringLiteral("the"), QStringLiteral("Nordlc"),
                                              QStringLiteral("countries") };
    const PDFOCRRerunComparison comparison = PDFOCRRerun::compare(current, recognized);
    QCOMPARE(comparison.changedWords, 3);
    QCOMPARE(comparison.lostCorrections, 1);
    QCOMPARE(comparison.omittedLines, 0);
    QCOMPARE(comparison.lines.size(), size_t(2));

    const PDFOCRRerunLineDifference& first = comparison.lines[0];
    QCOMPARE(first.blockNumber, 3);
    QCOMPARE(first.lineNumber, 1);
    QCOMPARE(first.current.size(), size_t(8));
    QCOMPARE(first.recognized.size(), size_t(8));
    QCOMPARE(first.current[3], (PDFOCRRerunToken{ QStringLiteral("market"), true, true }));
    QCOMPARE(first.current[4], (PDFOCRRerunToken{ QStringLiteral("deve1oped"), true, false }));
    QCOMPARE(first.recognized[3], (PDFOCRRerunToken{ QStringLiteral("rnarket"), true, false }));
    QCOMPARE(first.recognized[4], (PDFOCRRerunToken{ QStringLiteral("developed"), true, false }));
    QCOMPARE(first.recognized[5], (PDFOCRRerunToken{ QStringLiteral("during"), false, false }));

    const PDFOCRRerunLineDifference& second = comparison.lines[1];
    QCOMPARE(second.blockNumber, 4);
    QCOMPARE(second.lineNumber, 2);
    QCOMPARE(second.current.size(), size_t(4));
    QCOMPARE(second.recognized[2], (PDFOCRRerunToken{ QStringLiteral("Nordlc"), true, false }));

    // The unchanged line "Block 4, line 1" is not listed; equal texts have no difference at all
    QVERIFY(PDFOCRRerun::compare(current, { QStringLiteral("summarizes") }).changedWords > 0);
    std::vector<QString> same;
    for (const PDFOCRRerunCompareWord& word : current)
    {
        same.push_back(word.text);
    }
    const PDFOCRRerunComparison equal = PDFOCRRerun::compare(current, same);
    QCOMPARE(equal.changedWords, 0);
    QVERIFY(equal.lines.empty());

    // A word missing and a word added: each a changed word, at the line of its place
    const PDFOCRRerunComparison inserted = PDFOCRRerun::compare({ { QStringLiteral("a"), 1, 1, false }, { QStringLiteral("c"), 1, 1, false } },
                                                                { QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c") });
    QCOMPARE(inserted.changedWords, 1);
    QCOMPARE(inserted.lines.size(), size_t(1));
    QCOMPARE(inserted.lines.front().recognized[1], (PDFOCRRerunToken{ QStringLiteral("b"), true, false }));
    const PDFOCRRerunComparison removed = PDFOCRRerun::compare({ { QStringLiteral("a"), 1, 1, false }, { QStringLiteral("b"), 1, 1, true }, { QStringLiteral("c"), 1, 1, false } },
                                                               { QStringLiteral("a"), QStringLiteral("c") });
    QCOMPARE(removed.changedWords, 1);
    QCOMPARE(removed.lostCorrections, 1);

    // Nothing current (a page that had no word): one line without a number
    const PDFOCRRerunComparison fromNothing = PDFOCRRerun::compare({}, { QStringLiteral("new"), QStringLiteral("text") });
    QCOMPARE(fromNothing.changedWords, 2);
    QCOMPARE(fromNothing.lines.size(), size_t(1));
    QCOMPARE(fromNothing.lines.front().blockNumber, 0);
}

void OCRRunTest::rerunCompareBounds()
{
    // A gap without an anchor (only repeated words) is compared word by word up to MaximumGapCells
    // cells: "p q p q ..." against "q p q p ..." of 100 words (10 000 cells) differs by its first
    // and its last word; of 300 words (90 000 cells) the gap counts as changed as a whole
    auto alternating = [](int count, bool startsWithP)
    {
        std::vector<PDFOCRRerunCompareWord> current;
        std::vector<QString> recognized;
        for (int i = 0; i < count; ++i)
        {
            const bool isP = (i % 2 == 0) == startsWithP;
            current.push_back(PDFOCRRerunCompareWord{ isP ? QStringLiteral("p") : QStringLiteral("q"), 1, 1 + i / 20, false });
            recognized.push_back(isP ? QStringLiteral("q") : QStringLiteral("p"));
        }
        return std::make_pair(current, recognized);
    };

    const auto small = alternating(100, true);
    QVERIFY(qint64(100) * 100 <= PDFOCRRerun::MaximumGapCells);
    QCOMPARE(PDFOCRRerun::compare(small.first, small.second).changedWords, 2);

    const auto large = alternating(300, true);
    QVERIFY(qint64(300) * 300 > PDFOCRRerun::MaximumGapCells);
    const PDFOCRRerunComparison whole = PDFOCRRerun::compare(large.first, large.second);
    QCOMPARE(whole.changedWords, 300);
    QCOMPARE(whole.lines.size(), size_t(15));

    // A page of 200 000 words with one changed word: the anchors find it (nothing quadratic), and no
    // more than MaximumLines lines are listed
    std::vector<PDFOCRRerunCompareWord> current;
    std::vector<QString> recognized;
    current.reserve(200000);
    recognized.reserve(200000);
    for (int i = 0; i < 200000; ++i)
    {
        const QString text = QStringLiteral("w%1").arg(i);
        current.push_back(PDFOCRRerunCompareWord{ text, 1 + i / 1000, 1 + (i % 1000) / 10, false });
        recognized.push_back(i == 123456 ? QStringLiteral("changed") : text);
    }
    const PDFOCRRerunComparison one = PDFOCRRerun::compare(current, recognized);
    QCOMPARE(one.changedWords, 1);
    QCOMPARE(one.lines.size(), size_t(1));
    QCOMPARE(one.lines.front().blockNumber, 1 + 123456 / 1000);

    // Every line changed: the list stops at MaximumLines, the rest is counted
    std::vector<QString> allChanged;
    for (int i = 0; i < 5000; ++i)
    {
        allChanged.push_back(i % 10 == 0 ? QStringLiteral("x%1").arg(i) : current[size_t(i)].text);
    }
    std::vector<PDFOCRRerunCompareWord> firstWords(current.begin(), current.begin() + 5000);
    const PDFOCRRerunComparison many = PDFOCRRerun::compare(firstWords, allChanged);
    QCOMPARE(many.changedWords, 500);
    QCOMPARE(int(many.lines.size()), PDFOCRRerunComparison::MaximumLines);
    QCOMPARE(many.omittedLines, 500 - PDFOCRRerunComparison::MaximumLines);
}

// -------------------------------------------------------------------------
// The fixes after the reviews R11a / R11b (stage O3, FX11a)
// -------------------------------------------------------------------------

void OCRRunTest::rerunPageReplaceUndoesTheFlag()
{
    // R11a-2: one user action, one undo step - a page Replace by a candidate recognized as review-only makes the page
    // review-only INSIDE its step; its Undo gives the old result back AND its flag (the page is written again)
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-flag"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(runPass(state));
    PDFOCRPageResult result = createLineResult(0, { QStringLiteral("the"), QStringLiteral("market") });
    result.pageFingerprint = state.getPageFingerprint(0);
    QVERIFY(state.setPageResult(state.getRevision(), std::move(result)));
    PDFOCRSession* session = state.getSession();
    QVERIFY(!session->getPage(0)->reviewOnly);

    PDFOCRRunData* runData = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    runData->candidates[0] = createLineResult(0, { QStringLiteral("the"), QStringLiteral("rnarket") });
    runData->candidates[0].pageFingerprint = state.getPageFingerprint(0);
    runData->candidates[0].reviewOnly = true;

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 0, 0 }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QVERIFY(rerun.applyCandidate(true).isDone());
    QVERIFY(session->getPage(0)->reviewOnly);
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("the"), QStringLiteral("rnarket") }));

    const PDFOCRApplyRequest request;
    QVERIFY(PDFOCRApplyPlanner::getPagesToWrite(&state, request).empty());

    // ONE step: its Undo restores the record and the flag together
    QCOMPARE(session->getUndoPages(), std::vector<PDFInteger>({ 0 }));
    session->undo();
    QVERIFY(!session->canUndo());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("the"), QStringLiteral("market") }));
    QVERIFY(!session->getPage(0)->reviewOnly);
    QCOMPARE(PDFOCRApplyPlanner::getPagesToWrite(&state, request), std::vector<PDFInteger>({ 0 }));

    // ... and the Redo both again
    session->redo();
    QVERIFY(session->getPage(0)->reviewOnly);

    // Every other step keeps the flag of the record (O2: the flag is no part of an edit)
    session->setPageReviewOnly(0, false);
    QVERIFY(session->setWordText(0, findWordId(state, 0, QStringLiteral("rnarket")), QStringLiteral("market")));
    session->undo();
    QVERIFY(!session->getPage(0)->reviewOnly);
}

void OCRRunTest::runPagesInWorkFromTheStart()
{
    // R11a-5: a page the run will recognize is in work from the first moment of Preparing - an edit of it is refused
    // with the reason "in work" (the run never replaces a correction made meanwhile) - and is released on every way out
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-in-work"));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(runPass(state));
    QVERIFY(state.setPageResult(state.getRevision(), createResult(0, state.getPageFingerprint(0), QStringLiteral("previous"))));
    const PDFOCRReviewEdits edits(&state);
    QVERIFY(edits.getPageEditGuard(0).isDone());

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QCOMPARE(state.getActivity(), PDFOCRActivity::Preparing);
    QCOMPARE(state.getPagesInWork(), std::set<PDFInteger>({ 0, 1 }));
    QCOMPARE(edits.getPageEditRefusal(0), PDFOCRPageEditRefusal::InWork);
    QCOMPARE(edits.getPageEditGuard(0).reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));

    // Way out 1: a stop during Preparing
    run.stop();
    QCOMPARE(finishedSpy.count(), 1);
    QVERIFY(state.getPagesInWork().empty());
    QVERIFY(edits.getPageEditGuard(0).isDone());

    // Way out 2: the normal end of the run
    QTRY_COMPARE_WITH_TIMEOUT(run.getLiveWorks(), 0, timeout());
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(state.isPageInWork(0));
    QVERIFY(finishedSpy.wait(timeout()));
    QVERIFY(finishedSpy.back().front().value<PDFOCRRunReport>().outcome.isDone());
    QVERIFY(state.getPagesInWork().empty());

    // Way out 3: a new revision abandons the run while it prepares
    QTRY_COMPARE_WITH_TIMEOUT(run.getLiveWorks(), 0, timeout());
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(state.isPageInWork(1));
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QVERIFY(!run.isRunning());
    QVERIFY(state.getPagesInWork().empty());

    // Way out 4: the plan after the analysis drops the page (its own layer is skipped) - released
    const PDFDocumentPointer layered = addOwnLayer(*createDocument(1), 0, QStringLiteral("layer"));
    QVERIFY(layered);
    PDFOCRDocumentState other(nullptr);
    setDocument(other, layered);
    PDFOCRRun otherRun(&other, runtime.get(), nullptr);
    QSignalSpy otherSpy(&otherRun, &PDFOCRRun::finished);
    QVERIFY(otherRun.start(createPlan(other, runtime.get())).isDone());
    QVERIFY(other.isPageInWork(0));
    QVERIFY(otherSpy.wait(timeout()));
    QCOMPARE(otherSpy.front().front().value<PDFOCRRunReport>().outcome.status, PDFOCRPartStatus::Refused);
    QVERIFY(other.getPagesInWork().empty());
}

void OCRRunTest::finalPlanReleasesSkippedPages()
{
    // R11c-6: the final plan of the run (after its analysis) releases at once the page it drops, before the job starts
    // (the models and the missing fingerprints are made off the thread between them). Page 1 has its own text layer
    // (skipped by the analysis), page 2 is recognized behind the closed gate: when the run writes the record of the
    // skipped page - in the final plan, before the job - page 1 is no page in work any more, page 2 still is
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("final-plan-release"));
    const PDFDocumentPointer layered = addOwnLayer(*createDocument(2), 0, QStringLiteral("layer"));
    QVERIFY(layered);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, layered);
    m_allowed = 0;
    bool hasSkipRecord = false;
    bool isSkippedInWork = true;
    bool isOtherInWork = false;
    connect(&state, &PDFOCRDocumentState::pageChanged, &state, [&state, &hasSkipRecord, &isSkippedInWork, &isOtherInWork](qint64 pageIndex)
    {
        const PDFOCRPageResult* result = state.getSession()->getPage(0);
        if (pageIndex == 0 && !hasSkipRecord && result && result->state == PDFOCRPageState::Skipped)
        {
            hasSkipRecord = true;
            isSkippedInWork = state.isPageInWork(0);
            isOtherInWork = state.isPageInWork(1);
        }
    });

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QCOMPARE(state.getPagesInWork(), std::set<PDFInteger>({ 0, 1 }));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(hasSkipRecord);
    QVERIFY(!isSkippedInWork);
    QVERIFY(isOtherInWork);
    QCOMPARE(state.getPagesInWork(), std::set<PDFInteger>({ 1 }));

    m_allowed = 1000000;
    QVERIFY(finishedSpy.wait(timeout()));
    QVERIFY(finishedSpy.front().front().value<PDFOCRRunReport>().outcome.isDone());
    QVERIFY(state.getPagesInWork().empty());
}

void OCRRunTest::rerunAreaOfTheBox()
{
    // R11a-6: the margin is a quarter of the height of the box perpendicular to its baseline, grown along the box and
    // its normal, then clipped by the media box; a box of zero size is refused with a reason of its own
    // A horizontal word 40 x 12: 3 on each side
    QCOMPARE(PDFOCRRerun::getArea(PDFOCRQuad::fromRect(QRectF(10, 20, 40, 12))), QRectF(7, 17, 46, 18));

    // A line running upward on a page turned by 90 degrees (the canonical space): 400 long, 12 high - the margin is
    // 3, not a quarter of the length of the line
    PDFOCRQuad vertical;
    vertical.points = { QPointF(100, 10), QPointF(100, 410), QPointF(88, 410), QPointF(88, 10) };
    QCOMPARE(vertical.height(), 12.0);
    QCOMPARE(PDFOCRRerun::getArea(vertical), QRectF(85, 7, 18, 406));

    // The area the job gets: the word (5, 40, 25 x 15) of the page 200 x 100 grown by 3.75, inside of the page
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-area"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(runPass(state));
    PDFOCRPageResult result = createLineResult(0, { QStringLiteral("deve1oped"), QStringLiteral("flat") });
    result.blocks.front().lines.front().words.back().quad = PDFOCRQuad::fromRect(QRectF(60, 40, 0, 15));
    QVERIFY(state.setPageResult(state.getRevision(), std::move(result)));
    setRerunHandler(QStringLiteral("developed"), QString());
    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);

    // The box of zero size: refused, nothing starts
    const PDFOCRPartOutcome flat = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("flat")) });
    QCOMPARE(flat.status, PDFOCRPartStatus::Refused);
    QCOMPARE(flat.reason, PDFOCRRerun::getNoBoxText());
    QVERIFY(!rerun.isRunning());

    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("deve1oped")) }).isDone());
    QCOMPARE(rerun.getRunningArea(), QRectF(1.25, 36.25, 32.5, 22.5));
    QVERIFY(readySpy.wait(timeout()));
}

void OCRRunTest::rerunLostReviewsOfAPage()
{
    // R11a-7: the comparison of a page counts every decided word the replacement does not keep - the confirmations,
    // the Not text marks and the box corrections of matched words ("reviewed words would be reviewed again"); the
    // review state of a matched word is not carried into the replacement
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-reviews"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(runPass(state));
    const QStringList texts = { QStringLiteral("summarizes"), QStringLiteral("the"), QStringLiteral("market"), QStringLiteral("deve1oped") };
    PDFOCRPageResult result = createLineResult(0, texts);
    result.pageFingerprint = state.getPageFingerprint(0);
    QVERIFY(state.setPageResult(state.getRevision(), std::move(result)));
    PDFOCRSession* session = state.getSession();
    QVERIFY(session->setWordReviewState(0, findWordId(state, 0, QStringLiteral("summarizes")), PDFOCRReviewState::Confirmed));
    QVERIFY(session->setWordReviewState(0, findWordId(state, 0, QStringLiteral("deve1oped")), PDFOCRReviewState::Confirmed));
    QVERIFY(session->setWordReviewState(0, findWordId(state, 0, QStringLiteral("the")), PDFOCRReviewState::Discarded));
    QVERIFY(session->setWordQuad(0, findWordId(state, 0, QStringLiteral("market")), PDFOCRQuad::fromRect(QRectF(66, 40, 26, 15))));

    PDFOCRRunData* runData = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    runData->candidates[0] = createLineResult(0, texts);
    runData->candidates[0].pageFingerprint = state.getPageFingerprint(0);

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Page, 0, 0 }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    const PDFOCRRerunComparison comparison = rerun.getCandidate().comparison;

    // "the" (Not text) is no word of the current text: one word more in the new one
    QCOMPARE(comparison.changedWords, 1);
    QCOMPARE(comparison.lostCorrections, 0);
    QCOMPARE(comparison.lostReviews, 4);
    QVERIFY(!PDFOCRRerun::isSameText(comparison));

    // A word or a line counts no lost review (its replacement keeps the other words)
    const PDFOCRRerunComparison line = PDFOCRRerun::compare({ { QStringLiteral("a"), 1, 1, false, false } }, { QStringLiteral("a") });
    QCOMPARE(line.lostReviews, 0);
    QVERIFY(PDFOCRRerun::isSameText(line));
}

void OCRRunTest::rerunRuntimeShutDown()
{
    // R11a-8: the runtime shut down while a rerun runs: the slot of the job's destroyed only forgets it - nothing is
    // emitted inside the destructor of the job; the rerun ends from the event loop, Canceled with the reason
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-shutdown"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(runPass(state));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("deve1oped") })));
    setRerunHandler(QStringLiteral("developed"), QString());
    m_allowed = 0;

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("deve1oped")) }).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    QSignalSpy phaseSpy(&state, &PDFOCRDocumentState::phaseChanged);
    runtime->shutdown();
    QCOMPARE(readySpy.count(), 0);
    QCOMPARE(phaseSpy.count(), 0);

    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, timeout());
    QVERIFY(!rerun.isRunning());
    QCOMPARE(rerun.getCandidate().outcome.status, PDFOCRPartStatus::Canceled);
    QCOMPARE(rerun.getCandidate().outcome.reason, PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown));
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QVERIFY(state.getPagesInWork().empty());
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("deve1oped") }));
}

void OCRRunTest::rerunLineAboveTheBound()
{
    // R11a-11: the rerun of a line above PDFOCRReviewEdits::MaximumAlignedLineWords words is refused with the reason
    // (every new word would name every old word); the words of the line stay
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-long-line"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QStringList texts;
    for (qsizetype i = 0; i <= PDFOCRReviewEdits::MaximumAlignedLineWords; ++i)
    {
        texts << QStringLiteral("w");
    }
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, texts)));
    const int lineId = state.getSession()->getPage(0)->blocks.front().lines.front().id;

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    const PDFOCRPartOutcome outcome = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Line, 0, lineId });
    QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, PDFOCRReviewEdits::getLineTooLongText());
    QVERIFY(!rerun.isRunning());
    QCOMPARE(runtime->getJobCount(), 0);

    // A word of the long line is recognized again alone
    setRerunHandler(QStringLiteral("v"), QString());
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, findWordId(state, 0, QStringLiteral("w")) }).isDone());
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(readySpy.wait(timeout()));
}

void OCRRunTest::runDropsOlderCandidates()
{
    // R11a-17: a new run drops the candidates of an earlier run for the pages it recognizes - an older recognition is
    // never offered as "the new recognition" over a newer result
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-candidates"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2));
    QVERIFY(runPass(state));
    QVERIFY(state.setPageResult(state.getRevision(), createResult(0, state.getPageFingerprint(0), QStringLiteral("previous"))));
    PDFOCRRunData* runData = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    runData->candidates[0] = createLineResult(0, { QStringLiteral("older") });
    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QCOMPARE(rerun.getComparePages(), std::vector<PDFInteger>({ 0 }));

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(rerun.getComparePages().empty());
    QVERIFY(finishedSpy.wait(timeout()));
    QCOMPARE(state.getSession()->getPage(0)->getText().trimmed(), QStringLiteral("recognized line"));
    QVERIFY(rerun.getComparePages().empty());
}

void OCRRunTest::rerunComparePageWithoutStart()
{
    // B1: the comparison of a page as start({Page}) delivers it, now and without a start; the same text (no changed
    // word, no lost review work) is told by isSameText; the dropped candidate is gone, nothing replaced
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-same"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(3));
    QVERIFY(runPass(state));
    for (PDFInteger pageIndex = 0; pageIndex < 2; ++pageIndex)
    {
        PDFOCRPageResult result = createLineResult(pageIndex, { QStringLiteral("the"), QStringLiteral("market") });
        result.pageFingerprint = state.getPageFingerprint(pageIndex);
        QVERIFY(state.setPageResult(state.getRevision(), std::move(result)));
    }
    PDFOCRRunData* runData = state.getRevisionData<PDFOCRRunData>(state.getRevision());
    runData->candidates[0] = createLineResult(0, { QStringLiteral("the"), QStringLiteral("market") });
    runData->candidates[1] = createLineResult(1, { QStringLiteral("the"), QStringLiteral("rnarket") });

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    const PDFOCRRerunCandidate same = rerun.comparePage(0);
    QCOMPARE(same.result, PDFOCRRerunCandidate::Result::Found);
    QVERIFY(PDFOCRRerun::isSameText(same.comparison));
    const PDFOCRRerunCandidate other = rerun.comparePage(1);
    QCOMPARE(other.comparison.changedWords, 1);
    QVERIFY(!PDFOCRRerun::isSameText(other.comparison));
    QCOMPARE(rerun.comparePage(2).outcome.reason, PDFOCRRerun::getNoPageCandidateText(2));

    // A confirmed word makes a page with the same text no same text (its review would be lost)
    QVERIFY(state.getSession()->setWordReviewState(0, findWordId(state, 0, QStringLiteral("the")), PDFOCRReviewState::Confirmed));
    QCOMPARE(rerun.comparePage(0).comparison.lostReviews, 1);
    QVERIFY(!PDFOCRRerun::isSameText(rerun.comparePage(0).comparison));

    // Dropped: nothing replaced, no step of its own
    const std::vector<PDFInteger> undoPages = state.getSession()->getUndoPages();
    const QString undoText = state.getSession()->getUndoText();
    rerun.dropPageCandidate(0);
    QCOMPARE(rerun.getComparePages(), std::vector<PDFInteger>({ 1 }));
    QCOMPARE(getWordTexts(state, 0), QStringList({ QStringLiteral("the"), QStringLiteral("market") }));
    QCOMPARE(state.getSession()->getUndoText(), undoText);
    QCOMPARE(state.getSession()->getUndoPages(), undoPages);
}

void OCRRunTest::runPerspectiveOfAProject()
{
    // F-2 (SECURITY_TODO 108, the contract of pdfocrrun.h): the corners of a perspective are checked against the page
    // where they are used. A hostile project gives page 2 corners outside of its crop box of 200 x 100 points (the
    // corrected image would be 300 x 300 points, 4.5 times the page - J-3 allows 2); they come in through
    // PDFOCRDocumentState::setProjectResults, not through the edits that would refuse them. The run recognizes page 1;
    // page 2 fails before the job with the reason of PDFOCRRegionEdits::validatePerspectiveOfPage, and the engine never
    // sees it. R13a-16: corners of 300 points keep a run without the checks in megabytes (625 x 625 pixels at 150 DPI).
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("run-perspective"));
    const PDFDocumentPointer document = createDocument(2);
    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);

    PDFOCRQuad corners;
    corners.points = { QPointF(0, 0), QPointF(300, 0), QPointF(300, 300), QPointF(0, 300) };
    PDFOCRPageOverride pageOverride;
    pageOverride.perspective = corners;
    PDFOCRProject project;
    project.configuration = createConfiguration();
    project.pageOverrides[1] = pageOverride;
    QVERIFY(state.setProjectResults(project, { 0, 1 }).revision != 0);
    QVERIFY(state.getSession()->getPageOverride(1).has_value());
    QVERIFY(state.getSession()->getPageOverride(1)->perspective.has_value());

    const PDFOCRPartOutcome expected = PDFOCRRegionEdits::validatePerspectiveOfPage(corners, QRectF(0, 0, 200, 100));
    QCOMPARE(expected.status, PDFOCRPartStatus::Refused);
    QVERIFY(!expected.reason.isEmpty());

    PDFOCRRun run(&state, runtime.get(), nullptr);
    QSignalSpy finishedSpy(&run, &PDFOCRRun::finished);
    QVERIFY(run.start(createPlan(state, runtime.get())).isDone());
    QVERIFY(finishedSpy.wait(timeout()));
    const PDFOCRRunReport report = finishedSpy.front().front().value<PDFOCRRunReport>();
    QVERIFY2(report.outcome.isDone(), qPrintable(report.outcome.reason));
    QCOMPARE(report.summary.donePages, 1);

    QCOMPARE(state.getSession()->getPage(0)->state, PDFOCRPageState::Done);
    const PDFOCRPageResult* failed = state.getSession()->getPage(1);
    QVERIFY(failed);
    QCOMPARE(failed->state, PDFOCRPageState::Error);
    QCOMPARE(failed->error.message, expected.reason);
    QCOMPARE(m_entered.load(), 1);

    // Page 1 alone has a result
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0 }));
}

PDFOCRQuad OCRRunTest::createTooLargePerspective()
{
    // On the page of 200 x 100 points of createDocument: convex, right angles, more than a fifth of the page - the
    // rule of PDFOCRPagePreparer::validatePerspective holds; the corrected image is 300 x 300 points, 4.5 times the
    // page, past the bound J-3 of 2 times (PDFOCRRegionEdits::MaximumPerspectiveScale). At 150 DPI 625 x 625 pixels.
    PDFOCRQuad corners;
    corners.points = { QPointF(0, 0), QPointF(300, 0), QPointF(300, 300), QPointF(0, 300) };
    return corners;
}

void OCRRunTest::rerunPerspectiveOfAProject()
{
    // R13a-1: the rerun of a word goes straight to the job (no check of PDFOCRRun::startJob); the one check of the
    // preparer refuses the corners of page 2 - the candidate fails with the sentence of J-3, the engine never runs
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("rerun-perspective"));
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2), 1);
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(1, { QStringLiteral("one"), QStringLiteral("tvvo") })));
    const int target = findWordId(state, 1, QStringLiteral("tvvo"));
    QVERIFY(target > 0);

    PDFOCRPageOverride pageOverride;
    pageOverride.perspective = createTooLargePerspective();
    state.getSession()->setPageOverride(1, pageOverride);
    QVERIFY(state.getSession()->getEffectiveConfiguration(1).preprocessing.perspective.has_value());
    setRerunHandler(QStringLiteral("two"), QStringLiteral("unused"));

    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 1, target }).isDone());
    QVERIFY(readySpy.wait(timeout()));

    // A failed rerun leaves no candidate to apply (hasCandidate: Found only); its outcome is the reason
    QVERIFY(!rerun.hasCandidate());
    const PDFOCRRerunCandidate candidate = rerun.getCandidate();
    QVERIFY(candidate.result != PDFOCRRerunCandidate::Result::Found);
    QCOMPARE(candidate.outcome.status, PDFOCRPartStatus::Failed);
    QCOMPARE(candidate.outcome.reason, PDFOCRRegionEdits::getPerspectiveTooLargeText());
    QCOMPARE(m_entered.load(), 0);
    QVERIFY(getSeenConfigurations().empty());

    // The word stays as it was
    QCOMPARE(findWordId(state, 1, QStringLiteral("tvvo")), target);
}

void OCRRunTest::canvasPerspectiveOfAProject()
{
    // R13a-1: the Working image of the canvas (the current settings of a page without a result) gets the corners of
    // the page exception; the check of the preparer refuses them - a failure with the sentence of J-3 and no image
    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(2));
    PDFOCRPageOverride pageOverride;
    pageOverride.perspective = createTooLargePerspective();
    state.getSession()->setPageOverride(1, pageOverride);

    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy imageSpy(&images, &PDFOCRCanvasImages::imageReady);
    PDFOCRCanvasImageRequest request;
    request.pageIndex = 1;
    request.kind = PDFOCRCanvasImageRequest::Kind::Working;
    request.maximumSize = QSize(100, 100);
    QVERIFY(images.request(request).isDone());
    QVERIFY(imageSpy.wait(timeout()));

    const PDFOCRCanvasImage image = images.getImage();
    QCOMPARE(image.outcome.status, PDFOCRPartStatus::Failed);
    QCOMPARE(image.outcome.reason, PDFOCRRegionEdits::getPerspectiveTooLargeText());
    QVERIFY(image.image.isNull());

    // The same page without the exception has its Working image (the refusal is the corners alone)
    state.getSession()->clearPageOverride(1);
    QVERIFY(images.request(request).isDone());
    QVERIFY(imageSpy.wait(timeout()));
    QVERIFY2(images.getImage().outcome.isDone(), qPrintable(images.getImage().outcome.reason));
    QVERIFY(!images.getImage().image.isNull());
}

void OCRRunTest::startsRefusedUnderAnImport()
{
    // R13a-5: while an import of a model runs (held here by the lock of the data directory, which its work takes after
    // the validation - pdfocrmodelmanager.cpp; the validator of the row accepts any file), the run of a valid plan, the
    // rerun of a word and the run without a review are refused with the sentence Busy and nothing starts; after the
    // import the rerun starts. The
    // workspace of Recognize Text returns the outcome of PDFOCRRun::start as it is (pdfappocrworkspace.cpp) and the page
    // shows its reason (pdfapptoolgui_ocr.cpp, showTransientMessage).
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(QStringLiteral("starts-import"));
    PDFOCRModelManager* manager = const_cast<PDFOCRModelManager*>(runtime->getModelManager());
    manager->setModelValidator([](const QString&, const QString&, const QString&) { return PDFOCRError::none(); });
    const QString importFile = m_temporaryDirectory.filePath(QStringLiteral("starts-import-file/deu.traineddata"));
    QVERIFY(QDir().mkpath(QFileInfo(importFile).absolutePath()));
    {
        QFile file(importFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(512, 'm'));
    }

    PDFOCRDocumentState state(nullptr);
    setDocument(state, createDocument(1));
    QVERIFY(state.setPageResult(state.getRevision(), createLineResult(0, { QStringLiteral("one"), QStringLiteral("tvvo") })));
    const int target = findWordId(state, 0, QStringLiteral("tvvo"));
    QVERIFY(target > 0);
    setRerunHandler(QStringLiteral("two"), QStringLiteral("unused"));
    const QString busyText = PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::Busy);

    PDFOCRRun run(&state, runtime.get(), nullptr);
    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    {
        QVERIFY(QDir().mkpath(manager->getUserDirectory()));
        QLockFile lock(QDir(manager->getUserDirectory()).filePath(QStringLiteral("ocr.lock")));
        QVERIFY(lock.lock());
        QCOMPARE(runtime->importModel(importFile, QString(), PDFOCRModelProfile::Fast), PDFOCRRuntimeRefusal::None);
        QVERIFY(runtime->isModelImportOrRemovalRunning());

        const PDFOCRPartOutcome runOutcome = run.start(createPlan(state, runtime.get()));
        QCOMPARE(runOutcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(runOutcome.reason, busyText);
        QVERIFY(!run.isRunning());

        const PDFOCRPartOutcome rerunOutcome = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target });
        QCOMPARE(rerunOutcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(rerunOutcome.reason, busyText);
        QVERIFY(!rerun.isRunning());

        // The run without a review (the batch, an assistant): its gates pass, the start is refused the same way
        const PDFDocumentPointer headlessDocument = createDocument(1);
        PDFOCRHeadlessRequest request;
        request.environment = createEnvironment(headlessDocument);
        request.facts = PDFOCRDocumentFacts::create(headlessDocument.data(), QString());
        request.configuration = createConfiguration();
        request.output = PDFOCRHeadlessRequest::Output::TextLayer;
        QVERIFY(PDFOCRHeadlessRun::check(request, runtime.get()).outcome.isDone());
        PDFOCRHeadlessRun headless(runtime.get(), nullptr);
        QSignalSpy leaseSpy(runtime.get(), &PDFOCRRuntime::activeRecognitionCountChanged);
        const PDFOCRPartOutcome headlessOutcome = headless.start(request);
        QCOMPARE(headlessOutcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(headlessOutcome.reason, busyText);
        QVERIFY(!headless.isRunning());

        // Refused before its lease and before any part of it started (no lease was taken and given back)
        QCOMPARE(leaseSpy.count(), 0);
        QCOMPARE(runtime->getActiveRecognitionCount(), 0);
        QCOMPARE(m_entered.load(), 0);
    }

    // The import ends (the lock is free): the same starts start
    QSignalSpy importSpy(runtime.get(), &PDFOCRRuntime::modelImportFinished);
    QVERIFY(importSpy.wait(timeout()));
    QCOMPARE(runtime->getRecognitionStartRefusal(), PDFOCRRuntimeRefusal::None);
    QSignalSpy readySpy(&rerun, &PDFOCRRerun::candidateReady);
    QVERIFY(rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Word, 0, target }).isDone());
    QVERIFY(readySpy.wait(timeout()));
    QVERIFY(rerun.hasCandidate());
}

QTEST_MAIN(OCRRunTest)

#include "tst_ocrruntest.moc"
