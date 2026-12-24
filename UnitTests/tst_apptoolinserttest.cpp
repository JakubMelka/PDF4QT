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

// Insert Pages and Add Image as Page in the application (package C of step 3a of phase 2, plan
// 8): the frames 388:15487 ... 388:20121, the strip of the position, the drop at the place, the
// password of a source, Replace. The expected values are the numbers and the texts of the frames
// and of the plan (2.4, 2.5, K23, K35, K36, K53, K57).

#include "appasyncdialogs.h"
#include "appscrollbarguard.h"
#include "apptoolshellfixture.h"
#include "toolpagekeystester.h"

#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappmainwindow.h"
#include "pdfappimagepagepreview.h"
#include "pdfapppassworddialog.h"
#include "pdfapptoolgui_images.h"
#include "pdfapptoolgui_insert.h"
#include "pdfapptoolinputrow.h"
#include "pdfapptoolinsertstrip.h"
#include "pdfapptoolpageregistry.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfapptoolparametermodel.h"
#include "pdfapptooltoolbar.h"
#include "pdfappcontext.h"
#include "pdfappfiledrop.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfsettingdefinitions.h"
#include "pdfsettingsrepository.h"

#include "pdfaccenthue.h"
#include "pdfcatalog.h"
#include "pdfcomponentbadges.h"
#include "pdfcomponentdelegates.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_insert.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QAction>
#include <QClipboard>
#include <QDialog>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QPainter>
#include <QRadioButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QToolButton>
#include <QTranslator>
#include <QtTest>

using pdf::PDFAppAddImageToolGUI;
using pdf::PDFAppInsertToolGUI;
using pdf::PDFDocumentToolShell;
using pdftest::AppDocumentSamples;
using pdftest::AppToolShellFixture;

namespace pdftest
{

/// A translator of the texts of Insert Pages and Add Image as Page
class InsertTestTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        const QByteArray name(context);
        if (name.contains("InsertToolGUI") || name.contains("AddImageToolGUI"))
        {
            return QStringLiteral("[T] ") + QString::fromUtf8(sourceText);
        }
        return QString();
    }
};

}   // namespace pdftest

/// Helpers of the test
class InsertTestHelper
{
public:
    InsertTestHelper() = delete;

    static inline const QString INSERT_ID = QStringLiteral("pages.insert");
    static inline const QString ADD_IMAGE_ID = QStringLiteral("pages.add-image");

    /// A document, whose page n (from 1) is base + n points wide (the width names the page) and
    /// 842 high
    static QString writeNamedPages(const QString& filePath, int pageCount, int base)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 1; i <= pageCount; ++i)
        {
            builder.appendPage(QRectF(0, 0, base + i, 842));
        }
        pdf::PDFDocument document = builder.build();
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }

    /// A document of A4 pages
    static QString writeA4(const QString& filePath, int pageCount)
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < pageCount; ++i)
        {
            builder.appendPage(QRectF(0, 0, 595.276, 841.89));
        }
        pdf::PDFDocument document = builder.build();
        return AppDocumentSamples::write(document, filePath) ? filePath : QString();
    }

    /// A PNG of the size at 72 dpi
    static QString png(const QString& folder, const QString& name, QSize size)
    {
        QImage image(size, QImage::Format_RGB32);
        image.fill(QColor(200, 220, 240));
        image.setDotsPerMeterX(int(std::lround(72 / 0.0254)));
        image.setDotsPerMeterY(int(std::lround(72 / 0.0254)));
        const QString path = folder + QLatin1Char('/') + name;
        return image.save(path, "PNG") ? path : QString();
    }

    /// The tab of the document ready, the current page \p page (from 1)
    static pdf::PDFAppDocumentTab* openReady(AppToolShellFixture& fixture, const QString& filePath, int page = 0)
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(filePath, page);
        if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
        {
            return nullptr;
        }
        AppToolShellFixture::settle();
        return tab;
    }

    template<typename GUI>
    static GUI* gui(PDFDocumentToolShell* shell)
    {
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    /// Cancel of the tool; the question of the sources added in the tool (owner 2026-11-20) is answered by Discard
    static void cancelDiscarding(PDFDocumentToolShell* shell)
    {
        QPointer<PDFDocumentToolShell> guard(shell);
        shell->cancel();
        AppToolShellFixture::settle();
        QDialog* question = guard ? guard->getCloseQuestion() : nullptr;
        if (question && question->isVisible())
        {
            if (QPushButton* discard = question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard")))
            {
                discard->click();
                AppToolShellFixture::settle();
            }
        }
    }

    static bool waitLoaded(const pdf::PDFAppToolInputList* list)
    {
        const bool isLoaded = AppToolShellFixture::waitFor([list]() { return list->getLoadingCount() == 0 && list->getLoader()->getRunningCount() == 0; });
        AppToolShellFixture::settle();
        return isLoaded;
    }

    static QRect inWindow(const QWidget* widget)
    {
        return QRect(widget->mapTo(widget->window(), QPoint(0, 0)), widget->size());
    }

    static QStringList values(const pdf::PDFKeyValueList* list)
    {
        QStringList result;
        for (int i = 0; i < list->getRowCount(); ++i)
        {
            result << list->getValue(i);
        }
        return result;
    }

    /// The rectangle of a tile (a page from 0) or of the line (-1) of the strip in its content: without the scrolling
    static QRect inContent(const pdf::PDFAppInsertPositionStrip* strip, int page)
    {
        const QRect rect = page < 0 ? strip->getLineRect() : strip->getTileRect(page);
        return rect.isEmpty() ? rect : rect.translated(0, strip->verticalScrollBar()->value());
    }

    /// The whole tile of the page (from 0) is seen
    static bool isInView(const pdf::PDFAppInsertPositionStrip* strip, int page)
    {
        return strip->viewport()->rect().contains(strip->getTileRect(page));
    }

    /// The scroll area of the left panel around the strip
    static const QScrollArea* leftPanelArea(const pdf::PDFAppInsertPositionStrip* strip)
    {
        for (const QWidget* widget = strip->parentWidget(); widget; widget = widget->parentWidget())
        {
            if (widget->objectName() == QStringLiteral("toolPanelScrollArea"))
            {
                return qobject_cast<const QScrollArea*>(widget);
            }
        }
        return nullptr;
    }

    /// Insert Pages (or Add Image as Page) over a document of \p pageCount pages with the current page \p page (from 1):
    /// the place is "After page <page>"
    template<typename GUI = PDFAppInsertToolGUI>
    static GUI* openPlace(AppToolShellFixture& fixture, int pageCount, int page, pdf::PDFAppDocumentTab** tabOut = nullptr)
    {
        pdf::PDFAppDocumentTab* tab = openReady(fixture, writeA4(fixture.path(QStringLiteral("Long.pdf")), pageCount), page);
        if (tabOut)
        {
            *tabOut = tab;
        }
        // The place follows the current page at the entry of the tool: the canvas goes to the page from the event loop
        if (tab && !AppToolShellFixture::waitFor([tab, page]() { return tab->getView()->getCurrentPageIndex() == page - 1; }))
        {
            return nullptr;
        }
        GUI* result = tab ? gui<GUI>(fixture.openTool(tab, std::is_same_v<GUI, PDFAppInsertToolGUI> ? INSERT_ID : ADD_IMAGE_ID)) : nullptr;
        AppToolShellFixture::settle();
        return result;
    }

    /// The place "After page <page>" set outside of the strip (as by the menu Position)
    static void setAfter(PDFDocumentToolShell* shell, int page)
    {
        shell->getModel()->setValues({ { QStringLiteral("position"), QStringLiteral("after") }, { QStringLiteral("page"), qint64(page) } });
        AppToolShellFixture::settle();
    }

    /// Files dragged over the widget (entered or moved there)
    static void drag(QWidget* target, const QPoint& point, const QString& file, bool isEnter)
    {
        QMimeData mimeData;
        mimeData.setUrls({ QUrl::fromLocalFile(file) });
        if (isEnter)
        {
            QDragEnterEvent enter(point, Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &enter);
        }
        else
        {
            QDragMoveEvent move(point, Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &move);
        }
    }

    /// A point of the leading (true) or the trailing half of the tile of the page (from 0)
    static QPoint tilePoint(const pdf::PDFAppInsertPositionStrip* strip, int page, bool isLeading)
    {
        const QRect rect = strip->getTileRect(page);
        const bool isLeft = strip->layoutDirection() == Qt::RightToLeft ? !isLeading : isLeading;
        return QPoint(isLeft ? rect.left() + rect.width() / 4 : rect.right() - rect.width() / 4, rect.top() + 50);
    }

    static void click(QWidget* widget, const QPoint& point)
    {
        QTest::mouseClick(widget, Qt::LeftButton, Qt::NoModifier, point);
        AppToolShellFixture::settle();
    }

    static QString parameter(PDFDocumentToolShell* shell, const char* name)
    {
        return shell->getModel()->getValue(QString::fromLatin1(name)).toString();
    }

    static void drop(QWidget* target, const QPoint& point, const QStringList& files)
    {
        QMimeData mimeData;
        QList<QUrl> urls;
        for (const QString& file : files)
        {
            urls << QUrl::fromLocalFile(file);
        }
        mimeData.setUrls(urls);
        QDragEnterEvent enter(point, Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &enter);
        QDragMoveEvent move(point, Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &move);
        QDropEvent drop(QPointF(point), Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &drop);
        AppToolShellFixture::settle();
    }

    /// The tool Insert Pages over Handbook.pdf (48 pages, the current page 12) with Annex_A.pdf
    /// (24 pages) of the range 1-5 and site_photo.png (388:15487)
    static PDFDocumentToolShell* openInsertFrame(AppToolShellFixture& fixture, pdf::PDFAppDocumentTab** tabOut)
    {
        pdf::PDFAppDocumentTab* tab = openReady(fixture, writeNamedPages(fixture.path(QStringLiteral("Handbook.pdf")), 48, 100), 12);
        if (!tab)
        {
            return nullptr;
        }
        *tabOut = tab;
        PDFDocumentToolShell* shell = fixture.openTool(tab, INSERT_ID);
        PDFAppInsertToolGUI* insert = gui<PDFAppInsertToolGUI>(shell);
        if (!insert)
        {
            return nullptr;
        }
        const QString annex = writeNamedPages(fixture.path(QStringLiteral("Annex_A.pdf")), 24, 300);
        insert->addFiles({ annex, png(fixture.folder(), QStringLiteral("site_photo.png"), QSize(403, 302)) });
        if (!waitLoaded(insert->getSourceList()))
        {
            return nullptr;
        }
        insert->setCurrentSource(insert->getSourceList()->getInput(0)->id);
        insert->setAllPages(false);
        insert->setSourceRange(QStringLiteral("1-5"));
        AppToolShellFixture::settle();
        return shell;
    }
};

using H = InsertTestHelper;

/// Insert Pages with a slot of its own, which the focus of the application reaches; its destructor remembers what is
/// still open, when the class of the tool ends (the counters are static: read after the object is gone)
class InsertEndTestGUI : public PDFAppInsertToolGUI
{
    Q_OBJECT

public:
    explicit InsertEndTestGUI(QObject* parent = nullptr) : PDFAppInsertToolGUI(parent)
    {
        s_endCount = 0;
        s_isDialogShownAtEnd = false;
        s_lateCallCount = 0;
        pdf::PDFDeferredDeletion::connect(qApp, &QApplication::focusChanged, this, &InsertEndTestGUI::onFocusChanged);
    }

    virtual ~InsertEndTestGUI() override
    {
        ++s_endCount;
        s_isDialogShownAtEnd = getPasswordDialog() && getPasswordDialog()->isVisible();
    }

    void onFocusChanged() { s_lateCallCount += s_endCount; }

    static inline int s_endCount = 0;
    static inline bool s_isDialogShownAtEnd = false;
    static inline int s_lateCallCount = 0;
};

class AppToolInsertTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanup();
    void registered();
    void insertFrame();
    void stripClicksKeysAndDrop();
    void stripShowsAllPages();
    void stripOfShortDocument();
    void stripLineMovesNoPage();
    void stripScrollsToPlace();
    void stripClickNeverScrolls();
    void stripKeysOfRows();
    void stripDragScrolls();
    void stripReplaceOutOfView();
    void stripResizeKeepsPlace();
    void stripColumnsWithScrollBar_data();
    void stripColumnsWithScrollBar();
    void stripWidths();
    void stripAsksVisiblePictures();
    void addImageDividesHeight();
    void positionMenuAndReplace();
    void blankPages();
    void closeQuestionNamesWhatIsLost();
    void rangeFieldErrorsAndClicks();
    void sourcePassword();
    void emptyStateAndOpenDocuments();
    void insertRunToDialog();
    void undoOfSources();
    void addImageFrame();
    void addImageEmptyAndRules();
    void addImageRunToDialog();
    void builderElements();
    void tileDelegateMarks();
    void themesDirectionAndScale();
    void languageChange();
    void deletedWithToolOpen();
    void endWithPasswordDialog_data();
    void endWithPasswordDialog();

    // The fixed keys in the dialog Keyboard shortcuts
    void insertKeys();
    void addImageKeys();

    void screenshots();
    void screenshotsOfStrip_data();
    void screenshotsOfStrip();

private:
    /// The ids of the images in their order
    static QStringList shellInputs(PDFAppAddImageToolGUI* gui);
};

void AppToolInsertTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    qRegisterMetaType<pdf::PDFDocumentToolResult>();
}

void AppToolInsertTest::cleanup()
{
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    QApplication::setLayoutDirection(Qt::LeftToRight);
    pdf::PDFAppFileDialogs::setOpenFilesHandler(nullptr);
}

void AppToolInsertTest::registered()
{
    // The context registers both tools of the core with their GUI and their page of the document tab
    AppToolShellFixture fixture;
    for (const QString& toolId : { H::INSERT_ID, H::ADD_IMAGE_ID })
    {
        QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId));
        QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(toolId));
        QVERIFY(pdf::PDFAppToolPageRegistry::hasPage(pdf::PDFAppToolPageKind::Document, toolId));
    }
}

void AppToolInsertTest::insertFrame()
{
    // 388:15487: Handbook.pdf of 48 pages, the current page 12; Annex_A.pdf pages 1-5 and an image
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);

    // The toolbar 388:15507: Position: After page 12, Insert 6 Pages
    QCOMPARE(gui->getAction(QStringLiteral("add"))->text(), QStringLiteral("Add"));
    QCOMPARE(gui->getAction(QStringLiteral("position"))->text(), QStringLiteral("Position: After page 12"));
    QCOMPARE(gui->getAction(QStringLiteral("thumbnailSize"))->text().left(12), QStringLiteral("Thumbnails: "));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert 6 Pages"));
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());

    // sidebar-left 388:15514: "Insert position" / "Handbook.pdf · 48 pages" at 12, 104 of the
    // window; the strip at 145; the hint 10 below it. Owner 2026-12-24 (above the frame, which shows six
    // pages): the strip has all pages, it takes the height of the panel and the width inside of its
    // padding (10 from the edge: three columns, the line at both sides and the scroll bar, 279)
    QCOMPARE(gui->getPositionHeader()->getTitleLabel()->text(), QStringLiteral("Insert position"));
    QCOMPARE(gui->getPositionHeader()->getSubtitleLabel()->text(), QStringLiteral("Handbook.pdf · 48 pages"));
    QCOMPARE(H::inWindow(gui->getPositionHeader()->getTitleLabel()).topLeft(), QPoint(12, 104));
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QCOMPARE(H::inWindow(strip).topLeft(), QPoint(10, 145));
    QCOMPARE(strip->width(), 279);

    // The tiles 85 x 128 (position 388:15601) in the grid of the pages: pages 10-12 are the fourth
    // row, 13-15 the fifth one with the line in front of page 13 in the margin of the row; the line
    // 3 x 100 moves no page
    QCOMPARE(H::inContent(strip, 9), QRect(3, 3 * 132, 85, 128));
    QCOMPARE(H::inContent(strip, 10), QRect(91, 3 * 132, 85, 128));
    QCOMPARE(H::inContent(strip, 11), QRect(179, 3 * 132, 85, 128));
    QCOMPARE(H::inContent(strip, -1), QRect(0, 4 * 132 + 6, 3, 100));
    QCOMPARE(H::inContent(strip, 12), QRect(3, 4 * 132, 85, 128));
    QCOMPARE(H::inContent(strip, 14), QRect(179, 4 * 132, 85, 128));
    // Every tile is drawn: the paper of page 15 differs from the background of the panel below it
    const QImage windowImage = AppToolShellFixture::render(fixture.window, 1.0);
    const QPoint page15 = strip->viewport()->mapTo(fixture.window, strip->getTileRect(14).topLeft());
    QVERIFY(windowImage.pixelColor(page15 + QPoint(42, 50)) != windowImage.pixelColor(page15 + QPoint(42, 130)));
    QCOMPARE(gui->getStripHint()->text(), QStringLiteral("Click between two pages to move the insertion line, or drop files there."));
    QCOMPARE(H::inWindow(gui->getStripHint()).top(), H::inWindow(strip).bottom() + 1 + 10);

    // The canvas 388:15520: "Pages to insert · 6 pages from 2 files" at 326, 110; the cards
    pdf::PDFAppInsertCanvas* canvas = gui->getCanvas();
    QCOMPARE(canvas->getHeaderLabel()->text(), QStringLiteral("Pages to insert · 6 pages from 2 files"));
    QCOMPARE(H::inWindow(canvas->getHeaderLabel()).topLeft(), QPoint(326, 110));
    const pdf::PDFAppInsertSourceModel* model = canvas->getModel();
    QCOMPARE(model->getGroups().size(), size_t(2));
    QCOMPARE(model->getGroups()[0].title, QStringLiteral("Annex_A.pdf"));
    QCOMPARE(model->getGroups()[0].subtitle, QStringLiteral("5 of 24 pages · range 1-5"));
    QCOMPARE(model->getGroups()[0].tag, QStringLiteral("selected source"));
    QCOMPARE(model->getGroups()[0].rowCount, 24);
    QCOMPARE(model->getGroups()[1].title, QStringLiteral("site_photo.png"));
    QCOMPARE(model->getGroups()[1].subtitle, QStringLiteral("Image · becomes 1 page"));
    QVERIFY(model->getGroups()[1].tag.isEmpty());
    // 388:15756: the inserted pages 1-5 selected, the others dimmed (muted, not marked for a
    // removal); the image page as it is
    QCOMPARE(model->getRow(4)->state, pdf::PDFComponentPainter::PageTileState::Selected);
    QVERIFY(!model->data(model->index(4), pdf::PDFAppToolPageTileDelegate::DimmedRole).toBool());
    QCOMPARE(model->getRow(5)->state, pdf::PDFComponentPainter::PageTileState::Normal);
    QVERIFY(model->data(model->index(5), pdf::PDFAppToolPageTileDelegate::DimmedRole).toBool());
    QCOMPARE(model->getRow(24)->state, pdf::PDFComponentPainter::PageTileState::Normal);
    QVERIFY(!model->data(model->index(24), pdf::PDFAppToolPageTileDelegate::DimmedRole).toBool());
    // 388:15751, 388:16038: the icon of the kind of the source in front of its name
    QCOMPARE(model->getGroups()[0].iconName, QStringLiteral("file"));
    QCOMPARE(model->getGroups()[1].iconName, QStringLiteral("image"));
    QCOMPARE(canvas->getHintLabel()->text(), QStringLiteral("Sources are inserted in this order. Click pages of a PDF to choose them, or type a range on the right. Dimmed pages are not inserted."));
    // 388:16070: the hint 10 below the cards - the view hugs its cards (the tiles Small of the
    // frame: the cards fit the canvas)
    gui->setTileSize(pdf::PDFAppToolPageGrid::TileSize::Small);
    AppToolShellFixture::settle();
    pdf::PDFAppToolMergePageView* view = canvas->getPageView();
    QCOMPARE(view->getTileSize(0), QSize(85, 128));
    QCOMPARE(view->height(), view->getContentHeight());
    QCOMPARE(view->getContentHeight(), view->getGroupRect(1).bottom() + 1 - view->getGroupRect(0).top());
    QCOMPARE(H::inWindow(canvas->getHintLabel()).top(), H::inWindow(view).bottom() + 1 + 10);

    // sidebar-right 388:15521: the source section at 1137, All pages / Page range, "1-5",
    // the examples, "5 of 24 pages selected"; Summary
    QVERIFY(gui->getSourceSection()->isVisible());
    QCOMPARE(H::inWindow(gui->getSourceSection()).left(), 1137);
    QCOMPARE(gui->getSourceTitle()->text(), QStringLiteral("Annex_A.pdf"));
    QCOMPARE(gui->getSourceTag()->text(), QStringLiteral("24 pages"));
    QCOMPARE(gui->getChoiceSwitch()->getButton(QStringLiteral("all"))->text(), QStringLiteral("All pages"));
    QCOMPARE(gui->getChoiceSwitch()->getButton(QStringLiteral("range"))->text(), QStringLiteral("Page range"));
    QCOMPARE(gui->getChoiceSwitch()->getChoice(), QStringLiteral("range"));
    QCOMPARE(gui->getRangeField()->getText(), QStringLiteral("1-5"));
    QCOMPARE(gui->getRangeField()->getExamplesLabel()->text(), QStringLiteral("Examples: 1-5, 7, 10-, odd, even"));
    QCOMPARE(gui->getRangeField()->getStatusLabel()->text(), QStringLiteral("5 of 24 pages selected"));
    QCOMPARE(gui->getRangeField()->getField()->height(), 34);
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("6 pages"), QStringLiteral("After page 12"), QStringLiteral("48 → 54 pages") }));
    QVERIFY(!gui->getAttentionCallout()->isVisible());

    // The status bar 388:15522
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Insert Pages · 6 pages after page 12 · 48 → 54 pages"));

    // The run gets the usable inputs with their pages in the same order
    const QVariantMap parameters = gui->getRunParameters();
    const QStringList inputs = parameters.value(QStringLiteral("inputs")).toString().split(QLatin1Char(','));
    QCOMPARE(inputs.size(), 2);
    QCOMPARE(parameters.value(QStringLiteral("sourcePages")).toString(), QStringLiteral("1-5;"));
    QCOMPARE(parameters.value(QStringLiteral("position")).toString(), QStringLiteral("after"));
    QCOMPARE(parameters.value(QStringLiteral("page")).toLongLong(), 12);
    pdf::PDFAppToolRunEnvironment environment;
    gui->prepareEnvironment(&environment);
    QCOMPARE(environment.additionalDocuments.size(), size_t(1));
    QCOMPARE(environment.images.size(), size_t(1));
    QCOMPARE(environment.additionalDocuments.front().inputId, inputs[0]);
}

void AppToolInsertTest::stripClicksKeysAndDrop()
{
    // The strip (plan 4.3): a click on the leading half of a page puts the line in front of it,
    // on the trailing half after it; the keys move the line; a drop of files at a place adds them
    // there - one undo step
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();

    // The trailing half of page 14 (index 13): after page 14
    H::click(strip->viewport(), H::tilePoint(strip, 13, false));
    QCOMPARE(gui->getAction(QStringLiteral("position"))->text(), QStringLiteral("Position: After page 14"));
    QCOMPARE(strip->getGap(), 14);
    // The line in the gap behind page 14 (all pages are shown, no window of six pages follows it any more)
    QCOMPARE(H::inContent(strip, -1), QRect(2 * 88, 4 * 132 + 6, 3, 100));

    // The leading half of page 14: after page 13
    H::click(strip->viewport(), H::tilePoint(strip, 13, true));
    QCOMPARE(H::parameter(shell, "position"), QStringLiteral("after"));
    QCOMPARE(H::parameter(shell, "page"), QStringLiteral("13"));

    // The keys: Home = At the beginning, Right = after page 1, End = At the end, Left = after 47
    strip->setFocus();
    QTest::keyClick(strip, Qt::Key_Home);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("At the beginning"));
    QCOMPARE(strip->getGap(), 0);
    QCOMPARE(strip->getLineRect(), QRect(0, 6, 3, 100));
    QTest::keyClick(strip, Qt::Key_Right);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 1"));
    QTest::keyClick(strip, Qt::Key_End);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("At the end"));
    // Behind page 48 at the end of the last row, which is in view
    QCOMPARE(H::inContent(strip, -1), QRect(3 * 88, 15 * 132 + 6, 3, 100));
    QVERIFY(H::isInView(strip, 47));
    QTest::keyClick(strip, Qt::Key_Left);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 47"));
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Insert Pages · 6 pages after page 47 · 48 → 54 pages"));

    // A drop of a PDF on the leading half of page 46: the file is the third source, the place
    // after page 45, one undo step of both
    const pdf::PDFAppToolInputList* list = gui->getSourceList();
    const QString dropped = H::writeNamedPages(fixture.path(QStringLiteral("dropped.pdf")), 2, 500);
    H::drop(strip->viewport(), H::tilePoint(strip, 45, true), { dropped });
    QVERIFY(H::waitLoaded(list));
    QCOMPARE(list->getCount(), 3);
    QCOMPARE(list->getInput(2)->name, QStringLiteral("dropped.pdf"));
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 45"));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert 8 Pages"));
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 2);
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 47"));

    // A drop anywhere else in the tab adds the file at the end of the sources, the place stays
    H::drop(gui->getCanvas(), QPoint(300, 300), { dropped });
    QVERIFY(H::waitLoaded(list));
    QCOMPARE(list->getCount(), 3);
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 47"));
}

void AppToolInsertTest::stripShowsAllPages()
{
    // Owner 2026-12-24: a document of 135 pages in a high window - the pages fill the left panel down to
    // the hint and have a scroll bar; every page can be reached
    AppToolShellFixture fixture(QSize(2550, 1390));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 135, 70);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    const QScrollArea* panel = H::leftPanelArea(strip);
    QVERIFY(panel);
    const int height = strip->viewport()->height();
    QScrollBar* scrollBar = strip->verticalScrollBar();

    // The hint ends at the padding of the panel (12), the strip 10 above it; only the strip scrolls
    QCOMPARE(H::inWindow(gui->getStripHint()).bottom(), H::inWindow(panel).bottom() - 12);
    QCOMPARE(H::inWindow(strip).bottom() + 1 + 10, H::inWindow(gui->getStripHint()).top());
    QVERIFY(strip->height() > 1000);
    QVERIFY(scrollBar->isVisible());
    QVERIFY(!panel->verticalScrollBar()->isVisible());

    // 135 pages are 45 rows of 128 with gaps of 4
    QCOMPARE(scrollBar->minimum(), 0);
    QCOMPARE(scrollBar->maximum(), 45 * 132 - 4 - height);

    // The place after page 70 is the row of pages 70-72 (the 24th one), it opens in the middle
    QCOMPARE(strip->getGap(), 70);
    QVERIFY(qAbs(strip->getTileRect(70).top() + 64 - height / 2) <= 1);

    // The ends by the scroll bar; a page far from the place: a click behind page 40 sets the place there
    scrollBar->setValue(scrollBar->maximum());
    AppToolShellFixture::settle();
    QVERIFY(H::isInView(strip, 134));
    QCOMPARE(strip->getTileRect(134).bottom(), height - 1);
    scrollBar->setValue(0);
    AppToolShellFixture::settle();
    QCOMPARE(strip->getTileRect(0).top(), 0);
    scrollBar->setValue(10 * 132);
    AppToolShellFixture::settle();
    H::click(strip->viewport(), H::tilePoint(strip, 39, false));
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 40"));
    QCOMPARE(scrollBar->value(), 10 * 132);

    int count = 0;
    QCOMPARE(pdftest::AppScrollBarGuard::getCoveredWhileScrolled(fixture.window, &count), QStringList());
    QVERIFY(count > 0);
}

void AppToolInsertTest::stripOfShortDocument()
{
    // Five pages are two rows: no scroll bar, the hint directly below them, nothing stretched
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 5, 2);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QCOMPARE(strip->height(), 2 * 128 + 4);
    QVERIFY(!strip->verticalScrollBar()->isVisible());
    QVERIFY(!H::leftPanelArea(strip)->verticalScrollBar()->isVisible());
    QCOMPARE(H::inWindow(strip).top(), 145);
    QCOMPARE(H::inWindow(gui->getStripHint()).top(), 145 + 260 + 10);
    QCOMPARE(gui->getStripHint()->height(), 26);

    // The lowest window: one row of pages at least
    fixture.window->resize(1440, 480);
    AppToolShellFixture::settle();
    QVERIFY(strip->height() >= 128);
    QVERIFY(strip->verticalScrollBar()->isVisible());
    QVERIFY(H::isInView(strip, 2));
}

void AppToolInsertTest::stripLineMovesNoPage()
{
    // The line lies in the gap of two pages (3 wide), in the margin in front of the first page of a row, and only
    // after the last page behind it; no page moves for it, and a click at the line means its gap
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 48, 1);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    std::vector<QRect> tiles;
    for (int page = 0; page < 48; ++page)
    {
        tiles.push_back(H::inContent(strip, page));
        QCOMPARE(tiles.back(), QRect(3 + page % 3 * 88, page / 3 * 132, 85, 128));
    }

    const QColor lineColor = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BgAccent);
    for (int gap = 0; gap <= 48; ++gap)
    {
        strip->setPlace(gap, {});
        const QRect line = H::inContent(strip, -1);
        const QRect expected = gap < 48 ? QRect(tiles[size_t(gap)].left() - 3, tiles[size_t(gap)].top() + 6, 3, 100)
                                        : QRect(tiles.back().right() + 1, tiles.back().top() + 6, 3, 100);
        QCOMPARE(line, expected);
        for (int page = 0; page < 48; ++page)
        {
            QCOMPARE(H::inContent(strip, page), tiles[size_t(page)]);
            QVERIFY(!line.intersects(tiles[size_t(page)]));
        }

        QCOMPARE(strip->getGapAt(strip->getLineRect().center()), gap);
        if (gap > 0)
        {
            QCOMPARE(strip->getGapAt(H::tilePoint(strip, gap - 1, false)), gap);
        }
        if (gap < 48)
        {
            QCOMPARE(strip->getGapAt(H::tilePoint(strip, gap, true)), gap);
        }

        const QImage image = AppToolShellFixture::render(strip->viewport(), 1.0);
        QCOMPARE(image.pixelColor(strip->getLineRect().center()), lineColor);
    }

    // The line of a drag: at the end of the first row it is drawn in front of page 4, the pages stay
    strip->verticalScrollBar()->setValue(0);
    H::drag(strip->viewport(), H::tilePoint(strip, 2, false), fixture.path(QStringLiteral("Long.pdf")), true);
    QCOMPARE(strip->getDropGap(), 3);
    QCOMPARE(H::inContent(strip, -1), QRect(0, 132 + 6, 3, 100));
    QCOMPARE(H::inContent(strip, 3), tiles[3]);
}

void AppToolInsertTest::stripScrollsToPlace()
{
    // A place set elsewhere is scrolled into view by the smallest step; other changes of the tool scroll nothing
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 300, 150);
    QVERIFY(gui);
    PDFDocumentToolShell* shell = gui->getShell();
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QScrollBar* scrollBar = strip->verticalScrollBar();
    const int height = strip->viewport()->height();

    scrollBar->setValue(0);
    gui->addBlankPages();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getInsertedPageCount(), pdf::PDFInteger(1));
    QCOMPARE(scrollBar->value(), 0);

    // After page 200: the row of pages 199-201 (the 67th one) comes to the lower edge
    H::setAfter(shell, 200);
    QCOMPARE(strip->getGap(), 200);
    QCOMPARE(scrollBar->value(), 66 * 132 + 128 - height);

    // After page 10: the fourth row comes to the upper edge; after page 13 (the fifth one) nothing moves
    H::setAfter(shell, 10);
    QCOMPARE(scrollBar->value(), 3 * 132);
    H::setAfter(shell, 13);
    QCOMPARE(scrollBar->value(), 3 * 132);

    // The rows of the menu Position
    gui->getPanelRow(QStringLiteral("position-end"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(scrollBar->value(), scrollBar->maximum());
    QVERIFY(H::isInView(strip, 299));
    gui->getPanelRow(QStringLiteral("position-start"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(scrollBar->value(), 0);
}

void AppToolInsertTest::stripClickNeverScrolls()
{
    // The page under the mouse stays under the mouse, also in a row that is cut by the edge of the strip
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 300, 150);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QScrollBar* scrollBar = strip->verticalScrollBar();
    const int height = strip->viewport()->height();

    // 40 pixels of the row of pages 112-114 (the 38th one) are seen at the upper edge
    const int upperValue = 37 * 132 + 88;
    scrollBar->setValue(upperValue);
    AppToolShellFixture::settle();
    H::click(strip->viewport(), QPoint(3 + 88 + 10, 10));
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 112"));
    QCOMPARE(scrollBar->value(), upperValue);

    // 40 pixels of the row of pages 151-153 at the lower edge; behind its last page the line lies in the next row
    const int lowerValue = 50 * 132 + 40 - height;
    scrollBar->setValue(lowerValue);
    AppToolShellFixture::settle();
    H::click(strip->viewport(), QPoint(3 + 2 * 88 + 70, height - 10));
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 153"));
    QCOMPARE(scrollBar->value(), lowerValue);
}

void AppToolInsertTest::stripKeysOfRows()
{
    // Up / Down move the line by a row, Page Up / Page Down by the rows in view; the line stays in view
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 47, 12);
    QVERIFY(gui);
    PDFDocumentToolShell* shell = gui->getShell();
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    const int rowsInView = strip->viewport()->height() / 132;
    QVERIFY(rowsInView >= 2 && rowsInView < 10);
    strip->setFocus();

    const auto press = [strip](Qt::Key key)
    {
        QTest::keyClick(strip, key);
        AppToolShellFixture::settle();
        return H::isInView(strip, qMin(strip->getGap(), 46)) ? strip->getGap() : -2;
    };
    QCOMPARE(press(Qt::Key_Down), 15);
    QCOMPARE(press(Qt::Key_Up), 12);
    QCOMPARE(press(Qt::Key_PageDown), 12 + 3 * rowsInView);
    QCOMPARE(press(Qt::Key_PageUp), 12);
    QCOMPARE(press(Qt::Key_End), 47);
    QCOMPARE(press(Qt::Key_PageDown), 47);
    QCOMPARE(press(Qt::Key_Down), 47);
    QCOMPARE(press(Qt::Key_Up), 44);

    // The last row has pages 46 and 47: below page 45 lies the place behind the last page
    QCOMPARE(press(Qt::Key_Down), 47);

    // No row above the first one and below the last one
    H::setAfter(shell, 45);
    QCOMPARE(press(Qt::Key_Down), 45);
    H::setAfter(shell, 2);
    QCOMPARE(press(Qt::Key_Up), 2);
    QCOMPARE(press(Qt::Key_PageUp), 0);

    // The wheel scrolls the pages by a row, the place stays
    QWheelEvent wheel(QPointF(50, 50), strip->viewport()->mapToGlobal(QPointF(50, 50)), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(strip->viewport(), &wheel);
    QCOMPARE(strip->verticalScrollBar()->value(), 132 / 3 * QApplication::wheelScrollLines());
    QCOMPARE(strip->getGap(), 0);
}

void AppToolInsertTest::stripDragScrolls()
{
    // Files held at the upper or the lower edge scroll the pages, until the drag leaves the edge or ends; the drop
    // lands at the gap shown by the line
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 300, 30);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QScrollBar* scrollBar = strip->verticalScrollBar();
    QWidget* viewport = strip->viewport();
    const QString file = H::writeNamedPages(fixture.path(QStringLiteral("dropped.pdf")), 2, 500);
    const QPoint lowerEdge(3 + 88 + 10, viewport->height() - 2);
    const QPoint upperEdge(3 + 88 + 10, 2);
    const QPoint middle(3 + 88 + 10, viewport->height() / 2);
    const auto isStill = [scrollBar]()
    {
        const int value = scrollBar->value();
        QTest::qWait(10 * pdf::PDFAppInsertPositionStrip::DRAG_SCROLL_INTERVAL);
        return scrollBar->value() == value;
    };

    // Down; the line follows the pages under the pointer, which stands still
    const int startValue = scrollBar->value();
    H::drag(viewport, lowerEdge, file, true);
    const int startGap = strip->getDropGap();
    QVERIFY(AppToolShellFixture::waitFor([&]() { return scrollBar->value() > startValue + 3 * 132; }));
    QVERIFY(strip->getDropGap() >= startGap + 9);
    QCOMPARE(strip->getDropGap(), strip->getGapAt(lowerEdge));
    QCOMPARE(strip->getGap(), 30);

    // Away from the edge it stops, at the upper edge it goes back
    H::drag(viewport, middle, file, false);
    QVERIFY(isStill());
    const int middleValue = scrollBar->value();
    H::drag(viewport, upperEdge, file, false);
    QVERIFY(AppToolShellFixture::waitFor([&]() { return scrollBar->value() < middleValue - 132; }));

    // The end of the drag at the edge: it leaves, the tool runs, the strip is hidden
    QDragLeaveEvent leave;
    QApplication::sendEvent(viewport, &leave);
    QCOMPARE(strip->getDropGap(), -1);
    QVERIFY(isStill());
    H::drag(viewport, lowerEdge, file, true);
    strip->setEnabled(false);
    QCOMPARE(strip->getDropGap(), -1);
    QVERIFY(isStill());
    strip->setEnabled(true);
    H::drag(viewport, lowerEdge, file, true);
    strip->hide();
    QCOMPARE(strip->getDropGap(), -1);
    QVERIFY(isStill());
    strip->show();
    AppToolShellFixture::settle();

    // The drop after the scrolling
    const int dropStartValue = scrollBar->value();
    H::drag(viewport, lowerEdge, file, true);
    QVERIFY(AppToolShellFixture::waitFor([&]() { return scrollBar->value() > dropStartValue + 132; }));
    const int gap = strip->getDropGap();
    const int value = scrollBar->value();
    QMimeData mimeData;
    mimeData.setUrls({ QUrl::fromLocalFile(file) });
    QDropEvent drop(QPointF(lowerEdge), Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &drop);
    QVERIFY(isStill());
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QCOMPARE(gui->getSourceList()->getCount(), 1);
    QCOMPARE(strip->getDropGap(), -1);
    QCOMPARE(strip->getGap(), gap);
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page %1").arg(gap));
    QCOMPARE(scrollBar->value(), value);
}

void AppToolInsertTest::stripReplaceOutOfView()
{
    // Replace of pages far away: the first of them comes into view, all rows are 16 higher. A click there leaves
    // Replace, the rows get lower - the page under the mouse stays where it is
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 300, 1, &tab);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QVERIFY(!H::isInView(strip, 200));
    tab->getView()->setSelectedPages({ 200, 201, 202 });
    AppToolShellFixture::settle();
    gui->choosePosition(QStringLiteral("replace"));
    AppToolShellFixture::settle();
    QCOMPARE(strip->getReplacedPages(), std::vector<pdf::PDFInteger>({ 200, 201, 202 }));
    QVERIFY(H::isInView(strip, 200));
    QCOMPARE(H::inContent(strip, 0), QRect(3, 0, 85, 144));
    QCOMPARE(H::inContent(strip, 200), QRect(3 + 2 * 88, 66 * 148, 85, 144));

    // A page two rows above the first replaced one
    const int page = 194;
    QVERIFY(H::isInView(strip, page));
    const int top = strip->getTileRect(page).top();
    H::click(strip->viewport(), H::tilePoint(strip, page, true));
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 194"));
    QCOMPARE(H::inContent(strip, page), QRect(3 + 2 * 88, 64 * 132, 85, 128));
    QCOMPARE(strip->getTileRect(page).top(), top);
}

void AppToolInsertTest::stripResizeKeepsPlace()
{
    AppToolShellFixture fixture(QSize(1440, 1100));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 300, 150);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QScrollBar* scrollBar = strip->verticalScrollBar();

    // Untouched, the place (the row of pages 151-153) stays in the middle
    fixture.window->resize(1440, 900);
    AppToolShellFixture::settle();
    QVERIFY(qAbs(strip->getTileRect(150).top() + 64 - strip->viewport()->height() / 2) <= 1);

    // The user has scrolled it to the lower edge: in a lower window it is still seen
    fixture.window->resize(1440, 1100);
    AppToolShellFixture::settle();
    scrollBar->setValue(50 * 132 + 128 - strip->viewport()->height());
    AppToolShellFixture::settle();
    QCOMPARE(strip->getTileRect(150).bottom(), strip->viewport()->height() - 1);
    fixture.window->resize(1440, 700);
    AppToolShellFixture::settle();
    QVERIFY(H::isInView(strip, 150));

    // The user looks at other pages: they stay, the place does not come back
    scrollBar->setValue(3000);
    AppToolShellFixture::settle();
    fixture.window->resize(1440, 1000);
    AppToolShellFixture::settle();
    QCOMPARE(scrollBar->value(), 3000);
}

void AppToolInsertTest::stripColumnsWithScrollBar_data()
{
    QTest::addColumn<Qt::LayoutDirection>("direction");
    QTest::newRow("left-to-right") << Qt::LeftToRight;
    QTest::newRow("right-to-left") << Qt::RightToLeft;
}

void AppToolInsertTest::stripColumnsWithScrollBar()
{
    // The same pages without the scroll bar (a high window) and with it (a low one): three columns at the same places,
    // the scroll bar beside them
    QFETCH(Qt::LayoutDirection, direction);
    QApplication::setLayoutDirection(direction);
    AppToolShellFixture fixture(QSize(1440, 1200));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 12, 4);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    const auto getLefts = [strip]()
    {
        std::vector<int> lefts;
        for (int page = 0; page < 12; ++page)
        {
            lefts.push_back(strip->viewport()->mapTo(strip, strip->getTileRect(page).topLeft()).x());
        }
        return lefts;
    };

    QVERIFY(!strip->verticalScrollBar()->isVisible());
    QCOMPARE(strip->getColumnCount(), 3);
    const std::vector<int> lefts = getLefts();
    QCOMPARE(lefts[0], direction == Qt::LeftToRight ? 3 : 279 - 3 - 85);
    QCOMPARE(lefts[1] - lefts[0], direction == Qt::LeftToRight ? 88 : -88);

    // The leading half of a page is its right one for right-to-left (tilePoint)
    for (int page = 0; page < 12; ++page)
    {
        QCOMPARE(strip->getGapAt(H::tilePoint(strip, page, true)), page);
        QCOMPARE(strip->getGapAt(H::tilePoint(strip, page, false)), page + 1);
    }

    fixture.window->resize(1440, 600);
    AppToolShellFixture::settle();
    QVERIFY(strip->verticalScrollBar()->isVisible());
    QCOMPARE(strip->getColumnCount(), 3);
    QCOMPARE(getLefts(), lefts);

    // The line behind the last page of a row that ends beside the scroll bar
    strip->setPlace(12, {});
    AppToolShellFixture::settle();
    QVERIFY(strip->viewport()->rect().contains(strip->getLineRect()));
    int count = 0;
    QCOMPARE(pdftest::AppScrollBarGuard::getCoveredWhileScrolled(fixture.window, &count), QStringList());
    QVERIFY(count > 0);
}

void AppToolInsertTest::stripWidths()
{
    // The left panel can be made wider: n columns need 3 + n * 88 and the scroll bar (12), also while the scroll bar is
    // not shown - the pages do not jump, when it comes
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < 24; ++i)
    {
        builder.appendPage(QRectF(0, 0, 595.276, 841.89));
    }
    pdf::PDFAppInsertPositionStrip strip(nullptr);
    strip.setDocument(pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build())), QStringLiteral("widths"), nullptr);
    strip.show();
    const std::pair<int, int> columnsOfWidths[] = { { 60, 1 }, { 190, 1 }, { 191, 2 }, { 279, 3 }, { 366, 3 }, { 367, 4 } };
    for (const auto& [width, columns] : columnsOfWidths)
    {
        const int rows = (24 + columns - 1) / columns;
        strip.resize(width, 200);
        AppToolShellFixture::settle();
        QVERIFY(strip.verticalScrollBar()->isVisible());
        QCOMPARE(strip.getColumnCount(), columns);
        QCOMPARE(strip.maximumHeight(), rows * 132 - 4);
        strip.resize(width, rows * 132 - 4);
        AppToolShellFixture::settle();
        QVERIFY(!strip.verticalScrollBar()->isVisible());
        QCOMPARE(strip.getColumnCount(), columns);
    }
}

void AppToolInsertTest::stripAsksVisiblePictures()
{
    // The pictures of the pages in view only; a change of the place keeps them
    AppToolShellFixture fixture(QSize(1440, 960));
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, 600, 1);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    pdf::PDFAppThumbnailsModel* model = strip->getModel();
    pdf::PDFAppThumbnailScheduler* scheduler = strip->getScheduler();
    const int tilesInView = (strip->viewport()->height() / 132 + 2) * 3;
    const auto isReady = [=](int page) { return AppToolShellFixture::waitFor([=]() { return model->hasPicture(page) && scheduler->getPendingCount() == 0; }); };
    QVERIFY(isReady(0));
    AppToolShellFixture::settle();
    const int firstDrawnCount = scheduler->getDrawnCount();
    QVERIFY(firstDrawnCount >= 3 && firstDrawnCount <= tilesInView);

    // A click and another place in view draw nothing again
    H::click(strip->viewport(), H::tilePoint(strip, 4, false));
    H::setAfter(gui->getShell(), 2);
    QVERIFY(model->hasPicture(0));
    QVERIFY(isReady(4));
    QCOMPARE(scheduler->getDrawnCount(), firstDrawnCount);

    // To the end: only the last pages
    strip->verticalScrollBar()->setValue(strip->verticalScrollBar()->maximum());
    QVERIFY(isReady(599));
    AppToolShellFixture::settle();
    QVERIFY(scheduler->getDrawnCount() - firstDrawnCount <= tilesInView);
    QVERIFY(!model->hasPicture(300));
}

void AppToolInsertTest::addImageDividesHeight()
{
    // Add Image as Page: the images above the pages, each scrolls on its own. A part that needs less than half of the
    // height leaves the rest to the other one, with many images both have the same height
    AppToolShellFixture fixture(QSize(2550, 1390));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFAppAddImageToolGUI* gui = H::openPlace<PDFAppAddImageToolGUI>(fixture, 135, 70, &tab);
    QVERIFY(gui);
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    const QScrollArea* panel = H::leftPanelArea(strip);
    const QScrollArea* images = panel->findChild<QScrollArea*>(QStringLiteral("addImageListArea"));
    QVERIFY(images && images->isAncestorOf(gui->getImagesPanel()));
    const auto isPanelFilled = [&]()
    {
        return H::inWindow(gui->getStripHint()).bottom() == H::inWindow(panel).bottom() - 12 && !panel->verticalScrollBar()->isVisible() &&
               H::inWindow(gui->getPositionHeader()).top() == H::inWindow(images).bottom() + 1 + 10;
    };

    // No image: the header of the images only
    QVERIFY(isPanelFilled());
    QVERIFY(!images->verticalScrollBar()->isVisible());
    QVERIFY(strip->height() > 1000);
    QVERIFY(qAbs(strip->getTileRect(70).top() + 64 - strip->viewport()->height() / 2) <= 1);

    // Two images: both are seen whole
    QStringList files;
    for (int i = 0; i < 100; ++i)
    {
        files << H::png(fixture.folder(), QStringLiteral("image%1.png").arg(i), QSize(40, 30));
    }
    gui->addFiles(files.mid(0, 2));
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QVERIFY(isPanelFilled());
    QVERIFY(!images->verticalScrollBar()->isVisible());
    QVERIFY(H::inWindow(gui->getImagesPanel()->getRows()[1]).bottom() <= H::inWindow(images).bottom());
    QVERIFY(strip->height() > 800);

    // A hundred images: the half for each, both with a scroll bar
    gui->addFiles(files.mid(2));
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QCOMPARE(gui->getImagesPanel()->getRows().size(), size_t(100));
    QVERIFY(isPanelFilled());
    QVERIFY(images->verticalScrollBar()->isVisible());
    QVERIFY(strip->verticalScrollBar()->isVisible());
    QVERIFY(qAbs(images->height() - strip->height()) <= 1);
    int count = 0;
    QCOMPARE(pdftest::AppScrollBarGuard::getCoveredWhileScrolled(fixture.window, &count), QStringList());
    QVERIFY(count >= 2);

    // A row dragged from the images over the pages below them is no move of the image: its row lies there only behind
    // the edge of the list
    const QStringList order = shellInputs(gui);
    pdf::PDFAppToolInputRow* row = gui->getImagesPanel()->getRows()[1];
    const auto dragRow = [row](const QPoint& globalTarget)
    {
        const QPoint press(20, 10);
        QTest::mousePress(row, Qt::LeftButton, Qt::NoModifier, press);
        for (const QPoint& global : { row->mapToGlobal(press + QPoint(0, 30)), globalTarget })
        {
            QMouseEvent move(QEvent::MouseMove, QPointF(row->mapFromGlobal(global)), QPointF(global), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(row, &move);
        }
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(row->mapFromGlobal(globalTarget)), QPointF(globalTarget), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(row, &release);
        AppToolShellFixture::settle();
    };
    dragRow(strip->viewport()->mapToGlobal(QPoint(50, 100)));
    QCOMPARE(shellInputs(gui), order);
    dragRow(gui->getImagesPanel()->getRows()[0]->mapToGlobal(QPoint(20, 2)));
    QCOMPARE(shellInputs(gui).first(), order[1]);

    // A low window: two rows of the pages and a part of the images at least, then the whole panel scrolls
    fixture.window->resize(1440, 480);
    AppToolShellFixture::settle();
    QCOMPARE(strip->height(), 2 * 128 + 4);
    QVERIFY(images->height() >= 100);
    QVERIFY(panel->verticalScrollBar()->isVisible());
    fixture.window->resize(1440, 960);
    AppToolShellFixture::settle();
    QVERIFY(isPanelFilled());
    H::cancelDiscarding(gui->getShell());

    // A document of one row: the images get what the pages do not need
    PDFAppAddImageToolGUI* shortGui = nullptr;
    {
        pdf::PDFAppDocumentTab* shortTab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Short.pdf")), 3), 1);
        shortGui = shortTab ? H::gui<PDFAppAddImageToolGUI>(fixture.openTool(shortTab, H::ADD_IMAGE_ID)) : nullptr;
    }
    QVERIFY(shortGui);
    shortGui->addFiles(files);
    QVERIFY(H::waitLoaded(shortGui->getSourceList()));
    const QScrollArea* shortPanel = H::leftPanelArea(shortGui->getStrip());
    QCOMPARE(shortGui->getStrip()->height(), 128);
    QCOMPARE(H::inWindow(shortGui->getStripHint()).bottom(), H::inWindow(shortPanel).bottom() - 12);
}

QStringList AppToolInsertTest::shellInputs(PDFAppAddImageToolGUI* gui)
{
    return H::parameter(gui->getShell(), "inputs").split(QLatin1Char(','));
}

void AppToolInsertTest::positionMenuAndReplace()
{
    // panel-position 388:16769 and Replace 388:17167 (K36: available with a selection of Thumbnails)
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);

    struct ExpectedRow
    {
        const char* id;
        QString title;
        QString description;
        bool isChecked;
    };
    const ExpectedRow rows[] = {
        { "before", QStringLiteral("Before page 12"), QStringLiteral("Ahead of the current page"), false },
        { "after", QStringLiteral("After page 12"), QStringLiteral("Following the current page"), true },
        { "start", QStringLiteral("At the beginning"), QStringLiteral("Before page 1"), false },
        { "end", QStringLiteral("At the end"), QStringLiteral("After page 48"), false },
        { "replace", QStringLiteral("Replace selected pages"), QStringLiteral("Available when pages are selected in Thumbnails"), false },
    };
    for (const ExpectedRow& expected : rows)
    {
        pdf::PDFTileRow* row = gui->getPanelRow(QStringLiteral("position-") + QString::fromLatin1(expected.id));
        QVERIFY(row);
        QCOMPARE(row->getTitle(), expected.title);
        QCOMPARE(row->getDescription(), expected.description);
        QCOMPARE(row->isChecked(), expected.isChecked);
    }
    // The panels open below their buttons, 300 and 290 wide
    gui->getAction(QStringLiteral("position"))->click();
    AppToolShellFixture::settle();
    QVERIFY(gui->getPanel(QStringLiteral("position"))->isVisible());
    QCOMPARE(gui->getPanel(QStringLiteral("position"))->getPanelRect().width(), 300);
    gui->getPanel(QStringLiteral("position"))->close();
    gui->getAction(QStringLiteral("add"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getPanel(QStringLiteral("add"))->getPanelRect().width(), 290);
    gui->getPanel(QStringLiteral("add"))->close();
    AppToolShellFixture::settle();

    // 388:16103 "Available when pages are selected in Thumbnails": the current page alone is no
    // selection - Replace is disabled and the place stays
    QVERIFY(tab->getView()->getExplicitlySelectedPages().empty());
    QVERIFY(!gui->getPanelRow(QStringLiteral("position-replace"))->isEnabled());
    gui->choosePosition(QStringLiteral("replace"));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getAction(QStringLiteral("position"))->text(), QStringLiteral("Position: After page 12"));

    // Page 12 chosen in Thumbnails (a click on the current page): a selection of one page
    tab->getView()->setSelectedPages({}, 11);
    AppToolShellFixture::settle();
    QCOMPARE(tab->getView()->getExplicitlySelectedPages(), std::vector<pdf::PDFInteger>({ 11 }));
    QVERIFY(gui->getPanelRow(QStringLiteral("position-replace"))->isEnabled());
    gui->getPanelRow(QStringLiteral("position-replace"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getAction(QStringLiteral("position"))->text(), QStringLiteral("Position: Replace pages 12"));
    QCOMPARE(gui->getStripHint()->text(), QStringLiteral("Page 12 is selected in Thumbnails and will be replaced by the inserted pages."));
    tab->getView()->setSelectedPages({});
    AppToolShellFixture::settle();
    QVERIFY(!gui->getPanelRow(QStringLiteral("position-replace"))->isEnabled());

    // Before page 12 by the row
    gui->getPanelRow(QStringLiteral("position-before"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getAction(QStringLiteral("position"))->text(), QStringLiteral("Position: Before page 12"));
    QCOMPARE(gui->getStrip()->getGap(), 11);

    // Pages 13 and 14 selected in Thumbnails: Replace is available, it replaces them
    tab->getView()->setSelectedPages({ 12, 13 });
    AppToolShellFixture::settle();
    QVERIFY(gui->getPanelRow(QStringLiteral("position-replace"))->isEnabled());
    gui->getPanelRow(QStringLiteral("position-replace"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getAction(QStringLiteral("position"))->text(), QStringLiteral("Position: Replace pages 13–14"));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Replace with 6 Pages"));
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("6 pages"), QStringLiteral("Replace 13–14"), QStringLiteral("48 → 52 pages") }));
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Insert Pages · 6 pages replace pages 13–14 · 48 → 52 pages"));

    // The strip 388:17167: no line, pages 13 and 14 with the caption "replaced" (the tiles 16 higher in all rows)
    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    QVERIFY(strip->getLineRect().isEmpty());
    QCOMPARE(strip->getReplacedPages(), std::vector<pdf::PDFInteger>({ 12, 13 }));
    QCOMPARE(H::inContent(strip, 0), QRect(3, 0, 85, 144));
    QCOMPARE(H::inContent(strip, 12), QRect(3, 4 * 148, 85, 144));
    QCOMPARE(H::inContent(strip, 13), QRect(91, 4 * 148, 85, 144));
    QCOMPARE(gui->getStripHint()->text(), QStringLiteral("Pages 13–14 are selected in Thumbnails and will be replaced by the inserted pages."));

    // Owner 2026-11-09 (388:17167): a replaced page has the amber badge (accent/amber, #C2410C in
    // the light theme) - not the red one of a removed page (Replaced of the page tile)
    {
        const QImage picture = strip->viewport()->grab().toImage();
        const qreal ratio = picture.devicePixelRatio();
        const QColor amber = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::AccentAmberIcon);
        const QColor red = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::AccentRedIcon);
        int amberCount = 0;
        int redCount = 0;
        const QRect replacedTile = strip->getTileRect(12);
        for (int y = int(replacedTile.top() * ratio); y < qMin(picture.height(), int((replacedTile.top() + 40) * ratio)); ++y)
        {
            for (int x = 0; x < qMin(picture.width(), int(replacedTile.right() * ratio)); ++x)
            {
                const QColor color = picture.pixelColor(x, y);
                const auto distance = [&color](const QColor& other) { return qAbs(color.red() - other.red()) + qAbs(color.green() - other.green()) + qAbs(color.blue() - other.blue()); };
                amberCount += distance(amber) < 40 ? 1 : 0;
                redCount += distance(red) < 40 ? 1 : 0;
            }
        }
        QVERIFY2(amberCount > 0 && redCount == 0, qPrintable(QStringLiteral("%1 %2").arg(amberCount).arg(redCount)));
    }

    // A click on the strip leaves Replace
    H::click(strip->viewport(), H::tilePoint(strip, 9, false));
    QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 10"));
    QVERIFY(gui->getStrip()->getReplacedPages().empty());
}

void AppToolInsertTest::closeQuestionNamesWhatIsLost()
{
    // RESCUX M7: the Discard button of the leave question names what its title names - the pages to insert, or the
    // sources while a source is being read and has no pages yet
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 4), 1);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    QVERIFY(!gui->hasUnsavedWork());

    gui->addFiles({ H::png(fixture.folder(), QStringLiteral("photo.png"), QSize(100, 80)) });
    QCOMPARE(gui->getInsertedPageCount(), pdf::PDFInteger(0));     // being read
    QVERIFY(gui->hasUnsavedWork());
    pdf::PDFAppToolCloseQuestion question = gui->getCloseQuestion();
    QCOMPARE(question.title, QStringLiteral("Discard the added sources?"));
    QCOMPARE(question.discardText, QStringLiteral("Discard Sources"));
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    AppToolShellFixture::settle();

    QCOMPARE(gui->getInsertedPageCount(), pdf::PDFInteger(1));
    question = gui->getCloseQuestion();
    QCOMPARE(question.title, QStringLiteral("Discard the page to insert?"));
    QCOMPARE(question.discardText, QStringLiteral("Discard Page"));

    gui->addBlankPages();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getInsertedPageCount(), pdf::PDFInteger(2));
    question = gui->getCloseQuestion();
    QCOMPARE(question.title, QStringLiteral("Discard the 2 pages to insert?"));
    QCOMPARE(question.discardText, QStringLiteral("Discard Pages"));
    QCOMPARE(question.keepText, QStringLiteral("Keep Inserting"));
    H::cancelDiscarding(shell);
    QVERIFY(!AppToolShellFixture::getShell(tab));
}

void AppToolInsertTest::blankPages()
{
    // 388:16811: Blank pages (Ctrl+Shift+I) - "New page 13", "New page 14", "blank · A4 portrait";
    // Count 2, Size "As page 12", the orientation of the page
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 48), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);

    QCOMPARE(gui->getPanelRow(QStringLiteral("add-blank"))->getShortcutText(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I).toString(QKeySequence::NativeText));
    gui->getCanvas()->setFocus();
    QTest::keyClick(gui->getCanvas(), Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
    AppToolShellFixture::settle();
    gui->addBlankPages();
    AppToolShellFixture::settle();

    const pdf::PDFAppInsertSourceModel* model = gui->getCanvas()->getModel();
    QCOMPARE(gui->getCanvas()->getHeaderLabel()->text(), QStringLiteral("Pages to insert · 2 blank pages"));
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(model->getRow(0)->label, QStringLiteral("New page 13"));
    QCOMPARE(model->getRow(1)->label, QStringLiteral("New page 14"));
    QCOMPARE(model->getRow(1)->caption, QStringLiteral("blank · A4 portrait"));
    // 388:17076: alone the blank pages lie on the stage without a card, the tiles 173 x 264 in
    // the size Small (the page 161 x 220), 8 apart, from the leading edge of the stage
    gui->setTileSize(pdf::PDFAppToolPageGrid::TileSize::Small);
    AppToolShellFixture::settle();
    pdf::PDFAppToolMergePageView* view = gui->getCanvas()->getPageView();
    QVERIFY(model->getGroups()[0].isPlain);
    QCOMPARE(view->getTileSize(0), QSize(173, 264));
    QCOMPARE(view->visualRect(model->index(0)), QRect(0, 0, 173, 264));
    QCOMPARE(view->visualRect(model->index(1)), QRect(181, 0, 173, 264));
    QCOMPARE(view->getContentHeight(), 264);
    // 388:16811 has no hint below the blank pages, and the toolbar button removing the selected
    // source (tb-remove-source 388:16916) is Disabled: the blank pages alone are no source card
    QVERIFY(gui->getCanvas()->getHintLabel()->isHidden());
    QToolButton* removeSource = gui->getAction(QStringLiteral("remove"));
    QVERIFY(removeSource);
    QVERIFY(!removeSource->isEnabled());
    // The page of the tile is the slot of the delegate scaled for the blank pages
    const pdf::PDFAppToolPageTileDelegate* delegate = qobject_cast<const pdf::PDFAppToolPageTileDelegate*>(gui->getCanvas()->getDelegate());
    QVERIFY(delegate);
    QCOMPARE(delegate->getTileContent(model->index(0), false).slotSize, QSize(161, 220));
    // With another source they have their card "Blank pages" as every source (no frame)
    gui->addFiles({ H::png(fixture.folder(), QStringLiteral("photo.png"), QSize(100, 80)) });
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QVERIFY(!model->getGroups()[0].isPlain);
    QVERIFY(!gui->getCanvas()->getHintLabel()->isHidden());
    // The cards of the sources: the selected one can be removed (388:15487)
    QVERIFY(removeSource->isEnabled());
    gui->setCurrentSource(QStringLiteral("blank"));
    AppToolShellFixture::settle();
    QVERIFY(removeSource->isEnabled());
    QCOMPARE(model->getGroups()[0].title, QStringLiteral("Blank pages"));
    QCOMPARE(view->getTileSize(0), QSize(173, 264));
    QCOMPARE(view->getTileSize(1), QSize(85, 128));
    const int headerHeight = model->getGroups()[0].tag.isEmpty() ? 15 : 21;
    QCOMPARE(view->visualRect(model->index(0)).topLeft(), QPoint(pdf::PDFAppToolMergePageView::CARD_PADDING_SIDE, view->getGroupRect(0).top() + 9 + headerHeight + 8));
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QVERIFY(model->getGroups()[0].isPlain);
    QVERIFY(!removeSource->isEnabled());
    gui->setCurrentSource(QStringLiteral("blank"));
    AppToolShellFixture::settle();
    QVERIFY(gui->getBlankSection()->isVisible());
    QVERIFY(!gui->getSourceSection()->isVisible());
    QCOMPARE(gui->getBlankSizeCombo()->currentText(), QStringLiteral("As page 12"));
    QCOMPARE(gui->getBlankNote()->text(), QStringLiteral("Same as page 12: A4, 210 × 297 mm."));
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("2 blank pages"), QStringLiteral("After page 12"), QStringLiteral("48 → 50 pages") }));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert 2 Pages"));
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Insert Pages · 2 pages after page 12 · 48 → 50 pages"));
    const QVariantMap parameters = gui->getRunParameters();
    QCOMPARE(parameters.value(QStringLiteral("inputs")).toString(), QStringLiteral("blank"));
    QCOMPARE(parameters.value(QStringLiteral("blankPages")).toLongLong(), 2);

    // Owner 2026-11-09 (388:16811): Orientation is enabled with "As page 12", which starts in the
    // orientation of page 12 (A4 portrait); Landscape turns its size - A4 landscape
    QWidget* orientation = shell->getRightPanel()->findChild<QWidget*>(QStringLiteral("insertBlankOrientation"));
    QVERIFY(orientation);
    QVERIFY(orientation->isEnabled());
    QCOMPARE(H::parameter(shell, "blankOrientation"), QStringLiteral("portrait"));
    QVERIFY(shell->getModel()->setValue(QStringLiteral("blankOrientation"), QStringLiteral("landscape")).isEmpty());
    AppToolShellFixture::settle();
    QCOMPARE(model->getRow(0)->caption, QStringLiteral("blank · A4 landscape"));
    QCOMPARE(gui->getBlankNote()->text(), QStringLiteral("Same as page 12: A4, 297 × 210 mm."));
    QCOMPARE(gui->getBlankSizeCombo()->currentText(), QStringLiteral("As page 12"));

    // Letter, landscape: the tiles say it
    const int letter = gui->getBlankSizeCombo()->findData(QStringLiteral("letter"));
    QVERIFY(letter > 0);
    gui->getBlankSizeCombo()->setCurrentIndex(letter);
    Q_EMIT gui->getBlankSizeCombo()->activated(letter);
    AppToolShellFixture::settle();
    QVERIFY(shell->getModel()->setValue(QStringLiteral("blankOrientation"), QStringLiteral("landscape")).isEmpty());
    AppToolShellFixture::settle();
    QCOMPARE(model->getRow(0)->caption, QStringLiteral("blank · Letter landscape"));

    // The removal of the source of the blank pages gives the count 0 and the drop zone
    gui->removeCurrentSource();
    AppToolShellFixture::settle();
    QCOMPARE(H::parameter(shell, "blankPages"), QStringLiteral("0"));
    QVERIFY(gui->getEmptyState());
}

void AppToolInsertTest::rangeFieldErrorsAndClicks()
{
    // K23: the ordered range of a source; the error of the core in the field and the Primary
    // button disabled; a click on a page of the card adds or takes away the page
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    pdf::PDFAppToolPageRangeField* field = gui->getRangeField();

    field->getField()->setFocus();
    field->getField()->selectAll();
    QTest::keyClicks(field->getField(), QStringLiteral("60"));
    AppToolShellFixture::settle();
    QCOMPARE(field->getStatusLabel()->text(), QStringLiteral("Page 60 does not exist – the document has 24 pages"));
    QVERIFY(field->getField()->isInvalid());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    // The model keeps the last valid range
    QCOMPARE(H::parameter(shell, "sourcePages"), QStringLiteral("1-5;"));

    field->getField()->selectAll();
    QTest::keyClicks(field->getField(), QStringLiteral("odd"));
    field->flush();
    AppToolShellFixture::settle();
    QCOMPARE(field->getStatusLabel()->text(), QStringLiteral("12 of 24 pages selected"));
    QCOMPARE(H::parameter(shell, "sourcePages"), QStringLiteral("odd;"));
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert 13 Pages"));

    // An empty Page range is no range
    field->getField()->selectAll();
    QTest::keyClick(field->getField(), Qt::Key_Delete);
    AppToolShellFixture::settle();
    QCOMPARE(field->getStatusLabel()->text(), QStringLiteral("Enter the pages, for example 1-5"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // A click on page 7 of the card: Page range "7" from All pages; then page 9 is added
    gui->setAllPages(true);
    AppToolShellFixture::settle();
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(gui->getCanvas()->getModel()->getGroups()[0].subtitle, QStringLiteral("all 24 pages"));
    gui->clickSourcePage(6, 0);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getRangeField()->getText(), QStringLiteral("7"));
    gui->clickSourcePage(8, 0);
    gui->clickSourcePage(7, 0);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getRangeField()->getText(), QStringLiteral("7, 9-8"));
    gui->clickSourcePage(8, 0);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getRangeField()->getText(), QStringLiteral("7-8"));
    QCOMPARE(gui->getCanvas()->getModel()->getRow(7)->state, pdf::PDFComponentPainter::PageTileState::Selected);
    QCOMPARE(gui->getCanvas()->getModel()->getRow(8)->state, pdf::PDFComponentPainter::PageTileState::Normal);
    QVERIFY(gui->getCanvas()->getModel()->getRow(8)->isDimmed);
    QVERIFY(!gui->getCanvas()->getModel()->getRow(7)->isDimmed);

    // A click on the card of the image selects the image: no section of a PDF
    gui->clickSourcePage(24, 1);
    AppToolShellFixture::settle();
    QVERIFY(!gui->getSourceSection()->isVisible());
    QCOMPARE(gui->getCanvas()->getModel()->getGroups()[1].tag, QStringLiteral("selected source"));
}

void AppToolInsertTest::sourcePassword()
{
    // 388:17789: a source protected by a password - "Protected by a password", the callout
    // Password required, "1 file needs attention", the Primary button Insert Pages disabled;
    // Enter Password… opens the dialog of Merge
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeNamedPages(fixture.path(QStringLiteral("Handbook.pdf")), 48, 100), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    const pdf::PDFAppToolInputList* list = gui->getSourceList();
    gui->addFiles({ AppDocumentSamples::userPassword(fixture.folder()), H::png(fixture.folder(), QStringLiteral("site_photo.png"), QSize(100, 80)) });
    QVERIFY(H::waitLoaded(list));
    const QString lockedId = list->getInput(0)->id;
    const QString lockedName = list->getInput(0)->name;
    gui->setCurrentSource(lockedId);
    AppToolShellFixture::settle();

    QCOMPARE(gui->getCanvas()->getHeaderLabel()->text(), QStringLiteral("Pages to insert · 1 file needs attention"));
    const pdf::PDFAppToolGroupedPageModel::Group& group = gui->getCanvas()->getModel()->getGroups()[0];
    QCOMPARE(group.subtitle, QStringLiteral("Protected by a password"));
    QCOMPARE(group.callout, pdf::PDFAppToolGroupedPageModel::GroupCallout::Locked);
    QCOMPARE(group.calloutTitle, QStringLiteral("Password required"));
    QCOMPARE(group.calloutText, QStringLiteral("%1 is encrypted. Enter its password to read the pages, or remove the file from the list.").arg(lockedName));
    QVERIFY(gui->getAttentionCallout()->isVisible());
    QCOMPARE(gui->getAttentionCallout()->getTitleLabel()->text(), QStringLiteral("1 file needs attention"));
    QCOMPARE(gui->getAttentionCallout()->getTextLabel()->text(), QStringLiteral("Insert Pages is available when every source can be read."));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert Pages"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("1 page"), QStringLiteral("After page 12"), QStringLiteral("–") }));
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Insert Pages · %1 is protected by a password").arg(lockedName));
    // The right panel of 388:17789 has the callout and Summary only (no section of the source)
    QVERIFY(!gui->getSourceSection()->isVisible());
    QVERIFY(!gui->getBlankSection()->isVisible());

    // The card of the source (388:18052): the icon file, "Protected by a password", the callout,
    // Enter Password… and Remove File 8 below it, 8 apart, 36 high; the card 142 high (the
    // callout of one line 55, the padding 9 / 11)
    QCOMPARE(group.iconName, QStringLiteral("file"));
    QCOMPARE(group.actions.size(), size_t(2));
    pdf::PDFAppToolMergePageView* view = gui->getCanvas()->getPageView();
    QPushButton* enter = view->getActionButton(lockedId, QStringLiteral("password"));
    QPushButton* remove = view->getActionButton(lockedId, QStringLiteral("remove"));
    QVERIFY(enter && remove);
    QCOMPARE(enter->text(), QStringLiteral("Enter Password…"));
    QCOMPARE(remove->text(), QStringLiteral("Remove File"));
    QVERIFY(enter->isVisible() && remove->isVisible());
    // (the selected source has its Tag "selected source": the header 21 instead of 15, 378:1595)
    const QRect card = view->getGroupRect(0);
    const int tagHeight = group.tag.isEmpty() ? 0 : 21 - 15;
    QCOMPARE(card.height(), 142 + tagHeight);
    QCOMPARE(enter->geometry().topLeft(), card.topLeft() + QPoint(11, 95 + tagHeight));
    QCOMPARE(enter->height(), 36);
    QCOMPARE(remove->geometry().left(), enter->geometry().right() + 1 + 8);
    QCOMPARE(remove->geometry().top(), enter->geometry().top());
    // The image source has no buttons
    QVERIFY(!view->getActionButton(list->getInput(1)->id, QStringLiteral("remove")));

    // Enter Password…: the dialog; the right password reads the pages without an undo step
    QTest::mouseClick(enter, Qt::LeftButton);
    AppToolShellFixture::settle();
    pdf::PDFAppPasswordDialog* dialog = gui->getPasswordDialog();
    QVERIFY(dialog);
    QTest::keyClicks(dialog->getPasswordField(), AppDocumentSamples::getUserPassword());
    dialog->getUnlockButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([list, lockedId]() { return list->findInput(lockedId)->state == pdf::PDFAppToolInputState::Ready; }));
    AppToolShellFixture::settle();
    QVERIFY(!gui->getAttentionCallout()->isVisible());
    const int pages = int(list->findInput(lockedId)->pageCount) + 1;
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert %1 Pages").arg(pages));
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    // The card has its pages now, no buttons
    QVERIFY(!view->getActionButton(lockedId, QStringLiteral("password")));

    // Remove File of the card of a locked source removes it by one undo step
    QVERIFY(QDir(fixture.folder()).mkpath(QStringLiteral("third")));
    gui->addFiles({ AppDocumentSamples::userPassword(QDir(fixture.folder()).filePath(QStringLiteral("third"))) });
    QVERIFY(H::waitLoaded(list));
    const QString thirdId = list->getInput(2)->id;
    QPushButton* removeThird = view->getActionButton(thirdId, QStringLiteral("remove"));
    QVERIFY(removeThird);
    QPointer<QPushButton> removeGuard(removeThird);
    QTest::mouseClick(removeThird, Qt::LeftButton);
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 2);
    QVERIFY(list->isParked(thirdId));
    QVERIFY(!removeGuard);
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 3);
    QVERIFY(view->getActionButton(thirdId, QStringLiteral("password")));
    shell->getModel()->redo();
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 2);

    // Remove File of the dialog of a second locked source removes it by one undo step
    QVERIFY(QDir(fixture.folder()).mkpath(QStringLiteral("second")));
    gui->addFiles({ AppDocumentSamples::userPassword(QDir(fixture.folder()).filePath(QStringLiteral("second"))) });
    QVERIFY(H::waitLoaded(list));
    const QString secondId = list->getInput(2)->id;
    gui->openPasswordDialog(secondId);
    QVERIFY(gui->getPasswordDialog());
    gui->getPasswordDialog()->getRemoveButton()->click();
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 2);
    QVERIFY(list->isParked(secondId));
}

void AppToolInsertTest::emptyStateAndOpenDocuments()
{
    // 398:28602: "Choose what to insert", Add Files…, Blank Pages, the open documents with the Tag
    // "unsaved changes" (K24), Summary "–" / "48 pages"
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* invoice = H::openReady(fixture, H::writeNamedPages(fixture.path(QStringLiteral("Invoice.pdf")), 3, 400));
    QVERIFY(invoice);
    // An unsaved change of Invoice.pdf: its snapshot is inserted
    {
        pdf::PDFDocument changed = *invoice->getDocument()->getDocument();
        const pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(std::move(changed)));
        QVERIFY(invoice->getDocument()->commit(pdf::PDFModifiedDocument(pointer, invoice->getDocument()->getOptionalContentActivity(), pdf::PDFModifiedDocument::Reset), QStringLiteral("Change"),
                                                invoice->getDocument()->getVersion(), pdf::PDFAppChangeSource::User));
        QVERIFY(invoice->getDocument()->isModified());
    }
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeNamedPages(fixture.path(QStringLiteral("Handbook.pdf")), 48, 100), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);

    pdf::PDFAppInsertEmptyState* empty = gui->getEmptyState();
    QVERIFY(empty && empty->isVisible());
    QCOMPARE(empty->getTitleLabel()->text(), QStringLiteral("Choose what to insert"));
    QCOMPARE(empty->getTextLabel()->text(), QStringLiteral("PDF documents and images. Drop them here, or onto a place between two thumbnails."));
    QCOMPARE(empty->getPrimaryButton()->text(), QStringLiteral("Add Files…"));
    QCOMPARE(empty->getSecondaryButton()->text(), QStringLiteral("Blank Pages"));
    QCOMPARE(empty->getCard()->width(), 540);
    QVERIFY(!gui->getCanvas()->getHeaderLabel()->isVisible());
    const std::vector<QPushButton*> addButtons = empty->getAddButtons();
    QCOMPARE(addButtons.size(), size_t(1));
    QVERIFY(empty->findChild<pdf::PDFTag*>(QStringLiteral("insertEmptyUnsavedTag")));
    QCOMPARE(empty->findChild<pdf::PDFTag*>(QStringLiteral("insertEmptyUnsavedTag"))->text(), QStringLiteral("unsaved changes"));

    // tab-1 398:29243 (the row shared with Manage 409:32954 and Merge 378:1851): 482 x 52, the tile
    // 30 at 8, 11, the name at 48 with the Tag 6 after it, the name in the middle of the line of
    // the Tag (3 below its top, 398:29246) and the line of the numbers 19 below the name
    // (398:29249 at 22), the Secondary "+ Add" 86 x 36 at 388, 8
    {
        const pdf::PDFAppToolOpenDocumentRow* row = empty->findChild<pdf::PDFAppToolOpenDocumentRow*>(QStringLiteral("insertEmptyDocument-") + invoice->getDocument()->getId());
        QVERIFY(row);
        QCOMPARE(row->size(), QSize(482, 52));
        QCOMPARE(row->findChild<pdf::PDFIconBadge*>()->geometry(), QRect(8, 11, 30, 30));
        QCOMPARE(row->getNameLabel()->x(), 48);
        QCOMPARE(row->getNameLabel()->text(), QStringLiteral("Invoice.pdf"));
        QCOMPARE(row->getTag()->x() - (row->getNameLabel()->geometry().right() + 1), 6);
        QCOMPARE(row->getNameLabel()->y() - row->getTag()->y(), 3);
        QCOMPARE(row->getDetailsLabel()->y() - row->getNameLabel()->y(), 19);
        QCOMPARE(row->getAddButton()->geometry(), QRect(388, 8, 86, 36));
        QCOMPARE(row->getAddButton(), addButtons.front());
    }
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("–"), QStringLiteral("After page 12"), QStringLiteral("48 pages") }));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert Pages"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Insert Pages · choose what to insert after page 12 of Handbook.pdf"));

    // The menu Add (388:16103): Invoice.pdf "3 pages · unsaved state is used"
    pdf::PDFTileRow* documentRow = nullptr;
    for (pdf::PDFTileRow* row : gui->getPanel(QStringLiteral("add"))->findChildren<pdf::PDFTileRow*>())
    {
        documentRow = row->objectName().startsWith(QStringLiteral("insertOpenDocument-")) ? row : documentRow;
    }
    QVERIFY(documentRow);
    QCOMPARE(documentRow->getTitle(), QStringLiteral("Invoice.pdf"));
    QCOMPARE(documentRow->getDescription(), QStringLiteral("3 pages · unsaved state is used"));

    // Add of the open document: its snapshot is the source
    addButtons.front()->click();
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QCOMPARE(gui->getSourceList()->getCount(), 1);
    QCOMPARE(gui->getSourceList()->getInput(0)->kind, pdf::PDFAppToolInputKind::OpenTab);
    QVERIFY(gui->getSourceList()->getInput(0)->isModified);
    QVERIFY(!gui->getEmptyState());
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert 3 Pages"));
    QVERIFY(!documentRow->isEnabled());
}

void AppToolInsertTest::insertRunToDialog()
{
    // 388:18134: Pages inserted - "6 pages after page 12", "54 pages (was 48)"; Keep in this tab
    // gives the document the pages at their place
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);

    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    pdf::PDFAppToolResultDialog* dialog = shell->getResultDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->findChild<pdf::PDFLabel*>(QStringLiteral("toolResultTitle"))->text(), QStringLiteral("Pages inserted"));
    QCOMPARE(dialog->getFacts()->getKey(0), QStringLiteral("Inserted"));
    QCOMPARE(dialog->getFacts()->getValue(0), QStringLiteral("6 pages after page 12"));
    QCOMPARE(dialog->getFacts()->getKey(1), QStringLiteral("Document"));
    QCOMPARE(dialog->getFacts()->getValue(1), QStringLiteral("54 pages (was 48)"));
    QCOMPARE(dialog->getSelectedChoice(), pdf::PDFAppToolResultDialog::Choice::Keep);
    // Nothing can be changed below the dialog
    QVERIFY(!gui->getStrip()->isEnabled());
    QVERIFY(!gui->getAction(QStringLiteral("add"))->isEnabled());

    QPointer<PDFDocumentToolShell> guard(shell);
    dialog->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([&guard]() { return !guard || guard->getState() == PDFDocumentToolShell::State::Closed; }));
    AppToolShellFixture::settle();

    // The pages: 1-12 of the document, 1-5 of Annex_A (300 + n wide), the image, 13-48
    const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
    QCOMPARE(document->getCatalog()->getPageCount(), size_t(54));
    QCOMPARE(qRound(document->getCatalog()->getPage(11)->getMediaBox().width()), 112);
    QCOMPARE(qRound(document->getCatalog()->getPage(12)->getMediaBox().width()), 301);
    QCOMPARE(qRound(document->getCatalog()->getPage(16)->getMediaBox().width()), 305);
    QCOMPARE(qRound(document->getCatalog()->getPage(18)->getMediaBox().width()), 113);
}

void AppToolInsertTest::undoOfSources()
{
    // The values of the sources are one undo step of each change; Undo parks a source (no second
    // reading), Redo takes it back
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    const pdf::PDFAppToolInputList* list = gui->getSourceList();
    const int readings = list->getStartedReadingCount();

    gui->removeCurrentSource();
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 1);
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert 1 Page"));
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 2);
    QCOMPARE(gui->getCanvas()->getModel()->getGroups()[0].subtitle, QStringLiteral("5 of 24 pages · range 1-5"));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Insert 6 Pages"));
    shell->getModel()->redo();
    AppToolShellFixture::settle();
    QCOMPARE(list->getCount(), 1);
    QCOMPARE(list->getStartedReadingCount(), readings);
}

void AppToolInsertTest::addImageFrame()
{
    // 388:18837: two images after page 12 - a landscape and a portrait one on "Same as page 12"
    // (A4): Orientation follows each image (5.8: Auto)
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 48), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::ADD_IMAGE_ID);
    PDFAppAddImageToolGUI* gui = H::gui<PDFAppAddImageToolGUI>(shell);
    QVERIFY(gui);
    gui->addFiles({ H::png(fixture.folder(), QStringLiteral("site_photo.png"), QSize(403, 302)), H::png(fixture.folder(), QStringLiteral("signature.png"), QSize(124, 175)) });
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    gui->setCurrentSource(gui->getSourceList()->getInput(0)->id);
    AppToolShellFixture::settle();

    // The toolbar 388:18837: Add Images, Rotate, Remove, Position, Page; Add 2 Pages
    QCOMPARE(gui->getAction(QStringLiteral("add"))->text(), QStringLiteral("Add Images"));
    QCOMPARE(gui->getAction(QStringLiteral("position"))->text(), QStringLiteral("Position: After page 12"));
    QCOMPARE(gui->getAction(QStringLiteral("pageSize"))->text(), QStringLiteral("Page: Same as page 12"));
    QVERIFY(gui->getAction(QStringLiteral("rotateLeft")));
    QVERIFY(!gui->getAction(QStringLiteral("thumbnailSize")));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Add 2 Pages"));
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());

    // K36: no Replace, no descriptions in Position (388:19607)
    QVERIFY(!gui->getPanelRow(QStringLiteral("position-replace")));
    QVERIFY(gui->getPanelRow(QStringLiteral("position-after"))->getDescription().isEmpty());
    // Page 388:19607
    QCOMPARE(gui->getPanelRow(QStringLiteral("page-same-as-page"))->getTitle(), QStringLiteral("Same as page 12"));
    QCOMPARE(gui->getPanelRow(QStringLiteral("page-same-as-page"))->getDescription(), QStringLiteral("A4 · 210 × 297 mm"));
    QCOMPARE(gui->getPanelRow(QStringLiteral("page-fit-to-image"))->getDescription(), QStringLiteral("The page is as large as the image with its margins"));
    QCOMPARE(gui->getPanelRow(QStringLiteral("page-a3"))->getDescription(), QStringLiteral("297 × 420 mm"));
    QCOMPARE(gui->getPanelRow(QStringLiteral("page-letter"))->getDescription(), QStringLiteral("216 × 279 mm"));
    QCOMPARE(gui->getPanelRow(QStringLiteral("page-custom"))->getDescription(), QStringLiteral("Width and height appear in Page layout"));
    QVERIFY(gui->getPanelRow(QStringLiteral("page-same-as-page"))->isChecked());
    QCOMPARE(gui->getPanelRow(QStringLiteral("add-images"))->getTitle(), QStringLiteral("Image files…"));
    QCOMPARE(gui->getPanelRow(QStringLiteral("add-paste"))->getTitle(), QStringLiteral("Paste from clipboard"));

    // sidebar-left: Images "2 images · …", the rows, then the position (K57: the same strip)
    QCOMPARE(gui->getImagesPanel()->getTitleLabel()->text(), QStringLiteral("Images"));
    QVERIFY(gui->getImagesPanel()->getSubtitleLabel()->text().startsWith(QStringLiteral("2 images · ")));
    const std::vector<pdf::PDFAppToolInputRow*> rows = gui->getImagesPanel()->getRows();
    QCOMPARE(rows.size(), size_t(2));
    QVERIFY(rows[0]->getContent().firstLine.startsWith(QStringLiteral("403 × 302 px · ")));
    QCOMPARE(rows[0]->getContent().secondLine, QStringLiteral("New page 13 · A4 landscape"));
    QCOMPARE(rows[1]->getContent().secondLine, QStringLiteral("New page 14 · A4 portrait"));
    // RS3FIGMA M10 (thumb 336:2128 as Images to PDF): the rows show the pictures of the images,
    // decoded in the pool, the longer side at most 128 pixels (403 x 302 -> 128 x 96)
    QVERIFY(AppToolShellFixture::waitFor([gui]()
    {
        const std::vector<pdf::PDFAppToolInputRow*> shownRows = gui->getImagesPanel()->getRows();
        return shownRows.size() == 2 && !shownRows[0]->getContent().thumbnail.isNull() && !shownRows[1]->getContent().thumbnail.isNull();
    }));
    QVERIFY(gui->getImagesPanel()->getRows()[0]->getContent().hasThumbnail);
    QCOMPARE(gui->getImagesPanel()->getRows()[0]->getContent().thumbnail.width(), 128);
    QVERIFY(qAbs(gui->getImagesPanel()->getRows()[0]->getContent().thumbnail.height() - 96) <= 1);
    QCOMPARE(gui->getImagesPanel()->getRows()[1]->getContent().thumbnail.height(), 128);
    QCOMPARE(gui->getThumbnailCache()->getPendingCount(), 0);
    QVERIFY(gui->getStrip());
    QVERIFY(H::inWindow(gui->getStrip()).top() > H::inWindow(gui->getImagesPanel()).top());
    QCOMPARE(gui->getStrip()->getGap(), 12);

    // The canvas: "New pages · 2", the pages with their images (PDFAppImagePagePreview)
    pdf::PDFAppAddImageCanvas* canvas = gui->getCanvas();
    QCOMPARE(canvas->getHeaderLabel()->text(), QStringLiteral("New pages · 2"));
    const std::vector<pdf::PDFAppAddImagePageCard*> cards = canvas->getCards();
    QCOMPARE(cards.size(), size_t(2));
    QCOMPARE(cards[0]->getTitleLabel()->text(), QStringLiteral("New page 13"));
    QCOMPARE(cards[0]->getCaptionLabel()->text(), QStringLiteral("site_photo.png · A4 landscape"));
    QVERIFY(cards[0]->isSelected());
    QCOMPARE(cards[1]->getCaptionLabel()->text(), QStringLiteral("signature.png · A4 portrait"));
    // 5.8: Fit 403 × 302 on A4 landscape with 10 mm: the area 813.9 × 566.6 points, the image
    // fitted by its height
    const QSizeF pageSize = cards[0]->getPreview()->getPageSize();
    QVERIFY(qAbs(pageSize.width() - 841.89) < 0.5 && qAbs(pageSize.height() - 595.276) < 0.5);
    QCOMPARE(canvas->getHintLabel()->text(), QStringLiteral("Orientation follows each image. The image is fitted inside the margins and keeps its proportions."));

    // sidebar-right: Page layout and Summary
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("2"), QStringLiteral("After page 12"), QStringLiteral("A4, as page 12"), QStringLiteral("48 → 50 pages") }));
    QVERIFY(!gui->getSizeFields()->isVisible());
    QVERIFY(gui->getAnchorField());
    QCOMPARE(gui->getNote()->text(), QStringLiteral("Looking for something else? Images to PDF creates a new document from images. Edit Content places a picture onto an existing page."));
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Add Image as Page · 2 new pages after page 12 · 48 → 50 pages"));

    // Rotate Right turns the selected image: the page is portrait (Auto), the Tag "rotated 90°"
    gui->rotateRight();
    AppToolShellFixture::settle();
    QCOMPARE(H::parameter(shell, "turns"), QStringLiteral("90,"));
    QCOMPARE(gui->getImagesPanel()->getRows()[0]->getContent().secondLine, QStringLiteral("New page 13 · A4 portrait"));
    QCOMPARE(gui->getImagesPanel()->getRows()[0]->getContent().tag, QStringLiteral("rotated 90°"));
    // M10: the thumbnail of the row is turned with the image
    QCOMPARE(gui->getImagesPanel()->getRows()[0]->getContent().thumbnail.height(), 128);
    QVERIFY(qAbs(gui->getImagesPanel()->getRows()[0]->getContent().thumbnail.width() - 96) <= 1);

    // Custom: Width and Height appear in Page layout
    QVERIFY(shell->getModel()->setValue(QStringLiteral("pageSize"), QStringLiteral("custom")).isEmpty());
    AppToolShellFixture::settle();
    QVERIFY(gui->getSizeFields()->isVisible());
    QCOMPARE(gui->getAction(QStringLiteral("pageSize"))->text(), QStringLiteral("Page: Custom"));
}

void AppToolInsertTest::addImageEmptyAndRules()
{
    // 388:19253: "Add the images", Choose Images…, "No images yet", Add Pages disabled; K41: a PDF
    // is no image (it stays as Unsupported, the Primary button disabled)
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 48), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::ADD_IMAGE_ID);
    PDFAppAddImageToolGUI* gui = H::gui<PDFAppAddImageToolGUI>(shell);
    QVERIFY(gui);

    pdf::PDFAppInsertEmptyState* empty = gui->getEmptyState();
    QVERIFY(empty);
    QCOMPARE(empty->getTitleLabel()->text(), QStringLiteral("Add the images"));
    QCOMPARE(empty->getTextLabel()->text(), QStringLiteral("Each image becomes a new page of Handbook.pdf. Drop image files here or paste a picture with %1.").arg(QKeySequence(QKeySequence::Paste).toString(QKeySequence::NativeText)));
    QCOMPARE(empty->getPrimaryButton()->text(), QStringLiteral("Choose Images…"));
    QVERIFY(!empty->getSecondaryButton());
    QVERIFY(empty->getAddButtons().empty());
    QCOMPARE(gui->getImagesPanel()->getSubtitleLabel()->text(), QStringLiteral("No images yet"));
    QCOMPARE(H::values(gui->getSummary()), QStringList({ QStringLiteral("–"), QStringLiteral("After page 12"), QStringLiteral("A4, as page 12"), QStringLiteral("48 pages") }));
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Add Pages"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QCOMPARE(shell->getStatusMessage(), QStringLiteral("Add Image as Page · choose the images that become new pages of Handbook.pdf"));

    // Choose Images… opens the dialog of the files
    const QString image = H::png(fixture.folder(), QStringLiteral("a.png"), QSize(60, 40));
    pdf::PDFAppFileDialogs::setOpenFilesHandler([image](QWidget*, const QString&) { return QStringList(image); });
    {
        // A0: the files come from the event loop
        const pdftest::NestedEventLoopGuard loopGuard;
        empty->getPrimaryButton()->click();
        AppToolShellFixture::settle();
    }
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QCOMPARE(gui->getSourceList()->getCount(), 1);
    QCOMPARE(shell->getToolbar()->getConfirmText(), QStringLiteral("Add 1 Page"));

    // A PDF: Unsupported, the reason in its row, the Primary button disabled
    gui->addFiles({ H::writeA4(fixture.path(QStringLiteral("notes.pdf")), 1) });
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QCOMPARE(gui->getSourceList()->getInput(1)->state, pdf::PDFAppToolInputState::Unsupported);
    QCOMPARE(gui->getImagesPanel()->getRows()[1]->getContent().firstLine, QStringLiteral("Add Image as Page takes images – insert PDF files with Insert Pages"));
    QCOMPARE(gui->getImagesPanel()->getRows()[1]->getContent().linkText, QStringLiteral("Remove file"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // Ctrl+V pastes the image of the clipboard (388:19607)
    QImage pasted(30, 20, QImage::Format_RGB32);
    pasted.fill(Qt::red);
    QApplication::clipboard()->setImage(pasted);
    gui->getCanvas()->setFocus();
    QTest::keyClick(gui->getCanvas(), Qt::Key_V, Qt::ControlModifier);
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    QCOMPARE(gui->getSourceList()->getCount(), 3);
    QCOMPARE(gui->getSourceList()->getInput(2)->kind, pdf::PDFAppToolInputKind::Clipboard);
}

void AppToolInsertTest::addImageRunToDialog()
{
    // 388:20121: Pages added - New pages "2 images after page 12", "50 pages (was 48)"
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 48), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::ADD_IMAGE_ID);
    PDFAppAddImageToolGUI* gui = H::gui<PDFAppAddImageToolGUI>(shell);
    QVERIFY(gui);
    gui->addFiles({ H::png(fixture.folder(), QStringLiteral("site_photo.png"), QSize(403, 302)), H::png(fixture.folder(), QStringLiteral("signature.png"), QSize(124, 175)) });
    QVERIFY(H::waitLoaded(gui->getSourceList()));

    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    pdf::PDFAppToolResultDialog* dialog = shell->getResultDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->findChild<pdf::PDFLabel*>(QStringLiteral("toolResultTitle"))->text(), QStringLiteral("Pages added"));
    QCOMPARE(dialog->getFacts()->getKey(0), QStringLiteral("New pages"));
    QCOMPARE(dialog->getFacts()->getValue(0), QStringLiteral("2 images after page 12"));
    QCOMPARE(dialog->getFacts()->getValue(1), QStringLiteral("50 pages (was 48)"));

    QPointer<PDFDocumentToolShell> guard(shell);
    dialog->getConfirmButton()->click();
    QVERIFY(AppToolShellFixture::waitFor([&guard]() { return !guard || guard->getState() == PDFDocumentToolShell::State::Closed; }));
    AppToolShellFixture::settle();
    const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
    QCOMPARE(document->getCatalog()->getPageCount(), size_t(50));
    // Page 13: A4 landscape, page 14: A4 portrait
    const QRectF landscape = document->getCatalog()->getPage(12)->getMediaBox();
    const QRectF portrait = document->getCatalog()->getPage(13)->getMediaBox();
    QVERIFY(qAbs(landscape.width() - 841.89) < 0.5 && qAbs(landscape.height() - 595.276) < 0.5);
    QVERIFY(qAbs(portrait.width() - 595.276) < 0.5 && qAbs(portrait.height() - 841.89) < 0.5);
}

void AppToolInsertTest::builderElements()
{
    // R1 d: the elements of package C bound to parameters - the switch of an Enum parameter and the
    // field of a Text parameter (one undo step, Undo shown; an error disables the Primary button)
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 48), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    gui->addBlankPages();
    AppToolShellFixture::settle();

    QWidget host;
    pdf::PDFAppToolPanelBuilder builder(gui, &host, Qt::Vertical, 8);
    pdf::PDFAppToolChoiceSwitch* choice = builder.addChoiceSwitch(QStringLiteral("blankOrientation"), QStringLiteral("Orientation"));
    QVERIFY(choice);
    QCOMPARE(choice->getOptionIds(), QStringList({ QStringLiteral("portrait"), QStringLiteral("landscape") }));
    QCOMPARE(choice->getChoice(), QStringLiteral("portrait"));
    choice->getButton(QStringLiteral("landscape"))->click();
    AppToolShellFixture::settle();
    QCOMPARE(H::parameter(shell, "blankOrientation"), QStringLiteral("landscape"));
    shell->getModel()->undo();
    AppToolShellFixture::settle();
    QCOMPARE(choice->getChoice(), QStringLiteral("portrait"));

    pdf::PDFAppToolPageRangeField* field = builder.addPageRangeField(QStringLiteral("sourcePages"), QStringLiteral("Pages"), QStringLiteral("Examples: 2-4"));
    QVERIFY(field);
    QCOMPARE(field->getExamplesLabel()->text(), QStringLiteral("Examples: 2-4"));
    QCOMPARE(field->getPageCount(), 48);
    QVERIFY(shell->getToolbar()->getConfirmButton()->isEnabled());
    field->getField()->setFocus();
    QTest::keyClicks(field->getField(), QStringLiteral("49"));
    AppToolShellFixture::settle();
    QCOMPARE(field->getError(), QStringLiteral("Page 49 does not exist – the document has 48 pages"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    field->getField()->clear();
    QTest::keyClicks(field->getField(), QStringLiteral("2-4"));
    field->flush();
    AppToolShellFixture::settle();
    QCOMPARE(H::parameter(shell, "sourcePages"), QStringLiteral("2-4"));
    QCOMPARE(field->getStatusLabel()->text(), QStringLiteral("3 of 48 pages selected"));
}

void AppToolInsertTest::tileDelegateMarks()
{
    // The marks of the tile delegate from the roles of any model (R1 b, K45): a muted page is
    // drawn at 35 % over the color below the tiles (388:15756: the lines #9CA3AF of the dimmed
    // pages become #DCDFE3 on the white card), SlotScaleRole makes the slot larger (388:16811),
    // a caption adds its line (16, as 389:20177), HueRole gives the dot
    QStandardItemModel model;
    QStandardItem* item = new QStandardItem(QStringLiteral("6"));
    QPixmap black(73, 100);
    black.fill(Qt::black);
    item->setData(black, pdf::PDFComponentRoles::PixmapRole);
    item->setData(QSizeF(73, 100), pdf::PDFComponentRoles::PageSizeRole);
    model.appendRow(item);

    pdf::PDFAppToolPageTileDelegate delegate(nullptr);
    delegate.setSlotSize(QSize(73, 100));
    delegate.setBackgroundColor(pdf::PDFThemeColors::BgSurface);
    QStyleOptionViewItem option;
    option.direction = Qt::LeftToRight;
    option.state = QStyle::State_Enabled;
    option.rect = QRect(QPoint(0, 0), delegate.sizeHint(option, model.index(0, 0)));
    QCOMPARE(option.rect.size(), QSize(85, 128));

    const QColor surface = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BgSurface);
    const auto pageCenter = [&]()
    {
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(surface);
        QPainter painter(&image);
        delegate.paint(&painter, option, model.index(0, 0));
        painter.end();
        const QRectF page = delegate.getMarkRects(option, model.index(0, 0)).page;
        return image.pixelColor(page.center().toPoint());
    };
    QCOMPARE(pageCenter(), QColor(Qt::black));
    item->setData(true, pdf::PDFAppToolPageTileDelegate::DimmedRole);
    const QColor dimmed = pageCenter();
    QVERIFY2(qAbs(dimmed.red() - qRound(surface.red() * 0.65)) <= 2, qPrintable(dimmed.name()));
    QVERIFY2(qAbs(dimmed.blue() - qRound(surface.blue() * 0.65)) <= 2, qPrintable(dimmed.name()));

    // A blank page shows the border of its paper (388:17078 border/strong), only with the role
    QStandardItem* blank = new QStandardItem(QStringLiteral("New page 13"));
    blank->setData(QSizeF(73, 100), pdf::PDFComponentRoles::PageSizeRole);
    model.appendRow(blank);
    const auto pageEdge = [&]()
    {
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(surface);
        QPainter painter(&image);
        delegate.paint(&painter, option, model.index(1, 0));
        painter.end();
        const QRectF page = delegate.getMarkRects(option, model.index(1, 0)).page;
        return image.pixelColor(QPoint(int(page.left()), int(page.center().y())));
    };
    const QColor border = pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BorderStrong);
    QVERIFY(pageEdge() != border);
    blank->setData(true, pdf::PDFAppToolPageTileDelegate::PaperBorderRole);
    QCOMPARE(pageEdge(), border);

    // The larger slot and the caption
    item->setData(2.2, pdf::PDFAppToolPageTileDelegate::SlotScaleRole);
    QCOMPARE(delegate.sizeHint(option, model.index(0, 0)), QSize(173, 248));
    item->setData(QStringLiteral("blank · A4 portrait"), pdf::PDFComponentRoles::SubtitleRole);
    QCOMPARE(delegate.sizeHint(option, model.index(0, 0)), QSize(173, 264));

    // The dot of HueRole in front of the label, none without the role
    option.rect = QRect(QPoint(0, 0), delegate.sizeHint(option, model.index(0, 0)));
    QVERIFY(delegate.getMarkRects(option, model.index(0, 0)).dot.isEmpty());
    item->setData(int(pdf::PDFAccentHue::Blue), pdf::PDFComponentRoles::HueRole);
    const QRectF dot = delegate.getMarkRects(option, model.index(0, 0)).dot;
    QCOMPARE(dot.size(), QSizeF(pdf::PDFAppToolPageTileDelegate::DOT_SIZE, pdf::PDFAppToolPageTileDelegate::DOT_SIZE));
    QVERIFY(dot.top() > delegate.getMarkRects(option, model.index(0, 0)).page.bottom());
}

void AppToolInsertTest::themesDirectionAndScale()
{
    // No color of the system in the parts, both themes, right-to-left (the strip flows from the
    // right; the page geometry - the anchor of the image - is never mirrored), 1x and 2x
    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
        {
            QApplication::setLayoutDirection(direction);
            AppToolShellFixture fixture(QSize(1440, 960));
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            pdf::PDFAppDocumentTab* tab = nullptr;
            PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
            PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
            QVERIFY(gui);
            for (const qreal ratio : { 1.0, 2.0 })
            {
                QCOMPARE(AppToolShellFixture::countLeakPixels(AppToolShellFixture::render(fixture.window, ratio)), 0);
            }

            // 388:15601 mirrored: page 10 at the right edge behind the margin of the line (3), the line at the
            // right edge of its row, the scroll bar at the left side of the pages
            pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
            const int width = strip->viewport()->width();
            QCOMPARE(width, 267);
            QVERIFY(strip->verticalScrollBar()->isVisible());
            QCOMPARE(H::inWindow(strip->verticalScrollBar()).left() < H::inWindow(strip->viewport()).left(), direction == Qt::RightToLeft);
            if (direction == Qt::RightToLeft)
            {
                QCOMPARE(strip->getTileRect(9).right(), width - 1 - 3);
                QCOMPARE(strip->getLineRect().right(), width - 1);
                QVERIFY(strip->getTileRect(10).left() < strip->getTileRect(9).left());
                // Right moves the line backward in the flow from the right: after page 11
                strip->setFocus();
                QTest::keyClick(strip, Qt::Key_Right);
                AppToolShellFixture::settle();
                QCOMPARE(gui->getPositionValueText(), QStringLiteral("After page 11"));
            }
            else
            {
                QCOMPARE(strip->getTileRect(9).left(), 3);
            }
            H::cancelDiscarding(shell);

            // Add Image: the anchor Top left keeps the image at the left edge of the page
            shell = fixture.openTool(tab, H::ADD_IMAGE_ID);
            PDFAppAddImageToolGUI* addImage = H::gui<PDFAppAddImageToolGUI>(shell);
            QVERIFY(addImage);
            addImage->addFiles({ H::png(fixture.folder(), QStringLiteral("small.png"), QSize(100, 80)) });
            QVERIFY(H::waitLoaded(addImage->getSourceList()));
            QVERIFY(shell->getModel()->setValues({ { QStringLiteral("imageScaling"), QStringLiteral("original-size") }, { QStringLiteral("anchor"), QStringLiteral("top-left") } }).isEmpty());
            AppToolShellFixture::settle();
            pdf::PDFAppImagePagePreview* preview = addImage->getCanvas()->getCards().front()->getPreview();
            const QRectF page = preview->getPageRect();
            const QRectF image = preview->getImageRect();
            const double margin = 10.0 * 72.0 / 25.4 * preview->getScale();
            QVERIFY(qAbs(image.left() - page.left() - margin) < 1.0);
            QVERIFY(qAbs(image.top() - page.top() - margin) < 1.0);
            for (const qreal ratio : { 1.0, 2.0 })
            {
                QCOMPARE(AppToolShellFixture::countLeakPixels(AppToolShellFixture::render(fixture.window, ratio)), 0);
            }
            H::cancelDiscarding(shell);
        }
    }
}

void AppToolInsertTest::languageChange()
{
    // The parts are built again with the translated texts; the sources and the place stay
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    const pdf::PDFAppToolInputList* list = gui->getSourceList();

    pdftest::InsertTestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    AppToolShellFixture::settle();
    QVERIFY(gui->getStripHint()->text().startsWith(QStringLiteral("[T] ")));
    QVERIFY(gui->getCanvas()->getHeaderLabel()->text().startsWith(QStringLiteral("[T] ")));
    QCOMPARE(gui->getSourceList(), list);
    QCOMPARE(list->getCount(), 2);
    QCOMPARE(gui->getRangeField()->getText(), QStringLiteral("1-5"));
    QCOMPARE(gui->getStrip()->getGap(), 12);
    QCoreApplication::removeTranslator(&translator);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getCanvas()->getHeaderLabel()->text(), QStringLiteral("Pages to insert · 6 pages from 2 files"));
}

void AppToolInsertTest::deletedWithToolOpen()
{
    // The tab deleted while a source is read, while the password dialog is open, with a click of
    // the strip queued
    for (int variant = 0; variant < 3; ++variant)
    {
        AppToolShellFixture fixture(QSize(1440, 960));
        pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("doc.pdf")), 12), 4);
        QVERIFY(tab);
        PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
        PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
        QVERIFY(gui);
        QPointer<PDFAppInsertToolGUI> guiGuard(gui);
        QPointer<pdf::PDFAppToolInputList> listGuard(gui->getSourceList());
        QPointer<pdf::PDFAppPasswordDialog> dialogGuard;
        switch (variant)
        {
            case 0:
                gui->addFiles({ H::writeA4(fixture.path(QStringLiteral("big.pdf")), 300) });
                break;
            case 1:
                gui->addFiles({ AppDocumentSamples::userPassword(fixture.folder()) });
                QVERIFY(H::waitLoaded(gui->getSourceList()));
                gui->openPasswordDialog(gui->getSourceList()->getInput(0)->id);
                dialogGuard = gui->getPasswordDialog();
                QVERIFY(dialogGuard);
                break;
            default:
                QTest::mouseClick(gui->getStrip()->viewport(), Qt::LeftButton, Qt::NoModifier, H::tilePoint(gui->getStrip(), 4, true));
                break;
        }
        pdftest::AppDocumentFixture::deleteNow(tab);
        AppToolShellFixture::settle();
        QVERIFY(!guiGuard);
        QVERIFY(!listGuard);
        QVERIFY(!dialogGuard);
    }
}

void AppToolInsertTest::endWithPasswordDialog_data()
{
    QTest::addColumn<QString>("victim");
    QTest::addColumn<bool>("isRetired");
    for (const char* victim : { "window", "tab", "page" })
    {
        QTest::addRow("%s-retired", victim) << QString::fromLatin1(victim) << true;
        QTest::addRow("%s-deleted", victim) << QString::fromLatin1(victim) << false;
    }
}

void AppToolInsertTest::endWithPasswordDialog()
{
    // The window, the tab or the page of the tool ends with the password dialog of a source open: the dialog closes and
    // the view (it stays after the page of the tool) gets its drops back while the tool is whole - by the retire, or,
    // when the victim is deleted without it, by the shell before it deletes the tool -, never from the destructor of the
    // base after the class of the tool has ended
    QFETCH(QString, victim);
    QFETCH(bool, isRetired);
    const bool isWindow = victim == QLatin1String("window");
    const bool isPage = victim == QLatin1String("page");
    AppToolShellFixture fixture(QSize(1440, 960));
    const std::shared_ptr<const pdf::PDFDocumentToolGUIFactory> factory = pdf::PDFDocumentToolGUIRegistry::getFactory(H::INSERT_ID);
    QVERIFY(factory);
    pdf::PDFDocumentToolGUIRegistry::unregisterFactory(H::INSERT_ID);
    const auto factoryGuard = qScopeGuard([&factory]()
    {
        pdf::PDFDocumentToolGUIRegistry::unregisterFactory(H::INSERT_ID);
        pdf::PDFDocumentToolGUIRegistry::registerFactory(H::INSERT_ID, factory);
    });
    QVERIFY(pdf::PDFDocumentToolGUIRegistry::registerFactory(H::INSERT_ID, std::make_shared<pdf::PDFDocumentToolGUIFactoryOf<InsertEndTestGUI>>()));

    QPointer<pdf::PDFAppDocumentTab> tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("doc.pdf")), 12), 4);
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentView> view = tab->getView();
    QVERIFY(!view->acceptDrops());
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
    QPointer<InsertEndTestGUI> gui = H::gui<InsertEndTestGUI>(shell);
    QVERIFY(gui);
    QVERIFY(view->acceptDrops());
    QPointer<QAction> deleteAction;
    for (QAction* action : view->actions())
    {
        deleteAction = action->objectName().startsWith(QLatin1String("insertKey-")) ? action : deleteAction.data();
    }
    QVERIFY(deleteAction && deleteAction->isEnabled());

    gui->addFiles({ AppDocumentSamples::userPassword(fixture.folder()) });
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    gui->openPasswordDialog(gui->getSourceList()->getInput(0)->id);
    QPointer<pdf::PDFAppPasswordDialog> dialog = gui->getPasswordDialog();
    QVERIFY(dialog && dialog->isVisible());
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return QApplication::activeWindow() == dialog; }));
    QCOMPARE(InsertEndTestGUI::s_endCount, 0);

    QObject* object = isPage ? static_cast<QObject*>(tab->getPage()) : tab.data();
    QVERIFY(object);
    if (isRetired && !isWindow)
    {
        // Inert at once: the objects live until the event loop
        pdf::PDFDeferredDeletion::retire(object);
        QCOMPARE(InsertEndTestGUI::s_endCount, 0);
        QVERIFY(dialog && !dialog->isVisible());
        QVERIFY(view && !view->acceptDrops());
        QVERIFY(deleteAction && !deleteAction->isEnabled());
    }
    else if (!isRetired)
    {
        if (isWindow)
        {
            pdftest::AppDeletionCheck::deleteTabsNow(fixture.window);
        }
        else
        {
            pdftest::AppDocumentFixture::deleteNow(object);
        }
        QCOMPARE(InsertEndTestGUI::s_endCount, 1);
        QVERIFY(!dialog || !dialog->isVisible());
    }
    if (isWindow)
    {
        pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
    }
    if (isPage)
    {
        QVERIFY(view && !view->acceptDrops());
    }
    pdf::PDFDeferredDeletion::flush();
    QCOMPARE(tab.isNull(), !isPage);
    QVERIFY(!gui);
    QVERIFY(!dialog);
    QVERIFY(!deleteAction);
    QCOMPARE(InsertEndTestGUI::s_endCount, 1);
    QVERIFY(!InsertEndTestGUI::s_isDialogShownAtEnd);
    AppToolShellFixture::settle();
    QCOMPARE(InsertEndTestGUI::s_lateCallCount, 0);
}

void AppToolInsertTest::insertKeys()
{
    // The manual, tool-pages-insert.md: Ctrl+I PDF files, Ctrl+Alt+I images, Ctrl+Shift+I blank pages, Ctrl+V the
    // picture of the clipboard; the arrows in Insert position move the line by a page or by a row, Page Up / Page Down by
    // a screen, Home and End to the beginning and to the end; the pages of the sources are gone through by the keys
    using K = pdftest::ToolKeysTester;
    using P = pdftest::ToolPageKeysTester;
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 96), 24);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::INSERT_ID);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    const QString toolGroup = QStringLiteral("In the tool");
    const QString stripGroup = QStringLiteral("In Insert position");
    const QString pageGroup = QStringLiteral("On the pages");

    // No source and no picture in the clipboard
    QApplication::clipboard()->clear();
    std::vector<pdf::PDFAppToolKeyGroup> groups = shell->getKeyGroups();
    QCOMPARE(K::getGroupTitles(groups), QStringList({ toolGroup, stripGroup, pageGroup }));
    QCOMPARE(groups[1].note, QStringLiteral("Click between two pages first"));
    const QString noSource = QStringLiteral("Choose what to insert first");
    QVERIFY(K::getRows(groups, toolGroup).front().endsWith(QStringLiteral(" | ") + noSource));
    const QStringList toolRows = { QStringLiteral("Add PDF files | Ctrl+I"), QStringLiteral("Add images | Ctrl+Alt+I"), QStringLiteral("Add a blank page | Ctrl+Shift+I"), QStringLiteral("Paste an image | Ctrl+V") };
    QCOMPARE(K::getRows(groups, toolGroup).mid(1, 4), QStringList({ toolRows[0], toolRows[1], toolRows[2], toolRows[3] + QStringLiteral(" | The clipboard has no image") }));
    const QStringList stripRows = { QStringLiteral("Move the line by a page | Left or Right"), QStringLiteral("Move the line by a row | Up or Down"), QStringLiteral("Move the line by a screen | PgUp or PgDown"),
                                    QStringLiteral("Move the line to the beginning | Home"), QStringLiteral("Move the line to the end | End") };
    QCOMPARE(K::getRows(groups, stripGroup), stripRows);
    const QStringList pageRows = { QStringLiteral("Go to another page | Arrows"), QStringLiteral("Go to the first or the last page | Home or End"), QStringLiteral("Go up or down by a screen | PgUp or PgDown") };
    QCOMPARE(K::getRows(groups, pageGroup), P::getRowsWithReason(pageRows, noSource));

    // A source of many pages and a picture in the clipboard: every key works
    gui->addFiles({ H::writeA4(fixture.path(QStringLiteral("Annex.pdf")), 96) });
    const pdf::PDFAppToolInputList* list = gui->getSourceList();
    QVERIFY(H::waitLoaded(list));
    QImage image(30, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    QApplication::clipboard()->setImage(image);
    groups = shell->getKeyGroups();
    QCOMPARE(K::getRows(groups, toolGroup).front().count(QStringLiteral(" | ")), 1);
    QCOMPARE(K::getRows(groups, toolGroup).mid(1, 4), toolRows);
    QCOMPARE(K::getRows(groups, pageGroup), pageRows);

    P::Checks checks;
    pdf::PDFAppToolMergePageView* view = gui->getCanvas()->getPageView();
    P::addViewChecks(checks, view, 43);

    const auto undo = [shell]() { shell->getModel()->undo(); };
    P::addSourceCheck(checks, QStringLiteral("Add PDF files"), pdf::PDFAppToolInputKind::File, H::writeA4(fixture.path(QStringLiteral("More.pdf")), 2), list, view, undo);
    P::addSourceCheck(checks, QStringLiteral("Add images"), pdf::PDFAppToolInputKind::Image, H::png(fixture.folder(), QStringLiteral("photo.png"), QSize(60, 40)), list, view, undo);
    P::addSourceCheck(checks, QStringLiteral("Paste an image"), pdf::PDFAppToolInputKind::Clipboard, QString(), list, view, undo);
    checks[QStringLiteral("Add a blank page")] = [&](const QKeySequence& sequence)
    {
        const int rowCount = view->model()->rowCount();
        QVERIFY(K::focus(view));
        P::press(view, sequence);
        QCOMPARE(view->model()->rowCount(), rowCount + 1);
        QVERIFY(gui->getCanvas()->getModel()->getRow(rowCount)->caption.startsWith(QStringLiteral("blank")));
        undo();
        AppToolShellFixture::settle();
        QCOMPARE(view->model()->rowCount(), rowCount);
    };

    pdf::PDFAppInsertPositionStrip* strip = gui->getStrip();
    int columnCount = 1;
    while (H::inContent(strip, columnCount).top() == H::inContent(strip, 0).top())
    {
        ++columnCount;
    }
    const auto addStripCheck = [&](const QString& title, const std::function<int(Qt::Key)>& getGap)
    {
        checks[title] = [&, getGap](const QKeySequence& sequence)
        {
            H::setAfter(shell, 48);
            QCOMPARE(strip->getGap(), 48);
            QVERIFY(K::focus(strip));
            P::press(strip, sequence);
            QCOMPARE(strip->getGap(), getGap(sequence[0].key()));
        };
    };
    addStripCheck(stripRows[0].section(QStringLiteral(" | "), 0, 0), [](Qt::Key key) { return key == Qt::Key_Left ? 47 : 49; });
    addStripCheck(stripRows[1].section(QStringLiteral(" | "), 0, 0), [&](Qt::Key key) { return key == Qt::Key_Up ? 48 - columnCount : 48 + columnCount; });
    addStripCheck(stripRows[3].section(QStringLiteral(" | "), 0, 0), [](Qt::Key) { return 0; });
    addStripCheck(stripRows[4].section(QStringLiteral(" | "), 0, 0), [](Qt::Key) { return 96; });
    addStripCheck(stripRows[2].section(QStringLiteral(" | "), 0, 0), [&](Qt::Key key)
    {
        // The rows, which fit the height of the strip
        const int pitch = H::inContent(strip, columnCount).top() - H::inContent(strip, 0).top();
        const int count = strip->viewport()->height() / pitch * columnCount;
        return key == Qt::Key_PageUp ? 48 - count : 48 + count;
    });
    const QString error = K::run(K::withoutShellKeys(groups), checks);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // At the question of the result nothing is added and the line stays
    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    const QString running = QStringLiteral("Operation running");
    QCOMPARE(K::getRows(shell->getKeyGroups(), toolGroup).mid(1, 4), P::getRowsWithReason(toolRows, running));
    QCOMPARE(K::getRows(shell->getKeyGroups(), stripGroup), P::getRowsWithReason(stripRows, running));
}

void AppToolInsertTest::addImageKeys()
{
    // The manual, tool-pages-add-image.md: Ctrl+Alt+I chooses images, Ctrl+V pastes a picture, Alt+Up / Alt+Down move
    // the picture in the list, Delete takes it out; the line of Insert position as in Insert Pages (insertKeys)
    using K = pdftest::ToolKeysTester;
    using P = pdftest::ToolPageKeysTester;
    AppToolShellFixture fixture(QSize(1440, 960));
    pdf::PDFAppDocumentTab* tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook.pdf")), 48), 12);
    QVERIFY(tab);
    PDFDocumentToolShell* shell = fixture.openTool(tab, H::ADD_IMAGE_ID);
    PDFAppAddImageToolGUI* gui = H::gui<PDFAppAddImageToolGUI>(shell);
    QVERIFY(gui);
    const QString toolGroup = QStringLiteral("In the tool");
    const QString stripGroup = QStringLiteral("In Insert position");
    const QString fileGroup = QStringLiteral("In the list of the files");

    QApplication::clipboard()->clear();
    std::vector<pdf::PDFAppToolKeyGroup> groups = shell->getKeyGroups();
    QCOMPARE(K::getGroupTitles(groups), QStringList({ toolGroup, stripGroup, fileGroup }));
    const QStringList toolRows = { QStringLiteral("Add images | Ctrl+Alt+I"), QStringLiteral("Paste an image | Ctrl+V") };
    QCOMPARE(K::getRows(groups, toolGroup).mid(1, 2), QStringList({ toolRows[0], toolRows[1] + QStringLiteral(" | The clipboard has no image") }));
    QCOMPARE(K::getRows(groups, fileGroup), P::getFileRows(QStringLiteral("Add an image first")));

    QStringList files;
    for (const char* name : { "a.png", "b.png", "c.png" })
    {
        files << H::png(fixture.folder(), QString::fromLatin1(name), QSize(60, 40));
    }
    gui->addFiles(files);
    const pdf::PDFAppToolInputList* list = gui->getSourceList();
    QVERIFY(H::waitLoaded(list));
    QImage image(30, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    QApplication::clipboard()->setImage(image);
    groups = shell->getKeyGroups();
    QCOMPARE(K::getRows(groups, toolGroup).mid(1, 2), toolRows);
    QCOMPARE(K::getRows(groups, fileGroup), P::getFileRows());

    P::Checks checks;
    const auto undo = [shell]() { shell->getModel()->undo(); };
    P::addFileRowChecks(checks, gui->getImagesPanel(), list, undo);
    P::addSourceCheck(checks, QStringLiteral("Add images"), pdf::PDFAppToolInputKind::Image, H::png(fixture.folder(), QStringLiteral("d.png"), QSize(60, 40)), list, gui->getCanvas(), undo);
    P::addSourceCheck(checks, QStringLiteral("Paste an image"), pdf::PDFAppToolInputKind::Clipboard, QString(), list, gui->getCanvas(), undo);
    const QString error = K::run(K::withoutShellKeys(groups), checks, QStringList(), QStringList(stripGroup));
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // A file, which is no image, stops the run
    gui->addFiles({ H::writeA4(fixture.path(QStringLiteral("notes.pdf")), 1) });
    QVERIFY(H::waitLoaded(list));
    QVERIFY(K::getRows(shell->getKeyGroups(), toolGroup).front().endsWith(QStringLiteral(" | A file cannot be used")));
}

void AppToolInsertTest::screenshots()
{
    // PDF4QT_APP_SCREENSHOTS: the frames under their ids (compared with Figma by the review)
    if (qEnvironmentVariableIsEmpty("PDF4QT_APP_SCREENSHOTS"))
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }

    AppToolShellFixture fixture(QSize(1440, 960));
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::toolsPageGridSize(), QStringLiteral("small")).isError());
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = H::openInsertFrame(fixture, &tab);
    PDFAppInsertToolGUI* gui = H::gui<PDFAppInsertToolGUI>(shell);
    QVERIFY(gui);
    fixture.screenshot(QStringLiteral("388-15487-pages-insert"));
    gui->getAction(QStringLiteral("position"))->click();
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("388-16103-pages-insert-menus"));
    gui->getPanel(QStringLiteral("position"))->close();
    tab->getView()->setSelectedPages({ 12, 13 });
    gui->choosePosition(QStringLiteral("replace"));
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("388-17167-pages-insert-replace"));
    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("388-18134-pages-insert-done"));
    shell->getResultDialog()->reject();
    AppToolShellFixture::settle();
    H::cancelDiscarding(shell);

    shell = fixture.openTool(tab, H::INSERT_ID);
    gui = H::gui<PDFAppInsertToolGUI>(shell);
    fixture.screenshot(QStringLiteral("398-28602-pages-insert-empty"));
    gui->addBlankPages();
    gui->addBlankPages();
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("388-16811-pages-insert-blank"));
    gui->addFiles({ AppDocumentSamples::userPassword(fixture.folder()) });
    QVERIFY(H::waitLoaded(gui->getSourceList()));
    gui->setCurrentSource(gui->getSourceList()->getInput(0)->id);
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("388-17789-pages-insert-problem"));
    H::cancelDiscarding(shell);

    // Add Image: an A4 document (388:18837 "Same as page 12" is A4)
    pdf::PDFAppDocumentTab* a4Tab = H::openReady(fixture, H::writeA4(fixture.path(QStringLiteral("Handbook_A4.pdf")), 48), 12);
    QVERIFY(a4Tab);
    shell = fixture.openTool(a4Tab, H::ADD_IMAGE_ID);
    PDFAppAddImageToolGUI* addImage = H::gui<PDFAppAddImageToolGUI>(shell);
    QVERIFY(addImage);
    fixture.screenshot(QStringLiteral("388-19253-pages-add-image-empty"));
    addImage->addFiles({ H::png(fixture.folder(), QStringLiteral("site_photo.png"), QSize(403, 302)), H::png(fixture.folder(), QStringLiteral("signature.png"), QSize(124, 175)) });
    QVERIFY(H::waitLoaded(addImage->getSourceList()));
    fixture.screenshot(QStringLiteral("388-18837-pages-add-image"));
    addImage->getAction(QStringLiteral("pageSize"))->click();
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("388-19607-pages-add-image-menus"));
    addImage->getPanel(QStringLiteral("pageSize"))->close();
    shell->confirm();
    QVERIFY(AppToolShellFixture::waitForState(shell, PDFDocumentToolShell::State::Deciding));
    AppToolShellFixture::settle();
    fixture.screenshot(QStringLiteral("388-20121-pages-add-image-done"));
}

void AppToolInsertTest::screenshotsOfStrip_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("pageCount");
    QTest::addColumn<bool>("isDark");
    QTest::addColumn<bool>("isRightToLeft");
    QTest::newRow("high") << QSize(2550, 1390) << 135 << false << false;
    QTest::newRow("short") << QSize(1440, 960) << 5 << false << false;
    QTest::newRow("dark") << QSize(1440, 960) << 135 << true << false;
    QTest::newRow("right-to-left") << QSize(1440, 960) << 135 << false << true;
}

void AppToolInsertTest::screenshotsOfStrip()
{
    // The strip of all pages (owner 2026-12-24) in both tools: the place, Replace, 2 and 100 images
    if (qEnvironmentVariableIsEmpty("PDF4QT_APP_SCREENSHOTS"))
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }

    QFETCH(QSize, size);
    QFETCH(int, pageCount);
    QFETCH(bool, isDark);
    QFETCH(bool, isRightToLeft);
    const QString suffix = QLatin1Char('-') + QString::fromLatin1(QTest::currentDataTag());
    QApplication::setLayoutDirection(isRightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
    pdf::PDFThemeManager::getInstance()->setScheme(isDark ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
    AppToolShellFixture fixture(size);
    pdf::PDFThemeManager::getInstance()->setScheme(isDark ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
    const int page = qMin(71, pageCount - 1);
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFAppInsertToolGUI* gui = H::openPlace(fixture, pageCount, page, &tab);
    QVERIFY(gui);
    const auto waitForPictures = [](const pdf::PDFAppInsertPositionStrip* strip)
    {
        AppToolShellFixture::settle();
        return AppToolShellFixture::waitFor([strip]() { return strip->getScheduler()->getPendingCount() == 0; });
    };
    QVERIFY(waitForPictures(gui->getStrip()));
    gui->getStrip()->setFocus();
    fixture.screenshot(QStringLiteral("insert-strip") + suffix);
    tab->getView()->setSelectedPages({ page - 1, page });
    gui->choosePosition(QStringLiteral("replace"));
    QVERIFY(waitForPictures(gui->getStrip()));
    fixture.screenshot(QStringLiteral("insert-strip-replace") + suffix);
    H::cancelDiscarding(gui->getShell());

    PDFAppAddImageToolGUI* addImage = H::gui<PDFAppAddImageToolGUI>(fixture.openTool(tab, H::ADD_IMAGE_ID));
    QVERIFY(addImage);
    QStringList files;
    for (int i = 0; i < 100; ++i)
    {
        files << H::png(fixture.folder(), QStringLiteral("image%1.png").arg(i), QSize(40, 30));
    }
    for (const int count : { 2, 100 })
    {
        addImage->addFiles(count == 2 ? files.mid(0, 2) : files.mid(2));
        QVERIFY(H::waitLoaded(addImage->getSourceList()));
        QVERIFY(waitForPictures(addImage->getStrip()));
        fixture.screenshot(QStringLiteral("add-image-strip-%1").arg(count) + suffix);
    }
}

QTEST_MAIN(AppToolInsertTest)

#include "tst_apptoolinserttest.moc"
