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

// Recognize Text (OCR), stage O2, package PANEL: the Settings tab (the sections Recognition, Image
// and Output), the profiles, the languages panel, the card of the phase and the toolbar part.
// Expected values come from the frames (GUI_overhaul/ocr_tool/navrh.md) and the bounds of
// PDFOCRConfiguration::validate; the rows that need a body of another package of the stage are
// marked "needs <PACKAGE>".

#include "apptoolshellfixture.h"
#include "applocaleguard.h"

#include "pdfappcontext.h"
#include "pdfapplocale.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrimagesection.h"
#include "pdfappocrlanguagesmenu.h"
#include "pdfappocroutputsection.h"
#include "pdfappocrpanel.h"
#include "pdfappocrprofilemenu.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrremovelayer.h"
#include "pdfappocrresultcard.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrrepository.h"

#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrheadlessrun.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"
#include "pdfthemeiconengine.h"

#include "pdffluentwidgets.h"

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFocusEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QThread>
#include <QToolButton>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <memory>
#include <set>

using namespace pdftest;
using pdf::PDFAppOcrFeature;
using pdf::PDFAppOcrFeatures;
using Binder = pdf::PDFAppOcrSettingsBinder;

class AppToolOcrSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The texts and the tables of the frames
    void choiceTables();
    void noteText();
    void languagesButtonText();
    void cardTextsProgress();
    void cardTextsResult();
    void cardTextsNotices();
    void imageTexts();

    // The values and their storage
    void runPolicyLoadRules();
    void binderValidatesAndStores();
    void recognitionCardWritesValues();
    void recognitionCardBoundsAndRefusal();
    void recognitionCardLayoutsSwitch();
    void imageBlockWritesValues();
    void outputBlockModes();

    // The page
    void sectionsByRuleB();
    void toolbarLanguagesButton();
    void profilesSaveOverwriteDelete();
    void profileOtherEngine();
    void profileMissingModels();
    void languagesPanelOrderAndSearch();
    void cardInPhases();
    void cardRemainingAndFailedPages();
    void cardRestoredErrorIsNoFailure();
    void againSlotText();
    void keyboardAndAccessibleNames();
    void rightToLeft();
    void deletionOrder();
    void profileRowQueuesItsWork();
    void commitPendingValuesOfTheSections();
    void cardOfARunOfChosenPages();
    void cardOfPagesTheAnalysisSkipped();
    void exportOnlyCallouts();

    // The fixes after the reviews R11a / R11b (stage O3, FX11a)
    void onlyReviewedCountBeforeTheWrite();

    // The fixes after the review R11c (stage O3, FX11c)
    void forecastKeptOverARun();

private:
    static int timeout(int milliseconds = 30000);

    /// The configuration of the workspace with the test engine and the languages
    static bool useTestEngine(pdf::PDFAppOcrWorkspace* workspace, const QStringList& languages);

    /// A document of empty pages of a letter
    static pdf::PDFDocumentPointer createDocument(int pageCount);

    /// A result of a page of the held revision with \p wordCount words
    static bool addResult(pdf::PDFAppOcrWorkspace* workspace, pdf::PDFInteger pageIndex, pdf::PDFOCRPageState state, int wordCount);

    /// A plan of hand-written pages
    static pdf::PDFOCRRunPagePlan pagePlan(pdf::PDFInteger pageIndex, pdf::PDFOCRRunPagePlan::Outcome outcome, pdf::PDFOCRRunPagePlan::SkipReason reason);

    static void sendFocusOut(QWidget* widget);
    static void registerParts();

    /// A scan built in memory: each page a gray image with a dark bar; the pages of \p textPages
    /// carry a line of visible text (Helvetica) instead
    static pdf::PDFDocumentPointer createScan(int pageCount, const std::set<int>& textPages);

    /// A run of one worker without blank page detection over the test engine, whose handler waits
    /// in each page until the gate opens (it does not notice a stop)
    bool useGatedEngine(pdf::PDFAppOcrWorkspace* workspace);

    /// The row of a card by its object name (nullptr = none)
    static pdf::PDFTileRow* findRow(pdf::PDFAppOcrResultCard* card, const QString& objectName);

    std::shared_ptr<pdf::PDFOCRTestEngineFactory> m_testEngine;
    QTemporaryDir m_temporaryDirectory;
    std::atomic<int> m_entered = { 0 };
    std::atomic<bool> m_isGateOpen = { false };
};

int AppToolOcrSettingsTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void AppToolOcrSettingsTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
    m_testEngine = std::make_shared<pdf::PDFOCRTestEngineFactory>();

    // The numbers of the texts are those of the user interface (English, United States), not of the system
    pdf::PDFAppLocale::setUiLocale(pdf::PDFAppLocale::getDefaultUiLocale());
}

void AppToolOcrSettingsTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrSettingsTest::init()
{
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

void AppToolOcrSettingsTest::cleanup()
{
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

bool AppToolOcrSettingsTest::useTestEngine(pdf::PDFAppOcrWorkspace* workspace, const QStringList& languages)
{
    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(workspace);
    configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
    configuration.languages = languages;
    return Binder::setConfiguration(workspace, configuration, nullptr);
}

pdf::PDFDocumentPointer AppToolOcrSettingsTest::createDocument(int pageCount)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(QRectF(0, 0, 612, 792));
    }
    return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

bool AppToolOcrSettingsTest::addResult(pdf::PDFAppOcrWorkspace* workspace, pdf::PDFInteger pageIndex, pdf::PDFOCRPageState state, int wordCount)
{
    pdf::PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = state;
    result.pageFingerprint = QByteArrayLiteral("fingerprint");
    if (state == pdf::PDFOCRPageState::Error)
    {
        result.error = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Unknown, QStringLiteral("damaged image"));
    }
    if (wordCount > 0)
    {
        pdf::PDFOCRBlock block;
        pdf::PDFOCRLine line;
        for (int i = 0; i < wordCount; ++i)
        {
            pdf::PDFOCRWord word;
            word.id = result.allocateId();
            word.text = QStringLiteral("word");
            line.words.push_back(word);
        }
        block.lines.push_back(line);
        result.blocks.push_back(block);
    }
    return workspace->getState()->setPageResult(workspace->getState()->getRevision(), result);
}

pdf::PDFOCRRunPagePlan AppToolOcrSettingsTest::pagePlan(pdf::PDFInteger pageIndex, pdf::PDFOCRRunPagePlan::Outcome outcome, pdf::PDFOCRRunPagePlan::SkipReason reason)
{
    pdf::PDFOCRRunPagePlan page;
    page.pageIndex = pageIndex;
    page.outcome = outcome;
    page.skipReason = reason;
    return page;
}

void AppToolOcrSettingsTest::sendFocusOut(QWidget* widget)
{
    QFocusEvent event(QEvent::FocusOut, Qt::TabFocusReason);
    QCoreApplication::sendEvent(widget, &event);
}

void AppToolOcrSettingsTest::registerParts()
{
    pdf::PDFAppOcrPanelPart::registerPart();
    pdf::PDFAppOcrToolbarPart::registerPart();
}

pdf::PDFDocumentPointer AppToolOcrSettingsTest::createScan(int pageCount, const std::set<int>& textPages)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 400));
        if (textPages.count(i))
        {
            // A line of visible text: a page the run skips by the default policy of the existing text
            QByteArray content("BT\n/F1 12 Tf 30 300 Td (Invoice 2026) Tj\nET\n");
            pdf::PDFDictionaryBuilder contentDictionary;
            contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
            const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), std::move(content))));
            pdf::PDFDictionaryBuilder fontDictionary;
            fontDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Type"), pdf::PDFObject::createName("Font"));
            fontDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Subtype"), pdf::PDFObject::createName("Type1"));
            fontDictionary.addEntry(pdf::PDFInplaceOrMemoryString("BaseFont"), pdf::PDFObject::createName("Helvetica"));
            const pdf::PDFObjectReference font = builder.addObject(pdf::PDFObject::createDictionary(std::move(fontDictionary)));
            pdf::PDFDictionaryBuilder fonts;
            fonts.addEntry(pdf::PDFInplaceOrMemoryString("F1"), pdf::PDFObject::createReference(font));
            pdf::PDFDictionaryBuilder resources;
            resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), pdf::PDFObject::createDictionary(std::move(fonts)));
            pdf::PDFDictionaryBuilder pageUpdate;
            pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Resources"), pdf::PDFObject::createDictionary(std::move(resources)));
            pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
            builder.mergeTo(page, pdf::PDFObject::createDictionary(std::move(pageUpdate)));
            continue;
        }

        // A scan: one gray image over the whole page with a dark bar (no text, no vector content)
        pdf::PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.begin(page);
        if (!painter)
        {
            return pdf::PDFDocumentPointer();
        }
        QImage image(150, 200, QImage::Format_RGB32);
        image.fill(QColor(240, 240, 240));
        for (int y = 30; y < 50; ++y)
        {
            for (int x = 20; x < 120; ++x)
            {
                image.setPixel(x, y, qRgb(20, 20, 20));
            }
        }
        painter->drawImage(QRectF(0, 0, 300, 400), image);
        contentBuilder.end(painter);
    }
    return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

bool AppToolOcrSettingsTest::useGatedEngine(pdf::PDFAppOcrWorkspace* workspace)
{
    m_entered = 0;
    m_isGateOpen = false;
    m_testEngine->setRecognitionDelay(0);
    m_testEngine->setHandler([this](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl*)
    {
        // Bounded: the gate opens or the limit of the test passes; a stop is not noticed (the page ends with its result)
        ++m_entered;
        QElapsedTimer timer;
        timer.start();
        while (!m_isGateOpen.load() && timer.elapsed() < timeout())
        {
            QThread::msleep(2);
        }

        pdf::PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        pdf::PDFOCRRawBlock block;
        block.rect = QRectF(0, 0, 100, 20);
        pdf::PDFOCRRawLine line;
        line.rect = QRectF(0, 0, 100, 20);
        line.text = QStringLiteral("recognized line");
        block.lines.push_back(line);
        output.blocks.push_back(block);
        return output;
    });

    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(workspace);
    configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = 1;
    configuration.detectBlankPages = false;
    return Binder::setConfiguration(workspace, configuration, nullptr);
}

pdf::PDFTileRow* AppToolOcrSettingsTest::findRow(pdf::PDFAppOcrResultCard* card, const QString& objectName)
{
    if (!card)
    {
        return nullptr;
    }
    for (pdf::PDFTileRow* row : card->getRows())
    {
        if (row->objectName() == objectName)
        {
            return row;
        }
    }
    return nullptr;
}

// -------------------------------------------------------------------------
// The texts and the tables of the frames
// -------------------------------------------------------------------------

void AppToolOcrSettingsTest::choiceTables()
{
    using Card = pdf::PDFAppOcrRecognitionCard;
    using Image = pdf::PDFAppOcrImageBlock;
    using Output = pdf::PDFAppOcrOutputBlock;

    // Frame convert-ocr-menus-quality
    const std::vector<pdf::PDFAppOcrChoice> models = Card::getModelChoices();
    QCOMPARE(models.size(), size_t(3));
    QCOMPARE(models[0].value, int(pdf::PDFOCRModelProfile::Fast));
    QCOMPARE(models[0].title, QStringLiteral("Fast"));
    QCOMPARE(models[0].description, QStringLiteral("Built-in models · fastest"));
    QCOMPARE(models[1].value, int(pdf::PDFOCRModelProfile::Standard));
    QCOMPARE(models[2].value, int(pdf::PDFOCRModelProfile::Best));
    QCOMPARE(models[2].title, QStringLiteral("Quality"));

    // Frames convert-ocr-menus-layout (five + the switch) and -menus-layout-all (twelve + the switch)
    const std::vector<pdf::PDFAppOcrChoice> basic = Card::getLayoutChoices(false);
    QCOMPARE(basic.size(), size_t(6));
    const std::vector<int> basicValues = { 3, 4, 6, 7, 11, Card::SHOW_ALL_LAYOUTS };
    for (size_t i = 0; i < basic.size(); ++i)
    {
        QCOMPARE(basic[i].value, basicValues[i]);
    }
    QCOMPARE(basic[0].description, QStringLiteral("Finds columns and blocks itself"));
    QCOMPARE(basic[4].description, QStringLiteral("As much text as possible, no order (forms, posters)"));
    QCOMPARE(basic[5].description, QStringLiteral("All 12 layouts with their number"));
    const std::vector<pdf::PDFAppOcrChoice> all = Card::getLayoutChoices(true);
    QCOMPARE(all.size(), size_t(13));
    QCOMPARE(all[0].description, QStringLiteral("3 · Finds columns and blocks itself"));
    QCOMPARE(all[5].title, QStringLiteral("Automatic with orientation detection"));
    QCOMPARE(all[5].description, QStringLiteral("1 · Also detects the orientation and the script"));
    QCOMPARE(all[11].description, QStringLiteral("13 · One text line without engine adjustments"));
    QCOMPARE(all[12].description, QStringLiteral("Turn off to offer only the five layouts above"));
    for (const pdf::PDFAppOcrChoice& choice : all)
    {
        // OrientationOnly (0) and SegmentationOnly (2) recognize no text
        QVERIFY(choice.value != 0 && choice.value != 2);
    }

    // Frame convert-ocr-menus-existing-text: the drawn regions only with the regions of stage O4
    QCOMPARE(Card::getExistingTextChoices(false).size(), size_t(3));
    QCOMPARE(Card::getExistingTextChoices(true).size(), size_t(4));
    QCOMPARE(Card::getExistingTextChoices(true)[1].value, int(pdf::PDFOCRExistingTextPolicy::AddInRegions));
    QCOMPARE(Card::getExistingTextChoices(false)[1].title, QStringLiteral("Replace the text layer from PDF4QT"));

    // Frame convert-ocr-menus-mixed
    const std::vector<pdf::PDFAppOcrChoice> mixed = Card::getMixedPagesChoices();
    QCOMPARE(mixed.size(), size_t(3));
    QCOMPARE(mixed[1].value, int(pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText));
    QCOMPARE(mixed[1].title, QStringLiteral("Recognize the images with the text masked"));

    // Frame convert-ocr-section-advanced-menus: the modes 1 and 3 with their number tiles
    const std::vector<pdf::PDFAppOcrChoice> modes = Card::getEngineModeChoices();
    QCOMPARE(modes.size(), size_t(2));
    QCOMPARE(modes[0].title, QStringLiteral("1 – LSTM neural network"));
    QCOMPARE(modes[0].tileText, QStringLiteral("1"));
    QCOMPARE(modes[1].value, int(pdf::PDFOCREngineMode::Default));

    // Frame convert-ocr-menus-image
    const std::vector<pdf::PDFAppOcrChoice> resolutions = Image::getResolutionChoices();
    QCOMPARE(resolutions.size(), size_t(5));
    QCOMPARE(resolutions[3].value, 600);
    QCOMPARE(resolutions[3].description, QStringLiteral("Very small print, four times the memory"));
    QCOMPARE(resolutions[4].value, Image::CUSTOM_RESOLUTION);
    QCOMPARE(resolutions[4].description, QStringLiteral("150 – 1,200 DPI")); // R10c-9: the numbers by PDFAppLocale (O17)
    QCOMPARE(Image::getRotationChoices().size(), size_t(4));
    QCOMPARE(Image::getRotationChoices()[3].value, 270);
    QCOMPARE(Image::getBinarizationChoices()[1].title, QStringLiteral("Otsu (PDF4QT)"));

    // Owner E: the modes the one rule allows - Off and Lossless, never a lossy one
    const std::vector<pdf::PDFAppOcrChoice> compression = Output::getModeChoices();
    QCOMPARE(compression.size(), size_t(2));
    QCOMPARE(compression[0].value, int(pdf::PDFOCRCompressionMode::Off));
    QCOMPARE(compression[1].value, int(pdf::PDFOCRCompressionMode::Lossless));
    for (const pdf::PDFAppOcrChoice& choice : compression)
    {
        QVERIFY(pdf::PDFOCRHeadlessRun::isCompressionModeAllowed(pdf::PDFOCRCompressionMode(choice.value)));
    }
    QCOMPARE(Output::getEncodingChoices()[1].tileText, QStringLiteral("JB2"));

    // Every icon of the lists exists in the icons of the design
    std::vector<pdf::PDFAppOcrChoice> every = all;
    for (const std::vector<pdf::PDFAppOcrChoice>& list : { models, Card::getExistingTextChoices(true), mixed, resolutions, Image::getRotationChoices(),
                                                           Image::getBinarizationChoices(), compression, Output::getEncodingChoices() })
    {
        every.insert(every.end(), list.cbegin(), list.cend());
    }
    for (const pdf::PDFAppOcrChoice& choice : every)
    {
        QVERIFY2(choice.iconName.isEmpty() ? !choice.tileText.isEmpty() : pdf::PDFThemeIcons::hasIcon(choice.iconName), qPrintable(choice.title));
    }
}

void AppToolOcrSettingsTest::noteText()
{
    using Card = pdf::PDFAppOcrRecognitionCard;
    using Plan = pdf::PDFOCRRunPagePlan;

    // Frame convert-ocr: 48 checked pages, 45 recognized, pages 4, 5, 6 skipped
    pdf::PDFOCRRunPlan plan;
    plan.recognizeCount = 45;
    plan.skipCount = 3;
    plan.pages.push_back(pagePlan(0, Plan::Outcome::Recognize, Plan::SkipReason::None));
    plan.pages.push_back(pagePlan(3, Plan::Outcome::Skip, Plan::SkipReason::VisibleText));
    plan.pages.push_back(pagePlan(4, Plan::Outcome::Skip, Plan::SkipReason::MixedContent));
    plan.pages.push_back(pagePlan(5, Plan::Outcome::Skip, Plan::SkipReason::OwnLayer));
    QCOMPARE(Card::getNoteText(plan, 48, 0, {}),
             QStringLiteral("48 checked pages: 45 to recognize, 3 to skip (4: visible text, 5: text and scanned images, 6: text layer from PDF4QT)."));

    // Nothing to skip: no parenthesis
    pdf::PDFOCRRunPlan simple;
    simple.recognizeCount = 3;
    simple.pages.push_back(pagePlan(0, Plan::Outcome::Recognize, Plan::SkipReason::None));
    QCOMPARE(Card::getNoteText(simple, 3, 0, {}), QStringLiteral("3 checked pages: 3 to recognize."));

    // Frame convert-ocr-replace-layer: the own layers recognized again (two pages here: the
    // English plural of the counted noun comes from the translation of the application)
    pdf::PDFOCRRunPlan replace;
    replace.recognizeCount = 46;
    replace.skipCount = 2;
    replace.pages.push_back(pagePlan(3, Plan::Outcome::Skip, Plan::SkipReason::VisibleText));
    replace.pages.push_back(pagePlan(4, Plan::Outcome::Skip, Plan::SkipReason::NeedsDecision));
    QCOMPARE(Card::getNoteText(replace, 48, 2, { 5, 6 }),
             QStringLiteral("48 checked pages: 46 to recognize, 2 to skip (4: visible text, 5: text and scanned images) · 2 text layers from PDF4QT will be replaced (pages 6–7)."));

    // At most NOTE_PAGES skipped pages are named
    pdf::PDFOCRRunPlan many;
    many.skipCount = Card::NOTE_PAGES + 2;
    for (int i = 0; i < many.skipCount; ++i)
    {
        many.pages.push_back(pagePlan(i, Plan::Outcome::Skip, Plan::SkipReason::VisibleText));
    }
    const QString text = Card::getNoteText(many, many.skipCount, 0, {});
    QCOMPARE(text.count(QStringLiteral("visible text")), Card::NOTE_PAGES);
    QVERIFY(text.contains(QStringLiteral(", …)")));
}

void AppToolOcrSettingsTest::languagesButtonText()
{
    using Panel = pdf::PDFAppOcrLanguagesPanel;

    // Frames convert-ocr, -menus-languages-three, -menus-languages-none
    QCOMPARE(Panel::getButtonText({}), QStringLiteral("No language"));
    QCOMPARE(Panel::getButtonText({ QStringLiteral("Czech") }), QStringLiteral("Czech"));
    QCOMPARE(Panel::getButtonText({ QStringLiteral("Czech"), QStringLiteral("English") }), QStringLiteral("Czech + English"));
    QCOMPARE(Panel::getButtonText({ QStringLiteral("Czech"), QStringLiteral("English"), QStringLiteral("German") }), QStringLiteral("Czech + 2 more"));
    QCOMPARE(Panel::getButtonText({ QStringLiteral("Czech"), QStringLiteral("English"), QStringLiteral("German"), QStringLiteral("Slovak") }), QStringLiteral("Czech + 3 more"));

    // The rows of the panel: "ces · built-in · Fast", "slk · built-in", "afr · not installed"
    pdf::PDFOCRLanguageEntry entry;
    entry.modelId = QStringLiteral("ces");
    entry.isInstalled = true;
    entry.isBuiltIn = true;
    entry.isSelected = true;
    QCOMPARE(Panel::getRowDescription(entry, pdf::PDFOCRModelProfile::Fast), QStringLiteral("ces · built-in · Fast"));
    entry.isSelected = false;
    QCOMPARE(Panel::getRowDescription(entry, pdf::PDFOCRModelProfile::Fast), QStringLiteral("ces · built-in"));
    entry.isInstalled = false;
    entry.isBuiltIn = false;
    QCOMPARE(Panel::getRowDescription(entry, pdf::PDFOCRModelProfile::Fast), QStringLiteral("ces · not installed"));

    // A model to download with the size of the catalog (frame convert-ocr-menus-languages: "afr · not
    // installed · 6 MB"; SI units of the user interface locale)
    entry.modelId = QStringLiteral("afr");
    entry.size = 6000000;
    QCOMPARE(Panel::getRowDescription(entry, pdf::PDFOCRModelProfile::Fast), QStringLiteral("afr · not installed · 6 MB"));
    entry.size = 12000000;
    QCOMPARE(Panel::getRowDescription(entry, pdf::PDFOCRModelProfile::Fast), QStringLiteral("afr · not installed · 12 MB"));

    // An installed model shows no size (frame convert-ocr-menus-languages: "slk · built-in")
    entry.isInstalled = true;
    entry.isBuiltIn = true;
    QCOMPARE(Panel::getRowDescription(entry, pdf::PDFOCRModelProfile::Fast), QStringLiteral("afr · built-in"));

    // The description of a profile writes its resolution by the locale of the user interface (O17)
    pdf::PDFOCRLoadedProfile profile;
    profile.status = pdf::PDFOCRLoadedProfile::Status::Loaded;
    profile.profile.configuration.languages = QStringList({ QStringLiteral("eng") });
    profile.profile.configuration.profile = pdf::PDFOCRModelProfile::Fast;
    profile.profile.configuration.dpi = 1200;
    QCOMPARE(pdf::PDFAppOcrProfileField::getProfileDescription(profile, {}), QString::fromUtf8("eng \xC2\xB7 Fast models \xC2\xB7 1,200 DPI"));
}

void AppToolOcrSettingsTest::cardTextsProgress()
{
    using Texts = pdf::PDFAppOcrCardTexts;

    QCOMPARE(Texts::formatDuration(16000), QStringLiteral("16 s"));
    QCOMPARE(Texts::formatDuration(82000), QStringLiteral("1 min 22 s"));
    QCOMPARE(Texts::formatDuration(2 * 3600000 + 5 * 60000), QStringLiteral("2 h 5 min"));

    // Frame convert-ocr-preparing
    pdf::PDFOCRRunProgress progress;
    pdf::PDFAppOcrCardContent content = Texts::createProgress(pdf::PDFOCRPhase::Preparing, progress);
    QCOMPARE(content.kind, pdf::PDFAppOcrCardContent::Kind::Progress);
    QCOMPARE(content.title, QStringLiteral("Preparing the recognition"));
    QCOMPARE(content.text, QStringLiteral("Language models · checking the pages… · nothing is recognized yet"));

    // Frame convert-ocr-running: 5 of 45 pages, about 1 min 22 s left
    progress.totalPages = 45;
    progress.finishedPages = 5;
    progress.remainingMilliseconds = 82000;
    content = Texts::createProgress(pdf::PDFOCRPhase::Recognizing, progress);
    QCOMPARE(content.title, QStringLiteral("Recognizing 45 pages"));
    QCOMPARE(content.text, QStringLiteral("5 of 45 pages · about 1 min 22 s left"));
    QCOMPARE(content.note, QStringLiteral("Finished pages are kept if you stop."));
    QCOMPARE(content.percentage, 11);

    // An unknown time left says nothing about it
    progress.remainingMilliseconds = -1;
    QCOMPARE(Texts::createProgress(pdf::PDFOCRPhase::Recognizing, progress).text, QStringLiteral("5 of 45 pages"));

    // Frame convert-ocr-stopping: pages 9 and 11 are being finished
    progress.activePages = { { 10, 40 }, { 8, 12 } };
    content = Texts::createProgress(pdf::PDFOCRPhase::Stopping, progress);
    QCOMPARE(content.title, QStringLiteral("Stopping – 2 pages are being finished"));
    QCOMPARE(content.text, QStringLiteral("Pages 9, 11 are being finished, no new page is started"));
    QCOMPARE(content.note, QStringLiteral("Finished pages are kept."));

    // Frame convert-ocr-applying: page 31 of 43 is being written - 30 pages are finished (R10c-5: the page being
    // written, as the status and Stop say it); the bar is the finished share, 30 / 43
    content = Texts::createApplying(30, 43);
    QCOMPARE(content.title, QStringLiteral("Applying to PDF"));
    QCOMPARE(content.text, QStringLiteral("Writing the text layer… page 31 of 43"));
    QCOMPARE(content.percentage, 69);

    // The start of the write: page 1 is being written; the end: page 43 of 43
    content = Texts::createApplying(0, 43);
    QCOMPARE(content.text, QStringLiteral("Writing the text layer… page 1 of 43"));
    QCOMPARE(content.percentage, 0);
    content = Texts::createApplying(43, 43);
    QCOMPARE(content.text, QStringLiteral("Writing the text layer… page 43 of 43"));
    QCOMPARE(content.percentage, 100);
}

void AppToolOcrSettingsTest::cardTextsResult()
{
    using Texts = pdf::PDFAppOcrCardTexts;
    using Mark = pdf::PDFAppOcrResultMark;

    // Frame convert-ocr-done: 43 of 45 pages, 13,624 words, 128 to review, pages 7 and 9 without
    // text, pages 4 - 6 skipped (the page lists are the one text of the page lists, D3)
    pdf::PDFAppOcrRunFacts facts;
    facts.report.outcome = pdf::PDFOCRPartOutcome::done();
    facts.report.summary.totalPages = 45;
    facts.report.summary.donePages = 43;
    facts.wordCount = 13624;
    facts.reviewWordCount = 128;
    facts.noTextPages = { 6, 8 };
    facts.skippedPages = { 3, 4, 5 };
    pdf::PDFAppOcrCardContent content = Texts::createResult(facts);
    QCOMPARE(content.kind, pdf::PDFAppOcrCardContent::Kind::Result);
    QCOMPARE(content.title, QStringLiteral("43 of 45 pages recognized"));
    QCOMPARE(content.rows.size(), size_t(4));
    QCOMPARE(content.rows[0].text, QStringLiteral("13,624 words"));
    QCOMPARE(content.rows[0].mark, Mark::Done);
    QCOMPARE(content.rows[1].text, QStringLiteral("128 words to review"));
    QCOMPARE(content.rows[1].mark, Mark::Info);
    QCOMPARE(content.rows[2].text, QStringLiteral("2 pages without text (7, 9)"));
    QCOMPARE(content.rows[3].text, QStringLiteral("3 pages skipped (4–6)"));
    QCOMPARE(content.footer, QStringLiteral("You can apply now; reviewing only improves the search."));
    QCOMPARE(content.reviewWords, 128);

    // Frame convert-ocr-done-errors: the failed pages with their lines and the link
    facts.failedPages = { 7, 9 };
    facts.failedTexts = { QStringLiteral("Page 8: out of memory"), QStringLiteral("Page 10: damaged image") };
    content = Texts::createResult(facts);
    QCOMPARE(content.rows.back().text, QStringLiteral("2 pages failed"));
    QCOMPARE(content.rows.back().subLines, facts.failedTexts);
    QCOMPARE(content.rows.back().mark, Mark::Error);
    QCOMPARE(content.rows.back().linkText, QStringLiteral("Select only the 2 failed pages"));

    // Frame convert-ocr-stopped: stopped after 16 s, 1,221 words on 5 pages, 38 not recognized yet
    pdf::PDFAppOcrRunFacts stopped;
    stopped.report.outcome = pdf::PDFOCRPartOutcome{ pdf::PDFOCRPartStatus::Canceled, QString() };
    stopped.report.summary.elapsedMilliseconds = 16000;
    stopped.recognizedPages = 5;
    stopped.wordCount = 1221;
    stopped.reviewWordCount = 15;
    stopped.notRecognizedPages.resize(38);
    content = Texts::createResult(stopped);
    QCOMPARE(content.title, QStringLiteral("Stopped after 16 s"));
    QCOMPARE(content.rows[0].text, QStringLiteral("1,221 words on 5 pages"));
    QCOMPARE(content.rows.back().text, QStringLiteral("38 pages not recognized yet"));
    QCOMPARE(content.rows.back().iconName, QStringLiteral("clock"));
    QVERIFY(content.footer.isEmpty());
    QCOMPARE(pdf::PDFAppOcrResultCard::getRemainingText(38), QStringLiteral("Recognize Remaining 38 Pages"));
    QCOMPARE(pdf::PDFAppOcrResultCard::getReviewText(15), QStringLiteral("Review 15 Words"));

    // Frame convert-ocr-stopped-again: a repeated run kept the previous results of 38 pages
    stopped.isRepeated = true;
    stopped.report.keptResults = 38;
    stopped.notRecognizedPages.resize(40);
    content = Texts::createResult(stopped);
    QCOMPARE(content.rows[0].text, QStringLiteral("5 pages recognized again"));
    QCOMPARE(content.rows[1].text, QStringLiteral("Previous results of 38 pages were kept"));
    QCOMPARE(content.rows[1].subLines, QStringList({ QStringLiteral("40 pages not recognized again yet") }));
}

void AppToolOcrSettingsTest::cardTextsNotices()
{
    using Texts = pdf::PDFAppOcrCardTexts;

    // Frame convert-ocr-run-error
    pdf::PDFOCRRunReport report;
    report.outcome = pdf::PDFOCRPartOutcome::failed(QStringLiteral("The model of Czech (ces) cannot be read."));
    report.summary.criticalError = pdf::PDFOCRError::create(pdf::PDFOCRErrorCode::Unknown, QStringLiteral("model"), QStringLiteral("load models"));
    pdf::PDFAppOcrCardContent content = Texts::createFailure(report);
    QCOMPARE(content.kind, pdf::PDFAppOcrCardContent::Kind::Callout);
    QCOMPARE(content.hue, pdf::PDFAccentHue::Red);
    QCOMPARE(content.title, QString::fromUtf8("Recognition failed in step \xE2\x80\x9Cload models\xE2\x80\x9D"));
    QCOMPARE(content.text, QStringLiteral("The model of Czech (ces) cannot be read."));
    QVERIFY(content.hasCloseButton);

    // Frame convert-ocr-menus-languages-none
    content = Texts::createNoLanguage();
    QCOMPARE(content.title, QStringLiteral("No language is checked"));
    QCOMPARE(content.text, QStringLiteral("Check at least one language of the text in the toolbar to start the recognition."));

    // Frame convert-ocr-missing-models (the sizes of the models are not known to the list)
    content = Texts::createMissingModels(pdf::PDFOCRModelProfile::Best, { QStringLiteral("Czech (ces)"), QStringLiteral("English (eng)") });
    QCOMPARE(content.title, QStringLiteral("Quality models are not installed"));
    QCOMPARE(content.text, QStringLiteral("Czech (ces) and English (eng). PDF4QT does not fall back to the Fast models."));
    QVERIFY(content.hasManageButton);

    // Frames convert-ocr-profile-missing-models, -profile-other-engine
    content = Texts::createProfileMissingModels(QStringLiteral("Old books"), pdf::PDFOCRModelProfile::Best, { QStringLiteral("German (deu)") });
    QCOMPARE(content.title, QStringLiteral("Models of the profile Old books are not installed"));
    QCOMPARE(content.text, QStringLiteral("German (deu) · Quality. PDF4QT does not fall back to the Fast models."));
    content = Texts::createProfileOtherEngine(QStringLiteral("Archive"));
    QCOMPARE(content.title, QString::fromUtf8("The profile \xE2\x80\x9C" "Archive\xE2\x80\x9D was not loaded"));
    QCOMPARE(content.text, QStringLiteral("It was saved for another OCR engine, which is not part of this installation. The current settings stay as they are."));

    // The card "What will be written" of the apply frames
    pdf::PDFOCRApplyForecast forecast;
    forecast.pagesToWrite = { 0, 1, 2 };
    forecast.skippedPages = { 3, 4 };
    content = Texts::createApplySummary(forecast, 128);
    QCOMPARE(content.title, QStringLiteral("What will be written"));
    QCOMPARE(content.rows[0].text, QStringLiteral("3 pages get a text layer"));
    QCOMPARE(content.rows[1].text, QStringLiteral("2 pages stay as they are"));
    QCOMPARE(content.rows[2].text, QStringLiteral("128 words not reviewed yet"));
    QCOMPARE(content.rows[2].subLines, QStringList({ QStringLiteral("They are written as recognized") }));
    QCOMPARE(content.rows[3].text, QStringLiteral("Correcting the text does not redact the image"));
}

void AppToolOcrSettingsTest::imageTexts()
{
    using Image = pdf::PDFAppOcrImageBlock;
    using Plan = pdf::PDFOCRRunPagePlan;

    // Frame convert-ocr-section-image: a page A4 at 300 DPI, 32 bit pixels
    QCOMPARE(Image::getPageSizeText(QSize(2480, 3508), qint64(2480) * 3508 * 4),
             QString::fromUtf8("Current page: 2,480 \xC3\x97 3,508 pixels (8.7 megapixels), about 35 MB of memory."));

    // Frame convert-ocr-too-large: three pages reduced from 600 DPI
    pdf::PDFOCRRunPlan plan;
    plan.configuration.dpi = 600;
    for (const auto& [pageIndex, usedDpi] : { std::make_pair(11, 450.0), std::make_pair(12, 450.0), std::make_pair(39, 400.0) })
    {
        Plan page = pagePlan(pageIndex, Plan::Outcome::Recognize, Plan::SkipReason::None);
        page.isResolutionReduced = true;
        page.requestedDpi = 600;
        page.usedDpi = usedDpi;
        plan.pages.push_back(page);
    }
    plan.pages.push_back(pagePlan(2, Plan::Outcome::Recognize, Plan::SkipReason::None));
    QCOMPARE(Image::getTooLargeTitle(plan), QStringLiteral("3 pages are too large for 600 DPI"));
    QCOMPARE(Image::getTooLargeText(plan), QStringLiteral("Page 12: 450 DPI instead of 600 DPI\nPage 13: 450 DPI instead of 600 DPI\nPage 40: 400 DPI instead of 600 DPI"));

    // Without the consent the page is skipped; no page too large is no callout
    Plan skipped = pagePlan(5, Plan::Outcome::Skip, Plan::SkipReason::TooLarge);
    pdf::PDFOCRRunPlan refused;
    refused.configuration.dpi = 600;
    refused.pages.push_back(skipped);
    QCOMPARE(Image::getTooLargeText(refused), QStringLiteral("Page 6: skipped, too large for 600 DPI"));
    QVERIFY(Image::getTooLargeTitle(pdf::PDFOCRRunPlan()).isEmpty());

    // R10c-9 (O17): the numbers of four digits by the locale of the application - English "1,200", German "1.200"
    QCOMPARE(Image::getResolutionChoices().back().description, QStringLiteral("150 – 1,200 DPI"));
    pdf::PDFOCRRunPlan large;
    large.configuration.dpi = 1200;
    Plan reduced = pagePlan(0, Plan::Outcome::Recognize, Plan::SkipReason::None);
    reduced.isResolutionReduced = true;
    reduced.requestedDpi = 1200;
    reduced.usedDpi = 1050;
    large.pages.push_back(reduced);
    large.pages.push_back(pagePlan(1, Plan::Outcome::Skip, Plan::SkipReason::TooLarge));
    QCOMPARE(Image::getTooLargeTitle(large), QStringLiteral("2 pages are too large for 1,200 DPI"));
    QCOMPARE(Image::getTooLargeText(large), QStringLiteral("Page 1: 1,050 DPI instead of 1,200 DPI\nPage 2: skipped, too large for 1,200 DPI"));
    {
        pdftest::AppSystemLocaleGuard guard(QLocale(QLocale::English, QLocale::UnitedStates));
        pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::German, QLocale::Germany));
        QCOMPARE(Image::getResolutionChoices().back().description, QStringLiteral("150 – 1.200 DPI"));
        QCOMPARE(Image::getTooLargeTitle(large), QStringLiteral("2 pages are too large for 1.200 DPI"));
        QCOMPARE(Image::getTooLargeText(large), QStringLiteral("Page 1: 1.050 DPI instead of 1.200 DPI\nPage 2: skipped, too large for 1.200 DPI"));
    }
}

// -------------------------------------------------------------------------
// The values and their storage
// -------------------------------------------------------------------------

void AppToolOcrSettingsTest::runPolicyLoadRules()
{
    pdf::PDFOCRMemorySettingsStorage storage;
    pdf::PDFOCRSettings settings(&storage);

    // Nothing stored: Skip and the reduced resolution on (frame convert-ocr-section-image)
    pdf::PDFOCRRunPolicy policy;
    policy.mixedPages = pdf::PDFOCRRunPolicy::MixedPages::ReviewOnly;
    policy.correctedPages = pdf::PDFOCRRunPolicy::CorrectedPages::Compare;
    settings.loadRunPolicy(&policy);
    QCOMPARE(policy.mixedPages, pdf::PDFOCRRunPolicy::MixedPages::Skip);
    QCOMPARE(policy.allowReducedResolution, pdf::PDFOCRSettings::DEFAULT_REDUCE_LARGE_PAGES);
    QVERIFY(policy.allowReducedResolution);

    // correctedPages is a choice of each run: never stored, never changed by a load
    QCOMPARE(policy.correctedPages, pdf::PDFOCRRunPolicy::CorrectedPages::Compare);

    // Stored and read back
    pdf::PDFOCRRunPolicy stored;
    stored.mixedPages = pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText;
    stored.allowReducedResolution = false;
    QVERIFY(settings.saveRunPolicy(stored));
    pdf::PDFOCRRunPolicy loaded;
    settings.loadRunPolicy(&loaded);
    QCOMPARE(loaded.mixedPages, pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText);
    QVERIFY(!loaded.allowReducedResolution);

    // Untrusted values: a field out of range or of another type gets its own default alone
    storage.setRawValue(QString::fromLatin1(pdf::PDFOCRSettings::SCOPE_TOOL), QString::fromLatin1(pdf::PDFOCRSettings::NAME_RUN_POLICY), QByteArrayLiteral("{\"mixedPages\":7,\"reduceLargePages\":false}"));
    settings.loadRunPolicy(&loaded);
    QCOMPARE(loaded.mixedPages, pdf::PDFOCRRunPolicy::MixedPages::Skip);
    QVERIFY(!loaded.allowReducedResolution);
    storage.setRawValue(QString::fromLatin1(pdf::PDFOCRSettings::SCOPE_TOOL), QString::fromLatin1(pdf::PDFOCRSettings::NAME_RUN_POLICY), QByteArrayLiteral("{\"mixedPages\":1,\"reduceLargePages\":\"no\"}"));
    settings.loadRunPolicy(&loaded);
    QCOMPARE(loaded.mixedPages, pdf::PDFOCRRunPolicy::MixedPages::ReviewOnly);
    QVERIFY(loaded.allowReducedResolution);
    storage.setRawValue(QString::fromLatin1(pdf::PDFOCRSettings::SCOPE_TOOL), QString::fromLatin1(pdf::PDFOCRSettings::NAME_RUN_POLICY), QByteArrayLiteral("[damaged"));
    settings.loadRunPolicy(&loaded);
    QCOMPARE(loaded.mixedPages, pdf::PDFOCRRunPolicy::MixedPages::Skip);
    QVERIFY(loaded.allowReducedResolution);

    // "Only reviewed words": false without a value, stored and read back, a string is no value
    pdf::PDFOCRApplyRequest request;
    request.onlyReviewedWords = true;
    settings.loadApplyOptions(&request);
    QVERIFY(!request.onlyReviewedWords);
    request.onlyReviewedWords = true;
    QVERIFY(settings.saveApplyOptions(request));
    pdf::PDFOCRApplyRequest loadedRequest;
    settings.loadApplyOptions(&loadedRequest);
    QVERIFY(loadedRequest.onlyReviewedWords);
    storage.setRawValue(QString::fromLatin1(pdf::PDFOCRSettings::SCOPE_TOOL), QString::fromLatin1(pdf::PDFOCRSettings::NAME_APPLY_OPTIONS), QByteArrayLiteral("{\"onlyReviewedWords\":\"true\"}"));
    settings.loadApplyOptions(&loadedRequest);
    QVERIFY(!loadedRequest.onlyReviewedWords);

    // Without a storage nothing is stored
    pdf::PDFOCRSettings none(nullptr);
    QVERIFY(!none.saveRunPolicy(stored));
    QVERIFY(!none.saveApplyOptions(request));
}

void AppToolOcrSettingsTest::binderValidatesAndStores()
{
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));

    // No language is a state of the setting (frame convert-ocr-menus-languages-none)
    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(&workspace);
    configuration.languages.clear();
    QString error;
    QVERIFY(Binder::setConfiguration(&workspace, configuration, &error));
    QVERIFY(Binder::getConfiguration(&workspace).languages.isEmpty());

    // A value validate refuses changes nothing and says why: both ends of the bounds
    configuration.languages = { QStringLiteral("eng") };
    QVERIFY(Binder::setConfiguration(&workspace, configuration, &error));
    for (const int workers : { 0, pdf::PDFOCRConfiguration::MaximumWorkerCount + 1 })
    {
        pdf::PDFOCRConfiguration refused = configuration;
        refused.workerCount = workers;
        QVERIFY(!Binder::setConfiguration(&workspace, refused, &error));
        QCOMPARE(error, QStringLiteral("Number of workers must be in range 1-64."));
    }
    pdf::PDFOCRConfiguration languages = configuration;
    for (int i = 0; i <= pdf::PDFOCRConfiguration::MaximumLanguageCount; ++i)
    {
        languages.languages << QStringLiteral("l%1").arg(i);
    }
    QVERIFY(!Binder::setConfiguration(&workspace, languages, &error));
    QCOMPARE(error, QStringLiteral("At most 32 languages can be selected."));
    languages.languages = languages.languages.mid(0, pdf::PDFOCRConfiguration::MaximumLanguageCount);
    QVERIFY(Binder::setConfiguration(&workspace, languages, &error));
    QCOMPARE(Binder::getConfiguration(&workspace).languages.size(), pdf::PDFOCRConfiguration::MaximumLanguageCount);
    QVERIFY(Binder::setConfiguration(&workspace, configuration, &error));

    // Stored: a second tool of the application reads it
    configuration.workerCount = pdf::PDFOCRConfiguration::MaximumWorkerCount;
    configuration.reviewThreshold = 55;
    QVERIFY(Binder::setConfiguration(&workspace, configuration, &error));
    {
        pdf::PDFAppOcrWorkspace second(fixture.context.get(), nullptr);
        QCOMPARE(Binder::getConfiguration(&second).workerCount, pdf::PDFOCRConfiguration::MaximumWorkerCount);
        QCOMPARE(Binder::getConfiguration(&second).reviewThreshold, 55.0);
    }

    // A write takes the compression from the configuration (its ONE home, read by the planner): an allowed mode as it
    // is, a lossy one is Off (decision E)
    configuration.compression.mode = pdf::PDFOCRCompressionMode::Lossless;
    configuration.keepReviewDataInDocument = true;
    QVERIFY(Binder::setConfiguration(&workspace, configuration, &error));
    QCOMPARE(pdf::PDFOCRApplyPlanner::getWriteCompression(Binder::getConfiguration(&workspace)).mode, pdf::PDFOCRCompressionMode::Lossless);
    QVERIFY(Binder::getConfiguration(&workspace).keepReviewDataInDocument);
    configuration.compression.mode = pdf::PDFOCRCompressionMode::BitonalTextScans;
    QVERIFY(Binder::setConfiguration(&workspace, configuration, &error));
    QCOMPARE(pdf::PDFOCRApplyPlanner::getWriteCompression(Binder::getConfiguration(&workspace)).mode, pdf::PDFOCRCompressionMode::Off);

    // The decisions of a run and the options of a write are stored, and loaded once per state
    pdf::PDFOCRRunPolicy policy;
    policy.mixedPages = pdf::PDFOCRRunPolicy::MixedPages::ReviewOnly;
    policy.allowReducedResolution = false;
    QVERIFY(Binder::setRunPolicy(&workspace, policy));
    QVERIFY(Binder::setOnlyReviewedWords(&workspace, true));
    {
        // "Only reviewed words" acts only with its control (owner 2026-12-17: hidden until stage O3)
        pdf::PDFAppOcrWorkspace hidden(fixture.context.get(), nullptr);
        Binder::loadOptions(&hidden);
        QVERIFY(!Binder::getApplyRequest(&hidden).onlyReviewedWords);
    }
    {
        PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OnlyReviewedWords, true);
        pdf::PDFAppOcrWorkspace second(fixture.context.get(), nullptr);
        QCOMPARE(Binder::getRunPolicy(&second).mixedPages, pdf::PDFOCRRunPolicy::MixedPages::Skip);
        Binder::loadOptions(&second);
        QCOMPARE(Binder::getRunPolicy(&second).mixedPages, pdf::PDFOCRRunPolicy::MixedPages::ReviewOnly);
        QVERIFY(!Binder::getRunPolicy(&second).allowReducedResolution);
        QVERIFY(Binder::getApplyRequest(&second).onlyReviewedWords);

        // A second load of the same state does not overwrite a value of the session
        pdf::PDFOCRRunPolicy session = Binder::getRunPolicy(&second);
        session.mixedPages = pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText;
        second.getState()->getSessionData<pdf::PDFOCRRunPolicy>() = session;
        Binder::loadOptions(&second);
        QCOMPARE(Binder::getRunPolicy(&second).mixedPages, pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText);
    }

    // A shut down workspace takes nothing
    workspace.shutDown();
    QVERIFY(!Binder::setConfiguration(&workspace, configuration, &error));
    QVERIFY(!Binder::setRunPolicy(&workspace, policy));
}

void AppToolOcrSettingsTest::recognitionCardWritesValues()
{
    AppToolShellFixture fixture;
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProfileMenu, true);
    {
        pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
        QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
        QWidget host;
        pdf::PDFAppOcrRecognitionCard* card = new pdf::PDFAppOcrRecognitionCard(&workspace, &host);
        host.show();

        // Each list writes its value (the choice of the user is the signal activated)
        pdf::PDFAppOcrChoiceBox* models = card->getModelsBox();
        Q_EMIT models->activated(models->findValue(int(pdf::PDFOCRModelProfile::Standard)));
        QCOMPARE(Binder::getConfiguration(&workspace).profile, pdf::PDFOCRModelProfile::Standard);
        pdf::PDFAppOcrChoiceBox* layout = card->getLayoutBox();
        Q_EMIT layout->activated(layout->findValue(int(pdf::PDFOCRLayout::SingleColumn)));
        QCOMPARE(Binder::getConfiguration(&workspace).layout, pdf::PDFOCRLayout::SingleColumn);
        pdf::PDFAppOcrChoiceBox* existing = card->getExistingTextBox();
        Q_EMIT existing->activated(existing->findValue(int(pdf::PDFOCRExistingTextPolicy::ReplaceOwnLayer)));
        QCOMPARE(Binder::getConfiguration(&workspace).existingTextPolicy, pdf::PDFOCRExistingTextPolicy::ReplaceOwnLayer);
        pdf::PDFAppOcrChoiceBox* mixed = card->getMixedPagesBox();
        Q_EMIT mixed->activated(mixed->findValue(int(pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText)));
        QCOMPARE(Binder::getRunPolicy(&workspace).mixedPages, pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText);
        pdf::PDFAppOcrChoiceBox* engineMode = card->getEngineModeBox();
        Q_EMIT engineMode->activated(engineMode->findValue(int(pdf::PDFOCREngineMode::Default)));
        QCOMPARE(Binder::getConfiguration(&workspace).engineMode, pdf::PDFOCREngineMode::Default);

        // The check mark follows the chosen item (the rows of the frames)
        QCOMPARE(models->itemData(models->findValue(int(pdf::PDFOCRModelProfile::Standard)), Qt::CheckStateRole).toInt(), int(Qt::Checked));
        QCOMPARE(models->itemData(models->findValue(int(pdf::PDFOCRModelProfile::Fast)), Qt::CheckStateRole).toInt(), int(Qt::Unchecked));

        // The spin boxes: a step of the user writes the value
        card->getReviewThresholdBox()->setValue(79);
        QTest::keyClick(card->getReviewThresholdBox(), Qt::Key_Up);
        QCOMPARE(Binder::getConfiguration(&workspace).reviewThreshold, 80.0);
        card->getWorkersBox()->setValue(2);
        QTest::keyClick(card->getWorkersBox(), Qt::Key_Up);
        QCOMPARE(Binder::getConfiguration(&workspace).workerCount, 3);
        card->getMemoryBox()->setValue(2048);
        QTest::keyClick(card->getMemoryBox(), Qt::Key_Up);
        QCOMPARE(Binder::getConfiguration(&workspace).memoryBudget, qint64(2048 + pdf::PDFAppOcrRecognitionCard::MEMORY_STEP) << 20);
        card->getPageTimeLimitBox()->setValue(0);
        QTest::keyClick(card->getPageTimeLimitBox(), Qt::Key_Up);
        QCOMPARE(Binder::getConfiguration(&workspace).pageTimeoutSeconds, 10);

        // The text fields: committed when the user leaves them
        card->getAllowedCharactersField()->setText(QStringLiteral("0123456789"));
        Q_EMIT card->getAllowedCharactersField()->editingFinished();
        QCOMPARE(Binder::getConfiguration(&workspace).characterWhitelist, QStringLiteral("0123456789"));
        card->getForbiddenCharactersField()->setText(QStringLiteral("|"));
        Q_EMIT card->getForbiddenCharactersField()->editingFinished();
        QCOMPARE(Binder::getConfiguration(&workspace).characterBlacklist, QStringLiteral("|"));
        card->getDictionaryCheckBox()->click();
        QVERIFY(!Binder::getConfiguration(&workspace).reviewOutsideDictionary);

        // One word per line, the empty lines and the spaces around left out (frame -section-advanced)
        card->getUserWordsField()->setPlainText(QStringLiteral("Pdf4Qt\n\n  Acme \nBrno"));
        QCOMPARE(Binder::getConfiguration(&workspace).userWords, QStringList());
        sendFocusOut(card->getUserWordsField());
        QCOMPARE(Binder::getConfiguration(&workspace).userWords, QStringList({ QStringLiteral("Pdf4Qt"), QStringLiteral("Acme"), QStringLiteral("Brno") }));
        card->getUserPatternsField()->setPlainText(QStringLiteral("\\d\\d\\d\\d-\\d\\d"));
        sendFocusOut(card->getUserPatternsField());
        QCOMPARE(Binder::getConfiguration(&workspace).userPatterns, QStringList({ QStringLiteral("\\d\\d\\d\\d-\\d\\d") }));
        AppToolShellFixture::settle();
    }

    // A new tool shows the stored values in the same controls
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QWidget host;
    pdf::PDFAppOcrRecognitionCard* card = new pdf::PDFAppOcrRecognitionCard(&workspace, &host);
    host.show();
    QCOMPARE(card->getModelsBox()->getValue(-1), int(pdf::PDFOCRModelProfile::Standard));
    QCOMPARE(card->getLayoutBox()->getValue(-1), int(pdf::PDFOCRLayout::SingleColumn));
    QCOMPARE(card->getExistingTextBox()->getValue(-1), int(pdf::PDFOCRExistingTextPolicy::ReplaceOwnLayer));
    QCOMPARE(card->getMixedPagesBox()->getValue(-1), int(pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText));
    QCOMPARE(card->getEngineModeBox()->getValue(-1), int(pdf::PDFOCREngineMode::Default));
    QCOMPARE(card->getReviewThresholdBox()->value(), 80);
    QCOMPARE(card->getWorkersBox()->value(), 3);
    QCOMPARE(card->getMemoryBox()->value(), 2048 + pdf::PDFAppOcrRecognitionCard::MEMORY_STEP);
    QCOMPARE(card->getPageTimeLimitBox()->value(), 10);
    QCOMPARE(card->getAllowedCharactersField()->text(), QStringLiteral("0123456789"));
    QCOMPARE(card->getForbiddenCharactersField()->text(), QStringLiteral("|"));
    QVERIFY(!card->getDictionaryCheckBox()->isChecked());
    QCOMPARE(card->getUserWordsField()->toPlainText(), QStringLiteral("Pdf4Qt\nAcme\nBrno"));
    QCOMPARE(card->getUserPatternsField()->toPlainText(), QStringLiteral("\\d\\d\\d\\d-\\d\\d"));

    // The engine as a text; the profile field is the feature ProfileMenu
    QCOMPARE(card->getEngineLabel()->text(), QStringLiteral("Test engine 1.0"));
    QVERIFY(!card->getProfileField()->isHidden());
}

void AppToolOcrSettingsTest::recognitionCardBoundsAndRefusal()
{
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QWidget host;
    pdf::PDFAppOcrRecognitionCard* card = new pdf::PDFAppOcrRecognitionCard(&workspace, &host);
    host.show();

    // The ranges of the fields are the bounds of PDFOCRConfiguration::validate
    QCOMPARE(card->getReviewThresholdBox()->minimum(), 0);
    QCOMPARE(card->getReviewThresholdBox()->maximum(), 100);
    QCOMPARE(card->getWorkersBox()->minimum(), 1);
    QCOMPARE(card->getWorkersBox()->maximum(), pdf::PDFOCRConfiguration::MaximumWorkerCount);
    QCOMPARE(card->getMemoryBox()->minimum(), 64);
    QCOMPARE(card->getMemoryBox()->maximum(), int(pdf::PDFOCRConfiguration::MaximumMemoryBudget >> 20));
    QCOMPARE(card->getPageTimeLimitBox()->minimum(), 0);
    QCOMPARE(card->getPageTimeLimitBox()->maximum(), pdf::PDFOCRConfiguration::MaximumPageTimeoutSeconds);
    QCOMPARE(card->getPageTimeLimitBox()->specialValueText(), QStringLiteral("No limit"));
    QCOMPARE(card->getAllowedCharactersField()->maxLength(), pdf::PDFOCRConfiguration::MaximumCharacterListLength);

    // A step to either end is stored; a further step stays at the bound
    card->getWorkersBox()->setValue(pdf::PDFOCRConfiguration::MaximumWorkerCount - 1);
    QTest::keyClick(card->getWorkersBox(), Qt::Key_Up);
    QCOMPARE(Binder::getConfiguration(&workspace).workerCount, pdf::PDFOCRConfiguration::MaximumWorkerCount);
    QTest::keyClick(card->getWorkersBox(), Qt::Key_Up);
    QCOMPARE(card->getWorkersBox()->value(), pdf::PDFOCRConfiguration::MaximumWorkerCount);
    QCOMPARE(Binder::getConfiguration(&workspace).workerCount, pdf::PDFOCRConfiguration::MaximumWorkerCount);
    card->getWorkersBox()->setValue(2);
    QTest::keyClick(card->getWorkersBox(), Qt::Key_Down);
    QCOMPARE(Binder::getConfiguration(&workspace).workerCount, 1);
    card->getReviewThresholdBox()->setValue(1);
    QTest::keyClick(card->getReviewThresholdBox(), Qt::Key_Down);
    QCOMPARE(Binder::getConfiguration(&workspace).reviewThreshold, 0.0);
    card->getReviewThresholdBox()->setValue(99);
    QTest::keyClick(card->getReviewThresholdBox(), Qt::Key_Up);
    QCOMPARE(Binder::getConfiguration(&workspace).reviewThreshold, 100.0);

    // A word longer than the bound is refused: the reason under the card, the field shows the
    // stored words again
    QVERIFY(card->getErrorLabel()->isHidden());
    const QStringList stored = Binder::getConfiguration(&workspace).userWords;
    card->getUserWordsField()->setPlainText(QString(pdf::PDFOCRConfiguration::MaximumUserEntryLength + 1, QLatin1Char('a')));
    sendFocusOut(card->getUserWordsField());
    QCOMPARE(Binder::getConfiguration(&workspace).userWords, stored);
    QVERIFY(!card->getErrorLabel()->isHidden());
    QCOMPARE(card->getErrorLabel()->text(), QStringLiteral("A user word can have at most 256 characters."));
    QCOMPARE(card->getUserWordsField()->toPlainText(), stored.join(QLatin1Char('\n')));

    // The next accepted value clears the reason
    card->getUserWordsField()->setPlainText(QString(pdf::PDFOCRConfiguration::MaximumUserEntryLength, QLatin1Char('a')));
    sendFocusOut(card->getUserWordsField());
    QCOMPARE(Binder::getConfiguration(&workspace).userWords.size(), 1);
    QVERIFY(card->getErrorLabel()->isHidden());

    // Without an engine the card is disabled (frame convert-ocr-no-engine)
    QVERIFY(card->isEnabled());
    pdf::PDFOCREngineRegistry* registry = pdf::PDFOCREngineRegistry::getInstance();
    const std::shared_ptr<pdf::PDFOCREngineFactory> tesseract = registry->getFactory(QStringLiteral("tesseract"));
    auto restore = qScopeGuard([registry, tesseract]()
    {
        if (tesseract)
        {
            registry->registerFactory(tesseract);
        }
    });
    registry->unregisterFactory(QStringLiteral("tesseract"));
    registry->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    workspace.updateEngine();
    QTRY_VERIFY_WITH_TIMEOUT(!card->isEnabled(), timeout());
}

void AppToolOcrSettingsTest::recognitionCardLayoutsSwitch()
{
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QWidget host;
    pdf::PDFAppOcrRecognitionCard* card = new pdf::PDFAppOcrRecognitionCard(&workspace, &host);
    host.show();
    pdf::PDFAppOcrChoiceBox* layout = card->getLayoutBox();

    // Five layouts and the switch; the switch is no value, the list is filled again from the event loop
    QCOMPARE(layout->count(), 6);
    QVERIFY(!card->isAllLayoutsShown());
    Q_EMIT layout->activated(layout->findValue(pdf::PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS));
    QCOMPARE(Binder::getConfiguration(&workspace).layout, pdf::PDFOCRLayout::Automatic);
    QCOMPARE(layout->count(), 6);
    QCoreApplication::processEvents();
    QVERIFY(card->isAllLayoutsShown());
    QCOMPARE(layout->count(), 13);
    QCOMPARE(layout->getValue(-1), int(pdf::PDFOCRLayout::Automatic));
    QCOMPARE(layout->itemData(layout->findValue(pdf::PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS), Qt::CheckStateRole).toInt(), int(Qt::Checked));
    layout->hidePopup();

    // A layout of the twelve; the switch cannot hide it
    Q_EMIT layout->activated(layout->findValue(int(pdf::PDFOCRLayout::RawLine)));
    QCOMPARE(Binder::getConfiguration(&workspace).layout, pdf::PDFOCRLayout::RawLine);
    Q_EMIT layout->activated(layout->findValue(pdf::PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS));
    QCoreApplication::processEvents();
    QVERIFY(card->isAllLayoutsShown());
    QCOMPARE(layout->count(), 13);

    // A stored layout of the twelve shows the twelve (the old dialog, ST03)
    QWidget otherHost;
    pdf::PDFAppOcrRecognitionCard* other = new pdf::PDFAppOcrRecognitionCard(&workspace, &otherHost);
    QVERIFY(other->isAllLayoutsShown());
    QCOMPARE(other->getLayoutBox()->getValue(-1), int(pdf::PDFOCRLayout::RawLine));

    // Back to a basic layout: the switch shows the five again
    Q_EMIT layout->activated(layout->findValue(int(pdf::PDFOCRLayout::SingleLine)));
    Q_EMIT layout->activated(layout->findValue(pdf::PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS));
    QCoreApplication::processEvents();
    QVERIFY(!card->isAllLayoutsShown());
    QCOMPARE(layout->count(), 6);
    QCOMPARE(layout->getValue(-1), int(pdf::PDFOCRLayout::SingleLine));
    layout->hidePopup();
    AppToolShellFixture::settle();
}

void AppToolOcrSettingsTest::imageBlockWritesValues()
{
    AppToolShellFixture fixture;
    {
        pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
        QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
        QWidget host;
        pdf::PDFAppOcrImageBlock* block = new pdf::PDFAppOcrImageBlock(&workspace, &host);
        PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ImageSection, true);
        host.show();

        // The defaults of the frame: 300 DPI, no custom field, the reduced resolution on
        QCOMPARE(block->getResolutionBox()->getValue(-1), 300);
        QVERIFY(block->getReduceCheckBox()->isChecked());

        // A listed resolution, then Custom: the field with the resolution of now, a step of 50
        pdf::PDFAppOcrChoiceBox* resolution = block->getResolutionBox();
        Q_EMIT resolution->activated(resolution->findValue(600));
        QCOMPARE(Binder::getConfiguration(&workspace).dpi, 600.0);
        QVERIFY(block->getCustomResolutionRow()->isHidden());
        Q_EMIT resolution->activated(resolution->findValue(pdf::PDFAppOcrImageBlock::CUSTOM_RESOLUTION));
        QVERIFY(!block->getCustomResolutionRow()->isHidden());
        QCOMPARE(block->getCustomResolutionBox()->value(), 600);
        QCOMPARE(block->getCustomResolutionBox()->minimum(), 150);
        QCOMPARE(block->getCustomResolutionBox()->maximum(), 1200);
        QTest::keyClick(block->getCustomResolutionBox(), Qt::Key_Down);
        QCOMPARE(Binder::getConfiguration(&workspace).dpi, 550.0);

        Q_EMIT block->getRotationBox()->activated(block->getRotationBox()->findValue(90));
        QCOMPARE(Binder::getConfiguration(&workspace).preprocessing.rotation, 90);
        Q_EMIT block->getBinarizationBox()->activated(block->getBinarizationBox()->findValue(int(pdf::PDFOCRBinarization::Sauvola)));
        QCOMPARE(Binder::getConfiguration(&workspace).preprocessing.binarization, pdf::PDFOCRBinarization::Sauvola);

        block->getReduceCheckBox()->click();
        QVERIFY(!Binder::getRunPolicy(&workspace).allowReducedResolution);
        block->getDeskewCheckBox()->click();
        block->getGrayscaleCheckBox()->click();
        block->getBlankPagesCheckBox()->click();
        const pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(&workspace);
        QVERIFY(configuration.preprocessing.deskew);
        QVERIFY(!configuration.preprocessing.grayscale);
        QVERIFY(!configuration.detectBlankPages);
        QVERIFY(!configuration.preprocessing.autoOrientation);
        QVERIFY(!configuration.preprocessing.denoise);
        QVERIFY(!configuration.preprocessing.invert);
    }

    // A new tool: the stored values; a resolution that is not listed is Custom with its field
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QWidget host;
    pdf::PDFAppOcrImageBlock* block = new pdf::PDFAppOcrImageBlock(&workspace, &host);
    host.show();
    QCOMPARE(block->getResolutionBox()->getValue(0), pdf::PDFAppOcrImageBlock::CUSTOM_RESOLUTION);
    QVERIFY(!block->getCustomResolutionRow()->isHidden());
    QCOMPARE(block->getCustomResolutionBox()->value(), 550);
    QCOMPARE(block->getRotationBox()->getValue(-1), 90);
    QCOMPARE(block->getBinarizationBox()->getValue(-1), int(pdf::PDFOCRBinarization::Sauvola));
    QVERIFY(!block->getReduceCheckBox()->isChecked());
    QVERIFY(block->getDeskewCheckBox()->isChecked());
    QVERIFY(!block->getGrayscaleCheckBox()->isChecked());
    QVERIFY(!block->getBlankPagesCheckBox()->isChecked());

    // The size of the current page at the resolution of the settings (a letter at 550 DPI)
    QVERIFY(workspace.setDocument(createDocument(2), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    AppToolShellFixture::settle();
    QCOMPARE(block->getPageSizeLabel()->text(), pdf::PDFAppOcrImageBlock::getPageSizeText(QSize(4675, 6050), qint64(4675) * 6050 * 4));
}

void AppToolOcrSettingsTest::outputBlockModes()
{
    AppToolShellFixture fixture;
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OutputSection, true);
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QWidget host;
    pdf::PDFAppOcrOutputBlock* block = new pdf::PDFAppOcrOutputBlock(&workspace, &host);
    host.show();

    // Frame convert-ocr-section-output: Off, its text, no encoding; "Write only reviewed words" is
    // the review's (stage O3, owner 2026-12-17): hidden, the request of a write has it off and a
    // click of the hidden box writes nothing
    QCOMPARE(block->getModeBox()->count(), 2);
    QCOMPARE(block->getModeBox()->getValue(-1), int(pdf::PDFOCRCompressionMode::Off));
    QCOMPARE(block->getModeLabel()->text(), QStringLiteral("The scanned images are not changed."));
    QVERIFY(block->getEncodingField()->isHidden());
    QVERIFY(block->getSharedImagesCheckBox()->isHidden());
    QVERIFY(block->getOnlyReviewedField()->isHidden());
    QVERIFY(!Binder::getApplyRequest(&workspace).onlyReviewedWords);
    QVERIFY(!workspace.getState()->getSessionData<pdf::PDFOCRApplyRequest>().onlyReviewedWords);
    block->getOnlyReviewedCheckBox()->click();
    QVERIFY(!Binder::getApplyRequest(&workspace).onlyReviewedWords);
    {
        pdf::PDFOcrRepository repository(fixture.context->getDatabase());
        pdf::PDFOCRApplyRequest stored;
        pdf::PDFOCRSettings(&repository).loadApplyOptions(&stored);
        QVERIFY(!stored.onlyReviewedWords);
    }

    // Frame convert-ocr-menus-output: Lossless with the encoding and the shared images
    Q_EMIT block->getModeBox()->activated(block->getModeBox()->findValue(int(pdf::PDFOCRCompressionMode::Lossless)));
    QCOMPARE(Binder::getConfiguration(&workspace).compression.mode, pdf::PDFOCRCompressionMode::Lossless);
    QCOMPARE(pdf::PDFOCRApplyPlanner::getWriteCompression(Binder::getConfiguration(&workspace)).mode, pdf::PDFOCRCompressionMode::Lossless);
    QVERIFY(!block->getEncodingField()->isHidden());
    QVERIFY(!block->getSharedImagesCheckBox()->isHidden());
    QVERIFY(block->getModeLabel()->text().startsWith(QStringLiteral("Black and white images are encoded by JBIG2")));
    Q_EMIT block->getEncodingBox()->activated(block->getEncodingBox()->findValue(int(pdf::PDFOCRBitonalEncoding::CCITTGroup4)));
    QCOMPARE(pdf::PDFOCRApplyPlanner::getWriteCompression(Binder::getConfiguration(&workspace)).bitonalEncoding, pdf::PDFOCRBitonalEncoding::CCITTGroup4);
    block->getSharedImagesCheckBox()->click();
    QVERIFY(pdf::PDFOCRApplyPlanner::getWriteCompression(Binder::getConfiguration(&workspace)).compressSharedImages);
    block->getKeepReviewDataCheckBox()->click();
    QVERIFY(Binder::getConfiguration(&workspace).keepReviewDataInDocument);

    // A lossy mode of a stored configuration is shown and written as Off
    pdf::PDFOCRConfiguration lossy = Binder::getConfiguration(&workspace);
    lossy.compression.mode = pdf::PDFOCRCompressionMode::Custom;
    QVERIFY(Binder::setConfiguration(&workspace, lossy, nullptr));
    QCOMPARE(block->getModeBox()->getValue(-1), int(pdf::PDFOCRCompressionMode::Off));
    QCOMPARE(pdf::PDFOCRApplyPlanner::getWriteCompression(Binder::getConfiguration(&workspace)).mode, pdf::PDFOCRCompressionMode::Off);
    QVERIFY(block->getEncodingField()->isHidden());

    // With the review of stage O3 the option is shown and writes the request
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OnlyReviewedWords, true);
    QWidget reviewHost;
    pdf::PDFAppOcrOutputBlock* reviewBlock = new pdf::PDFAppOcrOutputBlock(&workspace, &reviewHost);
    reviewHost.show();
    QVERIFY(!reviewBlock->getOnlyReviewedField()->isHidden());
    reviewBlock->getOnlyReviewedCheckBox()->click();
    QVERIFY(Binder::getApplyRequest(&workspace).onlyReviewedWords);
}

// -------------------------------------------------------------------------
// The page
// -------------------------------------------------------------------------

void AppToolOcrSettingsTest::sectionsByRuleB()
{
    using Slot = pdf::PDFAppOcrSectionSlot;

    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));

    // The part declares its features and its blocks: three sections, the second level shown
    registerParts();
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::RecognitionCard));
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ProfileMenu));
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ImageSection));
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::OutputSection));
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::LanguagesMenu));
    QCOMPARE(pdf::PDFAppOcrContributions::getSection(Slot::Recognition).size(), size_t(1));
    QCOMPARE(pdf::PDFAppOcrContributions::getSection(Slot::Image).size(), size_t(1));
    QCOMPARE(pdf::PDFAppOcrContributions::getSection(Slot::Output).size(), size_t(1));
    {
        QWidget host;
        pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
        host.show();
        QCOMPARE(panel->getSections(), std::vector<Slot>({ Slot::Recognition, Slot::Image, Slot::Output }));
        QVERIFY(!panel->getSectionControl()->isHidden());
        QVERIFY(panel->getSection(Slot::Recognition)->findChild<pdf::PDFAppOcrRecognitionCard*>());
        QVERIFY(panel->getSection(Slot::Image)->findChild<pdf::PDFAppOcrImageBlock*>());
        QVERIFY(panel->getSection(Slot::Output)->findChild<pdf::PDFAppOcrOutputBlock*>());
    }

    // A section of a feature that is not built does not exist, though it has a block (rule B)
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ImageSection, false);
    {
        QWidget host;
        pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
        host.show();
        QCOMPARE(panel->getSections(), std::vector<Slot>({ Slot::Recognition, Slot::Output }));
        QVERIFY(!panel->findChild<pdf::PDFAppOcrImageBlock*>());
    }

    // The profile field is the feature ProfileMenu
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProfileMenu, false);
    QWidget host;
    pdf::PDFAppOcrRecognitionCard* card = new pdf::PDFAppOcrRecognitionCard(&workspace, &host);
    host.show();
    QVERIFY(card->getProfileField()->isHidden());
    AppToolShellFixture::settle();
}

void AppToolOcrSettingsTest::toolbarLanguagesButton()
{
    using F = PDFAppOcrFeature;

    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng"), QStringLiteral("ces") }));
    registerParts();

    // The languages button is built and gets its panel; Regions, Project, Export stay hidden, no
    // divider stands alone (View is the canvas part's)
    QVERIFY(pdf::PDFAppOcrToolbarPart::hasBuiltButton());
    QWidget host;
    pdf::PDFAppOcrToolbarPart* toolbar = new pdf::PDFAppOcrToolbarPart(nullptr, &workspace, &host);
    host.show();
    QToolButton* button = toolbar->getButton(F::LanguagesMenu);
    QVERIFY(!button->isHidden());
    QVERIFY(toolbar->getButton(F::RegionsMenu)->isHidden());
    QVERIFY(toolbar->getButton(F::ProjectMenu)->isHidden());
    QVERIFY(toolbar->getButton(F::ExportMenu)->isHidden());
    QVERIFY(toolbar->getDivider(F::RegionsMenu)->isHidden());
    QVERIFY(toolbar->getDivider(F::ProjectMenu)->isHidden());
    QVERIFY(button->findChild<pdf::PDFAppOcrLanguagesPanel*>());

    // The text of the checked languages (the codes while the list has no names); the accessible name says what it is
    QCOMPARE(button->text(), QStringLiteral("eng + ces"));
    QCOMPARE(button->accessibleName(), QStringLiteral("Languages: eng + ces"));
    QVERIFY(button->isEnabled());

    // The configuration changes elsewhere (a profile): the button follows
    QVERIFY(useTestEngine(&workspace, {}));
    QCOMPARE(button->text(), QStringLiteral("No language"));
}

void AppToolOcrSettingsTest::profilesSaveOverwriteDelete()
{
    AppToolShellFixture fixture;
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProfileMenu, true);
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);

    // A code no list names: the description shows the code
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("xyz") }));
    QWidget host;
    pdf::PDFAppOcrProfileField* field = new pdf::PDFAppOcrProfileField(&workspace, &host);
    host.show();
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("No profile"));

    // Frame convert-ocr-profile-save: the name, Save Profile disabled for an empty name
    field->requestSave();
    pdf::PDFAppOcrSaveProfileDialog* dialog = qobject_cast<pdf::PDFAppOcrSaveProfileDialog*>(field->getDialog());
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QVERIFY(!dialog->getSaveButton()->isEnabled());
    QVERIFY(dialog->getReplaceWarning()->isHidden());
    dialog->getNameField()->setText(QStringLiteral("  Invoices "));
    QVERIFY(dialog->getSaveButton()->isEnabled());
    dialog->getSaveButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!field->getDialog());
    QCOMPARE(Binder::getProfileNames(&workspace), QStringList({ QStringLiteral("Invoices") }));
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("Invoices"));

    // A change of the settings: "(changed)" (frame convert-ocr-menus-profile)
    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(&workspace);
    configuration.profile = pdf::PDFOCRModelProfile::Standard;
    QVERIFY(Binder::setConfiguration(&workspace, configuration, nullptr));
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("Invoices (changed)"));

    // The panel: the caption, the profile (checked), Save current as…, Delete…
    field->openPanel();
    pdf::PDFAppToolPanelPopup* panel = field->getPanel();
    QVERIFY(panel);
    QCOMPARE(panel->getRows().size(), size_t(3));
    QCOMPARE(panel->getRows()[0]->getTitle(), QStringLiteral("Invoices"));
    QCOMPARE(panel->getRows()[0]->getDescription(), QString::fromUtf8("xyz \xC2\xB7 Fast models \xC2\xB7 300 DPI"));
    QVERIFY(panel->getRows()[0]->isChecked());
    QCOMPARE(panel->getRows()[1]->getTitle(), QString::fromUtf8("Save current as\xE2\x80\xA6"));
    QCOMPARE(panel->getRows()[2]->getTitle(), QString::fromUtf8("Delete\xE2\x80\xA6"));
    panel->close();

    // Save again under the same name: the amber warning, the profile is replaced
    field->requestSave();
    dialog = qobject_cast<pdf::PDFAppOcrSaveProfileDialog*>(field->getDialog());
    QVERIFY(dialog);
    QCOMPARE(dialog->getNameField()->text(), QStringLiteral("Invoices"));
    QVERIFY(!dialog->getReplaceWarning()->isHidden());
    QCOMPARE(dialog->getReplaceWarning()->getTitleLabel()->text(), QString::fromUtf8("A profile of this name exists \xE2\x80\x93 it will be replaced."));
    dialog->getSaveButton()->click();
    AppToolShellFixture::settle();
    QCOMPARE(Binder::getProfileNames(&workspace), QStringList({ QStringLiteral("Invoices") }));
    QCOMPARE(Binder::loadProfile(&workspace, QStringLiteral("Invoices")).profile.configuration.profile, pdf::PDFOCRModelProfile::Standard);
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("Invoices"));

    // Cancel stores nothing
    field->requestSave();
    dialog = qobject_cast<pdf::PDFAppOcrSaveProfileDialog*>(field->getDialog());
    dialog->getNameField()->setText(QStringLiteral("Contracts"));
    dialog->getCancelButton()->click();
    AppToolShellFixture::settle();
    QCOMPARE(Binder::getProfileNames(&workspace), QStringList({ QStringLiteral("Invoices") }));

    // Frame convert-ocr-profile-delete: Keep keeps it, Delete removes it, the settings stay
    field->requestDelete();
    pdf::PDFAppDocumentChoiceDialog* question = qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(field->getDialog());
    QVERIFY(question);
    bool hasTitle = false;
    for (const QLabel* label : question->findChildren<QLabel*>())
    {
        hasTitle = hasTitle || label->text() == QString::fromUtf8("Delete the profile \xE2\x80\x9CInvoices\xE2\x80\x9D?");
    }
    QVERIFY(hasTitle);
    question->getChoiceButton(pdf::PDFAppDocumentChoice::Keep)->click();
    AppToolShellFixture::settle();
    QCOMPARE(Binder::getProfileNames(&workspace), QStringList({ QStringLiteral("Invoices") }));
    field->requestDelete();
    question = qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(field->getDialog());
    question->getChoiceButton(pdf::PDFAppDocumentChoice::Discard)->click();
    AppToolShellFixture::settle();
    QVERIFY(Binder::getProfileNames(&workspace).isEmpty());
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("No profile"));
    QCOMPARE(Binder::getConfiguration(&workspace).profile, pdf::PDFOCRModelProfile::Standard);
}

void AppToolOcrSettingsTest::profileOtherEngine()
{
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    const pdf::PDFOCRConfiguration before = Binder::getConfiguration(&workspace);

    // A profile of another engine, stored by another installation
    pdf::PDFOcrRepository repository(fixture.context->getDatabase());
    pdf::PDFOCRSettings settings(&repository);
    pdf::PDFOCRProfile archive;
    archive.name = QStringLiteral("Archive");
    archive.configuration.engineId = QStringLiteral("another-engine");
    archive.configuration.languages = { QStringLiteral("deu") };
    archive.configuration.dpi = 400;
    QVERIFY(settings.saveProfile(archive));

    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    pdf::PDFAppOcrProfileField* field = panel->findChild<pdf::PDFAppOcrProfileField*>();
    QVERIFY(field);

    // The row says it belongs to another engine; choosing it loads nothing (frame -profile-other-engine)
    field->openPanel();
    QCOMPARE(field->getPanel()->getRows()[0]->getDescription(), QStringLiteral("Saved for another OCR engine, not part of this installation"));
    field->getPanel()->close();
    field->requestProfile(QStringLiteral("Archive"));
    QCOMPARE(Binder::getConfiguration(&workspace), before);
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("No profile"));
    AppToolShellFixture::settle();
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QVERIFY(card);
    QCOMPARE(card->getContent().id, QStringLiteral("profileOtherEngine"));
    QCOMPARE(card->getCallout()->getTitleLabel()->text(), QString::fromUtf8("The profile \xE2\x80\x9C" "Archive\xE2\x80\x9D was not loaded"));

    // A change of the user ends the notice
    pdf::PDFOCRConfiguration changed = before;
    changed.dpi = 400;
    QVERIFY(Binder::setConfiguration(&workspace, changed, nullptr));
    AppToolShellFixture::settle();
    QVERIFY(!panel->getPhaseCard());
}

void AppToolOcrSettingsTest::profileMissingModels()
{
    // The models of a profile are missing: an engine with managed models and the empty model
    // folders of the test. The Tesseract adapter (registered by the context of the application) is
    // the engine with managed models; a tree built without OCR has none.
    AppToolShellFixture fixture;
    pdf::PDFOCREngineRegistry* registry = pdf::PDFOCREngineRegistry::getInstance();
    if (!registry->getFactory(QStringLiteral("tesseract")))
    {
        QSKIP("needs the Tesseract adapter (PDF4QT_ENABLE_OCR)");
    }
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QTRY_VERIFY_WITH_TIMEOUT(workspace.getRuntime()->isModelListReady(), timeout());

    pdf::PDFOcrRepository repository(fixture.context->getDatabase());
    pdf::PDFOCRSettings settings(&repository);
    pdf::PDFOCRProfile oldBooks;
    oldBooks.name = QStringLiteral("Old books");
    oldBooks.configuration.engineId = QStringLiteral("tesseract");
    oldBooks.configuration.languages = { QStringLiteral("deu") };
    oldBooks.configuration.profile = pdf::PDFOCRModelProfile::Best;
    QVERIFY(settings.saveProfile(oldBooks));

    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    pdf::PDFAppOcrProfileField* field = panel->findChild<pdf::PDFAppOcrProfileField*>();

    // Frame convert-ocr-profile-missing-models: LOADED with its models listed, never a fallback
    field->requestProfile(QStringLiteral("Old books"));
    QCOMPARE(Binder::getConfiguration(&workspace).engineId, QStringLiteral("tesseract"));
    QCOMPARE(Binder::getConfiguration(&workspace).profile, pdf::PDFOCRModelProfile::Best);
    QCOMPARE(Binder::getConfiguration(&workspace).languages, QStringList({ QStringLiteral("deu") }));
    AppToolShellFixture::settle();
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("Old books"));
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QVERIFY(card);
    QCOMPARE(card->getContent().id, QStringLiteral("profileMissingModels"));
    QCOMPARE(card->getContent().title, QStringLiteral("Models of the profile Old books are not installed"));

    // "Manage OCR Languages…" belongs to the language manager of stage O5: hidden
    QVERIFY(card->getManageButton());
    QVERIFY(card->getManageButton()->isHidden());

    // Without the profile notice the missing models of the settings speak (frame -missing-models)
    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(&workspace);
    configuration.dpi = 400;
    QVERIFY(Binder::setConfiguration(&workspace, configuration, nullptr));
    AppToolShellFixture::settle();
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("missingModels"));
    QCOMPARE(panel->getPhaseCard()->getContent().title, QStringLiteral("Quality models are not installed"));
}

void AppToolOcrSettingsTest::languagesPanelOrderAndSearch()
{
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng"), QStringLiteral("ces"), QStringLiteral("deu") }));
    QWidget host;
    QToolButton* button = new QToolButton(&host);
    pdf::PDFAppOcrLanguagesPanel* panel = new pdf::PDFAppOcrLanguagesPanel(&workspace, button, button);
    host.show();

    // The checked languages in their order under the caption with their count
    // (needs RUN for the installed and the available rows: the model list of the runtime)
    QCOMPARE(panel->getRowIds().mid(0, 3), QStringList({ QStringLiteral("eng"), QStringLiteral("ces"), QStringLiteral("deu") }));
    QCOMPARE(panel->getModel()->item(0)->text(), QString::fromUtf8("CHECKED \xC2\xB7 IN ORDER OF IMPORTANCE \xC2\xB7 3"));
    QCOMPARE(panel->getModel()->item(1)->data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QCOMPARE(button->text(), QStringLiteral("eng + 2 more"));

    // Alt+Up / Alt+Down move the current checked language
    panel->getList()->setCurrentIndex(panel->findRow(QStringLiteral("deu")));
    QTest::keyClick(panel->getList(), Qt::Key_Up, Qt::AltModifier);
    QCOMPARE(Binder::getConfiguration(&workspace).languages, QStringList({ QStringLiteral("eng"), QStringLiteral("deu"), QStringLiteral("ces") }));
    QCOMPARE(panel->getList()->currentIndex().data(pdf::PDFAppOcrLanguagesPanel::MODEL_ID_ROLE).toString(), QStringLiteral("deu"));
    QTest::keyClick(panel->getList(), Qt::Key_Up, Qt::AltModifier);
    QTest::keyClick(panel->getList(), Qt::Key_Up, Qt::AltModifier);
    QCOMPARE(Binder::getConfiguration(&workspace).languages, QStringList({ QStringLiteral("deu"), QStringLiteral("eng"), QStringLiteral("ces") }));
    QVERIFY(!panel->moveLanguage(QStringLiteral("ces"), 1));
    QCOMPARE(button->text(), QStringLiteral("deu + 2 more"));

    // A click on a checked row unchecks it, from the event loop
    const QModelIndex eng = panel->findRow(QStringLiteral("eng"));
    Q_EMIT panel->getList()->clicked(eng);
    QCOMPARE(Binder::getConfiguration(&workspace).languages.size(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(Binder::getConfiguration(&workspace).languages, QStringList({ QStringLiteral("deu"), QStringLiteral("ces") }), timeout());

    // The search: the matching rows under their caption, the hint; Esc clears it
    panel->getSearchField()->setText(QStringLiteral("CE"));
    QCOMPARE(panel->getRowIds(), QStringList({ QStringLiteral("ces") }));
    QVERIFY(panel->getModel()->item(0)->text().startsWith(QString::fromUtf8("MATCHING LANGUAGES \xC2\xB7 1 of ")));
    QCOMPARE(panel->getHintLabel()->text(), QString::fromUtf8("Enter checks the first match \xC2\xB7 Esc clears the search"));
    QTest::keyClick(panel->getSearchField(), Qt::Key_Escape);
    QVERIFY(panel->getSearchField()->text().isEmpty());

    // None checked (frame -menus-languages-none)
    QVERIFY(panel->toggleLanguage(QStringLiteral("deu")));
    QVERIFY(panel->toggleLanguage(QStringLiteral("ces")));
    QCOMPARE(button->text(), QStringLiteral("No language"));
    QCOMPARE(panel->getHintLabel()->text(), QStringLiteral("No language is checked yet."));

    // An unknown or a missing row changes nothing
    QVERIFY(!panel->toggleLanguage(QStringLiteral("xyz")));
    QVERIFY(Binder::getConfiguration(&workspace).languages.isEmpty());
}

void AppToolOcrSettingsTest::cardInPhases()
{
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QVERIFY(workspace.setDocument(createDocument(4), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    AppToolShellFixture::settle();
    pdf::PDFOCRDocumentState* state = workspace.getState();

    // Setup with a language: no card of the panel, no polling
    QVERIFY(!panel->getPhaseCard());
    QVERIFY(!panel->getProgressTimer()->isActive());

    // Setup without a language: the notice (frame convert-ocr-menus-languages-none)
    QVERIFY(useTestEngine(&workspace, {}));
    AppToolShellFixture::settle();
    QVERIFY(panel->getPhaseCard());
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("noLanguage"));
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    AppToolShellFixture::settle();
    QVERIFY(!panel->getPhaseCard());

    // Preparing: the progress card, polled; "Changes apply to the next run." under the sections
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Preparing));
    AppToolShellFixture::settle();
    QVERIFY(panel->getPhaseCard());
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("progress"));
    QCOMPARE(panel->getPhaseCard()->getProgressCard()->getTitleLabel()->text(), QStringLiteral("Preparing the recognition"));
    QVERIFY(panel->getProgressTimer()->isActive());
    QVERIFY(!panel->getNextRunNote()->isHidden());

    // Recognizing and Stopping update the same card in place
    QPointer<pdf::PDFAppOcrResultCard> progressCard = panel->getPhaseCard();
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Recognizing));
    AppToolShellFixture::settle();
    QCOMPARE(panel->getPhaseCard(), progressCard.data());
    QVERIFY(panel->getPhaseCard()->getProgressCard()->getTitleLabel()->text().startsWith(QStringLiteral("Recognizing")));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Stopping));
    AppToolShellFixture::settle();
    QCOMPARE(panel->getPhaseCard()->getProgressCard()->getTitleLabel()->text(), QStringLiteral("Stopping"));

    // The run ends: its report and the results of its pages give the result card (frame -stopped)
    pdf::PDFAppOcrPanelSessionData* sessionData = Binder::getSessionData(&workspace);
    sessionData->runPages = { 0, 1, 2 };
    sessionData->runSkippedPages = { 3 };
    QVERIFY(addResult(&workspace, 0, pdf::PDFOCRPageState::Done, 3));
    QVERIFY(addResult(&workspace, 1, pdf::PDFOCRPageState::Done, 2));
    pdf::PDFOCRRunReport report;
    report.outcome = pdf::PDFOCRPartOutcome{ pdf::PDFOCRPartStatus::Canceled, QString() };
    report.summary.canceled = true;
    report.summary.elapsedMilliseconds = 16000;
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    Q_EMIT workspace.getRun()->finished(report);
    AppToolShellFixture::settle();
    QVERIFY(!panel->getProgressTimer()->isActive());
    QVERIFY(panel->getNextRunNote()->isHidden());
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QVERIFY(card);
    QCOMPARE(card->getContent().id, QStringLiteral("result"));
    QCOMPARE(card->getTitleLabel()->text(), QStringLiteral("Stopped after 16 s"));
    QCOMPARE(card->getRows()[0]->getTitle(), QStringLiteral("5 words on 2 pages"));
    QCOMPARE(card->getRows().back()->getTitle(), QStringLiteral("1 pages not recognized yet"));

    // Owner 2026-12-18 (frame 53): the card has no button of its own, the row button under it recognizes the rest
    QVERIFY(!card->findChild<QPushButton*>(QStringLiteral("ocrRecognizeRemaining")));
    QCOMPARE(panel->getAgainButton()->text(), QStringLiteral("Recognize Remaining 1 Pages"));
    QVERIFY(!panel->getAgainButton()->isHidden());
    QVERIFY(!progressCard);

    // The write: the progress of the shell's run, then "What will be written" while its result is shown
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Applying));
    AppToolShellFixture::settle();
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("applying"));
    QVERIFY(!panel->getSection(pdf::PDFAppOcrSectionSlot::Recognition)->isEnabled());

    // No polling while the write runs or its result waits (nothing of the run computes then; the
    // contract of PDFOCRRun::getProgress): the card follows changed() of the workspace
    QVERIFY(!panel->getProgressTimer()->isActive());
    panel->setApplySummaryShown(true);
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("applySummary"));
    AppToolShellFixture::settle();
    QVERIFY(!panel->getProgressTimer()->isActive());
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("applySummary"));
    panel->setApplySummaryShown(false);
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    AppToolShellFixture::settle();
    QVERIFY(panel->getSection(pdf::PDFAppOcrSectionSlot::Recognition)->isEnabled());
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("result"));

    // A failed run in Setup: the red callout until it is closed (frame convert-ocr-run-error)
    pdf::PDFAppOcrWorkspace failing(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&failing, { QStringLiteral("eng") }));
    QWidget failingHost;
    pdf::PDFAppOcrPanelPart* failingPanel = new pdf::PDFAppOcrPanelPart(&failing, &failingHost);
    failingHost.show();
    pdf::PDFOCRRunReport failed;
    failed.outcome = pdf::PDFOCRPartOutcome::failed(QStringLiteral("The model cannot be read."));
    Q_EMIT failing.getRun()->finished(failed);
    AppToolShellFixture::settle();
    QVERIFY(failingPanel->getPhaseCard());
    QCOMPARE(failingPanel->getPhaseCard()->getContent().id, QStringLiteral("failed"));
    QCOMPARE(failingPanel->getPhaseCard()->getCallout()->getTextLabel()->text(), QStringLiteral("The model cannot be read."));
    failingPanel->getPhaseCard()->getCloseButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!failingPanel->getPhaseCard());
    QVERIFY(!Binder::getSessionData(&failing)->lastReport);
}

void AppToolOcrSettingsTest::cardRemainingAndFailedPages()
{
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QVERIFY(workspace.setDocument(createDocument(5), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    pdf::PDFOCRDocumentState* state = workspace.getState();

    // A stopped run over pages 1 - 4: page 1 done, page 3 failed, pages 4 and 5 without a result
    pdf::PDFAppOcrPanelSessionData* sessionData = Binder::getSessionData(&workspace);
    sessionData->runPages = { 0, 2, 3, 4 };
    QVERIFY(addResult(&workspace, 0, pdf::PDFOCRPageState::Done, 1));
    QVERIFY(addResult(&workspace, 2, pdf::PDFOCRPageState::Error, 0));
    pdf::PDFOCRRunReport report;
    report.outcome = pdf::PDFOCRPartOutcome{ pdf::PDFOCRPartStatus::Canceled, QString() };
    Q_EMIT workspace.getRun()->finished(report);
    AppToolShellFixture::settle();
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QVERIFY(card);
    const std::vector<pdf::PDFTileRow*> rows = card->getRows();
    const auto notRecognizedRow = std::find_if(rows.cbegin(), rows.cend(), [](const pdf::PDFTileRow* row) { return row->objectName() == QStringLiteral("ocrResultNotRecognized"); });
    QVERIFY(notRecognizedRow != rows.cend());
    QCOMPARE((*notRecognizedRow)->getTitle(), QStringLiteral("2 pages not recognized yet"));
    QCOMPARE(panel->getAgainButton()->text(), QStringLiteral("Recognize Remaining 2 Pages"));

    // The failed page with its line and the link (frame -done-errors): only it is checked, shown
    const auto failedRow = std::find_if(rows.cbegin(), rows.cend(), [](const pdf::PDFTileRow* row) { return row->objectName() == QStringLiteral("ocrResultFailed"); });
    QVERIFY(failedRow != rows.cend());
    QCOMPARE((*failedRow)->getDescription(), QStringLiteral("Page 3: damaged image"));
    QCOMPARE((*failedRow)->getLinkText(), QStringLiteral("Select only the 1 failed pages"));
    Q_EMIT (*failedRow)->linkClicked();
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 2 }));
    QCOMPARE(workspace.getCurrentPage(), pdf::PDFInteger(2));

    // "Recognize Remaining 2 Pages" (owner 2026-12-17): the pages without a result are recognized by
    // startRecognition(pages) - the checked pages stay as the user left them
    AppToolShellFixture::settle();
    card = panel->getPhaseCard();
    QVERIFY(card);
    panel->getAgainButton()->click();
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 2 }));
    QVERIFY(workspace.getRun()->isRunning());
    const pdf::PDFOCRRunData* runData = state->getRevisionData<pdf::PDFOCRRunData>(state->getRevision());
    QVERIFY(runData);
    QCOMPARE(runData->pages, std::vector<pdf::PDFInteger>({ 3, 4 }));
    workspace.stopRecognition();
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.getRun()->isRunning(), timeout());
    AppToolShellFixture::settle();
}

void AppToolOcrSettingsTest::cardRestoredErrorIsNoFailure()
{
    // R10c-6: a run over pages 1, 3, 4, 5 ended: page 1 done, page 3 failed in this run, page 4 has the Error of an
    // earlier run, which this run never reached (PDFOCRRunData::restoredPages), page 5 has no result. The card counts
    // only page 3 as failed; pages 4 and 5 are not recognized yet and "Recognize Remaining" takes both.
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QVERIFY(workspace.setDocument(createDocument(5), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    pdf::PDFOCRDocumentState* state = workspace.getState();

    pdf::PDFAppOcrPanelSessionData* sessionData = Binder::getSessionData(&workspace);
    sessionData->runPages = { 0, 2, 3, 4 };
    sessionData->runRestoredPages = { 3 };
    QVERIFY(addResult(&workspace, 0, pdf::PDFOCRPageState::Done, 1));
    QVERIFY(addResult(&workspace, 2, pdf::PDFOCRPageState::Error, 0));
    QVERIFY(addResult(&workspace, 3, pdf::PDFOCRPageState::Error, 0));
    pdf::PDFOCRRunReport report;
    report.outcome = pdf::PDFOCRPartOutcome{ pdf::PDFOCRPartStatus::Canceled, QString() };
    Q_EMIT workspace.getRun()->finished(report);
    AppToolShellFixture::settle();
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QVERIFY(card);
    const std::vector<pdf::PDFTileRow*> rows = card->getRows();
    const auto notRecognizedRow = std::find_if(rows.cbegin(), rows.cend(), [](const pdf::PDFTileRow* row) { return row->objectName() == QStringLiteral("ocrResultNotRecognized"); });
    QVERIFY(notRecognizedRow != rows.cend());
    QCOMPARE((*notRecognizedRow)->getTitle(), QStringLiteral("2 pages not recognized yet"));
    QCOMPARE(panel->getAgainButton()->text(), QStringLiteral("Recognize Remaining 2 Pages"));
    const auto failedRow = std::find_if(rows.cbegin(), rows.cend(), [](const pdf::PDFTileRow* row) { return row->objectName() == QStringLiteral("ocrResultFailed"); });
    QVERIFY(failedRow != rows.cend());
    QCOMPARE((*failedRow)->getDescription(), QStringLiteral("Page 3: damaged image"));
    QCOMPARE((*failedRow)->getLinkText(), QStringLiteral("Select only the 1 failed pages"));
    Q_EMIT (*failedRow)->linkClicked();
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 2 }));

    // "Recognize Remaining 2 Pages": pages 4 and 5
    AppToolShellFixture::settle();
    card = panel->getPhaseCard();
    QVERIFY(card);
    panel->getAgainButton()->click();
    QVERIFY(workspace.getRun()->isRunning());
    const pdf::PDFOCRRunData* runData = state->getRevisionData<pdf::PDFOCRRunData>(state->getRevision());
    QVERIFY(runData);
    QCOMPARE(runData->pages, std::vector<pdf::PDFInteger>({ 3, 4 }));
    workspace.stopRecognition();
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.getRun()->isRunning(), timeout());
    AppToolShellFixture::settle();
}

void AppToolOcrSettingsTest::againSlotText()
{
    QCOMPARE(pdf::PDFAppOcrPanelPart::getAgainText(45, false), QStringLiteral("Recognize Again (45 Pages)"));
    QCOMPARE(pdf::PDFAppOcrPanelPart::getAgainText(38, true), QStringLiteral("Recognize Remaining 38 Pages"));

    AppToolShellFixture fixture;
    registerParts();
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QVERIFY(workspace.setDocument(createDocument(3), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    AppToolShellFixture::settle();

    // Only with a result (navrh.md 1.5, item 3)
    QVERIFY(panel->getAgainSlot()->isHidden());
    QVERIFY(addResult(&workspace, 0, pdf::PDFOCRPageState::Done, 1));
    AppToolShellFixture::settle();
    QVERIFY(!panel->getAgainSlot()->isHidden());
    QVERIFY(panel->getAgainButton()->text().startsWith(QStringLiteral("Recognize Again (")));
    QCOMPARE(panel->getAgainButton()->accessibleName(), panel->getAgainButton()->text());

    // The note is shown while the slot has no card
    QVERIFY(!panel->getPhaseCard());
    QVERIFY(!panel->getAgainNote()->isHidden());
    QCOMPARE(panel->getAgainNote()->text(), QStringLiteral("Pages with manual corrections are not overwritten without asking."));
}

void AppToolOcrSettingsTest::keyboardAndAccessibleNames()
{
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    panel->findChild<pdf::PDFAppOcrRecognitionCard*>()->getAdvancedButton()->click();

    // Every shown control of the three sections has a name for a screen reader and takes the focus
    // from the keyboard (the inner editors of the spin boxes and the buttons of the fields are theirs)
    int controls = 0;
    for (const pdf::PDFAppOcrSectionSlot slot : panel->getSections())
    {
        for (QWidget* widget : panel->getSection(slot)->findChildren<QWidget*>())
        {
            QWidget* parent = widget->parentWidget();
            const bool isInner = qobject_cast<QAbstractSpinBox*>(parent) || qobject_cast<QComboBox*>(parent) || qobject_cast<QLineEdit*>(parent);
            const bool isControl = qobject_cast<QComboBox*>(widget) || qobject_cast<QAbstractSpinBox*>(widget) || qobject_cast<QLineEdit*>(widget) ||
                                   qobject_cast<QPlainTextEdit*>(widget) || qobject_cast<QAbstractButton*>(widget);
            if (!isControl || isInner || !widget->isVisibleTo(panel->getSection(slot)))
            {
                continue;
            }
            const QAbstractButton* button = qobject_cast<QAbstractButton*>(widget);
            const QString name = button && widget->accessibleName().isEmpty() ? button->text() : widget->accessibleName();
            QVERIFY2(!name.isEmpty(), qPrintable(widget->objectName() + QStringLiteral(" ") + QString::fromLatin1(widget->metaObject()->className())));
            QVERIFY2(widget->focusPolicy() & Qt::TabFocus, qPrintable(widget->objectName()));
            ++controls;
        }
    }
    QVERIFY(controls >= 25);
}

void AppToolOcrSettingsTest::rightToLeft()
{
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QWidget host;
    host.setLayoutDirection(Qt::RightToLeft);
    host.resize(320, 900);
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();

    // The labels of a field are at the leading (right) side, the panel of the profiles opens in
    // the direction of its field
    pdf::PDFAppOcrRecognitionCard* card = panel->findChild<pdf::PDFAppOcrRecognitionCard*>();
    QCOMPARE(card->layoutDirection(), Qt::RightToLeft);
    card->getAdvancedButton()->click();
    QWidget* thresholdRow = card->getReviewThresholdBox()->parentWidget();
    QLabel* label = thresholdRow->findChild<QLabel*>();
    QVERIFY(label);
    QTRY_VERIFY_WITH_TIMEOUT(label->geometry().center().x() > card->getReviewThresholdBox()->geometry().center().x(), timeout());

    pdf::PDFAppOcrProfileField* field = card->getProfileField();
    field->openPanel();
    QVERIFY(field->getPanel());
    QCOMPARE(field->getPanel()->layoutDirection(), Qt::RightToLeft);
    field->getPanel()->close();
    AppToolShellFixture::settle();
}

void AppToolOcrSettingsTest::deletionOrder()
{
    AppToolShellFixture fixture;
    registerParts();

    // The panel retired while the save dialog and the profile panel are open: both go, no answer
    {
        pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
        QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
        QWidget host;
        QPointer<pdf::PDFAppOcrPanelPart> panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
        host.show();
        pdf::PDFAppOcrProfileField* field = panel->findChild<pdf::PDFAppOcrProfileField*>();
        field->requestSave();
        QPointer<QDialog> dialog = field->getDialog();
        QVERIFY(dialog);
        pdf::PDFDeferredDeletion::retire(panel);
        AppToolShellFixture::settle();
        QVERIFY(!panel);
        QVERIFY(!dialog);
        QVERIFY(Binder::getProfileNames(&workspace).isEmpty());
    }

    // The workspace deleted first: the blocks forget it and take no more changes
    {
        QWidget host;
        QPointer<pdf::PDFAppOcrWorkspace> workspace = new pdf::PDFAppOcrWorkspace(fixture.context.get(), nullptr);
        QVERIFY(useTestEngine(workspace, { QStringLiteral("eng") }));
        pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(workspace, &host);
        QWidget toolbarHost;
        pdf::PDFAppOcrToolbarPart* toolbar = new pdf::PDFAppOcrToolbarPart(nullptr, workspace, &toolbarHost);
        host.show();
        pdf::PDFAppOcrRecognitionCard* card = panel->findChild<pdf::PDFAppOcrRecognitionCard*>();
        delete workspace.data();
        QVERIFY(!workspace);
        Q_EMIT card->getModelsBox()->activated(1);
        QTest::keyClick(card->getWorkersBox(), Qt::Key_Up);
        panel->findChild<pdf::PDFAppOcrOutputBlock*>()->getKeepReviewDataCheckBox()->click();
        panel->findChild<pdf::PDFAppOcrImageBlock*>()->getReduceCheckBox()->click();
        pdf::PDFAppOcrLanguagesPanel* languages = toolbar->findChild<pdf::PDFAppOcrLanguagesPanel*>();
        QVERIFY(!languages->toggleLanguage(QStringLiteral("eng")));
        AppToolShellFixture::settle();
        QVERIFY(!panel->getPhaseCard());
    }

    // A card replaced from the click of its own button: the old one goes from the event loop
    {
        pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
        QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
        QWidget host;
        pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
        host.show();
        pdf::PDFOCRRunReport failed;
        failed.outcome = pdf::PDFOCRPartOutcome::failed(QStringLiteral("failed"));
        Q_EMIT workspace.getRun()->finished(failed);
        QPointer<pdf::PDFAppOcrResultCard> card = panel->getPhaseCard();
        QVERIFY(card);
        card->getCloseButton()->click();
        QVERIFY(card);
        QVERIFY(card->isHidden());
        AppToolShellFixture::settle();
        QVERIFY(!card);
    }

    // The part with an open languages panel deleted with its toolbar
    {
        pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
        QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
        QPointer<QWidget> toolbarHost = new QWidget();
        pdf::PDFAppOcrToolbarPart* toolbar = new pdf::PDFAppOcrToolbarPart(nullptr, &workspace, toolbarHost);
        toolbarHost->show();
        QToolButton* button = toolbar->getButton(PDFAppOcrFeature::LanguagesMenu);
        QPointer<pdf::PDFAppOcrLanguagesPanel> languages = button->findChild<pdf::PDFAppOcrLanguagesPanel*>();
        languages->popup(button, button->mapToGlobal(QPoint(0, button->height())).y());
        QVERIFY(languages->isVisible());
        pdf::PDFDeferredDeletion::retire(toolbarHost);
        AppToolShellFixture::settle();
        QVERIFY(!languages);
        QVERIFY(useTestEngine(&workspace, { QStringLiteral("ces") }));
    }

    // The block of Remove Layer retired with its question open (frame 112; the question is parented to the window and
    // owned by the block): the question goes with the block, a late "Remove Layer" asks nothing of the workspace
    {
        PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ApplyToPdf, true);
        pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
        QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
        QVERIFY(workspace.setDocument(createDocument(2), 1, QString(), pdf::PDFDocumentToolRenderContext()));
        workspace.getState()->setCheckedPages({ 0, 1 });
        QWidget window;
        QPointer<QWidget> host = new QWidget(&window);
        QPointer<pdf::PDFAppOcrRemoveLayerBlock> block = new pdf::PDFAppOcrRemoveLayerBlock(&workspace, host);
        window.show();
        AppToolShellFixture::settle();

        // A page whose analysis is not known yet is a page of a removal (the processor removes only a verified layer)
        QVERIFY(block->getButton()->isEnabled());
        QPointer<QDialog> question = block->askRemoval();
        QVERIFY(question);
        QCOMPARE(question->parentWidget(), &window);
        QPointer<QPushButton> confirm = question->findChild<QPushButton*>(QStringLiteral("ocrRemoveLayerConfirm"));
        QVERIFY(confirm);

        // R10c-11: the retire hides the owned question at once and deletes it from the event loop (PDFDeferredDeletion::
        // retire, steps 7 and 9) - the button is still there, enabled, and the late click really happens; the retire has
        // cut the connections of the retired question, so it reaches nothing
        pdf::PDFDeferredDeletion::retire(host.data());
        QVERIFY(question);
        QVERIFY(question->isHidden());
        QVERIFY(confirm);
        QVERIFY(confirm->isEnabled());
        QSignalSpy clickedSpy(confirm.data(), &QPushButton::clicked);
        confirm->click();
        QCOMPARE(clickedSpy.count(), 1);
        AppToolShellFixture::settle();
        QVERIFY(!block);
        QVERIFY(!question);
        QVERIFY(!workspace.isRemovalRequested());
        QVERIFY(!workspace.isApplyPrepared());
    }
}

void AppToolOcrSettingsTest::profileRowQueuesItsWork()
{
    AppToolShellFixture fixture;
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProfileMenu, true);
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QVERIFY(Binder::saveProfile(&workspace, QStringLiteral("Invoices")));
    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(&workspace);
    configuration.dpi = 600;
    QVERIFY(Binder::setConfiguration(&workspace, configuration, nullptr));

    QWidget host;
    pdf::PDFAppOcrProfileField* field = new pdf::PDFAppOcrProfileField(&workspace, &host);
    host.show();

    // The row of a profile closes the panel; the profile is loaded from the event loop
    field->openPanel();
    pdf::PDFAppToolPanelPopup* panel = field->getPanel();
    panel->getRows()[0]->click();
    QCOMPARE(Binder::getConfiguration(&workspace).dpi, 600.0);
    QVERIFY(!field->getPanel());
    QCoreApplication::processEvents();
    QCOMPARE(Binder::getConfiguration(&workspace).dpi, 300.0);
    QCOMPARE(field->getBox()->currentText(), QStringLiteral("Invoices"));

    // "Save current as…" opens its dialog from the event loop, not inside of the click
    field->openPanel();
    field->getPanel()->getRows()[1]->click();
    QVERIFY(!field->getDialog());
    QCoreApplication::processEvents();
    QVERIFY(field->getDialog());
    field->getDialog()->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrSettingsTest::commitPendingValuesOfTheSections()
{
    // Ctrl+Enter starts a recognition while a field has the focus: the GUI commits what is typed
    // first - the panel commits the typed values of its blocks as leaving the fields would
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    AppToolShellFixture::settle();
    pdf::PDFAppOcrRecognitionCard* card = panel->findChild<pdf::PDFAppOcrRecognitionCard*>();
    pdf::PDFAppOcrImageBlock* image = panel->findChild<pdf::PDFAppOcrImageBlock*>();
    QVERIFY(card);
    QVERIFY(image);
    card->getAdvancedButton()->click();
    Q_EMIT image->getResolutionBox()->activated(image->getResolutionBox()->findValue(pdf::PDFAppOcrImageBlock::CUSTOM_RESOLUTION));
    const pdf::PDFOCRConfiguration before = Binder::getConfiguration(&workspace);
    QVERIFY(before.workerCount != 3);
    QVERIFY(before.pageTimeoutSeconds != 120);
    QVERIFY(qRound(before.dpi) != 450);
    QVERIFY(before.userWords.isEmpty());

    // One field at a time is being typed into (leaving a field commits it): typed, not confirmed, nothing is written
    // yet; the commit writes the typed value as the user's own entry
    card->getWorkersBox()->selectAll();
    QTest::keyClicks(card->getWorkersBox(), QStringLiteral("3"));
    QCOMPARE(Binder::getConfiguration(&workspace).workerCount, before.workerCount);
    panel->commitPendingValues();
    QCOMPARE(Binder::getConfiguration(&workspace).workerCount, 3);

    card->getPageTimeLimitBox()->selectAll();
    QTest::keyClicks(card->getPageTimeLimitBox(), QStringLiteral("120"));
    QCOMPARE(Binder::getConfiguration(&workspace).pageTimeoutSeconds, before.pageTimeoutSeconds);
    panel->commitPendingValues();
    QCOMPARE(Binder::getConfiguration(&workspace).pageTimeoutSeconds, 120);

    image->getCustomResolutionBox()->selectAll();
    QTest::keyClicks(image->getCustomResolutionBox(), QStringLiteral("450"));
    QCOMPARE(Binder::getConfiguration(&workspace).dpi, before.dpi);
    panel->commitPendingValues();
    QCOMPARE(Binder::getConfiguration(&workspace).dpi, 450.0);

    QTest::keyClicks(card->getAllowedCharactersField(), QStringLiteral("0123"));
    QCOMPARE(Binder::getConfiguration(&workspace).characterWhitelist, before.characterWhitelist);
    panel->commitPendingValues();
    QCOMPARE(Binder::getConfiguration(&workspace).characterWhitelist, before.characterWhitelist + QStringLiteral("0123"));

    QTest::keyClicks(card->getUserWordsField(), QStringLiteral("Acme"));
    QCOMPARE(Binder::getConfiguration(&workspace).userWords, before.userWords);
    panel->commitPendingValues();
    QCOMPARE(Binder::getConfiguration(&workspace).userWords, QStringList({ QStringLiteral("Acme") }));

    // Nothing typed since: a second commit writes nothing
    QSignalSpy configurationSpy(workspace.getState()->getSession(), &pdf::PDFOCRSession::configurationChanged);
    panel->commitPendingValues();
    QCOMPARE(configurationSpy.count(), 0);
}

void AppToolOcrSettingsTest::cardOfARunOfChosenPages()
{
    // "Recognize this page" runs the chosen page alone (startRecognition(pages)): the card counts the
    // pages of the run, not the checked pages - an error an earlier run left on another checked page is
    // not a failure of this run, the checked pages without a result are not "remaining"
    AppToolShellFixture fixture;
    registerParts();
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    auto restore = qScopeGuard([this]()
    {
        m_isGateOpen = true;
        m_testEngine->setHandler(pdf::PDFOCRTestEngineFactory::Handler());
    });
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useGatedEngine(&workspace));
    QVERIFY(workspace.setDocument(createScan(3, {}), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    pdf::PDFOCRDocumentState* state = workspace.getState();
    state->setCheckedPages({ 0, 1, 2 });
    QVERIFY(addResult(&workspace, 0, pdf::PDFOCRPageState::Error, 0));
    AppToolShellFixture::settle();

    // Page 2 alone; the stop comes while it is in the engine (it ends with its result)
    QVERIFY(workspace.startRecognition(std::set<pdf::PDFInteger>({ 1 })).isDone());
    QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() == 1, timeout());
    workspace.stopRecognition();
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.getRun()->isRunning(), timeout());
    AppToolShellFixture::settle();

    const pdf::PDFAppOcrPanelSessionData* sessionData = Binder::getSessionData(&workspace);
    QCOMPARE(sessionData->runPages, std::vector<pdf::PDFInteger>({ 1 }));
    QVERIFY(sessionData->runSkippedPages.empty());
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QVERIFY(card);
    QCOMPARE(card->getContent().id, QStringLiteral("result"));
    QVERIFY(!findRow(card, QStringLiteral("ocrResultFailed")));
    QVERIFY(!findRow(card, QStringLiteral("ocrResultSkipped")));

    // Remaining: only page 2 can be, and only without a result
    const pdf::PDFOCRPageResult* result = state->getSession()->getPage(1);
    const bool isPageDone = result && (result->state == pdf::PDFOCRPageState::Done || result->state == pdf::PDFOCRPageState::NoText);
    // Owner 2026-12-18 (frames 53, 54): the card has no button for them - the row button under it names them
    QVERIFY(!card->findChild<QPushButton*>(QStringLiteral("ocrRecognizeRemaining")));
    if (!isPageDone)
    {
        QCOMPARE(panel->getAgainButton()->text(), pdf::PDFAppOcrPanelPart::getAgainText(1, true));
    }
    else
    {
        QVERIFY(panel->getAgainButton()->text() != pdf::PDFAppOcrPanelPart::getAgainText(1, true));
    }
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 1, 2 }));
}

void AppToolOcrSettingsTest::cardOfPagesTheAnalysisSkipped()
{
    // A run started before the pages were analyzed: the run's analysis skips page 2 (visible text).
    // The card lists it as skipped by the run, and "Recognize Remaining N Pages" offers only the pages
    // of the run's final plan without a result - never the page the run skipped
    AppToolShellFixture fixture;
    registerParts();
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    auto restore = qScopeGuard([this]()
    {
        m_isGateOpen = true;
        m_testEngine->setHandler(pdf::PDFOCRTestEngineFactory::Handler());
    });
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useGatedEngine(&workspace));
    QVERIFY(workspace.setDocument(createScan(3, { 1 }), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    pdf::PDFOCRDocumentState* state = workspace.getState();
    state->setCheckedPages({ 0, 1, 2 });
    AppToolShellFixture::settle();
    QCOMPARE(workspace.getRunPlan().unanalyzedCount, 3);

    // The first page in the engine, then Stop (one worker: page 3 never starts)
    QVERIFY(workspace.startRecognition().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() == 1, timeout());
    workspace.stopRecognition();
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.getRun()->isRunning(), timeout());
    AppToolShellFixture::settle();

    const pdf::PDFAppOcrPanelSessionData* sessionData = Binder::getSessionData(&workspace);
    QCOMPARE(sessionData->runPages, std::vector<pdf::PDFInteger>({ 0, 2 }));
    QCOMPARE(sessionData->runSkippedPages, std::vector<pdf::PDFInteger>({ 1 }));
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QVERIFY(card);
    pdf::PDFTileRow* skippedRow = findRow(card, QStringLiteral("ocrResultSkipped"));
    QVERIFY(skippedRow);
    QCOMPARE(skippedRow->getTitle(), QStringLiteral("1 pages skipped (2)"));

    // The remaining pages: those of {1, 3} without a result (page 3 never ran)
    int expectedRemaining = 0;
    for (const pdf::PDFInteger pageIndex : { pdf::PDFInteger(0), pdf::PDFInteger(2) })
    {
        const pdf::PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
        const bool hasResult = result && (result->state == pdf::PDFOCRPageState::Done || result->state == pdf::PDFOCRPageState::NoText || result->state == pdf::PDFOCRPageState::Error);
        expectedRemaining += hasResult ? 0 : 1;
    }
    QVERIFY(expectedRemaining >= 1);
    QVERIFY(!card->findChild<QPushButton*>(QStringLiteral("ocrRecognizeRemaining")));
    QCOMPARE(panel->getAgainButton()->text(), pdf::PDFAppOcrPanelPart::getAgainText(expectedRemaining, true));
}

void AppToolOcrSettingsTest::exportOnlyCallouts()
{
    // A document certified without permitted changes (ISO 32000-2, 12.8.2.2, DocMDP /P 1): the plan is export only,
    // "Apply to PDF" stays unavailable and the panel says why - frame 114 before the run, frame 115 after it
    AppToolShellFixture fixture;
    registerParts();
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QVERIFY(workspace.setDocument(createDocument(2), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrPanelPart* panel = new pdf::PDFAppOcrPanelPart(&workspace, &host);
    host.show();
    AppToolShellFixture::settle();
    pdf::PDFOCRDocumentState* state = workspace.getState();
    QVERIFY(!workspace.getRunPlan().isExportOnly);
    QVERIFY(!panel->getPhaseCard());

    // The facts of a certified document without permitted changes (a new revision of the same environment)
    pdf::PDFOCRDocumentFacts facts = state->getFacts();
    facts.certificationPermissions = pdf::PDFOCRApplyProcessor::CertificationPermissions::NoChanges;
    state->setRevision(state->getEnvironment(), facts);
    AppToolShellFixture::settle();
    QVERIFY(workspace.getRunPlan().isExportOnly);
    QVERIFY(panel->getPhaseCard());
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("exportOnly"));
    QCOMPARE(panel->getPhaseCard()->getCallout()->getTitleLabel()->text(), QStringLiteral("Export only"));
    QCOMPARE(panel->getPhaseCard()->getCallout()->getTextLabel()->text(),
             QStringLiteral("The document is certified without permitted changes: the recognized text can be reviewed and exported, Apply to PDF stays unavailable."));

    // After the run (frame 115, image convert-ocr-certified-no-changes): the callout "Export only" with the text after
    // the run says why nothing can be applied - the frame shows no result card
    QVERIFY(addResult(&workspace, 0, pdf::PDFOCRPageState::Done, 3));
    Binder::getSessionData(&workspace)->runPages = { 0, 1 };
    pdf::PDFOCRRunReport report;
    report.outcome = pdf::PDFOCRPartOutcome::done();
    Q_EMIT workspace.getRun()->finished(report);
    AppToolShellFixture::settle();
    QCOMPARE(state->getPhase(), pdf::PDFOCRPhase::Result);
    QVERIFY(panel->getPhaseCard());
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("exportOnly"));
    QCOMPARE(panel->getPhaseCard()->getContent().kind, pdf::PDFAppOcrCardContent::Kind::Callout);
    QCOMPARE(panel->getPhaseCard()->getCallout()->getTitleLabel()->text(), QStringLiteral("Export only"));
    QCOMPARE(panel->getPhaseCard()->getCallout()->getTextLabel()->text(), QStringLiteral("The document is certified without permitted changes: the recognized text can only be exported."));
}

void AppToolOcrSettingsTest::onlyReviewedCountBeforeTheWrite()
{
    // R11a-20: with "Write only reviewed words" on, the section Output says before the write how many words a write
    // takes ("2 of 9 words", the words the user confirmed or corrected of the pages to write); with it off, nothing.
    // R11c-5: "of N" are the recognized words of every page with a result - also of page 3, which has no reviewed
    // word and is left out of the write (the result card counts its 4 words too): 3 + 2 + 4 = 9
    AppToolShellFixture fixture;
    const bool wasBuilt = PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::OnlyReviewedWords);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OnlyReviewedWords, true);
    auto restore = qScopeGuard([wasBuilt]() { PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OnlyReviewedWords, wasBuilt); });
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useTestEngine(&workspace, { QStringLiteral("eng") }));
    QVERIFY(workspace.setDocument(createDocument(3), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    pdf::PDFOCRDocumentState* state = workspace.getState();
    for (const auto& [pageIndex, count] : { std::pair<pdf::PDFInteger, int>(0, 3), std::pair<pdf::PDFInteger, int>(1, 2), std::pair<pdf::PDFInteger, int>(2, 4) })
    {
        pdf::PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = pdf::PDFOCRPageState::Done;
        result.pageFingerprint = QByteArrayLiteral("fingerprint");
        pdf::PDFOCRBlock block;
        pdf::PDFOCRLine line;
        for (int i = 0; i < count; ++i)
        {
            pdf::PDFOCRWord word;
            word.id = result.allocateId();
            word.text = QStringLiteral("word");
            word.originalText = word.text;
            word.quad = pdf::PDFOCRQuad::fromRect(QRectF(20 + 40 * i, 700, 30, 12));
            line.words.push_back(word);
        }
        line.updateGeometryFromWords();
        block.lines.push_back(line);
        block.updateGeometryFromLines();
        result.blocks.push_back(block);
        QVERIFY(state->setPageResult(state->getRevision(), result));
    }
    pdf::PDFOCRSession* session = state->getSession();
    QVERIFY(session->setWordReviewState(0, session->getPage(0)->getWords().front()->id, pdf::PDFOCRReviewState::Confirmed));
    QVERIFY(session->setWordReviewState(1, session->getPage(1)->getWords().front()->id, pdf::PDFOCRReviewState::Confirmed));

    QWidget host;
    pdf::PDFAppOcrOutputBlock* block = new pdf::PDFAppOcrOutputBlock(&workspace, &host);
    host.show();
    AppToolShellFixture::settle();
    QVERIFY(!Binder::getApplyRequest(&workspace).onlyReviewedWords);
    QVERIFY(block->getOnlyReviewedCountLabel()->isHidden());

    block->getOnlyReviewedCheckBox()->click();
    QVERIFY(Binder::getApplyRequest(&workspace).onlyReviewedWords);
    AppToolShellFixture::settle();
    QVERIFY(!block->getOnlyReviewedCountLabel()->isHidden());
    QCOMPARE(block->getOnlyReviewedCountLabel()->text(), QStringLiteral("2 of 9 words are written: the words you have confirmed or corrected."));

    // One more confirmed word: the number follows (the kept forecast, its page counted again)
    QVERIFY(session->setWordReviewState(0, session->getPage(0)->getWords().back()->id, pdf::PDFOCRReviewState::Confirmed));
    AppToolShellFixture::settle();
    QCOMPARE(block->getOnlyReviewedCountLabel()->text(), QStringLiteral("3 of 9 words are written: the words you have confirmed or corrected."));

    // Off again: nothing is said
    block->getOnlyReviewedCheckBox()->click();
    AppToolShellFixture::settle();
    QVERIFY(block->getOnlyReviewedCountLabel()->isHidden());
}

void AppToolOcrSettingsTest::forecastKeptOverARun()
{
    // R11c-1: with "Write only reviewed words" on, a run does not drop the kept forecast page by page. Each finished page
    // marks the facts old as the progress of the panel does (PDFAppOcrWorkspace::invalidate) and the forecast is read
    // as the count label reads it; the pages are decided again only when they change. THE BUDGET: a page is decided at
    // most once more per change of its own (it enters the work, its analysis, its fingerprint, its result, it leaves
    // the work - each a pageChanged / pagesInWorkChanged, the page pass may repeat the analysis and the fingerprint:
    // at most 7 changes), so a run of N pages decides at most 8 N pages; a forecast dropped whole at every finished
    // page decides all N pages per finished page (N x N)
    constexpr int pageCount = 40;
    AppToolShellFixture fixture;
    const bool wasBuilt = PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::OnlyReviewedWords);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OnlyReviewedWords, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::Recognition, true);
    auto restore = qScopeGuard([this, wasBuilt]()
    {
        PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OnlyReviewedWords, wasBuilt);
        m_isGateOpen = true;
        m_testEngine->setHandler(pdf::PDFOCRTestEngineFactory::Handler());
    });
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(useGatedEngine(&workspace));
    m_isGateOpen = true;
    QVERIFY(workspace.setDocument(createScan(pageCount, {}), 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QWidget host;
    pdf::PDFAppOcrOutputBlock* block = new pdf::PDFAppOcrOutputBlock(&workspace, &host);
    host.show();
    Binder::setOnlyReviewedWords(&workspace, true);
    QVERIFY(Binder::getApplyRequest(&workspace).onlyReviewedWords);
    pdf::PDFOCRDocumentState* state = workspace.getState();
    std::set<pdf::PDFInteger> pages;
    for (int i = 0; i < pageCount; ++i)
    {
        pages.insert(i);
    }
    state->setCheckedPages(pages);
    AppToolShellFixture::settle();
    QVERIFY(block->getOnlyReviewedCountLabel()->isHidden());

    // Every finished page: the facts old and the forecast read (synchronously, in the slot of the page)
    connect(workspace.getRun(), &pdf::PDFOCRRun::pageFinished, &workspace, [&workspace]()
    {
        workspace.invalidate();
        workspace.getApplyForecast();
    });
    const qint64 before = workspace.getForecastPageCount();
    QVERIFY(workspace.startRecognition().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!workspace.getRun()->isRunning(), timeout(120000));
    AppToolShellFixture::settle();
    int recognized = 0;
    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFOCRPageResult* result = state->getSession()->getPage(i);
        recognized += result && result->state == pdf::PDFOCRPageState::Done ? 1 : 0;
    }
    QCOMPARE(recognized, pageCount);
    const qint64 decided = workspace.getForecastPageCount() - before;
    QVERIFY2(decided <= 8 * pageCount, qPrintable(QStringLiteral("%1 pages decided for a run of %2 pages").arg(decided).arg(pageCount)));

    // The label at the end: nothing reviewed of the one word of each page (the engine gives the line "recognized line"
    // without words: one text segment, PDFOCRRawLine::words)
    QVERIFY(!block->getOnlyReviewedCountLabel()->isHidden());
    QCOMPARE(block->getOnlyReviewedCountLabel()->text(), QStringLiteral("0 of 40 words are written: the words you have confirmed or corrected."));

    // A word confirmed: its page alone is decided again
    const qint64 afterRun = workspace.getForecastPageCount();
    pdf::PDFOCRSession* session = state->getSession();
    QVERIFY(session->setWordReviewState(5, session->getPage(5)->getWords().front()->id, pdf::PDFOCRReviewState::Confirmed));
    AppToolShellFixture::settle();
    QCOMPARE(block->getOnlyReviewedCountLabel()->text(), QStringLiteral("1 of 40 words are written: the words you have confirmed or corrected."));
    QCOMPARE(workspace.getForecastPageCount(), afterRun + 1);
}

QTEST_MAIN(AppToolOcrSettingsTest)

#include "tst_apptoolocrsettingstest.moc"
