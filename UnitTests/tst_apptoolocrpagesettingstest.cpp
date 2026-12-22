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

// Recognize Text, O4 package PAGESET: the settings of one page and the perspective - the items of the page row menu
// (frame 11), the dialog "Page N settings" with its lists (frames 12, 13), the section "Perspective correction"
// (frames 29, 31), the mode of the four corners with the loupe, "Show the corrected image", the texts for the page
// rows of WIRE and the deletion order. Expected values come from the frames (GUI_overhaul/ocr_tool/navrh.md 122 - 135,
// 173, 180), the contracts of PDFOCRRegionEdits and hand-made pages of 200 x 100 points.

#include "apptoolshellfixture.h"

#include "pdfapplocale.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrperspective.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfconstants.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrregionedits.h"
#include "pdfocrruntime.h"
#include "pdfocrsession.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"

#include <QAction>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

#include <cmath>
#include <functional>
#include <memory>

using namespace pdftest;
using pdf::PDFAppOcrCanvasPart;
using pdf::PDFAppOcrFeature;
using pdf::PDFAppOcrFeatures;
using pdf::PDFAppOcrPageSettingsDialog;
using pdf::PDFAppOcrPageSettingsPart;
using pdf::PDFAppOcrPageSettingsTexts;
using pdf::PDFAppOcrPerspectiveBlock;
using pdf::PDFAppOcrPerspectiveCorners;
using pdf::PDFAppOcrPerspectiveMode;
using pdf::PDFAppOcrPerspectiveTexts;
using pdf::PDFAppOcrPerspectiveTool;
using pdf::PDFDocumentPointer;
using pdf::PDFInteger;
using pdf::PDFOCRPageEditRefusal;
using pdf::PDFOCRPageSettings;
using pdf::PDFOCRQuad;
using pdf::PDFOCRRegionEdits;
using Binder = pdf::PDFAppOcrSettingsBinder;
using Kind = pdf::PDFOCRCanvasImageRequest::Kind;

class AppToolOcrPageSettingsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The page row menu (frame 11)
    void menuItems();
    void menuItemsRefusedInWork();
    void menuUseCommonKeepsPerspective();
    void menuOpensDialog();

    // The dialog (frames 12, 13)
    void dialogShowsCommonSettings();
    void dialogShowsOwnSettings();
    void dialogSaveWritesSettings();
    void dialogCancelWritesNothing();
    void dialogUseCommonClears();
    void dialogSaveRefusalStays();
    void dialogClosedByNewRevision();
    void dialogClosedByWorkOnPage();
    void dialogLayoutShowAll();
    void languagesPanel();
    void languagesPanelAfterAnInstall();

    // The section "Perspective correction" (frames 29, 31)
    void perspectiveSectionExpands();
    void perspectiveSectionFollowsPage();
    void perspectiveCheckBoxClears();
    void perspectiveCheckBoxStartsCorners();
    void perspectiveResetCorners();
    void perspectiveApplyToCheckedPages();
    void perspectiveApplyToManyPages();
    void showCorrectedImage();

    // The mode of the corners (frame 31)
    void cornersDragAndConfirm();
    void cornersEscapeWritesNothing();
    void cornersRefusedShape();
    void cornersKeys();
    void cornersEndWithoutWrite_data();
    void cornersEndWithoutWrite();
    void cornersSwitchWorkingView();
    void cornersRefusedByGuard();
    void cornersLoupe();

    // The texts of WIRE, the deletion order
    void wireTexts();
    void deletionOrder_data();
    void deletionOrder();

private:
    static int timeout(int milliseconds = 30000);

    /// Pages of 200 x 100 points; \p otherSizePages are 300 x 100
    static PDFDocumentPointer createDocument(int pageCount, const std::set<int>& otherSizePages = std::set<int>());

    /// A page of 200 x 100 points with content the renderer draws (a gray stripe y 45 .. 55)
    static PDFDocumentPointer createRenderableDocument(int pageCount);

    /// The workspace on the document (the common languages "ces", "eng" of the test engine), the canvas over it
    /// (800 x 600, shown) with the parts of the package made by the tool contribution
    struct Setup
    {
        QPointer<QWidget> window;
        QPointer<pdf::PDFAppOcrWorkspace> workspace;
        QPointer<PDFAppOcrCanvasPart> canvas;
        QPointer<PDFAppOcrPerspectiveCorners> corners;
    };
    Setup createSetup(AppToolShellFixture& fixture, const PDFDocumentPointer& document);
    static void deleteSetup(AppToolShellFixture& fixture, Setup& setup);

    /// The block of the section slot Image of the package, in the window of the setup
    static PDFAppOcrPerspectiveBlock* createBlock(Setup& setup);

    /// Opens the page row menu of the page; nullptr = no menu
    static QMenu* openMenu(Setup& setup, PDFInteger pageIndex);
    static QAction* findAction(QMenu* menu, const QString& objectName);

    /// Opens the dialog of the page through the part
    static PDFAppOcrPageSettingsDialog* openDialog(Setup& setup, PDFInteger pageIndex);

    /// Chooses the value of a list of the dialog as the user does (the item, then its activation)
    static void choose(pdf::PDFAppOcrChoiceBox* box, int value);

    /// The point of the page on the Original pane in the view
    static QPoint toView(PDFAppOcrCanvasPart* canvas, const QPointF& pagePoint);
    static void sendMouse(QWidget* view, QEvent::Type type, const QPoint& point);

    /// Waits until the canvas has the done image of the Original pane of its page
    static bool waitForOriginalImage(PDFAppOcrCanvasPart* canvas);

    /// The pixels of the color of a token (the fill of the handles: the orange and the red of the theme)
    static int countColor(const QImage& image, pdf::PDFThemeColors::Color color);
    static int countPixels(const QImage& image, const std::function<bool(QRgb)>& predicate);

    QTemporaryDir m_temporaryDirectory;
    std::shared_ptr<pdf::PDFOCRTestEngineFactory> m_testEngine;
};

int AppToolOcrPageSettingsTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void AppToolOcrPageSettingsTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
    m_testEngine = std::make_shared<pdf::PDFOCRTestEngineFactory>();

    // The numbers of the texts are those of the user interface (English, United States), not of the system
    pdf::PDFAppLocale::setUiLocale(pdf::PDFAppLocale::getDefaultUiLocale());
}

void AppToolOcrPageSettingsTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrPageSettingsTest::init()
{
    // A row has only the parts of the package: the tools are registered before the registry is cleared, so the context of
    // the row adds no parts
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
    PDFAppOcrCanvasPart::registerPart();
    PDFAppOcrPageSettingsPart::registerPart();
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ImageSection, true);
}

void AppToolOcrPageSettingsTest::cleanup()
{
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

PDFDocumentPointer AppToolOcrPageSettingsTest::createDocument(int pageCount, const std::set<int>& otherSizePages)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(otherSizePages.count(i) ? QRectF(0, 0, 300, 100) : QRectF(0, 0, 200, 100));
    }
    return PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

PDFDocumentPointer AppToolOcrPageSettingsTest::createRenderableDocument(int pageCount)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 100));
        QByteArray content = QByteArrayLiteral("0.5 g 0 45 200 10 re f");
        pdf::PDFDictionaryBuilder dictionary;
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
        const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(dictionary), std::move(content))));
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Contents");
        factory << contentReference;
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(page, factory.takeObject());
    }
    return PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

AppToolOcrPageSettingsTest::Setup AppToolOcrPageSettingsTest::createSetup(AppToolShellFixture& fixture, const PDFDocumentPointer& document)
{
    Setup setup;
    setup.workspace = new pdf::PDFAppOcrWorkspace(fixture.context.get(), nullptr);
    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(setup.workspace);
    configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
    configuration.languages = QStringList({ QStringLiteral("ces"), QStringLiteral("eng") });
    configuration.layout = pdf::PDFOCRLayout::Automatic;
    configuration.preprocessing.rotation = 0;
    Binder::setConfiguration(setup.workspace, configuration, nullptr);
    setup.workspace->setDocument(document, 1, QString(), pdf::PDFDocumentToolRenderContext());
    setup.workspace->setCurrentPage(0);

    // The canvas in a window of its own, as in the tool (a dialog belongs to the window)
    setup.window = new QWidget(nullptr);
    QVBoxLayout* layout = new QVBoxLayout(setup.window);
    layout->setContentsMargins(0, 0, 0, 0);
    setup.canvas = new PDFAppOcrCanvasPart(setup.workspace, setup.window);
    layout->addWidget(setup.canvas);
    setup.window->resize(800, 600);
    setup.window->show();
    QCoreApplication::processEvents();

    // The tool contribution of the package makes the corners part of the canvas
    pdf::PDFAppOcrToolParts parts;
    parts.workspace = setup.workspace;
    parts.arbiter = setup.workspace->getArbiter();
    parts.canvas = setup.canvas;
    pdf::PDFAppOcrContributions::attachTool(parts);
    setup.corners = PDFAppOcrPerspectiveCorners::get(setup.workspace);
    return setup;
}

void AppToolOcrPageSettingsTest::deleteSetup(AppToolShellFixture& fixture, Setup& setup)
{
    if (setup.canvas)
    {
        fixture.retire(setup.canvas);
    }
    if (setup.workspace)
    {
        fixture.retire(setup.workspace);
    }
    AppToolShellFixture::settle();
    AppToolShellFixture::deleteNow(setup.window.data());
    AppToolShellFixture::deleteNow(setup.workspace.data());
    AppToolShellFixture::settle();
}

PDFAppOcrPerspectiveBlock* AppToolOcrPageSettingsTest::createBlock(Setup& setup)
{
    for (const auto& section : pdf::PDFAppOcrContributions::getSection(pdf::PDFAppOcrSectionSlot::Image))
    {
        if (section->getOrder() == pdf::PDFAppOcrPerspectiveSection::ORDER)
        {
            PDFAppOcrPerspectiveBlock* block = qobject_cast<PDFAppOcrPerspectiveBlock*>(section->createBlock(setup.workspace, setup.window));
            if (block)
            {
                setup.window->layout()->addWidget(block);
                block->show();
            }
            return block;
        }
    }
    return nullptr;
}

QMenu* AppToolOcrPageSettingsTest::openMenu(Setup& setup, PDFInteger pageIndex)
{
    pdf::PDFAppOcrMenuTarget target;
    target.pageIndex = pageIndex;
    return setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::PageRow, target, QPoint(10, 10), setup.window);
}

QAction* AppToolOcrPageSettingsTest::findAction(QMenu* menu, const QString& objectName)
{
    for (QAction* action : menu ? menu->actions() : QList<QAction*>())
    {
        if (action->objectName() == objectName)
        {
            return action;
        }
    }
    return nullptr;
}

PDFAppOcrPageSettingsDialog* AppToolOcrPageSettingsTest::openDialog(Setup& setup, PDFInteger pageIndex)
{
    PDFAppOcrPageSettingsPart* part = PDFAppOcrPageSettingsPart::get(setup.workspace);
    if (!part || !part->openDialog(pageIndex, setup.window).isDone())
    {
        return nullptr;
    }
    QCoreApplication::processEvents();
    return part->getDialog();
}

void AppToolOcrPageSettingsTest::choose(pdf::PDFAppOcrChoiceBox* box, int value)
{
    const int index = box->findValue(value);
    QVERIFY(index >= 0);
    box->setCurrentIndex(index);
    Q_EMIT box->activated(index);
}

QPoint AppToolOcrPageSettingsTest::toView(PDFAppOcrCanvasPart* canvas, const QPointF& pagePoint)
{
    const std::optional<QTransform> pageToView = canvas->getPageToView(Kind::Original);
    return pageToView ? pageToView->map(pagePoint).toPoint() : QPoint();
}

void AppToolOcrPageSettingsTest::sendMouse(QWidget* view, QEvent::Type type, const QPoint& point)
{
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, QPointF(point), view->mapToGlobal(QPointF(point)), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &event);
}

bool AppToolOcrPageSettingsTest::waitForOriginalImage(PDFAppOcrCanvasPart* canvas)
{
    return AppToolShellFixture::waitFor([canvas]()
    {
        const pdf::PDFOCRCanvasImages* images = canvas->getImages(Kind::Original);
        const pdf::PDFOCRCanvasImage& image = images->getImage();
        return !images->isRunning() && image.outcome.isDone() && image.request.pageIndex == canvas->getShownPage() && !image.image.isNull();
    }, timeout());
}

int AppToolOcrPageSettingsTest::countColor(const QImage& image, pdf::PDFThemeColors::Color color)
{
    const QColor expected = pdf::PDFStylePainter::color(color);
    return countPixels(image, [&expected](QRgb rgb)
    {
        return std::abs(qRed(rgb) - expected.red()) <= 8 && std::abs(qGreen(rgb) - expected.green()) <= 8 && std::abs(qBlue(rgb) - expected.blue()) <= 8;
    });
}

int AppToolOcrPageSettingsTest::countPixels(const QImage& image, const std::function<bool(QRgb)>& predicate)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            count += predicate(image.pixel(x, y)) ? 1 : 0;
        }
    }
    return count;
}

// -------------------------------------------------------------------------
// The page row menu (frame 11)
// -------------------------------------------------------------------------

void AppToolOcrPageSettingsTest::menuItems()
{
    // Frame 11: "Page settings…" / "Languages, layout, rotation and blank page", "Use common settings" / "Removes the
    // own settings of this page", before the items of stage O2 (order 50 < 100)
    AppToolShellFixture fixture;
    pdf::PDFAppOcrPageMenu::registerContributions();
    Setup setup = createSetup(fixture, createDocument(3));

    QMenu* menu = openMenu(setup, 1);
    QVERIFY(menu);
    const QList<QAction*> actions = menu->actions();
    QVERIFY(actions.size() >= 3);
    QCOMPARE(actions[0]->objectName(), QStringLiteral("ocrPageSettings"));
    QCOMPARE(actions[0]->text(), QString::fromUtf8("Page settings\xE2\x80\xA6"));
    QCOMPARE(actions[0]->toolTip(), QStringLiteral("Languages, layout, rotation and blank page"));
    QVERIFY(actions[0]->isEnabled());
    QCOMPARE(actions[1]->objectName(), QStringLiteral("ocrPageUseCommonSettings"));
    QCOMPARE(actions[1]->text(), QStringLiteral("Use common settings"));

    // R12b-16: the keys of the item carry no product name
    QVERIFY(actions[0]->property("ocrPageSettingsCommand").isValid());
    QCOMPARE(actions[0]->property("ocrPageSettingsPage").toLongLong(), 1);
    QVERIFY(!actions[0]->property("pdf4qtOcrPageSettingsCommand").isValid());

    // A page without an own setting: "Use common settings" is disabled with its reason
    QVERIFY(!actions[1]->isEnabled());
    QCOMPARE(actions[1]->toolTip(), QStringLiteral("Page 2 has no own settings."));
    QVERIFY(actions[2]->isSeparator());
    setup.workspace->closeMenu();

    // With an own setting it is enabled with the description of the frame
    QVERIFY(PDFOCRRegionEdits(setup.workspace->getState()).setPageExceptionOn(1, true).isDone());
    menu = openMenu(setup, 1);
    QAction* useCommon = findAction(menu, QStringLiteral("ocrPageUseCommonSettings"));
    QVERIFY(useCommon && useCommon->isEnabled());
    QCOMPARE(useCommon->toolTip(), QStringLiteral("Removes the own settings of this page"));
    setup.workspace->closeMenu();

    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::menuItemsRefusedInWork()
{
    // A page in the job: both items are disabled with the reason of getPageSettingsGuard; another page is not
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(3));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(PDFOCRRegionEdits(state).setPageExceptionOn(0, true).isDone());
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));

    QMenu* menu = openMenu(setup, 0);
    const QString reason = PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0);
    for (const QString& name : { QStringLiteral("ocrPageSettings"), QStringLiteral("ocrPageUseCommonSettings") })
    {
        QAction* action = findAction(menu, name);
        QVERIFY(action);
        QVERIFY(!action->isEnabled());
        QCOMPARE(action->toolTip(), reason);
    }
    setup.workspace->closeMenu();

    menu = openMenu(setup, 1);
    QVERIFY(findAction(menu, QStringLiteral("ocrPageSettings"))->isEnabled());
    setup.workspace->closeMenu();

    // The command itself is refused with the same reason (shown, nothing written)
    PDFAppOcrPageSettingsPart* part = PDFAppOcrPageSettingsPart::get(setup.workspace);
    QCOMPARE(part->useCommonSettings(0).reason, reason);
    QCOMPARE(part->getLastMessage(), reason);
    QVERIFY(PDFOCRRegionEdits(state).isPageExceptionOn(0));
    QCOMPARE(part->openDialog(0, setup.window).reason, reason);
    QVERIFY(!part->getDialog());

    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::menuUseCommonKeepsPerspective()
{
    // "Use common settings" -> clearPageSettings: every own value goes, the corners of the perspective stay (contract)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    PDFOCRRegionEdits edits(state);
    PDFOCRPageSettings settings;
    settings.languages = QStringList({ QStringLiteral("deu") });
    settings.rotation = 90;
    QVERIFY(edits.setPageSettings(0, settings).isDone());
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(0, corners).isDone());

    QMenu* menu = openMenu(setup, 0);
    QAction* useCommon = findAction(menu, QStringLiteral("ocrPageUseCommonSettings"));
    QVERIFY(useCommon && useCommon->isEnabled());
    useCommon->trigger();

    // Queued: the menu is read by Qt after the emission
    QVERIFY(edits.isPageExceptionOn(0));
    QTRY_VERIFY_WITH_TIMEOUT(!edits.isPageExceptionOn(0), timeout());
    QCOMPARE(edits.getPageSettings(0), PDFOCRPageSettings());
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(corners));

    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::menuOpensDialog()
{
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(4));

    QMenu* menu = openMenu(setup, 2);
    QAction* item = findAction(menu, QStringLiteral("ocrPageSettings"));
    QVERIFY(item);
    item->trigger();

    // Frame 12: "Page 3 settings", parented to the window of the menu
    PDFAppOcrPageSettingsPart* part = PDFAppOcrPageSettingsPart::get(setup.workspace);
    QTRY_VERIFY_WITH_TIMEOUT(part->getDialog(), timeout());
    PDFAppOcrPageSettingsDialog* dialog = part->getDialog();
    QCOMPARE(part->getDialogPage(), PDFInteger(2));
    QCOMPARE(dialog->getPageIndex(), PDFInteger(2));
    QVERIFY(dialog->isVisible());
    QCOMPARE(dialog->parentWidget(), setup.window.data());
    QCOMPARE(PDFAppOcrPageSettingsTexts::getDialogTitle(2), QStringLiteral("Page 3 settings"));

    dialog->getCancelButton()->click();
    QVERIFY(!part->getDialog());

    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The dialog (frames 12, 13)
// -------------------------------------------------------------------------

void AppToolOcrPageSettingsTest::dialogShowsCommonSettings()
{
    // A page without own values: every list shows its row "Common settings (…)" (frame 13)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 0);
    QVERIFY(dialog);

    // No model list in the test: the names are the codes
    QCOMPARE(dialog->getLanguagesBox()->currentText(), QStringLiteral("Common settings (ces + eng)"));
    QCOMPARE(dialog->getLayoutBox()->currentText(), QStringLiteral("Common settings (Automatic)"));
    QCOMPARE(dialog->getLayoutBox()->getValue(0), PDFAppOcrPageSettingsDialog::COMMON_VALUE);
    QCOMPARE(dialog->getRotationBox()->currentText(), QStringLiteral("Common settings (No rotation)"));
    QVERIFY(!dialog->getBlankCheckBox()->isChecked());
    QCOMPARE(dialog->getBlankCheckBox()->text(), QStringLiteral("Recognize this page even if blank"));
    QCOMPARE(dialog->getSettings(), PDFOCRPageSettings());

    // The buttons of frame 12
    QCOMPARE(dialog->getCancelButton()->text(), QStringLiteral("Cancel"));
    QCOMPARE(dialog->getUseCommonButton()->text(), QStringLiteral("Use Common Settings"));
    QCOMPARE(dialog->getSaveButton()->text(), QStringLiteral("Save Page Settings"));

    // The lists: the common row first, a divider, then the five layouts, a divider and "Show all layouts"; the common
    // row, a divider and the four rotations (frame 13; C-8: a divider is a row without a value)
    QCOMPARE(dialog->getLayoutBox()->count(), 9);
    QCOMPARE(dialog->getLayoutBox()->getChoiceCount(), 7);
    QVERIFY(dialog->getLayoutBox()->isDecorationRow(1));
    QCOMPARE(dialog->getLayoutBox()->itemText(2), QStringLiteral("Automatic"));
    QVERIFY(dialog->getLayoutBox()->isDecorationRow(7));
    QCOMPARE(dialog->getLayoutBox()->itemText(8), QStringLiteral("Show all layouts"));
    QCOMPARE(dialog->getRotationBox()->count(), 6);
    QCOMPARE(dialog->getRotationBox()->getChoiceCount(), 5);
    QVERIFY(dialog->getRotationBox()->isDecorationRow(1));
    QCOMPARE(dialog->getRotationBox()->itemText(3), QString::fromUtf8("90\xC2\xB0 clockwise"));

    dialog->reject();
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogShowsOwnSettings()
{
    // Frame 12: "German + English" (here the codes), "Single column", "90° clockwise"
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRPageSettings settings;
    settings.languages = QStringList({ QStringLiteral("deu"), QStringLiteral("eng") });
    settings.layout = pdf::PDFOCRLayout::SingleColumn;
    settings.rotation = 90;
    settings.recognizeIfBlank = true;
    QVERIFY(PDFOCRRegionEdits(setup.workspace->getState()).setPageSettings(1, settings).isDone());

    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 1);
    QVERIFY(dialog);
    QCOMPARE(dialog->getLanguagesBox()->currentText(), QStringLiteral("deu + eng"));
    QCOMPARE(dialog->getLayoutBox()->currentText(), QStringLiteral("Single column"));
    QCOMPARE(dialog->getRotationBox()->currentText(), QString::fromUtf8("90\xC2\xB0 clockwise"));
    QVERIFY(dialog->getBlankCheckBox()->isChecked());
    QCOMPARE(dialog->getSettings(), settings);

    dialog->reject();
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogSaveWritesSettings()
{
    // Save Page Settings writes what the lists show; the perspective of the page stays (another value of the override)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(0, corners).isDone());

    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 0);
    QVERIFY(dialog);
    choose(dialog->getLayoutBox(), int(pdf::PDFOCRLayout::SingleLine));
    choose(dialog->getRotationBox(), 180);
    dialog->getBlankCheckBox()->setChecked(true);
    dialog->setLanguages(QStringList({ QStringLiteral("eng"), QStringLiteral("ces") }));
    QCOMPARE(dialog->getLanguagesBox()->currentText(), QStringLiteral("eng + ces"));
    QVERIFY(!edits.isPageExceptionOn(0));

    dialog->getSaveButton()->click();
    PDFOCRPageSettings expected;
    expected.languages = QStringList({ QStringLiteral("eng"), QStringLiteral("ces") });
    expected.layout = pdf::PDFOCRLayout::SingleLine;
    expected.rotation = 180;
    expected.recognizeIfBlank = true;
    QCOMPARE(edits.getPageSettings(0), expected);
    QVERIFY(edits.isPageExceptionOn(0));
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(corners));
    QVERIFY(!PDFAppOcrPageSettingsPart::get(setup.workspace)->getDialog());

    // Again: a list back to "Common settings" removes that own value only
    dialog = openDialog(setup, 0);
    choose(dialog->getRotationBox(), PDFAppOcrPageSettingsDialog::COMMON_VALUE);
    dialog->getSaveButton()->click();
    expected.rotation.reset();
    QCOMPARE(edits.getPageSettings(0), expected);

    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogCancelWritesNothing()
{
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    QSignalSpy spy(setup.workspace->getState()->getSession(), &pdf::PDFOCRSession::pageChanged);

    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 0);
    choose(dialog->getRotationBox(), 270);
    dialog->getBlankCheckBox()->setChecked(true);
    dialog->getCancelButton()->click();

    QCOMPARE(edits.getPageSettings(0), PDFOCRPageSettings());
    QCOMPARE(spy.count(), 0);
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogUseCommonClears()
{
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    PDFOCRPageSettings settings;
    settings.layout = pdf::PDFOCRLayout::SparseText;
    settings.recognizeIfBlank = true;
    QVERIFY(edits.setPageSettings(1, settings).isDone());
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(20, 10, 160, 80));
    QVERIFY(edits.setPerspective(1, corners).isDone());

    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 1);
    dialog->getUseCommonButton()->click();
    QVERIFY(!edits.isPageExceptionOn(1));
    QCOMPARE(edits.getPageSettings(1), PDFOCRPageSettings());
    QCOMPARE(edits.getPerspective(1), std::optional<PDFOCRQuad>(corners));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogSaveRefusalStays()
{
    // Settings the contract refuses: the reason is shown in the dialog, the dialog stays, nothing is written
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 0);
    QVERIFY(dialog->getErrorText().isEmpty());

    dialog->setLanguages(QStringList({ QStringLiteral("not a code!") }));
    dialog->getSaveButton()->click();
    QCOMPARE(dialog->getErrorText(), PDFOCRRegionEdits::getInvalidPageSettingsText());
    QVERIFY(dialog->isVisible());
    QCOMPARE(PDFAppOcrPageSettingsPart::get(setup.workspace)->getDialog(), dialog);
    QCOMPARE(edits.getPageSettings(0), PDFOCRPageSettings());

    // A valid value clears the error and is written
    dialog->setLanguages(QStringList({ QStringLiteral("eng") }));
    QVERIFY(dialog->getErrorText().isEmpty());
    dialog->getSaveButton()->click();
    QCOMPARE(edits.getPageSettings(0).languages, std::optional<QStringList>(QStringList({ QStringLiteral("eng") })));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogClosedByNewRevision()
{
    // A new revision closes the dialog without a write; the user sees why
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFAppOcrPageSettingsPart* part = PDFAppOcrPageSettingsPart::get(setup.workspace);
    QPointer<PDFAppOcrPageSettingsDialog> dialog = openDialog(setup, 1);
    QVERIFY(dialog);
    choose(dialog->getRotationBox(), 90);

    QVERIFY(setup.workspace->setDocument(createDocument(2), 2, QString(), pdf::PDFDocumentToolRenderContext()));
    QVERIFY(!part->getDialog());
    QVERIFY(!dialog || !dialog->isVisible());
    QCOMPARE(part->getLastMessage(), QStringLiteral("Page 2 settings were closed without a change: The document has changed."));
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(PDFOCRRegionEdits(setup.workspace->getState()).getPageSettings(1), PDFOCRPageSettings());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogClosedByWorkOnPage()
{
    // Work on another page leaves the dialog open; work on its page closes it without a write, with the reason
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(3));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    PDFAppOcrPageSettingsPart* part = PDFAppOcrPageSettingsPart::get(setup.workspace);
    QPointer<PDFAppOcrPageSettingsDialog> dialog = openDialog(setup, 1);
    choose(dialog->getRotationBox(), 90);

    QVERIFY(state->setPagesInWork(state->getRevision(), { 2 }));
    QCOMPARE(part->getDialog(), dialog.data());

    QVERIFY(state->setPagesInWork(state->getRevision(), { 1, 2 }));
    QVERIFY(!part->getDialog());
    QCOMPARE(part->getLastMessage(), PDFAppOcrPageSettingsTexts::getClosedText(1, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 1)));
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(PDFOCRRegionEdits(state).getPageSettings(1), PDFOCRPageSettings());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::dialogLayoutShowAll()
{
    // Frames 15 / 16: "Show all layouts" gives the twelve with their numbers; the chosen value stays
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 0);
    pdf::PDFAppOcrChoiceBox* layout = dialog->getLayoutBox();
    choose(layout, int(pdf::PDFOCRLayout::SingleBlock));
    QCOMPARE(layout->getChoiceCount(), 7);

    choose(layout, pdf::PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS);
    QCOMPARE(layout->getValue(0), int(pdf::PDFOCRLayout::SingleBlock));
    QTRY_COMPARE_WITH_TIMEOUT(layout->getChoiceCount(), 14, timeout());
    QVERIFY(dialog->isAllLayoutsShown());
    QCOMPARE(layout->itemData(layout->findValue(pdf::PDFAppOcrRecognitionCard::SHOW_ALL_LAYOUTS), Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QCOMPARE(layout->itemData(layout->findValue(int(pdf::PDFOCRLayout::Automatic)), pdf::PDFComponentRoles::SubtitleRole).toString(),
             QString::fromUtf8("3 \xC2\xB7 Finds columns and blocks itself"));
    QCOMPARE(layout->getValue(0), int(pdf::PDFOCRLayout::SingleBlock));

    // A layout of the twelve keeps them; Save writes it
    choose(layout, int(pdf::PDFOCRLayout::RawLine));
    dialog->getSaveButton()->click();
    QCOMPARE(PDFOCRRegionEdits(setup.workspace->getState()).getPageSettings(0).layout, std::optional<pdf::PDFOCRLayout>(pdf::PDFOCRLayout::RawLine));

    // A dialog of a page with a layout of the twelve opens with the twelve
    dialog = openDialog(setup, 0);
    QVERIFY(dialog->isAllLayoutsShown());
    QCOMPARE(dialog->getLayoutBox()->getChoiceCount(), 14);
    QCOMPARE(dialog->getLayoutBox()->currentText(), QStringLiteral("Raw line"));
    dialog->reject();
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::languagesPanel()
{
    // Frame 13, the languages list: the row "Common settings (…)", the checked languages in their order; it changes the
    // languages of the dialog only (Save writes them)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    PDFOCRPageSettings settings;
    settings.languages = QStringList({ QStringLiteral("ces"), QStringLiteral("eng"), QStringLiteral("deu") });
    QVERIFY(edits.setPageSettings(0, settings).isDone());

    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 0);
    dialog->getLanguagesBox()->showPopup();
    pdf::PDFAppOcrPageLanguagesPanel* panel = dialog->getLanguagesPanel();
    QVERIFY(panel);
    QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(), timeout());
    QCOMPARE(panel->getCommonRow()->getTitle(), QStringLiteral("Common settings (ces + eng)"));
    QCOMPARE(panel->getCommonRow()->getDescription(), QStringLiteral("The languages checked in the toolbar"));
    QVERIFY(!panel->getCommonRow()->isChecked());
    QCOMPARE(panel->getRowIds().mid(0, 3), QStringList({ QStringLiteral("ces"), QStringLiteral("eng"), QStringLiteral("deu") }));
    QCOMPARE(panel->getModel()->item(0)->text(), QString::fromUtf8("CHECKED \xC2\xB7 IN ORDER OF IMPORTANCE"));
    QCOMPARE(panel->findRow(QStringLiteral("eng")).data(Qt::CheckStateRole).toInt(), int(Qt::Checked));

    // Alt+Up moves the current checked language
    panel->getList()->setCurrentIndex(panel->findRow(QStringLiteral("deu")));
    QTest::keyClick(panel->getList(), Qt::Key_Up, Qt::AltModifier);
    QCOMPARE(dialog->getLanguages(), std::optional<QStringList>(QStringList({ QStringLiteral("ces"), QStringLiteral("deu"), QStringLiteral("eng") })));
    QCOMPARE(dialog->getLanguagesBox()->currentText(), QStringLiteral("ces + 2 more"));
    QVERIFY(!panel->moveLanguage(QStringLiteral("ces"), -1));

    // A click on a checked row unchecks it, from the event loop
    Q_EMIT panel->getList()->clicked(panel->findRow(QStringLiteral("eng")));
    QCOMPARE(dialog->getLanguages()->size(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(dialog->getLanguages(), std::optional<QStringList>(QStringList({ QStringLiteral("ces"), QStringLiteral("deu") })), timeout());

    // The last language of an own list stays, with the hint
    QVERIFY(panel->toggleLanguage(QStringLiteral("deu")));
    QVERIFY(!panel->toggleLanguage(QStringLiteral("ces")));
    QCOMPARE(dialog->getLanguages(), std::optional<QStringList>(QStringList({ QStringLiteral("ces") })));
    QCOMPARE(panel->getHintLabel()->text(), PDFAppOcrPageSettingsTexts::getLastLanguageText());
    QVERIFY(!panel->getHintLabel()->isHidden());

    // The search
    panel->getSearchField()->setText(QStringLiteral("CE"));
    QCOMPARE(panel->getRowIds(), QStringList({ QStringLiteral("ces") }));
    QVERIFY(panel->getModel()->item(0)->text().startsWith(QString::fromUtf8("MATCHING LANGUAGES \xC2\xB7 1 of ")));
    QTest::keyClick(panel->getSearchField(), Qt::Key_Escape);
    QVERIFY(panel->getSearchField()->text().isEmpty());

    // The row "Common settings": the page has no own languages
    panel->getCommonRow()->click();
    QVERIFY(!dialog->getLanguages());
    QVERIFY(panel->getCommonRow()->isChecked());
    QCOMPARE(dialog->getLanguagesBox()->currentText(), QStringLiteral("Common settings (ces + eng)"));

    // Nothing was written yet; Save writes the common languages (no own list)
    QCOMPARE(edits.getPageSettings(0).languages, settings.languages);
    dialog->getSaveButton()->click();
    QVERIFY(!edits.getPageSettings(0).languages);
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The section "Perspective correction" (frames 29, 31)
// -------------------------------------------------------------------------

void AppToolOcrPageSettingsTest::languagesPanelAfterAnInstall()
{
    // R13b-14 (FX13b): the languages list of the dialog of a page follows the model list of the runtime - a model
    // installed while the list is open (an import of a model file of the test: no network, a validator of the test) is
    // listed after modelsRefreshed. The model folders are folders of the fixture. A build without the Tesseract adapter
    // gets a stand-in engine "tesseract" whose models the manager has (the list of a page needs one).
    class ManagedTesseractStandIn : public pdf::PDFOCRTestEngineFactory
    {
    public:
        virtual QString getIdentifier() const override { return QStringLiteral("tesseract"); }
        virtual bool usesManagedModels() const override { return true; }
    };
    const bool isStandIn = !pdf::PDFOCREngineRegistry::getInstance()->getFactory(QStringLiteral("tesseract"));
    if (isStandIn)
    {
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(std::make_shared<ManagedTesseractStandIn>());
    }
    auto restoreEngine = qScopeGuard([isStandIn]()
    {
        if (isStandIn)
        {
            pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QStringLiteral("tesseract"));
        }
    });
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    pdf::PDFOCRRuntime* runtime = setup.workspace->getRuntime();
    QVERIFY(runtime);
    const QString userDirectory = fixture.path(QStringLiteral("ocr-user"));
    const QString builtInDirectory = fixture.path(QStringLiteral("ocr-built-in"));
    auto writeFile = [](const QString& fileName, int size)
    {
        QFile file(fileName);
        return QDir().mkpath(QFileInfo(fileName).absolutePath()) && file.open(QFile::WriteOnly | QFile::Truncate) && file.write(QByteArray(size, 'm')) == size;
    };
    QVERIFY(writeFile(builtInDirectory + QStringLiteral("/tesseract/fast/tessdata/ces.traineddata"), 400));
    QCOMPARE(runtime->setModelDirectories(userDirectory, builtInDirectory), pdf::PDFOCRRuntimeRefusal::None);
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); }));
    pdf::PDFOCRModelManager* manager = const_cast<pdf::PDFOCRModelManager*>(runtime->getModelManager());
    manager->setModelValidator([](const QString&, const QString&, const QString&) { return pdf::PDFOCRError::none(); });

    pdf::PDFOCRConfiguration configuration = Binder::getConfiguration(setup.workspace);
    configuration.engineId = QStringLiteral("tesseract");
    configuration.profile = pdf::PDFOCRModelProfile::Fast;
    configuration.languages = QStringList({ QStringLiteral("ces") });
    QVERIFY(Binder::setConfiguration(setup.workspace, configuration, nullptr));

    PDFAppOcrPageSettingsDialog* dialog = openDialog(setup, 0);
    QVERIFY(dialog);
    dialog->getLanguagesBox()->showPopup();
    QPointer<pdf::PDFAppOcrPageLanguagesPanel> panel = dialog->getLanguagesPanel();
    QVERIFY(panel);
    QVERIFY(AppToolShellFixture::waitFor([&panel]() { return panel && panel->isVisible(); }));
    auto hasImported = [&panel]()
    {
        for (const QString& id : panel ? panel->getRowIds() : QStringList())
        {
            if (id.startsWith(QStringLiteral("deu@")))
            {
                return true;
            }
        }
        return false;
    };
    QVERIFY(panel->getRowIds().contains(QStringLiteral("ces")));
    QVERIFY(!hasImported());

    const QString importFile = fixture.path(QStringLiteral("import/deu.traineddata"));
    QVERIFY(writeFile(importFile, 700));
    QCOMPARE(runtime->importModel(importFile, QStringLiteral("tesseract"), pdf::PDFOCRModelProfile::Fast), pdf::PDFOCRRuntimeRefusal::None);
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return !runtime->isModelWorkRunning(); }));
    QVERIFY(AppToolShellFixture::waitFor(hasImported));
    QVERIFY(panel->getRowIds().contains(QStringLiteral("ces")));

    dialog->reject();
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::perspectiveSectionExpands()
{
    // Frame 29: collapsed with "Photographed pages: drag the corners of the document"; frame 31: expanded, "Photographed pages"
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    QVERIFY(block);
    QCOMPARE(block->getExpandButton()->text(), QStringLiteral("Perspective correction"));
    QCOMPARE(block->getHintLabel()->text(), QStringLiteral("Photographed pages: drag the corners of the document"));
    QVERIFY(block->getContent()->isHidden());

    block->getExpandButton()->click();
    QCOMPARE(block->getHintLabel()->text(), QStringLiteral("Photographed pages"));
    QVERIFY(!block->getContent()->isHidden());
    QCOMPARE(block->getCorrectCheckBox()->text(), QStringLiteral("Correct the perspective of this page"));
    QCOMPARE(block->getSetCornersButton()->text(), QStringLiteral("Set Corners"));
    QCOMPARE(block->getResetCornersButton()->text(), QStringLiteral("Reset Corners"));
    QCOMPARE(block->getApplyButton()->text(), QStringLiteral("Apply to Checked Pages"));
    QCOMPARE(block->getShowCorrectedCheckBox()->text(), QStringLiteral("Show the corrected image"));
    QCOMPARE(block->getResultLabel()->text(), QStringLiteral("Deskew is not applied to corrected pages."));

    // A panel built again keeps the expanded section
    PDFAppOcrPerspectiveBlock* second = createBlock(setup);
    QVERIFY(second->getExpandButton()->isChecked());
    QVERIFY(!second->getContent()->isHidden());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::perspectiveSectionFollowsPage()
{
    // Everything follows the current page; a disabled control has the reason as its tooltip and accessible description
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(3));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(PDFOCRRegionEdits(state).setPerspective(0, PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80))).isDone());
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    block->getExpandButton()->click();

    QVERIFY(block->getCorrectCheckBox()->isChecked());
    QVERIFY(block->getSetCornersButton()->isEnabled());
    QVERIFY(block->getResetCornersButton()->isEnabled());
    QVERIFY(block->getApplyButton()->isEnabled());
    QVERIFY(block->getShowCorrectedCheckBox()->isEnabled());

    // Page 2 has no corners
    setup.workspace->setCurrentPage(1);
    const QString noCorners = PDFOCRRegionEdits::getNoPerspectiveText();
    QVERIFY(!block->getCorrectCheckBox()->isChecked());
    QVERIFY(block->getCorrectCheckBox()->isEnabled());
    QVERIFY(block->getSetCornersButton()->isEnabled());
    for (QWidget* control : { static_cast<QWidget*>(block->getResetCornersButton()), static_cast<QWidget*>(block->getApplyButton()), static_cast<QWidget*>(block->getShowCorrectedCheckBox()) })
    {
        QVERIFY(!control->isEnabled());
        QCOMPARE(control->toolTip(), noCorners);
        QCOMPARE(control->accessibleDescription(), noCorners);
    }

    // The page in the job: everything is disabled with the reason of the guard
    QVERIFY(state->setPagesInWork(state->getRevision(), { 1 }));
    const QString inWork = PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 1);
    for (QWidget* control : { static_cast<QWidget*>(block->getCorrectCheckBox()), static_cast<QWidget*>(block->getSetCornersButton()),
                              static_cast<QWidget*>(block->getResetCornersButton()), static_cast<QWidget*>(block->getApplyButton()),
                              static_cast<QWidget*>(block->getShowCorrectedCheckBox()) })
    {
        QVERIFY(!control->isEnabled());
        QCOMPARE(control->toolTip(), inWork);
        QCOMPARE(control->accessibleDescription(), inWork);
    }

    // A write on the current page from elsewhere is followed (the session's pageChanged of the current page)
    QVERIFY(state->setPagesInWork(state->getRevision(), { }));
    QVERIFY(PDFOCRRegionEdits(state).setPerspective(1, PDFOCRQuad::fromRect(QRectF(20, 10, 160, 80))).isDone());
    QVERIFY(block->getCorrectCheckBox()->isChecked());
    QVERIFY(block->getApplyButton()->isEnabled());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::perspectiveCheckBoxClears()
{
    // Off -> clearPerspective; the other values of the override stay
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    PDFOCRPageSettings settings;
    settings.rotation = 270;
    QVERIFY(edits.setPageSettings(0, settings).isDone());
    QVERIFY(edits.setPerspective(0, PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80))).isDone());
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    block->getExpandButton()->click();

    block->getCorrectCheckBox()->click();
    QVERIFY(!edits.getPerspective(0));
    QCOMPARE(edits.getPageSettings(0), settings);
    QVERIFY(!block->getCorrectCheckBox()->isChecked());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::perspectiveCheckBoxStartsCorners()
{
    // On without corners: Set Corners starts (the corners of the whole page); Escape ends it, nothing written
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    block->getExpandButton()->click();

    block->getCorrectCheckBox()->click();
    QVERIFY(setup.corners->isActive(0));
    QCOMPARE(setup.workspace->getArbiter()->getActiveMode(), static_cast<pdf::PDFAppOcrCanvasMode*>(setup.corners->getMode()));
    QCOMPARE(setup.corners->getMode()->getCorners(), PDFOCRQuad::fromRect(QRectF(0, 0, 200, 100)));
    QVERIFY(block->getCorrectCheckBox()->isChecked());
    QVERIFY(block->getResetCornersButton()->isEnabled());
    QVERIFY(!edits.getPerspective(0));

    QVERIFY(setup.workspace->getArbiter()->handleEscape());
    QVERIFY(!setup.corners->isActive());
    QVERIFY(!block->getCorrectCheckBox()->isChecked());
    QVERIFY(!edits.getPerspective(0));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::perspectiveResetCorners()
{
    // Reset Corners: in the mode the corners of the whole page (written by Enter), else the page has no correction
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(0, corners).isDone());
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    block->getExpandButton()->click();

    block->getSetCornersButton()->click();
    QVERIFY(setup.corners->isActive(0));
    QCOMPARE(setup.corners->getMode()->getCorners(), corners);
    block->getResetCornersButton()->click();
    QCOMPARE(setup.corners->getMode()->getCorners(), PDFOCRQuad::fromRect(QRectF(0, 0, 200, 100)));
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(corners));
    QVERIFY(setup.corners->getMode()->confirm());
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(PDFOCRQuad::fromRect(QRectF(0, 0, 200, 100))));
    QVERIFY(!setup.corners->isActive());

    block->getResetCornersButton()->click();
    QVERIFY(!edits.getPerspective(0));
    QVERIFY(!block->getResetCornersButton()->isEnabled());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::perspectiveApplyToCheckedPages()
{
    // Frame 31: "Used for 2 pages, 2 of a different size skipped." - pages 2, 3 get the corners, 4, 5 have another size,
    // page 6 is in the job, page 7 is not checked
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(7, { 3, 4 }));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    PDFOCRRegionEdits edits(state);
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(0, corners).isDone());
    state->setCheckedPages({ 0, 1, 2, 3, 4, 5 });
    QVERIFY(state->setPagesInWork(state->getRevision(), { 5 }));
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    block->getExpandButton()->click();

    block->getApplyButton()->click();
    QCOMPARE(edits.getPerspective(1), std::optional<PDFOCRQuad>(corners));
    QCOMPARE(edits.getPerspective(2), std::optional<PDFOCRQuad>(corners));
    QVERIFY(!edits.getPerspective(3));
    QVERIFY(!edits.getPerspective(4));
    QVERIFY(!edits.getPerspective(5));
    QVERIFY(!edits.getPerspective(6));
    QCOMPARE(block->getResultLabel()->text(), QStringLiteral("Used for 2 pages, 2 of a different size skipped, 1 being recognized left as they are. Deskew is not applied to corrected pages."));

    // The sentence belongs to its page: another page shows the fixed sentence only
    setup.workspace->setCurrentPage(1);
    QCOMPARE(block->getResultLabel()->text(), QStringLiteral("Deskew is not applied to corrected pages."));
    setup.workspace->setCurrentPage(0);
    QVERIFY(block->getResultLabel()->text().startsWith(QStringLiteral("Used for 2 pages")));

    // The frame's own numbers
    pdf::PDFOCRPerspectiveCopy copy;
    copy.outcome = pdf::PDFOCRPartOutcome::done();
    copy.changedPages = 12;
    copy.differentPages = 2;
    QCOMPARE(PDFAppOcrPerspectiveTexts::getCopyText(copy), QStringLiteral("Used for 12 pages, 2 of a different size skipped."));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::perspectiveApplyToManyPages()
{
    // 2 000 pages: "Apply to Checked Pages" is one call over the checked pages
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2000));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    PDFOCRRegionEdits edits(state);
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(0, corners).isDone());
    std::set<PDFInteger> checked;
    for (PDFInteger page = 0; page < 2000; ++page)
    {
        checked.insert(checked.end(), page);
    }
    state->setCheckedPages(checked);
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    block->getExpandButton()->click();

    QSignalSpy spy(state->getSession(), &pdf::PDFOCRSession::pageChanged);
    block->getApplyButton()->click();
    QCOMPARE(spy.count(), 1999);
    QCOMPARE(edits.getPerspective(1999), std::optional<PDFOCRQuad>(corners));
    QCOMPARE(block->getResultLabel()->text(), QStringLiteral("Used for 1,999 pages. Deskew is not applied to corrected pages."));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::showCorrectedImage()
{
    // "Show the corrected image": the view Working of the View menu (the working image has the corners), off gives the
    // view before back; the mode of the corners ends first
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    QVERIFY(PDFOCRRegionEdits(setup.workspace->getState()).setPerspective(0, PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80))).isDone());
    pdf::PDFAppOcrViewOptions* options = pdf::PDFAppOcrViewOptions::get(setup.workspace);
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::Original);
    PDFAppOcrPerspectiveBlock* block = createBlock(setup);
    block->getExpandButton()->click();

    block->getSetCornersButton()->click();
    QVERIFY(setup.corners->isActive());
    block->getShowCorrectedCheckBox()->click();
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::Working);
    QVERIFY(!setup.corners->isActive());
    QVERIFY(block->getShowCorrectedCheckBox()->isChecked());
    QCOMPARE(setup.canvas->getShownKinds(), std::vector<Kind>({ Kind::Working }));

    block->getShowCorrectedCheckBox()->click();
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::Original);
    QVERIFY(!block->getShowCorrectedCheckBox()->isChecked());

    // The View menu is the same value
    options->setView(pdf::PDFAppOcrPageView::Working);
    QVERIFY(block->getShowCorrectedCheckBox()->isChecked());

    // R12b-11: a page without corners never shows the box checked (the view Working is not its corrected image)
    setup.workspace->setCurrentPage(1);
    AppToolShellFixture::settle();
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::Working);
    QVERIFY(!block->getShowCorrectedCheckBox()->isChecked());
    QVERIFY(!block->getShowCorrectedCheckBox()->isEnabled());
    setup.workspace->setCurrentPage(0);
    AppToolShellFixture::settle();

    // R12b-11: the view before is forgotten when the view is changed by hand - unchecking gives Side by side, not the
    // stale Original
    options->setView(pdf::PDFAppOcrPageView::Original);
    block->getShowCorrectedCheckBox()->click();
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::Working);
    pdf::PDFAppOcrPerspectiveTool* tool = pdf::PDFAppOcrPerspectiveTool::get(setup.workspace);
    QCOMPARE(tool->getViewBeforeCorrected(), std::optional<pdf::PDFAppOcrPageView>(pdf::PDFAppOcrPageView::Original));
    options->setView(pdf::PDFAppOcrPageView::SideBySide);
    QVERIFY(!tool->getViewBeforeCorrected());
    options->setView(pdf::PDFAppOcrPageView::Working);
    block->getShowCorrectedCheckBox()->click();
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::SideBySide);

    // ... and when Set Corners switches Working to Side by side
    options->setView(pdf::PDFAppOcrPageView::Original);
    block->getShowCorrectedCheckBox()->click();
    QVERIFY(tool->getViewBeforeCorrected());
    block->getSetCornersButton()->click();
    QVERIFY(setup.corners->isActive());
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::SideBySide);
    QVERIFY(!tool->getViewBeforeCorrected());
    setup.corners->endCorners();
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The mode of the corners (frame 31)
// -------------------------------------------------------------------------

void AppToolOcrPageSettingsTest::cornersDragAndConfirm()
{
    // A drag of a handle moves one corner (no write); Enter writes the corners once and ends the mode
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    QVERIFY(setup.corners->startCorners(0).isDone());
    PDFAppOcrPerspectiveMode* mode = setup.corners->getMode();
    QCOMPARE(mode->getHint(), QString::fromUtf8("Perspective: drag the four corners of the document in the original view \xC2\xB7 Enter confirms \xC2\xB7 Esc cancels"));
    QCOMPARE(mode->getHelpText(), QStringLiteral("Drag the corners of the document. Enter confirms, Escape cancels."));
    QCOMPARE(setup.workspace->getArbiter()->getEscapeHint(), mode->getHint());

    QWidget* view = setup.canvas->getCanvasView();
    const qreal scale = setup.canvas->getPageToView(Kind::Original)->m11();
    QSignalSpy spy(setup.workspace->getState()->getSession(), &pdf::PDFOCRSession::pageChanged);

    // The corner 2 of PDFOCRQuad::fromRect (200, 100) to (180, 90)
    sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QPointF(200, 100)));
    QCOMPARE(mode->getDraggedCorner(), 2);
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(190, 95)));
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(180, 90)));
    sendMouse(view, QEvent::MouseButtonRelease, toView(setup.canvas, QPointF(180, 90)));
    QCOMPARE(mode->getDraggedCorner(), -1);
    const QPointF corner = mode->getCorners().points[2];
    QVERIFY(std::abs(corner.x() - 180.0) <= 1.0 / scale);
    QVERIFY(std::abs(corner.y() - 90.0) <= 1.0 / scale);
    QCOMPARE(mode->getCorners().points[0], QPointF(0, 0));
    QVERIFY(mode->getValidation().isDone());
    QCOMPARE(spy.count(), 0);
    QVERIFY(!edits.getPerspective(0));

    // A drag beyond the page holds the corner on the page
    sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QPointF(0, 0)));
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(-30, -20)));
    sendMouse(view, QEvent::MouseButtonRelease, toView(setup.canvas, QPointF(-30, -20)));
    QCOMPARE(mode->getCorners().points[0], QPointF(0, 0));

    QTest::keyClick(view, Qt::Key_Return);
    QCOMPARE(spy.count(), 1);
    QVERIFY(edits.getPerspective(0));
    QCOMPARE(*edits.getPerspective(0), mode->getCorners());
    QVERIFY(!setup.corners->isActive());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::cornersEscapeWritesNothing()
{
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    const PDFOCRQuad corners = PDFOCRQuad::fromRect(QRectF(10, 10, 180, 80));
    QVERIFY(edits.setPerspective(0, corners).isDone());
    QVERIFY(setup.corners->startCorners(0).isDone());
    QCOMPARE(setup.corners->getMode()->getCorners(), corners);

    QWidget* view = setup.canvas->getCanvasView();
    sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QPointF(190, 90)));
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(150, 70)));
    sendMouse(view, QEvent::MouseButtonRelease, toView(setup.canvas, QPointF(150, 70)));
    QVERIFY(!(setup.corners->getMode()->getCorners() == corners));

    QVERIFY(setup.workspace->getArbiter()->handleEscape());
    QVERIFY(!setup.corners->isActive());
    QCOMPARE(edits.getPerspective(0), std::optional<PDFOCRQuad>(corners));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::cornersRefusedShape()
{
    // A shape the rule refuses is drawn red and dashed and cannot be confirmed (the reason is shown, the mode stays)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    PDFOCRRegionEdits edits(setup.workspace->getState());
    QVERIFY(setup.corners->startCorners(0).isDone());
    PDFAppOcrPerspectiveMode* mode = setup.corners->getMode();
    QWidget* view = setup.canvas->getCanvasView();

    const QImage valid = view->grab().toImage();
    QVERIFY(countColor(valid, pdf::PDFThemeColors::AccentAmberIcon) > 0);
    QCOMPARE(countColor(valid, pdf::PDFThemeColors::AccentRedIcon), 0);

    // The corner 0 (0, 0) next to the corner 2 (200, 100): no convex quadrilateral
    sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QPointF(0, 0)));
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(195, 95)));
    sendMouse(view, QEvent::MouseButtonRelease, toView(setup.canvas, QPointF(195, 95)));
    QVERIFY(!mode->getValidation().isDone());
    const QImage refused = view->grab().toImage();
    QVERIFY(countColor(refused, pdf::PDFThemeColors::AccentRedIcon) > 0);
    QCOMPARE(countColor(refused, pdf::PDFThemeColors::AccentAmberIcon), 0);

    QSignalSpy spy(setup.workspace->getState()->getSession(), &pdf::PDFOCRSession::pageChanged);
    QTest::keyClick(view, Qt::Key_Return);
    QCOMPARE(spy.count(), 0);
    QVERIFY(!edits.getPerspective(0));
    QVERIFY(setup.corners->isActive());
    QCOMPARE(setup.corners->getLastMessage(), PDFAppOcrPerspectiveTexts::getNotUsedText(mode->getValidation().reason));
    QVERIFY(setup.corners->getLastMessage().startsWith(QStringLiteral("The corners are not used: ")));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::cornersKeys()
{
    // Tab / Shift+Tab go from handle to handle (the focus stays in the view); the arrows move the focused corner by a
    // pixel of the view (Shift: ten)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    QVERIFY(setup.corners->startCorners(0).isDone());
    PDFAppOcrPerspectiveMode* mode = setup.corners->getMode();
    QWidget* view = setup.canvas->getCanvasView();
    const QTransform pageToView = *setup.canvas->getPageToView(Kind::Original);
    QCOMPARE(mode->getFocusedCorner(), 0);

    QTest::keyClick(view, Qt::Key_Tab);
    QCOMPARE(mode->getFocusedCorner(), 1);
    QTest::keyClick(view, Qt::Key_Tab);
    QTest::keyClick(view, Qt::Key_Tab);
    QTest::keyClick(view, Qt::Key_Tab);
    QCOMPARE(mode->getFocusedCorner(), 0);
    QTest::keyClick(view, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(mode->getFocusedCorner(), 3);

    // The corner 3 of fromRect is (0, 100): the arrows move it in the view, held on the page
    const QPointF start = pageToView.map(mode->getCorners().points[3]);
    QTest::keyClick(view, Qt::Key_Right);
    QTest::keyClick(view, Qt::Key_Down, Qt::ShiftModifier);
    const QPointF moved = pageToView.map(mode->getCorners().points[3]);
    QVERIFY(std::abs(moved.x() - (start.x() + 1.0)) < 1.0e-6);
    QVERIFY(std::abs(moved.y() - (start.y() + 10.0)) < 1.0e-6);

    // The other corners stayed; Enter writes
    QCOMPARE(mode->getCorners().points[0], QPointF(0, 0));
    QTest::keyClick(view, Qt::Key_Enter);
    QVERIFY(!setup.corners->isActive());
    const std::optional<PDFOCRQuad> written = PDFOCRRegionEdits(setup.workspace->getState()).getPerspective(0);
    QVERIFY(written);
    QVERIFY(std::abs(pageToView.map(written->points[3]).x() - (start.x() + 1.0)) < 1.0e-6);
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::cornersEndWithoutWrite_data()
{
    QTest::addColumn<QString>("cause");
    QTest::newRow("page change") << QStringLiteral("page");
    QTest::newRow("new revision") << QStringLiteral("revision");
    QTest::newRow("start of work") << QStringLiteral("work");
    QTest::newRow("retire of the canvas") << QStringLiteral("retire");
}

void AppToolOcrPageSettingsTest::cornersEndWithoutWrite()
{
    // In the middle of a drag: the mode ends and writes nothing
    QFETCH(QString, cause);
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(setup.corners->startCorners(0).isDone());
    QWidget* view = setup.canvas->getCanvasView();
    sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QPointF(200, 100)));
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(150, 80)));
    QCOMPARE(setup.corners->getMode()->getDraggedCorner(), 2);
    QSignalSpy spy(state->getSession(), &pdf::PDFOCRSession::pageChanged);

    if (cause == QStringLiteral("page"))
    {
        setup.workspace->setCurrentPage(1);
    }
    else if (cause == QStringLiteral("revision"))
    {
        QVERIFY(setup.workspace->setDocument(createDocument(2), 2, QString(), pdf::PDFDocumentToolRenderContext()));
    }
    else if (cause == QStringLiteral("work"))
    {
        QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));
        QCOMPARE(setup.corners->getLastMessage(), PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    }
    else
    {
        QVERIFY(fixture.retire(setup.canvas));
    }

    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());
    QCOMPARE(spy.count(), 0);
    QVERIFY(!PDFOCRRegionEdits(setup.workspace->getState()).getPerspective(0));
    if (setup.corners)
    {
        QCOMPARE(setup.corners->getMode()->getDraggedCorner(), -1);
    }
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::cornersSwitchWorkingView()
{
    // A view without the Original pane is switched to Side by side: the corners are dragged on the original
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    pdf::PDFAppOcrViewOptions* options = pdf::PDFAppOcrViewOptions::get(setup.workspace);
    options->setView(pdf::PDFAppOcrPageView::Working);
    QVERIFY(setup.corners->startCorners(0).isDone());
    QCOMPARE(options->getView(), pdf::PDFAppOcrPageView::SideBySide);
    QVERIFY(setup.corners->isActive(0));

    // A press on the working pane (its top trailing corner) is taken and moves nothing
    const QRectF workingPane = setup.canvas->getPaneRect(Kind::Working);
    QVERIFY(!workingPane.isEmpty());
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint workingCorner = (workingPane.topRight() + QPointF(-1, 1)).toPoint();
    sendMouse(view, QEvent::MouseButtonPress, workingCorner);
    QCOMPARE(setup.corners->getMode()->getDraggedCorner(), -1);
    sendMouse(view, QEvent::MouseButtonRelease, workingCorner);
    QCOMPARE(setup.corners->getMode()->getCorners(), PDFOCRQuad::fromRect(QRectF(0, 0, 200, 100)));

    // The mode of another page: the page becomes the current page
    setup.corners->endCorners();
    QVERIFY(setup.corners->startCorners(1).isDone());
    QCOMPARE(setup.workspace->getCurrentPage(), PDFInteger(1));
    QCOMPARE(setup.canvas->getShownPage(), PDFInteger(1));
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::cornersRefusedByGuard()
{
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));
    const pdf::PDFOCRPartOutcome outcome = setup.corners->startCorners(0);
    QCOMPARE(outcome.reason, PDFOCRRegionEdits::getRefusalText(PDFOCRPageEditRefusal::InWork, 0));
    QCOMPARE(setup.corners->getLastMessage(), outcome.reason);
    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());
    deleteSetup(fixture, setup);
}

void AppToolOcrPageSettingsTest::cornersLoupe()
{
    // The loupe at the dragged corner: the pixels of the image of the Original pane around the corner, magnified
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createRenderableDocument(1));
    QVERIFY(waitForOriginalImage(setup.canvas));
    QVERIFY(setup.corners->startCorners(0).isDone());
    PDFAppOcrPerspectiveMode* mode = setup.corners->getMode();
    QVERIFY(!mode->getLoupe().isShown);

    QWidget* view = setup.canvas->getCanvasView();
    sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QPointF(200, 100)));
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(150, 50)));
    const PDFAppOcrPerspectiveMode::Loupe loupe = mode->getLoupe();
    QVERIFY(loupe.isShown);

    const pdf::PDFOCRCanvasImage& image = setup.canvas->getImages(Kind::Original)->getImage();
    const QTransform pageToView = *setup.canvas->getPageToView(Kind::Original);
    const QPointF corner = mode->getCorners().points[2];
    const QPointF imageCorner = image.pageToImage.map(corner);
    QVERIFY(std::abs(loupe.sourceRect.center().x() - imageCorner.x()) < 1.0e-6);
    QVERIFY(std::abs(loupe.sourceRect.center().y() - imageCorner.y()) < 1.0e-6);
    QCOMPARE(loupe.viewRect.size(), QSizeF(PDFAppOcrPerspectiveMode::LOUPE_SIZE, PDFAppOcrPerspectiveMode::LOUPE_SIZE));

    // The source is LOUPE_SIZE / LOUPE_MAGNIFICATION pixels of the view, in the pixels of the image
    const qreal imagePerView = std::sqrt(std::abs(image.pageToImage.determinant())) / std::sqrt(std::abs(pageToView.determinant()));
    QVERIFY(std::abs(loupe.sourceRect.width() - PDFAppOcrPerspectiveMode::LOUPE_SIZE / PDFAppOcrPerspectiveMode::LOUPE_MAGNIFICATION * imagePerView) < 1.0e-6);
    QVERIFY(std::abs(QLineF(loupe.viewRect.center(), loupe.viewCorner).length() - PDFAppOcrPerspectiveMode::LOUPE_DISTANCE) < 1.0e-6);
    QCOMPARE(loupe.viewCorner, pageToView.map(corner));

    // The release ends the loupe
    sendMouse(view, QEvent::MouseButtonRelease, toView(setup.canvas, QPointF(150, 50)));
    QVERIFY(!mode->getLoupe().isShown);
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The texts of WIRE, the deletion order
// -------------------------------------------------------------------------

void AppToolOcrPageSettingsTest::wireTexts()
{
    // Frame 11: tag "German + English · 90°", status "Page 10: own settings German + English, rotation 90°"
    PDFOCRPageSettings settings;
    settings.languages = QStringList({ QStringLiteral("deu"), QStringLiteral("eng") });
    settings.rotation = 90;
    const QStringList names({ QStringLiteral("German"), QStringLiteral("English") });
    QCOMPARE(PDFAppOcrPageSettingsTexts::getTagText(names, settings), QString::fromUtf8("German + English \xC2\xB7 90\xC2\xB0"));
    QCOMPARE(PDFAppOcrPageSettingsTexts::getDetailText(names, settings), QString::fromUtf8("own settings German + English, rotation 90\xC2\xB0"));
    QCOMPARE(PDFAppOcrPageSettingsTexts::getStatusText(9, names, settings), QString::fromUtf8("Page 10: own settings German + English, rotation 90\xC2\xB0"));

    // No own value: no tag, no detail
    QVERIFY(PDFAppOcrPageSettingsTexts::getTagText(QStringList(), PDFOCRPageSettings()).isEmpty());
    QVERIFY(PDFAppOcrPageSettingsTexts::getStatusText(0, QStringList(), PDFOCRPageSettings()).isEmpty());

    // Frame 31: the tag of a page with corners
    QCOMPARE(PDFAppOcrPerspectiveTexts::getTagText(), QStringLiteral("Perspective corrected"));
    QCOMPARE(PDFAppOcrPageSettingsTexts::getLayoutTitle(pdf::PDFOCRLayout::SingleColumn), QStringLiteral("Single column"));
    QCOMPARE(PDFAppOcrPageSettingsTexts::getRotationTitle(270), QString::fromUtf8("90\xC2\xB0 counterclockwise"));
}

void AppToolOcrPageSettingsTest::deletionOrder_data()
{
    QTest::addColumn<QString>("open");
    QTest::addColumn<bool>("isCanvasFirst");
    for (const QString& open : { QStringLiteral("dialog"), QStringLiteral("languages"), QStringLiteral("layout list"), QStringLiteral("corner drag") })
    {
        QTest::newRow(qPrintable(open + QStringLiteral(", workspace first"))) << open << false;
        QTest::newRow(qPrintable(open + QStringLiteral(", canvas first"))) << open << true;
    }
}

void AppToolOcrPageSettingsTest::deletionOrder()
{
    // The tool retired with the dialog open, with one of its lists open, in the middle of a corner drag: nothing is
    // written, nothing is left
    QFETCH(QString, open);
    QFETCH(bool, isCanvasFirst);
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    QPointer<pdf::PDFOCRSession> session = setup.workspace->getState()->getSession();
    QSignalSpy spy(session.data(), &pdf::PDFOCRSession::pageChanged);
    QPointer<PDFAppOcrPageSettingsDialog> dialog;
    QPointer<QWidget> list;
    if (open == QStringLiteral("corner drag"))
    {
        QVERIFY(setup.corners->startCorners(0).isDone());
        QWidget* view = setup.canvas->getCanvasView();
        sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QPointF(200, 100)));
        sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QPointF(150, 80)));
    }
    else
    {
        dialog = openDialog(setup, 0);
        QVERIFY(dialog);
        choose(dialog->getRotationBox(), 90);
        if (open == QStringLiteral("languages"))
        {
            dialog->getLanguagesBox()->showPopup();
            list = dialog->getLanguagesPanel();
        }
        else if (open == QStringLiteral("layout list"))
        {
            dialog->getLayoutBox()->showPopup();
            list = dialog->getLayoutBox()->view();
        }
        if (list)
        {
            QTRY_VERIFY_WITH_TIMEOUT(list->isVisible(), timeout());
        }
    }

    QPointer<PDFAppOcrPerspectiveCorners> corners = setup.corners;
    if (isCanvasFirst)
    {
        QVERIFY(fixture.retire(setup.canvas));
        AppToolShellFixture::settle();
    }
    setup.workspace->shutDown();
    QVERIFY(fixture.retire(setup.workspace));
    AppToolShellFixture::settle();

    QVERIFY(!dialog);
    QVERIFY(!list);
    QCOMPARE(spy.count(), 0);
    if (isCanvasFirst)
    {
        QVERIFY(!corners);
    }
    deleteSetup(fixture, setup);
}

QTEST_MAIN(AppToolOcrPageSettingsTest)
#include "tst_apptoolocrpagesettingstest.moc"
