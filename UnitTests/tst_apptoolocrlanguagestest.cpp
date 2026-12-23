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

// The language manager of Recognize Text, joint stage O5 + O6 + O8 (GUI_overhaul/ocr_tool/o5_o6_o8_plan.md), package
// LANG: the dialog of the window (frames convert-ocr-languages 118 - 124, navrh.md 2.10), its questions, its opener and
// the entry "Manage OCR languages…" of the toolbar panel. The expected texts are those of the frames. Every download goes
// through the network of the test (ocrlanguagestestnetwork.h): no row reaches the network. The model folders are folders
// of the fixture (and PDF4QT_OCR_USER_DIRECTORY / PDF4QT_OCR_DATA_DIRECTORY point into a folder of the program), Open
// Folder goes to the navigator of the window, which gives nothing to the system in a test.

#include "apptoolshellfixture.h"
#include "ocrlanguagestestnetwork.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappdocumenttab.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrlanguagemanager.h"
#include "pdfappocrlanguagemanagerdialogs.h"
#include "pdfappocrlanguagesmenu.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttoolshell.h"
#include "pdffluentwidgets.h"

#include "pdfocrengine.h"
#include "pdfocrmodelview.h"
#include "pdfocrruntime.h"

#include <QtTest>
#include <QDir>
#include <QHeaderView>
#include <QPushButton>
#include <QProgressBar>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QToolButton>

#include <atomic>

/// An engine "tesseract" with models of the manager for a build without the Tesseract adapter (PDF4QT_ENABLE_OCR off):
/// the language lists of the toolbar panel need an engine whose models the manager has; with the adapter the real
/// factory is used and this one is not registered
class ManagedTesseractStandIn : public pdf::PDFOCRTestEngineFactory
{
public:
    virtual QString getIdentifier() const override { return QStringLiteral("tesseract"); }
    virtual bool usesManagedModels() const override { return true; }

    /// Registers the stand-in when no engine "tesseract" is registered. \returns it was registered (the caller
    /// unregisters it at its end)
    static bool registerIfMissing()
    {
        if (pdf::PDFOCREngineRegistry::getInstance()->getFactory(QStringLiteral("tesseract")))
        {
            return false;
        }
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(std::make_shared<ManagedTesseractStandIn>());
        return true;
    }

    static void unregister(bool isRegistered)
    {
        if (isRegistered)
        {
            pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QStringLiteral("tesseract"));
        }
    }
};

using pdftest::AppToolShellFixture;
using pdf::PDFAppOcrLanguageManagerDialog;
using pdf::PDFAppOcrLanguageTexts;
using pdf::PDFOCRModelInfo;
using pdf::PDFOCRModelOrigin;
using pdf::PDFOCRModelProfile;
using pdf::PDFOCRModelState;

class AppToolOcrLanguagesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void textsOfTheFrames();
    void openerOnePerWindow();
    void tableFiltersAndButtons();
    void downloadQuestionProgressAndClose();
    void failedDownloadAndRetry();
    void canceledDownloadIsAvailableAgain();
    void importAndRemove();
    void managementWaitsForTheRecognition();
    void hideShowAndOpenFolder();
    void manageRowOfTheToolbarPanel();
    void deletionOrder_data();
    void deletionOrder();

    // The fix wave after the reviews R13a / R13b (FX13b)
    void tooltipsArePlainText();
    void oneModelTexts();
    void verifyingDownloadKeepsItsError();
    void closeCancelsAQueuedDownload();
    void pendingSelectionIsUsedOnce();
    void managerIsModalToItsWindow();
    void notInstalledRowOpensTheManager();
    void headerClickSortsTheTable();

    // The manager goes with who asked for it (FX15)
    void managerGoesWithItsTool();
    void managerFollowsTheLastRequester();

private:
    /// The text as the tooltip of Qt shows it: a text Qt::mightBeRichText takes is rendered as HTML, else shown as it is
    static QString renderToolTip(const QString& text);

    /// The runtime of the window with the model folders of the fixture, the network of the test and a catalog of the
    /// test (set on the manager of the runtime: the dialog itself never changes the manager); \p builtIn are the codes of
    /// built-in Fast models made in the folder of the fixture. The opener is installed.
    static pdf::PDFOCRRuntime* prepareRuntime(AppToolShellFixture& fixture, pdftest::OcrTestNetwork& network, const std::vector<pdf::PDFOCRCatalogEntry>& entries,
                                              const QStringList& builtIn);

    /// Opens the manager of the window with the models of \p modelIds selected
    static PDFAppOcrLanguageManagerDialog* openDialog(AppToolShellFixture& fixture, const QStringList& modelIds);

    /// A model of the frames by hand (sizes of the frame in bytes, SI)
    static PDFOCRModelInfo createModel(const QString& name, const QString& language, PDFOCRModelProfile profile, PDFOCRModelOrigin origin, PDFOCRModelState state, qint64 size);

    static QByteArray createBody(int size, char seed);
    static bool writeFile(const QString& fileName, const QByteArray& data);

    QTemporaryDir m_environmentDirectory;
};

void AppToolOcrLanguagesTest::initTestCase()
{
    // The default model folders of every runtime are folders of the program (each row sets its own before reading)
    QVERIFY(m_environmentDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_environmentDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_environmentDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());

    // The numbers of the texts are those of the user interface (English, United States), not of the system
    pdf::PDFAppLocale::setUiLocale(pdf::PDFAppLocale::getDefaultUiLocale());
}

void AppToolOcrLanguagesTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrLanguagesTest::init()
{
    // The tools are registered before the registry is cleared: the context of a row adds no parts, a row has only its own
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    pdf::PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

void AppToolOcrLanguagesTest::cleanup()
{
    PDFAppOcrLanguageManagerDialog::setFolderOpener(PDFAppOcrLanguageManagerDialog::FolderOpener());
    pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
    pdf::PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

QByteArray AppToolOcrLanguagesTest::createBody(int size, char seed)
{
    QByteArray body(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
    {
        body[i] = char(seed + (i % 29));
    }
    return body;
}

bool AppToolOcrLanguagesTest::writeFile(const QString& fileName, const QByteArray& data)
{
    QFile file(fileName);
    return QDir().mkpath(QFileInfo(fileName).absolutePath()) && file.open(QFile::WriteOnly | QFile::Truncate) && file.write(data) == data.size();
}

PDFOCRModelInfo AppToolOcrLanguagesTest::createModel(const QString& name, const QString& language, PDFOCRModelProfile profile, PDFOCRModelOrigin origin, PDFOCRModelState state, qint64 size)
{
    PDFOCRModelInfo model;
    model.id = QStringLiteral("tesseract/%1/%2").arg(pdf::PDFOCRConfiguration::getProfileIdentifier(profile), language);
    model.engineId = QStringLiteral("tesseract");
    model.name = name;
    model.language = language;
    model.profile = profile;
    model.origin = origin;
    model.state = state;
    model.size = size;
    model.version = QStringLiteral("4.1.0");
    return model;
}

pdf::PDFOCRRuntime* AppToolOcrLanguagesTest::prepareRuntime(AppToolShellFixture& fixture, pdftest::OcrTestNetwork& network, const std::vector<pdf::PDFOCRCatalogEntry>& entries,
                                                            const QStringList& builtIn)
{
    pdf::PDFOCRRuntime* runtime = fixture.context ? fixture.context->getOcrRuntime() : nullptr;
    if (!runtime)
    {
        return nullptr;
    }

    const QString userDirectory = fixture.path(QStringLiteral("ocr-user"));
    const QString builtInDirectory = fixture.path(QStringLiteral("ocr-built-in"));
    for (const QString& language : builtIn)
    {
        if (!writeFile(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/") + language + QStringLiteral(".traineddata"), createBody(400, 'b')))
        {
            return nullptr;
        }
    }

    runtime->setNetworkAccessManager(&network);
    if (runtime->setModelDirectories(userDirectory, builtInDirectory) != pdf::PDFOCRRuntimeRefusal::None ||
        !AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); }))
    {
        return nullptr;
    }

    pdf::PDFOCRCatalog catalog;
    catalog.version = 1;
    catalog.engineId = QStringLiteral("tesseract");
    catalog.sourceRepositories[QStringLiteral("fast")] = QStringLiteral("https://models.test/tessdata_fast");
    catalog.entries = entries;
    pdf::PDFOCRModelManager* manager = const_cast<pdf::PDFOCRModelManager*>(runtime->getModelManager());
    manager->setModelValidator([](const QString&, const QString&, const QString&) { return pdf::PDFOCRError::none(); });
    manager->setCatalog(catalog);
    return pdf::PDFAppOcrLanguageManagerOpener::install(runtime) ? runtime : nullptr;
}

PDFAppOcrLanguageManagerDialog* AppToolOcrLanguagesTest::openDialog(AppToolShellFixture& fixture, const QStringList& modelIds)
{
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    pdf::PDFOCRLanguageManagerRequest request;
    request.engineId = QStringLiteral("tesseract");
    request.modelIds = modelIds;
    request.requester = fixture.window.data();
    if (!runtime->openLanguageManager(request))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();
    return fixture.window ? fixture.window->findChild<PDFAppOcrLanguageManagerDialog*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

void AppToolOcrLanguagesTest::textsOfTheFrames()
{
    using Profile = PDFOCRModelProfile;
    using Origin = PDFOCRModelOrigin;
    using State = PDFOCRModelState;

    // The table of the frame convert-ocr-languages (sizes of the frame, SI)
    const PDFOCRModelInfo germanQuality = createModel(QStringLiteral("German"), QStringLiteral("deu"), Profile::Best, Origin::Downloaded, State::Installed, 15200000);
    const PDFOCRModelInfo frenchFast = createModel(QStringLiteral("French"), QStringLiteral("fra"), Profile::Fast, Origin::None, State::Available, 1100000);
    PDFOCRModelInfo frenchQuality = createModel(QStringLiteral("French"), QStringLiteral("fra"), Profile::Best, Origin::Downloaded, State::UpdateAvailable, 14800000);
    frenchQuality.installedVersion = QStringLiteral("4.0.0");
    PDFOCRModelInfo custom = createModel(QStringLiteral("Czech (custom)"), QStringLiteral("ces@import1"), Profile::Fast, Origin::Imported, State::Installed, 12900000);
    PDFOCRModelInfo fraktur = createModel(QStringLiteral("Fraktur (German)"), QStringLiteral("deu_latf"), Profile::Best, Origin::None, State::Error, 16100000);
    fraktur.errorMessage = QStringLiteral("checksum mismatch");

    // Columns Models, Origin, Version, Size, State
    QCOMPARE(PDFAppOcrLanguageTexts::getProfileText(Profile::Best), QStringLiteral("Quality"));
    QCOMPARE(PDFAppOcrLanguageTexts::getProfileIconName(Profile::Standard), QStringLiteral("models-standard"));
    QCOMPARE(PDFAppOcrLanguageTexts::getOriginText(Origin::Imported), QString::fromUtf8("Imported \xC2\xB7 unverified"));
    QCOMPARE(PDFAppOcrLanguageTexts::getOriginText(Origin::None), QStringLiteral("Not installed"));
    QCOMPARE(PDFAppOcrLanguageTexts::getVersionText(frenchQuality), QString::fromUtf8("4.0.0 \xE2\x86\x92 4.1.0"));
    QCOMPARE(PDFAppOcrLanguageTexts::getVersionText(custom), QString::fromUtf8("\xE2\x80\x93"));
    QCOMPARE(PDFAppOcrLanguageTexts::getVersionText(germanQuality), QStringLiteral("4.1.0"));
    QCOMPARE(PDFAppOcrLanguageTexts::getSizeText(15200000), QStringLiteral("15.2 MB"));
    QCOMPARE(PDFAppOcrLanguageTexts::getStateText(fraktur), QString::fromUtf8("Error \xE2\x80\x93 checksum mismatch"));
    QCOMPARE(PDFAppOcrLanguageTexts::getStateText(frenchQuality), QStringLiteral("Update available"));
    QCOMPARE(PDFAppOcrLanguageTexts::getStateHue(State::UpdateAvailable), pdf::PDFAccentHue::Amber);
    QCOMPARE(PDFAppOcrLanguageTexts::getStateIconName(State::Verifying), QStringLiteral("shield"));

    // Frame 118: the detail line of two models, the progress line
    QCOMPARE(PDFAppOcrLanguageTexts::getDetailText({ germanQuality, frenchFast }),
             QString::fromUtf8("2 models selected: German (deu) \xC2\xB7 Quality \xC2\xB7 installed, 15.2 MB; French (fra) \xC2\xB7 Fast \xC2\xB7 available for download, 1.1 MB \xC2\xB7 16.3 MB in total"));
    pdf::PDFOCRRuntime::DownloadProgress progress;
    progress.models = 2;
    progress.receivedBytes = 62;
    progress.totalBytes = 100;
    QCOMPARE(PDFAppOcrLanguageTexts::getProgressText(progress), QString::fromUtf8("Downloading 2 models\xE2\x80\xA6 62 %"));
    QVERIFY(PDFAppOcrLanguageTexts::getProgressText(pdf::PDFOCRRuntime::DownloadProgress()).isEmpty());

    // The default detail line of one model: name, set, license, file
    PDFOCRModelInfo licensed = germanQuality;
    licensed.license = QStringLiteral("Apache 2.0");
    licensed.path = QStringLiteral("C:/Users/user/AppData/Local/PDF4QT/ocr/tesseract/best/deu.traineddata");
    const QString detail = PDFAppOcrLanguageTexts::getDetailText({ licensed });
    QVERIFY(detail.startsWith(QString::fromUtf8("German (deu) \xC2\xB7 Quality \xC2\xB7 License: Apache 2.0 \xC2\xB7 File: ") + QDir::toNativeSeparators(licensed.path)));

    // Frame 123: the imported model
    QCOMPARE(PDFAppOcrLanguageTexts::getDetailText({ custom }),
             QString::fromUtf8("Czech (custom) \xC2\xB7 ces@import1 \xC2\xB7 imported into the Fast models. Its origin is not verified \xE2\x80\x93 use it only if you trust its source."));

    // Frame 120: the button and an item of an update
    QCOMPARE(PDFAppOcrLanguageTexts::getDownloadButtonText(15900000), QStringLiteral("Download 15.9 MB"));
    QCOMPARE(PDFAppOcrLanguageTexts::getDownloadItemDetail(frenchQuality, QStringLiteral("tessdata_best")), QString::fromUtf8("update 4.0.0 \xE2\x86\x92 4.1.0 \xC2\xB7 tessdata_best"));
    QCOMPARE(PDFAppOcrLanguageTexts::getDownloadItemDetail(frenchFast, QStringLiteral("tessdata_fast")), QStringLiteral("tessdata_fast"));

    // Frame 124
    QCOMPARE(PDFAppOcrLanguageTexts::getRemoveTitle(2), QStringLiteral("Remove 2 user models?"));
    QCOMPARE(PDFAppOcrLanguageTexts::getRemoveText({ germanQuality, custom }),
             QString::fromUtf8("German (deu) \xC2\xB7 Quality \xC2\xB7 15.2 MB and Czech (custom) \xC2\xB7 ces@import1 \xC2\xB7 12.9 MB. If a built-in version of the language exists, it is used again. OCR projects are not affected."));

    // The footnote with the folder of the user
    const QString folder = QStringLiteral("C:/Users/user/AppData/Local/PDF4QT/ocr");
    QCOMPARE(PDFAppOcrLanguageTexts::getFootnote(folder), QStringLiteral("User models are stored in %1 and are shared with the command line tool.").arg(QDir::toNativeSeparators(folder)));

    // The repository of a set: the last part of the address of the catalog
    pdf::PDFOCRCatalog catalog;
    catalog.sourceRepositories[QStringLiteral("best")] = QStringLiteral("https://github.com/tesseract-ocr/tessdata_best");
    QCOMPARE(pdf::PDFAppOcrLanguageQuestions::getRepositoryName(catalog, Profile::Best), QStringLiteral("tessdata_best"));
    QVERIFY(pdf::PDFAppOcrLanguageQuestions::getRepositoryName(catalog, Profile::Fast).isEmpty());
}

void AppToolOcrLanguagesTest::openerOnePerWindow()
{
    // The opener of the runtime: one dialog per window (a child of the window), a second request raises it and selects
    // its models; Close (no download) ends it, it is retired; a request after it opens a new one
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, {}, { QStringLiteral("ces"), QStringLiteral("eng") });
    QVERIFY(runtime);
    QVERIFY(runtime->hasLanguageManager());

    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { QStringLiteral("tesseract/fast/ces") });
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QCOMPARE(dialog->parentWidget(), fixture.window.data());
    QCOMPARE(dialog->getSelectedIds(), QStringList({ QStringLiteral("tesseract/fast/ces") }));

    QPointer<PDFAppOcrLanguageManagerDialog> second = openDialog(fixture, { QStringLiteral("tesseract/fast/eng") });
    QCOMPARE(second.data(), dialog.data());
    QCOMPARE(fixture.window->findChildren<PDFAppOcrLanguageManagerDialog*>(QString(), Qt::FindDirectChildrenOnly).size(), 1);
    QCOMPARE(dialog->getSelectedIds(), QStringList({ QStringLiteral("tesseract/fast/eng") }));

    QTest::mouseClick(dialog->getCloseButton(), Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(!dialog);

    // A request names languages by their codes (the checked languages of a tool): the models of the engine and the set
    QPointer<PDFAppOcrLanguageManagerDialog> third = openDialog(fixture, { QStringLiteral("eng") });
    QVERIFY(third);
    QCOMPARE(third->getSelectedIds(), QStringList({ QStringLiteral("tesseract/fast/eng") }));
    third->reject();
    AppToolShellFixture::settle();
    QVERIFY(!third);
}

void AppToolOcrLanguagesTest::tableFiltersAndButtons()
{
    // The table: a row per model of the list (the search, the two filters of frame 119), the columns of the frame; the
    // buttons by the selection, a disabled one with its reason
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const pdf::PDFOCRCatalogEntry german = pdftest::OcrTestNetwork::createEntry(QStringLiteral("deu"), QStringLiteral("German"), PDFOCRModelProfile::Fast, createBody(1000, 'g'));
    const pdf::PDFOCRCatalogEntry french = pdftest::OcrTestNetwork::createEntry(QStringLiteral("fra"), QStringLiteral("French"), PDFOCRModelProfile::Fast, createBody(1100, 'f'));
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { german, french }, { QStringLiteral("ces") });
    QVERIFY(runtime);
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, {});
    QVERIFY(dialog);
    pdf::PDFAppOcrLanguageTableModel* model = dialog->getModel();
    QCOMPARE(model->columnCount(), 7);
    QCOMPARE(model->headerData(pdf::PDFAppOcrLanguageTableModel::StateColumn, Qt::Horizontal).toString(), QStringLiteral("State"));
    QCOMPARE(model->rowCount(), 3);

    const int frenchRow = model->findRow(french.id);
    QVERIFY(frenchRow >= 0);
    QCOMPARE(model->index(frenchRow, pdf::PDFAppOcrLanguageTableModel::CodeColumn).data().toString(), QStringLiteral("fra"));
    QCOMPARE(model->index(frenchRow, pdf::PDFAppOcrLanguageTableModel::OriginColumn).data().toString(), QStringLiteral("Not installed"));
    QCOMPARE(model->index(frenchRow, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString(), QStringLiteral("Available for download"));

    // The search (name or code) and the filter State
    dialog->getSearchField()->setText(QStringLiteral("FRA"));
    QCOMPARE(model->rowCount(), 1);
    dialog->getSearchField()->clear();
    QVERIFY(dialog->getStateBox()->setValue(int(pdf::PDFOCRModelViewState::BuiltIn)));
    Q_EMIT dialog->getStateBox()->valueChosen(int(pdf::PDFOCRModelViewState::BuiltIn));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->getRows().front().id, QStringLiteral("tesseract/fast/ces"));
    QVERIFY(dialog->getStateBox()->setValue(int(pdf::PDFOCRModelViewState::All)));
    Q_EMIT dialog->getStateBox()->valueChosen(int(pdf::PDFOCRModelViewState::All));
    QCOMPARE(model->rowCount(), 3);

    // Nothing selected: Download, Remove, Hide / Show disabled with their reasons; Import and Open Folder enabled
    dialog->selectModels({});
    AppToolShellFixture::settle();
    QVERIFY(!dialog->getDownloadButton()->isEnabled());
    QCOMPARE(dialog->getDownloadButton()->toolTip(), PDFAppOcrLanguageTexts::getNoDownloadReason());
    QCOMPARE(dialog->getDownloadButton()->accessibleDescription(), PDFAppOcrLanguageTexts::getNoDownloadReason());
    QVERIFY(!dialog->getHideButton()->isEnabled());
    QVERIFY(dialog->getImportButton()->isEnabled());
    QVERIFY(dialog->getOpenFolderButton()->isEnabled());

    // The built-in model: Remove disabled with its reason, Hide / Show enabled
    dialog->selectModels({ QStringLiteral("tesseract/fast/ces") });
    AppToolShellFixture::settle();
    QVERIFY(!dialog->getRemoveButton()->isEnabled());
    QCOMPARE(dialog->getRemoveButton()->toolTip(), PDFAppOcrLanguageTexts::getNoRemoveReason());
    QVERIFY(dialog->getHideButton()->isEnabled());
    QVERIFY(dialog->getHideButton()->toolTip().isEmpty());

    // Two models available: Download enabled, the detail of two models
    dialog->selectModels({ german.id, french.id });
    AppToolShellFixture::settle();
    QVERIFY(dialog->getDownloadButton()->isEnabled());
    QVERIFY(dialog->getDownloadButton()->toolTip().isEmpty());
    QVERIFY(!dialog->getUpdateButton()->isEnabled());
    QVERIFY(!dialog->getCancelDownloadButton()->isEnabled());
    QVERIFY(dialog->getDetailLabel()->text().startsWith(QStringLiteral("2 models selected: ")));
    QCOMPARE(dialog->getDetailLabel()->textFormat(), Qt::PlainText);
    QVERIFY(dialog->getFootnote()->text().contains(QDir::toNativeSeparators(runtime->getModelManager()->getUserDirectory())));
    QVERIFY(!dialog->getProgressLabel()->isVisible());

    dialog->reject();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
}

void AppToolOcrLanguagesTest::downloadQuestionProgressAndClose()
{
    // Download of two models: the question of frame 120 (the list, the total, the folder, "Download <size>"); the progress
    // line of the dialog; a tick of one download repaints its row and never rebuilds the table; Close while it downloads
    // asks the question of frame 121 - "Continue Downloading" keeps the dialog and the downloads, "Cancel Downloads and
    // Close" ends both
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QByteArray bodyA = createBody(4000, 'a');
    const QByteArray bodyB = createBody(4000, 'b');
    const pdf::PDFOCRCatalogEntry entryA = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xaa"), QStringLiteral("Test A"), PDFOCRModelProfile::Fast, bodyA);
    const pdf::PDFOCRCatalogEntry entryB = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xab"), QStringLiteral("Test B"), PDFOCRModelProfile::Fast, bodyB);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = bodyA.left(1000);
    network.setResponse(QUrl(entryA.url), response);
    response.body = bodyB.left(1000);
    network.setResponse(QUrl(entryB.url), response);
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entryA, entryB }, {});
    QVERIFY(runtime);
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { entryA.id, entryB.id });
    QVERIFY(dialog);
    QCOMPARE(dialog->getSelectedIds(), QStringList({ entryA.id, entryB.id }));

    QTest::mouseClick(dialog->getDownloadButton(), Qt::LeftButton);
    QPointer<pdf::PDFAppDocumentChoiceDialog> question = dialog->getQuestion();
    QVERIFY(question);
    QCOMPARE(question->objectName(), QStringLiteral("ocrLanguagesDownloadQuestion"));

    // Frame 120 (REZ): the blue badge draws the icon of information - "download" is the icon of the confirm button only
    QCOMPARE(question->getBadge(), pdf::PDFThemeIcons::Badge::Information);
    QVERIFY(question->getBadgeIconName().isEmpty());
    QCOMPARE(dialog->getPendingDownloadIds(), QStringList({ entryA.id, entryB.id }));
    QPushButton* confirm = question->getChoiceButton(pdf::PDFAppDocumentChoice::Save);
    QVERIFY(confirm);
    QCOMPARE(confirm->text(), QStringLiteral("Download %1").arg(pdf::PDFAppLocale::formatDataSize(8000, 1, QLocale::DataSizeSIFormat)));
    QVERIFY(!runtime->isDownloading());
    QTest::mouseClick(confirm, Qt::LeftButton);
    QVERIFY(runtime->isDownloading());
    AppToolShellFixture::settle();
    QVERIFY(!question);

    // Both bodies have their first quarter: "Downloading 2 models… 25 %", the rows "Downloading" with the bar
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog && dialog->getProgressLabel()->text() == QString::fromUtf8("Downloading 2 models\xE2\x80\xA6 25 %"); }));
    QVERIFY(dialog->getProgressLabel()->isVisible());
    QCOMPARE(dialog->getProgressBar()->value(), 25);
    pdf::PDFAppOcrLanguageTableModel* model = dialog->getModel();
    const int rowA = model->findRow(entryA.id);
    QVERIFY(rowA >= 0);
    QCOMPARE(model->index(rowA, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString(), QStringLiteral("Downloading"));
    QCOMPARE(model->index(rowA, pdf::PDFAppOcrLanguageTableModel::StateColumn).data(pdf::PDFAppOcrLanguageTableModel::ProgressRole).toInt(), 25);
    QVERIFY(dialog->getCancelDownloadButton()->isEnabled());

    // A tick of A: its row is repainted, the table is not rebuilt
    int resets = 0;
    QList<int> changedRows;
    QObject::connect(model, &QAbstractItemModel::modelReset, model, [&resets]() { ++resets; });
    QObject::connect(model, &QAbstractItemModel::dataChanged, model, [&changedRows](const QModelIndex& topLeft, const QModelIndex&) { changedRows << topLeft.row(); });
    pdftest::OcrTestReply* replyA = nullptr;
    for (const QPointer<pdftest::OcrTestReply>& reply : network.getReplies())
    {
        replyA = reply && reply->url() == QUrl(entryA.url) ? reply.data() : replyA;
    }
    QVERIFY(replyA);
    replyA->deliver(bodyA.mid(1000, 1000), 4);
    QVERIFY(AppToolShellFixture::waitFor([model, rowA]() { return model->index(rowA, pdf::PDFAppOcrLanguageTableModel::StateColumn).data(pdf::PDFAppOcrLanguageTableModel::ProgressRole).toInt() == 50; }));
    QCOMPARE(resets, 0);
    QVERIFY(!changedRows.isEmpty());
    QVERIFY(std::all_of(changedRows.cbegin(), changedRows.cend(), [rowA](int row) { return row == rowA; }));

    // Close while downloading: frame 121, "Continue Downloading"
    QTest::mouseClick(dialog->getCloseButton(), Qt::LeftButton);
    question = dialog->getQuestion();
    QVERIFY(question);
    QCOMPARE(question->objectName(), QStringLiteral("ocrLanguagesCloseQuestion"));
    QTest::mouseClick(question->getChoiceButton(pdf::PDFAppDocumentChoice::Keep), Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(dialog && dialog->isVisible());
    QVERIFY(runtime->isDownloading());

    // "Cancel Downloads and Close": the downloads end, nothing is installed, the dialog is retired
    QTest::mouseClick(dialog->getCloseButton(), Qt::LeftButton);
    question = dialog->getQuestion();
    QVERIFY(question);
    QTest::mouseClick(question->getChoiceButton(pdf::PDFAppDocumentChoice::Stop), Qt::LeftButton);
    QVERIFY(!runtime->isDownloading());
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(AppToolShellFixture::waitFor([runtime, &entryA]() { return runtime->getModelManager()->getModel(entryA.id)->state != PDFOCRModelState::Downloading; }));
    QCOMPARE(runtime->getModelManager()->getModel(entryA.id)->origin, PDFOCRModelOrigin::None);
}

void AppToolOcrLanguagesTest::failedDownloadAndRetry()
{
    // The network is off: the row says "Error – <the reason of the manager>", Retry is enabled; Retry after the network
    // is back downloads and installs it
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QByteArray body = createBody(2000, 'r');
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xac"), QStringLiteral("Test C"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Error;
    network.setResponse(QUrl(entry.url), response);
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, {});
    QVERIFY(runtime);
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { entry.id });
    QVERIFY(dialog);

    dialog->requestDownload();
    QVERIFY(dialog->getQuestion());
    QTest::mouseClick(dialog->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save), Qt::LeftButton);
    pdf::PDFAppOcrLanguageTableModel* model = dialog->getModel();
    QVERIFY(AppToolShellFixture::waitFor([model, &entry]()
    {
        const int row = model->findRow(entry.id);
        return row >= 0 && model->getRows()[size_t(row)].state == PDFOCRModelState::Error;
    }));
    const int row = model->findRow(entry.id);
    QCOMPARE(model->index(row, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString(), QString::fromUtf8("Error \xE2\x80\x93 Network error: Host models.test not found"));
    QCOMPARE(model->index(row, pdf::PDFAppOcrLanguageTableModel::StateColumn).data(pdf::PDFAppOcrLanguageTableModel::HueRole).toInt(), int(pdf::PDFAccentHue::Red));
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog && dialog->getRetryButton()->isEnabled(); }));

    response.kind = pdftest::OcrTestResponse::Kind::Body;
    response.body = body;
    network.setResponse(QUrl(entry.url), response);
    QTest::mouseClick(dialog->getRetryButton(), Qt::LeftButton);
    QVERIFY(dialog->getQuestion());
    QTest::mouseClick(dialog->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save), Qt::LeftButton);
    QVERIFY(AppToolShellFixture::waitFor([runtime, &entry]() { return runtime->getModelManager()->getModel(entry.id)->state == PDFOCRModelState::Installed; }));
    QVERIFY(AppToolShellFixture::waitFor([model, &entry]()
    {
        const int index = model->findRow(entry.id);
        return index >= 0 && model->getRows()[size_t(index)].state == PDFOCRModelState::Installed;
    }));
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::canceledDownloadIsAvailableAgain()
{
    // A3 (WIRE): Cancel Download ends in the model manager as its error "Download was canceled." (its rule, unchanged);
    // the language manager shows the model as before the download - "Available for download" with Download enabled and
    // no Retry - also in a dialog opened later; a download asked again is a download as any other
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QByteArray body = createBody(4000, 'c');
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xad"), QStringLiteral("Test D"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(1000);
    network.setResponse(QUrl(entry.url), response);
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, {});
    QVERIFY(runtime);
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { entry.id });
    QVERIFY(dialog);

    dialog->requestDownload();
    QVERIFY(dialog->getQuestion());
    QTest::mouseClick(dialog->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save), Qt::LeftButton);
    pdf::PDFAppOcrLanguageTableModel* model = dialog->getModel();
    QVERIFY(AppToolShellFixture::waitFor([model, &entry]()
    {
        const int row = model->findRow(entry.id);
        return row >= 0 && model->index(row, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString() == QStringLiteral("Downloading");
    }));
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog && dialog->getCancelDownloadButton()->isEnabled(); }));
    QTest::mouseClick(dialog->getCancelDownloadButton(), Qt::LeftButton);

    // The manager: its error of a cancel, as before
    QVERIFY(AppToolShellFixture::waitFor([runtime, &entry]() { return runtime->getModelManager()->getModel(entry.id)->state == PDFOCRModelState::Error; }));
    QCOMPARE(runtime->getModelManager()->getModel(entry.id)->errorMessage, QStringLiteral("Download was canceled."));

    // The language manager: available again
    QVERIFY(AppToolShellFixture::waitFor([model, &entry]()
    {
        const int row = model->findRow(entry.id);
        return row >= 0 && model->index(row, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString() == QStringLiteral("Available for download");
    }));
    QVERIFY(dialog->getDownloadButton()->isEnabled());
    QVERIFY(!dialog->getRetryButton()->isEnabled());
    QCOMPARE(model->getRows()[size_t(model->findRow(entry.id))].state, PDFOCRModelState::Available);

    // A dialog opened later shows the same
    dialog->reject();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    dialog = openDialog(fixture, { entry.id });
    QVERIFY(dialog);
    model = dialog->getModel();
    const int row = model->findRow(entry.id);
    QVERIFY(row >= 0);
    QCOMPARE(model->index(row, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString(), QStringLiteral("Available for download"));

    // Asked again, the download is a download (its failure would be an error again): the body now comes whole
    response.kind = pdftest::OcrTestResponse::Kind::Body;
    response.body = body;
    network.setResponse(QUrl(entry.url), response);
    dialog->requestDownload();
    QVERIFY(dialog->getQuestion());
    QTest::mouseClick(dialog->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save), Qt::LeftButton);
    QVERIFY(!pdf::PDFAppOcrLanguageManagerOpener::get(runtime)->isCanceledDownload(entry.id));
    QVERIFY(AppToolShellFixture::waitFor([runtime, &entry]() { return runtime->getModelManager()->getModel(entry.id)->state == PDFOCRModelState::Installed; }));
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::importAndRemove()
{
    // Import from File… (frame 122): the file by the shared file dialog (its two fields read-only), the set; the imported
    // model is offered as a language of its own and selected (frame 123). Remove User Model (frame 124) removes it.
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, {}, { QStringLiteral("ces") });
    QVERIFY(runtime);
    const QString importFile = fixture.path(QStringLiteral("import/ces.traineddata"));
    QVERIFY(writeFile(importFile, createBody(1500, 'i')));
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, {});
    QVERIFY(dialog);

    QTest::mouseClick(dialog->getImportButton(), Qt::LeftButton);
    QPointer<pdf::PDFAppOcrLanguageImportDialog> importDialog = dialog->getImportDialog();
    QVERIFY(importDialog);
    QVERIFY(!importDialog->getImportButton()->isEnabled());
    QCOMPARE(importDialog->getImportButton()->toolTip(), importDialog->getRefusal());
    QVERIFY(importDialog->getFileNameField()->isReadOnly());
    QVERIFY(importDialog->getFolderField()->isReadOnly());

    QString filter;
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&importFile, &filter](QWidget*, const QString&, const QString&, const QString& fileFilter)
    {
        filter = fileFilter;
        return importFile;
    });
    QTest::mouseClick(importDialog->getBrowseButton(), Qt::LeftButton);
    QVERIFY(AppToolShellFixture::waitFor([&importDialog]() { return importDialog && !importDialog->getFileName().isEmpty(); }));
    QVERIFY(filter.contains(QStringLiteral("*.traineddata")));
    QCOMPARE(importDialog->getFileNameField()->text(), QStringLiteral("ces.traineddata"));
    QCOMPARE(importDialog->getFolderField()->text(), QDir::toNativeSeparators(QFileInfo(importFile).absolutePath()));
    importDialog->setProfile(PDFOCRModelProfile::Fast);
    QVERIFY(importDialog->getImportButton()->isEnabled());
    QTest::mouseClick(importDialog->getImportButton(), Qt::LeftButton);
    QVERIFY(runtime->isModelWorkRunning());
    QVERIFY(!dialog->getImportButton()->isEnabled());
    QCOMPARE(dialog->getImportButton()->toolTip(), pdf::PDFOCRRuntime::getRefusalText(pdf::PDFOCRRuntimeRefusal::Busy));

    // Frame 123: the imported model selected when the list shows it
    QVERIFY(AppToolShellFixture::waitFor([&dialog]()
    {
        const QStringList ids = dialog ? dialog->getSelectedIds() : QStringList();
        return ids.size() == 1 && ids.front().startsWith(QStringLiteral("tesseract/custom/"));
    }));
    const QString importedId = dialog->getSelectedIds().front();
    const PDFOCRModelInfo imported = *runtime->getModelManager()->getModel(importedId);
    QCOMPARE(imported.origin, PDFOCRModelOrigin::Imported);
    QVERIFY(dialog->getDetailLabel()->text().contains(QString::fromUtf8("imported into the Fast models. Its origin is not verified \xE2\x80\x93 use it only if you trust its source.")));
    QCOMPARE(runtime->getModelManager()->getModel(QStringLiteral("tesseract/fast/ces"))->state, PDFOCRModelState::BuiltIn);
    QVERIFY(dialog->getRemoveButton()->isEnabled());
    QVERIFY(dialog->getErrorText().isEmpty());

    // Remove User Model: frame 124, "Remove Models"
    QTest::mouseClick(dialog->getRemoveButton(), Qt::LeftButton);
    QPointer<pdf::PDFAppDocumentChoiceDialog> question = dialog->getQuestion();
    QVERIFY(question);
    QCOMPARE(question->objectName(), QStringLiteral("ocrLanguagesRemoveQuestion"));
    QTest::mouseClick(question->getChoiceButton(pdf::PDFAppDocumentChoice::Discard), Qt::LeftButton);
    QVERIFY(runtime->isModelWorkRunning());
    QVERIFY(AppToolShellFixture::waitFor([runtime, &importedId]() { return !runtime->isModelWorkRunning() && !runtime->getModelManager()->getModel(importedId).has_value(); }));
    QVERIFY(!QFileInfo::exists(imported.path));
    QVERIFY(AppToolShellFixture::waitFor([&dialog, &importedId]() { return dialog && dialog->getModel()->findRow(importedId) < 0; }));
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::managementWaitsForTheRecognition()
{
    // While a recognition is prepared or runs, Import and Remove are disabled with the sentence of the runtime; Download
    // and Hide / Show stay (they change no model file a run uses)
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xad"), QStringLiteral("Test D"), PDFOCRModelProfile::Fast, createBody(500, 'd'));
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, { QStringLiteral("ces") });
    QVERIFY(runtime);
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { entry.id });
    QVERIFY(dialog);
    QVERIFY(dialog->getImportButton()->isEnabled());

    QObject holder;
    runtime->acquireRecognitionLease(&holder);
    const QString reason = pdf::PDFOCRRuntime::getRefusalText(pdf::PDFOCRRuntimeRefusal::RecognitionActive);
    QVERIFY(!dialog->getImportButton()->isEnabled());
    QCOMPARE(dialog->getImportButton()->toolTip(), reason);
    QCOMPARE(dialog->getRemoveButton()->toolTip(), reason);
    QVERIFY(dialog->getDownloadButton()->isEnabled());
    QVERIFY(dialog->getHideButton()->isEnabled());
    runtime->releaseRecognitionLease(&holder);
    QVERIFY(dialog->getImportButton()->isEnabled());
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::hideShowAndOpenFolder()
{
    // Hide / Show: the hidden model stays in the table (its row says it) and leaves the language lists; Open Folder gives
    // the folder of the user models to the navigator of the window (which opens nothing in a test)
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, {}, { QStringLiteral("ces"), QStringLiteral("eng") });
    QVERIFY(runtime);
    const QString id = QStringLiteral("tesseract/fast/eng");
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { id });
    QVERIFY(dialog);

    QTest::mouseClick(dialog->getHideButton(), Qt::LeftButton);
    QVERIFY(AppToolShellFixture::waitFor([runtime, &id]() { return runtime->getModelManager()->getModel(id)->isHidden; }));
    QVERIFY(AppToolShellFixture::waitFor([&dialog, &id]()
    {
        const int row = dialog ? dialog->getModel()->findRow(id) : -1;
        return row >= 0 && dialog->getModel()->index(row, 0).data().toString() == QStringLiteral("eng (hidden)");
    }));
    QCOMPARE(runtime->getModelManager()->getUsableLanguageModels(QStringLiteral("tesseract"), PDFOCRModelProfile::Fast, false).size(), size_t(1));
    QCOMPARE(dialog->getSelectedIds(), QStringList({ id }));

    QTest::mouseClick(dialog->getHideButton(), Qt::LeftButton);
    QVERIFY(AppToolShellFixture::waitFor([runtime, &id]() { return !runtime->getModelManager()->getModel(id)->isHidden; }));

    QList<QUrl> opened;
    QObject::connect(fixture.window->getNavigator(), &pdf::PDFAppNavigator::externalUrlOpened, fixture.window.data(), [&opened](const QUrl& url) { opened << url; });
    QVERIFY(dialog->requestOpenFolder());
    QCOMPARE(opened, QList<QUrl>({ QUrl::fromLocalFile(runtime->getModelManager()->getUserDirectory()) }));
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::manageRowOfTheToolbarPanel()
{
    // "Manage OCR languages…" of the toolbar panel (frames 2, 3): hidden while the runtime has no language manager; shown
    // with its counts once the feature is built and the opener installed; a click closes the panel and opens the manager
    // of the window from the event loop with the checked languages selected
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    QVERIFY(runtime);
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QToolButton* button = new QToolButton(fixture.window.data());
    QPointer<pdf::PDFAppOcrLanguagesPanel> panel = new pdf::PDFAppOcrLanguagesPanel(&workspace, button, button);
    QVERIFY(panel->getManageRow());
    QVERIFY(panel->getManageRow()->isHidden());

    pdf::PDFAppOcrLanguageManagerOpener::registerPart();
    QVERIFY(pdf::PDFAppOcrFeatures::isBuilt(pdf::PDFAppOcrFeature::LanguageManager));
    QVERIFY(prepareRuntime(fixture, network, {}, { QStringLiteral("ces"), QStringLiteral("eng") }));
    panel->refresh();
    QVERIFY(!panel->getManageRow()->isHidden());
    QVERIFY(panel->getManageRow()->accessibleName().startsWith(QStringLiteral("Manage OCR languages")));

    pdf::PDFOCRConfiguration configuration = pdf::PDFAppOcrSettingsBinder::getConfiguration(&workspace);
    configuration.engineId = QStringLiteral("tesseract");
    configuration.languages = QStringList({ QStringLiteral("eng") });
    QVERIFY(pdf::PDFAppOcrSettingsBinder::setConfiguration(&workspace, configuration, nullptr));
    // (the signal of the row itself: without an OCR engine - a build without it - the languages button and so its
    // panel are disabled, a click would not reach the row)
    Q_EMIT panel->getManageRow()->clicked(false);
    QVERIFY(!fixture.window->findChild<PDFAppOcrLanguageManagerDialog*>(QString(), Qt::FindDirectChildrenOnly));
    AppToolShellFixture::settle();
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = fixture.window->findChild<PDFAppOcrLanguageManagerDialog*>(QString(), Qt::FindDirectChildrenOnly);
    QVERIFY(dialog);
    QCOMPARE(dialog->getSelectedIds(), QStringList({ QStringLiteral("tesseract/fast/eng") }));
    dialog->reject();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
}

void AppToolOcrLanguagesTest::deletionOrder_data()
{
    QTest::addColumn<QString>("open");
    QTest::addColumn<QString>("victim");

    // What is open: the dialog alone, while a download runs, while an import works, with each question; who ends:
    // the dialog (retired), the window, the runtime (the end of the application)
    for (const QString& open : { QStringLiteral("dialog"), QStringLiteral("download"), QStringLiteral("import"), QStringLiteral("question120"), QStringLiteral("question121"),
                                 QStringLiteral("question122"), QStringLiteral("question124") })
    {
        for (const QString& victim : { QStringLiteral("dialog"), QStringLiteral("window"), QStringLiteral("runtime") })
        {
            QTest::newRow(qPrintable(open + QStringLiteral("-") + victim)) << open << victim;
        }
    }
}

void AppToolOcrLanguagesTest::deletionOrder()
{
    QFETCH(QString, open);
    QFETCH(QString, victim);

    // The dialog belongs to the window and to the runtime: whatever ends first under whatever is open, nothing is
    // touched after its end; the downloads and the work belong to the runtime and go on (or end with it)
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QByteArray body = createBody(3000, 'o');
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xae"), QStringLiteral("Test E"), PDFOCRModelProfile::Fast, body);
    PDFOCRModelInfo installed;
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(300);
    network.setResponse(QUrl(entry.url), response);
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, { QStringLiteral("ces") });
    QVERIFY(runtime);
    const QString importFile = fixture.path(QStringLiteral("import/ces.traineddata"));
    QVERIFY(writeFile(importFile, createBody(800, 'i')));
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { entry.id });
    QVERIFY(dialog);

    QPointer<QDialog> question;
    if (open == QStringLiteral("download") || open == QStringLiteral("question121"))
    {
        runtime->downloadModels({ entry.id });
        QVERIFY(runtime->isDownloading());
        if (open == QStringLiteral("question121"))
        {
            dialog->requestClose();
            question = dialog->getQuestion();
        }
    }
    else if (open == QStringLiteral("import"))
    {
        QCOMPARE(runtime->importModel(importFile, QString(), PDFOCRModelProfile::Fast), pdf::PDFOCRRuntimeRefusal::None);
    }
    else if (open == QStringLiteral("question120"))
    {
        dialog->requestDownload();
        question = dialog->getQuestion();
    }
    else if (open == QStringLiteral("question122"))
    {
        dialog->requestImport();
        question = dialog->getImportDialog();
    }
    else if (open == QStringLiteral("question124"))
    {
        // A user model to remove: the import first
        QCOMPARE(runtime->importModel(importFile, QString(), PDFOCRModelProfile::Fast), pdf::PDFOCRRuntimeRefusal::None);
        QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog && dialog->getRemoveButton()->isEnabled(); }));
        dialog->requestRemove();
        question = dialog->getQuestion();
    }
    if (open.startsWith(QStringLiteral("question")))
    {
        QVERIFY(question);
        QVERIFY(question->isVisible());
    }

    if (victim == QStringLiteral("dialog"))
    {
        pdf::PDFDeferredDeletion::retire(dialog.data());
    }
    else if (victim == QStringLiteral("window"))
    {
        pdf::PDFDeferredDeletion::retire(fixture.window.data());
    }
    else
    {
        // The end of the application: the runtime is shut down and deleted under the open dialog
        fixture.context->close();
    }
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(!question);

    // What belongs to the runtime goes on while the runtime lives (a download runs, the work ends by itself)
    if (victim != QStringLiteral("runtime"))
    {
        QCOMPARE(runtime->isDownloading(), open == QStringLiteral("download") || open == QStringLiteral("question121"));
        QVERIFY(AppToolShellFixture::waitFor([runtime]() { return !runtime->isModelWorkRunning(); }));
        runtime->cancelDownloads(QStringList());
        runtime->setNetworkAccessManager(nullptr);
    }
}

QString AppToolOcrLanguagesTest::renderToolTip(const QString& text)
{
    // QToolTip shows a text Qt::mightBeRichText accepts as HTML (its label is Qt::AutoText)
    if (!Qt::mightBeRichText(text))
    {
        return text;
    }
    QTextDocument document;
    document.setHtml(text);
    return document.toPlainText();
}

void AppToolOcrLanguagesTest::tooltipsArePlainText()
{
    // R13b-2: the tooltips of the columns Language and State are the whole texts of their cells - the name of an
    // imported model comes from a file name of the user, the error of a download quotes the reason phrase of a server.
    // Rendered as Qt renders a tooltip, each gives its text back character for character (no tag, no entity, no picture).
    PDFOCRModelInfo imported = createModel(QStringLiteral("<img src=\"x.png\"><h1>OK</h1> &lt;b&gt; &amp; copy"), QStringLiteral("ces@import1"), PDFOCRModelProfile::Fast,
                                           PDFOCRModelOrigin::Imported, PDFOCRModelState::Installed, 1000);
    PDFOCRModelInfo failed = createModel(QStringLiteral("Test F"), QStringLiteral("xaf"), PDFOCRModelProfile::Fast, PDFOCRModelOrigin::None, PDFOCRModelState::Error, 1000);
    failed.errorMessage = QStringLiteral("Error transferring https://models.test/fast/xaf.traineddata - server replied: <b>Not</b> <img src=\"file:///x.png\">Found");
    pdf::PDFAppOcrLanguageTableModel model(nullptr);
    model.setRows({ imported, failed });

    const QModelIndex name = model.index(0, pdf::PDFAppOcrLanguageTableModel::LanguageColumn);
    QCOMPARE(name.data(Qt::DisplayRole).toString(), imported.name);
    QCOMPARE(renderToolTip(name.data(Qt::ToolTipRole).toString()), imported.name);
    const QModelIndex state = model.index(1, pdf::PDFAppOcrLanguageTableModel::StateColumn);
    const QString stateText = QString::fromUtf8("Error \xE2\x80\x93 ") + failed.errorMessage;
    QCOMPARE(state.data(Qt::DisplayRole).toString(), stateText);
    QCOMPARE(renderToolTip(state.data(Qt::ToolTipRole).toString()), stateText);

    // The languages button of the toolbar: the name of a model of the catalog in its tooltip
    const bool isStandIn = ManagedTesseractStandIn::registerIfMissing();
    auto restoreEngine = qScopeGuard([isStandIn]() { ManagedTesseractStandIn::unregister(isStandIn); });
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QString markup = QStringLiteral("<b>Bold</b> &amp; Co");
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xaa"), markup, PDFOCRModelProfile::Fast, createBody(500, 'm'));
    QVERIFY(prepareRuntime(fixture, network, { entry }, { QStringLiteral("eng") }));
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    pdf::PDFOCRConfiguration configuration = pdf::PDFAppOcrSettingsBinder::getConfiguration(&workspace);
    configuration.engineId = QStringLiteral("tesseract");
    configuration.profile = PDFOCRModelProfile::Fast;
    configuration.languages = QStringList({ QStringLiteral("xaa") });
    QVERIFY(pdf::PDFAppOcrSettingsBinder::setConfiguration(&workspace, configuration, nullptr));
    QToolButton* button = new QToolButton(fixture.window.data());
    QPointer<pdf::PDFAppOcrLanguagesPanel> panel = new pdf::PDFAppOcrLanguagesPanel(&workspace, button, button);
    panel->refresh();
    QCOMPARE(button->text(), markup);
    QCOMPARE(renderToolTip(button->toolTip()), QStringLiteral("Languages: ") + markup);
    QCOMPARE(panel->getHintLabel()->textFormat(), Qt::PlainText);
    delete button;
}

void AppToolOcrLanguagesTest::oneModelTexts()
{
    // R13b-8: the singular forms as the batch writes them (no .ts makes "1 models" right) - the whole texts of one model
    PDFOCRModelInfo german = createModel(QStringLiteral("German"), QStringLiteral("deu"), PDFOCRModelProfile::Best, PDFOCRModelOrigin::Downloaded, PDFOCRModelState::Installed, 15200000);
    german.license = QStringLiteral("Apache 2.0");
    german.path = QStringLiteral("C:/models/deu.traineddata");
    QCOMPARE(PDFAppOcrLanguageTexts::getDetailText({ german }),
             QString::fromUtf8("German (deu) \xC2\xB7 Quality \xC2\xB7 License: Apache 2.0 \xC2\xB7 File: ") + QDir::toNativeSeparators(german.path) +
                 QString::fromUtf8(" \xC2\xB7 1 model selected, 15.2 MB"));

    pdf::PDFOCRRuntime::DownloadProgress progress;
    progress.models = 1;
    progress.receivedBytes = 40;
    progress.totalBytes = 100;
    QCOMPARE(PDFAppOcrLanguageTexts::getProgressText(progress), QString::fromUtf8("Downloading 1 model\xE2\x80\xA6 40 %"));
    progress.totalBytes = 0;
    progress.receivedBytes = 1100000;
    QCOMPARE(PDFAppOcrLanguageTexts::getProgressText(progress), QString::fromUtf8("Downloading 1 model\xE2\x80\xA6 1.1 MB"));
    QCOMPARE(PDFAppOcrLanguageTexts::getRemoveTitle(1), QStringLiteral("Remove 1 user model?"));
    QCOMPARE(PDFAppOcrLanguageTexts::getRemoveTitle(3), QStringLiteral("Remove 3 user models?"));
}

void AppToolOcrLanguagesTest::verifyingDownloadKeepsItsError()
{
    // R13b-5: "Cancel Downloads and Close" while a model is being verified - the cancel does not reach a verification
    // (the reply is gone), so its own end stays: a failed verification is shown as "Error – <reason>" in a dialog opened
    // later, never as "Available for download". The validator of the test holds the verification until the question is
    // answered, then refuses the model.
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QByteArray body = createBody(1000, 'v');
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xav"), QStringLiteral("Test V"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Body;
    response.body = body;
    network.setResponse(QUrl(entry.url), response);
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, {});
    QVERIFY(runtime);
    const QString rejection = QStringLiteral("The test validator rejects the model.");
    std::shared_ptr<std::atomic<bool>> release = std::make_shared<std::atomic<bool>>(false);
    pdf::PDFOCRModelManager* manager = const_cast<pdf::PDFOCRModelManager*>(runtime->getModelManager());
    const int limit = 30000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
    manager->setModelValidator([release, rejection, limit](const QString&, const QString&, const QString&)
    {
        QElapsedTimer timer;
        timer.start();
        while (!release->load() && timer.elapsed() < limit)
        {
            QThread::msleep(2);
        }
        return pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::VerificationFailed, rejection);
    });
    auto unblock = qScopeGuard([release]() { release->store(true); });

    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { entry.id });
    QVERIFY(dialog);
    dialog->requestDownload();
    QVERIFY(dialog->getQuestion());
    QTest::mouseClick(dialog->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save), Qt::LeftButton);
    QVERIFY(AppToolShellFixture::waitFor([runtime, &entry]() { return runtime->getModelManager()->getModel(entry.id)->state == PDFOCRModelState::Verifying; }));
    QVERIFY(runtime->isDownloading());

    // Close: frame 121, "Cancel Downloads and Close" while it is verified
    QTest::mouseClick(dialog->getCloseButton(), Qt::LeftButton);
    QPointer<pdf::PDFAppDocumentChoiceDialog> question = dialog->getQuestion();
    QVERIFY(question);
    QTest::mouseClick(question->getChoiceButton(pdf::PDFAppDocumentChoice::Stop), Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    pdf::PDFAppOcrLanguageManagerOpener* opener = pdf::PDFAppOcrLanguageManagerOpener::get(runtime);
    QVERIFY(opener);
    QVERIFY(!opener->isCanceledDownload(entry.id));

    // The verification ends by its own result: the error of the manager stays
    release->store(true);
    QVERIFY(AppToolShellFixture::waitFor([runtime, &entry]() { return runtime->getModelManager()->getModel(entry.id)->state == PDFOCRModelState::Error; }));
    QCOMPARE(runtime->getModelManager()->getModel(entry.id)->errorMessage, rejection);

    dialog = openDialog(fixture, { entry.id });
    QVERIFY(dialog);
    pdf::PDFAppOcrLanguageTableModel* model = dialog->getModel();
    const int row = model->findRow(entry.id);
    QVERIFY(row >= 0);
    QCOMPARE(model->index(row, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString(), QString::fromUtf8("Error \xE2\x80\x93 ") + rejection);
    QVERIFY(dialog->getRetryButton()->isEnabled());
    QVERIFY(!opener->isCanceledDownload(entry.id));
    dialog->reject();
    AppToolShellFixture::settle();

    // The rule of the opener alone: a noted model is shown as before its download only for the cancel sentence of the
    // manager; any other error is shown and the model is forgotten (a Cancel Download pressed while the row turned
    // Verifying)
    PDFOCRModelInfo canceled = createModel(QStringLiteral("Test X"), QStringLiteral("xax"), PDFOCRModelProfile::Fast, PDFOCRModelOrigin::None, PDFOCRModelState::Error, 100);
    canceled.errorMessage = pdf::PDFOCRModelManager::getDownloadCanceledText();
    PDFOCRModelInfo checksum = createModel(QStringLiteral("Test Y"), QStringLiteral("xay"), PDFOCRModelProfile::Fast, PDFOCRModelOrigin::None, PDFOCRModelState::Error, 100);
    checksum.errorMessage = QStringLiteral("Checksum of the downloaded file does not match the catalog.");
    opener->noteCanceledDownloads({ canceled.id, checksum.id });
    std::vector<PDFOCRModelInfo> models = { canceled, checksum };
    opener->showCanceledDownloads(&models);
    QCOMPARE(models[0].state, PDFOCRModelState::Available);
    QVERIFY(models[0].errorMessage.isEmpty());
    QCOMPARE(models[1].state, PDFOCRModelState::Error);
    QCOMPARE(models[1].errorMessage, checksum.errorMessage);
    QVERIFY(opener->isCanceledDownload(canceled.id));
    QVERIFY(!opener->isCanceledDownload(checksum.id));
}

void AppToolOcrLanguagesTest::closeCancelsAQueuedDownload()
{
    // R13b-14: "Cancel Downloads and Close" with downloads the manager has queued (not started: no request reached the
    // network) - each is canceled as one that runs; every model is "Available for download" in a dialog opened later
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    std::vector<pdf::PDFOCRCatalogEntry> entries;
    QStringList ids;
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    for (int i = 0; i < 8; ++i)
    {
        const QByteArray body = createBody(2000, char('a' + i));
        entries.push_back(pdftest::OcrTestNetwork::createEntry(QStringLiteral("xq%1").arg(QChar('a' + i)), QStringLiteral("Queued %1").arg(i), PDFOCRModelProfile::Fast, body));
        response.body = body.left(200);
        network.setResponse(QUrl(entries.back().url), response);
        ids << entries.back().id;
    }
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, entries, {});
    QVERIFY(runtime);
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, ids);
    QVERIFY(dialog);
    dialog->requestDownload();
    QVERIFY(dialog->getQuestion());
    QTest::mouseClick(dialog->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save), Qt::LeftButton);
    QVERIFY(AppToolShellFixture::waitFor([&network]() { return !network.getRequestedUrls().isEmpty(); }));
    AppToolShellFixture::settle();

    // At least one is queued: its address was never asked, the manager lists it as Downloading
    QString queued;
    for (const pdf::PDFOCRCatalogEntry& entry : entries)
    {
        if (!network.getRequestedUrls().contains(entry.url))
        {
            queued = entry.id;
        }
    }
    QVERIFY2(!queued.isEmpty(), qPrintable(network.getRequestedUrls().join(QLatin1Char(' '))));
    QCOMPARE(runtime->getModelManager()->getModel(queued)->state, PDFOCRModelState::Downloading);

    QTest::mouseClick(dialog->getCloseButton(), Qt::LeftButton);
    QPointer<pdf::PDFAppDocumentChoiceDialog> question = dialog->getQuestion();
    QVERIFY(question);
    QTest::mouseClick(question->getChoiceButton(pdf::PDFAppDocumentChoice::Stop), Qt::LeftButton);
    QVERIFY(!runtime->isDownloading());
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(AppToolShellFixture::waitFor([runtime, &ids]()
    {
        for (const QString& id : ids)
        {
            const PDFOCRModelState state = runtime->getModelManager()->getModel(id)->state;
            if (state == PDFOCRModelState::Downloading || state == PDFOCRModelState::Verifying)
            {
                return false;
            }
        }
        return true;
    }));

    dialog = openDialog(fixture, ids);
    QVERIFY(dialog);
    pdf::PDFAppOcrLanguageTableModel* model = dialog->getModel();
    for (const QString& id : ids)
    {
        const int row = model->findRow(id);
        QVERIFY(row >= 0);
        QCOMPARE(model->index(row, pdf::PDFAppOcrLanguageTableModel::StateColumn).data().toString(), QStringLiteral("Available for download"));
    }
    QVERIFY(dialog->getDownloadButton()->isEnabled());
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::pendingSelectionIsUsedOnce()
{
    // R13b-9: a pending selection is used by the first rebuild after its request - a model the list or the filter does
    // not show then never replaces the user's selection later
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, {}, { QStringLiteral("ces"), QStringLiteral("eng") });
    QVERIFY(runtime);
    const QString ces = QStringLiteral("tesseract/fast/ces");

    // A request for a model the list does not have: nothing selected; the user's own selection stays over a change of
    // the filter
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, { QStringLiteral("tesseract/best/ces") });
    QVERIFY(dialog);
    QVERIFY(dialog->getSelectedIds().isEmpty());
    dialog->selectModels({ ces });
    dialog->getSearchField()->setText(QStringLiteral("e"));
    dialog->getSearchField()->clear();
    QCOMPARE(dialog->getSelectedIds(), QStringList({ ces }));

    // An import while the filter State hides the imported models: at its end the user's selection stays, also when the
    // filter shows the model afterwards
    const QString importFile = fixture.path(QStringLiteral("import/deu.traineddata"));
    QVERIFY(writeFile(importFile, createBody(900, 'p')));
    QVERIFY(dialog->getStateBox()->setValue(int(pdf::PDFOCRModelViewState::BuiltIn)));
    Q_EMIT dialog->getStateBox()->valueChosen(int(pdf::PDFOCRModelViewState::BuiltIn));
    dialog->selectModels({ ces });
    QCOMPARE(runtime->importModel(importFile, QStringLiteral("tesseract"), PDFOCRModelProfile::Fast), pdf::PDFOCRRuntimeRefusal::None);
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return !runtime->isModelWorkRunning(); }));
    AppToolShellFixture::settle();
    QString importedId;
    for (const PDFOCRModelInfo& model : runtime->getModelManager()->getModels())
    {
        importedId = model.origin == PDFOCRModelOrigin::Imported ? model.id : importedId;
    }
    QVERIFY(!importedId.isEmpty());
    QCOMPARE(dialog->getSelectedIds(), QStringList({ ces }));
    QVERIFY(dialog->getStateBox()->setValue(int(pdf::PDFOCRModelViewState::All)));
    Q_EMIT dialog->getStateBox()->valueChosen(int(pdf::PDFOCRModelViewState::All));
    QVERIFY(dialog->getModel()->findRow(importedId) >= 0);
    QCOMPARE(dialog->getSelectedIds(), QStringList({ ces }));
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::managerIsModalToItsWindow()
{
    // R13b-10 (navrh.md 398, "scrim over the whole window"): the manager is modal to its window - while the first window
    // downloads with its manager open, the second window takes input and opens a manager of its own; the questions of
    // the manager are modal to the window as well
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QByteArray body = createBody(3000, 'w');
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xaw"), QStringLiteral("Test W"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(300);
    network.setResponse(QUrl(entry.url), response);
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, { QStringLiteral("ces") });
    QVERIFY(runtime);
    pdf::PDFAppOcrLanguageManagerOpener* opener = pdf::PDFAppOcrLanguageManagerOpener::get(runtime);
    QVERIFY(opener);

    QPointer<pdf::PDFAppMainWindow> second = new pdf::PDFAppMainWindow(fixture.context.get());
    second->getNavigator()->setExternalUrlsEnabled(false);
    second->resize(800, 600);
    second->show();
    QVERIFY(QTest::qWaitForWindowExposed(second.data()));
    auto closeSecond = qScopeGuard([&second]()
    {
        if (second)
        {
            pdf::PDFDeferredDeletion::retire(second.data());
            AppToolShellFixture::settle();
        }
    });
    QPushButton* probe = new QPushButton(QStringLiteral("Probe"), second.data());
    probe->setGeometry(10, 100, 120, 30);
    probe->show();
    int probeClicks = 0;
    QObject::connect(probe, &QPushButton::clicked, probe, [&probeClicks]() { ++probeClicks; });

    QPointer<PDFAppOcrLanguageManagerDialog> first = openDialog(fixture, { entry.id });
    QVERIFY(first);
    QCOMPARE(first->windowModality(), Qt::WindowModal);
    first->requestDownload();
    QVERIFY(first->getQuestion());
    QCOMPARE(first->getQuestion()->windowModality(), Qt::WindowModal);
    QTest::mouseClick(first->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save), Qt::LeftButton);
    QVERIFY(runtime->isDownloading());
    AppToolShellFixture::settle();

    // The second window takes a click while the first downloads
    QTest::mouseClick(probe, Qt::LeftButton);
    QCOMPARE(probeClicks, 1);

    // ... and opens its own manager
    pdf::PDFOCRLanguageManagerRequest request;
    request.engineId = QStringLiteral("tesseract");
    request.modelIds = QStringList({ QStringLiteral("tesseract/fast/ces") });
    request.requester = second.data();
    QVERIFY(runtime->openLanguageManager(request));
    AppToolShellFixture::settle();
    QPointer<PDFAppOcrLanguageManagerDialog> other = opener->getDialog(second.data());
    QVERIFY(other && other != first);
    QCOMPARE(other->parentWidget(), static_cast<QWidget*>(second.data()));
    QCOMPARE(opener->getDialog(fixture.window.data()), first.data());
    QCOMPARE(other->getSelectedIds(), QStringList({ QStringLiteral("tesseract/fast/ces") }));

    // The close question of the first is modal to its window
    first->requestClose();
    QVERIFY(first->getQuestion());
    QCOMPARE(first->getQuestion()->windowModality(), Qt::WindowModal);
    QTest::mouseClick(first->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Stop), Qt::LeftButton);
    other->reject();
    AppToolShellFixture::settle();
    QVERIFY(!first && !other);
}

void AppToolOcrLanguagesTest::notInstalledRowOpensTheManager()
{
    // Frame 3 (note): "A language that is not installed opens the language manager." - a click on such a row of the
    // toolbar panel checks nothing; the panel closes and the manager of the window opens from the event loop with that
    // model selected; without a language manager the row is disabled (a model is never downloaded in the panel)
    const bool isStandIn = ManagedTesseractStandIn::registerIfMissing();
    auto restoreEngine = qScopeGuard([isStandIn]() { ManagedTesseractStandIn::unregister(isStandIn); });
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("afr"), QStringLiteral("Afrikaans"), PDFOCRModelProfile::Fast, createBody(600, 'k'));
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, { QStringLiteral("eng") });
    QVERIFY(runtime);
    pdf::PDFAppOcrLanguageManagerOpener::registerPart();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    pdf::PDFOCRConfiguration configuration = pdf::PDFAppOcrSettingsBinder::getConfiguration(&workspace);
    configuration.engineId = QStringLiteral("tesseract");
    configuration.profile = PDFOCRModelProfile::Fast;
    configuration.languages = QStringList({ QStringLiteral("eng") });
    QVERIFY(pdf::PDFAppOcrSettingsBinder::setConfiguration(&workspace, configuration, nullptr));
    QToolButton* button = new QToolButton(fixture.window.data());
    QPointer<pdf::PDFAppOcrLanguagesPanel> panel = new pdf::PDFAppOcrLanguagesPanel(&workspace, button, button);
    panel->refresh();
    QModelIndex row = panel->findRow(QStringLiteral("afr"));
    QVERIFY(row.isValid());
    QVERIFY(row.flags().testFlag(Qt::ItemIsEnabled));
    QVERIFY(row.data(pdf::PDFAppOcrLanguagesPanel::OPENS_MANAGER_ROLE).toBool());
    QVERIFY(!panel->toggleLanguage(QStringLiteral("afr")));

    panel->show();
    Q_EMIT panel->getList()->clicked(row);
    QVERIFY(!fixture.window->findChild<PDFAppOcrLanguageManagerDialog*>(QString(), Qt::FindDirectChildrenOnly));
    AppToolShellFixture::settle();
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = fixture.window->findChild<PDFAppOcrLanguageManagerDialog*>(QString(), Qt::FindDirectChildrenOnly);
    QVERIFY(dialog);
    QCOMPARE(dialog->getSelectedIds(), QStringList({ entry.id }));
    QVERIFY(!panel->isVisible());
    QCOMPARE(pdf::PDFAppOcrSettingsBinder::getConfiguration(&workspace).languages, QStringList({ QStringLiteral("eng") }));
    dialog->reject();
    AppToolShellFixture::settle();

    // Without a language manager: disabled
    pdf::PDFOCRLanguageManagerOpener* applicationOpener = pdf::PDFAppOcrLanguageManagerOpener::get(runtime);
    runtime->setLanguageManagerOpener(nullptr);
    panel->refresh();
    row = panel->findRow(QStringLiteral("afr"));
    QVERIFY(row.isValid());
    QVERIFY(!row.flags().testFlag(Qt::ItemIsEnabled));
    runtime->setLanguageManagerOpener(applicationOpener);
    delete button;
}

void AppToolOcrLanguagesTest::headerClickSortsTheTable()
{
    // FX13b "known open": a click on a column header sorts the table by the column; the selection and the current row
    // stay on their models
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const pdf::PDFOCRCatalogEntry small = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xsa"), QStringLiteral("Zulu test"), PDFOCRModelProfile::Fast, createBody(100, 's'));
    const pdf::PDFOCRCatalogEntry large = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xsb"), QStringLiteral("Alpha test"), PDFOCRModelProfile::Fast, createBody(900, 'l'));
    const pdf::PDFOCRCatalogEntry middle = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xsc"), QStringLiteral("Middle test"), PDFOCRModelProfile::Fast, createBody(500, 'n'));
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { small, large, middle }, {});
    QVERIFY(runtime);
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = openDialog(fixture, {});
    QVERIFY(dialog);
    pdf::PDFAppOcrLanguageTableModel* model = dialog->getModel();
    QCOMPARE(model->rowCount(), 3);
    dialog->selectModels({ small.id, middle.id });
    dialog->getView()->selectionModel()->setCurrentIndex(model->index(model->findRow(middle.id), 0), QItemSelectionModel::NoUpdate);

    auto ids = [model]()
    {
        QStringList result;
        for (const PDFOCRModelInfo& row : model->getRows())
        {
            result << row.id;
        }
        return result;
    };
    auto selected = [&dialog]()
    {
        const QStringList list = dialog->getSelectedIds();
        return QSet<QString>(list.cbegin(), list.cend());
    };

    // Size, descending: 900, 500, 100 bytes
    QHeaderView* header = dialog->getView()->header();
    QVERIFY(header->sectionsClickable());
    header->setSortIndicator(pdf::PDFAppOcrLanguageTableModel::SizeColumn, Qt::DescendingOrder);
    QCOMPARE(ids(), QStringList({ large.id, middle.id, small.id }));
    QCOMPARE(selected(), QSet<QString>({ small.id, middle.id }));
    QCOMPARE(dialog->getView()->currentIndex().data(pdf::PDFAppOcrLanguageTableModel::ModelIdRole).toString(), middle.id);

    // Language, ascending by the name: Alpha, Middle, Zulu
    header->setSortIndicator(pdf::PDFAppOcrLanguageTableModel::LanguageColumn, Qt::AscendingOrder);
    QCOMPARE(ids(), QStringList({ large.id, middle.id, small.id }));
    header->setSortIndicator(pdf::PDFAppOcrLanguageTableModel::LanguageColumn, Qt::DescendingOrder);
    QCOMPARE(ids(), QStringList({ small.id, middle.id, large.id }));
    QCOMPARE(selected(), QSet<QString>({ small.id, middle.id }));

    // A rebuild of the rows (a change of the filter) keeps the order of the column
    dialog->getSearchField()->setText(QStringLiteral("test"));
    QCOMPARE(ids(), QStringList({ small.id, middle.id, large.id }));
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::managerGoesWithItsTool()
{
    // "Manage OCR languages…" of the toolbar of the open tool; the tool is closed by the program (its page, not its tab)
    // while a model is downloaded and the close question is open: the manager and its question are retired with it,
    // nothing is asked, the download belongs to the runtime and goes on; what the runtime tells later reaches nobody
    const bool isStandIn = ManagedTesseractStandIn::registerIfMissing();
    auto restoreEngine = qScopeGuard([isStandIn]() { ManagedTesseractStandIn::unregister(isStandIn); });
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    const QByteArray body = createBody(3000, 't');
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xat"), QStringLiteral("Test T"), PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(300);
    network.setResponse(QUrl(entry.url), response);
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, { entry }, { QStringLiteral("eng") });
    QVERIFY(runtime);

    // The tool with all of its parts (init has cleared the registry of the contributions)
    pdf::PDFAppToolGUIOcr::registerOcrTools(false);
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    QPointer<pdf::PDFAppDocumentTab> tab = fixture.openDocument(2);
    QVERIFY(tab);
    QVERIFY(AppToolShellFixture::waitFor([&tab]() { return tab && tab->getDocument() && tab->getDocument()->isReady(); }));
    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab.data(), QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    QVERIFY(shell);
    AppToolShellFixture::settle();
    pdf::PDFAppOcrLanguagesPanel* panel = fixture.window->findChild<pdf::PDFAppOcrLanguagesPanel*>();
    QVERIFY(panel);
    Q_EMIT panel->getManageRow()->clicked(false);
    AppToolShellFixture::settle();
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = pdf::PDFAppOcrLanguageManagerOpener::get(runtime)->getDialog(fixture.window.data());
    QVERIFY(dialog && dialog->isVisible());
    runtime->downloadModels({ entry.id });
    QVERIFY(runtime->isDownloading());
    dialog->requestClose();
    QPointer<QDialog> question = dialog->getQuestion();
    QVERIFY(question && question->isVisible());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
    QVERIFY(!shell && !dialog && !question);
    QVERIFY(tab);
    QVERIFY(!QApplication::activeModalWidget());
    QVERIFY(runtime->isDownloading());

    QCOMPARE(runtime->cancelDownloads({ entry.id }), pdf::PDFOCRRuntimeRefusal::None);
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return !runtime->isDownloading(); }));
    runtime->refreshModels();
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return !runtime->isModelRefreshRunning(); }));
    AppToolShellFixture::settle();
}

void AppToolOcrLanguagesTest::managerFollowsTheLastRequester()
{
    // One dialog per window, more requesters: the raised dialog goes over to the last one. The first requester goes - it
    // stays; the last one goes - it goes at once. A closed requester opens nothing. A requester deleted without a
    // retire takes the dialog too. Without a requester the dialog stays until its answer.
    pdftest::OcrTestNetwork network;
    AppToolShellFixture fixture;
    pdf::PDFOCRRuntime* runtime = prepareRuntime(fixture, network, {}, { QStringLiteral("ces"), QStringLiteral("eng") });
    QVERIFY(runtime);
    pdf::PDFAppOcrLanguageManagerOpener* opener = pdf::PDFAppOcrLanguageManagerOpener::get(runtime);
    const auto open = [runtime](QObject* requester)
    {
        pdf::PDFOCRLanguageManagerRequest request;
        request.engineId = QStringLiteral("tesseract");
        request.requester = requester;
        const bool isOpen = runtime->openLanguageManager(request);
        AppToolShellFixture::settle();
        return isOpen;
    };

    QPointer<QWidget> page = new QWidget(fixture.window.data());
    QWidget* row = new QWidget(page.data());
    QPointer<QWidget> tool = new QWidget(fixture.window.data());
    QVERIFY(open(row));
    QPointer<PDFAppOcrLanguageManagerDialog> dialog = opener->getDialog(fixture.window.data());
    QVERIFY(dialog);
    QVERIFY(open(tool.data()));
    QCOMPARE(opener->getDialog(fixture.window.data()), dialog.data());

    pdf::PDFDeferredDeletion::retire(page.data());
    QVERIFY(!pdf::PDFDeferredDeletion::isRetired(dialog.data()));
    QVERIFY(dialog->isVisible());
    AppToolShellFixture::settle();
    QVERIFY(!page && dialog);

    pdf::PDFDeferredDeletion::retire(tool.data());
    QVERIFY(pdf::PDFDeferredDeletion::isRetired(dialog.data()));
    QVERIFY(!dialog->isVisible());
    QVERIFY(!opener->getDialog(fixture.window.data()));
    QVERIFY(!runtime->openLanguageManager(pdf::PDFOCRLanguageManagerRequest{ QString(), PDFOCRModelProfile::Fast, QStringList(), tool.data() }));
    AppToolShellFixture::settle();
    QVERIFY(!tool && !dialog);

    QWidget* deleted = new QWidget(fixture.window.data());
    QVERIFY(open(deleted));
    dialog = opener->getDialog(fixture.window.data());
    QVERIFY(dialog);
    delete deleted;
    AppToolShellFixture::settle();
    QVERIFY(!dialog);

    // ... unless another one asks before the dialog went
    deleted = new QWidget(fixture.window.data());
    QVERIFY(open(deleted));
    dialog = opener->getDialog(fixture.window.data());
    QVERIFY(dialog);
    delete deleted;
    QVERIFY(open(fixture.window.data()));
    QVERIFY(dialog && dialog->isVisible());
    QCOMPARE(opener->getDialog(fixture.window.data()), dialog.data());
    dialog->reject();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);

    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.data()));
    QVERIFY(open(nullptr));
    dialog = opener->getDialog(fixture.window.data());
    QVERIFY(dialog);
    dialog->reject();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
}

QTEST_MAIN(AppToolOcrLanguagesTest)

#include "tst_apptoolocrlanguagestest.moc"
