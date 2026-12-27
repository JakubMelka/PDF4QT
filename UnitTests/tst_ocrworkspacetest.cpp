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

// The core parts of the tool Recognize Text built in stage O1: the one way for work off the
// thread, the held revision with its own environment, the runtime with the real job controller,
// the state of a document, the settings over a storage, the bounds of a configuration, the
// cancelable fingerprints, the frame of the core tool and the parts declared for later stages.
// No row reads a file outside of its temporary folder and none needs a real engine (the test
// engine of the core recognizes).

#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfocrapplyplan.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrcompressionpreview.h"
#include "pdfocrconfiguration.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrexportjob.h"
#include "pdfocrheadlessrun.h"
#include "pdfocrjobcontroller.h"
#include "pdfocrlanguages.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrpagepass.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrparts.h"
#include "pdfocrprojectjob.h"
#include "pdfocrregionedits.h"
#include "pdfocrrerun.h"
#include "pdfocrreviewedits.h"
#include "pdfocrrun.h"
#include "pdfocrrunplanner.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"
#include "pdfocrtask.h"
#include "pdfscanpreparationsession.h"
#include "testocrengine.h"
#include "testocrsettingsstorage.h"

#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>

#include <atomic>
#include <memory>

using namespace pdf;

/// An operation control, which counts how often it is asked and says "canceled" from the given
/// question on (0 = never)
class OCRWorkspaceCountingControl : public PDFOperationControl
{
public:
    explicit OCRWorkspaceCountingControl(int cancelAt) : m_cancelAt(cancelAt) { }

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

/// The opener of a language manager of the test
class OCRWorkspaceOpener : public PDFOCRLanguageManagerOpener
{
public:
    virtual bool openLanguageManager(const PDFOCRLanguageManagerRequest& request) override
    {
        requests.push_back(request);
        return true;
    }

    std::vector<PDFOCRLanguageManagerRequest> requests;
};

/// Counts the events of one type delivered to the object it filters
class OCRWorkspaceEventCounter : public QObject
{
public:
    explicit OCRWorkspaceEventCounter(QEvent::Type type) : QObject(nullptr), m_type(type) { }

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == m_type)
        {
            ++count;
        }
        return QObject::eventFilter(watched, event);
    }

    int count = 0;

private:
    QEvent::Type m_type;
};

/// What a work of a row shares with the row: the work holds it by value (std::shared_ptr), so a
/// work that outlives a failed row reads no freed memory, and its loops end by the time limit
struct OCRWorkspaceWorkShared
{
    explicit OCRWorkspaceWorkShared(int limit) : limit(limit) { }

    /// Waits in the work until the gate opens, \p control (if given) cancels or the limit passes
    void waitForGate(const PDFOperationControl* control) const
    {
        QElapsedTimer timer;
        timer.start();
        while (!isOpen.load() && !(control && control->isOperationCanceled()) && timer.elapsed() < limit)
        {
            QThread::msleep(1);
        }
    }

    std::atomic<int> state = { 0 };
    std::atomic<bool> isOpen = { false };
    std::atomic<Qt::HANDLE> thread = { nullptr };
    const int limit;
};

struct OCRWorkspaceRevisionData
{
    int value = 0;
};

struct OCRWorkspaceSessionData
{
    int value = 0;
};

class OCRWorkspaceTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    // The one way for work off the thread
    void taskDeliversResult();
    void taskCanceledReportsNothing();
    void taskCanceledResultDiesInWorker();
    void taskSupersededOnlyNewestReports();
    void taskFinishedAfterRunnerGone();
    void taskDocumentError();
    void taskProgressValues();

    // The held revision
    void environmentOwnCaches();
    void environmentOutlivesNewRevision();
    void environmentFontCacheShrinks();
    void environmentDiesInWorker();

    // The runtime
    void runtimeJobDeliversResults();
    void runtimeJobReleasedDuringPage();
    void runtimeInterestedDestroyedDuringPage();
    void runtimeJobsOfAnObjectReleased();
    void runtimeShutdownJoins();
    void runtimeLeases();
    void runtimeModelManagementRefused();
    void runtimeModelRefresh();
    void runtimeLanguageManager();
    void runtimeStartRefusals();
    void runtimeShutdownFromPageFinished();
    void runtimeShutdownFromCountChanged();
    void runtimeLeaseOutlivesCanceledPreparation();
    void runtimeLeaseAfterShutdown();
    void runtimeModelFlagsBeforeSlots();
    void resolveTaskWithoutManager();
    void controllerProgressValues();

    // The state of a document
    void stateNewRevision();
    void stateLateDataRefused();
    void statePlanTicket();
    void statePhase();
    void stateOutsideChangesRule();
    void stateCheckedPages();
    void stateDataOfParts();
    void stateNewRevisionPageMoved();
    void stateParkedResultsBound();
    void stateAppliedRevisionKeepsResults();
    void stateActivityTransitions();
    void statePagesInWork();
    void stateFactsDefaults();

    // The cancelable fingerprints
    void fingerprintCanceledInTheMiddle();
    void fingerprintOfDocumentCanceledBetweenPages();
    void fingerprintAsksOncePerMegabyte();
    void fingerprintSharedNodeAndCycle();
    void fingerprintCycleReachedTwiceAtOneDepth();
    void fingerprintCycleCutByDepth();
    void fingerprintCyclicChainBudget();

    // The bounds of a configuration
    void configurationBounds_data();
    void configurationBounds();

    // The settings over a storage
    void settingsStorageNames();
    void settingsWithoutStorage();
    void settingsLoadRules();
    void settingsRoundTrip();
    void settingsDamagedAndOversized();
    void settingsRefusedConfiguration();
    void settingsProfiles();
    void settingsProfileScopeFull();
    void settingsExportOptions();
    void settingsUiLanguage_data();
    void settingsUiLanguage();

    // The core tool
    void toolWithoutPlan();
    void toolPlanOfAnotherRevision();
    void toolPlanOfTheRevision();
    void toolActionOfThePlan();
    void toolFacts();

    // The declared parts
    void partsAnswerAStateWithoutResults();
    void headlessCompressionRule();
    void modelScanOfOtherDirectoriesRefused();

private:
    /// A document of pages with one small image each; the content of the image of a page is given
    /// by its seed (equal seeds = equal pages). \p imageSide is the side of the square image.
    static PDFDocumentPointer createDocument(const std::vector<int>& pageSeeds, int imageSide = 8);

    /// An entry of /ExtGState of a graph document: the key, the object and the number of direct
    /// arrays the reference to the object is wrapped in
    struct GraphEntry
    {
        QByteArray key;
        int object = 0;
        int nesting = 0;
    };

    /// A document of one page without content, whose resources hold /ExtGState with \p entries.
    /// Object i of the graph is an array of the references to the objects \p objects[i] (an empty
    /// list makes it the integer 0); the objects are added in their order, so two graphs of the
    /// same size have the same object numbers.
    static PDFDocumentPointer createGraphDocument(const std::vector<std::vector<int>>& objects, const std::vector<GraphEntry>& entries);

    static PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);
    static PDFOCRJobDescription createDescription(const std::vector<PDFInteger>& pages);
    static PDFOCRPageResult createResult(PDFInteger pageIndex, const QByteArray& fingerprint);

    /// The time limit of a wait, scaled by PDF4QT_TEST_TIMEOUT_FACTOR
    static int timeout(int milliseconds = 30000);

    /// Sleeps until the condition holds or the limit passes, WITHOUT processing events (a row
    /// about what happens before the event loop runs). \returns the condition holds
    static bool waitWithoutEvents(const std::function<bool()>& condition);

    /// A handler of the test engine, which returns one line; with \p withGate it stays in the
    /// recognition until its gate opens (m_isGateOpen; m_isSecondGateOpen for a job whose user
    /// words contain SECOND_GATE_WORD) or - with \p leavesOnStop - the job is stopped. A row,
    /// which asserts what holds while a worker is inside of the engine after a stop, leaves only
    /// by the gate and opens it after its assertions.
    void setHandler(bool withGate, bool leavesOnStop = true);
    static constexpr const char* SECOND_GATE_WORD = "secondgate";

    /// The runtime of a test: its model folders are in the temporary folder of the test. With
    /// \p waitForModelList the first refresh of the list has been applied.
    std::unique_ptr<PDFOCRRuntime> createRuntime(bool waitForModelList = true);

    std::shared_ptr<pdftest::TestOcrEngineFactory> m_testEngine;
    QTemporaryDir m_temporaryDirectory;
    std::atomic<int> m_entered = { 0 };     ///< Recognitions, which have started
    std::atomic<int> m_left = { 0 };        ///< Recognitions, which have returned
    std::atomic<bool> m_isGateOpen = { false };
    std::atomic<bool> m_isSecondGateOpen = { false };
};

int OCRWorkspaceTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

bool OCRWorkspaceTest::waitWithoutEvents(const std::function<bool()>& condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeout())
    {
        QThread::msleep(1);
    }
    return condition();
}

void OCRWorkspaceTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    m_testEngine = std::make_shared<pdftest::TestOcrEngineFactory>();
    PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);
}

void OCRWorkspaceTest::cleanupTestCase()
{
    PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
}

void OCRWorkspaceTest::init()
{
    m_entered = 0;
    m_left = 0;
    m_isGateOpen = false;
    m_isSecondGateOpen = false;
    setHandler(false);
}

void OCRWorkspaceTest::setHandler(bool withGate, bool leavesOnStop)
{
    m_testEngine->setRecognitionDelay(0);
    m_testEngine->setHandler([this, withGate, leavesOnStop](const PDFOCRRecognitionInput& input, const PDFOperationControl* control)
    {
        ++m_entered;
        if (withGate)
        {
            // Bounded: the gate opens, the job is stopped (when the row allows it), or the limit
            // of the test passes
            const std::atomic<bool>& gate = input.configuration.userWords.contains(QLatin1String(SECOND_GATE_WORD)) ? m_isSecondGateOpen : m_isGateOpen;
            QElapsedTimer timer;
            timer.start();
            while (!gate.load() && !(leavesOnStop && PDFOperationControl::isOperationCanceled(control)) && timer.elapsed() < timeout())
            {
                QThread::msleep(2);
            }
        }

        PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        PDFOCRRawBlock block;
        block.rect = QRectF(0, 0, 100, 20);
        PDFOCRRawLine line;
        line.rect = QRectF(0, 0, 100, 20);
        line.text = QStringLiteral("recognized line");
        block.lines.push_back(line);
        output.blocks.push_back(block);
        ++m_left;
        return output;
    });
}

std::unique_ptr<PDFOCRRuntime> OCRWorkspaceTest::createRuntime(bool waitForModelList)
{
    // The folders are set through the runtime (its gate), which starts the refresh of the list
    std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
    QSignalSpy spy(runtime.get(), &PDFOCRRuntime::modelsRefreshed);
    runtime->setModelDirectories(m_temporaryDirectory.filePath(QStringLiteral("models-user")), m_temporaryDirectory.filePath(QStringLiteral("models-built-in")));
    if (waitForModelList)
    {
        spy.wait(timeout());
    }
    return runtime;
}

PDFDocumentPointer OCRWorkspaceTest::createDocument(const std::vector<int>& pageSeeds, int imageSide)
{
    PDFDocumentBuilder builder;
    for (const int seed : pageSeeds)
    {
        const QSizeF pageSize(200, 100);
        const PDFObjectReference pageReference = builder.appendPage(QRectF(QPointF(0, 0), pageSize));

        // Uncompressed RGB samples: a simple generator, so a large image does not compress away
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

PDFDocumentPointer OCRWorkspaceTest::createGraphDocument(const std::vector<std::vector<int>>& objects, const std::vector<GraphEntry>& entries)
{
    PDFDocumentBuilder builder;
    const PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 200, 100));

    std::vector<PDFObjectReference> references;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        references.push_back(builder.addObject(PDFObject()));
    }
    for (size_t i = 0; i < objects.size(); ++i)
    {
        if (objects[i].empty())
        {
            builder.setObject(references[i], PDFObject::createInteger(0));
            continue;
        }

        PDFObjectFactory factory;
        factory.beginArray();
        for (const int child : objects[i])
        {
            factory << references[size_t(child)];
        }
        factory.endArray();
        builder.setObject(references[i], factory.takeObject());
    }

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Resources");
    factory.beginDictionary();
    factory.beginDictionaryItem("ExtGState");
    factory.beginDictionary();
    for (const GraphEntry& entry : entries)
    {
        factory.beginDictionaryItem(entry.key);
        for (int i = 0; i < entry.nesting; ++i)
        {
            factory.beginArray();
        }
        factory << references[size_t(entry.object)];
        for (int i = 0; i < entry.nesting; ++i)
        {
            factory.endArray();
        }
        factory.endDictionaryItem();
    }
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(pageReference, factory.takeObject());
    return PDFDocumentPointer(new PDFDocument(builder.build()));
}

PDFOCRRevisionEnvironmentPointer OCRWorkspaceTest::createEnvironment(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return PDFOCRRevisionEnvironment::create(settings);
}

PDFOCRJobDescription OCRWorkspaceTest::createDescription(const std::vector<PDFInteger>& pages)
{
    PDFOCRJobDescription description;
    description.configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    description.configuration.languages = { QStringLiteral("eng") };
    description.configuration.workerCount = 1;
    description.configuration.detectBlankPages = false;
    description.models.dataPath = QStringLiteral("/none");
    description.models.languages = { QStringLiteral("eng") };
    for (const PDFInteger pageIndex : pages)
    {
        PDFOCRPageTask task;
        task.pageIndex = pageIndex;
        task.configuration = description.configuration;
        task.generation = 1;
        description.pages.push_back(task);
    }
    return description;
}

PDFOCRPageResult OCRWorkspaceTest::createResult(PDFInteger pageIndex, const QByteArray& fingerprint)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = PDFOCRPageState::Done;
    result.pageFingerprint = fingerprint;
    return result;
}

// -------------------------------------------------------------------------
// The one way for work off the thread
// -------------------------------------------------------------------------

void OCRWorkspaceTest::taskDeliversResult()
{
    PDFOCRTaskRunner runner(nullptr);
    QSignalSpy spy(&runner, &PDFOCRTaskRunner::finished);
    std::shared_ptr<OCRWorkspaceWorkShared> shared = std::make_shared<OCRWorkspaceWorkShared>(timeout());

    QCOMPARE(runner.start(PDFOCRTaskRunner::Work()), 0);
    QVERIFY(!runner.isRunning());

    const int generation = runner.start([shared](PDFOCRTaskControl*) -> std::any
    {
        shared->thread = QThread::currentThreadId();
        return std::any(QStringLiteral("the result"));
    });
    QCOMPARE(generation, 1);
    QVERIFY(runner.isRunning());

    QVERIFY(spy.wait(timeout()));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.front().front().toInt(), 1);
    QVERIFY(!runner.isRunning());
    QVERIFY(runner.getResultOf<QString>());
    QCOMPARE(*runner.getResultOf<QString>(), QStringLiteral("the result"));
    QVERIFY(!runner.getResultOf<int>());
    QVERIFY(runner.getErrorText().isEmpty());

    // The work ran in another thread than the one of the runner
    QVERIFY(shared->thread.load() != nullptr);
    QVERIFY(shared->thread.load() != QThread::currentThreadId());

    // The next start drops the old result
    QCOMPARE(runner.start([shared](PDFOCRTaskControl* control) -> std::any
    {
        shared->waitForGate(control);
        return std::any(7);
    }), 2);
    QVERIFY(!runner.getResult().has_value());
    shared->isOpen = true;
    QVERIFY(spy.wait(timeout()));
    QCOMPARE(spy.count(), 2);
    QCOMPARE(*runner.getResultOf<int>(), 7);
}

void OCRWorkspaceTest::taskCanceledReportsNothing()
{
    PDFOCRTaskRunner runner(nullptr);
    QSignalSpy spy(&runner, &PDFOCRTaskRunner::finished);
    std::shared_ptr<OCRWorkspaceWorkShared> shared = std::make_shared<OCRWorkspaceWorkShared>(timeout());   // state 1 = the work runs, 2 = it saw the cancellation and returned
    std::shared_ptr<int> payload = std::make_shared<int>(1);
    std::weak_ptr<int> watch = payload;

    runner.start([shared, payload](PDFOCRTaskControl* control) -> std::any
    {
        shared->state = 1;
        shared->waitForGate(control);
        shared->state = 2;
        return std::any(payload);
    });
    payload.reset();
    QVERIFY(waitWithoutEvents([shared]() { return shared->state.load() == 1; }));

    // cancel returns at once: the work has not even seen it yet, or just has
    runner.cancel();
    QVERIFY(!runner.isRunning());

    // The worker has dropped the result of the canceled work (it destroys it where it would
    // post it): what the event loop delivers now is all there is - and it reaches nobody
    QVERIFY(waitWithoutEvents([&watch]() { return watch.expired(); }));
    QCOMPARE(shared->state.load(), 2);
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 0);
    QVERIFY(!runner.getResult().has_value());

    // A cancel without a work is nothing
    runner.cancel();
    QCOMPARE(runner.getGeneration(), 1);
}

void OCRWorkspaceTest::taskCanceledResultDiesInWorker()
{
    // The runner stays alive and cancels its work: the result of the work is destroyed in the
    // worker at once - never handed to the runner's thread to die there (it would live until the
    // event loop runs). The row does not process events while it waits.
    PDFOCRTaskRunner runner(nullptr);
    std::shared_ptr<OCRWorkspaceWorkShared> shared = std::make_shared<OCRWorkspaceWorkShared>(timeout());
    std::weak_ptr<int> watch;
    {
        std::shared_ptr<int> payload = std::make_shared<int>(3);
        watch = payload;
        runner.start([shared, payload](PDFOCRTaskControl*) -> std::any
        {
            shared->state = 1;
            shared->waitForGate(nullptr);
            return std::any(payload);
        });
    }
    QVERIFY(waitWithoutEvents([shared]() { return shared->state.load() == 1; }));

    runner.cancel();
    shared->isOpen = true;
    QVERIFY(waitWithoutEvents([&watch]() { return watch.expired(); }));
}

void OCRWorkspaceTest::taskSupersededOnlyNewestReports()
{
    PDFOCRTaskRunner runner(nullptr);
    QSignalSpy spy(&runner, &PDFOCRTaskRunner::finished);
    std::shared_ptr<OCRWorkspaceWorkShared> shared = std::make_shared<OCRWorkspaceWorkShared>(timeout());
    std::weak_ptr<int> watch;

    // The old work ignores its cancellation and returns late, AFTER the new work was delivered
    {
        std::shared_ptr<int> payload = std::make_shared<int>(1);
        watch = payload;
        runner.start([shared, payload](PDFOCRTaskControl*) -> std::any
        {
            shared->state = 1;
            shared->waitForGate(nullptr);
            shared->state = 2;
            return std::any(payload);
        });
    }
    QVERIFY(waitWithoutEvents([shared]() { return shared->state.load() == 1; }));

    QCOMPARE(runner.start([](PDFOCRTaskControl*) -> std::any { return std::any(QStringLiteral("new")); }), 2);
    QVERIFY(spy.wait(timeout()));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.front().front().toInt(), 2);
    QCOMPARE(*runner.getResultOf<QString>(), QStringLiteral("new"));

    // The old work returns; the worker drops its result where it would post it, so the events
    // after that are all it could have caused
    shared->isOpen = true;
    QVERIFY(waitWithoutEvents([&watch]() { return watch.expired(); }));
    QCOMPARE(shared->state.load(), 2);
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(*runner.getResultOf<QString>(), QStringLiteral("new"));
}

void OCRWorkspaceTest::taskFinishedAfterRunnerGone()
{
    // The owner is retired while its work runs: the destructor does not wait and the late result
    // is destroyed in the worker
    std::shared_ptr<OCRWorkspaceWorkShared> shared = std::make_shared<OCRWorkspaceWorkShared>(timeout());
    std::shared_ptr<int> payload = std::make_shared<int>(5);
    std::weak_ptr<int> watch = payload;

    {
        PDFOCRTaskRunner runner(nullptr);
        runner.start([shared, payload](PDFOCRTaskControl*) -> std::any
        {
            shared->state = 1;
            shared->waitForGate(nullptr);
            shared->state = 2;
            return std::any(payload);
        });
        payload.reset();
        QVERIFY(waitWithoutEvents([shared]() { return shared->state.load() == 1; }));
    }

    // The runner is gone and the work still runs: nothing waited for it
    QCOMPARE(shared->state.load(), 1);
    QVERIFY(!watch.expired());

    shared->isOpen = true;

    // The data of the work and its result die with the work, without the runner
    QVERIFY(waitWithoutEvents([&watch]() { return watch.expired(); }));
    QCOMPARE(shared->state.load(), 2);
}

void OCRWorkspaceTest::taskDocumentError()
{
    PDFOCRTaskRunner runner(nullptr);
    QSignalSpy spy(&runner, &PDFOCRTaskRunner::finished);

    runner.start([](PDFOCRTaskControl*) -> std::any
    {
        throw PDFException(QStringLiteral("the page is damaged"));
    });
    QVERIFY(spy.wait(timeout()));
    QCOMPARE(spy.count(), 1);
    QVERIFY(!runner.getResult().has_value());
    QCOMPARE(runner.getErrorText(), QStringLiteral("the page is damaged"));
}

void OCRWorkspaceTest::taskProgressValues()
{
    PDFOCRTaskRunner runner(nullptr);
    QSignalSpy spy(&runner, &PDFOCRTaskRunner::finished);
    std::shared_ptr<OCRWorkspaceWorkShared> shared = std::make_shared<OCRWorkspaceWorkShared>(timeout());

    QCOMPARE(runner.getDone(), qint64(0));
    QCOMPARE(runner.getTotal(), qint64(0));

    runner.start([shared](PDFOCRTaskControl* control) -> std::any
    {
        control->setTotal(10);
        control->setDone(3);
        control->addDone(4);
        shared->state = 1;
        shared->waitForGate(nullptr);
        return std::any();
    });
    QVERIFY(waitWithoutEvents([shared]() { return shared->state.load() == 1; }));

    // The owner reads the progress as values while the work runs
    QCOMPARE(runner.getTotal(), qint64(10));
    QCOMPARE(runner.getDone(), qint64(7));

    shared->isOpen = true;
    QVERIFY(spy.wait(timeout()));
    QCOMPARE(runner.getDone(), qint64(0));
}

// -------------------------------------------------------------------------
// The held revision
// -------------------------------------------------------------------------

void OCRWorkspaceTest::environmentOwnCaches()
{
    QVERIFY(!PDFOCRRevisionEnvironment::create(PDFOCRRevisionSettings()));

    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    const PDFOCRRevisionEnvironmentPointer first = createEnvironment(document);
    const PDFOCRRevisionEnvironmentPointer second = createEnvironment(document);
    QVERIFY(first);
    QVERIFY(second);

    QCOMPARE(first->getDocument(), document.data());
    QCOMPARE(first->getPageCount(), PDFInteger(3));
    QVERIFY(first->getFontCache());
    QVERIFY(first->getICCProfileCache());
    QVERIFY(first->getCMS());
    QVERIFY(first->getOptionalContentActivity());
    QVERIFY(first->getMeshQualitySettings());

    // Two environments of the same document share nothing but the document
    QVERIFY(first->getFontCache() != second->getFontCache());
    QVERIFY(first->getICCProfileCache() != second->getICCProfileCache());
    QVERIFY(first->getOptionalContentActivity() != second->getOptionalContentActivity());

    // The environment renders: a page analysis through its own preparer
    PDFOCRPagePreparer preparer = first->createPreparer();
    const PDFOCRPageAnalysis analysis = preparer.analyze(0, nullptr);
    QCOMPARE(analysis.contentClass, PDFOCRPageContentClass::Image);
}

void OCRWorkspaceTest::environmentOutlivesNewRevision()
{
    setHandler(true);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();

    PDFDocumentPointer documentA = createDocument({ 1, 2 });
    PDFOCRRevisionEnvironmentPointer environmentA = createEnvironment(documentA);
    const PDFFontCache* fontCacheA = environmentA->getFontCache();
    std::weak_ptr<const PDFOCRRevisionEnvironment> watchA = environmentA;
    QWeakPointer<PDFDocument> watchDocumentA = documentA;

    PDFOCRDocumentState state(nullptr);
    state.setRevision(environmentA, PDFOCRDocumentFacts());

    QObject interested;
    PDFOCRRuntimeRefusal refusal = PDFOCRRuntimeRefusal::StartFailed;
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environmentA, createDescription({ 0 }), &interested, &refusal);
    QVERIFY(job);
    QCOMPARE(refusal, PDFOCRRuntimeRefusal::None);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    // The tab gets a new version: the state takes a NEW environment, the tool drops the old one
    // and its document - while a worker of the old revision is in the middle of its page
    const PDFDocumentPointer documentB = createDocument({ 1, 2, 3 });
    const PDFOCRRevisionEnvironmentPointer environmentB = createEnvironment(documentB);
    runtime->releaseJob(job);
    state.setRevision(environmentB, PDFOCRDocumentFacts());
    environmentA.reset();
    documentA.reset();

    // The old environment is untouched and alive: the job holds it, with the very same caches
    QVERIFY(!watchA.expired());
    QVERIFY(!watchDocumentA.isNull());
    QVERIFY(job);
    QCOMPARE(job->getEnvironment()->getFontCache(), fontCacheA);
    QCOMPARE(job->getEnvironment()->getPageCount(), PDFInteger(2));
    QCOMPARE(state.getEnvironment()->getPageCount(), PDFInteger(3));
    QVERIFY(state.getEnvironment()->getFontCache() != fontCacheA);

    // The worker ends: the job and with it the environment of the old revision go, from the event loop
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QVERIFY(watchA.expired());
    QVERIFY(watchDocumentA.isNull());
    QCOMPARE(runtime->getJobCount(), 0);
}

void OCRWorkspaceTest::environmentFontCacheShrinks()
{
    // Eight pages, each with its own font in a hundred sizes: 800 realized fonts, far above the
    // limit of the cache
    PDFDocumentBuilder builder;
    for (int pageIndex = 0; pageIndex < 8; ++pageIndex)
    {
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        QByteArray content("BT\n");
        for (int word = 0; word < 100; ++word)
        {
            content += QByteArray("/F1 ") + QByteArray::number(6.0 + pageIndex * 100 + word * 0.01, 'f', 2) + QByteArray(" Tf 10 10 Td (word) Tj\n");
        }
        content += "ET\n";
        PDFDictionaryBuilder contentDictionary;
        contentDictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(content.size()));
        const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(content))));

        PDFDictionaryBuilder fontDictionary;
        fontDictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("Font"));
        fontDictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Type1"));
        fontDictionary.addEntry(PDFInplaceOrMemoryString("BaseFont"), PDFObject::createName("Helvetica"));
        const PDFObjectReference font = builder.addObject(PDFObject::createDictionary(std::move(fontDictionary)));

        PDFDictionaryBuilder fonts;
        fonts.addEntry(PDFInplaceOrMemoryString("F1"), PDFObject::createReference(font));
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("Font"), PDFObject::createDictionary(std::move(fonts)));
        PDFDictionaryBuilder pageUpdate;
        pageUpdate.addEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
        pageUpdate.addEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
        builder.mergeTo(page, PDFObject::createDictionary(std::move(pageUpdate)));
    }
    const PDFDocumentPointer document(new PDFDocument(builder.build()));
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(document);
    const PDFOCRPagePreparer preparer = environment->createPreparer();

    // A work keeps every font while its guard lives ...
    {
        PDFOCRFontCacheGuard guard(environment.get());
        preparer.analyze(0, nullptr);
        preparer.analyze(1, nullptr);
        QVERIFY2(environment->getFontCache()->getRealizedFontCount() > DEFAULT_REALIZED_FONT_CACHE_LIMIT, qPrintable(QString::number(environment->getFontCache()->getRealizedFontCount())));
    }

    // ... and the cache shrinks to its limit when the last guard goes: a work per page keeps the
    // cache bounded however many pages the environment serves
    QVERIFY2(environment->getFontCache()->getRealizedFontCount() <= DEFAULT_REALIZED_FONT_CACHE_LIMIT, qPrintable(QString::number(environment->getFontCache()->getRealizedFontCount())));
    for (PDFInteger pageIndex = 0; pageIndex < 8; ++pageIndex)
    {
        PDFOCRFontCacheGuard guard(environment.get());
        preparer.analyze(pageIndex, nullptr);
    }
    QVERIFY2(environment->getFontCache()->getRealizedFontCount() <= DEFAULT_REALIZED_FONT_CACHE_LIMIT, qPrintable(QString::number(environment->getFontCache()->getRealizedFontCount())));

    // Two guards: the first one going does not let the cache shrink under the second
    {
        PDFOCRFontCacheGuard second(environment.get());
        {
            PDFOCRFontCacheGuard first(environment.get());
            preparer.analyze(2, nullptr);
            preparer.analyze(3, nullptr);
        }
        QVERIFY(environment->getFontCache()->getRealizedFontCount() > DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    }
    QVERIFY(environment->getFontCache()->getRealizedFontCount() <= DEFAULT_REALIZED_FONT_CACHE_LIMIT);
}

void OCRWorkspaceTest::environmentDiesInWorker()
{
    // The rule of the header: the last reference of an environment may be dropped in a worker -
    // its optional content activity (a QObject of this thread) dies there, without an event
    std::shared_ptr<OCRWorkspaceWorkShared> shared = std::make_shared<OCRWorkspaceWorkShared>(timeout());
    std::shared_ptr<std::atomic<Qt::HANDLE>> destroyedIn = std::make_shared<std::atomic<Qt::HANDLE>>(nullptr);
    std::weak_ptr<const PDFOCRRevisionEnvironment> watch;
    PDFOCRTaskRunner runner(nullptr);
    {
        PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1 }));
        watch = environment;
        QObject::connect(environment->getOptionalContentActivity(), &QObject::destroyed, [destroyedIn]() { destroyedIn->store(QThread::currentThreadId()); });
        runner.start([shared, environment](PDFOCRTaskControl*) -> std::any
        {
            shared->state = 1;
            shared->waitForGate(nullptr);
            return std::any(environment->getPageCount());
        });
    }
    QVERIFY(waitWithoutEvents([shared]() { return shared->state.load() == 1; }));
    QVERIFY(!watch.expired());

    // The owner of the work goes; the work holds the only reference and drops it in its thread
    runner.cancel();
    shared->isOpen = true;
    // (the weak pointer expires when the count drops, before the destructor has run: the end of
    // the destructor is waited for by its signal)
    QVERIFY(waitWithoutEvents([&watch]() { return watch.expired(); }));
    QVERIFY(waitWithoutEvents([destroyedIn]() { return destroyedIn->load() != nullptr; }));
    QVERIFY(destroyedIn->load() != QThread::currentThreadId());
    QCoreApplication::processEvents();
}

// -------------------------------------------------------------------------
// The runtime
// -------------------------------------------------------------------------

void OCRWorkspaceTest::runtimeShutdownFromPageFinished()
{
    // A slot of the first page shuts the runtime down (the application closes from it): the
    // workers are joined, the job - the sender of the running emission - goes from the event loop,
    // nothing more is told
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1, 2, 3 }));
    QObject interested;
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ 0, 1, 2 }), &interested, nullptr);
    QVERIFY(job);
    QSignalSpy finishedSpy(job, &PDFOCRRuntimeJob::finished);

    int pages = 0;
    bool isJobAliveAfterShutdown = false;
    connect(job, &PDFOCRRuntimeJob::pageFinished, &interested, [&](const PDFOCRPageResult&)
    {
        ++pages;
        if (pages == 1)
        {
            runtime->shutdown();
            isJobAliveAfterShutdown = !job.isNull();
            QCOMPARE(runtime->getJobCount(), 0);
            if (job)
            {
                QCOMPARE(job->getProgress().totalPages, 0);
                QVERIFY(!job->isRunning());
            }
        }
    });

    QTRY_VERIFY_WITH_TIMEOUT(pages >= 1, timeout());
    QVERIFY(isJobAliveAfterShutdown);
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(pages, 1);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
}

void OCRWorkspaceTest::runtimeShutdownFromCountChanged()
{
    // A slot of the count shuts the runtime down when the job has ended: the job tells nothing after
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1 }));
    QObject interested;
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ 0 }), &interested, nullptr);
    QVERIFY(job);
    QSignalSpy pageSpy(job, &PDFOCRRuntimeJob::pageFinished);
    QSignalSpy finishedSpy(job, &PDFOCRRuntimeJob::finished);
    connect(runtime.get(), &PDFOCRRuntime::activeRecognitionCountChanged, &interested, [&runtime]()
    {
        if (runtime->getActiveRecognitionCount() == 0)
        {
            runtime->shutdown();
        }
    });

    QTRY_VERIFY_WITH_TIMEOUT(runtime->isShutDown(), timeout());
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(pageSpy.count(), 1);
    QCOMPARE(finishedSpy.count(), 0);
}

void OCRWorkspaceTest::runtimeJobDeliversResults()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    QSignalSpy countSpy(runtime.get(), &PDFOCRRuntime::activeRecognitionCountChanged);
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1, 2, 3 }));

    QObject interested;
    Qt::HANDLE slotThread = nullptr;
    std::vector<PDFInteger> pages;
    QStringList order;
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ 0, 1, 2 }), &interested, nullptr);
    QVERIFY(job);
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);
    QCOMPARE(runtime->getJobCount(), 1);
    QVERIFY(job->isRunning());

    std::optional<PDFOCRJobSummary> summary;
    connect(job, &PDFOCRRuntimeJob::pageFinished, &interested, [&](const PDFOCRPageResult& result)
    {
        slotThread = QThread::currentThreadId();
        pages.push_back(result.pageIndex);
        order << QStringLiteral("page");
    });
    connect(job, &PDFOCRRuntimeJob::finished, &interested, [&](const PDFOCRJobSummary& jobSummary)
    {
        summary = jobSummary;
        order << QStringLiteral("finished");

        // The count is back at zero BEFORE the last signal: its slot may start the next job
        QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    });

    QTRY_VERIFY_WITH_TIMEOUT(summary.has_value(), timeout());
    QCOMPARE(summary->totalPages, 3);
    QCOMPARE(summary->donePages, 3);
    QCOMPARE(pages, std::vector<PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(order, QStringList({ QStringLiteral("page"), QStringLiteral("page"), QStringLiteral("page"), QStringLiteral("finished") }));

    // Every slot ran in the thread of the runtime, never in a worker
    QCOMPARE(slotThread, QThread::currentThreadId());

    // The job is deleted from the event loop after its last signal
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(runtime->getJobCount(), 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QVERIFY(runtime->isModelManagementAllowed());

    // One change up, one change down
    QCOMPARE(countSpy.count(), 2);
}

void OCRWorkspaceTest::runtimeJobReleasedDuringPage()
{
    // The worker leaves its page only by the gate: what holds after the release is asserted while
    // it is certainly inside
    setHandler(true, false);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1, 2, 3 }));

    QObject interested;
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ 0, 1, 2 }), &interested, nullptr);
    QVERIFY(job);
    QSignalSpy pageSpy(job, &PDFOCRRuntimeJob::pageFinished);
    QSignalSpy finishedSpy(job, &PDFOCRRuntimeJob::finished);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    // The page of the tool is retired in the middle of a page of the engine: the call returns
    // while the worker is still inside of the recognition - nothing was joined
    runtime->releaseJob(job);
    QCOMPARE(m_left.load(), 0);
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QVERIFY(job->isRunning());

    // Until the last worker has ended the recognition counts: the models stay protected
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);
    QVERIFY(!runtime->isModelManagementAllowed());

    // A second release and a release of nothing are ignored
    runtime->releaseJob(job);
    runtime->releaseJob(nullptr);
    QCOMPARE(runtime->getJobCount(), 1);

    // The worker ends its page, the job goes from the event loop; the pages not started are
    // never recognized
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(m_entered.load(), 1);
    QCOMPARE(m_left.load(), 1);
    QCOMPARE(runtime->getJobCount(), 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);

    // A released job tells nobody anything any more
    QCOMPARE(pageSpy.count(), 0);
    QCOMPARE(finishedSpy.count(), 0);
}

void OCRWorkspaceTest::runtimeInterestedDestroyedDuringPage()
{
    setHandler(true, false);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1, 2 }));

    std::unique_ptr<QObject> interested = std::make_unique<QObject>();
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ 0, 1 }), interested.get(), nullptr);
    QVERIFY(job);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    // The object the job works for is destroyed without a call: the job is released the same way
    interested.reset();
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QCOMPARE(m_left.load(), 0);

    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(m_entered.load(), 1);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
}

void OCRWorkspaceTest::runtimeJobsOfAnObjectReleased()
{
    // The retire hook of a tool: every job started for its object is released at once, the jobs
    // of another object go on. Each worker leaves its page only by its own gate.
    setHandler(true, false);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1, 2 }));

    QObject retiredTool;
    QObject otherTool;
    PDFOCRJobDescription otherDescription = createDescription({ 1 });
    otherDescription.configuration.userWords = { QLatin1String(SECOND_GATE_WORD) };
    otherDescription.pages.front().configuration = otherDescription.configuration;
    QPointer<PDFOCRRuntimeJob> retiredJob = runtime->startJob(environment, createDescription({ 0 }), &retiredTool, nullptr);
    QPointer<PDFOCRRuntimeJob> otherJob = runtime->startJob(environment, otherDescription, &otherTool, nullptr);
    QVERIFY(retiredJob);
    QVERIFY(otherJob);
    QSignalSpy retiredSpy(retiredJob, &PDFOCRRuntimeJob::finished);
    QSignalSpy otherSpy(otherJob, &PDFOCRRuntimeJob::finished);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 2, timeout());

    // One job was started for the object; the call returns while both workers are in the engine
    QCOMPARE(runtime->releaseJobsOf(&retiredTool), 1);
    QCOMPARE(m_left.load(), 0);
    QVERIFY(retiredJob && retiredJob->isReleased());
    QVERIFY(otherJob && !otherJob->isReleased());

    // Nothing more to release for it, and nothing for no object
    QCOMPARE(runtime->releaseJobsOf(&retiredTool), 0);
    QCOMPARE(runtime->releaseJobsOf(nullptr), 0);

    // The released job ends its page and goes; the other one is still in its page
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(retiredJob.isNull(), timeout());
    QVERIFY(otherJob);
    QVERIFY(otherJob->isRunning());
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);
    QCOMPARE(retiredSpy.count(), 0);

    // The other job ends by itself and tells its object
    m_isSecondGateOpen = true;
    QTRY_COMPARE_WITH_TIMEOUT(otherSpy.count(), 1, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
}

void OCRWorkspaceTest::runtimeShutdownJoins()
{
    setHandler(true);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    QSignalSpy countSpy(runtime.get(), &PDFOCRRuntime::activeRecognitionCountChanged);
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1, 2, 3 }));

    QObject interested;
    QPointer<PDFOCRRuntimeJob> first = runtime->startJob(environment, createDescription({ 0, 1 }), &interested, nullptr);
    QPointer<PDFOCRRuntimeJob> second = runtime->startJob(environment, createDescription({ 2 }), &interested, nullptr);
    QVERIFY(first);
    QVERIFY(second);
    QSignalSpy finishedSpy(first, &PDFOCRRuntimeJob::finished);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 2, timeout());
    QCOMPARE(runtime->getActiveRecognitionCount(), 2);
    const int changesBefore = countSpy.count();

    // The application closes while two jobs are inside of the engine: shutdown stops them and
    // JOINS - when it returns, every recognition that had started has returned and no worker is left
    runtime->shutdown();
    QCOMPARE(m_left.load(), 2);
    QCOMPARE(m_entered.load(), 2);
    QVERIFY(first.isNull());
    QVERIFY(second.isNull());
    QCOMPARE(runtime->getJobCount(), 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QVERIFY(runtime->isShutDown());

    // It emits nothing, then and later: every worker has ended (joined), so whatever they could
    // have posted is in the queue now
    QCoreApplication::processEvents();
    QCOMPARE(countSpy.count(), changesBefore);
    QCOMPARE(finishedSpy.count(), 0);

    // Nothing starts any more
    PDFOCRRuntimeRefusal refusal = PDFOCRRuntimeRefusal::None;
    QVERIFY(!runtime->startJob(environment, createDescription({ 0 }), &interested, &refusal));
    QCOMPARE(refusal, PDFOCRRuntimeRefusal::ShutDown);
    QVERIFY(!runtime->isModelManagementAllowed());
    QCOMPARE(runtime->setModelDirectories(QString(), QString()), PDFOCRRuntimeRefusal::ShutDown);

    // A second shutdown and the destructor are nothing
    runtime->shutdown();
}

void OCRWorkspaceTest::runtimeLeases()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    QSignalSpy countSpy(runtime.get(), &PDFOCRRuntime::activeRecognitionCountChanged);
    QObject first;
    std::unique_ptr<QObject> second = std::make_unique<QObject>();

    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    runtime->acquireRecognitionLease(&first);
    runtime->acquireRecognitionLease(&first);
    runtime->acquireRecognitionLease(second.get());
    QCOMPARE(runtime->getActiveRecognitionCount(), 3);
    QCOMPARE(countSpy.count(), 3);

    runtime->releaseRecognitionLease(&first);
    QCOMPARE(runtime->getActiveRecognitionCount(), 2);

    // A holder, which is destroyed, gives back all it holds
    second.reset();
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);

    runtime->releaseRecognitionLease(&first);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);

    // A release without a lease does not go below zero
    runtime->releaseRecognitionLease(&first);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QCOMPARE(countSpy.count(), 6);
}

void OCRWorkspaceTest::runtimeModelManagementRefused()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const QString userDirectory = m_temporaryDirectory.filePath(QStringLiteral("other-user"));
    const QString builtInDirectory = m_temporaryDirectory.filePath(QStringLiteral("other-built-in"));
    const QString oldUserDirectory = runtime->getModelManager()->getEngineUserDirectory(QStringLiteral("tesseract"));

    QObject holder;
    runtime->acquireRecognitionLease(&holder);
    QVERIFY(!runtime->isModelManagementAllowed());

    // While a recognition is prepared or runs: no removal and no change of the folders
    const PDFOCRError error = runtime->removeUserModel(QStringLiteral("tesseract/fast/ces"));
    QCOMPARE(error.code, PDFOCRErrorCode::InvalidConfiguration);
    QCOMPARE(error.message, PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::RecognitionActive));
    QVERIFY(!error.message.isEmpty());

    QCOMPARE(runtime->setModelDirectories(userDirectory, builtInDirectory), PDFOCRRuntimeRefusal::RecognitionActive);
    QCOMPARE(runtime->getModelManager()->getEngineUserDirectory(QStringLiteral("tesseract")), oldUserDirectory);
    QVERIFY(!runtime->isModelRefreshRunning());

    // Afterwards both are allowed again (the removal then fails for its own reason: no such model)
    runtime->releaseRecognitionLease(&holder);
    QVERIFY(runtime->isModelManagementAllowed());
    QCOMPARE(runtime->setModelDirectories(userDirectory, builtInDirectory), PDFOCRRuntimeRefusal::None);
    QVERIFY(runtime->getModelManager()->getEngineUserDirectory(QStringLiteral("tesseract")) != oldUserDirectory);
    QVERIFY(runtime->removeUserModel(QStringLiteral("tesseract/fast/ces")).message != PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::RecognitionActive));

    // Every refusal has its own text, none has the text of "no refusal"
    QVERIFY(PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::None).isEmpty());
    QSet<QString> texts;
    for (const PDFOCRRuntimeRefusal refusal : { PDFOCRRuntimeRefusal::ShutDown, PDFOCRRuntimeRefusal::NoEnvironment, PDFOCRRuntimeRefusal::StartFailed, PDFOCRRuntimeRefusal::RecognitionActive, PDFOCRRuntimeRefusal::InvalidConfiguration })
    {
        QVERIFY(!PDFOCRRuntime::getRefusalText(refusal).isEmpty());
        texts.insert(PDFOCRRuntime::getRefusalText(refusal));
    }
    QCOMPARE(texts.size(), 5);
}

void OCRWorkspaceTest::runtimeModelRefresh()
{
    // The refresh started by setting the folders is superseded by the one of the row
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(false);
    QSignalSpy spy(runtime.get(), &PDFOCRRuntime::modelsRefreshed);

    QVERIFY(!runtime->isModelListReady());
    QVERIFY(runtime->getModelManager()->getModels().empty());

    runtime->refreshModels();
    QVERIFY(runtime->isModelRefreshRunning());

    // Nothing is known before the scan comes back: the call did not scan in this thread
    QVERIFY(!runtime->isModelListReady());
    QVERIFY(runtime->getModelManager()->getModels().empty());

    QVERIFY(spy.wait(timeout()));
    QCOMPARE(spy.count(), 1);
    QVERIFY(runtime->isModelListReady());
    QVERIFY(!runtime->isModelRefreshRunning());

    // The first scan brought the bundled catalog: its models are known (none is installed in the
    // empty folders of the test)
    const std::vector<PDFOCRModelInfo> models = runtime->getModelManager()->getModels();
    QVERIFY(!models.empty());
    QVERIFY(!runtime->getModelManager()->isLanguageUsable(QStringLiteral("tesseract"), QStringLiteral("eng"), PDFOCRModelProfile::Fast));

    // A refresh superseded by the next one reports once (the superseded work never posts its
    // result - taskSupersededOnlyNewestReports - so the events after the report change nothing)
    runtime->refreshModels();
    runtime->refreshModels();
    QVERIFY(spy.wait(timeout()));
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 2);
}

void OCRWorkspaceTest::runtimeLanguageManager()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    PDFOCRLanguageManagerRequest request;
    request.engineId = QStringLiteral("tesseract");
    request.modelIds = { QStringLiteral("ces") };

    // Without an opener the caller learns that there is none (and hides its control)
    QVERIFY(!runtime->hasLanguageManager());
    QVERIFY(!runtime->openLanguageManager(request));

    OCRWorkspaceOpener opener;
    runtime->setLanguageManagerOpener(&opener);
    QVERIFY(runtime->hasLanguageManager());
    QVERIFY(runtime->openLanguageManager(request));
    QCOMPARE(opener.requests.size(), size_t(1));
    QCOMPARE(opener.requests.front().modelIds, QStringList({ QStringLiteral("ces") }));

    runtime->shutdown();
    QVERIFY(!runtime->hasLanguageManager());
    QVERIFY(!runtime->openLanguageManager(request));
    QCOMPARE(opener.requests.size(), size_t(1));
}

void OCRWorkspaceTest::runtimeStartRefusals()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1 }));
    QObject interested;

    PDFOCRRuntimeRefusal refusal = PDFOCRRuntimeRefusal::None;
    QVERIFY(!runtime->startJob(nullptr, createDescription({ 0 }), &interested, &refusal));
    QCOMPARE(refusal, PDFOCRRuntimeRefusal::NoEnvironment);

    // A configuration, which fails its bounds - of the job or of one of its pages - starts
    // nothing (the job controller does not check it)
    PDFOCRJobDescription invalidJob = createDescription({ 0 });
    invalidJob.configuration.languages.clear();
    QVERIFY(!runtime->startJob(environment, invalidJob, &interested, &refusal));
    QCOMPARE(refusal, PDFOCRRuntimeRefusal::InvalidConfiguration);
    PDFOCRJobDescription invalidPage = createDescription({ 0 });
    invalidPage.pages.front().configuration.languages = { QStringLiteral("../x") };
    refusal = PDFOCRRuntimeRefusal::None;
    QVERIFY(!runtime->startJob(environment, invalidPage, &interested, &refusal));
    QCOMPARE(refusal, PDFOCRRuntimeRefusal::InvalidConfiguration);
    QVERIFY(!PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::InvalidConfiguration).isEmpty());
    QCOMPARE(m_entered.load(), 0);

    QCOMPARE(runtime->getJobCount(), 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);

    // A job without a page is a job: it ends at once with an empty summary and leaves nothing
    refusal = PDFOCRRuntimeRefusal::NoEnvironment;
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ }), &interested, &refusal);
    QVERIFY(job);
    QCOMPARE(refusal, PDFOCRRuntimeRefusal::None);
    std::optional<PDFOCRJobSummary> summary;
    connect(job, &PDFOCRRuntimeJob::finished, &interested, [&summary](const PDFOCRJobSummary& jobSummary) { summary = jobSummary; });
    QTRY_VERIFY_WITH_TIMEOUT(summary.has_value(), timeout());
    QCOMPARE(summary->totalPages, 0);
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QCOMPARE(m_entered.load(), 0);
}

void OCRWorkspaceTest::runtimeLeaseOutlivesCanceledPreparation()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);

    // A preparation: the work captures the lease and the resolution task (copies only); it waits
    // on the gate of the row
    std::shared_ptr<std::atomic<bool>> gate = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<std::atomic<bool>> isEntered = std::make_shared<std::atomic<bool>>(false);
    std::weak_ptr<PDFOCRRecognitionLease> watch;
    {
        std::unique_ptr<QObject> owner = std::make_unique<QObject>();
        PDFOCRTaskRunner* runner = new PDFOCRTaskRunner(owner.get());
        PDFOCRRecognitionLeasePointer lease = runtime->createRecognitionLease();
        QVERIFY(lease);
        watch = lease;
        QCOMPARE(runtime->getActiveRecognitionCount(), 1);

        const PDFOCRModelManager::ResolveTask task = runtime->getModelManager()->createResolveTask(QStringLiteral("tesseract"), { QStringLiteral("eng") }, PDFOCRModelProfile::Fast);
        const int limit = timeout();
        runner->start([lease, gate, isEntered, task, limit](PDFOCRTaskControl*) -> std::any
        {
            isEntered->store(true);
            QElapsedTimer timer;
            timer.start();
            while (!gate->load() && timer.elapsed() < limit)
            {
                QThread::msleep(1);
            }
            return std::any(task());
        });
        lease.reset();

        QElapsedTimer timer;
        timer.start();
        while (!isEntered->load() && timer.elapsed() < timeout())
        {
            QThread::msleep(1);
        }
        QVERIFY(isEntered->load());

        // The owner goes (its runner cancels the work, which still runs)
        owner.reset();
    }

    // The lease lasts as long as the work: no model management, also after the events ran
    QCoreApplication::processEvents();
    QVERIFY(!watch.expired());
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);
    QVERIFY(!runtime->isModelManagementAllowed());
    QCOMPARE(runtime->setModelDirectories(m_temporaryDirectory.filePath(QStringLiteral("lease-user")), m_temporaryDirectory.filePath(QStringLiteral("lease-built-in"))), PDFOCRRuntimeRefusal::RecognitionActive);

    // The work ends: its captured data die in the worker, the release comes by the event loop
    gate->store(true);
    QElapsedTimer timer;
    timer.start();
    while (!watch.expired() && timer.elapsed() < timeout())
    {
        QThread::msleep(1);
    }
    QVERIFY(watch.expired());
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getActiveRecognitionCount(), 0, timeout());
    QVERIFY(runtime->isModelManagementAllowed());
}

void OCRWorkspaceTest::runtimeLeaseAfterShutdown()
{
    // A lease of a work, which still runs after the runtime was shut down, posts nothing to it
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    OCRWorkspaceEventCounter metaCalls(QEvent::MetaCall);
    runtime->installEventFilter(&metaCalls);

    std::shared_ptr<std::atomic<bool>> gate = std::make_shared<std::atomic<bool>>(false);
    std::weak_ptr<PDFOCRRecognitionLease> watch;
    PDFOCRTaskRunner runner(nullptr);
    {
        PDFOCRRecognitionLeasePointer lease = runtime->createRecognitionLease();
        watch = lease;
        const int limit = timeout();
        runner.start([lease, gate, limit](PDFOCRTaskControl*) -> std::any
        {
            QElapsedTimer timer;
            timer.start();
            while (!gate->load() && timer.elapsed() < limit)
            {
                QThread::msleep(1);
            }
            return std::any();
        });
    }
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);

    runtime->shutdown();
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QVERIFY(!runtime->createRecognitionLease());

    gate->store(true);
    QElapsedTimer timer;
    timer.start();
    while (!watch.expired() && timer.elapsed() < timeout())
    {
        QThread::msleep(1);
    }
    QVERIFY(watch.expired());
    QCoreApplication::processEvents();
    QCOMPARE(metaCalls.count, 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    runtime->removeEventFilter(&metaCalls);

    // The runtime may be deleted while a work still holds a lease: nothing of it is touched
    std::shared_ptr<std::atomic<bool>> secondGate = std::make_shared<std::atomic<bool>>(false);
    std::unique_ptr<PDFOCRRuntime> secondRuntime = createRuntime();
    std::weak_ptr<PDFOCRRecognitionLease> secondWatch;
    {
        PDFOCRRecognitionLeasePointer lease = secondRuntime->createRecognitionLease();
        secondWatch = lease;
        const int limit = timeout();
        runner.start([lease, secondGate, limit](PDFOCRTaskControl*) -> std::any
        {
            QElapsedTimer timer;
            timer.start();
            while (!secondGate->load() && timer.elapsed() < limit)
            {
                QThread::msleep(1);
            }
            return std::any();
        });
    }
    secondRuntime.reset();
    secondGate->store(true);
    timer.restart();
    while (!secondWatch.expired() && timer.elapsed() < timeout())
    {
        QThread::msleep(1);
    }
    QVERIFY(secondWatch.expired());
    QCoreApplication::processEvents();
}

void OCRWorkspaceTest::runtimeModelFlagsBeforeSlots()
{
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime(false);
    QSignalSpy spy(runtime.get(), &PDFOCRRuntime::modelsRefreshed);

    // A slot of the change of the list sees the list ready
    std::optional<bool> isReadyInSlot;
    bool changeDirectories = false;
    QObject context;
    connect(runtime->getModelManager(), &PDFOCRModelManager::modelsChanged, &context, [&]()
    {
        isReadyInSlot = runtime->isModelListReady();
        if (changeDirectories)
        {
            changeDirectories = false;
            runtime->setModelDirectories(m_temporaryDirectory.filePath(QStringLiteral("flags-user")), m_temporaryDirectory.filePath(QStringLiteral("flags-built-in")));
        }
    });
    QVERIFY(spy.wait(timeout()));
    QCOMPARE(isReadyInSlot, std::optional<bool>(true));
    QVERIFY(runtime->isModelListReady());

    // A slot, which changes the folders, leaves the list not ready while the refresh of the new
    // folders runs - the refresh it came from does not overwrite that
    changeDirectories = true;
    runtime->refreshModels();
    QVERIFY(spy.wait(timeout()));
    QVERIFY(!changeDirectories);
    QVERIFY(!runtime->isModelListReady());
    QVERIFY(runtime->isModelRefreshRunning());
    QVERIFY(spy.wait(timeout()));
    QVERIFY(runtime->isModelListReady());
}

void OCRWorkspaceTest::resolveTaskWithoutManager()
{
    // The task of a resolution works on its copies of the list of the models: it runs after the
    // manager is gone. Folders of the row: one built-in model of the profile Fast (the scan takes
    // any file <language>.traineddata of <built-in>/tesseract/fast/tessdata), no other.
    const QString userDirectory = m_temporaryDirectory.filePath(QStringLiteral("resolve-task-user"));
    const QString builtInDirectory = m_temporaryDirectory.filePath(QStringLiteral("resolve-task-built-in"));
    QVERIFY(QDir().mkpath(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata")));
    QFile model(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/ces.traineddata"));
    QVERIFY(model.open(QFile::WriteOnly));
    QVERIFY(model.write(QByteArrayLiteral("model of the row")) > 0);
    model.close();

    PDFOCRModelManager::ResolveTask installed;
    PDFOCRModelManager::ResolveTask missing;
    {
        std::unique_ptr<PDFOCRRuntime> runtime = std::make_unique<PDFOCRRuntime>(nullptr);
        QSignalSpy spy(runtime.get(), &PDFOCRRuntime::modelsRefreshed);
        QCOMPARE(runtime->setModelDirectories(userDirectory, builtInDirectory), PDFOCRRuntimeRefusal::None);
        QVERIFY(spy.wait(timeout()));
        QVERIFY(runtime->getModelManager()->getModel(QStringLiteral("tesseract/fast/ces")).has_value());
        installed = runtime->getModelManager()->createResolveTask(QStringLiteral("tesseract"), { QStringLiteral("ces") }, PDFOCRModelProfile::Fast);
        missing = runtime->getModelManager()->createResolveTask(QStringLiteral("tesseract"), { QStringLiteral("deu") }, PDFOCRModelProfile::Fast);
    }

    // The installed model resolves from the copy: the set of the language in the user folder
    const PDFOCRModelManager::ResolveData data = installed();
    QVERIFY2(data.set.isValid(), qPrintable(data.error.message));
    QCOMPARE(data.set.languages, QStringList({ QStringLiteral("ces") }));
    QVERIFY(QFile::exists(data.set.dataPath + QStringLiteral("/ces.traineddata")));
    QVERIFY(QDir(data.set.dataPath).absolutePath().startsWith(QDir(userDirectory).absolutePath()));

    // A model, which is not installed, is reported by its name
    const PDFOCRModelManager::ResolveData missingData = missing();
    QVERIFY(!missingData.set.isValid());
    QCOMPARE(missingData.error.code, PDFOCRErrorCode::MissingModel);
    QVERIFY2(missingData.error.message.contains(QStringLiteral("'deu'")), qPrintable(missingData.error.message));

    // No language: refused without a look at the folders
    PDFOCRModelManager manager(nullptr);
    manager.setUserDirectory(m_temporaryDirectory.filePath(QStringLiteral("resolve-user")));
    manager.setBuiltInDirectory(m_temporaryDirectory.filePath(QStringLiteral("resolve-built-in")));
    const PDFOCRModelManager::ResolveData none = manager.createResolveTask(QStringLiteral("tesseract"), { }, PDFOCRModelProfile::Fast)();
    QCOMPARE(none.error.code, PDFOCRErrorCode::InvalidConfiguration);
}

void OCRWorkspaceTest::controllerProgressValues()
{
    // The worker leaves its page only by the gate: "stopping" is asserted while it is inside
    setHandler(true, false);
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();
    const PDFOCRRevisionEnvironmentPointer environment = createEnvironment(createDocument({ 1, 2 }));

    QObject interested;
    QPointer<PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ 0, 1 }), &interested, nullptr);
    QVERIFY(job);
    std::optional<PDFOCRJobSummary> summary;
    std::optional<PDFOCRJobController::Progress> lastProgress;
    connect(job, &PDFOCRRuntimeJob::finished, &interested, [&](const PDFOCRJobSummary& jobSummary)
    {
        summary = jobSummary;
        lastProgress = job->getProgress();
    });
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    // The progress is a value the owner reads: one worker is inside of the first page
    PDFOCRJobController::Progress progress = job->getProgress();
    QVERIFY(progress.isRunning);
    QVERIFY(!progress.isStopping);
    QCOMPARE(progress.totalPages, 2);
    QCOMPARE(progress.finishedPages, 0);
    QCOMPARE(progress.failedPages, 0);
    QCOMPARE(progress.activePages.size(), size_t(1));
    QCOMPARE(progress.activePages.front().first, PDFInteger(0));
    // A percent, or -1 while the engine has not reported one
    QVERIFY(progress.activePages.front().second >= -1 && progress.activePages.front().second <= 100);
    QVERIFY(job->isPagePending(0));
    QVERIFY(job->isPagePending(1));

    job->stop();
    QVERIFY(job->getProgress().isStopping);
    m_isGateOpen = true;

    QTRY_VERIFY_WITH_TIMEOUT(summary.has_value(), timeout());
    QVERIFY(summary->canceled);

    // At the last signal no page is in work any more
    QVERIFY(lastProgress.has_value());
    QVERIFY(!lastProgress->isRunning);
    QVERIFY(lastProgress->activePages.empty());
}

// -------------------------------------------------------------------------
// The state of a document
// -------------------------------------------------------------------------

void OCRWorkspaceTest::stateNewRevision()
{
    const PDFDocumentPointer documentA = createDocument({ 1, 2, 3, 4 });
    const PDFDocumentPointer documentB = createDocument({ 1, 20, 3 });     // Page 1 changed, page 3 removed
    std::vector<QByteArray> fingerprintsA;
    std::vector<QByteArray> fingerprintsB;
    for (PDFInteger i = 0; i < 4; ++i)
    {
        fingerprintsA.push_back(PDFOCRPagePreparer::computePageFingerprint(documentA.data(), i));
    }
    for (PDFInteger i = 0; i < 3; ++i)
    {
        fingerprintsB.push_back(PDFOCRPagePreparer::computePageFingerprint(documentB.data(), i));
    }
    QCOMPARE(fingerprintsA[0], fingerprintsB[0]);
    QVERIFY(fingerprintsA[1] != fingerprintsB[1]);

    PDFOCRDocumentState state(nullptr);
    QSignalSpy revisionSpy(&state, &PDFOCRDocumentState::revisionChanged);
    QCOMPARE(state.getRevision(), quint64(0));
    QVERIFY(!state.getEnvironment());

    // No environment: refused, nothing changes
    QCOMPARE(state.setRevision(nullptr, PDFOCRDocumentFacts()).revision, quint64(0));
    QCOMPARE(state.getRevision(), quint64(0));
    QCOMPARE(revisionSpy.count(), 0);

    PDFOCRRevisionChange change = state.setRevision(createEnvironment(documentA), PDFOCRDocumentFacts());
    QCOMPARE(change.revision, quint64(1));
    QVERIFY(change.pendingPages.empty());
    QCOMPARE(state.getPageCount(), PDFInteger(4));
    QCOMPARE(state.getPhase(), PDFOCRPhase::Setup);

    for (PDFInteger i = 0; i < 4; ++i)
    {
        QVERIFY(state.setPageFingerprint(1, i, fingerprintsA[size_t(i)]));
        QVERIFY(state.setPageAnalysis(1, i, PDFOCRPageAnalysis()));
    }
    QVERIFY(state.setDocumentFingerprint(1, QByteArrayLiteral("document A")));
    for (const PDFInteger pageIndex : { 0, 1, 3 })
    {
        QVERIFY(state.setPageResult(1, createResult(pageIndex, fingerprintsA[size_t(pageIndex)])));
    }
    QCOMPARE(state.getPhase(), PDFOCRPhase::Result);
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1, 3 }));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);

    // The tab gets a new version of the document
    QSignalSpy pagesSpy(&state, &PDFOCRDocumentState::pagesChanged);
    change = state.setRevision(createEnvironment(documentB), PDFOCRDocumentFacts());
    QCOMPARE(change.revision, quint64(2));
    QCOMPARE(change.pendingPages, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(change.droppedPages, std::vector<PDFInteger>({ 3 }));
    QCOMPARE(revisionSpy.count(), 2);
    QCOMPARE(pagesSpy.count(), 1);
    QCOMPARE(state.getPageCount(), PDFInteger(3));

    // Nothing computed for the old revision is left
    QVERIFY(state.getPageFingerprint(0).isEmpty());
    QVERIFY(!state.getPageAnalysis(0));
    QVERIFY(state.getDocumentFingerprint().isEmpty());
    QVERIFY(state.getPageFingerprints().empty());

    // The result of the page that is gone is gone; the others wait for their fingerprints and
    // are still results (the phase stays Result)
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1 }));
    QVERIFY(!state.getSession()->getPage(3) || !state.getSession()->getPage(3)->hasResult());
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Pending);
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Pending);
    QCOMPARE(state.getResultMatch(2), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Result);

    // The page pass delivers the fingerprints of the new revision: the same content keeps the
    // result as it was, another content makes it outdated and for review and export only
    QVERIFY(state.setPageFingerprint(2, 0, fingerprintsB[0]));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getSession()->getPage(0)->state, PDFOCRPageState::Done);
    QVERIFY(!state.getSession()->getPage(0)->reviewOnly);

    QVERIFY(state.setPageFingerprint(2, 1, fingerprintsB[1]));
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Stale);
    QVERIFY(state.getSession()->getPage(1)->reviewOnly);
    QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1 }));

    // The content of the page comes back (an Undo of the tab): the result is what it was
    change = state.setRevision(createEnvironment(documentA), PDFOCRDocumentFacts());
    QCOMPARE(change.revision, quint64(3));
    QCOMPARE(change.pendingPages, std::vector<PDFInteger>({ 0, 1 }));
    QVERIFY(change.droppedPages.empty());
    QVERIFY(state.setPageFingerprint(3, 1, fingerprintsA[1]));
    QCOMPARE(state.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(state.getSession()->getPage(1)->state, PDFOCRPageState::Done);
    QVERIFY(!state.getSession()->getPage(1)->reviewOnly);

    // A fingerprint that failed (empty) never counts as a match
    QVERIFY(state.setPageFingerprint(3, 0, QByteArray()));
    QCOMPARE(state.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);
}

void OCRWorkspaceTest::stateLateDataRefused()
{
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QCOMPARE(state.getRevision(), quint64(2));
    QSignalSpy pageSpy(&state, &PDFOCRDocumentState::pageChanged);

    // Work of the old revision comes back late: every hand-over is refused and changes nothing
    QVERIFY(!state.setPageAnalysis(1, 0, PDFOCRPageAnalysis()));
    QVERIFY(!state.setPageFingerprint(1, 0, QByteArrayLiteral("old")));
    QVERIFY(!state.setDocumentFingerprint(1, QByteArrayLiteral("old")));
    QVERIFY(!state.setPageResult(1, createResult(0, QByteArrayLiteral("old"))));
    QVERIFY(!state.setPageResult(0, createResult(0, QByteArrayLiteral("old"))));
    QVERIFY(!state.getPageAnalysis(0));
    QVERIFY(state.getPageFingerprint(0).isEmpty());
    QVERIFY(state.getDocumentFingerprint().isEmpty());
    QVERIFY(!state.hasResults());
    QCOMPARE(state.getPhase(), PDFOCRPhase::Setup);
    QCOMPARE(pageSpy.count(), 0);

    // The data of a part computed for the old revision land nowhere; the held one has its own
    QVERIFY(!state.getRevisionData<OCRWorkspaceRevisionData>(1));
    QVERIFY(!state.getRevisionData<OCRWorkspaceRevisionData>(0));
    QVERIFY(!state.getRevisionData<OCRWorkspaceRevisionData>(3));
    QVERIFY(state.getRevisionData<OCRWorkspaceRevisionData>(2));
    QVERIFY(!state.setPagesInWork(1, { 0 }));
    QVERIFY(state.getPagesInWork().empty());

    // A page outside of the document is refused too
    QVERIFY(!state.setPageFingerprint(2, 2, QByteArrayLiteral("x")));
    QVERIFY(!state.setPageFingerprint(2, -1, QByteArrayLiteral("x")));
    QVERIFY(!state.setPageResult(2, createResult(2, QByteArrayLiteral("x"))));
    QVERIFY(!state.setPageAnalysis(2, 5, PDFOCRPageAnalysis()));

    // The same data for the held revision are taken
    QVERIFY(state.setPageFingerprint(2, 1, QByteArrayLiteral("new")));
    QCOMPARE(state.getPageFingerprint(1), QByteArrayLiteral("new"));
    QVERIFY(state.setPageResult(2, createResult(1, QByteArrayLiteral("new"))));
    QVERIFY(state.hasResults());
}

void OCRWorkspaceTest::statePlanTicket()
{
    const PDFDocumentPointer documentA = createDocument({ 1 });
    const PDFDocumentPointer documentB = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);

    // Without a revision there is no plan
    QVERIFY(!state.createPlanTicket().isValid());
    QString reason;
    QVERIFY(!state.checkPlanTicket(PDFOCRPlanTicket(), &reason));
    QCOMPARE(reason, PDFOCRDocumentState::getStalePlanText());

    state.setRevision(createEnvironment(documentA), PDFOCRDocumentFacts());
    const PDFOCRPlanTicket ticket = state.createPlanTicket();
    QVERIFY(ticket.isValid());
    QCOMPARE(ticket.revision, quint64(1));
    QVERIFY(ticket.isOfDocument(documentA.data()));
    QVERIFY(!ticket.isOfDocument(documentB.data()));
    reason.clear();
    QVERIFY(state.checkPlanTicket(ticket, &reason));
    QVERIFY(reason.isEmpty());

    // A new revision - even of the very same document object - ends every plan made before
    state.setRevision(createEnvironment(documentA), PDFOCRDocumentFacts());
    QVERIFY(!state.checkPlanTicket(ticket, &reason));
    QCOMPARE(reason, PDFOCRDocumentState::getStalePlanText());
    QVERIFY(!reason.isEmpty());
    QVERIFY(state.checkPlanTicket(state.createPlanTicket(), nullptr));
}

void OCRWorkspaceTest::statePhase()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QSignalSpy spy(&state, &PDFOCRDocumentState::phaseChanged);

    QCOMPARE(state.getPhase(), PDFOCRPhase::Setup);
    state.setActivity(PDFOCRActivity::Preparing);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Preparing);
    state.setActivity(PDFOCRActivity::Preparing);
    QCOMPARE(spy.count(), 1);
    state.setActivity(PDFOCRActivity::Recognizing);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Recognizing);
    QVERIFY(state.getLeaveBlock().isRecognizing);

    // A result that arrives while the job runs does not change the phase
    QVERIFY(state.setPageResult(1, createResult(0, QByteArrayLiteral("f"))));
    QCOMPARE(state.getPhase(), PDFOCRPhase::Recognizing);
    QCOMPARE(spy.count(), 2);

    state.setActivity(PDFOCRActivity::Stopping);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Stopping);
    QVERIFY(state.getLeaveBlock().isRecognizing);
    state.setActivity(PDFOCRActivity::None);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Result);
    QVERIFY(!state.getLeaveBlock().isRecognizing);
    state.setActivity(PDFOCRActivity::Applying);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Applying);
    QVERIFY(state.getLeaveBlock().isApplying);
    QVERIFY(!state.getLeaveBlock().isRecognizing);
    state.setActivity(PDFOCRActivity::None);
    QCOMPARE(spy.count(), 6);

    // The last result goes: back to the setup
    state.getSession()->clearPageResult(0);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Setup);
    QCOMPARE(spy.count(), 7);
}

void OCRWorkspaceTest::stateOutsideChangesRule()
{
    // Owner 2026-12-16: a change of the document from outside is refused while a
    // recognition is prepared or runs, while the apply runs, and while results exist that are not
    // in the document
    const PDFDocumentPointer document = createDocument({ 1, 2 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QVERIFY(!state.refusesOutsideChanges());

    // Every activity, by the transitions of the design (a run; then an apply)
    for (const PDFOCRActivity activity : { PDFOCRActivity::Preparing, PDFOCRActivity::Recognizing, PDFOCRActivity::Stopping, PDFOCRActivity::None, PDFOCRActivity::Applying })
    {
        QVERIFY(state.setActivity(activity));
        QCOMPARE(state.refusesOutsideChanges(), activity != PDFOCRActivity::None);
    }
    QVERIFY(state.setActivity(PDFOCRActivity::None));
    QVERIFY(!state.refusesOutsideChanges());

    QVERIFY(state.setPageResult(1, createResult(0, QByteArrayLiteral("f"))));
    QVERIFY(state.hasUnappliedResults());
    QVERIFY(state.refusesOutsideChanges());

    // Written into the document: nothing would be lost
    state.markResultsApplied();
    QVERIFY(!state.hasUnappliedResults());
    QVERIFY(!state.refusesOutsideChanges());

    // Any later change of a result ends that
    QVERIFY(state.setPageResult(1, createResult(1, QByteArrayLiteral("g"))));
    QVERIFY(state.refusesOutsideChanges());
    state.markResultsApplied();
    state.getSession()->setPageReviewOnly(0, true);
    QVERIFY(state.refusesOutsideChanges());

    // Coordinator 2026-12-17: a result that is outdated (Stale) is review data of the user in no
    // document - it refuses even when everything was applied
    const PDFDocumentPointer changed = createDocument({ 1, 20 });
    const QByteArray fingerprint0 = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0);
    PDFOCRDocumentState staleState(nullptr);
    staleState.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QVERIFY(staleState.setPageResult(1, createResult(0, fingerprint0)));
    QVERIFY(staleState.setPageResult(1, createResult(1, PDFOCRPagePreparer::computePageFingerprint(document.data(), 1))));
    staleState.setRevision(createEnvironment(changed), PDFOCRDocumentFacts());
    QVERIFY(staleState.setPageFingerprint(2, 0, PDFOCRPagePreparer::computePageFingerprint(changed.data(), 0)));
    QVERIFY(staleState.setPageFingerprint(2, 1, PDFOCRPagePreparer::computePageFingerprint(changed.data(), 1)));
    QCOMPARE(staleState.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(staleState.getResultMatch(1), PDFOCRDocumentState::ResultMatch::Changed);
    staleState.markResultsApplied();
    QVERIFY(staleState.refusesOutsideChanges());

    // Applied and matching: nothing refuses
    staleState.getSession()->clearPageResult(1);
    staleState.markResultsApplied();
    QVERIFY(!staleState.refusesOutsideChanges());
}

void OCRWorkspaceTest::stateNewRevisionPageMoved()
{
    // Pages of the content seeds 1, 2, 3 with a result each; the result follows the content of its
    // page through removals, insertions, a swap and a duplicate, and is never erased
    const std::map<int, QByteArray> fingerprints = [this]()
    {
        std::map<int, QByteArray> result;
        const PDFDocumentPointer document = createDocument({ 1, 2, 3, 9 });
        for (int i = 0; i < 4; ++i)
        {
            result[std::vector<int>({ 1, 2, 3, 9 })[size_t(i)]] = PDFOCRPagePreparer::computePageFingerprint(document.data(), i);
        }
        return result;
    }();

    // The state with the results of the pages { 1, 2, 3 }; a region (an undo step) on page 3
    auto createState = [this, &fingerprints](PDFOCRDocumentState& state)
    {
        state.setRevision(createEnvironment(createDocument({ 1, 2, 3 })), PDFOCRDocumentFacts());
        for (PDFInteger i = 0; i < 3; ++i)
        {
            state.setPageFingerprint(state.getRevision(), i, fingerprints.at(int(i) + 1));
            state.setPageResult(state.getRevision(), createResult(i, fingerprints.at(int(i) + 1)));
        }
        PDFOCRRegion region;
        region.rect = QRectF(10, 10, 20, 20);
        state.getSession()->addRegion(2, region);
    };

    // A new revision of the seeds, whose fingerprints the pass delivers in the given order
    auto takeRevision = [this, &fingerprints](PDFOCRDocumentState& state, const std::vector<int>& seeds, const std::vector<int>& order)
    {
        state.setRevision(createEnvironment(createDocument(seeds)), PDFOCRDocumentFacts());
        for (const int i : order)
        {
            state.setPageFingerprint(state.getRevision(), i, fingerprints.at(seeds[size_t(i)]));
        }
    };

    // Every page has the result of its content (or none), matching and as it was; the results,
    // which have no page, are parked
    auto check = [&fingerprints](const PDFOCRDocumentState& state, const std::vector<int>& expectedSeeds, int parked)
    {
        for (size_t i = 0; i < expectedSeeds.size(); ++i)
        {
            const PDFOCRPageResult* result = state.getSession()->getPage(PDFInteger(i));
            if (expectedSeeds[i] == 0)
            {
                if (result && (result->hasResult() || result->state == PDFOCRPageState::Stale))
                {
                    return QStringLiteral("page %1 has a result").arg(i);
                }
                continue;
            }

            if (!result || result->pageFingerprint != fingerprints.at(expectedSeeds[i]))
            {
                return QStringLiteral("page %1 has not the result of seed %2").arg(i).arg(expectedSeeds[i]);
            }
            if (state.getResultMatch(PDFInteger(i)) != PDFOCRDocumentState::ResultMatch::Matching || result->state != PDFOCRPageState::Done || result->reviewOnly || result->pageIndex != PDFInteger(i))
            {
                return QStringLiteral("page %1 is not matching as it was").arg(i);
            }
        }
        if (state.getParkedResultCount() != parked)
        {
            return QStringLiteral("parked %1").arg(state.getParkedResultCount());
        }
        return QString();
    };

    // {1, 2, 3} -> {2, 3}: the result of 1 is parked; the region moves with the result of 3
    {
        PDFOCRDocumentState state(nullptr);
        createState(state);
        const PDFOCRRevisionChange change = [&]()
        {
            const PDFOCRRevisionChange result = state.setRevision(createEnvironment(createDocument({ 2, 3 })), PDFOCRDocumentFacts());
            state.setPageFingerprint(state.getRevision(), 0, fingerprints.at(2));
            state.setPageFingerprint(state.getRevision(), 1, fingerprints.at(3));
            return result;
        }();
        QCOMPARE(change.droppedPages, std::vector<PDFInteger>({ 2 }));
        QCOMPARE(check(state, { 2, 3 }, 1), QString());
        QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 0, 1 }));
        QCOMPARE(state.getSession()->getPage(1)->regions.size(), size_t(1));

        // The history of the page moved with it: the Undo works on its new index
        QVERIFY(state.getSession()->canUndo());
        state.getSession()->undo();
        QVERIFY(state.getSession()->getPage(1)->regions.empty());
        QVERIFY(!state.getSession()->getPage(2));
        state.getSession()->redo();
        QCOMPARE(state.getSession()->getPage(1)->regions.size(), size_t(1));

        // ... and back to {1, 2, 3} (the Undo of the tab): every result is home again
        takeRevision(state, { 1, 2, 3 }, { 0, 1, 2 });
        QCOMPARE(check(state, { 1, 2, 3 }, 0), QString());
        QCOMPARE(state.getSession()->getPage(2)->regions.size(), size_t(1));
        QCOMPARE(state.getPhase(), PDFOCRPhase::Result);
    }

    // {1, 2, 3} -> {9, 1, 2, 3}, the fingerprints delivered from the end
    {
        PDFOCRDocumentState state(nullptr);
        createState(state);
        takeRevision(state, { 9, 1, 2, 3 }, { 3, 2, 1, 0 });
        QCOMPARE(check(state, { 0, 1, 2, 3 }, 0), QString());
        QCOMPARE(state.getResultPages(), std::set<PDFInteger>({ 1, 2, 3 }));
    }

    // {1, 2, 3} -> {2, 1, 3}
    {
        PDFOCRDocumentState state(nullptr);
        createState(state);
        takeRevision(state, { 2, 1, 3 }, { 0, 1, 2 });
        QCOMPARE(check(state, { 2, 1, 3 }, 0), QString());
    }

    // {1, 2, 3} -> {1, 1, 2, 3}: the copy of page 1 gets no result
    {
        PDFOCRDocumentState state(nullptr);
        createState(state);
        takeRevision(state, { 1, 1, 2, 3 }, { 0, 1, 2, 3 });
        QCOMPARE(check(state, { 1, 0, 2, 3 }, 0), QString());
    }
}

void OCRWorkspaceTest::stateParkedResultsBound()
{
    // A document of MaximumParkedResults + 2 pages (empty pages) with a result on every page but
    // the first; the next revision has one page: every result is parked, the one parked first
    // above the bound is removed for good and reported
    const int pageCount = PDFOCRDocumentState::MaximumParkedResults + 2;
    PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(QRectF(0, 0, 10, 10));
    }
    const PDFDocumentPointer document(new PDFDocument(builder.build()));

    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    for (PDFInteger i = 1; i < pageCount; ++i)
    {
        QVERIFY(state.setPageResult(1, createResult(i, QByteArray::number(qlonglong(i)))));
    }

    const PDFOCRRevisionChange change = state.setRevision(createEnvironment(createDocument({ 1 })), PDFOCRDocumentFacts());
    QCOMPARE(change.droppedPages.size(), size_t(pageCount - 1));
    QCOMPARE(change.discardedResults, 1);
    QCOMPARE(state.getParkedResultCount(), PDFOCRDocumentState::MaximumParkedResults);
    QVERIFY(!state.hasResults());

    // Parked results are unsaved work for leaving, but no change from outside loses them
    QVERIFY(state.getLeaveBlock().hasUnsavedResults);
    QVERIFY(!state.refusesOutsideChanges());
}

void OCRWorkspaceTest::stateAppliedRevisionKeepsResults()
{
    // The own apply writes the pages 0 and 1 (with a compression: their fingerprints change);
    // page 2 has a result that was not written
    const PDFDocumentPointer document = createDocument({ 1, 2, 3 });
    const PDFDocumentPointer written = createDocument({ 101, 102, 3 });
    std::vector<QByteArray> before;
    std::vector<QByteArray> after;
    for (PDFInteger i = 0; i < 3; ++i)
    {
        before.push_back(PDFOCRPagePreparer::computePageFingerprint(document.data(), i));
        after.push_back(PDFOCRPagePreparer::computePageFingerprint(written.data(), i));
    }
    QVERIFY(before[0] != after[0]);
    QCOMPARE(before[2], after[2]);

    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(state.setPageResult(1, createResult(i, before[size_t(i)])));
    }
    QVERIFY(state.setActivity(PDFOCRActivity::Applying));
    QSignalSpy phaseSpy(&state, &PDFOCRDocumentState::phaseChanged);

    const PDFOCRRevisionChange change = state.setAppliedRevision(createEnvironment(written), PDFOCRDocumentFacts(), { { 0, after[0] }, { 1, after[1] }, { 7, QByteArrayLiteral("no page") } });
    QCOMPARE(change.revision, quint64(2));
    QCOMPARE(change.appliedPages, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(change.pendingPages, std::vector<PDFInteger>({ 2 }));
    QCOMPARE(state.getActivity(), PDFOCRActivity::None);
    QCOMPARE(state.getPhase(), PDFOCRPhase::Result);
    QCOMPARE(phaseSpy.count(), 1);

    // The written pages match at once, bound to their new fingerprints - no window for the pass
    for (PDFInteger i = 0; i < 2; ++i)
    {
        QCOMPARE(state.getResultMatch(i), PDFOCRDocumentState::ResultMatch::Matching);
        QCOMPARE(state.getSession()->getPage(i)->pageFingerprint, after[size_t(i)]);
        QCOMPARE(state.getPageFingerprint(i), after[size_t(i)]);
    }

    // The result not written waits for its fingerprint: it is in no document yet
    QCOMPARE(state.getResultMatch(2), PDFOCRDocumentState::ResultMatch::Pending);
    QVERIFY(state.refusesOutsideChanges());

    // The pass delivers the fingerprints of the revision: everything stays matching
    for (PDFInteger i = 0; i < 3; ++i)
    {
        QVERIFY(state.setPageFingerprint(2, i, after[size_t(i)]));
        QCOMPARE(state.getResultMatch(i), PDFOCRDocumentState::ResultMatch::Matching);
        QCOMPARE(state.getSession()->getPage(i)->state, PDFOCRPageState::Done);
    }
    QVERIFY(!state.refusesOutsideChanges());
    QVERIFY(!state.hasUnappliedResults());

    // A plain new revision of the written document reached the state first and the pass marked
    // the written pages outdated; the apply's own revision makes them what they were
    PDFOCRDocumentState late(nullptr);
    late.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QVERIFY(late.setPageResult(1, createResult(0, before[0])));
    QVERIFY(late.setActivity(PDFOCRActivity::Applying));
    late.setRevision(createEnvironment(written), PDFOCRDocumentFacts());
    QCOMPARE(late.getActivity(), PDFOCRActivity::Applying);
    QVERIFY(late.setPageFingerprint(2, 0, after[0]));
    QCOMPARE(late.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Changed);
    late.setAppliedRevision(createEnvironment(written), PDFOCRDocumentFacts(), { { 0, after[0] } });
    QCOMPARE(late.getResultMatch(0), PDFOCRDocumentState::ResultMatch::Matching);
    QCOMPARE(late.getSession()->getPage(0)->state, PDFOCRPageState::Done);
    QVERIFY(!late.getSession()->getPage(0)->reviewOnly);
    QVERIFY(!late.refusesOutsideChanges());
}

void OCRWorkspaceTest::stateActivityTransitions()
{
    // The table of the design (PDFOCRActivity), written out
    using A = PDFOCRActivity;
    const std::vector<A> all = { A::None, A::Preparing, A::Recognizing, A::Stopping, A::Applying };
    const std::set<std::pair<A, A>> allowed = {
        { A::None, A::Preparing }, { A::None, A::Recognizing }, { A::None, A::Applying },
        { A::Preparing, A::Recognizing }, { A::Preparing, A::Stopping }, { A::Preparing, A::None },
        { A::Recognizing, A::Stopping }, { A::Recognizing, A::None },
        { A::Stopping, A::None },
        { A::Applying, A::None }
    };
    for (const A from : all)
    {
        for (const A to : all)
        {
            if (from != to)
            {
                QCOMPARE(PDFOCRDocumentState::isActivityTransitionAllowed(from, to), allowed.count({ from, to }) > 0);
            }
        }
    }

    // A refused transition changes nothing and says so
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument({ 1 })), PDFOCRDocumentFacts());
    QSignalSpy spy(&state, &PDFOCRDocumentState::phaseChanged);
    QVERIFY(!state.setActivity(A::Stopping));
    QCOMPARE(state.getActivity(), A::None);
    QCOMPARE(spy.count(), 0);
    QVERIFY(state.setActivity(A::None));
    QVERIFY(state.setActivity(A::Recognizing));
    QVERIFY(state.setActivity(A::Stopping));
    QVERIFY(!state.setActivity(A::Recognizing));
    QCOMPARE(state.getActivity(), A::Stopping);
    QCOMPARE(spy.count(), 2);

    // A new revision ends a recognition, but not an apply (the apply ends it)
    state.setRevision(createEnvironment(createDocument({ 1 })), PDFOCRDocumentFacts());
    QCOMPARE(state.getActivity(), A::None);
    QVERIFY(state.setActivity(A::Applying));
    QVERIFY(!state.setActivity(A::Preparing));
    state.setRevision(createEnvironment(createDocument({ 1 })), PDFOCRDocumentFacts());
    QCOMPARE(state.getActivity(), A::Applying);
    QVERIFY(state.setActivity(A::None));
}

void OCRWorkspaceTest::statePagesInWork()
{
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument({ 1, 2, 3 })), PDFOCRDocumentFacts());
    QSignalSpy spy(&state, &PDFOCRDocumentState::pagesInWorkChanged);

    QVERIFY(state.getPagesInWork().empty());
    QVERIFY(state.setPagesInWork(1, { -1, 0, 2, 3 }));
    QCOMPARE(state.getPagesInWork(), std::set<PDFInteger>({ 0, 2 }));
    QVERIFY(state.isPageInWork(0));
    QVERIFY(!state.isPageInWork(1));
    QCOMPARE(spy.count(), 1);
    QVERIFY(state.setPagesInWork(1, { 0, 2 }));
    QCOMPARE(spy.count(), 1);

    // A new revision ends the work of the old one; the work of the old revision is refused
    state.setRevision(createEnvironment(createDocument({ 1, 2, 3 })), PDFOCRDocumentFacts());
    QVERIFY(state.getPagesInWork().empty());
    QVERIFY(!state.setPagesInWork(1, { 1 }));
    QVERIFY(state.getPagesInWork().empty());
    QVERIFY(state.setPagesInWork(2, { 1 }));
    QVERIFY(state.setPagesInWork(2, { }));
    QVERIFY(!state.isPageInWork(1));
}

void OCRWorkspaceTest::stateFactsDefaults()
{
    // A caller, which forgot the facts, grants nothing (ISO 32000-2, Table 22, bits 4 and 5)
    const PDFOCRDocumentFacts facts;
    QVERIFY(!facts.canModify);
    QVERIFY(!facts.canCopyContent);

    // The facts read from a document without a security handler grant both
    const PDFDocumentPointer document = createDocument({ 1 });
    const PDFOCRDocumentFacts read = PDFOCRDocumentFacts::create(document.data(), QString());
    QVERIFY(read.canModify);
    QVERIFY(read.canCopyContent);
}

void OCRWorkspaceTest::stateCheckedPages()
{
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument({ 1, 2, 3 })), PDFOCRDocumentFacts());
    QSignalSpy spy(&state, &PDFOCRDocumentState::checkedPagesChanged);

    state.setCheckedPages({ -1, 0, 2, 3, 99 });
    QCOMPARE(state.getCheckedPages(), std::set<PDFInteger>({ 0, 2 }));
    QCOMPARE(spy.count(), 1);
    state.setCheckedPages({ 0, 2 });
    QCOMPARE(spy.count(), 1);

    state.setPageChecked(1, true);
    state.setPageChecked(1, true);
    state.setPageChecked(3, true);
    state.setPageChecked(0, false);
    QCOMPARE(state.getCheckedPages(), std::set<PDFInteger>({ 1, 2 }));
    QCOMPARE(spy.count(), 3);

    // A shorter revision keeps only the pages it has
    state.setRevision(createEnvironment(createDocument({ 1, 2 })), PDFOCRDocumentFacts());
    QCOMPARE(state.getCheckedPages(), std::set<PDFInteger>({ 1 }));
}

void OCRWorkspaceTest::stateDataOfParts()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());

    QVERIFY(state.getRevisionData<OCRWorkspaceRevisionData>(1));
    QCOMPARE(state.getRevisionData<OCRWorkspaceRevisionData>(1)->value, 0);
    state.getRevisionData<OCRWorkspaceRevisionData>(1)->value = 5;
    state.getSessionData<OCRWorkspaceSessionData>().value = 7;
    QCOMPARE(state.getRevisionData<OCRWorkspaceRevisionData>(1)->value, 5);

    // The data of a revision go with it; the data of the session stay
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    QVERIFY(state.getRevisionData<OCRWorkspaceRevisionData>(2));
    QCOMPARE(state.getRevisionData<OCRWorkspaceRevisionData>(2)->value, 0);
    QCOMPARE(state.getSessionData<OCRWorkspaceSessionData>().value, 7);
}

// -------------------------------------------------------------------------
// The cancelable fingerprints
// -------------------------------------------------------------------------

void OCRWorkspaceTest::fingerprintCanceledInTheMiddle()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    const QByteArray expected = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0);
    QCOMPARE(expected.size(), 32);

    // A control that never cancels changes nothing of the value and is asked along the way: at
    // the start, before the content stream, for its block, before the resources and their objects
    OCRWorkspaceCountingControl whole(0);
    QCOMPARE(PDFOCRPagePreparer::computePageFingerprint(document.data(), 0, { }, &whole), expected);
    const int questions = whole.getQuestions();
    QVERIFY2(questions >= 5, qPrintable(QString::number(questions)));

    // Canceled at every possible question: the answer is EMPTY (never a part of a hash) and the
    // work stops there - it asks at most as often as the depth of the walk needs to return, far
    // fewer than the whole walk for an early cancellation
    for (int cancelAt = 1; cancelAt <= questions; ++cancelAt)
    {
        OCRWorkspaceCountingControl control(cancelAt);
        QVERIFY2(PDFOCRPagePreparer::computePageFingerprint(document.data(), 0, { }, &control).isEmpty(), qPrintable(QString::number(cancelAt)));
        QVERIFY2(control.getQuestions() >= cancelAt, qPrintable(QString::number(cancelAt)));
    }

    OCRWorkspaceCountingControl first(1);
    QVERIFY(PDFOCRPagePreparer::computePageFingerprint(document.data(), 0, { }, &first).isEmpty());
    QCOMPARE(first.getQuestions(), 1);

    OCRWorkspaceCountingControl second(2);
    QVERIFY(PDFOCRPagePreparer::computePageFingerprint(document.data(), 0, { }, &second).isEmpty());
    QCOMPARE(second.getQuestions(), 2);
}

void OCRWorkspaceTest::fingerprintOfDocumentCanceledBetweenPages()
{
    const PDFDocumentPointer document = createDocument({ 1, 2, 3, 4, 5, 6 });
    const QByteArray expected = PDFOCRPagePreparer::computeDocumentFingerprint(document.data());
    QVERIFY(!expected.isEmpty());

    OCRWorkspaceCountingControl whole(0);
    QCOMPARE(PDFOCRPagePreparer::computeDocumentFingerprint(document.data(), &whole), expected);
    const int questions = whole.getQuestions();

    OCRWorkspaceCountingControl onePage(0);
    PDFOCRPagePreparer::computePageFingerprint(document.data(), 0, { }, &onePage);
    const int questionsOfPage = onePage.getQuestions();
    QVERIFY(questionsOfPage > 0);

    // Six equal pages: the whole walk asks at least six times as often as one page
    QVERIFY2(questions >= 6 * questionsOfPage, qPrintable(QStringLiteral("%1 / %2").arg(questions).arg(questionsOfPage)));

    // Canceled inside of the second page: empty, and four pages are never walked
    OCRWorkspaceCountingControl control(questionsOfPage + 3);
    QVERIFY(PDFOCRPagePreparer::computeDocumentFingerprint(document.data(), &control).isEmpty());
    QVERIFY2(control.getQuestions() <= 2 * questionsOfPage + 2, qPrintable(QStringLiteral("%1 / %2").arg(control.getQuestions()).arg(questionsOfPage)));
    QVERIFY(control.getQuestions() < questions / 2);
}

void OCRWorkspaceTest::fingerprintAsksOncePerMegabyte()
{
    // The contract: the control is asked once per megabyte hashed. The image of 1024 x 1024 RGB
    // samples is exactly 3 MiB (three blocks), the image of 8 x 8 is one block; everything else
    // of the two pages is the same.
    const PDFDocumentPointer smallDocument = createDocument({ 1 }, 8);
    const PDFDocumentPointer largeDocument = createDocument({ 1 }, 1024);

    OCRWorkspaceCountingControl smallControl(0);
    OCRWorkspaceCountingControl largeControl(0);
    QVERIFY(!PDFOCRPagePreparer::computePageFingerprint(smallDocument.data(), 0, { }, &smallControl).isEmpty());
    QVERIFY(!PDFOCRPagePreparer::computePageFingerprint(largeDocument.data(), 0, { }, &largeControl).isEmpty());
    QCOMPARE(largeControl.getQuestions() - smallControl.getQuestions(), 2);

    // Canceled inside of the large stream: the answer is empty
    OCRWorkspaceCountingControl control(largeControl.getQuestions() - 1);
    QVERIFY(PDFOCRPagePreparer::computePageFingerprint(largeDocument.data(), 0, { }, &control).isEmpty());
}

void OCRWorkspaceTest::fingerprintSharedNodeAndCycle()
{
    // References are transparent: a chain of six levels, whose objects are shared by both items
    // of the level above, has the digest of the same tree made of distinct objects (63 arrays and
    // 64 leaves)
    std::vector<std::vector<int>> sharedChain;
    for (int level = 0; level < 6; ++level)
    {
        sharedChain.push_back({ level + 1, level + 1 });
    }
    sharedChain.push_back({ });
    std::vector<std::vector<int>> distinctTree;
    for (int node = 0; node < 127; ++node)
    {
        distinctTree.push_back(node < 63 ? std::vector<int>({ 2 * node + 1, 2 * node + 2 }) : std::vector<int>());
    }
    const QByteArray sharedDigest = PDFOCRPagePreparer::computePageFingerprint(createGraphDocument(sharedChain, { { "G0", 0, 0 } }).data(), 0);
    QCOMPARE(sharedDigest.size(), 32);
    QCOMPARE(PDFOCRPagePreparer::computePageFingerprint(createGraphDocument(distinctTree, { { "G0", 0, 0 } }).data(), 0), sharedDigest);

    // The same shared chain of 60 levels (2^60 paths): every object is walked once, the questions
    // of the control are linear in the objects, the value is the one without a control
    std::vector<std::vector<int>> longChain;
    for (int level = 0; level < 60; ++level)
    {
        longChain.push_back({ level + 1, level + 1 });
    }
    longChain.push_back({ });
    const PDFDocumentPointer longDocument = createGraphDocument(longChain, { { "G0", 0, 0 } });
    QElapsedTimer timer;
    timer.start();
    OCRWorkspaceCountingControl control(0);
    const QByteArray longDigest = PDFOCRPagePreparer::computePageFingerprint(longDocument.data(), 0, { }, &control);
    QCOMPARE(longDigest.size(), 32);
    QVERIFY2(control.getQuestions() < 1000, qPrintable(QString::number(control.getQuestions())));
    QCOMPARE(PDFOCRPagePreparer::computePageFingerprint(longDocument.data(), 0), longDigest);
    QVERIFY(timer.elapsed() < timeout());

    // A plain cycle 0 -> 1 -> 0: the walk ends at the cycle marker; the value does not depend on
    // the object numbers and differs from the chain 0 -> 1 without the way back
    OCRWorkspaceCountingControl cycleControl(0);
    const QByteArray cycleDigest = PDFOCRPagePreparer::computePageFingerprint(createGraphDocument({ { 1 }, { 0 } }, { { "G0", 0, 0 } }).data(), 0, { }, &cycleControl);
    QCOMPARE(cycleDigest.size(), 32);
    QVERIFY2(cycleControl.getQuestions() < 20, qPrintable(QString::number(cycleControl.getQuestions())));
    QCOMPARE(PDFOCRPagePreparer::computePageFingerprint(createGraphDocument({ { }, { 2 }, { 1 } }, { { "G0", 1, 0 } }).data(), 0), cycleDigest);
    QVERIFY(PDFOCRPagePreparer::computePageFingerprint(createGraphDocument({ { 1 }, { } }, { { "G0", 0, 0 } }).data(), 0) != cycleDigest);
}

void OCRWorkspaceTest::fingerprintCycleReachedTwiceAtOneDepth()
{
    // The cycle 0 <-> 1 is reached by /K1 through an array (object 0 at the depth below the array)
    // and by /K2 through object 1, whose array puts object 0 at the same depth. The digest of
    // object 0 walked from /K1 ends at object 0 itself; walked from /K2 it ends at object 1, which
    // is on the path there - a remembered digest of the first walk would be wrong for the second.
    // The page with the same shapes made of two separate cycles has the same digest.
    const std::vector<std::vector<int>> objects = { { 1 }, { 0 }, { 3 }, { 2 } };
    const QByteArray oneCycle = PDFOCRPagePreparer::computePageFingerprint(createGraphDocument(objects, { { "K1", 0, 1 }, { "K2", 1, 0 } }).data(), 0);
    const QByteArray twoCycles = PDFOCRPagePreparer::computePageFingerprint(createGraphDocument(objects, { { "K1", 0, 1 }, { "K2", 3, 0 } }).data(), 0);
    QCOMPARE(oneCycle.size(), 32);
    QCOMPARE(oneCycle, twoCycles);
}

void OCRWorkspaceTest::fingerprintCycleCutByDepth()
{
    // The cycle 0 <-> 1. /K1 reaches object 0 one level above the depth limit: object 1 below it
    // is cut by the limit (digested serialized) and the walk of object 0 meets no cycle. /K2
    // reaches object 1 two levels above the limit, then object 0 at the same depth as /K1 did -
    // with object 1 on the path, so object 0 ends at the cycle marker there. The page whose /K2
    // goes to the separate cycle 2 <-> 3 of the same shape has the same digest.
    const std::vector<std::vector<int>> objects = { { 1 }, { 0 }, { 3 }, { 2 } };
    const QByteArray oneCycle = PDFOCRPagePreparer::computePageFingerprint(createGraphDocument(objects, { { "K1", 0, 61 }, { "K2", 1, 60 } }).data(), 0);
    const QByteArray twoCycles = PDFOCRPagePreparer::computePageFingerprint(createGraphDocument(objects, { { "K1", 0, 61 }, { "K2", 2, 60 } }).data(), 0);
    QCOMPARE(oneCycle.size(), 32);
    QCOMPARE(oneCycle, twoCycles);
}

void OCRWorkspaceTest::fingerprintCyclicChainBudget()
{
    // A chain of 60 levels shared by both items of each level, whose last object points back to
    // the first: every digest depends on its path, nothing can be remembered (2^59 paths). The
    // walk stops descending after FINGERPRINT_DESCENT_BUDGET descents: it finishes and gives the
    // same non-empty value every time. The control is asked once per object of the walk: per
    // descent once for the array and once for each of its two items (a descent, the cycle marker
    // or the placeholder after the budget) - three per descent, plus the few dictionaries above.
    std::vector<std::vector<int>> objects;
    for (int level = 0; level < 59; ++level)
    {
        objects.push_back({ level + 1, level + 1 });
    }
    objects.push_back({ 0, 0 });
    const PDFDocumentPointer document = createGraphDocument(objects, { { "G0", 0, 0 } });
    const qint64 budget = qint64(PDFOCRPagePreparer::FINGERPRINT_DESCENT_BUDGET);

    QElapsedTimer timer;
    timer.start();
    OCRWorkspaceCountingControl control(0);
    const QByteArray first = PDFOCRPagePreparer::computePageFingerprint(document.data(), 0, { }, &control);
    QCOMPARE(first.size(), 32);
    QVERIFY2(control.getQuestions() >= budget && control.getQuestions() <= 3 * budget + 1000, qPrintable(QString::number(control.getQuestions())));
    QCOMPARE(PDFOCRPagePreparer::computePageFingerprint(document.data(), 0), first);
    QVERIFY2(timer.elapsed() < timeout(), qPrintable(QString::number(timer.elapsed())));

    // Canceled in the middle of the walk: empty
    OCRWorkspaceCountingControl canceled(int(budget / 2));
    QVERIFY(PDFOCRPagePreparer::computePageFingerprint(document.data(), 0, { }, &canceled).isEmpty());
}

// -------------------------------------------------------------------------
// The bounds of a configuration
// -------------------------------------------------------------------------

void OCRWorkspaceTest::configurationBounds_data()
{
    QTest::addColumn<PDFOCRConfiguration>("configuration");
    QTest::addColumn<bool>("isValid");

    auto row = [](const char* name, bool isValid, const std::function<void(PDFOCRConfiguration&)>& change)
    {
        PDFOCRConfiguration configuration;
        configuration.languages = { QStringLiteral("eng") };
        change(configuration);
        QTest::newRow(name) << configuration << isValid;
    };
    auto languages = [](int count)
    {
        // Distinct valid identifiers: aaa, aab, ...
        QStringList result;
        for (int i = 0; i < count; ++i)
        {
            result << QStringLiteral("a%1%2").arg(QChar(QLatin1Char(char('a' + i / 26)))).arg(QChar(QLatin1Char(char('a' + i % 26))));
        }
        return result;
    };
    auto entries = [](int count, int length)
    {
        QStringList result;
        result.reserve(count);
        for (int i = 0; i < count; ++i)
        {
            result << QString(length, QLatin1Char('w'));
        }
        return result;
    };

    row("defaults", true, [](PDFOCRConfiguration&) { });

    row("languages at the bound", true, [&](PDFOCRConfiguration& c) { c.languages = languages(PDFOCRConfiguration::MaximumLanguageCount); });
    row("languages above the bound", false, [&](PDFOCRConfiguration& c) { c.languages = languages(PDFOCRConfiguration::MaximumLanguageCount + 1); });

    // A damaged stored value: the count is checked first, a list reports one error at most
    row("a million invalid languages", false, [](PDFOCRConfiguration& c) { c.languages = QStringList(1000000, QString()); });
    row("three invalid languages", false, [](PDFOCRConfiguration& c) { c.languages = { QStringLiteral("../a"), QStringLiteral("eng"), QString(), QStringLiteral("a/b") }; });
    row("a million long user words", false, [](PDFOCRConfiguration& c) { c.userWords = QStringList(1000000, QString(PDFOCRConfiguration::MaximumUserEntryLength + 1, QLatin1Char('w'))); });
    row("a million long user patterns", false, [](PDFOCRConfiguration& c) { c.userPatterns = QStringList(1000000, QString(PDFOCRConfiguration::MaximumUserEntryLength + 1, QLatin1Char('w'))); });

    row("memory budget at the bound", true, [](PDFOCRConfiguration& c) { c.memoryBudget = PDFOCRConfiguration::MaximumMemoryBudget; });
    row("memory budget above the bound", false, [](PDFOCRConfiguration& c) { c.memoryBudget = PDFOCRConfiguration::MaximumMemoryBudget + 1; });

    row("page timeout at the bound", true, [](PDFOCRConfiguration& c) { c.pageTimeoutSeconds = PDFOCRConfiguration::MaximumPageTimeoutSeconds; });
    row("page timeout above the bound", false, [](PDFOCRConfiguration& c) { c.pageTimeoutSeconds = PDFOCRConfiguration::MaximumPageTimeoutSeconds + 1; });

    row("user words at the bound", true, [&](PDFOCRConfiguration& c) { c.userWords = entries(PDFOCRConfiguration::MaximumUserEntryCount, 3); });
    row("user words above the bound", false, [&](PDFOCRConfiguration& c) { c.userWords = entries(PDFOCRConfiguration::MaximumUserEntryCount + 1, 3); });
    row("user patterns at the bound", true, [&](PDFOCRConfiguration& c) { c.userPatterns = entries(PDFOCRConfiguration::MaximumUserEntryCount, 3); });
    row("user patterns above the bound", false, [&](PDFOCRConfiguration& c) { c.userPatterns = entries(PDFOCRConfiguration::MaximumUserEntryCount + 1, 3); });

    row("user word length at the bound", true, [&](PDFOCRConfiguration& c) { c.userWords = entries(2, PDFOCRConfiguration::MaximumUserEntryLength); });
    row("user word length above the bound", false, [&](PDFOCRConfiguration& c) { c.userWords = entries(1, 3) + entries(1, PDFOCRConfiguration::MaximumUserEntryLength + 1); });
    row("user pattern length at the bound", true, [&](PDFOCRConfiguration& c) { c.userPatterns = entries(2, PDFOCRConfiguration::MaximumUserEntryLength); });
    row("user pattern length above the bound", false, [&](PDFOCRConfiguration& c) { c.userPatterns = entries(1, 3) + entries(1, PDFOCRConfiguration::MaximumUserEntryLength + 1); });

    row("allowed characters at the bound", true, [](PDFOCRConfiguration& c) { c.characterWhitelist = QString(PDFOCRConfiguration::MaximumCharacterListLength, QLatin1Char('a')); });
    row("allowed characters above the bound", false, [](PDFOCRConfiguration& c) { c.characterWhitelist = QString(PDFOCRConfiguration::MaximumCharacterListLength + 1, QLatin1Char('a')); });
    row("forbidden characters at the bound", true, [](PDFOCRConfiguration& c) { c.characterBlacklist = QString(PDFOCRConfiguration::MaximumCharacterListLength, QLatin1Char('a')); });
    row("forbidden characters above the bound", false, [](PDFOCRConfiguration& c) { c.characterBlacklist = QString(PDFOCRConfiguration::MaximumCharacterListLength + 1, QLatin1Char('a')); });
}

void OCRWorkspaceTest::configurationBounds()
{
    QFETCH(PDFOCRConfiguration, configuration);
    QFETCH(bool, isValid);

    const QStringList errors = configuration.validate();
    if (isValid)
    {
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('|'))));
    }
    else
    {
        // Exactly the one bound of the row is reported
        QCOMPARE(errors.size(), 1);
        QVERIFY(!errors.front().isEmpty());
    }
}

// -------------------------------------------------------------------------
// The settings over a storage
// -------------------------------------------------------------------------

void OCRWorkspaceTest::settingsStorageNames()
{
    QVERIFY(PDFOCRSettingsStorage::isValidName(QStringLiteral("Old books")));
    QVERIFY(PDFOCRSettingsStorage::isValidName(QString(PDFOCRSettingsStorage::MAXIMUM_NAME_LENGTH, QLatin1Char('n'))));
    QVERIFY(!PDFOCRSettingsStorage::isValidName(QString(PDFOCRSettingsStorage::MAXIMUM_NAME_LENGTH + 1, QLatin1Char('n'))));
    QVERIFY(!PDFOCRSettingsStorage::isValidName(QString()));
    QVERIFY(!PDFOCRSettingsStorage::isValidName(QStringLiteral("two\nlines")));
    QVERIFY(!PDFOCRSettingsStorage::isValidName(QStringLiteral("tab\tname")));
    QVERIFY(!PDFOCRSettingsStorage::isValidName(QString(QChar(0x7F))));

    pdftest::TestOcrSettingsStorage storage;
    QVERIFY(!storage.write(QStringLiteral("scope"), QString(), QByteArrayLiteral("v")));
    QVERIFY(!storage.write(QStringLiteral("sc\nope"), QStringLiteral("name"), QByteArrayLiteral("v")));
    QVERIFY(storage.write(QStringLiteral("scope"), QStringLiteral("b"), QByteArrayLiteral("2")));
    QVERIFY(storage.write(QStringLiteral("scope"), QStringLiteral("a"), QByteArrayLiteral("1")));
    QVERIFY(storage.write(QStringLiteral("scope2"), QStringLiteral("c"), QByteArrayLiteral("3")));
    QCOMPARE(storage.list(QStringLiteral("scope")), QStringList({ QStringLiteral("a"), QStringLiteral("b") }));
    QCOMPARE(storage.read(QStringLiteral("scope"), QStringLiteral("a")), std::optional<QByteArray>(QByteArrayLiteral("1")));
    QVERIFY(!storage.read(QStringLiteral("scope"), QStringLiteral("c")));
    QVERIFY(storage.remove(QStringLiteral("scope"), QStringLiteral("a")));
    QVERIFY(!storage.read(QStringLiteral("scope"), QStringLiteral("a")));
}

void OCRWorkspaceTest::settingsWithoutStorage()
{
    PDFOCRSettings settings(nullptr);
    PDFOCRSettingsContext context;
    context.availableEngines = { QStringLiteral("tesseract") };

    const PDFOCRLoadedConfiguration loaded = settings.loadConfiguration(context);
    QVERIFY(!loaded.isStored);
    QCOMPARE(loaded.configuration.engineId, QStringLiteral("tesseract"));
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("eng") }));
    QVERIFY(loaded.configuration.validate().isEmpty());

    QVERIFY(!settings.saveConfiguration(loaded.configuration));
    QVERIFY(settings.getProfileNames().isEmpty());
    QVERIFY(!settings.saveProfile(PDFOCRProfile{ QStringLiteral("p"), loaded.configuration }));
    QCOMPARE(settings.loadProfile(QStringLiteral("p"), context).status, PDFOCRLoadedProfile::Status::NotFound);
    QVERIFY(!settings.saveExportOptions(PDFOCRExportOptions()));
    QCOMPARE(settings.loadExportOptions(), PDFOCRExportOptions());
    QVERIFY(!settings.writeObject(PDFOCRSettings::SCOPE_BATCH, QStringLiteral("options"), QJsonObject()));
}

void OCRWorkspaceTest::settingsLoadRules()
{
    pdftest::TestOcrSettingsStorage storage;
    PDFOCRSettings settings(&storage);

    PDFOCRSettingsContext context;
    context.uiLanguage = QStringLiteral("cs_CZ");
    context.availableEngines = { QStringLiteral("other"), QStringLiteral("test") };
    QStringList asked;
    context.isLanguageUsable = [&asked](const QString& engineId, const QString& language, PDFOCRModelProfile)
    {
        asked << engineId + QLatin1Char('/') + language;
        return language == QStringLiteral("ces");
    };

    // Nothing stored: the default configuration by the rules. Its engine ("tesseract") is not
    // available: the FIRST available one; no languages: the language of the user interface,
    // because its model is usable with that engine
    PDFOCRLoadedConfiguration loaded = settings.loadConfiguration(context);
    QVERIFY(!loaded.isStored);
    QVERIFY(loaded.isEngineReplaced);
    QVERIFY(loaded.areLanguagesSuggested);
    QCOMPARE(loaded.configuration.engineId, QStringLiteral("other"));
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("ces") }));
    QCOMPARE(asked, QStringList({ QStringLiteral("other/ces") }));
    QVERIFY(loaded.errors.isEmpty());

    // The model of the language of the user interface is not usable: "eng"
    context.uiLanguage = QStringLiteral("de");
    loaded = settings.loadConfiguration(context);
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("eng") }));
    QVERIFY(loaded.areLanguagesSuggested);

    // A stored configuration with an available engine and languages is taken as it is
    PDFOCRConfiguration stored;
    stored.engineId = QStringLiteral("test");
    stored.languages = { QStringLiteral("fra"), QStringLiteral("deu") };
    stored.dpi = 400.0;
    QVERIFY(settings.saveConfiguration(stored));
    loaded = settings.loadConfiguration(context);
    QVERIFY(loaded.isStored);
    QVERIFY(!loaded.isEngineReplaced);
    QVERIFY(!loaded.areLanguagesSuggested);
    QCOMPARE(loaded.configuration.engineId, QStringLiteral("test"));
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("fra"), QStringLiteral("deu") }));
    QCOMPARE(loaded.configuration.dpi, 400.0);

    // The stored engine is gone: replaced, everything else stays
    context.availableEngines = { QStringLiteral("other") };
    loaded = settings.loadConfiguration(context);
    QVERIFY(loaded.isStored);
    QVERIFY(loaded.isEngineReplaced);
    QCOMPARE(loaded.configuration.engineId, QStringLiteral("other"));
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("fra"), QStringLiteral("deu") }));

    // No engine at all: the stored identifier stays (the page shows "no engine")
    context.availableEngines.clear();
    loaded = settings.loadConfiguration(context);
    QVERIFY(!loaded.isEngineReplaced);
    QCOMPARE(loaded.configuration.engineId, QStringLiteral("test"));

    // Stored empty languages are suggested again at the next load
    stored.languages.clear();
    QVERIFY(settings.saveConfiguration(stored));
    context.uiLanguage = QStringLiteral("cs");
    loaded = settings.loadConfiguration(context);
    QVERIFY(loaded.isStored);
    QVERIFY(loaded.areLanguagesSuggested);
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("ces") }));

    // Without the question about the models nothing is usable: "eng"
    context.isLanguageUsable = nullptr;
    QCOMPARE(settings.loadConfiguration(context).configuration.languages, QStringList({ QStringLiteral("eng") }));
}

void OCRWorkspaceTest::settingsRoundTrip()
{
    pdftest::TestOcrSettingsStorage storage;
    PDFOCRSettings settings(&storage);
    PDFOCRSettingsContext context;
    context.availableEngines = { QStringLiteral("tesseract") };

    PDFOCRConfiguration configuration;
    configuration.languages = { QStringLiteral("ces"), QStringLiteral("eng") };
    configuration.dpi = 450.0;
    configuration.userWords = { QStringLiteral("PDF4QT"), QStringLiteral("Žluťoučký") };
    configuration.characterBlacklist = QStringLiteral("|~");
    configuration.pageTimeoutSeconds = 120;
    configuration.memoryBudget = qint64(4096) << 20;
    configuration.workerCount = 3;
    configuration.preprocessing.deskew = true;
    QVERIFY(settings.saveConfiguration(configuration));

    // A second object over the same storage (the next start of the tool) reads it back
    const PDFOCRLoadedConfiguration loaded = PDFOCRSettings(&storage).loadConfiguration(context);
    QVERIFY(loaded.isStored);
    QVERIFY(loaded.errors.isEmpty());
    QCOMPARE(loaded.configuration.toJson(), configuration.toJson());

    // The value lives in the scope of the tool under its name, nowhere else
    QCOMPARE(storage.list(QString::fromLatin1(PDFOCRSettings::SCOPE_TOOL)), QStringList({ QString::fromLatin1(PDFOCRSettings::NAME_CONFIGURATION) }));

    // An object of a later stage has its place without touching the configuration
    QJsonObject batch;
    batch[QStringLiteral("suffix")] = QStringLiteral("_ocr");
    QVERIFY(settings.writeObject(PDFOCRSettings::SCOPE_BATCH, QStringLiteral("options"), batch));
    QCOMPARE(settings.readObject(PDFOCRSettings::SCOPE_BATCH, QStringLiteral("options")), batch);
    QVERIFY(settings.readObject(PDFOCRSettings::SCOPE_PREPARE_SCANS, QStringLiteral("options")).isEmpty());
    QCOMPARE(PDFOCRSettings(&storage).loadConfiguration(context).configuration.toJson(), configuration.toJson());
}

void OCRWorkspaceTest::settingsDamagedAndOversized()
{
    pdftest::TestOcrSettingsStorage storage;
    PDFOCRSettings settings(&storage);
    PDFOCRSettingsContext context;
    context.availableEngines = { QStringLiteral("tesseract") };
    const QString scope = QString::fromLatin1(PDFOCRSettings::SCOPE_TOOL);
    const QString name = QString::fromLatin1(PDFOCRSettings::NAME_CONFIGURATION);
    const QJsonObject defaults = PDFOCRSettings(nullptr).loadConfiguration(context).configuration.toJson();

    PDFOCRConfiguration configuration;
    configuration.languages = { QStringLiteral("ces") };
    configuration.dpi = 450.0;
    const QByteArray good = QJsonDocument(configuration.toJson()).toJson(QJsonDocument::Compact);

    // Damaged values: the defaults, never a part of the value
    for (const QByteArray& damaged : { QByteArray(), QByteArrayLiteral("{not json"), good.left(good.size() / 2), QByteArrayLiteral("[1, 2]"), QByteArrayLiteral("\"text\""), QByteArray(64, '\0') })
    {
        storage.setRawValue(scope, name, damaged);
        const PDFOCRLoadedConfiguration loaded = settings.loadConfiguration(context);
        QVERIFY(!loaded.isStored);
        QCOMPARE(loaded.configuration.toJson(), defaults);
    }

    // An unknown field (a newer version wrote it) is ignored, the known ones are read
    QJsonObject withUnknown = configuration.toJson();
    withUnknown[QStringLiteral("fieldOfTheFuture")] = QStringLiteral("x");
    storage.setRawValue(scope, name, QJsonDocument(withUnknown).toJson(QJsonDocument::Compact));
    PDFOCRLoadedConfiguration loaded = settings.loadConfiguration(context);
    QVERIFY(loaded.isStored);
    QCOMPARE(loaded.configuration.dpi, 450.0);
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("ces") }));

    // An oversized value: a valid configuration padded above the limit is not read at all
    QJsonObject padded = configuration.toJson();
    padded[QStringLiteral("padding")] = QString(int(PDFOCRSettingsStorage::MAXIMUM_VALUE_SIZE), QLatin1Char('p'));
    const QByteArray oversized = QJsonDocument(padded).toJson(QJsonDocument::Compact);
    QVERIFY(oversized.size() > PDFOCRSettingsStorage::MAXIMUM_VALUE_SIZE);
    storage.setRawValue(scope, name, oversized);
    QVERIFY(!storage.read(scope, name));
    loaded = settings.loadConfiguration(context);
    QVERIFY(!loaded.isStored);
    QCOMPARE(loaded.configuration.toJson(), defaults);

    // Nor is it written
    QVERIFY(!storage.write(scope, QStringLiteral("other"), oversized));
    QVERIFY(!storage.read(scope, QStringLiteral("other")));
    QVERIFY(storage.write(scope, QStringLiteral("other"), QByteArray(int(PDFOCRSettingsStorage::MAXIMUM_VALUE_SIZE), 'x')));
}

void OCRWorkspaceTest::settingsRefusedConfiguration()
{
    pdftest::TestOcrSettingsStorage storage;
    PDFOCRSettings settings(&storage);
    PDFOCRSettingsContext context;
    context.availableEngines = { QStringLiteral("tesseract") };
    const QString scope = QString::fromLatin1(PDFOCRSettings::SCOPE_TOOL);
    const QString name = QString::fromLatin1(PDFOCRSettings::NAME_CONFIGURATION);

    // A stored value above a bound (written by hand or by another version) is dropped WHOLE: the
    // other values of it are not taken either
    PDFOCRConfiguration configuration;
    configuration.languages = { QStringLiteral("ces") };
    configuration.dpi = 450.0;
    QJsonObject object = configuration.toJson();
    object[QStringLiteral("memoryBudget")] = QString::number(PDFOCRConfiguration::MaximumMemoryBudget + 1);
    storage.setRawValue(scope, name, QJsonDocument(object).toJson(QJsonDocument::Compact));

    const PDFOCRLoadedConfiguration loaded = settings.loadConfiguration(context);
    QVERIFY(!loaded.isStored);
    QCOMPARE(loaded.errors.size(), 1);
    QCOMPARE(loaded.configuration.dpi, PDFOCRConfiguration().dpi);
    QCOMPARE(loaded.configuration.memoryBudget, PDFOCRConfiguration().memoryBudget);
    QCOMPARE(loaded.configuration.languages, QStringList({ QStringLiteral("eng") }));
    QVERIFY(loaded.configuration.validate().isEmpty());

    // Such a configuration is not stored either: the old value stays
    const std::optional<QByteArray> before = storage.read(scope, name);
    PDFOCRConfiguration refused;
    refused.languages = { QStringLiteral("eng") };
    refused.pageTimeoutSeconds = PDFOCRConfiguration::MaximumPageTimeoutSeconds + 1;
    QVERIFY(!settings.saveConfiguration(refused));
    QCOMPARE(storage.read(scope, name), before);
}

void OCRWorkspaceTest::settingsProfiles()
{
    pdftest::TestOcrSettingsStorage storage;
    PDFOCRSettings settings(&storage);
    const QString scope = QString::fromLatin1(PDFOCRSettings::SCOPE_PROFILE);

    PDFOCRSettingsContext context;
    context.availableEngines = { QStringLiteral("tesseract") };
    context.getMissingModels = [](const QString&, const QStringList& languages, PDFOCRModelProfile)
    {
        QStringList missing;
        for (const QString& language : languages)
        {
            if (language == QStringLiteral("frk"))
            {
                missing << QStringLiteral("tesseract/fast/frk");
            }
        }
        return missing;
    };

    PDFOCRProfile profile;
    profile.name = QStringLiteral("  Invoices ");
    profile.configuration.languages = { QStringLiteral("ces"), QStringLiteral("eng") };
    profile.configuration.dpi = 400.0;
    QVERIFY(settings.saveProfile(profile));

    // The name is stored trimmed; the list is ascending
    PDFOCRProfile oldBooks;
    oldBooks.name = QStringLiteral("Books (old)");
    oldBooks.configuration.languages = { QStringLiteral("frk"), QStringLiteral("deu") };
    QVERIFY(settings.saveProfile(oldBooks));
    QCOMPARE(settings.getProfileNames(), QStringList({ QStringLiteral("Books (old)"), QStringLiteral("Invoices") }));

    PDFOCRLoadedProfile loaded = settings.loadProfile(QStringLiteral("Invoices"), context);
    QCOMPARE(loaded.status, PDFOCRLoadedProfile::Status::Loaded);
    QCOMPARE(loaded.profile.name, QStringLiteral("Invoices"));
    QCOMPARE(loaded.profile.configuration.dpi, 400.0);
    QVERIFY(loaded.missingModels.isEmpty());

    // A profile of the same name is replaced
    profile.configuration.dpi = 600.0;
    QVERIFY(settings.saveProfile(profile));
    QCOMPARE(settings.getProfileNames().size(), 2);
    QCOMPARE(settings.loadProfile(QStringLiteral("Invoices"), context).profile.configuration.dpi, 600.0);

    // Missing models: the profile comes with the list of them; nothing is replaced by another model
    loaded = settings.loadProfile(QStringLiteral("Books (old)"), context);
    QCOMPARE(loaded.status, PDFOCRLoadedProfile::Status::MissingModels);
    QCOMPARE(loaded.missingModels, QStringList({ QStringLiteral("tesseract/fast/frk") }));
    QCOMPARE(loaded.profile.configuration.languages, QStringList({ QStringLiteral("frk"), QStringLiteral("deu") }));

    // A profile of an engine that is not available is not loaded
    PDFOCRProfile foreign;
    foreign.name = QStringLiteral("Cloud");
    foreign.configuration.engineId = QStringLiteral("cloud");
    foreign.configuration.languages = { QStringLiteral("eng") };
    QVERIFY(settings.saveProfile(foreign));
    loaded = settings.loadProfile(QStringLiteral("Cloud"), context);
    QCOMPARE(loaded.status, PDFOCRLoadedProfile::Status::EngineUnavailable);
    QCOMPARE(loaded.profile.configuration.engineId, QStringLiteral("cloud"));

    // Not found, damaged, refused by the bounds
    QCOMPARE(settings.loadProfile(QStringLiteral("Nothing"), context).status, PDFOCRLoadedProfile::Status::NotFound);
    QCOMPARE(settings.loadProfile(QString(), context).status, PDFOCRLoadedProfile::Status::NotFound);

    storage.setRawValue(scope, QStringLiteral("Damaged"), QByteArrayLiteral("{\"name\": "));
    loaded = settings.loadProfile(QStringLiteral("Damaged"), context);
    QCOMPARE(loaded.status, PDFOCRLoadedProfile::Status::Invalid);
    QCOMPARE(loaded.errors.size(), 1);

    PDFOCRProfile hostile;
    hostile.name = QStringLiteral("Hostile");
    hostile.configuration.languages = { QStringLiteral("eng") };
    QJsonObject hostileObject = hostile.toJson();
    QJsonObject hostileConfiguration = hostileObject.value(QStringLiteral("configuration")).toObject();
    QVERIFY(!hostileConfiguration.isEmpty());
    hostileConfiguration[QStringLiteral("workerCount")] = 100000;
    hostileObject[QStringLiteral("configuration")] = hostileConfiguration;
    storage.setRawValue(scope, QStringLiteral("Hostile"), QJsonDocument(hostileObject).toJson(QJsonDocument::Compact));
    loaded = settings.loadProfile(QStringLiteral("Hostile"), context);
    QCOMPARE(loaded.status, PDFOCRLoadedProfile::Status::Invalid);
    QVERIFY(!loaded.errors.isEmpty());
    QCOMPARE(loaded.profile.configuration.workerCount, PDFOCRConfiguration().workerCount);

    // A profile is complete: one without languages is not stored. A stored one without languages
    // (another instance, an older value) loads with the languages of the rule - "eng" here, the
    // context knows no usable model of the language of the user interface - and passes validate
    PDFOCRProfile noLanguages = profile;
    noLanguages.name = QStringLiteral("No languages");
    noLanguages.configuration.languages.clear();
    QVERIFY(!settings.saveProfile(noLanguages));
    QVERIFY(!settings.getProfileNames().contains(QStringLiteral("No languages")));
    storage.setRawValue(scope, QStringLiteral("No languages"), QJsonDocument(noLanguages.toJson()).toJson(QJsonDocument::Compact));
    loaded = settings.loadProfile(QStringLiteral("No languages"), context);
    QCOMPARE(loaded.status, PDFOCRLoadedProfile::Status::Loaded);
    QVERIFY(loaded.areLanguagesSuggested);
    QCOMPARE(loaded.profile.configuration.languages, QStringList({ QStringLiteral("eng") }));
    QVERIFY(loaded.profile.configuration.validate().isEmpty());
    QVERIFY(!settings.loadProfile(QStringLiteral("Invoices"), context).areLanguagesSuggested);
    QVERIFY(settings.removeProfile(QStringLiteral("No languages")));

    // Refused names and a refused configuration are not stored
    PDFOCRProfile invalid = profile;
    invalid.name = QStringLiteral("   ");
    QVERIFY(!settings.saveProfile(invalid));
    invalid.name = QStringLiteral("two\nlines");
    QVERIFY(!settings.saveProfile(invalid));
    invalid.name = QStringLiteral("Too many workers");
    invalid.configuration.workerCount = 100000;
    QVERIFY(!settings.saveProfile(invalid));
    QVERIFY(!settings.getProfileNames().contains(QStringLiteral("Too many workers")));

    QVERIFY(settings.removeProfile(QStringLiteral(" Invoices")));
    QCOMPARE(settings.loadProfile(QStringLiteral("Invoices"), context).status, PDFOCRLoadedProfile::Status::NotFound);
}

void OCRWorkspaceTest::settingsProfileScopeFull()
{
    pdftest::TestOcrSettingsStorage storage;
    PDFOCRSettings settings(&storage);

    PDFOCRProfile profile;
    profile.configuration.languages = { QStringLiteral("eng") };
    for (int i = 0; i < PDFOCRSettingsStorage::MAXIMUM_NAMES; ++i)
    {
        profile.name = QStringLiteral("Profile %1").arg(i, 4, 10, QLatin1Char('0'));
        QVERIFY(settings.saveProfile(profile));
    }
    QCOMPARE(settings.getProfileNames().size(), PDFOCRSettingsStorage::MAXIMUM_NAMES);

    // The scope is full: a new name is refused, an existing one can still be replaced
    profile.name = QStringLiteral("One more");
    QVERIFY(!settings.saveProfile(profile));
    profile.name = QStringLiteral("Profile 0007");
    profile.configuration.dpi = 600.0;
    QVERIFY(settings.saveProfile(profile));
    QCOMPARE(settings.getProfileNames().size(), PDFOCRSettingsStorage::MAXIMUM_NAMES);
}

void OCRWorkspaceTest::settingsExportOptions()
{
    pdftest::TestOcrSettingsStorage storage;
    PDFOCRSettings settings(&storage);
    const QString scope = QString::fromLatin1(PDFOCRSettings::SCOPE_TOOL);
    const QString name = QString::fromLatin1(PDFOCRSettings::NAME_EXPORT_OPTIONS);

    // The defaults of the old dialog (inventory 4.1)
    const PDFOCRExportOptions defaults = settings.loadExportOptions();
    QCOMPARE(defaults.format, PDFOCRExportOptions::Format::Text);
    QVERIFY(defaults.preserveLines);
    QVERIFY(!defaults.joinHyphenated);
    QVERIFY(!defaults.normalizeNfc);
    QCOMPARE(defaults.pageSeparator, PDFOCRExportOptions::PageSeparator::Label);
    QCOMPARE(defaults.dpi, 0);
    QVERIFY(defaults.writeConfidence);
    QVERIFY(!defaults.isFilePerPage);

    PDFOCRExportOptions options;
    options.format = PDFOCRExportOptions::Format::Alto;
    options.preserveLines = false;
    options.joinHyphenated = true;
    options.normalizeNfc = true;
    options.pageSeparator = PDFOCRExportOptions::PageSeparator::FormFeed;
    options.dpi = 300;
    options.writeConfidence = false;
    options.isFilePerPage = true;
    QVERIFY(settings.saveExportOptions(options));
    QCOMPARE(PDFOCRSettings(&storage).loadExportOptions(), options);

    // The ends of the range of the resolution are values, one step outside is "of the recognition"
    for (const auto& [stored, expected] : std::vector<std::pair<int, int>>{ { 72, 72 }, { 1200, 1200 }, { 71, 0 }, { 1201, 0 }, { -5, 0 }, { 0, 0 } })
    {
        QJsonObject object = options.toJson();
        object[QStringLiteral("dpi")] = stored;
        storage.setRawValue(scope, name, QJsonDocument(object).toJson(QJsonDocument::Compact));
        QCOMPARE(settings.loadExportOptions().dpi, expected);
    }

    // Values outside of their sets and of another type keep the defaults; the rest is read
    QJsonObject hostile = options.toJson();
    hostile[QStringLiteral("format")] = 17;
    hostile[QStringLiteral("pageSeparator")] = -1;
    hostile[QStringLiteral("dpi")] = QStringLiteral("300");
    hostile[QStringLiteral("preserveLines")] = QStringLiteral("yes");
    hostile[QStringLiteral("unknown")] = 1;
    storage.setRawValue(scope, name, QJsonDocument(hostile).toJson(QJsonDocument::Compact));
    const PDFOCRExportOptions loaded = settings.loadExportOptions();
    QCOMPARE(loaded.format, PDFOCRExportOptions::Format::Text);
    QCOMPARE(loaded.pageSeparator, PDFOCRExportOptions::PageSeparator::Label);
    QCOMPARE(loaded.dpi, 0);
    QVERIFY(loaded.preserveLines);
    QVERIFY(loaded.joinHyphenated);
    QVERIFY(loaded.isFilePerPage);

    storage.setRawValue(scope, name, QByteArrayLiteral("{"));
    QCOMPARE(settings.loadExportOptions(), PDFOCRExportOptions());
}

void OCRWorkspaceTest::settingsUiLanguage_data()
{
    QTest::addColumn<QString>("uiLanguage");
    QTest::addColumn<QString>("model");

    // The nine languages of the user interface with a model of their own (inventory ST11)
    QTest::newRow("cs") << QStringLiteral("cs") << QStringLiteral("ces");
    QTest::newRow("cs_CZ") << QStringLiteral("cs_CZ") << QStringLiteral("ces");
    QTest::newRow("sk") << QStringLiteral("sk") << QStringLiteral("slk");
    QTest::newRow("de-AT") << QStringLiteral("de-AT") << QStringLiteral("deu");
    QTest::newRow("es") << QStringLiteral("es") << QStringLiteral("spa");
    QTest::newRow("ru") << QStringLiteral("ru") << QStringLiteral("rus");
    QTest::newRow("zh-Hans-CN") << QStringLiteral("zh-Hans-CN") << QStringLiteral("chi_sim");
    QTest::newRow("FR") << QStringLiteral(" FR ") << QStringLiteral("fra");
    QTest::newRow("ko") << QStringLiteral("ko") << QStringLiteral("kor");
    QTest::newRow("tr") << QStringLiteral("tr") << QStringLiteral("tur");
    QTest::newRow("en") << QStringLiteral("en_US") << QStringLiteral("eng");
    QTest::newRow("unknown") << QStringLiteral("pl") << QStringLiteral("eng");
    QTest::newRow("prefix is no match") << QStringLiteral("csb") << QStringLiteral("eng");
    QTest::newRow("empty") << QString() << QStringLiteral("eng");
}

void OCRWorkspaceTest::settingsUiLanguage()
{
    QFETCH(QString, uiLanguage);
    QFETCH(QString, model);
    QCOMPARE(PDFOCRSettings::getModelLanguageOfUi(uiLanguage), model);
}

// -------------------------------------------------------------------------
// The core tool
// -------------------------------------------------------------------------

void OCRWorkspaceTest::toolWithoutPlan()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    context.documents.push_back(input);

    // The tool of the registry: a run of it writes nothing and says why
    const PDFDocumentToolOcr tool;
    const PDFDocumentToolResult result = tool.execute(context, QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(result.message, PDFDocumentToolOcr::getNoPlanText());
    QVERIFY(!result.message.isEmpty());
    QVERIFY(result.documents.empty());
}

void OCRWorkspaceTest::toolPlanOfAnotherRevision()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());

    PDFOCRToolPlan plan;
    plan.kind = PDFOCRToolPlan::Kind::Apply;
    plan.ticket = state.createPlanTicket();
    const PDFDocumentToolOcr tool(plan);

    // The run gets another document than the plan was made on - a new version of the tab, or the
    // copy the shell runs the tool on again after a refused commit: nothing is written
    const PDFDocumentPointer other(new PDFDocument(*document));
    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = other;
    context.documents.push_back(input);

    const PDFDocumentToolResult result = tool.execute(context, QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, PDFOCRDocumentState::getStalePlanText());
    QVERIFY(result.documents.empty());

    // A plan without a ticket is refused the same way
    PDFOCRToolPlan planWithoutTicket;
    planWithoutTicket.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    QCOMPARE(PDFDocumentToolOcr(planWithoutTicket).execute(context, QVariantMap(), nullptr, nullptr).status, PDFDocumentToolResultStatus::Failed);
}

void OCRWorkspaceTest::toolPlanOfTheRevision()
{
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());

    PDFOCRToolPlan plan;
    plan.kind = PDFOCRToolPlan::Kind::Apply;
    plan.ticket = state.createPlanTicket();

    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    context.documents.push_back(input);

    // The plan of the held revision passes the check (no stale refusal); a plan without the work
    // of the planner writes nothing - a run that does nothing, never a success. (The written text
    // layer: UnitTestsOCRApply.)
    const PDFDocumentToolResult result = PDFDocumentToolOcr(plan).execute(context, QVariantMap(), nullptr, nullptr);
    QCOMPARE(result.status, PDFDocumentToolResultStatus::NothingToDo);
    QCOMPARE(result.message, PDFDocumentToolOcr::getNoPlanText());
    QVERIFY(result.message != PDFOCRDocumentState::getStalePlanText());
    QVERIFY(result.documents.empty());
}

void OCRWorkspaceTest::toolActionOfThePlan()
{
    // One home of the action: the kind of the plan. The parameter shows it; a run whose parameter
    // says another action than its plan is refused, in the check and in the run
    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    context.documents.push_back(input);

    QCOMPARE(PDFDocumentToolOcr::getModeOf(PDFOCRToolPlan::Kind::Apply), QLatin1String(PDFDocumentToolOcr::MODE_APPLY));
    QCOMPARE(PDFDocumentToolOcr::getModeOf(PDFOCRToolPlan::Kind::RemoveLayer), QLatin1String(PDFDocumentToolOcr::MODE_REMOVE_LAYER));

    QVariantMap apply;
    apply.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), QLatin1String(PDFDocumentToolOcr::MODE_APPLY));
    QVariantMap remove;
    remove.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), QLatin1String(PDFDocumentToolOcr::MODE_REMOVE_LAYER));

    for (const PDFOCRToolPlan::Kind kind : { PDFOCRToolPlan::Kind::Apply, PDFOCRToolPlan::Kind::RemoveLayer })
    {
        PDFOCRToolPlan plan;
        plan.kind = kind;
        plan.ticket = state.createPlanTicket();
        const PDFDocumentToolOcr tool(plan);
        const QVariantMap& matching = kind == PDFOCRToolPlan::Kind::Apply ? apply : remove;
        const QVariantMap& other = kind == PDFOCRToolPlan::Kind::Apply ? remove : apply;

        const PDFDocumentToolResult refused = tool.execute(context, other, nullptr, nullptr);
        QCOMPARE(refused.status, PDFDocumentToolResultStatus::Failed);
        QCOMPARE(refused.message, PDFDocumentToolOcr::getModeMismatchText());
        const std::vector<PDFDocumentToolParameterError> errors = tool.validate(context, other);
        QVERIFY(std::any_of(errors.begin(), errors.end(), [](const PDFDocumentToolParameterError& error) { return error.parameter == QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE) && error.message == PDFDocumentToolOcr::getModeMismatchText(); }));

        // The matching action reaches the writing (a plan without the planner's work writes nothing)
        QCOMPARE(tool.execute(context, matching, nullptr, nullptr).message, PDFDocumentToolOcr::getNoPlanText());
        const std::vector<PDFDocumentToolParameterError> none = tool.validate(context, matching);
        QVERIFY(std::none_of(none.begin(), none.end(), [](const PDFDocumentToolParameterError& error) { return error.parameter == QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE); }));
    }

    // Without the parameter the definition's default (apply) holds: a removal plan is refused
    PDFOCRToolPlan removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    removal.ticket = state.createPlanTicket();
    QCOMPARE(PDFDocumentToolOcr(removal).execute(context, QVariantMap(), nullptr, nullptr).message, PDFDocumentToolOcr::getModeMismatchText());
}

void OCRWorkspaceTest::toolFacts()
{
    const PDFDocumentToolOcr tool;
    QCOMPARE(tool.getId(), QStringLiteral("convert.ocr"));

    // A run through the shell writes into the pages: ISO 32000-2, Table 22, bit 4 (modify)
    QCOMPARE(tool.getRequiredPermissions(QVariantMap()), std::vector<PDFSecurityHandler::Permission>({ PDFSecurityHandler::Permission::Modify }));
    QVERIFY(tool.isPageChange(QVariantMap()));

    // One parameter, never stored: the settings of the recognition have their one home in the
    // storage of the tool
    const PDFDocumentToolParameterDefinitions parameters = tool.getParameters();
    QCOMPARE(parameters.size(), size_t(1));
    QVERIFY(!parameters.front().isStored());
}

// -------------------------------------------------------------------------
// The declared parts
// -------------------------------------------------------------------------

void OCRWorkspaceTest::partsAnswerAStateWithoutResults()
{
    // FX13a (R13a note: the old name "declaredPartsAnswerNotBuilt" said what K12 checked; no part answers NotBuilt any
    // more): a default outcome is no result (NotBuilt), and every built part asked on a state without results answers
    // with a refusal or a plan that waits - nothing has happened
    QVERIFY(!PDFOCRPartOutcome().isDone());
    QCOMPARE(PDFOCRPartOutcome().status, PDFOCRPartStatus::NotBuilt);
    QVERIFY(PDFOCRPartOutcome::done().isDone());

    const PDFDocumentPointer document = createDocument({ 1 });
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    std::unique_ptr<PDFOCRRuntime> runtime = createRuntime();

    // The page pass, the language list, the planning and the run are built (stage O2,
    // UnitTestsOCRRun): the plan of a page, which is not analyzed yet, has its ticket and waits
    // for the analysis
    const PDFOCRRunPlan plan = PDFOCRRunPlanner::plan(PDFOCRRunPlanner::createInput(&state, { 0 }, PDFOCRRunPolicy()));
    QVERIFY(!plan.canStart());
    QCOMPARE(plan.unanalyzedCount, 1);
    QVERIFY(plan.ticket.isValid());
    QVERIFY(PDFOCRLanguageList::create(runtime->getModelManager(), PDFOCRConfiguration()).outcome.isDone());

    // The apply planner is built (stage O2, UnitTestsOCRApply): a state without results has nothing to write
    QCOMPARE(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()).kind, PDFOCRToolPlan::Kind::None);
    QVERIFY(PDFOCRApplyPlanner::getPagesToWrite(&state, PDFOCRApplyRequest()).empty());

    // The images of the canvas are built (stage O2, UnitTestsAppToolOcrCanvas): a request without a page is refused
    PDFOCRCanvasImages canvasImages(&state, nullptr);
    QCOMPARE(canvasImages.request(PDFOCRCanvasImageRequest()).status, PDFOCRPartStatus::Refused);
    QVERIFY(!canvasImages.isRunning());
    QVERIFY(canvasImages.getImage().image.isNull());
    QVERIFY(!canvasImages.getImage().outcome.isDone());

    // The rerun is built (stage O3, UnitTestsOCRRun): no target and no candidate are refused with a
    // reason; the target Region is built in stage O4 - on a page without a result it is refused by the guard of an edit
    PDFOCRRerun rerun(&state, runtime.get(), nullptr);
    for (const PDFOCRPartOutcome& outcome : { rerun.start(PDFOCRRerunTarget()), rerun.applyCandidate(true), rerun.getCandidate().outcome })
    {
        QCOMPARE(outcome.status, PDFOCRPartStatus::Refused);
        QVERIFY(!outcome.reason.isEmpty());
    }
    const PDFOCRPartOutcome regionRerun = rerun.start(PDFOCRRerunTarget{ PDFOCRRerunTarget::Kind::Region, 0, 1 });
    QCOMPARE(regionRerun.status, PDFOCRPartStatus::Refused);
    QCOMPARE(regionRerun.reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoResult, 0));
    QVERIFY(!rerun.hasCandidate());
    QVERIFY(!rerun.isRunning());

    // The edits of the review are built (stage O3, UnitTestsOCRReview): a page without a result
    // cannot be edited, facts without the permission to copy let no word out of the tool - each
    // refused with its reason
    PDFOCRReviewEdits reviewEdits(&state);
    const PDFOCRPartOutcome noResult = reviewEdits.getPageEditGuard(0);
    QCOMPARE(noResult.status, PDFOCRPartStatus::Refused);
    QCOMPARE(noResult.reason, PDFOCRReviewEdits::getRefusalText(PDFOCRPageEditRefusal::NoResult, 0));
    const PDFOCRPartOutcome noCopy = reviewEdits.addUserWord(QStringLiteral("word"));
    QCOMPARE(noCopy.status, PDFOCRPartStatus::Refused);
    QCOMPARE(noCopy.reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(state.getSession()->getConfiguration().userWords.isEmpty());

    // R11a-18: a text line without a rectangle is no line - asserted on a page WITH a result (on page 0 above, which
    // has no result and no fingerprint, it would be refused for the unknown fingerprint before the rectangle)
    PDFOCRDocumentState lineState(nullptr);
    lineState.setRevision(createEnvironment(document), PDFOCRDocumentFacts());
    PDFOCRPageResult noText;
    noText.pageIndex = 0;
    noText.state = PDFOCRPageState::NoText;
    QVERIFY(lineState.setPageResult(lineState.getRevision(), noText));
    const PDFOCRPartOutcome noRectangle = PDFOCRReviewEdits(&lineState).addTextLine(0, QStringLiteral("line"), PDFOCRQuad(), nullptr);
    QCOMPARE(noRectangle.status, PDFOCRPartStatus::Refused);
    QCOMPARE(noRectangle.reason, PDFOCRReviewEdits::getInvalidLineText());
    QVERIFY(!lineState.getSession()->canUndo());

    // The edits of the regions are built (stage O4, K11; their rows are UnitTestsOCRRegions): they answer, not
    // "not built" - and what is asked here changes nothing
    PDFOCRRegionEdits regionEdits(&state);
    QVERIFY(regionEdits.getRegionEditGuard(0).isDone());
    QCOMPARE(regionEdits.validatePerspective(0, PDFOCRQuad()).status, PDFOCRPartStatus::Refused);
    QCOMPARE(regionEdits.copyPerspective(0, nullptr).status, PDFOCRPartStatus::Refused);
    QVERIFY(!regionEdits.isPageExceptionOn(0));

    // The export job is built (stage O4, package EXPORT; its rows are UnitTestsOCRExport): without the permission
    // CopyContent it exports nothing
    PDFOCRExportJob exportJob(&state, nullptr);
    QCOMPARE(exportJob.start(PDFOCRExportRequest()).reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QVERIFY(!exportJob.isRunning());

    // The project job is built (stage O4, package PROJECT; its rows are UnitTestsOCRProject): facts without the
    // permission CopyContent save no project, a load without an opened project is refused
    PDFOCRProjectJob projectJob(&state, nullptr);
    QCOMPARE(projectJob.save(m_temporaryDirectory.filePath(QStringLiteral("project.pdf4qt-ocr"))).reason, PDFOCRReviewEdits::getCopyNotPermittedText());
    QCOMPARE(projectJob.load(PDFOCRProjectLoadChoice::MatchingPagesOnly).status, PDFOCRPartStatus::Refused);
    QVERIFY(!projectJob.hasMatch());
    QVERIFY(!projectJob.isRunning());
    QVERIFY(!QFileInfo::exists(m_temporaryDirectory.filePath(QStringLiteral("project.pdf4qt-ocr"))));

    // The compression preview is built (stage O4, package OUTPUT; its rows are UnitTestsOCRCompression): a state
    // without a result has no page to write - no estimate, no preview of page 1 and no confirmation; nothing was asked
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    PDFOCRCompressionSettings lossy;
    lossy.mode = PDFOCRCompressionMode::BitonalTextScans;
    const PDFOCRPartOutcome estimate = compressionPreview.requestEstimate(lossy);
    QCOMPARE(estimate.status, PDFOCRPartStatus::Refused);
    QCOMPARE(estimate.reason, PDFOCRApplyPlanner::getNothingToWriteText());
    const PDFOCRPartOutcome pagePreview = compressionPreview.requestPreview(lossy, 0);
    QCOMPARE(pagePreview.status, PDFOCRPartStatus::Refused);
    QVERIFY(!pagePreview.reason.isEmpty());
    const PDFOCRPartOutcome confirmation = compressionPreview.confirm(lossy);
    QCOMPARE(confirmation.status, PDFOCRPartStatus::Refused);
    QCOMPARE(confirmation.reason, PDFOCRApplyPlanner::getNothingToWriteText());
    QCOMPARE(compressionPreview.getEstimate().revision, quint64(0));
    QVERIFY(!compressionPreview.isConfirmed(lossy));

    // The run without a review is built (stage O6, package BATCHCORE; its rows are UnitTestsOCRBatch): a request
    // without a document is refused with its gate and nothing starts
    PDFOCRHeadlessRun headlessRun(runtime.get(), nullptr);
    const PDFOCRPartOutcome headless = headlessRun.start(PDFOCRHeadlessRequest());
    QCOMPARE(headless.status, PDFOCRPartStatus::Refused);
    QCOMPARE(headless.reason, PDFOCRHeadlessRun::getGateText(PDFOCRHeadlessGate::NoDocument));
    QVERIFY(!headlessRun.isRunning());

    // The session of Prepare Scanned Pages is built (stage O8, package PREPCORE; its rows are
    // UnitTestsScanPreparationSession): it takes the revision of the state, its forecast holds the page and
    // nothing is changed; no part of the core answers NotBuilt any more
    PDFScanPreparationSession scanSession(nullptr);
    QVERIFY(scanSession.setRevision(state.getEnvironment(), PDFOCRDocumentFacts()).isDone());
    QVERIFY(scanSession.getForecast().outcome.isDone());
    QCOMPARE(scanSession.getForecast().sourcePages, 1);
    QVERIFY(!scanSession.hasChanges());

    // Nothing of it touched the state or the runtime
    QCOMPARE(state.getPhase(), PDFOCRPhase::Setup);
    QVERIFY(!state.hasResults());
    QCOMPARE(runtime->getJobCount(), 0);
}

void OCRWorkspaceTest::headlessCompressionRule()
{
    // Owner 2026-12-16: a run nobody reviews writes nothing lossy
    QVERIFY(PDFOCRHeadlessRun::isCompressionModeAllowed(PDFOCRCompressionMode::Off));
    QVERIFY(PDFOCRHeadlessRun::isCompressionModeAllowed(PDFOCRCompressionMode::Lossless));
    QVERIFY(!PDFOCRHeadlessRun::isCompressionModeAllowed(PDFOCRCompressionMode::BitonalTextScans));
    QVERIFY(!PDFOCRHeadlessRun::isCompressionModeAllowed(PDFOCRCompressionMode::Custom));

    // The one home of the compression of a write is the request; a configuration (for example
    // the stored one) with a lossy mode refuses the whole request even when the request's own
    // compression is off
    PDFOCRHeadlessRequest request;
    QVERIFY(PDFOCRHeadlessRun::isCompressionAllowed(request));
    request.compression.mode = PDFOCRCompressionMode::Lossless;
    request.configuration.compression.mode = PDFOCRCompressionMode::Lossless;
    QVERIFY(PDFOCRHeadlessRun::isCompressionAllowed(request));
    for (const PDFOCRCompressionMode lossy : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        request.compression.mode = PDFOCRCompressionMode::Off;
        request.configuration.compression.mode = lossy;
        QVERIFY(!PDFOCRHeadlessRun::isCompressionAllowed(request));
        request.compression.mode = lossy;
        request.configuration.compression.mode = PDFOCRCompressionMode::Off;
        QVERIFY(!PDFOCRHeadlessRun::isCompressionAllowed(request));
    }
}

void OCRWorkspaceTest::modelScanOfOtherDirectoriesRefused()
{
    PDFOCRModelManager manager(nullptr);
    manager.setUserDirectory(m_temporaryDirectory.filePath(QStringLiteral("scan-user-1")));
    manager.setBuiltInDirectory(m_temporaryDirectory.filePath(QStringLiteral("scan-built-in-1")));
    QSignalSpy spy(&manager, &PDFOCRModelManager::modelsChanged);

    // The scan is plain data made off the thread; here it is made in place
    const PDFOCRModelManager::ScanTask task = manager.createScanTask(true);
    const PDFOCRModelManager::ScanData scan = task();
    QVERIFY(scan.isValid());
    QVERIFY(manager.getModels().empty());

    // The folders have changed while the scan ran: its data describe other folders and are refused
    manager.setUserDirectory(m_temporaryDirectory.filePath(QStringLiteral("scan-user-2")));
    const int changesBefore = spy.count();
    QVERIFY(!manager.applyScan(scan));
    QCOMPARE(spy.count(), changesBefore);
    QVERIFY(manager.getModels().empty());

    // A scan of the folders of now is applied and brings the catalog with it
    QVERIFY(manager.applyScan(manager.createScanTask(true)()));
    QCOMPARE(spy.count(), changesBefore + 1);
    QVERIFY(!manager.getModels().empty());

    // An empty scan is nothing
    QVERIFY(!PDFOCRModelManager::ScanData().isValid());
    QVERIFY(!manager.applyScan(PDFOCRModelManager::ScanData()));
}

QTEST_MAIN(OCRWorkspaceTest)

#include "tst_ocrworkspacetest.moc"
