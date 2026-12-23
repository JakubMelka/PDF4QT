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

// The language manager in the core, joint stage O5 + O6 + O8 (GUI_overhaul/ocr_tool/o5_o6_o8_plan.md), the skeleton of
// K12: the table of the manager without widgets (PDFOCRModelView: the search, the filters Models and State of the
// frame convert-ocr-languages-menus, what the buttons of the frame convert-ocr-languages may do with a selection) and
// the entries of the runtime the dialog changes the models by (PDFOCRRuntime, part (e)): their refusals in the order
// of the contract. The package LANG adds its rows here. The models of the rows are the table of the frame (navrh.md
// 2.10), written by hand; NO ROW TOUCHES THE NETWORK OR A FILE OUTSIDE OF ITS TEMPORARY FOLDER - a row of LANG that
// downloads gives the runtime a network access manager of the test (PDFOCRRuntime::setNetworkAccessManager,
// ocrlanguagestestnetwork.h) that answers from memory; the model folders of every runtime are folders of the row, and
// PDF4QT_OCR_USER_DIRECTORY / PDF4QT_OCR_DATA_DIRECTORY point into a temporary folder of the program before any runtime
// exists (a runtime knows its default folders from its construction). The expected sentences are those of the model
// manager and of the runtime (pdfocrmodelmanager.cpp, pdfocrruntime.cpp).

#include "ocrlanguagestestnetwork.h"

#include "pdfocrbatchjob.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrmodelview.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"

#include <QtTest>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QLockFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#endif

using namespace pdf;

/// The runtime of a row of package LANG: the model folders in the temporary folder of the row, the network of the test
/// (no row reaches the network), a catalog and a validator of the test set on the manager (the dialog never does that;
/// the runtime gives the manager only for reading, so the test casts it)
class LanguagesTestRuntime
{
public:
    explicit LanguagesTestRuntime(const QString& directory) :
        userDirectory(directory + QStringLiteral("/user")),
        builtInDirectory(directory + QStringLiteral("/built-in"))
    {

    }

    /// The directories, the first refresh, then the catalog of the test. \returns all is ready
    bool prepare(const std::vector<PDFOCRCatalogEntry>& entries, int timeLimit)
    {
        runtime = std::make_unique<PDFOCRRuntime>(nullptr);
        runtime->setNetworkAccessManager(&network);
        QObject::connect(runtime.get(), &PDFOCRRuntime::modelsRefreshed, runtime.get(), [this]() { ++refreshes; });
        QObject::connect(runtime.get(), &PDFOCRRuntime::modelStatesChanged, runtime.get(), [this]() { ++stateSignals; });
        QObject::connect(runtime.get(), &PDFOCRRuntime::modelDownloadFinished, runtime.get(), [this](const QString& modelId, bool isSuccess, const QString& message)
        {
            finishedDownloads << modelId;
            downloadSuccesses << isSuccess;
            downloadMessages << message;
        });
        QObject::connect(runtime.get(), &PDFOCRRuntime::modelImportFinished, runtime.get(), [this](const PDFOCRError& error, const QString& modelId)
        {
            ++imports;
            importError = error;
            importedModelId = modelId;
        });
        QObject::connect(runtime.get(), &PDFOCRRuntime::modelRemovalFinished, runtime.get(), [this](const PDFOCRError& error, int removedModels)
        {
            ++removals;
            removalError = error;
            removedCount = removedModels;
        });

        if (!QDir().mkpath(userDirectory) || !QDir().mkpath(builtInDirectory) ||
            runtime->setModelDirectories(userDirectory, builtInDirectory) != PDFOCRRuntimeRefusal::None ||
            !QTest::qWaitFor([this]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); }, timeLimit))
        {
            return false;
        }

        PDFOCRCatalog catalog;
        catalog.version = 1;
        catalog.engineId = QStringLiteral("tesseract");
        catalog.sourceRepositories[QStringLiteral("fast")] = QStringLiteral("https://models.test/tessdata_fast");
        catalog.entries = entries;
        manager()->setModelValidator([](const QString&, const QString&, const QString&) { return PDFOCRError::none(); });
        manager()->setCatalog(catalog);
        return true;
    }

    PDFOCRModelManager* manager() const { return const_cast<PDFOCRModelManager*>(runtime->getModelManager()); }

    std::optional<PDFOCRModelInfo> model(const QString& id) const { return runtime->getModelManager()->getModel(id); }

    /// The file of a downloaded model of the fast set of the test catalog (no source commit: "tessdata_fast")
    QString getTargetPath(const QString& language) const { return userDirectory + QStringLiteral("/tesseract/fast/tessdata_fast/tessdata/") + language + QStringLiteral(".traineddata"); }

    /// Files left in the folder of the downloads (a partial download, a verification)
    QStringList getDownloadLeftovers() const
    {
        QStringList files;
        QDirIterator it(userDirectory + QStringLiteral("/downloads"), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            files << it.next();
        }
        return files;
    }

    QString userDirectory;
    QString builtInDirectory;
    pdftest::OcrTestNetwork network;
    std::unique_ptr<PDFOCRRuntime> runtime;     ///< Destroyed before the network it uses

    int refreshes = 0;
    int stateSignals = 0;
    QStringList finishedDownloads;
    QList<bool> downloadSuccesses;
    QStringList downloadMessages;
    int imports = 0;
    PDFOCRError importError;
    QString importedModelId;
    int removals = 0;
    PDFOCRError removalError;
    int removedCount = 0;
};

class OCRLanguagesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void searchMatchesNameAndCode();
    void filterModels();
    void filterState();
    void filterKeepsOrderAndBound();
    void buttonsOfOneModel();
    void buttonsOfASelection();
    void runtimeRefusals();

    // Package LANG: the bounds, the downloads through the network of the test, the work of the language manager
    void boundsArePureFunctions();
    void downloadInstallsVerifiedModel();
    void failedDownloadLeavesNothing_data();
    void failedDownloadLeavesNothing();
    void redirectsUpToTheBound();
    void cancelLeavesNothing();
    void stateSignalsAreCoalesced();
    void downloadBesideRecognition();
    void importRunsOffTheThread();
    void importRefusals();
    void removalChecksTheWholeRequest();
    void hideAndShow();
    void shutdownEndsTheWork();

    // Fix wave FX13a
    void importEndFollowsTheList();
    void removalEndFollowsTheList();
    void recognitionRefusedUnderARemoval();
    void canceledDownloadSentence();
    void importCopyIsBounded();

    // FX13d
    void installRefusesALinkAtTheTarget();

    // Fix wave FX14a
    void requestsTellNothingOfTheUser();

private:
    static int getTimeLimit();

    /// A link of a folder to a folder: a junction on Windows (no privilege needed), a symbolic link elsewhere (the helper
    /// of tst_ocrbatchtest.cpp). False when the system made none.
    static bool createFolderLink(const QString& target, const QString& link);

    /// A file of the given bytes (folders made)
    static bool writeFile(const QString& fileName, const QByteArray& data);

    /// A body of a model of a test (bytes of the given size)
    static QByteArray createBody(int size, char seed);

    QTemporaryDir m_environmentDirectory;
    static PDFOCRModelInfo createModel(const QString& name, const QString& language, PDFOCRModelProfile profile, PDFOCRModelOrigin origin, PDFOCRModelState state, qint64 size);

    /// The table of the frame convert-ocr-languages (navrh.md 2.10), in its order
    static std::vector<PDFOCRModelInfo> createFrameModels();

    static QStringList getIds(const std::vector<PDFOCRModelInfo>& models);
};

PDFOCRModelInfo OCRLanguagesTest::createModel(const QString& name, const QString& language, PDFOCRModelProfile profile, PDFOCRModelOrigin origin, PDFOCRModelState state, qint64 size)
{
    // The identifiers of the rows are made here (the manager's own form of an identifier is not what the rows pin)
    const QString profileId = profile == PDFOCRModelProfile::Fast ? QStringLiteral("fast") : (profile == PDFOCRModelProfile::Standard ? QStringLiteral("standard") : QStringLiteral("best"));
    PDFOCRModelInfo model;
    model.id = QStringLiteral("tesseract/%1/%2").arg(profileId, language);
    model.engineId = QStringLiteral("tesseract");
    model.name = name;
    model.language = language;
    model.profile = profile;
    model.origin = origin;
    model.state = state;
    model.size = size;
    return model;
}

std::vector<PDFOCRModelInfo> OCRLanguagesTest::createFrameModels()
{
    using Profile = PDFOCRModelProfile;
    using Origin = PDFOCRModelOrigin;
    using State = PDFOCRModelState;

    // Sizes in units of 0.1 MB of the frame (the rows count them, they format nothing)
    return {
        createModel(QStringLiteral("Czech"), QStringLiteral("ces"), Profile::Fast, Origin::BuiltIn, State::BuiltIn, 14),
        createModel(QStringLiteral("English"), QStringLiteral("eng"), Profile::Fast, Origin::BuiltIn, State::BuiltIn, 16),
        createModel(QStringLiteral("German"), QStringLiteral("deu"), Profile::Fast, Origin::BuiltIn, State::BuiltIn, 7),
        createModel(QStringLiteral("German"), QStringLiteral("deu"), Profile::Best, Origin::Downloaded, State::Installed, 152),
        createModel(QStringLiteral("French"), QStringLiteral("fra"), Profile::Fast, Origin::None, State::Available, 11),
        createModel(QStringLiteral("French"), QStringLiteral("fra"), Profile::Best, Origin::Downloaded, State::UpdateAvailable, 148),
        createModel(QStringLiteral("Polish"), QStringLiteral("pol"), Profile::Fast, Origin::None, State::Downloading, 13),
        createModel(QStringLiteral("Latin"), QStringLiteral("lat"), Profile::Fast, Origin::None, State::Verifying, 10),
        createModel(QStringLiteral("Czech (custom)"), QStringLiteral("ces@import1"), Profile::Fast, Origin::Imported, State::Installed, 129),
        createModel(QStringLiteral("Orientation and script"), QStringLiteral("osd"), Profile::Fast, Origin::BuiltIn, State::BuiltIn, 29),
        createModel(QStringLiteral("Fraktur (German)"), QStringLiteral("deu_latf"), Profile::Best, Origin::None, State::Error, 161),
        createModel(QStringLiteral("English"), QStringLiteral("eng"), Profile::Standard, Origin::None, State::Available, 42)
    };
}

QStringList OCRLanguagesTest::getIds(const std::vector<PDFOCRModelInfo>& models)
{
    QStringList ids;
    for (const PDFOCRModelInfo& model : models)
    {
        ids << model.id;
    }
    return ids;
}

void OCRLanguagesTest::searchMatchesNameAndCode()
{
    // "Name or code, for example Czech or ces": a substring of the name or of the code, whatever its case; trimmed
    const std::vector<PDFOCRModelInfo> models = createFrameModels();
    PDFOCRModelViewFilter filter;

    filter.search = QStringLiteral("czech");
    QCOMPARE(getIds(PDFOCRModelView::filter(models, filter)), QStringList({ QStringLiteral("tesseract/fast/ces"), QStringLiteral("tesseract/fast/ces@import1") }));
    filter.search = QStringLiteral("  DEU ");
    QCOMPARE(getIds(PDFOCRModelView::filter(models, filter)), QStringList({ QStringLiteral("tesseract/fast/deu"), QStringLiteral("tesseract/best/deu"), QStringLiteral("tesseract/best/deu_latf") }));
    filter.search = QStringLiteral("fraktur");
    QCOMPARE(getIds(PDFOCRModelView::filter(models, filter)), QStringList({ QStringLiteral("tesseract/best/deu_latf") }));
    filter.search = QStringLiteral("xyz");
    QVERIFY(PDFOCRModelView::filter(models, filter).empty());
    filter.search = QStringLiteral("   ");
    QCOMPARE(PDFOCRModelView::filter(models, filter).size(), models.size());

    // The search is bounded: only its first MAXIMUM_SEARCH_LENGTH characters are read
    QCOMPARE(PDFOCRModelView::normalizeSearch(QString(PDFOCRModelView::MAXIMUM_SEARCH_LENGTH + 10, QLatin1Char('A'))), QString(PDFOCRModelView::MAXIMUM_SEARCH_LENGTH, QLatin1Char('a')));
    QCOMPARE(PDFOCRModelView::normalizeSearch(QStringLiteral("  Czech ")), QStringLiteral("czech"));
}

void OCRLanguagesTest::filterModels()
{
    // Frame convert-ocr-languages-menus, the list Models: All models, Fast, Standard, Quality
    const std::vector<PDFOCRModelInfo> models = createFrameModels();
    PDFOCRModelViewFilter filter;
    QCOMPARE(PDFOCRModelView::filter(models, filter).size(), size_t(12));
    filter.profile = PDFOCRModelViewProfile::Fast;
    QCOMPARE(PDFOCRModelView::filter(models, filter).size(), size_t(8));
    filter.profile = PDFOCRModelViewProfile::Standard;
    QCOMPARE(getIds(PDFOCRModelView::filter(models, filter)), QStringList({ QStringLiteral("tesseract/standard/eng") }));
    filter.profile = PDFOCRModelViewProfile::Quality;
    QCOMPARE(getIds(PDFOCRModelView::filter(models, filter)), QStringList({ QStringLiteral("tesseract/best/deu"), QStringLiteral("tesseract/best/fra"), QStringLiteral("tesseract/best/deu_latf") }));

    // The two filters and the search hold together
    filter.search = QStringLiteral("deu");
    filter.state = PDFOCRModelViewState::Error;
    QCOMPARE(getIds(PDFOCRModelView::filter(models, filter)), QStringList({ QStringLiteral("tesseract/best/deu_latf") }));
}

void OCRLanguagesTest::filterState()
{
    // Frame convert-ocr-languages-menus, the list State. Counted on the table of the frame by hand: built-in 4 (ces,
    // eng, deu Fast, osd); installed 3 (deu Quality, fra Quality with its update, the imported one); usable 7;
    // available 2 (fra Fast, eng Standard); update 1; downloading 2 (pol, and lat that is being verified); error 1.
    const std::vector<PDFOCRModelInfo> models = createFrameModels();
    const std::vector<std::pair<PDFOCRModelViewState, size_t>> expected = { { PDFOCRModelViewState::All, 12 }, { PDFOCRModelViewState::InstalledAndBuiltIn, 7 },
                                                                            { PDFOCRModelViewState::BuiltIn, 4 }, { PDFOCRModelViewState::Installed, 3 },
                                                                            { PDFOCRModelViewState::Available, 2 }, { PDFOCRModelViewState::UpdateAvailable, 1 },
                                                                            { PDFOCRModelViewState::Downloading, 2 }, { PDFOCRModelViewState::Error, 1 } };
    for (const auto& [state, count] : expected)
    {
        PDFOCRModelViewFilter filter;
        filter.state = state;
        QVERIFY2(PDFOCRModelView::filter(models, filter).size() == count, qPrintable(QString::number(int(state))));
    }

    PDFOCRModelViewFilter update;
    update.state = PDFOCRModelViewState::UpdateAvailable;
    QCOMPARE(getIds(PDFOCRModelView::filter(models, update)), QStringList({ QStringLiteral("tesseract/best/fra") }));

    // An incompatible model is an error of the list
    PDFOCRModelInfo incompatible = createModel(QStringLiteral("Old"), QStringLiteral("old"), PDFOCRModelProfile::Fast, PDFOCRModelOrigin::Imported, PDFOCRModelState::Incompatible, 1);
    PDFOCRModelViewFilter error;
    error.state = PDFOCRModelViewState::Error;
    QVERIFY(PDFOCRModelView::matches(incompatible, error));
    PDFOCRModelViewFilter usable;
    usable.state = PDFOCRModelViewState::InstalledAndBuiltIn;
    QVERIFY(!PDFOCRModelView::matches(incompatible, usable));
}

void OCRLanguagesTest::filterKeepsOrderAndBound()
{
    // The rows keep the order of the list, and a list longer than the bound is cut (a folder of the user with
    // thousands of files does not make the dialog walk them all per change)
    std::vector<PDFOCRModelInfo> models;
    for (int i = 0; i < PDFOCRModelView::MAXIMUM_MODELS + 5; ++i)
    {
        models.push_back(createModel(QStringLiteral("Language %1").arg(i), QStringLiteral("l%1").arg(i), PDFOCRModelProfile::Fast, PDFOCRModelOrigin::Imported, PDFOCRModelState::Installed, 1));
    }
    const std::vector<PDFOCRModelInfo> rows = PDFOCRModelView::filter(models, PDFOCRModelViewFilter());
    QCOMPARE(rows.size(), size_t(PDFOCRModelView::MAXIMUM_MODELS));

    // FX13a (R13a note): the WHOLE order - every row is the model of the same place in the list
    for (size_t i = 0; i < rows.size(); ++i)
    {
        QCOMPARE(rows[i].id, models[i].id);
    }
}

void OCRLanguagesTest::buttonsOfOneModel()
{
    using Profile = PDFOCRModelProfile;
    using Origin = PDFOCRModelOrigin;
    using State = PDFOCRModelState;

    // What each button may do with one model: download, update, cancel, retry, remove - in this order
    struct Row
    {
        Origin origin;
        State state;
        bool expected[5];
    };
    const Row rows[] = {
        { Origin::BuiltIn, State::BuiltIn, { false, false, false, false, false } },                 // a built-in model is never removed
        { Origin::None, State::Available, { true, false, false, false, false } },
        { Origin::Downloaded, State::Installed, { false, false, false, false, true } },
        { Origin::Downloaded, State::UpdateAvailable, { false, true, false, false, true } },
        { Origin::None, State::Downloading, { false, false, true, false, false } },
        { Origin::Downloaded, State::Downloading, { false, false, true, false, false } },           // an update in work is not removed
        { Origin::None, State::Verifying, { false, false, false, false, false } },                  // its file is complete: nothing to cancel
        { Origin::Downloaded, State::Verifying, { false, false, false, false, false } },
        { Origin::None, State::Error, { false, false, false, true, false } },
        { Origin::Downloaded, State::Error, { false, false, false, true, true } },
        { Origin::Imported, State::Installed, { false, false, false, false, true } },
        { Origin::Imported, State::Error, { false, false, false, false, true } },                   // nothing of the catalog to download again
        { Origin::Imported, State::Incompatible, { false, false, false, false, true } }
    };
    for (const Row& row : rows)
    {
        const PDFOCRModelInfo model = createModel(QStringLiteral("Model"), QStringLiteral("mod"), Profile::Fast, row.origin, row.state, 1);
        const QByteArray name = QStringLiteral("origin %1 state %2").arg(int(row.origin)).arg(int(row.state)).toLatin1();
        QVERIFY2(PDFOCRModelView::canDownload(model) == row.expected[0], name.constData());
        QVERIFY2(PDFOCRModelView::canUpdate(model) == row.expected[1], name.constData());
        QVERIFY2(PDFOCRModelView::canCancelDownload(model) == row.expected[2], name.constData());
        QVERIFY2(PDFOCRModelView::canRetry(model) == row.expected[3], name.constData());
        QVERIFY2(PDFOCRModelView::canRemove(model) == row.expected[4], name.constData());
    }
}

void OCRLanguagesTest::buttonsOfASelection()
{
    const std::vector<PDFOCRModelInfo> models = createFrameModels();

    // Nothing selected: nothing enabled
    const PDFOCRModelViewActions none = PDFOCRModelView::getActions(models, QStringList());
    QCOMPARE(none.selectedModels, 0);
    QVERIFY(none.downloadIds.isEmpty() && none.updateIds.isEmpty() && none.cancelIds.isEmpty() && none.retryIds.isEmpty() && none.removeIds.isEmpty());

    // Frame convert-ocr-languages-download: French Fast + French Quality selected - "2 models selected, 15.9 MB";
    // Download and Update enabled; "Download 15.9 MB" (1.1 + 14.8)
    const PDFOCRModelViewActions french = PDFOCRModelView::getActions(models, { QStringLiteral("tesseract/fast/fra"), QStringLiteral("tesseract/best/fra") });
    QCOMPARE(french.selectedModels, 2);
    QCOMPARE(french.selectedBytes, qint64(159));
    QCOMPARE(french.downloadIds, QStringList({ QStringLiteral("tesseract/fast/fra") }));
    QCOMPARE(french.updateIds, QStringList({ QStringLiteral("tesseract/best/fra") }));
    QCOMPARE(french.downloadBytes, qint64(159));
    QVERIFY(french.cancelIds.isEmpty() && french.retryIds.isEmpty());
    QCOMPARE(french.removeIds, QStringList({ QStringLiteral("tesseract/best/fra") }));

    // Frame convert-ocr-languages-remove: German Quality + Czech (custom) - "2 models selected, 28.1 MB" (15.2 + 12.9)
    const PDFOCRModelViewActions removal = PDFOCRModelView::getActions(models, { QStringLiteral("tesseract/fast/ces@import1"), QStringLiteral("tesseract/best/deu") });
    QCOMPARE(removal.removeIds, QStringList({ QStringLiteral("tesseract/best/deu"), QStringLiteral("tesseract/fast/ces@import1") }));
    QCOMPARE(removal.removeBytes, qint64(281));
    QCOMPARE(removal.downloadBytes, qint64(0));
    QVERIFY(removal.downloadIds.isEmpty() && removal.updateIds.isEmpty());

    // A built-in model in the selection is counted and never removed; an identifier that is no model is ignored;
    // the download in work can be canceled, the failed one tried again (its bytes count as a download)
    const PDFOCRModelViewActions mixed = PDFOCRModelView::getActions(models, { QStringLiteral("tesseract/fast/ces"), QStringLiteral("tesseract/fast/pol"), QStringLiteral("tesseract/best/deu_latf"),
                                                                               QStringLiteral("tesseract/fast/nothing") });
    QCOMPARE(mixed.selectedModels, 3);
    QCOMPARE(mixed.selectedBytes, qint64(14 + 13 + 161));
    QVERIFY(mixed.removeIds.isEmpty());
    QCOMPARE(mixed.cancelIds, QStringList({ QStringLiteral("tesseract/fast/pol") }));
    QCOMPARE(mixed.retryIds, QStringList({ QStringLiteral("tesseract/best/deu_latf") }));
    QCOMPARE(mixed.downloadBytes, qint64(161));
}

void OCRLanguagesTest::runtimeRefusals()
{
    using Refusal = PDFOCRRuntimeRefusal;

    // The entries the language manager changes the models by and their refusals in the order of the contract: the end
    // of the application first, then a recognition that is prepared or runs (an import and a removal are refused;
    // canceling a download and hiding a model are not), then a work of the manager that runs (Busy). Package LANG has
    // built the entries: where K12's row saw NotBuiltYet, the entry starts now (its work is the row's temporary folder).
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LanguagesTestRuntime test(directory.path());
    QVERIFY(test.prepare({}, getTimeLimit()));
    PDFOCRRuntime* runtime = test.runtime.get();
    QVERIFY(!runtime->isDownloading());
    QVERIFY(!runtime->isModelWorkRunning());
    QCOMPARE(runtime->getDownloadProgress().models, 0);
    const QString missingFile = directory.filePath(QStringLiteral("missing/ces_custom.traineddata"));

    QObject holder;
    runtime->acquireRecognitionLease(&holder);
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);
    QCOMPARE(runtime->importModel(missingFile, QStringLiteral("tesseract"), PDFOCRModelProfile::Fast), Refusal::RecognitionActive);
    QCOMPARE(runtime->removeUserModels({ QStringLiteral("tesseract/best/deu") }), Refusal::RecognitionActive);
    QCOMPARE(runtime->cancelDownloads(QStringList()), Refusal::None);
    QVERIFY(!runtime->isModelWorkRunning());
    runtime->releaseRecognitionLease(&holder);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);

    // One work at a time: while the import of a missing file runs, the other works are Busy (a download is not)
    QCOMPARE(runtime->importModel(missingFile, QStringLiteral("tesseract"), PDFOCRModelProfile::Fast), Refusal::None);
    QVERIFY(runtime->isModelWorkRunning());
    QCOMPARE(runtime->importModel(missingFile, QStringLiteral("tesseract"), PDFOCRModelProfile::Fast), Refusal::Busy);
    QCOMPARE(runtime->removeUserModels({ QStringLiteral("tesseract/best/deu") }), Refusal::Busy);
    QCOMPARE(runtime->setModelsHidden({ QStringLiteral("tesseract/best/deu") }, true), Refusal::Busy);
    QTRY_VERIFY_WITH_TIMEOUT(test.imports == 1, getTimeLimit());
    QVERIFY(!runtime->isModelWorkRunning());
    QCOMPARE(test.importError.code, PDFOCRErrorCode::MissingModel);

    // A request over the bound of one request changes nothing
    QStringList tooMany;
    for (int i = 0; i <= PDFOCRRuntime::MAXIMUM_MODELS_PER_REQUEST; ++i)
    {
        tooMany << QStringLiteral("tesseract/fast/l%1").arg(i);
    }
    // FX13a: refused with a sentence of its own that names the bound (not "the settings of the recognition")
    QCOMPARE(runtime->setModelsHidden(tooMany, true), Refusal::TooManyModels);
    QVERIFY(!runtime->isModelWorkRunning());
    QVERIFY(PDFOCRRuntime::getRefusalText(Refusal::TooManyModels).contains(QString::number(PDFOCRRuntime::MAXIMUM_MODELS_PER_REQUEST)));
    QVERIFY(PDFOCRRuntime::getRefusalText(Refusal::TooManyModels) != PDFOCRRuntime::getRefusalText(Refusal::InvalidConfiguration));

    runtime->shutdown();
    QCOMPARE(runtime->importModel(QStringLiteral("/data/ces_custom.traineddata"), QStringLiteral("tesseract"), PDFOCRModelProfile::Fast), Refusal::ShutDown);
    QCOMPARE(runtime->removeUserModels({ QStringLiteral("tesseract/best/deu") }), Refusal::ShutDown);
    QCOMPARE(runtime->cancelDownloads(QStringList()), Refusal::ShutDown);
    QCOMPARE(runtime->setModelsHidden({ QStringLiteral("tesseract/best/deu") }, true), Refusal::ShutDown);

    // Every refusal has its sentence
    QVERIFY(!PDFOCRRuntime::getRefusalText(Refusal::Busy).isEmpty());
    QVERIFY(PDFOCRRuntime::getRefusalText(Refusal::Busy) != PDFOCRRuntime::getRefusalText(Refusal::RecognitionActive));
}

// -------------------------------------------------------------------------
// Package LANG
// -------------------------------------------------------------------------

void OCRLanguagesTest::initTestCase()
{
    // A runtime knows its default folders from its construction: they point into a folder of the program, so no row
    // ever reads or writes the folders of the user (every row sets its own folders before anything is read)
    QVERIFY(m_environmentDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_environmentDirectory.filePath(QStringLiteral("default-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_environmentDirectory.filePath(QStringLiteral("default-built-in")).toUtf8());
}

void OCRLanguagesTest::cleanupTestCase()
{
    // Nothing was written into the default folders
    QVERIFY(!QFileInfo::exists(m_environmentDirectory.filePath(QStringLiteral("default-user"))));
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

int OCRLanguagesTest::getTimeLimit()
{
    bool isNumber = false;
    const double factor = qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble(&isNumber);
    return int(15000 * (isNumber && factor > 0 ? factor : 1.0));
}

bool OCRLanguagesTest::writeFile(const QString& fileName, const QByteArray& data)
{
    QFile file(fileName);
    return QDir().mkpath(QFileInfo(fileName).absolutePath()) && file.open(QFile::WriteOnly | QFile::Truncate) && file.write(data) == data.size();
}

QByteArray OCRLanguagesTest::createBody(int size, char seed)
{
    QByteArray body(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
    {
        body[i] = char(seed + (i % 31));
    }
    return body;
}

void OCRLanguagesTest::boundsArePureFunctions()
{
    using Manager = PDFOCRModelManager;

    // The bounds of the runtime are the values the manager applies (one value each)
    QCOMPARE(Manager::MAXIMUM_MODEL_BYTES, PDFOCRRuntime::MAXIMUM_MODEL_BYTES);
    QCOMPARE(Manager::MAXIMUM_MODEL_BYTES, qint64(256) * 1024 * 1024);
    QCOMPARE(Manager::MAXIMUM_DOWNLOAD_REDIRECTS, PDFOCRRuntime::MAXIMUM_DOWNLOAD_REDIRECTS);
    QCOMPARE(Manager::MAXIMUM_DOWNLOAD_REDIRECTS, 5);

    // A download: the size of the catalog is the bound; an entry without a size stops at the bound of a model
    QVERIFY(Manager::isDownloadWithinBound(0, 10));
    QVERIFY(Manager::isDownloadWithinBound(10, 10));
    QVERIFY(!Manager::isDownloadWithinBound(11, 10));
    QVERIFY(!Manager::isDownloadWithinBound(-1, 10));
    QVERIFY(Manager::isDownloadWithinBound(Manager::MAXIMUM_MODEL_BYTES, 0));
    QVERIFY(!Manager::isDownloadWithinBound(Manager::MAXIMUM_MODEL_BYTES + 1, 0));
    QVERIFY(!Manager::isDownloadWithinBound(Manager::MAXIMUM_MODEL_BYTES + 1, -1));

    // The redirects: the first to the fifth to https; the sixth, plain http, an invalid address never
    const QUrl https(QStringLiteral("https://models.test/next"));
    QVERIFY(!Manager::isRedirectAllowed(0, https, false));
    QVERIFY(Manager::isRedirectAllowed(1, https, false));
    QVERIFY(Manager::isRedirectAllowed(5, https, false));
    QVERIFY(!Manager::isRedirectAllowed(6, https, false));
    QVERIFY(!Manager::isRedirectAllowed(1, QUrl(QStringLiteral("http://models.test/next")), false));
    QVERIFY(!Manager::isRedirectAllowed(1, QUrl(QStringLiteral("http://models.test/next")), true));
    QVERIFY(!Manager::isRedirectAllowed(1, QUrl(QStringLiteral("ftp://models.test/next")), true));
    QVERIFY(!Manager::isRedirectAllowed(1, QUrl(), false));
    QVERIFY(Manager::isRedirectAllowed(1, QUrl(QStringLiteral("http://127.0.0.1:8080/next")), true));
    QVERIFY(!Manager::isRedirectAllowed(1, QUrl(QStringLiteral("http://127.0.0.1:8080/next")), false));

    // An import: at most the bound of a model
    QVERIFY(Manager::isImportSizeAllowed(0));
    QVERIFY(Manager::isImportSizeAllowed(Manager::MAXIMUM_MODEL_BYTES));
    QVERIFY(!Manager::isImportSizeAllowed(Manager::MAXIMUM_MODEL_BYTES + 1));
    QVERIFY(!Manager::isImportSizeAllowed(-1));
}

void OCRLanguagesTest::downloadInstallsVerifiedModel()
{
    // A body of the size and the SHA-256 of the catalog, in four chunks: installed under the final name with its hash,
    // the list follows by modelsRefreshed (Installed), nothing is left in the downloads
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(4000, 'a');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xaa"), QStringLiteral("Test A"), PDFOCRModelProfile::Fast, body);
    LanguagesTestRuntime test(directory.path());
    pdftest::OcrTestResponse response;
    response.body = body;
    response.chunks = 4;
    test.network.setResponse(QUrl(entry.url), response);
    QVERIFY(test.prepare({ entry }, getTimeLimit()));
    QCOMPARE(test.model(entry.id)->state, PDFOCRModelState::Available);

    const int refreshes = test.refreshes;
    test.runtime->downloadModels({ entry.id });
    QVERIFY(test.runtime->isDownloading());
    QCOMPARE(test.runtime->getDownloadProgress().models, 1);
    QCOMPARE(test.runtime->getDownloadProgress().totalBytes, qint64(body.size()));

    QTRY_VERIFY_WITH_TIMEOUT(!test.finishedDownloads.isEmpty() && test.refreshes > refreshes, getTimeLimit());
    QCOMPARE(test.finishedDownloads, QStringList({ entry.id }));
    QCOMPARE(test.downloadSuccesses, QList<bool>({ true }));
    QTRY_VERIFY_WITH_TIMEOUT(test.model(entry.id)->state == PDFOCRModelState::Installed, getTimeLimit());
    const PDFOCRModelInfo model = *test.model(entry.id);
    QCOMPARE(model.origin, PDFOCRModelOrigin::Downloaded);
    QVERIFY(model.catalogVerified);
    QCOMPARE(QDir::cleanPath(model.path), QDir::cleanPath(test.getTargetPath(QStringLiteral("xaa"))));

    QFile file(test.getTargetPath(QStringLiteral("xaa")));
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(file.readAll(), body);
    QVERIFY(test.getDownloadLeftovers().isEmpty());
    QVERIFY(!test.runtime->isDownloading());
    QCOMPARE(test.runtime->getDownloadProgress().models, 0);
    QCOMPARE(test.network.getRequestedUrls(), QStringList({ entry.url }));
}

void OCRLanguagesTest::failedDownloadLeavesNothing_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<bool>("hasOldVersion");
    QTest::addColumn<QString>("message");

    // The sentences of the model manager (pdfocrmodelmanager.cpp); each failure also over a working older version
    for (const bool hasOldVersion : { false, true })
    {
        const char* suffix = hasOldVersion ? " over an older version" : "";
        QTest::newRow(qPrintable(QStringLiteral("truncated body%1").arg(QLatin1String(suffix)))) << QStringLiteral("truncated") << hasOldVersion << QStringLiteral("bytes were expected");
        QTest::newRow(qPrintable(QStringLiteral("wrong hash%1").arg(QLatin1String(suffix)))) << QStringLiteral("hash") << hasOldVersion << QStringLiteral("Checksum of the downloaded file does not match the catalog.");
        QTest::newRow(qPrintable(QStringLiteral("larger than the catalog%1").arg(QLatin1String(suffix)))) << QStringLiteral("larger") << hasOldVersion << QStringLiteral("larger than declared in the catalog");
        QTest::newRow(qPrintable(QStringLiteral("network error%1").arg(QLatin1String(suffix)))) << QStringLiteral("error") << hasOldVersion << QStringLiteral("Host models.test not found");
        QTest::newRow(qPrintable(QStringLiteral("six redirects%1").arg(QLatin1String(suffix)))) << QStringLiteral("redirects") << hasOldVersion << QStringLiteral("redirected more than 5 times");
        QTest::newRow(qPrintable(QStringLiteral("redirect to http%1").arg(QLatin1String(suffix)))) << QStringLiteral("http") << hasOldVersion << QStringLiteral("redirected more than 5 times");
    }
}

void OCRLanguagesTest::failedDownloadLeavesNothing()
{
    QFETCH(QString, kind);
    QFETCH(bool, hasOldVersion);
    QFETCH(QString, message);

    // The catalog wants 4 000 bytes of a known hash; the network answers something else. Nothing is left under the final
    // name or in the downloads, a working older version keeps its bytes and stays usable, a new model is in the state
    // Error with the reason of the manager.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(4000, 'a');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xab"), QStringLiteral("Test B"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.body = body;
    response.chunks = 3;
    if (kind == QStringLiteral("truncated"))
    {
        response.body = body.left(3000);
    }
    else if (kind == QStringLiteral("hash"))
    {
        response.body = createBody(4000, 'b');
    }
    else if (kind == QStringLiteral("larger"))
    {
        response.body = body + QByteArray(100, 'x');
    }
    else if (kind == QStringLiteral("error"))
    {
        response.kind = pdftest::OcrTestResponse::Kind::Error;
    }
    else if (kind == QStringLiteral("redirects"))
    {
        response.redirects = 6;
    }
    else if (kind == QStringLiteral("http"))
    {
        response.redirects = 1;
        response.redirectScheme = QStringLiteral("http");
    }

    LanguagesTestRuntime test(directory.path());
    test.network.setResponse(QUrl(entry.url), response);
    const QString targetPath = test.getTargetPath(QStringLiteral("xab"));
    const QByteArray oldBody = createBody(3500, 'o');
    if (hasOldVersion)
    {
        // An installed older version: the file with its own hash (the catalog has another one: an update)
        QVERIFY(writeFile(targetPath, oldBody));
        QVERIFY(writeFile(targetPath + QStringLiteral(".sha256"), QCryptographicHash::hash(oldBody, QCryptographicHash::Sha256).toHex()));
    }
    QVERIFY(test.prepare({ entry }, getTimeLimit()));
    QCOMPARE(test.model(entry.id)->state, hasOldVersion ? PDFOCRModelState::UpdateAvailable : PDFOCRModelState::Available);

    test.runtime->downloadModels({ entry.id });
    QTRY_VERIFY_WITH_TIMEOUT(!test.finishedDownloads.isEmpty(), getTimeLimit());
    QCOMPARE(test.downloadSuccesses, QList<bool>({ false }));
    QVERIFY2(test.downloadMessages.front().contains(message), qPrintable(test.downloadMessages.front()));
    QTRY_VERIFY_WITH_TIMEOUT(!test.runtime->isModelRefreshRunning() && !test.runtime->isDownloading(), getTimeLimit());
    QVERIFY(test.getDownloadLeftovers().isEmpty());
    QVERIFY(!QFileInfo::exists(targetPath + QStringLiteral(".new")));
    QVERIFY(!QFileInfo::exists(targetPath + QStringLiteral(".old")));

    if (hasOldVersion)
    {
        QFile file(targetPath);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), oldBody);
        QVERIFY(test.model(entry.id)->isUsable());
    }
    else
    {
        QVERIFY(!QFileInfo::exists(targetPath));
        QCOMPARE(test.model(entry.id)->state, PDFOCRModelState::Error);
        QVERIFY(test.model(entry.id)->errorMessage.contains(message));
    }

    // Six redirects: the manager has followed five and refused the sixth
    if (kind == QStringLiteral("redirects"))
    {
        QCOMPARE(test.network.getReplies().size(), size_t(1));
    }
}

void OCRLanguagesTest::redirectsUpToTheBound()
{
    // Five redirects to https are followed (each allowed by the manager), the body is installed
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(2000, 'r');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xac"), QStringLiteral("Test C"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.body = body;
    response.redirects = 5;
    LanguagesTestRuntime test(directory.path());
    test.network.setResponse(QUrl(entry.url), response);
    QVERIFY(test.prepare({ entry }, getTimeLimit()));

    test.runtime->downloadModels({ entry.id });
    QPointer<pdftest::OcrTestReply> reply;
    QTRY_VERIFY_WITH_TIMEOUT((reply = test.network.getLastReply()) != nullptr, getTimeLimit());
    QTRY_VERIFY_WITH_TIMEOUT(!test.finishedDownloads.isEmpty(), getTimeLimit());
    QCOMPARE(test.downloadSuccesses, QList<bool>({ true }));
    if (reply)
    {
        QCOMPARE(reply->getRedirectsFollowed(), 5);
    }
    QTRY_VERIFY_WITH_TIMEOUT(test.model(entry.id)->state == PDFOCRModelState::Installed, getTimeLimit());
}

void OCRLanguagesTest::cancelLeavesNothing()
{
    // A body that never ends: its progress is the bytes received of the size of the catalog; Cancel Download aborts it,
    // the temporary file goes, nothing is installed
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(4000, 'e');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xad"), QStringLiteral("Test D"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(1000);
    LanguagesTestRuntime test(directory.path());
    test.network.setResponse(QUrl(entry.url), response);
    QVERIFY(test.prepare({ entry }, getTimeLimit()));

    test.runtime->downloadModels({ entry.id });
    QTRY_VERIFY_WITH_TIMEOUT(test.network.getLastReply() && test.network.getLastReply()->getDelivered() == 1000, getTimeLimit());
    const PDFOCRRuntime::DownloadProgress progress = test.runtime->getDownloadProgress();
    QCOMPARE(progress.models, 1);
    QCOMPARE(progress.receivedBytes, qint64(1000));
    QCOMPARE(progress.totalBytes, qint64(4000));
    QCOMPARE(test.getDownloadLeftovers().size(), 1);

    QCOMPARE(test.runtime->cancelDownloads({ entry.id }), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(!test.finishedDownloads.isEmpty(), getTimeLimit());
    QCOMPARE(test.downloadSuccesses, QList<bool>({ false }));
    QCOMPARE(test.downloadMessages, QStringList({ QStringLiteral("Download was canceled.") }));
    QCOMPARE(test.network.getReplies().size(), size_t(1));
    QVERIFY(test.getDownloadLeftovers().isEmpty());
    QVERIFY(!QFileInfo::exists(test.getTargetPath(QStringLiteral("xad"))));
    QVERIFY(!test.runtime->isDownloading());
}

void OCRLanguagesTest::stateSignalsAreCoalesced()
{
    // Fifty chunks of the network in one turn of the event loop (each a progress and a state of the manager) are ONE
    // modelStatesChanged of the runtime: at most one per STATE_SIGNAL_INTERVAL
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(10000, 's');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xae"), QStringLiteral("Test E"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(100);
    LanguagesTestRuntime test(directory.path());
    test.network.setResponse(QUrl(entry.url), response);
    QVERIFY(test.prepare({ entry }, getTimeLimit()));

    test.runtime->downloadModels({ entry.id });
    QTRY_VERIFY_WITH_TIMEOUT(test.network.getLastReply() && test.network.getLastReply()->getDelivered() == 100, getTimeLimit());
    QTRY_VERIFY_WITH_TIMEOUT(test.stateSignals > 0, getTimeLimit());
    QTest::qWait(3 * PDFOCRRuntime::STATE_SIGNAL_INTERVAL);

    const int before = test.stateSignals;
    test.network.getLastReply()->deliver(body.mid(100, 5000), 50);
    QCOMPARE(test.stateSignals, before);
    QTRY_VERIFY_WITH_TIMEOUT(test.stateSignals > before, getTimeLimit());
    QTest::qWait(3 * PDFOCRRuntime::STATE_SIGNAL_INTERVAL);
    QCOMPARE(test.stateSignals, before + 1);
    QCOMPARE(test.runtime->getDownloadProgress().receivedBytes, qint64(5100));

    test.runtime->cancelDownloads(QStringList());
    QTRY_VERIFY_WITH_TIMEOUT(!test.finishedDownloads.isEmpty(), getTimeLimit());
}

void OCRLanguagesTest::downloadBesideRecognition()
{
    // A download only adds files: it is not refused while a recognition is prepared or runs (a run works on its resolved
    // set), the model is installed beside it
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(1500, 'd');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xaf"), QStringLiteral("Test F"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.body = body;
    LanguagesTestRuntime test(directory.path());
    test.network.setResponse(QUrl(entry.url), response);
    QVERIFY(test.prepare({ entry }, getTimeLimit()));

    QObject holder;
    test.runtime->acquireRecognitionLease(&holder);
    QVERIFY(!test.runtime->isModelManagementAllowed());
    test.runtime->downloadModels({ entry.id });
    QTRY_VERIFY_WITH_TIMEOUT(!test.finishedDownloads.isEmpty(), getTimeLimit());
    QCOMPARE(test.downloadSuccesses, QList<bool>({ true }));
    QTRY_VERIFY_WITH_TIMEOUT(test.model(entry.id)->state == PDFOCRModelState::Installed, getTimeLimit());
    test.runtime->releaseRecognitionLease(&holder);
}

void OCRLanguagesTest::importRunsOffTheThread()
{
    // "ces.traineddata" imported beside the built-in Czech: a model of its own ("ces@<import>", Imported, not verified by
    // the catalog) in a folder of its own; the built-in model stays as it was. The work runs off the thread: the call
    // returns at once, the end comes by modelImportFinished, the list by modelsRefreshed.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LanguagesTestRuntime test(directory.path());
    const QByteArray builtInBody = createBody(700, 'c');
    QVERIFY(writeFile(test.builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/ces.traineddata"), builtInBody));
    QVERIFY(test.prepare({}, getTimeLimit()));
    const QString builtInId = QStringLiteral("tesseract/fast/ces");
    QCOMPARE(test.model(builtInId)->state, PDFOCRModelState::BuiltIn);
    const QString builtInPath = test.model(builtInId)->path;

    const QByteArray importBody = createBody(900, 'i');
    const QString importFile = directory.filePath(QStringLiteral("import/ces.traineddata"));
    QVERIFY(writeFile(importFile, importBody));
    const int refreshes = test.refreshes;
    QCOMPARE(test.runtime->importModel(importFile, QString(), PDFOCRModelProfile::Fast), PDFOCRRuntimeRefusal::None);
    QVERIFY(test.runtime->isModelWorkRunning());
    QCOMPARE(test.imports, 0);

    QTRY_VERIFY_WITH_TIMEOUT(test.imports == 1 && test.refreshes > refreshes, getTimeLimit());
    QVERIFY2(!test.importError, qPrintable(test.importError.message));
    QVERIFY(test.importedModelId.startsWith(QStringLiteral("tesseract/custom/")));
    QVERIFY(test.importedModelId.endsWith(QStringLiteral("/ces")));
    QTRY_VERIFY_WITH_TIMEOUT(test.model(test.importedModelId).has_value(), getTimeLimit());
    const PDFOCRModelInfo imported = *test.model(test.importedModelId);
    QCOMPARE(imported.origin, PDFOCRModelOrigin::Imported);
    QCOMPARE(imported.state, PDFOCRModelState::Installed);
    QVERIFY(!imported.catalogVerified);
    QVERIFY(imported.language.startsWith(QStringLiteral("ces@")));
    QVERIFY(imported.path.startsWith(test.userDirectory));
    QFile copy(imported.path);
    QVERIFY(copy.open(QFile::ReadOnly));
    QCOMPARE(copy.readAll(), importBody);

    const PDFOCRModelInfo builtIn = *test.model(builtInId);
    QCOMPARE(builtIn.state, PDFOCRModelState::BuiltIn);
    QCOMPARE(builtIn.path, builtInPath);
    QFile builtInFile(builtInPath);
    QVERIFY(builtInFile.open(QFile::ReadOnly));
    QCOMPARE(builtInFile.readAll(), builtInBody);
    QVERIFY(!test.runtime->isModelWorkRunning());
}

void OCRLanguagesTest::importRefusals()
{
    // An import is refused while a recognition runs (the sentence of the runtime); a file that is no Tesseract model is
    // refused by the work before anything is copied
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LanguagesTestRuntime test(directory.path());
    QVERIFY(test.prepare({}, getTimeLimit()));
    const QString wrongFile = directory.filePath(QStringLiteral("import/ces.txt"));
    QVERIFY(writeFile(wrongFile, createBody(100, 'w')));

    QObject holder;
    test.runtime->acquireRecognitionLease(&holder);
    QCOMPARE(test.runtime->importModel(wrongFile, QString(), PDFOCRModelProfile::Fast), PDFOCRRuntimeRefusal::RecognitionActive);
    QVERIFY(!test.runtime->isModelWorkRunning());
    test.runtime->releaseRecognitionLease(&holder);

    QCOMPARE(test.runtime->importModel(wrongFile, QString(), PDFOCRModelProfile::Fast), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(test.imports == 1, getTimeLimit());
    QCOMPARE(test.importError.code, PDFOCRErrorCode::IncompatibleModel);
    QVERIFY(test.importError.message.contains(QStringLiteral(".traineddata")));
    QVERIFY(test.importedModelId.isEmpty());
    QVERIFY(!QFileInfo::exists(test.userDirectory + QStringLiteral("/tesseract/custom")));
}

void OCRLanguagesTest::removalChecksTheWholeRequest()
{
    // A request with a built-in model (or an unknown one) fails whole before anything is removed; the downloaded model
    // alone is removed off the thread, the list follows. Refused while a recognition runs.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(1200, 'm');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xag"), QStringLiteral("Test G"), PDFOCRModelProfile::Fast, body);
    LanguagesTestRuntime test(directory.path());
    QVERIFY(writeFile(test.builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/eng.traineddata"), createBody(300, 'b')));
    const QString targetPath = test.getTargetPath(QStringLiteral("xag"));
    QVERIFY(writeFile(targetPath, body));
    QVERIFY(writeFile(targetPath + QStringLiteral(".sha256"), entry.sha256.toLatin1()));
    QVERIFY(test.prepare({ entry }, getTimeLimit()));
    QCOMPARE(test.model(entry.id)->state, PDFOCRModelState::Installed);
    const QString builtInId = QStringLiteral("tesseract/fast/eng");
    QCOMPARE(test.model(builtInId)->state, PDFOCRModelState::BuiltIn);

    QObject holder;
    test.runtime->acquireRecognitionLease(&holder);
    QCOMPARE(test.runtime->removeUserModels({ entry.id }), PDFOCRRuntimeRefusal::RecognitionActive);
    test.runtime->releaseRecognitionLease(&holder);

    for (const QString& other : { builtInId, QStringLiteral("tesseract/fast/unknown") })
    {
        const int removals = test.removals;
        QCOMPARE(test.runtime->removeUserModels({ entry.id, other }), PDFOCRRuntimeRefusal::None);
        QTRY_VERIFY_WITH_TIMEOUT(test.removals == removals + 1, getTimeLimit());
        QVERIFY(test.removalError);
        QCOMPARE(test.removedCount, 0);
        QVERIFY(QFileInfo::exists(targetPath));
    }

    const int refreshes = test.refreshes;
    QCOMPARE(test.runtime->removeUserModels({ entry.id }), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(test.removals == 3 && test.refreshes > refreshes, getTimeLimit());
    QVERIFY2(!test.removalError, qPrintable(test.removalError.message));
    QCOMPARE(test.removedCount, 1);
    QVERIFY(!QFileInfo::exists(targetPath));
    QVERIFY(!QFileInfo::exists(targetPath + QStringLiteral(".sha256")));
    QTRY_VERIFY_WITH_TIMEOUT(test.model(entry.id)->state == PDFOCRModelState::Available, getTimeLimit());
    QCOMPARE(test.model(builtInId)->state, PDFOCRModelState::BuiltIn);
}

void OCRLanguagesTest::hideAndShow()
{
    // A hidden model stays in the list of the manager and leaves the language lists of the tools; the state file of the
    // user folder holds it (written off the thread); Show gives it back
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LanguagesTestRuntime test(directory.path());
    QVERIFY(writeFile(test.builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/eng.traineddata"), createBody(300, 'h')));
    QVERIFY(writeFile(test.builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/deu.traineddata"), createBody(300, 'g')));
    QVERIFY(test.prepare({}, getTimeLimit()));
    const QString id = QStringLiteral("tesseract/fast/eng");
    QCOMPARE(test.runtime->getModelManager()->getUsableLanguageModels(QStringLiteral("tesseract"), PDFOCRModelProfile::Fast, false).size(), size_t(2));

    int refreshes = test.refreshes;
    QCOMPARE(test.runtime->setModelsHidden({ id }, true), PDFOCRRuntimeRefusal::None);
    QVERIFY(test.runtime->isModelWorkRunning());
    QTRY_VERIFY_WITH_TIMEOUT(test.refreshes > refreshes && !test.runtime->isModelRefreshRunning(), getTimeLimit());
    QVERIFY(test.model(id)->isHidden);
    QCOMPARE(test.model(id)->state, PDFOCRModelState::BuiltIn);
    const std::vector<PDFOCRModelInfo> usable = test.runtime->getModelManager()->getUsableLanguageModels(QStringLiteral("tesseract"), PDFOCRModelProfile::Fast, false);
    QCOMPARE(usable.size(), size_t(1));
    QCOMPARE(usable.front().id, QStringLiteral("tesseract/fast/deu"));

    QFile state(test.userDirectory + QStringLiteral("/catalog/state.json"));
    QVERIFY(state.open(QFile::ReadOnly));
    QCOMPARE(QJsonDocument::fromJson(state.readAll()).object().value(QStringLiteral("hidden")).toArray(), QJsonArray({ id }));
    state.close();

    refreshes = test.refreshes;
    QCOMPARE(test.runtime->setModelsHidden({ id }, false), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(test.refreshes > refreshes && !test.runtime->isModelRefreshRunning(), getTimeLimit());
    QVERIFY(!test.model(id)->isHidden);
    QCOMPARE(test.runtime->getModelManager()->getUsableLanguageModels(QStringLiteral("tesseract"), PDFOCRModelProfile::Fast, false).size(), size_t(2));
}

void OCRLanguagesTest::shutdownEndsTheWork()
{
    // The end of the application under a download that runs: the download is aborted and its file removed, the runtime
    // emits nothing any more (the shutdown emits nothing), every entry answers ShutDown
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(3000, 'q');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xah"), QStringLiteral("Test H"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(500);
    LanguagesTestRuntime test(directory.path());
    test.network.setResponse(QUrl(entry.url), response);
    QVERIFY(test.prepare({ entry }, getTimeLimit()));

    test.runtime->downloadModels({ entry.id });
    QTRY_VERIFY_WITH_TIMEOUT(test.network.getLastReply() && test.network.getLastReply()->getDelivered() == 500, getTimeLimit());
    QPointer<pdftest::OcrTestReply> reply = test.network.getLastReply();
    const int stateSignals = test.stateSignals;
    const int refreshes = test.refreshes;

    test.runtime->shutdown();
    QVERIFY(reply && reply->getAborts() == 1);
    QVERIFY(!test.runtime->isDownloading());
    QVERIFY(test.getDownloadLeftovers().isEmpty());
    QTest::qWait(3 * PDFOCRRuntime::STATE_SIGNAL_INTERVAL);
    QVERIFY(test.finishedDownloads.isEmpty());
    QCOMPARE(test.stateSignals, stateSignals);
    QCOMPARE(test.refreshes, refreshes);
    QCOMPARE(test.runtime->cancelDownloads(QStringList()), PDFOCRRuntimeRefusal::ShutDown);
    QCOMPARE(test.runtime->setModelsHidden({ entry.id }, true), PDFOCRRuntimeRefusal::ShutDown);
}

// -------------------------------------------------------------------------
// Fix wave FX13a
// -------------------------------------------------------------------------

void OCRLanguagesTest::importEndFollowsTheList()
{
    // R13a-11, THE ORDER of (e) in pdfocrruntime.h: modelImportFinished comes after the modelsRefreshed of the refresh
    // that follows the import - a slot of the end (the dialog selects the imported model) finds the model in the list
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LanguagesTestRuntime test(directory.path());
    QVERIFY(test.prepare({}, getTimeLimit()));
    const QString importFile = directory.filePath(QStringLiteral("import/deu.traineddata"));
    QVERIFY(writeFile(importFile, createBody(600, 'd')));

    bool isInListAtTheEnd = false;
    int refreshesAtTheEnd = -1;
    bool isWorkRunningAtTheEnd = true;
    QObject context;
    LanguagesTestRuntime* testPointer = &test;
    connect(test.runtime.get(), &PDFOCRRuntime::modelImportFinished, &context, [&, testPointer](const PDFOCRError&, const QString& modelId)
    {
        isInListAtTheEnd = !modelId.isEmpty() && testPointer->model(modelId).has_value();
        refreshesAtTheEnd = testPointer->refreshes;
        isWorkRunningAtTheEnd = testPointer->runtime->isModelWorkRunning();
    });

    const int refreshes = test.refreshes;
    QCOMPARE(test.runtime->importModel(importFile, QString(), PDFOCRModelProfile::Fast), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(test.imports == 1, getTimeLimit());
    QVERIFY2(!test.importError, qPrintable(test.importError.message));
    QVERIFY(isInListAtTheEnd);
    QVERIFY(refreshesAtTheEnd > refreshes);
    QVERIFY(!isWorkRunningAtTheEnd);
}

void OCRLanguagesTest::removalEndFollowsTheList()
{
    // R13a-11: modelRemovalFinished comes after the refresh too - the removed model is no longer installed in the list
    // its slot reads
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(1300, 'r');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xai"), QStringLiteral("Test I"), PDFOCRModelProfile::Fast, body);
    LanguagesTestRuntime test(directory.path());
    const QString targetPath = test.getTargetPath(QStringLiteral("xai"));
    QVERIFY(writeFile(targetPath, body));
    QVERIFY(writeFile(targetPath + QStringLiteral(".sha256"), entry.sha256.toLatin1()));
    QVERIFY(test.prepare({ entry }, getTimeLimit()));
    QCOMPARE(test.model(entry.id)->state, PDFOCRModelState::Installed);

    std::optional<PDFOCRModelState> stateAtTheEnd;
    QObject context;
    LanguagesTestRuntime* testPointer = &test;
    const QString id = entry.id;
    connect(test.runtime.get(), &PDFOCRRuntime::modelRemovalFinished, &context, [&stateAtTheEnd, testPointer, id](const PDFOCRError&, int)
    {
        const std::optional<PDFOCRModelInfo> model = testPointer->model(id);
        stateAtTheEnd = model ? std::optional<PDFOCRModelState>(model->state) : std::nullopt;
    });

    QCOMPARE(test.runtime->removeUserModels({ entry.id }), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(test.removals == 1, getTimeLimit());
    QVERIFY2(!test.removalError, qPrintable(test.removalError.message));
    QVERIFY(stateAtTheEnd.has_value());
    QCOMPARE(*stateAtTheEnd, PDFOCRModelState::Available);
}

void OCRLanguagesTest::recognitionRefusedUnderARemoval()
{
    // R13a-5: while a removal runs (held here by the lock of the data directory, which its work takes - it waits for it,
    // pdfocrmodelmanager.cpp), a recognition does not start: PDFOCRRun::start and PDFOCRBatchJob::start are refused with
    // the sentence Busy before anything else is asked. After the end of the removal the same starts are refused only
    // for their own reasons (a plan without a ticket). A Hide / Show refuses no recognition.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(1100, 'k');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xaj"), QStringLiteral("Test J"), PDFOCRModelProfile::Fast, body);
    LanguagesTestRuntime test(directory.path());
    const QString targetPath = test.getTargetPath(QStringLiteral("xaj"));
    QVERIFY(writeFile(targetPath, body));
    QVERIFY(writeFile(targetPath + QStringLiteral(".sha256"), entry.sha256.toLatin1()));
    QVERIFY(test.prepare({ entry }, getTimeLimit()));
    PDFOCRRuntime* runtime = test.runtime.get();
    QCOMPARE(runtime->getRecognitionStartRefusal(), PDFOCRRuntimeRefusal::None);

    PDFOCRDocumentState state(nullptr);
    PDFOCRRun run(&state, runtime, nullptr);
    PDFOCRBatchJob job(runtime, nullptr);
    const QString busyText = PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::Busy);

    {
        QLockFile lock(test.userDirectory + QStringLiteral("/ocr.lock"));
        QVERIFY(lock.lock());
        QCOMPARE(runtime->removeUserModels({ entry.id }), PDFOCRRuntimeRefusal::None);
        QVERIFY(runtime->isModelImportOrRemovalRunning());
        QCOMPARE(runtime->getRecognitionStartRefusal(), PDFOCRRuntimeRefusal::Busy);

        const PDFOCRPartOutcome runOutcome = run.start(PDFOCRRunPlan());
        QCOMPARE(runOutcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(runOutcome.reason, busyText);
        QVERIFY(!run.isRunning());

        const PDFOCRPartOutcome batchOutcome = job.start(PDFOCRBatchPlan(), PDFOCRBatchExisting::Keep);
        QCOMPARE(batchOutcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(batchOutcome.reason, busyText);
        QVERIFY(!job.isRunning());
        QCOMPARE(runtime->getActiveRecognitionCount(), 0);
        QCOMPARE(test.removals, 0);
    }

    // The lock is free: the removal ends, the starts are refused for their own reasons now
    QTRY_VERIFY_WITH_TIMEOUT(test.removals == 1, getTimeLimit());
    QVERIFY2(!test.removalError, qPrintable(test.removalError.message));
    QCOMPARE(runtime->getRecognitionStartRefusal(), PDFOCRRuntimeRefusal::None);
    QVERIFY(run.start(PDFOCRRunPlan()).reason != busyText);
    QVERIFY(job.start(PDFOCRBatchPlan(), PDFOCRBatchExisting::Keep).reason != busyText);

    // Hide / Show changes no model file: no recognition is refused while it runs
    QCOMPARE(runtime->setModelsHidden({ entry.id }, true), PDFOCRRuntimeRefusal::None);
    QVERIFY(runtime->isModelWorkRunning());
    QCOMPARE(runtime->getRecognitionStartRefusal(), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(!runtime->isModelWorkRunning(), getTimeLimit());
}

void OCRLanguagesTest::canceledDownloadSentence()
{
    // R13b-5 (the crossing row): a download canceled while it is received or while it waits in the queue ends with the
    // ONE sentence of the manager (getDownloadCanceledText) - in downloadFinished and in the state of the model; a
    // download whose bytes fail the check of the catalog ends with its own reason, never with that sentence
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(3000, 'p');
    const PDFOCRCatalogEntry receiving = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xak"), QStringLiteral("Test K"), PDFOCRModelProfile::Fast, body);
    const PDFOCRCatalogEntry queued = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xal"), QStringLiteral("Test L"), PDFOCRModelProfile::Fast, body);
    PDFOCRCatalogEntry wrongHash = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xam"), QStringLiteral("Test M"), PDFOCRModelProfile::Fast, body);
    wrongHash.sha256 = QString(64, QLatin1Char('0'));
    pdftest::OcrTestResponse endless;
    endless.kind = pdftest::OcrTestResponse::Kind::Endless;
    endless.body = body.left(700);
    LanguagesTestRuntime test(directory.path());
    test.network.setResponse(QUrl(receiving.url), endless);
    test.network.setResponse(QUrl(queued.url), endless);
    pdftest::OcrTestResponse complete;
    complete.body = body;
    test.network.setResponse(QUrl(wrongHash.url), complete);
    QVERIFY(test.prepare({ receiving, queued, wrongHash }, getTimeLimit()));

    // One download at a time: the second waits in the queue
    test.manager()->setMaximumParallelDownloads(1);
    test.runtime->downloadModels({ receiving.id, queued.id });
    QTRY_VERIFY_WITH_TIMEOUT(test.network.getLastReply() && test.network.getLastReply()->getDelivered() == 700, getTimeLimit());
    QCOMPARE(test.runtime->cancelDownloads({ queued.id, receiving.id }), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(test.finishedDownloads.size() >= 2, getTimeLimit());
    const QString canceled = PDFOCRModelManager::getDownloadCanceledText();
    QVERIFY(!canceled.isEmpty());
    QCOMPARE(test.downloadMessages.mid(0, 2), QStringList({ canceled, canceled }));
    QTRY_VERIFY_WITH_TIMEOUT(test.model(receiving.id)->errorMessage == canceled, getTimeLimit());

    // A complete body with a wrong hash: its own reason
    test.runtime->downloadModels({ wrongHash.id });
    QTRY_VERIFY_WITH_TIMEOUT(test.finishedDownloads.size() == 3, getTimeLimit());
    QCOMPARE(test.downloadSuccesses.back(), false);
    QVERIFY(!test.downloadMessages.back().isEmpty());
    QVERIFY(test.downloadMessages.back() != canceled);
}

void OCRLanguagesTest::importCopyIsBounded()
{
    // R13a-10: the import makes ONE copy of the file of the user, read in chunks and stopped past the bound - a file
    // larger than the bound leaves no copy; an existing target is never replaced; the copy within the bound is the
    // file byte for byte. The import then installs that copy and records ITS hash. (The bound of the rows is 2 500
    // bytes instead of MAXIMUM_MODEL_BYTES: the rule is the same, the row stays within kilobytes.)
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(3000, 'b');
    const QString source = directory.filePath(QStringLiteral("source/ces.traineddata"));
    QVERIFY(writeFile(source, body));

    QString errorText;
    const QString tooLarge = directory.filePath(QStringLiteral("too-large.part"));
    QVERIFY(!PDFOCRModelManager::copyBounded(source, tooLarge, 2500, &errorText));
    QVERIFY(!errorText.isEmpty());
    QVERIFY(!QFileInfo::exists(tooLarge));

    const QString copy = directory.filePath(QStringLiteral("copy.part"));
    errorText.clear();
    QVERIFY2(PDFOCRModelManager::copyBounded(source, copy, 3000, &errorText), qPrintable(errorText));
    QFile copied(copy);
    QVERIFY(copied.open(QFile::ReadOnly));
    QCOMPARE(copied.readAll(), body);
    copied.close();

    const QString existing = directory.filePath(QStringLiteral("existing.part"));
    QVERIFY(writeFile(existing, QByteArray("mine")));
    QVERIFY(!PDFOCRModelManager::copyBounded(source, existing, 3000, &errorText));
    QFile kept(existing);
    QVERIFY(kept.open(QFile::ReadOnly));
    QCOMPARE(kept.readAll(), QByteArray("mine"));

    // The import installs the copy and records its hash; nothing is left in the downloads
    LanguagesTestRuntime test(directory.path());
    QVERIFY(test.prepare({}, getTimeLimit()));
    QCOMPARE(test.runtime->importModel(source, QString(), PDFOCRModelProfile::Fast), PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(test.imports == 1, getTimeLimit());
    QVERIFY2(!test.importError, qPrintable(test.importError.message));
    QTRY_VERIFY_WITH_TIMEOUT(test.model(test.importedModelId).has_value(), getTimeLimit());
    const QString installedPath = test.model(test.importedModelId)->path;
    QFile installed(installedPath);
    QVERIFY(installed.open(QFile::ReadOnly));
    QCOMPARE(installed.readAll(), body);
    QFile metadata(QFileInfo(installedPath).absolutePath() + QStringLiteral("/../import.json"));
    QVERIFY2(metadata.open(QFile::ReadOnly), qPrintable(metadata.fileName()));
    QCOMPARE(QJsonDocument::fromJson(metadata.readAll()).object().value(QStringLiteral("sha256")).toString(), QString::fromLatin1(QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex()));
    QVERIFY(test.getDownloadLeftovers().isEmpty());
}

bool OCRLanguagesTest::createFolderLink(const QString& target, const QString& link)
{
#ifdef Q_OS_WIN
    // A junction (a mount point reparse point, IO_REPARSE_TAG_MOUNT_POINT): an empty folder whose reparse data name the
    // target as "\??\<path>" and as its print name (REPARSE_DATA_BUFFER, MountPointReparseBuffer, declared here: the
    // user headers of Windows lack it)
    struct MountPointBuffer
    {
        DWORD reparseTag;
        WORD reparseDataLength;
        WORD reserved;
        WORD substituteNameOffset;
        WORD substituteNameLength;
        WORD printNameOffset;
        WORD printNameLength;
    };

    if (!QDir().mkdir(link))
    {
        return false;
    }

    const std::wstring print = QDir::toNativeSeparators(QDir::cleanPath(target)).toStdWString();
    const std::wstring substitute = L"\\??\\" + print;
    const size_t pathBytes = (substitute.size() + 1 + print.size() + 1) * sizeof(wchar_t);
    std::vector<char> buffer(sizeof(MountPointBuffer) + pathBytes, 0);
    MountPointBuffer* header = reinterpret_cast<MountPointBuffer*>(buffer.data());
    header->reparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    header->reparseDataLength = WORD(8 + pathBytes);
    header->substituteNameOffset = 0;
    header->substituteNameLength = WORD(substitute.size() * sizeof(wchar_t));
    header->printNameOffset = WORD((substitute.size() + 1) * sizeof(wchar_t));
    header->printNameLength = WORD(print.size() * sizeof(wchar_t));
    wchar_t* paths = reinterpret_cast<wchar_t*>(buffer.data() + sizeof(MountPointBuffer));
    std::copy(substitute.cbegin(), substitute.cend(), paths);
    std::copy(print.cbegin(), print.cend(), paths + substitute.size() + 1);

    const std::wstring linkPath = QDir::toNativeSeparators(link).toStdWString();
    HANDLE handle = CreateFileW(linkPath.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
    {
        QDir().rmdir(link);
        return false;
    }
    DWORD returned = 0;
    const BOOL isSet = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(), DWORD(buffer.size()), nullptr, 0, &returned, nullptr);
    CloseHandle(handle);
    if (!isSet)
    {
        QDir().rmdir(link);
        return false;
    }
    return QFileInfo(link).isJunction();
#else
    std::error_code error;
    std::filesystem::create_directory_symlink(std::filesystem::path(target.toStdU16String()), std::filesystem::path(link.toStdU16String()), error);
    return !error && QFileInfo(link).isSymLink();
#endif
}

void OCRLanguagesTest::installRefusesALinkAtTheTarget()
{
    // FX13d (the install of a downloaded model): a dangling link at the target of the model - a junction on Windows (a
    // link of a folder; a symbolic link of a folder elsewhere) - is refused by the install with its sentence: nothing is
    // written where it points, the link stays, no staging (".new") or backup (".old") file and nothing in the downloads
    // is left. The renames of the install never replace and never copy (PDFFileRename).
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(1200, 'm');
    const PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xak"), QStringLiteral("Test K"), PDFOCRModelProfile::Fast, body);
    LanguagesTestRuntime test(directory.path());
    pdftest::OcrTestResponse response;
    response.body = body;
    test.network.setResponse(QUrl(entry.url), response);
    QVERIFY(test.prepare({ entry }, getTimeLimit()));
    QCOMPARE(test.model(entry.id)->state, PDFOCRModelState::Available);

    const QString target = test.getTargetPath(QStringLiteral("xak"));
    const QString aim = directory.path() + QStringLiteral("/aim");
    QVERIFY(QDir().mkpath(QFileInfo(target).absolutePath()));
    QVERIFY(QDir().mkpath(aim));
    QVERIFY(createFolderLink(aim, target));
    QVERIFY(QDir().rmdir(aim));

    test.runtime->downloadModels({ entry.id });
    QTRY_VERIFY_WITH_TIMEOUT(!test.finishedDownloads.isEmpty(), getTimeLimit());
    QCOMPARE(test.finishedDownloads, QStringList({ entry.id }));
    QCOMPARE(test.downloadSuccesses, QList<bool>({ false }));
    QVERIFY2(test.downloadMessages.front().startsWith(QStringLiteral("Cannot replace the existing model")), qPrintable(test.downloadMessages.front()));
    QVERIFY(!QFileInfo::exists(aim));
    QVERIFY(QFileInfo(target).isJunction() || QFileInfo(target).isSymLink());
    QVERIFY(!QFileInfo::exists(target + QStringLiteral(".new")));
    QVERIFY(!QFileInfo(target + QStringLiteral(".old")).exists() && !QFileInfo(target + QStringLiteral(".old")).isJunction());
    QVERIFY(test.getDownloadLeftovers().isEmpty());
    QVERIFY(QFile::remove(target) || QDir().rmdir(target));
}

void OCRLanguagesTest::requestsTellNothingOfTheUser()
{
    // FX14a (row 13 of the fix wave): the headers of every request of a download are the two of the application - the
    // User-Agent and "Accept-Language: en". A request without Accept-Language is sent by Qt with the language of the
    // system. Nothing names the user, the language of the system, a document or a folder. A plain download, one with
    // redirects and one that fails.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray body = createBody(900, 'n');
    const PDFOCRCatalogEntry plain = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xna"), QStringLiteral("Test NA"), PDFOCRModelProfile::Fast, body);
    const PDFOCRCatalogEntry redirected = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xnb"), QStringLiteral("Test NB"), PDFOCRModelProfile::Fast, body);
    const PDFOCRCatalogEntry failing = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xnc"), QStringLiteral("Test NC"), PDFOCRModelProfile::Fast, body);
    LanguagesTestRuntime test(directory.path());
    pdftest::OcrTestResponse response;
    response.body = body;
    test.network.setResponse(QUrl(plain.url), response);
    response.redirects = 2;
    test.network.setResponse(QUrl(redirected.url), response);
    QVERIFY(test.prepare({ plain, redirected, failing }, getTimeLimit()));

    test.runtime->downloadModels({ plain.id, redirected.id, failing.id });
    QTRY_COMPARE_WITH_TIMEOUT(test.finishedDownloads.size(), 3, getTimeLimit());
    QCOMPARE(test.downloadSuccesses.count(true), 2);

    const std::vector<QNetworkRequest>& requests = test.network.getRequests();
    QCOMPARE(int(requests.size()), 3);
    for (const QNetworkRequest& request : requests)
    {
        QStringList headers;
        for (const QByteArray& name : request.rawHeaderList())
        {
            headers << QString::fromLatin1(name).toLower() + QStringLiteral(": ") + QString::fromLatin1(request.rawHeader(name));
        }
        headers.sort();
        QCOMPARE(headers, QStringList({ QStringLiteral("accept-language: en"), QStringLiteral("user-agent: PDF4QT OCR model downloader") }));
        QVERIFY(!request.url().hasQuery() && !request.url().hasFragment() && request.url().userInfo().isEmpty());
    }
}

QTEST_MAIN(OCRLanguagesTest)

#include "tst_ocrlanguagestest.moc"
