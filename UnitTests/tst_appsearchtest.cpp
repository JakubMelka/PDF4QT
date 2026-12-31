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

// Tests of the global search of the new application (step 2): the matching of
// the core (PDFSearchQuery, PDFDocumentToolSearch), the engine and its providers
// (every group, ranking, hostile input, translations, speed), the page of all
// results /search (states of the frames 941:7081 and 955:142130, groups, counts,
// filter route, activation, keyboard, notifications, geometry, pixels, right-to-
// left, minimal window, deletion) and the popup of the field of the header
// (285:3026: open / close, keys, pointer, focus, window, notifications, deletion,
// geometry, pixels). PDF4QT_APP_SCREENSHOTS=<folder> writes pictures.

#include "appdocumentfixture.h"
#include "applocaleguard.h"
#include "pdfappcommand.h"
#include "pdfappcommandline.h"
#ifndef PDF4QT_NO_MCP
#include "pdfappaipage.h"
#endif
#include "pdfappcontext.h"
#include "pdfapphelpcatalog.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfapppagelayout.h"
#include "pdfapppagenotfound.h"
#include "pdfapproute.h"
#include "pdfapproutetable.h"
#include "pdfappsearchengine.h"
#include "pdfappsearchpage.h"
#include "pdfappsearchpagecatalog.h"
#include "pdfappsearchwidgets.h"
#include "pdfappsettingrow.h"
#include "pdfappsettingspage.h"
#include "pdfappsettingssection.h"
#include "pdfappsettingssection_general.h"
#include "pdfapptab.h"
#include "pdfapptoolcollections.h"
#include "pdfappworkspace.h"
#include "pdfdatabase.h"
#include "pdfdatabasenotifier.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolsearch.h"
#include "pdfocrengine.h"
#include "pdfrecentrepository.h"
#include "pdfsettingdefinition.h"
#include "pdfsettingdefinitions.h"
#include "pdfshortcutrepository.h"
#include "pdfsupportvideocatalog.h"
#include "pdftoolcollectionrepository.h"
#include "pdftoolstartpage.h"

#include "pdfaccenthue.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"
#include "pdfwidgetstyleproperties.h"

#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QPainter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTranslator>
#include <QWindow>
#include <QtTest>

#include <algorithm>
#include <memory>

/// Translator of the test: a few texts in another language
class SearchTestTranslator : public QTranslator
{
public:
    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);

        const QByteArray source(sourceText ? sourceText : "");
        const QByteArray contextName(context ? context : "");
        const auto it = entries.constFind(qMakePair(contextName, source));
        if (it != entries.cend())
        {
            return it.value();
        }
        if (contextName == "pdf::PDFDocumentToolCatalog" && source == "Merge")
        {
            return QStringLiteral("Zusammenführen");
        }
        if (contextName == "pdf::PDFAppCommands" && source == "New tab")
        {
            return QStringLiteral("Neuer Tab");
        }
        if (contextName == "pdf::PDFSettingDefinitions" && source == "Color scheme")
        {
            return QStringLiteral("Farbschema");
        }
        return QString();
    }

    virtual bool isEmpty() const override { return false; }

    /// Other translations (context, source text)
    QHash<QPair<QByteArray, QByteArray>, QString> entries;
};

/// Window of the application over a database of the test (portable memory
/// database with a name of the process, or a file database)
class SearchFixture
{
public:
    explicit SearchFixture(const QString& databaseFile = QString(), const QSize& size = QSize(1440, 977))
    {
        QStringList arguments = { QStringLiteral("PDF4QT") };
        if (databaseFile.isEmpty())
        {
            arguments << QStringLiteral("--portable");
        }
        context = std::make_unique<pdf::PDFAppContext>(pdf::PDFAppCommandLine::parse(arguments, QDir::currentPath()));

        pdf::PDFDatabaseOptions options;
        options.memoryName = QStringLiteral("/pdf4qt-search-%1-%2").arg(QCoreApplication::applicationPid()).arg(++s_counter);
        options.filePath = databaseFile;
        context->open(options);
        if (context->getNotifier())
        {
            context->getNotifier()->setPollInterval(20);
        }

        window = new pdf::PDFAppMainWindow(context.get());
        window->getNavigator()->setExternalUrlsEnabled(false);
        window->resize(size);
        window->show();
        window->activateWindow();
        if (!QTest::qWaitForWindowActive(window.data()))
        {
            qWarning("The window was not activated");
        }
        if (window->getHomeTab() && window->getHomeTab()->getBanner())
        {
            window->getHomeTab()->getBanner()->hide();
        }
        settle();
    }

    ~SearchFixture()
    {
        deletionCheck.closeWindow(window.data());
        context.reset();
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
        QApplication::setLayoutDirection(Qt::LeftToRight);
    }

    pdf::PDFAppNavigator* navigator() const { return window ? window->getNavigator() : nullptr; }
    pdf::PDFAppTab* currentTab() const { return window ? window->getCurrentTab() : nullptr; }
    pdf::PDFAppPage* currentPage() const { return currentTab() ? currentTab()->getPage() : nullptr; }
    pdf::PDFAppWorkspaceTab* homeTab() const { return window ? window->getHomeTab() : nullptr; }
    pdf::PDFLineEdit* field() const { return homeTab() ? homeTab()->getHeader()->getSearchField() : nullptr; }
    pdf::PDFAppSearchController* controller() const { return pdf::PDFAppSearchController::find(field()); }
    pdf::PDFAppSearchPopup* popup() const { return controller() ? controller()->getPopup() : nullptr; }
    pdf::PDFAppSearchPage* searchPage() const { return qobject_cast<pdf::PDFAppSearchPage*>(currentPage()); }

    void navigate(const QString& text)
    {
        navigator()->navigate(pdf::PDFAppRoute::parse(text), pdf::PDFAppNavigationMode::Push);
        settle();
    }

    /// Types the text into the field of the header and searches at once
    void type(const QString& text)
    {
        window->activateWindow();
        if (!QTest::qWaitForWindowActive(window.data()))
        {
            qWarning("The window was not activated");
        }
        field()->setFocus(Qt::OtherFocusReason);
        field()->clear();
        QTest::keyClicks(field(), text);
        controller()->updateSearch();
        settle();
    }

    /// Developer mode: the video tutorials are offered only while it is on
    bool setDeveloperMode(bool isOn)
    {
        const bool isOk = !context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), isOn).isError();
        settle();
        return isOk;
    }

    /// Records the files as opened (Recent)
    void addRecent(const QStringList& paths)
    {
        for (const QString& path : paths)
        {
            QVERIFY(!context->getRecent().recordOpened(path).isError());
        }
        settle();
    }

    static void settle()
    {
        for (int i = 0; i < 4; ++i)
        {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
        }
    }

    /// The synchronous deletion detector of step A (the first member: on before the context and the window exist)
    pdftest::AppDeletionCheck deletionCheck;
    std::unique_ptr<pdf::PDFAppContext> context;
    QPointer<pdf::PDFAppMainWindow> window;

    static int s_counter;
};

int SearchFixture::s_counter = 0;

/// Helpers of the test
class SearchTestHelper
{
public:
    SearchTestHelper() = delete;

    static QColor token(pdf::PDFThemeColors::Color color)
    {
        return pdf::PDFStylePainter::color(color);
    }

    /// The color over the other (source over)
    static QColor blend(const QColor& over, const QColor& under)
    {
        const qreal alpha = over.alphaF();
        return QColor::fromRgbF(float(over.redF() * alpha + under.redF() * (1.0 - alpha)), float(over.greenF() * alpha + under.greenF() * (1.0 - alpha)),
                                float(over.blueF() * alpha + under.blueF() * (1.0 - alpha)));
    }

    static QImage render(QWidget* widget, qreal devicePixelRatio = 1.0)
    {
        QImage image(QSize(qCeil(widget->width() * devicePixelRatio), qCeil(widget->height() * devicePixelRatio)), QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(devicePixelRatio);
        image.fill(token(pdf::PDFThemeColors::BgCanvas));
        widget->render(&image, QPoint(), QRegion(), widget->isWindow() ? QWidget::RenderFlags(QWidget::DrawChildren | QWidget::DrawWindowBackground) : QWidget::RenderFlags(QWidget::DrawChildren));
        return image;
    }

    static QColor pixel(const QImage& image, const QPoint& point)
    {
        const qreal ratio = image.devicePixelRatio();
        return image.pixelColor(qFloor(point.x() * ratio), qFloor(point.y() * ratio));
    }

    static bool isClose(const QColor& first, const QColor& second, int tolerance = 3)
    {
        return qAbs(first.red() - second.red()) <= tolerance && qAbs(first.green() - second.green()) <= tolerance && qAbs(first.blue() - second.blue()) <= tolerance;
    }

    static int countLeakPixels(const QImage& image)
    {
        const QRgb leak = pdf::PDFThemeColors::getLeakColor().rgb() & 0xFFFFFF;
        int count = 0;
        const QImage converted = image.convertToFormat(QImage::Format_RGB32);
        for (int y = 0; y < converted.height(); ++y)
        {
            const QRgb* line = reinterpret_cast<const QRgb*>(converted.constScanLine(y));
            for (int x = 0; x < converted.width(); ++x)
            {
                count += (line[x] & 0xFFFFFF) == leak ? 1 : 0;
            }
        }
        return count;
    }

    /// Factor of the time limits (valgrind is much slower)
    static int getTimeoutFactor()
    {
        bool ok = false;
        const int factor = qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR", &ok);
        if (ok && factor > 0)
        {
            return factor;
        }
        return qEnvironmentVariable("LD_PRELOAD").contains(QLatin1String("vgpreload")) ? 50 : 1;
    }

    /// Search data of the static catalogs (the video tutorials too, as in Developer mode) and the registries
    static pdf::PDFAppSearchData createData(const pdf::PDFAppCommandRegistry* commands, const pdf::PDFSettingRegistry* settings)
    {
        pdf::PDFAppSearchData data;
        data.commandRegistry = commands;
        data.settingRegistry = settings;
        data.helpCatalog = pdf::PDFAppSearchData::getDefaultHelpCatalog();
        data.includeVideos = true;
        data.now = QDateTime(QDate(2026, 10, 21), QTime(12, 0));
        return data;
    }

    /// Keys of the video tutorials between the results (in any group)
    static QStringList videoKeys(const pdf::PDFAppSearchResults& results)
    {
        QStringList list;
        for (const pdf::PDFAppSearchGroupResults& group : results.groups)
        {
            for (const pdf::PDFAppSearchResult& result : group.results)
            {
                if (result.key.startsWith(QStringLiteral("video:")) || result.action == pdf::PDFAppSearchResult::Action::OpenUrl)
                {
                    list << result.key;
                }
            }
        }
        return list;
    }

    static pdf::PDFRecentFile createFile(const QString& path, qint64 lastOpened, bool pinned = false)
    {
        pdf::PDFRecentFile file;
        file.path = path;
        file.name = QFileInfo(path).fileName();
        file.folder = QFileInfo(path).path();
        file.lastOpened = lastOpened;
        file.pinned = pinned;
        return file;
    }

    static QStringList keys(const pdf::PDFAppSearchResults& results, pdf::PDFAppSearchGroup group)
    {
        QStringList list;
        if (const pdf::PDFAppSearchGroupResults* groupResults = results.getGroup(group))
        {
            for (const pdf::PDFAppSearchResult& result : groupResults->results)
            {
                list << result.key;
            }
        }
        return list;
    }

    static QString randomText(QRandomGenerator& generator, int length)
    {
        QString text;
        for (int i = 0; i < length; ++i)
        {
            // Any 16 bit unit, also lone surrogates and controls
            text += QChar(char16_t(generator.bounded(0x10000)));
        }
        return text;
    }
};

class AppSearchTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    // Core matching
    void sanitize_data();
    void sanitize();
    void normalize_data();
    void normalize();
    void matchWord_data();
    void matchWord();
    void toolSearch_data();
    void toolSearch();
    void toolSearchOrder();
    void toolSearchNearest_data();
    void toolSearchNearest();
    void toolSearchNearestRules();
    void toolSearchNearestHostile();
    void editDistance_data();
    void editDistance();

    // Engine
    void groups();
    void engineGroups();
    void engineAiRows();
    void engineRanking();
    void exactKeywordBeforeTypo_data();
    void exactKeywordBeforeTypo();
    void keywordsOfScan();
    void toolSearchFieldRanks();
    void engineEmptyAndHostile_data();
    void engineEmptyAndHostile();
    void engineRandom();
    void engineTranslations();
    void engineSpeed();
    void openedText();
    void visibleText();
    void painterHelpers();

    // Page
    void pageRoutes_data();
    void pageRoutes();
    void pageStates();
    void pageGroupsAndCounts();
    void pageFilterRoute();
    void pageActivation_data();
    void pageActivation();
    void pageKeyboard();
    void pageNotifications();
    void pageNotificationOfAnotherConnection();
    void pageGeometry();
    void pagePixels();
    void pageRightToLeft();
    void pageMinimalWindow();
    void pageDeletion();
    void pageLanguageChange();
    void pageBigRecentList();

    // Popup
    void popupOpenClose();
    void popupKeyboard();
    void popupEnterWithoutPopup();
    void popupMouse();
    void popupFocusAndWindow();
    void popupNotification();
    void popupDeletion_data();
    void popupDeletion();
    void popupGeometry();
    void popupPixels();
    void popupRightToLeft();
    void popupMinimalWindow();
    void popupCommand();
    void commandsOfNow();
    void commandNotAvailableAnyMore();
    void popupDocumentAndVideo();
    void videosOnlyInDeveloperMode();

    void engineEdgeCases();
    void pageDirect();
    void pageFocusAndCounts();
    void popupEdgeCases();

    // Coverage review of step 2 (reachable branches without a test)
    void normalizeDirect_data();
    void normalizeDirect();
    void splitWordsSurrogateCut();
    void isWithinOneEdit_data();
    void isWithinOneEdit();
    void toolSearchTranslations();
    void engineDocumentLimit();
    void engineHelpTopicFiles();
    void engineShortcutReadError();
    void pageWithoutDatabase();
    void pageFocusOfLaterGroup();
    void pageShowAllByKeyboard();
    void pageDeletedRow();
    void popupDisabled();
    void popupLowWindow();
    void popupWithoutAnchorAndShadow();
    void popupShowAllPressedOutside();
    void popupKeysWithoutPopup();
    void popupStartsAtFirstResult();
    void popupPressOnWindow();
    void popupEventsOnce();
    void preparedDocumentFields();
    void pageDeletedByRouteReplaced();
    void controllerEdgeCases();

    void screenshots();
    void screenshotsStates();
    void emptyStateFillsColumn();
    void headerClearButton();

    // Ctrl+Enter shows all results (owner decision of 2026-10-24)
    void popupControlEnter();
    void popupHelpKey();
    void popupFooterHints();
    void pageKeyboardShowAll();

    // Pages of the application (group Pages) and the rows of Settings without a value
    void pagesOfRouteTable();
    void pagesFound_data();
    void pagesFound();
    void pagesOpenTheirPage();
    void pagesOrder();
    void pagesOneTargetOnce_data();
    void pagesOneTargetOnce();
    void pagesTranslations();
    void pagesCollectionsOfUser();
    void pagesOpenAsNavigation();
    void customSettingRows();
    void pageShowsUserShortcuts();
    void screenshotsPages();
};

void AppSearchTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    qRegisterMetaType<pdf::PDFAppRoute>();
    qRegisterMetaType<pdf::PDFAppNavigationMode>();
}

void AppSearchTest::cleanup()
{
    SearchFixture::settle();
}

// ------------------------------------------------------------------ core

void AppSearchTest::sanitize_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("expected");

    QTest::newRow("plain") << "merge" << "merge";
    QTest::newRow("spaces") << "  merge \t  pdf  " << "merge pdf";
    QTest::newRow("newlines") << "a\nb\r\nc" << "a b c";
    QTest::newRow("controls") << QStringLiteral("me\u0000r\u0007ge") << "merge";
    QTest::newRow("bidi override") << QStringLiteral("\u202Eevil\u202C") << "evil";
    QTest::newRow("zero width") << QStringLiteral("si\u200Bgn") << "sign";
    QTest::newRow("line separator") << QStringLiteral("a\u2028b") << "a b";
    QTest::newRow("lone surrogate") << QString(QChar(0xD800)) + QStringLiteral("x") << "x";
    QTest::newRow("surrogate pair") << QStringLiteral("a\U0001F600b") << QStringLiteral("a\U0001F600b");
    QTest::newRow("empty") << "" << "";
    QTest::newRow("only spaces") << "     " << "";
}

void AppSearchTest::sanitize()
{
    QFETCH(QString, text);
    QFETCH(QString, expected);
    QCOMPARE(pdf::PDFSearchQuery::sanitize(text), expected);
}

void AppSearchTest::normalize_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QStringList>("words");

    QTest::newRow("case") << "Merge PDF" << QStringList({ "merge", "pdf" });
    QTest::newRow("diacritics") << QStringLiteral("Čeština Mérge") << QStringList({ "cestina", "merge" });
    QTest::newRow("punctuation") << "Contract_signed.pdf" << QStringList({ "contract", "signed", "pdf" });
    QTest::newRow("compatibility") << QStringLiteral("ﬁle") << QStringList({ "file" });
    QTest::newRow("numbers") << "Report 2026" << QStringList({ "report", "2026" });
    QTest::newRow("emoji only") << QStringLiteral("\U0001F600") << QStringList();
    QTest::newRow("cyrillic") << QStringLiteral("Документ") << QStringList({ QStringLiteral("документ") });
    QTest::newRow("empty") << "" << QStringList();
}

void AppSearchTest::normalize()
{
    QFETCH(QString, text);
    QFETCH(QStringList, words);
    QCOMPARE(pdf::PDFSearchQuery::splitWords(text), words);
}

void AppSearchTest::matchWord_data()
{
    QTest::addColumn<QString>("query");
    QTest::addColumn<QString>("word");
    QTest::addColumn<int>("quality");

    const int none = int(pdf::PDFSearchMatchQuality::None);
    const int typo = int(pdf::PDFSearchMatchQuality::Typo);
    const int prefix = int(pdf::PDFSearchMatchQuality::Prefix);
    const int exact = int(pdf::PDFSearchMatchQuality::Exact);
    QTest::newRow("exact") << "merge" << "merge" << exact;
    QTest::newRow("prefix") << "mer" << "merge" << prefix;
    QTest::newRow("longer query") << "merges" << "merge" << typo;
    QTest::newRow("substitution") << "merga" << "merge" << typo;
    QTest::newRow("transposition") << "mrege" << "merge" << typo;
    QTest::newRow("deletion") << "mrge" << "merge" << typo;
    QTest::newRow("insertion") << "mergee" << "merge" << typo;
    QTest::newRow("prefix typo") << "signt" << "signature" << typo;
    QTest::newRow("short prefix typo") << "sihn" << "signature" << none;
    QTest::newRow("first character") << "epub" << "publish" << none;
    QTest::newRow("short swap") << "sign" << "single" << none;
    QTest::newRow("short no typo") << "mrg" << "merge" << none;
    QTest::newRow("two edits") << "mxrgx" << "merge" << none;
    QTest::newRow("unrelated") << "zzzz" << "merge" << none;
    QTest::newRow("empty query") << "" << "merge" << none;
    QTest::newRow("empty word") << "merge" << "" << none;
    QTest::newRow("swap at end") << "compres" << "compress" << prefix;
    QTest::newRow("swap last") << "comprses" << "compress" << typo;
}

void AppSearchTest::matchWord()
{
    QFETCH(QString, query);
    QFETCH(QString, word);
    QFETCH(int, quality);
    QCOMPARE(int(pdf::PDFSearchQuery::matchWord(query, word)), quality);
}

void AppSearchTest::toolSearch_data()
{
    QTest::addColumn<QString>("query");
    QTest::addColumn<QString>("toolId");
    QTest::addColumn<int>("field");

    // The sample queries (join, combine, bind -> Merge), a typo, diacritics
    QTest::newRow("title") << "merge" << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Title);
    QTest::newRow("join") << "join" << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Keyword);
    QTest::newRow("combine") << "combine" << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Keyword);
    QTest::newRow("bind") << "bind" << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Keyword);
    QTest::newRow("assemble") << "assemble" << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Keyword);
    QTest::newRow("concatenate") << "concatenate" << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Keyword);
    QTest::newRow("sanitize") << "sanitize" << "protect.sanitize" << int(pdf::PDFDocumentToolSearchMatch::Field::Keyword);
    QTest::newRow("typo") << "mrege" << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Title);
    QTest::newRow("diacritics") << QStringLiteral("Mérge") << "pages.merge" << int(pdf::PDFDocumentToolSearchMatch::Field::Title);
    QTest::newRow("case") << "COMPRESS" << "optimize.compress" << int(pdf::PDFDocumentToolSearchMatch::Field::Title);
    QTest::newRow("prefix") << "compr" << "optimize.compress" << int(pdf::PDFDocumentToolSearchMatch::Field::Title);
    QTest::newRow("two words") << "sign certificate" << "protect.sign" << int(pdf::PDFDocumentToolSearchMatch::Field::Title);
}

void AppSearchTest::toolSearch()
{
    QFETCH(QString, query);
    QFETCH(QString, toolId);
    QFETCH(int, field);

    const std::vector<pdf::PDFDocumentToolSearchMatch> matches = pdf::PDFDocumentToolSearch::search(query);
    QVERIFY(!matches.empty());
    QVERIFY(matches.front().tool);
    QCOMPARE(matches.front().tool->getId(), toolId);
    QCOMPARE(int(matches.front().field), field);
    if (matches.front().field == pdf::PDFDocumentToolSearchMatch::Field::Keyword)
    {
        QVERIFY(!matches.front().keyword.isEmpty());
    }
}

void AppSearchTest::toolSearchOrder()
{
    // Exact title > title prefix > keyword; a tie keeps the order of the catalog
    const std::vector<pdf::PDFDocumentToolSearchMatch> sign = pdf::PDFDocumentToolSearch::search(QStringLiteral("sign"));
    QVERIFY(sign.size() >= 3);
    QCOMPARE(sign[0].tool->getId(), QStringLiteral("protect.sign"));
    QCOMPARE(sign[1].tool->getId(), QStringLiteral("protect.sign-by-hand"));
    for (size_t i = 1; i < sign.size(); ++i)
    {
        QVERIFY(sign[i - 1].score >= sign[i].score);
        if (sign[i - 1].score == sign[i].score)
        {
            QVERIFY(pdf::PDFDocumentToolCatalog::getToolIndex(sign[i - 1].tool->getId()) < pdf::PDFDocumentToolCatalog::getToolIndex(sign[i].tool->getId()));
        }
    }

    // Title matches come before keyword matches
    bool isKeywordSeen = false;
    for (const pdf::PDFDocumentToolSearchMatch& match : sign)
    {
        if (match.field != pdf::PDFDocumentToolSearchMatch::Field::Title)
        {
            isKeywordSeen = true;
        }
        else
        {
            QVERIFY(!isKeywordSeen);
        }
    }

    QVERIFY(pdf::PDFDocumentToolSearch::search(QString()).empty());
    QVERIFY(pdf::PDFDocumentToolSearch::search(QStringLiteral("!!!")).empty());
    QVERIFY(pdf::PDFDocumentToolSearch::search(QStringLiteral("qqqqqqqq")).empty());
    QVERIFY(!pdf::PDFDocumentToolSearch::matchTool(pdf::PDFDocumentToolCatalog::getTools().front(), pdf::PDFSearchQuery()));

    // The quality of a text match
    const pdf::PDFSearchQuery query(QStringLiteral("rep sign"));
    QCOMPARE(query.matchText(QStringLiteral("Report signed")), pdf::PDFSearchMatchQuality::Prefix);
    QCOMPARE(query.matchText(QStringLiteral("Report")), pdf::PDFSearchMatchQuality::None);
    QCOMPARE(pdf::PDFSearchQuery(QStringLiteral("report")).matchText(QStringLiteral("report")), pdf::PDFSearchMatchQuality::Exact);
    QCOMPARE(pdf::PDFSearchQuery().matchText(QStringLiteral("report")), pdf::PDFSearchMatchQuality::None);
    QVERIFY(!pdf::PDFSearchQuery(QStringLiteral("x")).match({}));
    QVERIFY(!pdf::PDFSearchQuery(QStringLiteral("  !! ")).match({ pdf::PDFSearchField({ QStringLiteral("x") }, 10, 5, 1) }));
    QVERIFY(pdf::PDFSearchQuery(QStringLiteral("x")).match({ pdf::PDFSearchField({ QStringLiteral("x") }, 10, 5, 1) }));
    QCOMPARE(pdf::PDFSearchQuery::sanitize(QStringLiteral("abc"), 0), QString());
    QCOMPARE(pdf::PDFSearchQuery::splitWords(QStringLiteral("a b c"), 0), QStringList());
    QCOMPARE(pdf::PDFSearchQuery::splitWords(QStringLiteral("a b c"), 2), QStringList({ "a", "b" }));
    QCOMPARE(pdf::PDFSearchQuery::splitWords(QString(70, QLatin1Char('x'))).front().size(), pdf::PDFSearchQuery::MAXIMUM_WORD_LENGTH);
    QCOMPARE(pdf::PDFSearchField().getScore(pdf::PDFSearchMatchQuality::None), 0);
}

void AppSearchTest::toolSearchNearest_data()
{
    QTest::addColumn<QString>("query");
    QTest::addColumn<QStringList>("expected");

    // O25: a query, which finds no tool, offers up to three nearest tools
    // Only some words of a query of more words match (the tools near two words first)
    QTest::newRow("partial words") << "compress scan quality" << QStringList({ "optimize.images", "convert.scan", "optimize.compress" });
    QTest::newRow("two words, a typo") << "compare documetns" << QStringList({ "review.compare", "optimize.compress", "pages.split" });
    // More edits than the one typo of the search (two swaps), never the first character
    QTest::newRow("two swaps") << "tiemstmap" << QStringList({ "protect.timestamp" });
    QTest::newRow("longer word") << "spliting" << QStringList({ "pages.split" });
    QTest::newRow("converting") << "converting" << QStringList({ "optimize.bitonal", "optimize.grayscale" });
    // A swap the search finds too: the nearest tools are its best matches
    QTest::newRow("encyrpt") << "encyrpt" << QStringList({ "protect.certificate-encrypt", "protect.password", "protect.permissions" });
    // Nothing close enough: the catalog has no watermark tool, nonsense, another first
    // character, a common word with nonsense, short words, a keyword three edits away
    QTest::newRow("no watermark tool") << "wotermrak" << QStringList();
    QTest::newRow("nonsense") << "xyzq" << QStringList();
    QTest::newRow("nonsense words") << "xyzq qwerty" << QStringList();
    QTest::newRow("first character") << "xompress" << QStringList();
    QTest::newRow("common word") << "pdf xyzq" << QStringList();
    QTest::newRow("short words") << "the of and" << QStringList();
    QTest::newRow("weak keyword") << "attachmnt" << QStringList();
    QTest::newRow("empty") << "" << QStringList();
    QTest::newRow("punctuation") << " !!! ... " << QStringList();
}

void AppSearchTest::toolSearchNearest()
{
    QFETCH(QString, query);
    QFETCH(QStringList, expected);

    QStringList ids;
    for (const pdf::PDFDocumentToolSearchMatch& match : pdf::PDFDocumentToolSearch::searchNearest(query))
    {
        QVERIFY(match.tool);
        QVERIFY(match.score > 0);
        QCOMPARE(match.field == pdf::PDFDocumentToolSearchMatch::Field::Keyword, !match.keyword.isEmpty());
        ids << match.tool->getId();
    }
    QCOMPARE(ids, expected);

    // The same query gives the same tools (deterministic) also as a query object
    QStringList again;
    for (const pdf::PDFDocumentToolSearchMatch& match : pdf::PDFDocumentToolSearch::searchNearest(pdf::PDFSearchQuery(query)))
    {
        again << match.tool->getId();
    }
    QCOMPARE(again, expected);
}

void AppSearchTest::toolSearchNearestRules()
{
    using Search = pdf::PDFDocumentToolSearch;
    const QString query = QStringLiteral("compress scan quality");

    // Excluded (unavailable) tools are never offered, the next ones take their places
    const std::vector<pdf::PDFDocumentToolSearchMatch> excluded = Search::searchNearest(query, { QStringLiteral("optimize.images") });
    QVERIFY(!excluded.empty());
    for (const pdf::PDFDocumentToolSearchMatch& match : excluded)
    {
        QVERIFY(match.tool->getId() != QLatin1String("optimize.images"));
    }
    QCOMPARE(excluded.front().tool->getId(), QStringLiteral("convert.scan"));

    // At most three, the count of the caller bounded
    QVERIFY(Search::searchNearest(query, QStringList(), 0).empty());
    QVERIFY(Search::searchNearest(query, QStringList(), -5).empty());
    QCOMPARE(Search::searchNearest(query, QStringList(), 1).size(), size_t(1));
    QCOMPARE(Search::searchNearest(query, QStringList(), 100).size(), size_t(Search::MAXIMUM_NEAREST));
    QVERIFY(Search::searchNearest(pdf::PDFSearchQuery()).empty());

    // Ties keep the order of the catalog, scores never grow down the list within the same words
    const std::vector<pdf::PDFDocumentToolSearchMatch> converting = Search::searchNearest(QStringLiteral("converting"));
    QCOMPARE(converting.size(), size_t(2));
    QCOMPARE(converting[0].score, converting[1].score);
    QVERIFY(pdf::PDFDocumentToolCatalog::getToolIndex(converting[0].tool->getId()) < pdf::PDFDocumentToolCatalog::getToolIndex(converting[1].tool->getId()));

    // The limits of the edits by the length of the word of the query
    QCOMPARE(pdf::PDFSearchQuery::getNearDistanceLimit(0), 0);
    QCOMPARE(pdf::PDFSearchQuery::getNearDistanceLimit(4), 0);
    QCOMPARE(pdf::PDFSearchQuery::getNearDistanceLimit(5), 2);
    QCOMPARE(pdf::PDFSearchQuery::getNearDistanceLimit(7), 2);
    QCOMPARE(pdf::PDFSearchQuery::getNearDistanceLimit(8), 3);
    QCOMPARE(pdf::PDFSearchQuery::getNearDistanceLimit(64), 3);

    // 46 tools: well below one millisecond for a typical query (the time printed)
    QElapsedTimer timer;
    timer.start();
    constexpr int ROUNDS = 200;
    for (int i = 0; i < ROUNDS; ++i)
    {
        Search::searchNearest(query);
    }
    const double milliseconds = double(timer.nsecsElapsed()) / 1e6 / ROUNDS;
    qInfo("nearest tools of \"%s\": %.3f ms per query", qPrintable(query), milliseconds);
    QVERIFY(milliseconds < 5.0 * SearchTestHelper::getTimeoutFactor());
}

void AppSearchTest::toolSearchNearestHostile()
{
    using Search = pdf::PDFDocumentToolSearch;

    // A text of 10 kB, controls and bidirectional characters, words over the word limit
    QVERIFY(Search::searchNearest(QString(10240, QLatin1Char('a'))).size() <= size_t(Search::MAXIMUM_NEAREST));
    QVERIFY(Search::searchNearest(QStringLiteral("compress ").repeated(2000)).size() <= size_t(Search::MAXIMUM_NEAREST));
    QVERIFY(Search::searchNearest(QChar(0x202E) + QStringLiteral("compress") + QChar(0) + QChar(0x200B) + QChar(0x2028) + QStringLiteral("scan")).size() <= size_t(Search::MAXIMUM_NEAREST));
    QVERIFY(Search::searchNearest(QString(70, QChar(0xD800))).empty());

    // Random texts: never a crash, at most three valid tools, the same result again
    QRandomGenerator generator(20261026);
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 2000; ++i)
    {
        const QString text = i % 2 ? SearchTestHelper::randomText(generator, int(generator.bounded(1, 300)))
                                   : QString::fromLatin1(QByteArray::number(generator.generate64(), 36)) + QLatin1Char(' ') + QString::fromLatin1(QByteArray::number(generator.generate(), 36));
        const std::vector<pdf::PDFDocumentToolSearchMatch> first = Search::searchNearest(text);
        const std::vector<pdf::PDFDocumentToolSearchMatch> second = Search::searchNearest(text);
        QVERIFY(first.size() <= size_t(Search::MAXIMUM_NEAREST));
        QCOMPARE(first.size(), second.size());
        for (size_t j = 0; j < first.size(); ++j)
        {
            QVERIFY(first[j].tool && pdf::PDFDocumentToolCatalog::findTool(first[j].tool->getId()));
            QCOMPARE(first[j].tool, second[j].tool);
        }
    }
    qInfo("nearest tools of 4000 random texts: %lld ms", qint64(timer.elapsed()));
}

void AppSearchTest::editDistance_data()
{
    QTest::addColumn<QString>("first");
    QTest::addColumn<QString>("second");
    QTest::addColumn<int>("limit");
    QTest::addColumn<int>("distance");

    QTest::newRow("equal") << "merge" << "merge" << 0 << 0;
    QTest::newRow("changed") << "merge" << "marge" << 2 << 1;
    QTest::newRow("adjacent swap") << "merge" << "mrege" << 2 << 1;
    QTest::newRow("two swaps") << "timestamp" << "tiemstmap" << 3 << 2;
    QTest::newRow("added") << "split" << "spliting" << 3 << 3;
    QTest::newRow("kitten") << "kitten" << "sitting" << 5 << 3;
    QTest::newRow("over the limit") << "abcdef" << "uvwxyz" << 2 << 3;
    QTest::newRow("lengths over the limit") << "abc" << "" << 1 << 2;
    QTest::newRow("both empty") << "" << "" << 0 << 0;
    QTest::newRow("negative limit") << "a" << "b" << -1 << 1;
    QTest::newRow("too long") << QString(65, QLatin1Char('a')) << QString(65, QLatin1Char('a')) << 3 << 4;
    QTest::newRow("longest") << QString(64, QLatin1Char('a')) << QString(63, QLatin1Char('a')) + QLatin1Char('b') << 3 << 1;
}

void AppSearchTest::editDistance()
{
    QFETCH(QString, first);
    QFETCH(QString, second);
    QFETCH(int, limit);
    QFETCH(int, distance);

    QCOMPARE(pdf::PDFSearchQuery::getEditDistance(first, second, limit), distance);
    QCOMPARE(pdf::PDFSearchQuery::getEditDistance(second, first, limit), distance);
}

// ---------------------------------------------------------------- engine

void AppSearchTest::groups()
{
    QCOMPARE(pdf::PDFAppSearchGroups::getGroups().size(), size_t(6));
    for (const pdf::PDFAppSearchGroup group : pdf::PDFAppSearchGroups::getGroups())
    {
        const QString id = pdf::PDFAppSearchGroups::getId(group);
        QVERIFY(!id.isEmpty());
        QCOMPARE(pdf::PDFAppSearchGroups::findGroup(id), std::make_optional(group));
        QVERIFY(!pdf::PDFAppSearchGroups::getTitle(group).isEmpty());
        QVERIFY(!pdf::PDFAppSearchGroups::getName(group).isEmpty());
    }

    QVERIFY(!pdf::PDFAppSearchGroups::findGroup(QStringLiteral("all")));
    QVERIFY(!pdf::PDFAppSearchGroups::findGroup(QString()));
    QVERIFY(!pdf::PDFAppSearchGroups::findGroup(QStringLiteral("TOOLS")));

    const pdf::PDFAppSearchGroup invalid = static_cast<pdf::PDFAppSearchGroup>(42);
    QVERIFY(pdf::PDFAppSearchGroups::getId(invalid).isEmpty());
    QVERIFY(pdf::PDFAppSearchGroups::getTitle(invalid).isEmpty());
    QVERIFY(pdf::PDFAppSearchGroups::getName(invalid).isEmpty());

    pdf::PDFAppSearchResults results;
    QVERIFY(!results.getGroup(invalid));
    QCOMPARE(results.getCount(invalid), 0);
    QVERIFY(!results.findResult(invalid, QStringLiteral("x")));
    QCOMPARE(pdf::PDFAppSearchEngine::getToolHue(42), pdf::PDFAccentHue::Neutral);
}

void AppSearchTest::engineGroups()
{
    pdf::PDFAppCommandRegistry commands;
    pdf::PDFAppCommands::registerBuiltinCommands(&commands);
    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);

    pdf::PDFAppSearchData data = SearchTestHelper::createData(&commands, &settings);
    const qint64 yesterday = QDateTime(QDate(2026, 10, 20), QTime(9, 0)).toMSecsSinceEpoch();
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("C:/Users/Jakub/Documents/Contract_signed.pdf"), yesterday));
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("D:/Projects/Sales/Signed_Offer_2026.pdf"), yesterday - 86400000LL * 40, true));
    data.recentFiles.push_back(SearchTestHelper::createFile(QString(), yesterday));

    // A user shortcut replaces the default one
    data.userShortcuts[pdf::PDFAppCommands::newTab()] = QStringLiteral("Ctrl+Shift+N");

    const pdf::PDFAppSearchEngine engine;

    // Tools: the route /tools/{toolId}, the badge of the category
    const pdf::PDFAppSearchResults merge = engine.search(QStringLiteral("merge"), data);
    const pdf::PDFAppSearchResult* tool = merge.findResult(pdf::PDFAppSearchGroup::Tools, QStringLiteral("pages.merge"));
    QVERIFY(tool);
    QCOMPARE(tool->route, pdf::PDFAppRoutes::tool(QStringLiteral("pages.merge")));
    QCOMPARE(tool->hue, pdf::PDFAccentHue::Amber);
    QCOMPARE(tool->action, pdf::PDFAppSearchResult::Action::Navigate);
    QVERIFY(!tool->iconName.isEmpty());
    QVERIFY(!tool->meta.isEmpty());
    QCOMPARE(merge.getGroup(pdf::PDFAppSearchGroup::Tools)->results.front().key, QStringLiteral("pages.merge"));

    // Reason of a match by a keyword
    const pdf::PDFAppSearchResults join = engine.search(QStringLiteral("join"), data);
    const pdf::PDFAppSearchResult* joinTool = join.findResult(pdf::PDFAppSearchGroup::Tools, QStringLiteral("pages.merge"));
    QVERIFY(joinTool);
    QVERIFY(joinTool->subtitle.contains(QStringLiteral("“join")));

    // Commands: the shortcut of the user, the action RunCommand
    const pdf::PDFAppSearchResults tab = engine.search(QStringLiteral("new tab"), data);
    const pdf::PDFAppSearchResult* command = tab.findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab());
    QVERIFY(command);
    QCOMPARE(command->action, pdf::PDFAppSearchResult::Action::RunCommand);
    QCOMPARE(command->commandId, pdf::PDFAppCommands::newTab());
    QCOMPARE(command->meta, QKeySequence(QStringLiteral("Ctrl+Shift+N")).toString(QKeySequence::NativeText));
    QCOMPARE(tab.getGroup(pdf::PDFAppSearchGroup::Commands)->results.front().key, pdf::PDFAppCommands::newTab());

    // Settings: the route of the section and the anchor
    const pdf::PDFAppSearchResults color = engine.search(QStringLiteral("color scheme"), data);
    const pdf::PDFAppSearchResult* setting = color.findResult(pdf::PDFAppSearchGroup::Settings, pdf::PDFSettingKeys::colorScheme());
    QVERIFY(setting);
    QCOMPARE(setting->route.toString(), QStringLiteral("/settings/general#color-scheme"));
    QVERIFY(setting->subtitle.startsWith(QStringLiteral("Settings › General")));
    QCOMPARE(engine.search(QStringLiteral("dark mode"), data).getCount(pdf::PDFAppSearchGroup::Settings), 1);

    // Documents: the name and the folder, the action OpenDocument, Pinned / Recent
    const pdf::PDFAppSearchResults sign = engine.search(QStringLiteral("signed"), data);
    QCOMPARE(sign.getCount(pdf::PDFAppSearchGroup::Documents), 2);
    const pdf::PDFAppSearchResult* contract = sign.findResult(pdf::PDFAppSearchGroup::Documents, QStringLiteral("C:/Users/Jakub/Documents/Contract_signed.pdf"));
    QVERIFY(contract);
    QCOMPARE(contract->action, pdf::PDFAppSearchResult::Action::OpenDocument);
    QCOMPARE(contract->title, QStringLiteral("Contract_signed.pdf"));
    QVERIFY(contract->isFileName);
    QVERIFY(contract->subtitle.endsWith(QStringLiteral("Opened yesterday")));
    QCOMPARE(contract->meta, QStringLiteral("Recent"));
    const pdf::PDFAppSearchResult* offer = sign.findResult(pdf::PDFAppSearchGroup::Documents, QStringLiteral("D:/Projects/Sales/Signed_Offer_2026.pdf"));
    QVERIFY(offer);
    QCOMPARE(offer->meta, QStringLiteral("Pinned"));
    QCOMPARE(engine.search(QStringLiteral("projects sales"), data).getCount(pdf::PDFAppSearchGroup::Documents), 1);

    // Help: topics and headings route to /help/<id>#<anchor>; videos open https
    const pdf::PDFAppSearchResults portable = engine.search(QStringLiteral("portable"), data);
    const pdf::PDFAppSearchResult* topic = portable.findResult(pdf::PDFAppSearchGroup::Help, QStringLiteral("/help/portable-mode"));
    QVERIFY(topic);
    QCOMPARE(topic->route.toString(), QStringLiteral("/help/portable-mode"));
    QCOMPARE(topic->meta, QStringLiteral("Manual"));
    QVERIFY(topic->subtitle.startsWith(QStringLiteral("User manual")));

    // A heading with all words is found with its anchor, a word of the keywords finds the topic
    QVERIFY(engine.search(QStringLiteral("restore the last session"), data).findResult(pdf::PDFAppSearchGroup::Help, QStringLiteral("/help/workspaces#restore-the-last-session")));
    QVERIFY(engine.search(QStringLiteral("usb"), data).findResult(pdf::PDFAppSearchGroup::Help, QStringLiteral("/help/portable-mode")));

    bool hasHeading = false;
    const pdf::PDFAppSearchResults headingResults = engine.search(QStringLiteral("what is searched"), data);
    for (const pdf::PDFAppSearchResult& result : headingResults.getGroup(pdf::PDFAppSearchGroup::Help)->results)
    {
        if (result.key.contains(QLatin1Char('#')))
        {
            hasHeading = true;
            QVERIFY(result.route.isValid());
            QVERIFY(!result.route.getFragment().isEmpty());
        }
    }
    QVERIFY(hasHeading);

    const pdf::PDFSupportVideo& video = pdf::PDFSupportVideoCatalog::getVideos().front();
    const pdf::PDFAppSearchResults videoResults = engine.search(video.getTitle(), data);
    const pdf::PDFAppSearchResult* videoResult = videoResults.findResult(pdf::PDFAppSearchGroup::Help, QStringLiteral("video:%1").arg(video.getId()));
    QVERIFY(videoResult);
    QCOMPARE(videoResult->action, pdf::PDFAppSearchResult::Action::OpenUrl);
    QVERIFY(videoResult->isExternal);
    QCOMPARE(videoResult->url.scheme(), QStringLiteral("https"));
    QCOMPARE(videoResult->meta, QStringLiteral("YouTube"));

    data.includeVideos = false;
    QVERIFY(!engine.search(video.getTitle(), data).findResult(pdf::PDFAppSearchGroup::Help, QStringLiteral("video:%1").arg(video.getId())));

    // Without the registries and the manual only the tools remain
    pdf::PDFAppSearchData empty;
    const pdf::PDFAppSearchResults emptyResults = engine.search(QStringLiteral("tab"), empty);
    QCOMPARE(emptyResults.getCount(pdf::PDFAppSearchGroup::Commands), 0);
    QCOMPARE(emptyResults.getCount(pdf::PDFAppSearchGroup::Settings), 0);
    QCOMPARE(SearchTestHelper::videoKeys(engine.search(video.getTitle(), empty)), QStringList());

    // A null context loads the static catalogs only, without the video tutorials
    const pdf::PDFAppSearchData loaded = pdf::PDFAppSearchData::load(nullptr);
    QVERIFY(!loaded.includeVideos);
    QVERIFY(!loaded.commandRegistry);
    QVERIFY(loaded.helpCatalog);
    QVERIFY(loaded.recentFiles.empty());
}

void AppSearchTest::engineAiRows()
{
    // The rows of Connection and Permissions of the page AI (step 7, review RQ7):
    // found as settings, each leads to /ai#<anchor>, which the page shows
    pdf::PDFAppCommandRegistry commands;
    pdf::PDFAppCommands::registerBuiltinCommands(&commands);
    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    const pdf::PDFAppSearchData data = SearchTestHelper::createData(&commands, &settings);
    const pdf::PDFAppSearchEngine engine;

#ifndef PDF4QT_NO_MCP
    struct Row
    {
        QString text;
        QString anchor;
        QString subtitle;
    };
    const std::vector<Row> rows = {
        { QStringLiteral("port"), QStringLiteral("port"), QStringLiteral("AI › Connection") },
        { QStringLiteral("network access"), QStringLiteral("network-access"), QStringLiteral("AI › Connection") },
        { QStringLiteral("require access token"), QStringLiteral("require-access-token"), QStringLiteral("AI › Connection") },
        { QStringLiteral("access token"), QStringLiteral("access-token"), QStringLiteral("AI › Connection") },
        { QStringLiteral("start with pdf4qt"), QStringLiteral("start-with-pdf4qt"), QStringLiteral("AI › Connection") },
        { QStringLiteral("read documents"), QStringLiteral("read-documents"), QStringLiteral("AI › Permissions") },
        { QStringLiteral("edit documents"), QStringLiteral("edit-documents"), QStringLiteral("AI › Permissions") },
        { QStringLiteral("open and save files"), QStringLiteral("open-and-save-files"), QStringLiteral("AI › Permissions") }
    };

    for (const Row& row : rows)
    {
        const pdf::PDFAppSearchResults results = engine.search(row.text, data);
        const pdf::PDFAppSearchResult* result = results.findResult(pdf::PDFAppSearchGroup::Settings, QStringLiteral("ai.") + row.anchor);
        QVERIFY2(result, qPrintable(row.text));
        QCOMPARE(result->route.toString(), QStringLiteral("/ai#") + row.anchor);
        QCOMPARE(result->subtitle, row.subtitle);
        QCOMPARE(result->action, pdf::PDFAppSearchResult::Action::Navigate);
        QVERIFY(!result->title.isEmpty());
    }

    // Keywords: "mcp" and "assistant" find the rows, a permission by its states
    QCOMPARE(engine.search(QStringLiteral("mcp port"), data).findResult(pdf::PDFAppSearchGroup::Settings, QStringLiteral("ai.port")) != nullptr, true);
    QVERIFY(engine.search(QStringLiteral("assistant permission"), data).getCount(pdf::PDFAppSearchGroup::Settings) >= 3);

    // Without the registry of the settings nothing of the page AI is found
    pdf::PDFAppSearchData empty;
    QCOMPARE(engine.search(QStringLiteral("edit documents"), empty).getCount(pdf::PDFAppSearchGroup::Settings), 0);

    // Every route opens the page AI with its row highlighted (never Page Not Found)
    SearchFixture fixture;
    for (const Row& row : rows)
    {
        fixture.navigate(QStringLiteral("/ai#") + row.anchor);
        pdf::PDFAppAiPage* page = qobject_cast<pdf::PDFAppAiPage*>(fixture.currentPage());
        QVERIFY2(page, qPrintable(row.anchor));
        QVERIFY2(page->findSettingRow(row.anchor), qPrintable(row.anchor));
        QTRY_VERIFY2(page->findSettingRow(row.anchor)->isHighlighted(), qPrintable(row.anchor));
    }
#else
    QVERIFY(!engine.search(QStringLiteral("mcp port"), data).findResult(pdf::PDFAppSearchGroup::Settings, QStringLiteral("ai.port")));
    QVERIFY(!engine.search(QStringLiteral("AI"), data).findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/ai")));
#endif
}

void AppSearchTest::engineRanking()
{
    pdf::PDFAppSearchData data = SearchTestHelper::createData(nullptr, nullptr);
    data.includeVideos = false;
    const qint64 time = QDateTime(QDate(2026, 10, 1), QTime(9, 0)).toMSecsSinceEpoch();
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/Reports/annual.pdf"), time));     // folder only
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/b/reportage.pdf"), time));        // title prefix
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/b/report.pdf"), time));           // title exact
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/b/report summary.pdf"), time));   // title starts by the query
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/b/repotr.pdf"), time));           // a typo

    const pdf::PDFAppSearchEngine engine;
    const pdf::PDFAppSearchResults ranked = engine.search(QStringLiteral("report"), data);
    const QStringList order = SearchTestHelper::keys(ranked, pdf::PDFAppSearchGroup::Documents);
    QCOMPARE(order.size(), 5);
    QCOMPARE(order[0], QStringLiteral("/a/b/report.pdf"));
    QCOMPARE(order.last(), QStringLiteral("/a/Reports/annual.pdf"));
    QVERIFY(order.indexOf(QStringLiteral("/a/b/report summary.pdf")) < order.indexOf(QStringLiteral("/a/b/repotr.pdf")));
    QVERIFY(order.indexOf(QStringLiteral("/a/b/report summary.pdf")) < order.indexOf(QStringLiteral("/a/b/reportage.pdf")));

    // The name keeps its extension: "report.pdf" and "report summary.pdf" both
    // start by the query (no exact title), the order of Recent decides the tie
    const pdf::PDFAppSearchResult* exact = ranked.findResult(pdf::PDFAppSearchGroup::Documents, QStringLiteral("/a/b/report.pdf"));
    const pdf::PDFAppSearchResult* summary = ranked.findResult(pdf::PDFAppSearchGroup::Documents, QStringLiteral("/a/b/report summary.pdf"));
    QVERIFY(exact && summary);
    QCOMPARE(exact->score, summary->score);
    std::swap(data.recentFiles[2], data.recentFiles[3]);
    QCOMPARE(SearchTestHelper::keys(engine.search(QStringLiteral("report"), data), pdf::PDFAppSearchGroup::Documents).front(), QStringLiteral("/a/b/report summary.pdf"));
    QCOMPARE(SearchTestHelper::keys(engine.search(QStringLiteral("report pdf"), data), pdf::PDFAppSearchGroup::Documents).front(), QStringLiteral("/a/b/report.pdf"));

    // The limit of a group keeps the count of all matches
    pdf::PDFAppSearchData many = SearchTestHelper::createData(nullptr, nullptr);
    for (int i = 0; i < pdf::PDFAppSearchEngine::MAXIMUM_GROUP_RESULTS + 20; ++i)
    {
        many.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/x/report_%1.pdf").arg(i), time + i));
    }
    const pdf::PDFAppSearchResults manyResults = engine.search(QStringLiteral("report"), many);
    QCOMPARE(manyResults.getCount(pdf::PDFAppSearchGroup::Documents), pdf::PDFAppSearchEngine::MAXIMUM_GROUP_RESULTS + 20);
    QCOMPARE(int(manyResults.getGroup(pdf::PDFAppSearchGroup::Documents)->results.size()), pdf::PDFAppSearchEngine::MAXIMUM_GROUP_RESULTS);
    std::vector<pdf::PDFAppSearchResult> all;
    pdf::PDFAppDocumentSearchProvider().search(pdf::PDFSearchQuery(QStringLiteral("report")), many, all);
    QCOMPARE(int(all.size()), pdf::PDFAppSearchEngine::MAXIMUM_GROUP_RESULTS + 20);
    QCOMPARE(pdf::PDFAppDocumentSearchProvider().getGroup(), pdf::PDFAppSearchGroup::Documents);
    QCOMPARE(manyResults.getTotalCount(), manyResults.getCount(pdf::PDFAppSearchGroup::Documents) + manyResults.getCount(pdf::PDFAppSearchGroup::Tools) +
                                             manyResults.getCount(pdf::PDFAppSearchGroup::Pages) + manyResults.getCount(pdf::PDFAppSearchGroup::Help));
}

void AppSearchTest::exactKeywordBeforeTypo_data()
{
    QTest::addColumn<QString>("text");
    QTest::newRow("scanner") << QStringLiteral("scanner");      // One edit from "Scanned" of Prepare Scanned Pages
    QTest::newRow("feeder") << QStringLiteral("feeder");
    QTest::newRow("flatbed") << QStringLiteral("flatbed");
}

void AppSearchTest::keywordsOfScan()
{
    // What a user calls the work with a stack of sheets
    for (const char* text : { "blank pages", "both sides", "duplex" })
    {
        const std::vector<pdf::PDFDocumentToolSearchMatch> tools = pdf::PDFDocumentToolSearch::search(QString::fromLatin1(text));
        QVERIFY2(std::any_of(tools.cbegin(), tools.cend(), [](const pdf::PDFDocumentToolSearchMatch& match) { return match.tool->getId() == QStringLiteral("convert.scan"); }), text);
    }
}

void AppSearchTest::exactKeywordBeforeTypo()
{
    // The word of the user is a keyword of Scan to PDF; a title, which is only near to it, comes later - in the tools and
    // in the help
    QFETCH(QString, text);
    const pdf::PDFSearchQuery query(text);
    const std::vector<pdf::PDFDocumentToolSearchMatch> tools = pdf::PDFDocumentToolSearch::search(query);
    QVERIFY(!tools.empty());
    QCOMPARE(tools.front().tool->getId(), QStringLiteral("convert.scan"));
    QCOMPARE(tools.front().field, pdf::PDFDocumentToolSearchMatch::Field::Keyword);

    pdf::PDFAppSearchData data = SearchTestHelper::createData(nullptr, nullptr);
    data.includeVideos = false;
    const pdf::PDFAppSearchResults results = pdf::PDFAppSearchEngine().search(text, data);
    QCOMPARE(SearchTestHelper::keys(results, pdf::PDFAppSearchGroup::Help).value(0), QStringLiteral("/help/tool-convert-scan"));
}

void AppSearchTest::toolSearchFieldRanks()
{
    // Each word of the keywords of each tool: the titles by their words or beginnings, then the exact keywords, then what
    // is only near to a title
    const auto getRank = [](const pdf::PDFSearchQuery& query, const pdf::PDFDocumentToolCatalogEntry& tool)
    {
        pdf::PDFSearchMatchQuality title = std::max(query.matchText(tool.getTitle()), query.matchText(tool.getSourceTitle()));
        if (title == pdf::PDFSearchMatchQuality::Exact || title == pdf::PDFSearchMatchQuality::Prefix)
        {
            return 0;
        }
        for (const QString& keyword : tool.getKeywords())
        {
            if (query.matchText(keyword) == pdf::PDFSearchMatchQuality::Exact)
            {
                return 1;
            }
        }
        return title == pdf::PDFSearchMatchQuality::Typo ? 2 : 3;
    };
    std::set<QString> words;
    for (const pdf::PDFDocumentToolCatalogEntry& tool : pdf::PDFDocumentToolCatalog::getTools())
    {
        for (const QString& keyword : tool.getKeywords())
        {
            const QStringList keywordWords = pdf::PDFSearchQuery::splitWords(keyword);
            words.insert(keywordWords.cbegin(), keywordWords.cend());
        }
    }
    QVERIFY(words.size() > 100);
    int typoCount = 0;
    for (const QString& word : words)
    {
        const pdf::PDFSearchQuery query(word);
        int lastRank = 0;
        for (const pdf::PDFDocumentToolSearchMatch& match : pdf::PDFDocumentToolSearch::search(query))
        {
            const int rank = getRank(query, *match.tool);
            QVERIFY2(rank >= lastRank, qPrintable(word + QLatin1Char(' ') + match.tool->getId()));
            lastRank = rank;
            typoCount += rank == 2 ? 1 : 0;
        }
    }
    QVERIFY(typoCount > 0);
}

void AppSearchTest::engineEmptyAndHostile_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("isEmpty");

    QTest::newRow("empty") << QString() << true;
    QTest::newRow("spaces") << "    " << true;
    QTest::newRow("punctuation") << "!!! ??? ..." << true;
    QTest::newRow("controls") << QStringLiteral("\u0001\u0002\u0003") << true;
    QTest::newRow("10 kB") << QString(10240, QLatin1Char('a')) << false;
    QTest::newRow("10 kB words") << QStringLiteral("merge ").repeated(2000) << false;
    QTest::newRow("html") << "<b>merge</b><img src=x>" << false;
    QTest::newRow("percent") << "%1 %2 %n" << false;
    QTest::newRow("route") << "/settings/../..%00" << false;
    QTest::newRow("bidi") << QStringLiteral("\u202Emerge") << false;
    QTest::newRow("surrogates") << QString(QChar(0xDC00)) + QString(QChar(0xD800)) << true;
}

void AppSearchTest::engineEmptyAndHostile()
{
    QFETCH(QString, text);
    QFETCH(bool, isEmpty);

    pdf::PDFAppCommandRegistry commands;
    pdf::PDFAppCommands::registerBuiltinCommands(&commands);
    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    const pdf::PDFAppSearchData data = SearchTestHelper::createData(&commands, &settings);

    const pdf::PDFAppSearchEngine engine;
    const pdf::PDFAppSearchResults results = engine.search(text, data);
    QCOMPARE(results.isEmptyQuery, isEmpty);
    QVERIFY(results.text.size() <= pdf::PDFSearchQuery::MAXIMUM_LENGTH);
    QCOMPARE(results.groups.size(), size_t(6));
    if (isEmpty)
    {
        QCOMPARE(results.getTotalCount(), 0);
    }
}

void AppSearchTest::engineRandom()
{
    // Random untrusted texts never crash and give the same result again
    pdf::PDFAppCommandRegistry commands;
    pdf::PDFAppCommands::registerBuiltinCommands(&commands);
    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    pdf::PDFAppSearchData data = SearchTestHelper::createData(&commands, &settings);
    QRandomGenerator generator(20261021);
    for (int i = 0; i < 50; ++i)
    {
        data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/r/") + SearchTestHelper::randomText(generator, 12) + QStringLiteral(".pdf"), i));
    }

    const pdf::PDFAppSearchEngine engine;
    for (int i = 0; i < 200; ++i)
    {
        const QString text = SearchTestHelper::randomText(generator, int(generator.bounded(40)));
        const pdf::PDFAppSearchResults first = engine.search(text, data);
        const pdf::PDFAppSearchResults second = engine.search(text, data);
        QCOMPARE(first.getTotalCount(), second.getTotalCount());
        QCOMPARE(first.text, second.text);
        QVERIFY(!pdf::PDFAppSearchEngine::getVisibleText(text, 64).isNull() || text.isEmpty());
    }
}

void AppSearchTest::engineTranslations()
{
    // The translated texts and the English ones are searched both
    SearchTestTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));

    pdf::PDFAppCommandRegistry commands;
    pdf::PDFAppCommands::registerBuiltinCommands(&commands);
    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    const pdf::PDFAppSearchData data = SearchTestHelper::createData(&commands, &settings);
    const pdf::PDFAppSearchEngine engine;

    const pdf::PDFAppSearchResults german = engine.search(QStringLiteral("zusammenfuhren"), data);
    const pdf::PDFAppSearchResult* merge = german.findResult(pdf::PDFAppSearchGroup::Tools, QStringLiteral("pages.merge"));
    QVERIFY(merge);
    QCOMPARE(merge->title, QStringLiteral("Zusammenführen"));
    QVERIFY(engine.search(QStringLiteral("merge"), data).findResult(pdf::PDFAppSearchGroup::Tools, QStringLiteral("pages.merge")));

    QVERIFY(engine.search(QStringLiteral("neuer"), data).findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab()));
    QVERIFY(engine.search(QStringLiteral("new tab"), data).findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab()));
    QVERIFY(engine.search(QStringLiteral("farbschema"), data).findResult(pdf::PDFAppSearchGroup::Settings, pdf::PDFSettingKeys::colorScheme()));
    QVERIFY(engine.search(QStringLiteral("color scheme"), data).findResult(pdf::PDFAppSearchGroup::Settings, pdf::PDFSettingKeys::colorScheme()));

    QCoreApplication::removeTranslator(&translator);
}

void AppSearchTest::engineSpeed()
{
    // A big Recent list (pinned files are never pruned): one search of the popup
    // must not block the user interface
    pdf::PDFAppCommandRegistry commands;
    pdf::PDFAppCommands::registerBuiltinCommands(&commands);
    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    pdf::PDFAppSearchData data = SearchTestHelper::createData(&commands, &settings);
    constexpr int COUNT = 20000;
    for (int i = 0; i < COUNT; ++i)
    {
        data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("C:/Users/Someone/Documents/Folder %1/Quarterly report %2 (draft).pdf").arg(i % 97).arg(i), i, i % 3 == 0));
    }

    const pdf::PDFAppSearchEngine engine;
    QElapsedTimer timer;
    timer.start();
    const pdf::PDFAppSearchResults results = engine.search(QStringLiteral("quartely rep"), data);
    const qint64 elapsed = timer.elapsed();
    qInfo("Search of %d recent files: %lld ms", COUNT, elapsed);
    QCOMPARE(results.getCount(pdf::PDFAppSearchGroup::Documents), COUNT);
    // About 100 ms in Release with 30 test processes at once; the limit leaves
    // room for builds running on the machine at the same time
    QVERIFY2(elapsed < 1000 * SearchTestHelper::getTimeoutFactor(), qPrintable(QStringLiteral("%1 ms").arg(elapsed)));

    timer.restart();
    const pdf::PDFAppSearchResults none = engine.search(QStringLiteral("zzzzzz"), data);
    qInfo("Search of %d recent files without a match: %lld ms", COUNT, timer.elapsed());
    QCOMPARE(none.getCount(pdf::PDFAppSearchGroup::Documents), 0);
}

void AppSearchTest::openedText()
{
    // A fixed "now": the result does not depend on the real date (midnight); the
    // times are local times of the same zone as "now", so any time zone gives the
    // same days. The machine is Czech, the texts are in the language of the user
    // interface (O17)
    std::optional<pdftest::AppSystemLocaleGuard> guard(std::in_place, pdftest::AppSystemLocaleGuard::czech());
    const QDateTime now(QDate(2026, 10, 21), QTime(12, 0));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 10, 21), QTime(0, 0)).toMSecsSinceEpoch(), now), QStringLiteral("Opened today"));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 10, 21), QTime(8, 0)).toMSecsSinceEpoch(), now), QStringLiteral("Opened today"));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 10, 20), QTime(23, 59)).toMSecsSinceEpoch(), now), QStringLiteral("Opened yesterday"));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 10, 20), QTime(0, 0)).toMSecsSinceEpoch(), now), QStringLiteral("Opened yesterday"));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 10, 19), QTime(23, 59)).toMSecsSinceEpoch(), now), QStringLiteral("Oct 19"));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 9, 28), QTime(8, 0)).toMSecsSinceEpoch(), now), QStringLiteral("Sep 28"));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2025, 9, 12), QTime(8, 0)).toMSecsSinceEpoch(), now), QStringLiteral("Sep 12, 2025"));

    // Yesterday of the first day of a year is in the previous year
    const QDateTime newYear(QDate(2027, 1, 1), QTime(0, 30));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 12, 31), QTime(23, 0)).toMSecsSinceEpoch(), newYear), QStringLiteral("Opened yesterday"));
    QCOMPARE(pdf::PDFAppSearchEngine::getOpenedText(QDateTime(QDate(2026, 12, 30), QTime(23, 0)).toMSecsSinceEpoch(), newYear), QStringLiteral("Dec 30, 2026"));

    // Not a time, or a time out of the range of the dates
    QVERIFY(pdf::PDFAppSearchEngine::getOpenedText(0, now).isEmpty());
    QVERIFY(pdf::PDFAppSearchEngine::getOpenedText(-5, now).isEmpty());
    QVERIFY(pdf::PDFAppSearchEngine::getOpenedText(1000, QDateTime()).isEmpty());
    const QString farFuture = pdf::PDFAppSearchEngine::getOpenedText(std::numeric_limits<qint64>::max(), now);
    QVERIFY2(farFuture.isEmpty(), qPrintable(farFuture));

    // The counts of the groups in the language of the user interface
    QCOMPARE(pdf::PDFAppSearchPainter::getCountText(1234, 20000), QStringLiteral("1,234 of 20,000"));
    QCOMPARE(pdf::PDFAppSearchPainter::getCountText(20000, 20000), QStringLiteral("20,000"));
    guard.reset();
}

void AppSearchTest::visibleText()
{
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("sign"), 64), QStringLiteral("sign"));
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("a\u202Eb"), 64), QStringLiteral("a%E2%80%AEb"));
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QString(QChar(0xD800)), 64), QString(QChar(QChar::ReplacementCharacter)));
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("abcdef"), 3), QStringLiteral("abc") + QChar(0x2026));
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("abc"), 0), QString());
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("\U0001F600"), 64), QStringLiteral("\U0001F600"));
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("\U000E0001"), 64), QStringLiteral("%F3%A0%80%81"));
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("a b c"), 64), QStringLiteral("a%E2%80%A8b%E2%80%A9c"));
    QCOMPARE(pdf::PDFAppSearchEngine::getVisibleText(QStringLiteral("a\u0007​b"), 64), QStringLiteral("a%07%E2%80%8Bb"));
    QCOMPARE(pdf::PDFAppSearchEngine::getSettingsSectionTitle(QStringLiteral("security")), QStringLiteral("Security"));
    QCOMPARE(pdf::PDFAppSearchEngine::getSettingsSectionTitle(QStringLiteral("unknown")), QStringLiteral("unknown"));
}

void AppSearchTest::painterHelpers()
{
    QCOMPARE(pdf::PDFAppSearchPainter::getCountText(4, 6), QStringLiteral("4 of 6"));
    QCOMPARE(pdf::PDFAppSearchPainter::getCountText(6, 6), QStringLiteral("6"));
    QCOMPARE(pdf::PDFAppSearchPainter::getCountText(-1, 3), QStringLiteral("3"));
    QCOMPARE(pdf::PDFAppSearchPainter::getKeyCapSize(QStringLiteral("Enter")).height(), 18.0);

    // Defensive drawing: a null painter and empty rectangles draw nothing
    pdf::PDFAppSearchResult result;
    const pdf::PDFComponentPainter::State state;
    pdf::PDFAppSearchPainter::paintResultRow(nullptr, QRectF(0, 0, 100, 44), result, state, true);
    pdf::PDFAppSearchPainter::paintGroupHeader(nullptr, QRectF(0, 0, 100, 27), QStringLiteral("T"), QStringLiteral("1"), state);
    pdf::PDFAppSearchPainter::paintShowAll(nullptr, QRectF(0, 0, 100, 31), QStringLiteral("S"), state);
    pdf::PDFAppSearchPainter::paintKeyCap(nullptr, QRectF(0, 0, 10, 18), QStringLiteral("K"));
    QImage image(10, 10, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    pdf::PDFAppSearchPainter::paintResultRow(&painter, QRectF(), result, state, true);
    pdf::PDFAppSearchPainter::paintGroupHeader(&painter, QRectF(), QStringLiteral("T"), QStringLiteral("1"), state);
    pdf::PDFAppSearchPainter::paintShowAll(&painter, QRectF(), QStringLiteral("S"), state);
    pdf::PDFAppSearchPainter::paintKeyCap(&painter, QRectF(), QStringLiteral("K"));

    // A disabled row: text/disabled, no hover
    result.title = QStringLiteral("Merge");
    result.meta = QStringLiteral("Pages");
    result.isExternal = true;
    pdf::PDFAppSearchPainter::paintResultRow(&painter, QRectF(0, 0, 10, 10), result, pdf::PDFComponentPainter::State(QStyle::State_None), false);
    pdf::PDFAppSearchPainter::paintResultRow(&painter, QRectF(0, 0, 10, 10), result, pdf::PDFComponentPainter::State(QStyle::State_Enabled | QStyle::State_Sunken | QStyle::State_HasFocus), false);
    pdf::PDFAppSearchPainter::paintShowAll(&painter, QRectF(0, 0, 10, 10), QStringLiteral("S"), pdf::PDFComponentPainter::State(QStyle::State_None));
    pdf::PDFAppSearchPainter::paintShowAll(&painter, QRectF(0, 0, 10, 10), QStringLiteral("S"), pdf::PDFComponentPainter::State(QStyle::State_Enabled | QStyle::State_Sunken | QStyle::State_HasFocus, Qt::RightToLeft));
    pdf::PDFAppSearchPainter::paintGroupHeader(&painter, QRectF(0, 0, 10, 10), QStringLiteral("T"), QStringLiteral("1"), pdf::PDFComponentPainter::State(QStyle::State_None));
    painter.end();

    // Activation without a main window does nothing
    QWidget widget;
    QVERIFY(!pdf::PDFAppSearchActions::runCommand(&widget, pdf::PDFAppCommands::newTab()));
    QVERIFY(!pdf::PDFAppSearchActions::runCommand(nullptr, pdf::PDFAppCommands::newTab()));
    QVERIFY(!pdf::PDFAppSearchActions::openDocument(&widget, QStringLiteral("/x.pdf")));
    QVERIFY(!pdf::PDFAppSearchActions::openDocument(nullptr, QStringLiteral("/x.pdf")));

    // A controller of no field and a popup without a window are harmless
    pdf::PDFAppSearchController controller(nullptr);
    QVERIFY(!controller.isPopupOpen());
    controller.updateSearch();
    controller.closePopup();
    QVERIFY(!pdf::PDFAppSearchController::find(nullptr));

    pdf::PDFAppSearchPopup popup(nullptr);
    popup.open();
    popup.placeBelow(QRect(0, 0, 10, 10));
    QCOMPARE(popup.getRowCount(), 0);
    QVERIFY(!popup.getCurrentResult());
    QVERIFY(popup.getRowRect(0).isNull());
    QVERIFY(popup.getShowAllRect().isNull());
    popup.activateCurrent();
    popup.moveCurrentRow(1);
    QCOMPARE(popup.getCurrentRow(), -1);
}

// ------------------------------------------------------------------ page

void AppSearchTest::pageRoutes_data()
{
    QTest::addColumn<QString>("route");
    QTest::addColumn<bool>("isSearchPage");
    QTest::addColumn<QString>("group");

    QTest::newRow("text") << "/search?q=sign" << true << "";
    QTest::newRow("group") << "/search?q=sign&group=tools" << true << "tools";
    QTest::newRow("every group") << "/search?q=sign&group=help" << true << "help";
    QTest::newRow("pages") << "/search?q=sign&group=pages" << true << "pages";
    QTest::newRow("empty text") << "/search?q=" << true << "";
    QTest::newRow("no text") << "/search" << true << "";
    QTest::newRow("invalid group") << "/search?q=sign&group=all" << false << "";
    QTest::newRow("unknown key") << "/search?q=sign&x=1" << false << "";
    QTest::newRow("encoded") << "/search?q=%E2%80%AEsign" << true << "";
    QTest::newRow("control") << "/search?q=%00" << false << "";
}

void AppSearchTest::pageRoutes()
{
    QFETCH(QString, route);
    QFETCH(bool, isSearchPage);
    QFETCH(QString, group);

    SearchFixture fixture;
    fixture.navigate(route);
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QCOMPARE(page != nullptr, isSearchPage);
    if (!page)
    {
        QVERIFY(qobject_cast<pdf::PDFPageNotFoundPage*>(fixture.currentPage()));
        return;
    }

    QCOMPARE(fixture.currentTab(), static_cast<pdf::PDFAppTab*>(fixture.homeTab()));
    QCOMPARE(page->getGroup() ? pdf::PDFAppSearchGroups::getId(*page->getGroup()) : QString(), group);
    QCOMPARE(page->getTitle(), QStringLiteral("Search results"));
    QCOMPARE(fixture.homeTab()->getHeader()->getTitleLabel()->text(), QStringLiteral("Search results"));
    QCOMPARE(fixture.homeTab()->getHeader()->getSubtitleLabel()->text(), page->getHeaderSubtitle());

    // The chip of the group is checked; the field shows the text of the route
    QVERIFY(page->getChip(page->getGroup())->isChecked());
    QCOMPARE(fixture.field()->text(), page->getSearchText());
}

void AppSearchTest::pageStates()
{
    SearchFixture fixture;

    // Results (941:7081): the subtitle with the count, the rows, the current row
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    QVERIFY(!page->getEmptyState());
    QVERIFY(!page->getRows().isEmpty());
    QCOMPARE(page->getHeaderSubtitle(), QStringLiteral("%1 results for “sign” in tools, commands, settings, pages, documents and help.").arg(page->getResults().getTotalCount()));
    QCOMPARE(page->getCurrentRow(), page->getRows().front());

    // No results (955:142130): the empty state, Search the User Manual opens the Help tab
    fixture.navigate(QStringLiteral("/search?q=epub"));
    page = fixture.searchPage();
    QVERIFY(page);
    QVERIFY(page->getEmptyState());
    QVERIFY(page->getRows().isEmpty());
    QCOMPARE(page->getHeaderSubtitle(), QStringLiteral("No results for “epub” in tools, commands, settings, pages, documents and help."));
    QVERIFY(page->getEmptyState()->findChild<pdf::PDFLabel*>(QStringLiteral("searchEmptyTitle"))->text() == QStringLiteral("No results for “epub”"));
    QVERIFY(page->getSearchManualButton());
    QVERIFY(page->getSearchManualButton()->isVisible());
    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    page->getSearchManualButton()->click();
    SearchFixture::settle();
    QVERIFY(!navigated.isEmpty());
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), pdf::PDFAppRoute::parse(QStringLiteral("/help/manual")));
    QCOMPARE(fixture.currentTab()->getKind(), pdf::PDFAppTabKind::Help);

    // Empty text: the hint without the button
    fixture.window->activateTab(fixture.homeTab());
    fixture.navigate(QStringLiteral("/search?q=%20%20"));
    page = fixture.searchPage();
    QVERIFY(page);
    QVERIFY(page->getEmptyState());
    QVERIFY(!page->getSearchManualButton()->isVisible());
    QCOMPARE(page->getHeaderSubtitle(), QStringLiteral("Type in the search field to find tools, commands, settings, pages, documents and help."));

    // A group without a result
    fixture.navigate(QStringLiteral("/search?q=merge&group=documents"));
    page = fixture.searchPage();
    QVERIFY(page);
    QVERIFY(page->getEmptyState());
    QCOMPARE(page->getHeaderSubtitle(), QStringLiteral("No results for “merge” in documents."));

    // A group with results
    fixture.navigate(QStringLiteral("/search?q=merge&group=tools"));
    page = fixture.searchPage();
    QVERIFY(page);
    const int toolCount = page->getResults().getCount(pdf::PDFAppSearchGroup::Tools);
    QCOMPARE(page->getHeaderSubtitle(), toolCount == 1 ? QStringLiteral("1 result for “merge” in tools.") : QStringLiteral("%1 results for “merge” in tools.").arg(toolCount));

    // A hostile text is shown visibly (no bidirectional override, no rich text)
    fixture.navigate(QStringLiteral("/search?q=%E2%80%AE%3Cb%3Ex"));
    page = fixture.searchPage();
    QVERIFY(page);
    QVERIFY(!page->getHeaderSubtitle().contains(QChar(0x202E)));
    QVERIFY(page->getHeaderSubtitle().contains(QStringLiteral("“<b>x”")));
    QCOMPARE(fixture.homeTab()->getHeader()->getSubtitleLabel()->textFormat(), Qt::PlainText);
}

void AppSearchTest::pageGroupsAndCounts()
{
    SearchFixture fixture;
    QStringList paths;
    for (int i = 0; i < 8; ++i)
    {
        paths << QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Signed_%1.pdf").arg(i));
    }
    fixture.addRecent(paths);

    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const pdf::PDFAppSearchResults& results = page->getResults();

    // Chips: All and the groups with the counts of the engine
    QCOMPARE(page->getChip(std::nullopt)->property(pdf::PDFWidgetStyleProperties::CHIP_COUNT).toInt(), results.getTotalCount());
    int shownRows = 0;
    int showAll = 0;
    for (const pdf::PDFAppSearchGroup group : pdf::PDFAppSearchGroups::getGroups())
    {
        QCOMPARE(page->getChip(group)->property(pdf::PDFWidgetStyleProperties::CHIP_COUNT).toInt(), results.getCount(group));
        shownRows += qMin(results.getCount(group), pdf::PDFAppSearchPage::ALL_GROUP_ROWS);
        showAll += results.getCount(group) > pdf::PDFAppSearchPage::ALL_GROUP_ROWS ? 1 : 0;
    }
    QCOMPARE(page->getRows().size(), shownRows);
    QCOMPARE(page->getShowAllButtons().size(), showAll);
    QVERIFY(showAll >= 1);
    QCOMPARE(results.getCount(pdf::PDFAppSearchGroup::Documents), 8);

    // The group headers show the counts of all results
    for (pdf::PDFAppSearchGroupHeader* header : page->getGroupHeaders())
    {
        bool ok = false;
        QVERIFY(header->getCount().toInt(&ok) > 0 && ok);
    }

    // Show all (8) of Documents filters the group
    pdf::PDFAppSearchShowAllButton* documents = nullptr;
    for (pdf::PDFAppSearchShowAllButton* button : page->getShowAllButtons())
    {
        if (button->getGroup() == pdf::PDFAppSearchGroup::Documents)
        {
            documents = button;
        }
    }
    QVERIFY(documents);
    QCOMPARE(documents->getCount(), 8);
    QVERIFY(documents->text().contains(QStringLiteral("(8)")));
    documents->click();
    SearchFixture::settle();
    QCOMPARE(fixture.searchPage(), page);
    QCOMPARE(page->getGroup(), std::make_optional(pdf::PDFAppSearchGroup::Documents));
    QCOMPARE(page->getRows().size(), 8);
    QVERIFY(page->getShowAllButtons().isEmpty());
    QVERIFY(page->getChip(pdf::PDFAppSearchGroup::Documents)->isChecked());
}

void AppSearchTest::pageFilterRoute()
{
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/home"));
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const int historyCount = fixture.homeTab()->getHistory().getCount();

    // A chip replaces the route of the current entry (the page stays)
    page->getChip(pdf::PDFAppSearchGroup::Help)->click();
    SearchFixture::settle();
    QCOMPARE(fixture.searchPage(), page);
    QCOMPARE(fixture.homeTab()->getHistory().getCount(), historyCount);
    QCOMPARE(fixture.homeTab()->getHistory().getCurrentEntry()->route.toString(), QStringLiteral("/search?q=sign&group=help"));
    QCOMPARE(page->getRoute().toString(), QStringLiteral("/search?q=sign&group=help"));

    // The route round trip: Back and Forward show the filter again
    fixture.navigate(QStringLiteral("/about"));
    fixture.navigator()->goBack();
    SearchFixture::settle();
    page = fixture.searchPage();
    QVERIFY(page);
    QCOMPARE(page->getGroup(), std::make_optional(pdf::PDFAppSearchGroup::Help));
    QVERIFY(page->getChip(pdf::PDFAppSearchGroup::Help)->isChecked());

    // All again
    page->getChip(std::nullopt)->click();
    SearchFixture::settle();
    QCOMPARE(fixture.homeTab()->getHistory().getCurrentEntry()->route.toString(), QStringLiteral("/search?q=sign"));
    QVERIFY(!page->getGroup());

    // The same filter does nothing
    page->setGroupFilter(std::nullopt);
    QVERIFY(!page->getGroup());
}

void AppSearchTest::pageActivation_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("group");
    QTest::addColumn<QString>("key");

    QTest::newRow("tool") << "merge" << int(pdf::PDFAppSearchGroup::Tools) << "pages.merge";
    // Every tool has its pages, the test takes them away from convert.scan
    QTest::newRow("tool without page") << "scan to pdf" << int(pdf::PDFAppSearchGroup::Tools) << "convert.scan";
    QTest::newRow("setting") << "color scheme" << int(pdf::PDFAppSearchGroup::Settings) << pdf::PDFSettingKeys::colorScheme();
#ifndef PDF4QT_NO_MCP
    QTest::newRow("ai") << "edit documents" << int(pdf::PDFAppSearchGroup::Settings) << "ai.edit-documents";
#endif
    QTest::newRow("setting without a value") << "tool history" << int(pdf::PDFAppSearchGroup::Settings) << "general.tool-history";
    QTest::newRow("page") << "sponsor" << int(pdf::PDFAppSearchGroup::Pages) << "/sponsor";
    QTest::newRow("part of a page") << "third-party" << int(pdf::PDFAppSearchGroup::Pages) << "/about#third-party";
#ifndef PDF4QT_NO_SPEECH
    QTest::newRow("section") << "speech" << int(pdf::PDFAppSearchGroup::Pages) << "/settings/speech";
#endif
    QTest::newRow("collection") << "fix a scan" << int(pdf::PDFAppSearchGroup::Pages) << "/tools?collection=fix-a-scan";
    QTest::newRow("help") << "portable" << int(pdf::PDFAppSearchGroup::Help) << "/help/portable-mode";
    QTest::newRow("video") << pdf::PDFSupportVideoCatalog::getVideos().front().getTitle() << int(pdf::PDFAppSearchGroup::Help)
                           << QStringLiteral("video:%1").arg(pdf::PDFSupportVideoCatalog::getVideos().front().getId());
    QTest::newRow("command") << "new tab" << int(pdf::PDFAppSearchGroup::Commands) << pdf::PDFAppCommands::newTab();
    QTest::newRow("document") << "activation" << int(pdf::PDFAppSearchGroup::Documents) << "";
}

void AppSearchTest::pageActivation()
{
    QFETCH(QString, text);
    QFETCH(int, group);
    QFETCH(QString, key);

    pdftest::ToolWithoutPage withoutPage(QStringLiteral("convert.scan"));
    SearchFixture fixture;
    withoutPage.remove();
    const QString document = QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/activation.pdf"));
    fixture.addRecent({ document });
    if (key.isEmpty())
    {
        const std::vector<pdf::PDFRecentFile> files = fixture.context->getRecent().getFiles();
        QVERIFY(!files.empty());
        key = files.front().path;
    }
    if (key.startsWith(QStringLiteral("video:")))
    {
        QVERIFY(fixture.setDeveloperMode(true));
    }

    fixture.navigate(pdf::PDFAppRoutes::search(text).toString());
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);

    pdf::PDFAppSearchResultRow* row = nullptr;
    for (pdf::PDFAppSearchResultRow* candidate : page->getRows())
    {
        if (int(candidate->getResult().group) == group && candidate->getResult().key == key)
        {
            row = candidate;
        }
    }
    QVERIFY(row);
    const pdf::PDFAppSearchResult result = row->getResult();

    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    QSignalSpy external(fixture.navigator(), &pdf::PDFAppNavigator::externalUrlOpened);
    const int tabCount = fixture.window->getTabs().size();
    QPointer<pdf::PDFAppSearchPage> guard(page);
    row->click();
    SearchFixture::settle();

    switch (result.action)
    {
        case pdf::PDFAppSearchResult::Action::Navigate:
            QVERIFY(!navigated.isEmpty());
            QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), result.route);
            QVERIFY(!guard || guard != fixture.currentPage());
            if (result.group == pdf::PDFAppSearchGroup::Help)
            {
                QCOMPARE(fixture.currentTab()->getKind(), pdf::PDFAppTabKind::Help);
            }
            else if (result.group == pdf::PDFAppSearchGroup::Settings)
            {
                // Settings have their page (step 5): the section with the row
                QVERIFY(!navigated.last().at(2).toBool());
            }
            else if (result.group == pdf::PDFAppSearchGroup::Pages)
            {
                // A page of the Home tab, never Page Not Found
                QVERIFY(!navigated.last().at(2).toBool());
                QCOMPARE(fixture.currentTab(), static_cast<pdf::PDFAppTab*>(fixture.homeTab()));
            }
            else
            {
                // A tool with its pages (Merge since step 2 of phase 2, plan 4.1: the catalog
                // and the search open its start page); a tool without them (convert.scan of
                // this test): Page Not Found (expected)
                const bool hasPage = result.key == QLatin1String("pages.merge");
                QCOMPARE(navigated.last().at(2).toBool(), !hasPage);
                if (hasPage)
                {
                    const pdf::PDFToolStartPage* startPage = qobject_cast<const pdf::PDFToolStartPage*>(fixture.currentPage());
                    QVERIFY(startPage);
                    QCOMPARE(startPage->getToolId(), result.key);
                }
                else
                {
                    QVERIFY(qobject_cast<pdf::PDFPageNotFoundPage*>(fixture.currentPage()));
                }
            }
            break;

        case pdf::PDFAppSearchResult::Action::OpenUrl:
            QCOMPARE(external.size(), 1);
            QCOMPARE(external.front().at(0).toUrl(), result.url);
            QCOMPARE(fixture.searchPage(), page);
            break;

        case pdf::PDFAppSearchResult::Action::RunCommand:
            QCOMPARE(fixture.window->getTabs().size(), tabCount + 1);
            QCOMPARE(fixture.currentTab()->getKind(), pdf::PDFAppTabKind::NewTab);
            break;

        case pdf::PDFAppSearchResult::Action::OpenDocument:
            QVERIFY(fixture.window->getRequestedFiles().contains(result.filePath));
            break;
    }

    // A message box of the opening is closed by the fixture
    for (QWidget* widget : QApplication::topLevelWidgets())
    {
        if (QDialog* dialog = qobject_cast<QDialog*>(widget); dialog && dialog->isVisible())
        {
            dialog->reject();
        }
    }
    for (QDialog* dialog : fixture.window->findChildren<QDialog*>())
    {
        dialog->reject();
    }
    SearchFixture::settle();
}

void AppSearchTest::pageKeyboard()
{
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const QList<pdf::PDFAppSearchResultRow*> rows = page->getRows();
    QVERIFY(rows.size() >= 3);

    // The first row is current without the focus
    QCOMPARE(page->getCurrentRow(), rows[0]);

    rows[0]->setFocus(Qt::TabFocusReason);
    QTest::keyClick(rows[0], Qt::Key_Down);
    QVERIFY(rows[1]->hasFocus());
    QCOMPARE(page->getCurrentRow(), rows[1]);
    QVERIFY(rows[1]->isCurrent());
    QVERIFY(!rows[0]->isCurrent());

    QTest::keyClick(rows[1], Qt::Key_Up);
    QVERIFY(rows[0]->hasFocus());
    QTest::keyClick(rows[0], Qt::Key_Up);
    QVERIFY(rows[0]->hasFocus());
    QTest::keyClick(rows[0], Qt::Key_End);
    QVERIFY(rows.last()->hasFocus());
    QTest::keyClick(rows.last(), Qt::Key_Down);
    QVERIFY(rows.last()->hasFocus());
    QTest::keyClick(rows.last(), Qt::Key_Home);
    QVERIFY(rows[0]->hasFocus());

    // Accessible name and description of a row
    QCOMPARE(rows[0]->getAccessibleText(), rows[0]->getResult().title);
    QVERIFY(rows[0]->getAccessibleDescriptionText().contains(rows[0]->getResult().subtitle));

    // Enter opens the result (Page Not Found of the tool)
    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    QTest::keyClick(rows[0], Qt::Key_Return);
    SearchFixture::settle();
    QVERIFY(!navigated.isEmpty());

    // Esc clears the search field and focuses it
    fixture.navigate(QStringLiteral("/search?q=sign"));
    page = fixture.searchPage();
    QVERIFY(page);
    QCOMPARE(fixture.field()->text(), QStringLiteral("sign"));
    page->getRows().front()->setFocus(Qt::TabFocusReason);
    QTest::keyClick(page->getRows().front(), Qt::Key_Escape);
    QVERIFY(fixture.field()->text().isEmpty());
    QVERIFY(fixture.field()->hasFocus());

    // Other keys go to the row (Space activates it): a letter changes nothing
    pdf::PDFAppSearchResultRow* first = page->getRows().front();
    first->setFocus(Qt::TabFocusReason);
    navigated.clear();
    QTest::keyClick(first, Qt::Key_A);
    SearchFixture::settle();
    QVERIFY(navigated.isEmpty());
    QCOMPARE(fixture.searchPage(), page);
    QVERIFY(first->hasFocus());
    QCOMPARE(page->getCurrentRow(), first);
}

void AppSearchTest::pageNotifications()
{
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=quarterly"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    QCOMPARE(page->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 0);

    // An own write is notified at once, the page reads the database again
    const QString path = QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Quarterly.pdf"));
    fixture.addRecent({ path });
    QTRY_COMPARE(page->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 1);
    QVERIFY(!page->getRows().isEmpty());

    // The focused row stays focused after a change
    page->getRows().front()->setFocus(Qt::TabFocusReason);
    const QString focusedKey = page->getRows().front()->getResult().key;
    Q_EMIT fixture.context->getNotifier()->everythingChanged();
    SearchFixture::settle();
    QVERIFY(page->getRows().front()->hasFocus());
    QCOMPARE(page->getRows().front()->getResult().key, focusedKey);

    // Removed: the result is gone, the focus goes to the first row
    const std::vector<pdf::PDFRecentFile> files = fixture.context->getRecent().getFiles();
    QVERIFY(!fixture.context->getRecent().removeFile(files.front().path).isError());
    QTRY_COMPARE(page->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 0);

    // A change of another table is ignored, a shortcut is read again
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::newTab(), QStringLiteral("Ctrl+Shift+Y")).isError());
    fixture.navigate(QStringLiteral("/search?q=new%20tab"));
    page = fixture.searchPage();
    QVERIFY(page);
    const pdf::PDFAppSearchResult* command = page->getResults().findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab());
    QVERIFY(command);
    QCOMPARE(command->meta, QKeySequence(QStringLiteral("Ctrl+Shift+Y")).toString(QKeySequence::NativeText));
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::newTab(), QStringLiteral("Ctrl+Shift+U")).isError());
    QTRY_COMPARE(page->getResults().findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab())->meta, QKeySequence(QStringLiteral("Ctrl+Shift+U")).toString(QKeySequence::NativeText));
}

void AppSearchTest::pageNotificationOfAnotherConnection()
{
    // Another instance (a second database on the same file) records a file: the
    // page shows it within the poll interval
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString databasePath = directory.filePath(QStringLiteral("pdf4qt.db"));
    SearchFixture fixture(databasePath);
    QCOMPARE(fixture.context->getStorageState().mode, pdf::PDFDatabaseStorageMode::Disk);
    fixture.navigate(QStringLiteral("/search?q=another"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);

    pdf::PDFDatabase writer;
    pdf::PDFDatabaseOptions options;
    options.filePath = databasePath;
    writer.open(options);
    QCOMPARE(writer.getState().mode, pdf::PDFDatabaseStorageMode::Disk);
    pdf::PDFRecentRepository recent(&writer, nullptr);
    QVERIFY(!recent.recordOpened(directory.filePath(QStringLiteral("Another instance.pdf"))).isError());

    QTRY_COMPARE_WITH_TIMEOUT(page->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 1, 5000 * SearchTestHelper::getTimeoutFactor());

    // The open popup is updated the same way
    fixture.type(QStringLiteral("another"));
    QVERIFY(fixture.controller()->isPopupOpen());
    const int rows = fixture.popup()->getRowCount();
    QVERIFY(!recent.recordOpened(directory.filePath(QStringLiteral("Another one.pdf"))).isError());
    QTRY_COMPARE_WITH_TIMEOUT(fixture.popup()->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 2, 5000 * SearchTestHelper::getTimeoutFactor());
    QVERIFY(fixture.popup()->getRowCount() >= rows);
    writer.close();
}

void AppSearchTest::pageGeometry()
{
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    SearchFixture::settle();

    // search-grid: the main column and the side column 340, gap 24 (941:7514)
    QWidget* side = page->getSideColumn();
    QCOMPARE(side->width(), 340);
    pdf::PDFAppCard* card = page->getResultsCard();
    const QRect cardRect(card->mapTo(page, QPoint(0, 0)), card->size());
    QCOMPARE(side->mapTo(page, QPoint(0, 0)).x(), cardRect.right() + 1 + 24);

    // The chips are 32 high, the card 16 below them
    QPushButton* all = page->getChip(std::nullopt);
    QCOMPARE(all->height(), 32);
    QCOMPARE(cardRect.top(), all->mapTo(page, QPoint(0, 0)).y() + 32 + 16);

    // Rows: 44 high, 7 from the edges of the card (border 1 + row-wrap 6), the
    // first header 7 below the top of the card (border 1 + padding 6), 27 high
    const QList<pdf::PDFAppSearchGroupHeader*> headers = page->getGroupHeaders();
    QVERIFY(!headers.isEmpty());
    QCOMPARE(headers.front()->height(), 27);
    QCOMPARE(headers.front()->mapTo(card, QPoint(0, 0)).y(), 7);
    QCOMPARE(headers.front()->mapTo(card, QPoint(0, 0)).x(), 1);
    for (pdf::PDFAppSearchResultRow* row : page->getRows())
    {
        QCOMPARE(row->height(), 44);
        QCOMPARE(row->mapTo(card, QPoint(0, 0)).x(), 7);
        QCOMPARE(row->width(), card->width() - 14);
    }
    for (pdf::PDFAppSearchShowAllButton* button : page->getShowAllButtons())
    {
        QCOMPARE(button->height(), 31);
    }

    // The first row follows its header
    const pdf::PDFAppSearchResultRow* first = page->getRows().front();
    QCOMPARE(first->mapTo(card, QPoint(0, 0)).y(), 7 + 27);
}

void AppSearchTest::pagePixels()
{
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    SearchFixture::settle();

    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);
        SearchFixture::settle();
        for (const qreal ratio : { 1.0, 1.5, 2.0 })
        {
            const QImage image = SearchTestHelper::render(page->getResultsCard(), ratio);
            const QColor surface = SearchTestHelper::token(pdf::PDFThemeColors::BgSurface);
            const QColor hover = SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BgHover), surface);

            // The current row bg/hover, the next row bg/surface (a point of the row padding)
            const QList<pdf::PDFAppSearchResultRow*> rows = page->getRows();
            const QPoint current = rows[0]->mapTo(page->getResultsCard(), QPoint(rows[0]->width() / 2, 3));
            const QPoint other = rows[1]->mapTo(page->getResultsCard(), QPoint(rows[1]->width() / 2, 3));
            QVERIFY2(SearchTestHelper::isClose(SearchTestHelper::pixel(image, current), hover), qPrintable(SearchTestHelper::pixel(image, current).name()));
            QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, other), surface));

            // The badge of a tool: the background of its hue in the center of the circle edge
            const QPoint badge = rows[0]->mapTo(page->getResultsCard(), QPoint(10 + 3, 22));
            QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, badge),
                                              SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFAccentHueColors::getColor(rows[0]->getResult().hue, pdf::PDFAccentHueColors::Role::Background)), hover), 12));

            QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
        }
        QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(fixture.window)), 0);
    }

    // The empty state in both themes
    fixture.navigate(QStringLiteral("/search?q=epub"));
    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);
        SearchFixture::settle();
        const QImage image = SearchTestHelper::render(fixture.window);
        QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
        QWidget* circle = fixture.searchPage()->getEmptyState()->findChild<QWidget*>(QStringLiteral("searchEmptyIcon"));
        QVERIFY(circle);
        QCOMPARE(circle->size(), QSize(72, 72));
        const QImage circleImage = SearchTestHelper::render(circle);
        QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(circleImage, QPoint(36, 8)), SearchTestHelper::token(pdf::PDFThemeColors::AccentNeutralBg)));
    }
}

void AppSearchTest::pageRightToLeft()
{
    QApplication::setLayoutDirection(Qt::RightToLeft);
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    SearchFixture::settle();

    // The side column is on the left, the chip All on the right
    QVERIFY(page->getSideColumn()->mapTo(page, QPoint(0, 0)).x() < page->getResultsCard()->mapTo(page, QPoint(0, 0)).x());
    QVERIFY(page->getChip(std::nullopt)->mapTo(page, QPoint(0, 0)).x() > page->getChip(pdf::PDFAppSearchGroup::Help)->mapTo(page, QPoint(0, 0)).x());

    // The badge of the row is at its right edge
    pdf::PDFAppSearchResultRow* row = page->getRows().front();
    const QImage image = SearchTestHelper::render(row);
    const QColor badge = SearchTestHelper::token(pdf::PDFAccentHueColors::getColor(row->getResult().hue, pdf::PDFAccentHueColors::Role::Background));
    const QColor hover = SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BgHover), SearchTestHelper::token(pdf::PDFThemeColors::BgSurface));
    QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, QPoint(row->width() - 10 - 3, 22)), SearchTestHelper::blend(badge, hover), 12));
    QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(fixture.window)), 0);
}

void AppSearchTest::pageMinimalWindow()
{
    SearchFixture fixture(QString(), QSize(720, 480));
    fixture.window->resize(720, 480);
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    SearchFixture::settle();

    // No horizontal scroll bar, the side column below the results, the rows inside of the viewport
    pdf::PDFAppScrollArea* area = fixture.homeTab()->getPageScrollArea();
    QVERIFY(!area->horizontalScrollBar()->isVisible() || area->horizontalScrollBar()->maximum() == 0);
    QVERIFY(page->getSideColumn()->mapTo(page, QPoint(0, 0)).y() > page->getResultsCard()->mapTo(page, QPoint(0, 0)).y());
    for (pdf::PDFAppSearchResultRow* row : page->getRows())
    {
        QVERIFY(row->mapTo(area->viewport(), QPoint(row->width(), 0)).x() <= area->viewport()->width());
    }

    // The chips wrap into the width (no chip outside of the page)
    QVERIFY(page->width() <= area->viewport()->width());
    QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(fixture.window)), 0);

    // The empty state fits too
    fixture.navigate(QStringLiteral("/search?q=epub"));
    QVERIFY(!area->horizontalScrollBar()->isVisible() || area->horizontalScrollBar()->maximum() == 0);
}

void AppSearchTest::pageDeletion()
{
    // A refresh pending at the deletion of the page
    {
        SearchFixture fixture;
        fixture.navigate(QStringLiteral("/search?q=sign"));
        QPointer<pdf::PDFAppSearchPage> page = fixture.searchPage();
        QVERIFY(page);
        Q_EMIT fixture.context->getNotifier()->everythingChanged();
        pdftest::AppDocumentFixture::deleteNow(page.data());
        SearchFixture::settle();
        QVERIFY(!page);
    }

    // The window deleted with the page and a pending refresh
    {
        SearchFixture fixture;
        fixture.navigate(QStringLiteral("/search?q=sign"));
        Q_EMIT fixture.context->getNotifier()->everythingChanged();
        pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
        SearchFixture::settle();
    }

    // The page deleted by its own activation (a navigation replaces it)
    {
        SearchFixture fixture;
        fixture.navigate(QStringLiteral("/search?q=merge"));
        QPointer<pdf::PDFAppSearchPage> page = fixture.searchPage();
        QVERIFY(page);
        const pdf::PDFAppSearchResult result = page->getRows().front()->getResult();
        QVERIFY(!page->activateResult(result) || page);
        SearchFixture::settle();
        QVERIFY(!page);
    }

    // The page deleted from a slot of the navigation of its row
    {
        SearchFixture fixture;
        fixture.navigate(QStringLiteral("/search?q=merge"));
        QPointer<pdf::PDFAppSearchPage> page = fixture.searchPage();
        QObject::connect(page.data(), &pdf::PDFAppPage::navigationRequested, page.data(), [page]() { pdftest::AppDocumentFixture::deleteLater(page.data()); });
        page->getRows().front()->click();
        SearchFixture::settle();
        QVERIFY(!page);
    }

    // The context closed under an open page (no database)
    {
        SearchFixture fixture;
        fixture.navigate(QStringLiteral("/search?q=sign"));
        pdf::PDFAppSearchPage* page = fixture.searchPage();
        fixture.context->close();
        page->refresh();
        QVERIFY(!page->getRows().isEmpty());
    }
}

void AppSearchTest::pageLanguageChange()
{
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=sign&group=tools"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const int rows = page->getRows().size();

    SearchTestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    SearchFixture::settle();
    QCOMPARE(page->getRows().size(), rows);
    QVERIFY(page->getChip(pdf::PDFAppSearchGroup::Tools)->isChecked());
    QCoreApplication::removeTranslator(&translator);
    SearchFixture::settle();

    // The current time of the dates
    page->setCurrentTime(QDateTime(QDate(2030, 1, 1), QTime(0, 0)));
    QCOMPARE(page->getRows().size(), rows);
}

void AppSearchTest::pageBigRecentList()
{
    // 20 000 pinned files in the database: the page reads and searches them fast
    SearchFixture fixture;
    pdf::PDFDatabaseConnection* connection = fixture.context->getDatabase()->getConnection();
    QVERIFY(connection);
    QVERIFY(!connection->execute("WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 20000) "
                                 "INSERT INTO recent_file(path, name, folder, last_opened, open_count, pinned, pin_order) "
                                 "SELECT '/docs/folder' || (i % 50) || '/report_' || i || '.pdf', 'report_' || i || '.pdf', '/docs/folder' || (i % 50), 1700000000000 + i, 1, 1, i FROM n").isError());
    SearchFixture::settle();

    QElapsedTimer timer;
    timer.start();
    fixture.navigate(QStringLiteral("/search?q=report_19&group=documents"));
    const qint64 elapsed = timer.elapsed();
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    qInfo("Page of the results of 20000 recent files: %lld ms (%d matches)", elapsed, page->getResults().getCount(pdf::PDFAppSearchGroup::Documents));

    // The list of the files has the newest MAXIMUM_FILE_ROWS rows: the matches of
    // "report_19" among them (report_19, report_19x, report_19xx, report_19xxx)
    int expectedMatches = 0;
    for (int i = 20000 - pdf::PDFRecentRepository::MAXIMUM_FILE_ROWS + 1; i <= 20000; ++i)
    {
        expectedMatches += QString::number(i).startsWith(QLatin1String("19")) ? 1 : 0;
    }
    QVERIFY(expectedMatches >= 1000);
    QCOMPARE(page->getResults().getCount(pdf::PDFAppSearchGroup::Documents), expectedMatches);
    QCOMPARE(page->getRows().size(), pdf::PDFAppSearchEngine::MAXIMUM_GROUP_RESULTS);
    QVERIFY2(elapsed < 5000 * SearchTestHelper::getTimeoutFactor(), qPrintable(QStringLiteral("%1 ms").arg(elapsed)));

    // One search of the popup (the data are read at its opening)
    timer.restart();
    fixture.type(QStringLiteral("report_1999"));
    const qint64 popupElapsed = timer.elapsed();
    qInfo("Popup of the results of 20000 recent files: %lld ms", popupElapsed);
    QVERIFY(fixture.controller()->isPopupOpen());
    QVERIFY2(popupElapsed < 3000 * SearchTestHelper::getTimeoutFactor(), qPrintable(QStringLiteral("%1 ms").arg(popupElapsed)));
}

// ----------------------------------------------------------------- popup

void AppSearchTest::popupOpenClose()
{
    SearchFixture fixture;
    QVERIFY(fixture.controller());
    QVERIFY(!fixture.popup());

    // Typing searches after the delay
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.data()));
    fixture.field()->setFocus(Qt::OtherFocusReason);
    QTest::keyClicks(fixture.field(), QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isSearchPending());
    QTRY_VERIFY(fixture.controller()->isPopupOpen());
    QVERIFY(!fixture.controller()->isSearchPending());

    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->getRowCount() > 0 && popup->getRowCount() <= pdf::PDFAppSearchPopup::MAXIMUM_ROWS);
    QCOMPARE(popup->getCurrentRow(), 0);
    QVERIFY(popup->getShadow()->isVisible());
    QVERIFY(fixture.field()->hasFocus());
    QVERIFY(!fixture.field()->accessibleDescription().isEmpty());

    // Each group with a result has a row; the headers count "4 of 6"
    const pdf::PDFAppSearchResults& results = popup->getResults();
    int groups = 0;
    for (const pdf::PDFAppSearchPopup::Item& item : popup->getItems())
    {
        if (item.kind == pdf::PDFAppSearchPopup::Item::Kind::GroupHeader)
        {
            ++groups;
            QVERIFY(item.count.endsWith(QString::number(results.getCount(item.group))));
        }
    }
    int nonEmptyGroups = 0;
    for (const pdf::PDFAppSearchGroup group : pdf::PDFAppSearchGroups::getGroups())
    {
        nonEmptyGroups += results.getCount(group) > 0 ? 1 : 0;
    }
    QCOMPARE(groups, nonEmptyGroups);
    QCOMPARE(popup->getShowAllText(), QStringLiteral("Show all %1 results").arg(results.getTotalCount()));

    // Esc closes the popup, a second Esc clears the field
    QTest::keyClick(fixture.field(), Qt::Key_Escape);
    QVERIFY(!fixture.controller()->isPopupOpen());
    QVERIFY(!popup->getShadow()->isVisible());
    QCOMPARE(fixture.field()->text(), QStringLiteral("sign"));
    QTest::keyClick(fixture.field(), Qt::Key_Escape);
    QVERIFY(fixture.field()->text().isEmpty());
    QTest::keyClick(fixture.field(), Qt::Key_Escape);

    // Down opens it again; deleting the text closes it
    QTest::keyClicks(fixture.field(), QStringLiteral("merge"));
    fixture.controller()->updateSearch();
    QVERIFY(fixture.controller()->isPopupOpen());
    fixture.field()->selectAll();
    QTest::keyClick(fixture.field(), Qt::Key_Backspace);
    QVERIFY(!fixture.controller()->isPopupOpen());
    QTest::keyClicks(fixture.field(), QStringLiteral("merge"));
    QTest::keyClick(fixture.field(), Qt::Key_Escape);
    QVERIFY(!fixture.controller()->isSearchPending());
    QVERIFY(!fixture.controller()->isPopupOpen());
    QTest::keyClick(fixture.field(), Qt::Key_Down);
    QVERIFY(fixture.controller()->isPopupOpen());

    // No results: the message row, no link
    fixture.type(QStringLiteral("epub"));
    QVERIFY(fixture.controller()->isPopupOpen());
    QCOMPARE(fixture.popup()->getRowCount(), 0);
    QCOMPARE(fixture.popup()->getItems().size(), size_t(1));
    QCOMPARE(fixture.popup()->getItems().front().kind, pdf::PDFAppSearchPopup::Item::Kind::Message);
    QVERIFY(fixture.popup()->getShowAllText().isEmpty());
    QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(fixture.popup())), 0);

    // Up does nothing without a popup
    QTest::keyClick(fixture.field(), Qt::Key_Escape);
    QTest::keyClick(fixture.field(), Qt::Key_Up);
    QVERIFY(!fixture.controller()->isPopupOpen());
}

void AppSearchTest::popupKeyboard()
{
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup && popup->isOpen());
    const int rows = popup->getRowCount();
    QVERIFY(rows >= 3);

    QSignalSpy current(popup, &pdf::PDFAppSearchPopup::currentRowChanged);
    QTest::keyClick(fixture.field(), Qt::Key_Down);
    QCOMPARE(popup->getCurrentRow(), 1);
    QTest::keyClick(fixture.field(), Qt::Key_Up);
    QTest::keyClick(fixture.field(), Qt::Key_Up);
    QCOMPARE(popup->getCurrentRow(), 0);
    QTest::keyClick(fixture.field(), Qt::Key_PageDown);
    QCOMPARE(popup->getCurrentRow(), rows - 1);
    QTest::keyClick(fixture.field(), Qt::Key_Down);
    QCOMPARE(popup->getCurrentRow(), rows - 1);
    QTest::keyClick(fixture.field(), Qt::Key_PageUp);
    QCOMPARE(popup->getCurrentRow(), 0);
    QVERIFY(current.size() >= 3);
    QVERIFY(fixture.field()->accessibleDescription().contains(popup->getCurrentResult()->title));

    // Enter opens the current result; the field is cleared
    const pdf::PDFAppSearchResult result = *popup->getCurrentResult();
    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());
    QVERIFY(fixture.field()->text().isEmpty());
    QVERIFY(!navigated.isEmpty());
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), result.route);

    // Enter right after typing searches first (the results of the typed text)
    fixture.window->activateTab(fixture.homeTab());
    fixture.field()->setFocus(Qt::OtherFocusReason);
    QTest::keyClicks(fixture.field(), QStringLiteral("merge"));
    QVERIFY(fixture.controller()->isSearchPending());
    navigated.clear();
    QTest::keyClick(fixture.field(), Qt::Key_Enter);
    SearchFixture::settle();
    QVERIFY(!navigated.isEmpty());
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), pdf::PDFAppRoutes::tool(QStringLiteral("pages.merge")));

    // Tab closes the popup and moves the focus on
    fixture.window->activateTab(fixture.homeTab());
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    QTest::keyClick(fixture.field(), Qt::Key_Tab);
    QVERIFY(!fixture.controller()->isPopupOpen());

    // A modifier is not a key of the popup
    fixture.type(QStringLiteral("sign"));
    QTest::keyClick(fixture.field(), Qt::Key_Down, Qt::ShiftModifier);
    QCOMPARE(fixture.popup()->getCurrentRow(), 0);

    // Esc is not a shortcut of the window, while the field uses it
    QKeyEvent shortcutOverride(QEvent::ShortcutOverride, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(fixture.field(), &shortcutOverride);
    QVERIFY(shortcutOverride.isAccepted());
}

void AppSearchTest::popupEnterWithoutPopup()
{
    // Enter without a popup (or without a result) asks for the page of all results
    SearchFixture fixture;
    fixture.type(QStringLiteral("epub"));
    QVERIFY(fixture.field()->hasFocus());
    QVERIFY(fixture.controller()->isPopupOpen());
    QVERIFY(!fixture.popup()->getCurrentResult());
    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());
    QVERIFY(fixture.searchPage());
    QCOMPARE(fixture.searchPage()->getSearchText(), QStringLiteral("epub"));
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), pdf::PDFAppRoutes::search(QStringLiteral("epub")));

    // Enter with the popup closed by Esc (no search pending): the page of all results
    fixture.window->activateTab(fixture.homeTab());
    fixture.type(QStringLiteral("merge"));
    QVERIFY(fixture.controller()->isPopupOpen());
    QTest::keyClick(fixture.field(), Qt::Key_Escape);
    QVERIFY(!fixture.controller()->isPopupOpen());
    QVERIFY(!fixture.controller()->isSearchPending());
    navigated.clear();
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());
    QVERIFY(!navigated.isEmpty());
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), pdf::PDFAppRoutes::search(QStringLiteral("merge")));
    QVERIFY(fixture.searchPage());
    QCOMPARE(fixture.searchPage()->getSearchText(), QStringLiteral("merge"));

    // Show all n results of the footer
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    const QRect link = fixture.popup()->getShowAllRect();
    QVERIFY(!link.isEmpty());
    QTest::mouseMove(fixture.popup(), link.center());
    QTest::mouseClick(fixture.popup(), Qt::LeftButton, Qt::NoModifier, link.center());
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());
    QCOMPARE(fixture.searchPage()->getSearchText(), QStringLiteral("sign"));

    // A press on the link released elsewhere does nothing
    fixture.type(QStringLiteral("merge"));
    navigated.clear();
    QTest::mousePress(fixture.popup(), Qt::LeftButton, Qt::NoModifier, fixture.popup()->getShowAllRect().center());
    QTest::mouseRelease(fixture.popup(), Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
    SearchFixture::settle();
    QVERIFY(navigated.isEmpty());
    QTest::mouseClick(fixture.popup(), Qt::RightButton, Qt::NoModifier, fixture.popup()->getRowRect(0).center());
    SearchFixture::settle();
    QVERIFY(navigated.isEmpty());
}

void AppSearchTest::popupMouse()
{
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup && popup->isOpen());

    // The pointer moves the current row
    QTest::mouseMove(popup, popup->getRowRect(2).center());
    QCOMPARE(popup->getCurrentRow(), 2);
    QTest::mouseMove(popup, QPoint(2, 2));
    QCOMPARE(popup->getCurrentRow(), 2);

    // A press released on another row does not activate
    QSignalSpy activated(popup, &pdf::PDFAppSearchPopup::resultActivated);
    QTest::mousePress(popup, Qt::LeftButton, Qt::NoModifier, popup->getRowRect(1).center());
    QCOMPARE(popup->getCurrentRow(), 1);
    QTest::mouseRelease(popup, Qt::LeftButton, Qt::NoModifier, popup->getRowRect(2).center());
    QCOMPARE(activated.size(), 0);
    QVERIFY(popup->isOpen());
    QVERIFY(fixture.field()->hasFocus());

    // A click activates the row
    const pdf::PDFAppSearchResult result = *popup->getRowResult(1);
    QTest::mouseClick(popup, Qt::LeftButton, Qt::NoModifier, popup->getRowRect(1).center());
    QCOMPARE(activated.size(), 1);
    QCOMPARE(activated.front().at(0).value<pdf::PDFAppSearchResult>().key, result.key);
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());

    // A click outside of the popup and of the field closes it (the click goes on)
    fixture.window->activateTab(fixture.homeTab());
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    pdf::PDFAppFooter* footer = fixture.homeTab()->getFooter();
    QTest::mouseClick(footer, Qt::LeftButton, Qt::NoModifier, QPoint(footer->width() / 2, footer->height() / 2));
    QVERIFY(!fixture.controller()->isPopupOpen());

    // A click into the field keeps it; the shadow lets the pointer through
    fixture.type(QStringLiteral("sign"));
    QTest::mouseClick(fixture.field(), Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
    QVERIFY(fixture.controller()->isPopupOpen());
    QVERIFY(fixture.popup()->getShadow()->testAttribute(Qt::WA_TransparentForMouseEvents));
    const QPoint shadowPoint = fixture.popup()->geometry().bottomLeft() + QPoint(4, 10);
    QVERIFY(fixture.window->childAt(shadowPoint) != fixture.popup()->getShadow());
}

void AppSearchTest::popupFocusAndWindow()
{
    SearchFixture fixture;

    // The focus leaves the field
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    fixture.homeTab()->getSidebar()->getThemeSwitch()->setFocus(Qt::OtherFocusReason);
    QVERIFY(!fixture.controller()->isPopupOpen());

    // The window is deactivated
    fixture.type(QStringLiteral("sign"));
    QEvent deactivate(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(fixture.window, &deactivate);
    QVERIFY(!fixture.controller()->isPopupOpen());

    // The window is resized: the popup follows the field
    fixture.type(QStringLiteral("sign"));
    fixture.window->resize(1200, 900);
    SearchFixture::settle();
    QVERIFY(fixture.controller()->isPopupOpen());
    const QRect fieldRect(fixture.field()->mapTo(fixture.window, QPoint(0, 0)), fixture.field()->size());
    QCOMPARE(fixture.popup()->geometry().right(), fieldRect.right());

    // The field is hidden (the header of a page without the search)
    fixture.homeTab()->getHeader()->hide();
    QVERIFY(!fixture.controller()->isPopupOpen());
    fixture.homeTab()->getHeader()->show();

    // The field has no focus: no popup
    fixture.field()->clearFocus();
    fixture.field()->setText(QStringLiteral("sign"));
    fixture.controller()->updateSearch();
    QVERIFY(!fixture.controller()->isPopupOpen());

    // A change of the language searches again
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    QEvent language(QEvent::LanguageChange);
    QCoreApplication::sendEvent(fixture.field(), &language);
    QVERIFY(fixture.controller()->isPopupOpen());

    // Ctrl+K of the window focuses the field and selects the text
    fixture.controller()->closePopup();
    fixture.homeTab()->getSidebar()->getThemeSwitch()->setFocus(Qt::OtherFocusReason);
    fixture.window->focusSearch();
    QVERIFY(fixture.field()->hasFocus());
    QCOMPARE(fixture.field()->selectedText(), fixture.field()->text());

    // The window is hidden
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    fixture.window->hide();
    QVERIFY(!fixture.controller()->isPopupOpen());
}

void AppSearchTest::popupNotification()
{
    SearchFixture fixture;
    fixture.type(QStringLiteral("budget"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->isOpen());
    QCOMPARE(popup->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 0);

    // A file recorded under the open popup appears at once (own write)
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Budget 2026.pdf")) });
    QTRY_COMPARE(popup->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 1);

    // The current result stays, when it is still there
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Budget 2027.pdf")) });
    QTRY_COMPARE(popup->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 2);
    QTest::keyClick(fixture.field(), Qt::Key_Down);
    const QString key = popup->getCurrentResult()->key;
    Q_EMIT fixture.context->getNotifier()->everythingChanged();
    SearchFixture::settle();
    QCOMPARE(popup->getCurrentResult()->key, key);

    // A notification of another table is ignored; a closed popup reads again at the opening
    Q_EMIT fixture.context->getNotifier()->changed(QStringLiteral("tool_usage"), QStringLiteral("pages.merge"));
    fixture.controller()->closePopup();
    Q_EMIT fixture.context->getNotifier()->everythingChanged();
    QVERIFY(!fixture.controller()->isPopupOpen());
}

void AppSearchTest::popupDeletion_data()
{
    QTest::addColumn<int>("scenario");

    QTest::newRow("window") << 0;
    QTest::newRow("tab content") << 1;
    QTest::newRow("popup") << 2;
    QTest::newRow("field") << 3;
    QTest::newRow("from activation") << 4;
    QTest::newRow("context closed") << 5;
    QTest::newRow("from show all") << 6;
    QTest::newRow("controller from cleared field") << 7;
}

void AppSearchTest::popupDeletion()
{
    QFETCH(int, scenario);

    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    QPointer<pdf::PDFAppSearchPopup> popup = fixture.popup();
    QPointer<pdf::PDFAppSearchController> controller = fixture.controller();
    QVERIFY(popup && popup->isOpen());

    switch (scenario)
    {
        case 0:
            pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
            break;

        case 1:
            pdftest::AppDocumentFixture::deleteNow(fixture.homeTab()->getHeader());
            break;

        case 2:
            pdftest::AppDocumentFixture::deleteNow(popup.data());
            QVERIFY(controller);
            QVERIFY(!controller->isPopupOpen());
            fixture.type(QStringLiteral("merge"));
            QVERIFY(controller->isPopupOpen());
            break;

        case 3:
            pdftest::AppDocumentFixture::deleteNow(fixture.field());
            break;

        case 4:
        {
            // The window is deleted by the navigation of the result
            QObject::connect(fixture.navigator(), &pdf::PDFAppNavigator::navigated, fixture.window.data(), [window = fixture.window]() { pdftest::AppDocumentFixture::deleteLater(window.data()); });
            QTest::keyClick(fixture.field(), Qt::Key_Return);
            break;
        }

        case 5:
            fixture.context->close();
            fixture.type(QStringLiteral("merge"));
            QVERIFY(controller->isPopupOpen());
            break;

        case 6:
            QObject::connect(fixture.navigator(), &pdf::PDFAppNavigator::navigated, fixture.window.data(), [window = fixture.window]() { pdftest::AppDocumentFixture::deleteLater(window.data()); });
            QTest::mouseClick(popup, Qt::LeftButton, Qt::NoModifier, popup->getShowAllRect().center());
            break;

        case 7:
        {
            // A slot of the application deletes the controller, when the activated
            // search clears the field: the activation stops (no navigation)
            const QString routeBefore = fixture.currentTab()->getHistory().getCurrentEntry()->route.toString();
            QObject::connect(fixture.field(), &QLineEdit::textChanged, controller.data(), [controller]() { pdftest::AppDocumentFixture::deleteNow(controller.data()); });
            popup->setCurrentRow(0);
            QVERIFY(popup->getCurrentResult());
            popup->activateCurrent();
            QVERIFY(!controller);
            SearchFixture::settle();
            QCOMPARE(fixture.currentTab()->getHistory().getCurrentEntry()->route.toString(), routeBefore);
            break;
        }
    }

    SearchFixture::settle();
    if (scenario == 0 || scenario == 1 || scenario == 3 || scenario == 4 || scenario == 6)
    {
        QVERIFY(!popup);
    }

    // A press anywhere does not reach a deleted popup or controller
    QWidget other;
    other.show();
    QTest::mouseClick(&other, Qt::LeftButton);
    SearchFixture::settle();
}

void AppSearchTest::popupGeometry()
{
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->isOpen());

    // 560 wide, the right edge on the right edge of the field, 6 below it (285:3026)
    const QRect fieldRect(fixture.field()->mapTo(fixture.window, QPoint(0, 0)), fixture.field()->size());
    QCOMPARE(popup->width(), 560);
    QCOMPARE(popup->geometry().right(), fieldRect.right());
    QCOMPARE(popup->geometry().top(), fieldRect.bottom() + 1 + 6);

    // The first header 7 below the top (border 1 + padding 6), rows 44 inside 7 of the edges, the footer 34
    const std::vector<pdf::PDFAppSearchPopup::Item>& items = popup->getItems();
    QCOMPARE(items.front().kind, pdf::PDFAppSearchPopup::Item::Kind::GroupHeader);
    QCOMPARE(items.front().rect.top(), 7);
    QCOMPARE(items.front().rect.height(), 27);
    QCOMPARE(popup->getRowRect(0).left(), 7);
    QCOMPARE(popup->getRowRect(0).width(), 546);
    QCOMPARE(popup->getRowRect(0).height(), 44);
    QCOMPARE(popup->getRowRect(0).top(), 34);
    QCOMPARE(popup->height(), items.back().rect.bottom() + 1 + 34 + 1);
    QCOMPARE(popup->getShowAllRect().right() + 1, popup->width() - 1 - 16);
    QCOMPARE(popup->getVisibleHintCount(), 4);

    // The shadow around the panel (0 / 8 / 24)
    const QRect shadow = popup->getShadow()->geometry();
    QCOMPARE(shadow, popup->geometry().marginsAdded(pdf::PDFAppSearchPopupShadow::getMargins()).intersected(fixture.window->rect()));

    // The popup lies above the content of the window
    QCOMPARE(fixture.window->childAt(popup->geometry().center()), static_cast<QWidget*>(popup));

    // Ten rows at most, with as many results as the design (4 of 6, 1 of 3, …)
    QVERIFY(popup->getRowCount() <= pdf::PDFAppSearchPopup::MAXIMUM_ROWS);
    QCOMPARE(popup->sizeHint(), popup->size());
}

void AppSearchTest::popupPixels()
{
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->isOpen());

    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);
        SearchFixture::settle();
        for (const qreal ratio : { 1.0, 1.5, 2.0 })
        {
            const QImage image = SearchTestHelper::render(popup, ratio);
            const QColor surface = SearchTestHelper::token(pdf::PDFThemeColors::BgSurface);
            const QColor hover = SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BgHover), surface);

            // The panel bg/surface, the current row bg/hover, the next row bg/surface, the footer bg/subtle, the border
            QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, QPoint(popup->width() / 2, 3)), surface));
            QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, popup->getRowRect(0).topLeft() + QPoint(popup->getRowRect(0).width() / 2, 3)), hover));
            QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, popup->getRowRect(1).topLeft() + QPoint(popup->getRowRect(1).width() / 2, 3)), surface));
            QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, QPoint(popup->width() / 2, popup->height() - 3)),
                                              SearchTestHelper::token(pdf::PDFThemeColors::BgSubtle)));
            QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, QPoint(popup->width() / 2, 0)), SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BorderDefault), surface), 8));
            QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
        }

        // The shadow is darker than the canvas below the panel (light theme)
        QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(fixture.window)), 0);
    }

    // A pressed row is bg/pressed
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    QTest::mousePress(popup, Qt::LeftButton, Qt::NoModifier, popup->getRowRect(1).center());
    QCursor::setPos(popup->mapToGlobal(popup->getRowRect(1).center()));
    QTest::mouseMove(popup, popup->getRowRect(1).center());
    const QPoint rowProbe = popup->getRowRect(1).topLeft() + QPoint(popup->getRowRect(1).width() / 2, 3);
    const QColor surface = SearchTestHelper::token(pdf::PDFThemeColors::BgSurface);
    const QImage pressed = SearchTestHelper::render(popup);
    QVERIFY2(SearchTestHelper::isClose(SearchTestHelper::pixel(pressed, rowProbe), SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BgPressed), surface)),
             qPrintable(SearchTestHelper::pixel(pressed, rowProbe).name()));

    // The pointer moved out of the pressed row: the row is current (bg/hover), not pressed
    QCursor::setPos(popup->mapToGlobal(QPoint(2, 2)));
    const QImage outside = SearchTestHelper::render(popup);
    QVERIFY2(SearchTestHelper::isClose(SearchTestHelper::pixel(outside, rowProbe), SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BgHover), surface)),
             qPrintable(SearchTestHelper::pixel(outside, rowProbe).name()));
    QTest::mouseRelease(popup, Qt::LeftButton, Qt::NoModifier, QPoint(1, 1));
}

void AppSearchTest::popupRightToLeft()
{
    QApplication::setLayoutDirection(Qt::RightToLeft);
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->isOpen());

    // The left edge of the panel on the left edge of the field (the trailing edge)
    const QRect fieldRect(fixture.field()->mapTo(fixture.window, QPoint(0, 0)), fixture.field()->size());
    QCOMPARE(popup->geometry().left(), fieldRect.left());
    QCOMPARE(popup->layoutDirection(), Qt::RightToLeft);

    // The link of the footer at the left, the badge of the row at the right
    QCOMPARE(popup->getShowAllRect().left(), 1 + 16);
    const QImage image = SearchTestHelper::render(popup);
    const QRect row = popup->getRowRect(0);
    const QColor badge = SearchTestHelper::token(pdf::PDFAccentHueColors::getColor(popup->getRowResult(0)->hue, pdf::PDFAccentHueColors::Role::Background));
    const QColor hover = SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BgHover), SearchTestHelper::token(pdf::PDFThemeColors::BgSurface));
    QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, QPoint(row.right() - 10 - 3, row.center().y())), SearchTestHelper::blend(badge, hover), 12));
    QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
}

void AppSearchTest::popupMinimalWindow()
{
    SearchFixture fixture(QString(), QSize(720, 480));
    fixture.window->resize(720, 480);
    SearchFixture::settle();
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->isOpen());

    // The panel stays inside of the window: fewer rows, narrower, the hints which fit
    QVERIFY(popup->geometry().left() >= pdf::PDFAppSearchPopup::WINDOW_MARGIN);
    QVERIFY(popup->geometry().bottom() <= fixture.window->height() - pdf::PDFAppSearchPopup::WINDOW_MARGIN);
    QVERIFY(popup->getRowCount() >= 1);
    QVERIFY(popup->getRowCount() < pdf::PDFAppSearchPopup::MAXIMUM_ROWS);

    // A narrow window (narrower than the main window can be): the panel narrower
    // than 560, inside of the window, the hints which do not fit are left out
    QWidget narrow;
    narrow.resize(300, 480);
    narrow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&narrow));
    pdf::PDFAppSearchPopup* narrowPopup = new pdf::PDFAppSearchPopup(&narrow);
    narrowPopup->setResults(popup->getResults());
    narrowPopup->placeBelow(QRect(200, 10, 90, 32));
    narrowPopup->open();
    QVERIFY(narrowPopup->isOpen());
    QCOMPARE(narrowPopup->width(), 300 - 2 * pdf::PDFAppSearchPopup::WINDOW_MARGIN);
    QCOMPARE(narrowPopup->geometry().left(), pdf::PDFAppSearchPopup::WINDOW_MARGIN);
    QVERIFY(narrowPopup->geometry().bottom() < 480 - pdf::PDFAppSearchPopup::WINDOW_MARGIN);
    QVERIFY(narrowPopup->getVisibleHintCount() < popup->getVisibleHintCount());
    QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(narrowPopup)), 0);
}

void AppSearchTest::commandsOfNow()
{
    // D1-2 of the review of the manual: Print and Rotate view need a document, the Home tab cannot run them - they are
    // not offered there, the manual about them is; a command of the window is offered as before
    SearchFixture fixture;
    const pdf::PDFAppCommandRegistry* registry = fixture.context->getCommandRegistry();
    QVERIFY(!fixture.window->getCommandAction(pdf::PDFAppCommands::print())->isEnabled());
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::newTab())->isEnabled());

    const std::optional<QSet<QString>> runnable = pdf::PDFAppSearchActions::getRunnableCommands(fixture.field());
    QVERIFY(runnable);
    QVERIFY(runnable->contains(pdf::PDFAppCommands::newTab()));
    for (const pdf::PDFAppCommand* command : registry->getCommands())
    {
        QVERIFY2(runnable->contains(command->id) == fixture.window->getCommandAction(command->id)->isEnabled(), qPrintable(command->id));
    }
    QWidget widget;
    QVERIFY(!pdf::PDFAppSearchActions::getRunnableCommands(&widget));
    QVERIFY(!pdf::PDFAppSearchActions::getRunnableCommands(nullptr));

    // The popup: no row of the search runs a disabled command
    for (const QString& text : { QStringLiteral("print"), QStringLiteral("rotate"), QStringLiteral("save") })
    {
        fixture.type(text);
        pdf::PDFAppSearchPopup* popup = fixture.popup();
        QVERIFY2(popup && popup->getRowCount() > 0, qPrintable(text));
        for (int i = 0; i < popup->getRowCount(); ++i)
        {
            const pdf::PDFAppSearchResult* result = popup->getRowResult(i);
            if (result && result->action == pdf::PDFAppSearchResult::Action::RunCommand)
            {
                QVERIFY2(fixture.window->getCommandAction(result->commandId)->isEnabled(), qPrintable(result->commandId));
            }
        }
    }

    // The page of all results: the same, the topics of the manual stay
    fixture.navigate(QStringLiteral("/search?q=print"));
    QVERIFY(fixture.searchPage());
    QCOMPARE(fixture.searchPage()->getResults().findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::print()), nullptr);
    QVERIFY(fixture.searchPage()->getResults().getCount(pdf::PDFAppSearchGroup::Help) > 0);
    fixture.navigate(QStringLiteral("/search?q=new tab"));
    QVERIFY(fixture.searchPage());
    QVERIFY(fixture.searchPage()->getResults().findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab()));
}

void AppSearchTest::commandNotAvailableAnyMore()
{
    // D1-2: the command was offered and cannot run at the time of the click - a message says it, nothing is run
    SearchFixture fixture;
    const qsizetype tabs = fixture.window->getTabs().size();
    QAction* action = fixture.window->getCommandAction(pdf::PDFAppCommands::newTab());
    auto findBox = [&fixture]() { return fixture.window->findChild<pdf::PDFMessageBox*>(QStringLiteral("commandNotAvailableBox")); };

    fixture.type(QStringLiteral("new tab"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    int row = -1;
    for (int i = 0; i < popup->getRowCount(); ++i)
    {
        row = popup->getRowResult(i)->key == pdf::PDFAppCommands::newTab() ? i : row;
    }
    QVERIFY(row >= 0);
    popup->setCurrentRow(row);
    action->setEnabled(false);
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QPointer<pdf::PDFMessageBox> box = findBox();
    QVERIFY(box && box->isVisible());
    // The accessible name of a message box is its title
    QCOMPARE(box->accessibleName(), QStringLiteral("%1 is not available now").arg(fixture.context->getCommandRegistry()->findCommand(pdf::PDFAppCommands::newTab())->getTitle()));
    if (qEnvironmentVariableIsSet("PDF4QT_APP_SCREENSHOTS"))
    {
        QVERIFY(box->grab().save(qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS") + QStringLiteral("/command-not-available.png")));
    }
    QCOMPARE(fixture.window->getTabs().size(), tabs);
    box->accept();
    SearchFixture::settle();
    QVERIFY(!box);

    // The page of all results
    action->setEnabled(true);
    fixture.navigate(QStringLiteral("/search?q=new tab"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const pdf::PDFAppSearchResult* found = page->getResults().findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab());
    QVERIFY(found);
    const pdf::PDFAppSearchResult result = *found;
    action->setEnabled(false);
    page->activateResult(result);
    SearchFixture::settle();
    box = findBox();
    QVERIFY(box && box->isVisible());
    QCOMPARE(fixture.window->getTabs().size(), tabs);
    box->accept();
    SearchFixture::settle();
    action->setEnabled(true);
    page->activateResult(result);
    SearchFixture::settle();
    QCOMPARE(fixture.window->getTabs().size(), tabs + 1);
    QVERIFY(!findBox());
}

void AppSearchTest::popupCommand()
{
    // A command of the popup runs the action of the window
    SearchFixture fixture;
    const int tabs = fixture.window->getTabs().size();
    fixture.type(QStringLiteral("new tab"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    int row = -1;
    for (int i = 0; i < popup->getRowCount(); ++i)
    {
        if (popup->getRowResult(i)->key == pdf::PDFAppCommands::newTab())
        {
            row = i;
        }
    }
    QVERIFY(row >= 0);
    popup->setCurrentRow(row);
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QCOMPARE(fixture.window->getTabs().size(), tabs + 1);

    // Close tab from the search of the New tab: the tab with its field and its
    // controller is deleted by the command of its own popup
    QPointer<pdf::PDFAppTab> newTab = fixture.currentTab();
    QVERIFY(newTab);
    QCOMPARE(newTab->getKind(), pdf::PDFAppTabKind::NewTab);
    QPointer<pdf::PDFLineEdit> newField = newTab->getSearchField();
    QVERIFY(newField);
    QPointer<pdf::PDFAppSearchController> newController = pdf::PDFAppSearchController::find(newField);
    QVERIFY(newController);
    QVERIFY(newController != fixture.controller());
    newField->setFocus(Qt::OtherFocusReason);
    QTest::keyClicks(newField, QStringLiteral("close tab"));
    newController->updateSearch();
    QVERIFY(newController->isPopupOpen());
    pdf::PDFAppSearchPopup* newPopup = newController->getPopup();
    int closeRow = -1;
    for (int i = 0; i < newPopup->getRowCount(); ++i)
    {
        if (newPopup->getRowResult(i)->key == pdf::PDFAppCommands::closeTab())
        {
            closeRow = i;
        }
    }
    QVERIFY(closeRow >= 0);
    newPopup->setCurrentRow(closeRow);
    QTest::keyClick(newField, Qt::Key_Return);
    SearchFixture::settle();
    QVERIFY(!newTab);
    QVERIFY(!newField);
    QVERIFY(!newController);
    QCOMPARE(fixture.window->getTabs().size(), tabs);
}

void AppSearchTest::popupDocumentAndVideo()
{
    SearchFixture fixture;
    const QString path = QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Invoice.pdf"));
    fixture.addRecent({ path });

    // A document is opened by the window (step 3 hook: the requested files)
    fixture.type(QStringLiteral("invoice"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->getResults().getCount(pdf::PDFAppSearchGroup::Documents) == 1);
    for (int i = 0; i < popup->getRowCount(); ++i)
    {
        if (popup->getRowResult(i)->group == pdf::PDFAppSearchGroup::Documents)
        {
            popup->setCurrentRow(i);
        }
    }
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QCOMPARE(fixture.window->getRequestedFiles().size(), 1);

    // The file does not exist: the dialog open-failed comes after the reading of the
    // document tab (a worker thread), it would take the keys of the field below
    QTRY_VERIFY(QApplication::activeModalWidget());
    for (int i = 0; i < 10 && qobject_cast<QDialog*>(QApplication::activeModalWidget()); ++i)
    {
        qobject_cast<QDialog*>(QApplication::activeModalWidget())->reject();
        SearchFixture::settle();
    }
    QVERIFY(!QApplication::activeModalWidget());

    // A video is an external address of the navigator
    QVERIFY(fixture.setDeveloperMode(true));
    QSignalSpy external(fixture.navigator(), &pdf::PDFAppNavigator::externalUrlOpened);
    fixture.type(pdf::PDFSupportVideoCatalog::getVideos().front().getTitle());
    popup = fixture.popup();
    for (int i = 0; i < popup->getRowCount(); ++i)
    {
        if (popup->getRowResult(i)->action == pdf::PDFAppSearchResult::Action::OpenUrl)
        {
            popup->setCurrentRow(i);
            break;
        }
    }
    QCOMPARE(popup->getCurrentResult()->action, pdf::PDFAppSearchResult::Action::OpenUrl);
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QCOMPARE(external.size(), 1);
    QCOMPARE(external.front().at(0).toUrl().scheme(), QStringLiteral("https"));
}

void AppSearchTest::videosOnlyInDeveloperMode()
{
    // The video tutorials do not exist yet: the search offers them only in Developer
    // mode, on its page and in the popup; an open page and an open popup follow the change
    const pdf::PDFSupportVideo& video = pdf::PDFSupportVideoCatalog::getVideos().front();
    const QStringList expectedKeys = { QStringLiteral("video:%1").arg(video.getId()) };

    SearchFixture fixture;
    fixture.navigate(pdf::PDFAppRoutes::search(video.getTitle()).toString());
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    pdf::PDFAppParagraph* what = page->findChild<pdf::PDFAppParagraph*>(QStringLiteral("searchWhatText"));
    QVERIFY(what);
    QCOMPARE(SearchTestHelper::videoKeys(page->getResults()), QStringList());
    QVERIFY(what->text().endsWith(QStringLiteral("and the user manual.")));
    const QStringList helpKeys = SearchTestHelper::keys(page->getResults(), pdf::PDFAppSearchGroup::Help);
    QVERIFY(!helpKeys.isEmpty());

    // On: the open page searches again, the rest of the results stays
    QVERIFY(fixture.setDeveloperMode(true));
    QCOMPARE(fixture.searchPage(), page);
    QCOMPARE(SearchTestHelper::videoKeys(page->getResults()), expectedKeys);
    QVERIFY(what->text().endsWith(QStringLiteral("and the user manual and video tutorials.")));
    QStringList allHelpKeys = SearchTestHelper::keys(page->getResults(), pdf::PDFAppSearchGroup::Help);
    QCOMPARE(allHelpKeys.removeAll(expectedKeys.front()), 1);
    QCOMPARE(allHelpKeys, helpKeys);

    // The open popup follows the setting too
    fixture.type(video.getTitle());
    QVERIFY(fixture.controller()->isPopupOpen());
    QCOMPARE(SearchTestHelper::videoKeys(fixture.popup()->getResults()), expectedKeys);
    QVERIFY(fixture.setDeveloperMode(false));
    QVERIFY(fixture.controller()->isPopupOpen());
    QCOMPARE(SearchTestHelper::videoKeys(fixture.popup()->getResults()), QStringList());
    QCOMPARE(SearchTestHelper::videoKeys(page->getResults()), QStringList());
    QVERIFY(what->text().endsWith(QStringLiteral("and the user manual.")));
}

void AppSearchTest::engineEdgeCases()
{
    // A manual of the test: more matching headings than shown, a heading equal to the title
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile topicFile(directory.filePath(QStringLiteral("alpha.md")));
    QVERIFY(topicFile.open(QIODevice::WriteOnly));
    topicFile.write("---\ntitle: Alpha topic\ncategory: settings\norder: 1\nsummary: Summary of the topic.\nkeywords: zeta\n---\n"
                    "Body text with a rare word quokka.\n\n## Gamma one\n\nText.\n\n## Gamma two\n\nText.\n\n## Gamma three\n\nText.\n\n## Alpha topic\n\nText.\n");
    topicFile.close();
    const pdf::PDFAppHelpCatalog catalog = pdf::PDFAppHelpCatalog::load(directory.path());
    QCOMPARE(int(catalog.getTopics().size()), 1);

    // Registries of the test: a command without an icon (600 of them), a setting without a title
    pdf::PDFAppCommandRegistry commands;
    for (int i = 0; i < 600; ++i)
    {
        pdf::PDFAppCommand command;
        command.id = QStringLiteral("test.command%1").arg(i);
        command.title = "Repeated command";
        command.group = "Test";
        QVERIFY(commands.registerCommand(command));
    }
    pdf::PDFSettingRegistry settings;
    QVERIFY(settings.registerDefinition(pdf::PDFSettingDefinition::createBool(QStringLiteral("test.flag"), true).setSection(QStringLiteral("security")).setKeywords({ QStringLiteral("flagword") })));
    QVERIFY(settings.registerDefinition(pdf::PDFSettingDefinition::createBool(QStringLiteral("test.hidden"), true).setKeywords({ QStringLiteral("flagword") })));

    pdf::PDFAppSearchData data;
    data.commandRegistry = &commands;
    data.settingRegistry = &settings;
    data.helpCatalog = std::make_shared<const pdf::PDFAppHelpCatalog>(catalog);
    data.includeVideos = false;

    // A file without its name and folder (rows of another version)
    pdf::PDFRecentFile file;
    file.path = QStringLiteral("/data/folder/Unnamed report.pdf");
    data.recentFiles.push_back(file);

    const pdf::PDFAppSearchEngine engine;
    const pdf::PDFAppSearchResults gamma = engine.search(QStringLiteral("gamma"), data);
    // The topic (its text) and at most two of its three headings
    QCOMPARE(gamma.getCount(pdf::PDFAppSearchGroup::Help), 3);
    int headings = 0;
    for (const pdf::PDFAppSearchResult& result : gamma.getGroup(pdf::PDFAppSearchGroup::Help)->results)
    {
        if (!result.route.getFragment().isEmpty())
        {
            ++headings;
            QVERIFY(result.subtitle.contains(QStringLiteral("Alpha topic")));
        }
    }
    QCOMPARE(headings, 2);
    QCOMPARE(engine.search(QStringLiteral("quokka"), data).getCount(pdf::PDFAppSearchGroup::Help), 1);
    QCOMPARE(engine.search(QStringLiteral("alpha topic"), data).getCount(pdf::PDFAppSearchGroup::Help), 1);

    const pdf::PDFAppSearchResults repeated = engine.search(QStringLiteral("repeated"), data);
    QCOMPARE(repeated.getCount(pdf::PDFAppSearchGroup::Commands), 600);
    QCOMPARE(int(repeated.getGroup(pdf::PDFAppSearchGroup::Commands)->results.size()), pdf::PDFAppSearchEngine::MAXIMUM_GROUP_RESULTS);
    QCOMPARE(repeated.getGroup(pdf::PDFAppSearchGroup::Commands)->results.front().iconName, QStringLiteral("zap"));
    QVERIFY(repeated.getGroup(pdf::PDFAppSearchGroup::Commands)->results.front().meta.isEmpty());

    const pdf::PDFAppSearchResults flag = engine.search(QStringLiteral("flagword"), data);
    QCOMPARE(flag.getCount(pdf::PDFAppSearchGroup::Settings), 1);
    QCOMPARE(flag.getGroup(pdf::PDFAppSearchGroup::Settings)->results.front().title, QStringLiteral("test.flag"));
    QCOMPARE(flag.getGroup(pdf::PDFAppSearchGroup::Settings)->results.front().subtitle, QStringLiteral("Settings › Security"));

    const pdf::PDFAppSearchResults unnamed = engine.search(QStringLiteral("unnamed folder"), data);
    QCOMPARE(unnamed.getCount(pdf::PDFAppSearchGroup::Documents), 1);
    QCOMPARE(unnamed.getGroup(pdf::PDFAppSearchGroup::Documents)->results.front().title, QStringLiteral("Unnamed report.pdf"));
    QCOMPARE(unnamed.getGroup(pdf::PDFAppSearchGroup::Documents)->results.front().subtitle, QDir::toNativeSeparators(QStringLiteral("/data/folder")));

    // A translated tag of a video is searched together with the English one
    const pdf::PDFSupportVideo& video = pdf::PDFSupportVideoCatalog::getVideos().front();
    QVERIFY(!video.getSourceTags().isEmpty());
    SearchTestTranslator translator;
    translator.entries[qMakePair(QByteArray(pdf::PDFSupportVideoCatalog::TRANSLATION_CONTEXT), video.getSourceTags().front().toUtf8())] = QStringLiteral("Etikettwort");
    QCoreApplication::installTranslator(&translator);
    data.includeVideos = true;
    QVERIFY(engine.search(QStringLiteral("etikettwort"), data).findResult(pdf::PDFAppSearchGroup::Help, QStringLiteral("video:%1").arg(video.getId())));
    QVERIFY(engine.search(video.getSourceTags().front(), data).findResult(pdf::PDFAppSearchGroup::Help, QStringLiteral("video:%1").arg(video.getId())));
    QCoreApplication::removeTranslator(&translator);

    // The core query of a long word list and of a field without scores
    const pdf::PDFSearchQuery query(QStringLiteral("a b c d e f g h i j k l m n o p q r s"));
    QCOMPARE(query.getWords().size(), pdf::PDFSearchQuery::MAXIMUM_WORDS);
    QVERIFY(!query.getNormalizedText().isEmpty());
    QVERIFY(!pdf::PDFSearchQuery(QStringLiteral("zeta")).match({ pdf::PDFSearchField({ QStringLiteral("zeta") }, 0, 0, 0) }));
}

void AppSearchTest::pageDirect()
{
    // A page without a context and without a tab (the defaults of the shortcut, no tab to update)
    pdf::PDFAppSearchPage page(nullptr);
    QVERIFY(!page.setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/search?q=sign&group=everything"))));
    QVERIFY(page.setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/search?q=merge"))));
    QVERIFY(page.getResults().getCount(pdf::PDFAppSearchGroup::Tools) > 0);
    QCOMPARE(page.getResults().getCount(pdf::PDFAppSearchGroup::Commands), 0);
    page.setGroupFilter(pdf::PDFAppSearchGroup::Tools);
    QCOMPARE(page.getRoute().toString(), QStringLiteral("/search?q=merge&group=tools"));
    page.show();
    page.hide();

    // Activation without a window: a command, a document, an external address, an invalid route
    pdf::PDFAppSearchResult result;
    result.action = pdf::PDFAppSearchResult::Action::RunCommand;
    result.commandId = QStringLiteral("unknown.command");
    QVERIFY(page.activateResult(result));
    result.action = pdf::PDFAppSearchResult::Action::OpenDocument;
    result.filePath = QStringLiteral("/x.pdf");
    QVERIFY(page.activateResult(result));
    QSignalSpy external(&page, &pdf::PDFAppPage::externalUrlRequested);
    result.action = pdf::PDFAppSearchResult::Action::OpenUrl;
    result.url = QUrl(QStringLiteral("https://www.youtube.com/"));
    QVERIFY(page.activateResult(result));
    QCOMPARE(external.size(), 1);
    result.action = pdf::PDFAppSearchResult::Action::Navigate;
    result.route = pdf::PDFAppRoute();
    QVERIFY(page.activateResult(result));

    // Keys of a row: a modifier goes to the row, Esc without a tab does nothing
    QList<pdf::PDFAppSearchResultRow*> rows = page.getRows();
    QVERIFY(!rows.isEmpty());
    QTest::keyClick(rows.front(), Qt::Key_Down, Qt::ControlModifier);
    QTest::keyClick(rows.front(), Qt::Key_Escape);

    // A change of the language rebuilds the page
    QEvent language(QEvent::LanguageChange);
    QCoreApplication::sendEvent(&page, &language);
    QVERIFY(!page.getRows().isEmpty());
    QVERIFY(page.getChip(pdf::PDFAppSearchGroup::Tools)->isChecked());

    // A factory creates the page
    std::unique_ptr<pdf::PDFAppPage> created(pdf::PDFAppSearchPageFactory().createPage(nullptr, nullptr));
    QVERIFY(qobject_cast<pdf::PDFAppSearchPage*>(created.get()));
}

void AppSearchTest::pageFocusAndCounts()
{
    SearchFixture fixture;
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Zyxwvu first.pdf")), QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Zyxwvu second.pdf")) });

    // One result: the singular texts
    fixture.navigate(QStringLiteral("/search?q=zyxwvu%20first"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    QCOMPARE(page->getHeaderSubtitle(), QStringLiteral("1 result for “zyxwvu first” in tools, commands, settings, pages, documents and help."));
    fixture.navigate(QStringLiteral("/search?q=zyxwvu%20first&group=documents"));
    page = fixture.searchPage();
    QVERIFY(page);
    QCOMPARE(page->getHeaderSubtitle(), QStringLiteral("1 result for “zyxwvu first” in documents."));

    // The focused row disappears: the focus goes to the first row
    fixture.navigate(QStringLiteral("/search?q=zyxwvu"));
    page = fixture.searchPage();
    QVERIFY(page);
    QCOMPARE(page->getRows().size(), 2);
    pdf::PDFAppSearchResultRow* focused = page->getRows().last();
    const QString removed = focused->getResult().key;
    focused->setFocus(Qt::TabFocusReason);
    QVERIFY(!fixture.context->getRecent().removeFile(removed).isError());
    QTRY_COMPARE(page->getRows().size(), 1);
    QVERIFY(page->getRows().front()->hasFocus());

    // Notifications are joined into one refresh, another table is ignored
    Q_EMIT fixture.context->getNotifier()->everythingChanged();
    Q_EMIT fixture.context->getNotifier()->changed(pdf::PDFRecentRepository::getFileTopic(), QString());
    Q_EMIT fixture.context->getNotifier()->changed(QStringLiteral("tool_usage"), QString());
    SearchFixture::settle();
    QCOMPARE(page->getRows().size(), 1);

    // The popup of a single result: "Show the result"
    fixture.type(QStringLiteral("zyxwvu"));
    QCOMPARE(fixture.popup()->getShowAllText(), QStringLiteral("Show the result"));
}

void AppSearchTest::popupEdgeCases()
{
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    pdf::PDFAppSearchController* controller = fixture.controller();
    QVERIFY(popup->isOpen());

    // Rows out of the range, no current row and the arrows
    QVERIFY(!popup->getRowResult(-1));
    QVERIFY(!popup->getRowResult(1000));
    QVERIFY(popup->getRowRect(-1).isNull());
    popup->setCurrentRow(-1);
    popup->moveCurrentRow(-1);
    QCOMPARE(popup->getCurrentRow(), popup->getRowCount() - 1);
    popup->setCurrentRow(-1);
    popup->moveCurrentRow(1);
    QCOMPARE(popup->getCurrentRow(), 0);

    // The link hovered, pressed and left
    const QRect link = popup->getShowAllRect();
    QTest::mouseMove(popup, link.center());
    QTest::mousePress(popup, Qt::LeftButton, Qt::NoModifier, link.center());
    QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(popup)), 0);
    QTest::mouseRelease(popup, Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(popup, &leave);

    // Changes of the popup: direction, font, language, style
    for (const QEvent::Type type : { QEvent::LayoutDirectionChange, QEvent::FontChange, QEvent::LanguageChange, QEvent::StyleChange })
    {
        QEvent event(type);
        QCoreApplication::sendEvent(popup, &event);
    }
    QVERIFY(popup->isOpen());

    // A notification of the files and of the shortcuts searches again
    Q_EMIT fixture.context->getNotifier()->changed(pdf::PDFRecentRepository::getFileTopic(), QString());
    Q_EMIT fixture.context->getNotifier()->changed(pdf::PDFShortcutRepository::getTopic(), QString());
    QVERIFY(popup->isOpen());

    // A double click outside closes the popup; Backtab closes it
    QTest::mouseDClick(fixture.homeTab()->getFooter(), Qt::LeftButton);
    QVERIFY(!controller->isPopupOpen());
    fixture.type(QStringLiteral("sign"));
    QTest::keyClick(fixture.field(), Qt::Key_Backtab);
    QVERIFY(!controller->isPopupOpen());

    // A hide of the window (as the system does) closes it
    fixture.type(QStringLiteral("sign"));
    QEvent hide(QEvent::Hide);
    QCoreApplication::sendEvent(fixture.window, &hide);
    QVERIFY(!controller->isPopupOpen());

    // Show all of an empty field, a command, which the window does not have, an invalid route
    fixture.type(QStringLiteral("sign"));
    fixture.field()->setText(QString());
    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    Q_EMIT popup->showAllRequested();
    QVERIFY(navigated.isEmpty());
    pdf::PDFAppSearchResult result;
    result.action = pdf::PDFAppSearchResult::Action::RunCommand;
    result.commandId = QStringLiteral("unknown.command");
    Q_EMIT popup->resultActivated(result);
    result.action = pdf::PDFAppSearchResult::Action::Navigate;
    result.route = pdf::PDFAppRoute();
    Q_EMIT popup->resultActivated(result);
    QVERIFY(navigated.isEmpty());

    // The field moved into another window: a new popup there
    QWidget other;
    other.resize(800, 600);
    other.show();
    pdf::PDFLineEdit* field = fixture.field();
    field->setParent(&other);
    field->move(400, 20);
    field->show();
    other.activateWindow();
    if (QTest::qWaitForWindowActive(&other))
    {
        field->setFocus(Qt::OtherFocusReason);
        field->setText(QStringLiteral("sign"));
        controller->updateSearch();
        QVERIFY(controller->isPopupOpen());
        QCOMPARE(controller->getPopup()->parentWidget(), &other);
    }
    delete field;

    // The shadow without a parent, without a panel
    pdf::PDFAppSearchPopupShadow shadow(nullptr);
    shadow.setPanelGeometry(QRect(0, 0, 100, 50));
    QCOMPARE(shadow.size(), QSize(100, 50).grownBy(pdf::PDFAppSearchPopupShadow::getMargins()));
    pdf::PDFAppSearchPopupShadow empty(nullptr);
    empty.resize(10, 10);
    QVERIFY(!SearchTestHelper::render(&empty).isNull());

    // Painting of the other states of a row
    QImage image(600, 50, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);
    pdf::PDFAppSearchResult row;
    row.title = QStringLiteral("Title");
    row.subtitle = QStringLiteral("Subtitle");
    pdf::PDFAppSearchPainter::paintResultRow(&painter, QRectF(0, 0, 600, 44), row, pdf::PDFComponentPainter::State(QStyle::State_Enabled | QStyle::State_MouseOver), false);
    pdf::PDFAppSearchPainter::paintResultRow(&painter, QRectF(0, 0, 600, 44), row, pdf::PDFComponentPainter::State(QStyle::State_None), true);
    pdf::PDFAppSearchPainter::paintShowAll(&painter, QRectF(0, 0, 600, 31), QStringLiteral("Show all (6)"), pdf::PDFComponentPainter::State(QStyle::State_Enabled | QStyle::State_MouseOver));
    painter.end();
}

void AppSearchTest::screenshots()
{
    // PDF4QT_APP_SCREENSHOTS=<folder>: the page, the empty state and the popup in
    // both themes at 1x and 2x (the comparison with 941:7081, 955:142130, 285:3026)
    const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    SearchFixture fixture(QString(), QSize(1440, 1240));
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Contract_signed.pdf")),
                        QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/NDA_for_signature.pdf")) });

    struct Shot
    {
        QString route;
        QString name;
        QString typed;
    };
    const Shot shots[] = { { QStringLiteral("/search?q=sign"), QStringLiteral("search-all"), QString() },
                           { QStringLiteral("/search?q=epub"), QStringLiteral("search-no-results"), QString() },
                           { QStringLiteral("/search?q=sign&group=tools"), QStringLiteral("search-tools"), QString() },
                           { QStringLiteral("/home"), QStringLiteral("search-popup"), QStringLiteral("sign") } };

    for (const Shot& shot : shots)
    {
        fixture.navigate(shot.route);
        if (!shot.typed.isEmpty())
        {
            fixture.type(shot.typed);
            QVERIFY(fixture.controller()->isPopupOpen());
        }

        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            SearchFixture::settle();
            for (const qreal ratio : { 1.0, 2.0 })
            {
                const QImage image = SearchTestHelper::render(fixture.window, ratio);
                QVERIFY(!image.isNull());
                QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
                if (!folder.isEmpty())
                {
                    QDir().mkpath(folder);
                    const QString name = QStringLiteral("%1-%2-%3x.png").arg(shot.name, scheme == pdf::PDFThemeColors::Scheme::Light ? QStringLiteral("light") : QStringLiteral("dark")).arg(int(ratio));
                    QVERIFY(image.save(QDir(folder).filePath(name)));
                }
            }
        }
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
        if (fixture.controller())
        {
            fixture.controller()->closePopup();
        }
    }
}

void AppSearchTest::emptyStateFillsColumn()
{
    // pdf4qt-search-no-results 955:142130 (1440 x 961): the card of the results
    // reaches the footer (197 .. 890), the empty state is centered in it (the circle
    // at 394); the card of the results keeps the height of its rows
    SearchFixture fixture(QString(), QSize(1440, 961));
    fixture.navigate(QStringLiteral("/search?q=epub"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page && page->getEmptyState());
    SearchFixture::settle();
    QWidget* window = fixture.window;
    const QRect card(page->getResultsCard()->mapTo(window, QPoint(0, 0)), page->getResultsCard()->size());
    QCOMPARE(card.top(), 197);
    QCOMPARE(card.bottom() + 1, 890);
    QWidget* circle = page->getEmptyState()->findChild<QWidget*>(QStringLiteral("searchEmptyIcon"));
    QVERIFY(circle);
    QVERIFY2(qAbs(circle->mapTo(window, QPoint(0, 0)).y() - 394) <= 2, qPrintable(QString::number(circle->mapTo(window, QPoint(0, 0)).y())));

    // The empty query is centered as well; its chips have no counts (nothing was
    // searched), the chips of a search without results show 0
    QCOMPARE(page->getChip(std::nullopt)->property(pdf::PDFWidgetStyleProperties::CHIP_COUNT).toInt(), 0);
    fixture.navigate(QStringLiteral("/search"));
    SearchFixture::settle();
    page = fixture.searchPage();
    QVERIFY(page && page->getEmptyState());
    QCOMPARE(page->getChip(std::nullopt)->property(pdf::PDFWidgetStyleProperties::CHIP_COUNT).toInt(), -1);
    for (const pdf::PDFAppSearchGroup group : pdf::PDFAppSearchGroups::getGroups())
    {
        QCOMPARE(page->getChip(group)->property(pdf::PDFWidgetStyleProperties::CHIP_COUNT).toInt(), -1);
    }
    QCOMPARE(page->getResultsCard()->mapTo(window, QPoint(0, page->getResultsCard()->height())).y(), 890);

    // A low window keeps the paddings of the state (the card is higher than the view)
    fixture.window->resize(1440, 600);
    fixture.navigate(QStringLiteral("/search?q=epub"));
    SearchFixture::settle();
    page = fixture.searchPage();
    QVERIFY(page && page->getEmptyState());
    circle = page->getEmptyState()->findChild<QWidget*>(QStringLiteral("searchEmptyIcon"));
    QVERIFY(circle);
    QVERIFY(circle->mapTo(page->getResultsCard(), QPoint(0, 0)).y() >= 72);
    const QWidget* hints = page->getEmptyState()->findChild<QWidget*>(QStringLiteral("searchEmptyHints"));
    QVERIFY(hints);
    QVERIFY(page->getResultsCard()->height() - hints->mapTo(page->getResultsCard(), QPoint(0, hints->height())).y() >= 72 + 40);

    // Results: the card ends below its rows
    fixture.window->resize(1440, 961);
    fixture.navigate(QStringLiteral("/search?q=sign"));
    SearchFixture::settle();
    page = fixture.searchPage();
    QVERIFY(page);
    QVERIFY(!page->getEmptyState());
    QVERIFY(!page->getRows().isEmpty());
    // The last part of the card is the last row or the Show all (n) of the last group
    // (which of them depends on the bundled catalogs, so both are taken)
    QList<const QWidget*> parts;
    for (const QWidget* row : page->getRows())
    {
        parts.append(row);
    }
    for (const QWidget* showAll : page->getShowAllButtons())
    {
        parts.append(showAll);
    }
    int contentBottom = 0;
    for (const QWidget* part : parts)
    {
        contentBottom = qMax(contentBottom, part->mapTo(page->getResultsCard(), QPoint(0, part->height())).y());
    }
    const int cardHeight = page->getResultsCard()->height();
    QVERIFY2(cardHeight - contentBottom >= 0 && cardHeight - contentBottom <= 12, qPrintable(QStringLiteral("%1 %2").arg(cardHeight).arg(contentBottom)));
}

void AppSearchTest::headerClearButton()
{
    // Search field Filled=True (49:143, the search page 941:7123): the clear button
    // x-circle at the right of the typed text; a click clears the text
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/home"));
    pdf::PDFLineEdit* field = fixture.field();
    QVERIFY(field);
    QVERIFY(field->isClearButtonEnabled());
    auto findClearButton = [field]() -> QWidget*
    {
        for (QWidget* child : field->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        {
            if (child->inherits("QLineEditIconButton") && child->isVisibleTo(field) && child->geometry().center().x() > field->width() / 2)
            {
                return child;
            }
        }
        return nullptr;
    };

    fixture.type(QStringLiteral("sign"));
    QTRY_VERIFY(findClearButton());
    QWidget* clearButton = findClearButton();
    QVERIFY(clearButton->geometry().right() < field->width());
    QTest::mouseClick(clearButton, Qt::LeftButton, Qt::NoModifier, clearButton->rect().center());
    SearchFixture::settle();
    QVERIFY(field->text().isEmpty());
}

void AppSearchTest::screenshotsStates()
{
    // PDF4QT_APP_SCREENSHOTS=<folder>: the states at the size of their frames: no
    // results (955:142130, 1440 x 961), the empty query (no frame), the popup without
    // results and with one result (no frame), right-to-left
    const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    SearchFixture fixture(QString(), QSize(1440, 961));
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Contract_signed.pdf")) });

    struct Shot
    {
        QString route;
        QString name;
        QString typed;
        bool isRightToLeft = false;
    };
    const Shot shots[] = { { QStringLiteral("/search?q=epub"), QStringLiteral("search-no-results-961"), QString(), false },
                           { QStringLiteral("/search"), QStringLiteral("search-empty-query"), QString(), false },
                           { QStringLiteral("/home"), QStringLiteral("search-popup-none"), QStringLiteral("epub"), false },
                           { QStringLiteral("/home"), QStringLiteral("search-popup-one"), QStringLiteral("Contract_signed"), false },
                           { QStringLiteral("/search?q=sign"), QStringLiteral("search-rtl"), QString(), true },
                           { QStringLiteral("/home"), QStringLiteral("search-popup-rtl"), QStringLiteral("sign"), true } };

    for (const Shot& shot : shots)
    {
        QApplication::setLayoutDirection(shot.isRightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
        SearchFixture::settle();
        fixture.navigate(shot.route);
        if (!shot.typed.isEmpty())
        {
            fixture.type(shot.typed);
            QVERIFY(fixture.controller()->isPopupOpen());
        }

        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            SearchFixture::settle();
            for (const qreal ratio : { 1.0, 2.0 })
            {
                const QImage image = SearchTestHelper::render(fixture.window, ratio);
                QVERIFY(!image.isNull());
                QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
                if (!folder.isEmpty())
                {
                    QDir().mkpath(folder);
                    const QString name = QStringLiteral("%1-%2-%3x.png").arg(shot.name, scheme == pdf::PDFThemeColors::Scheme::Light ? QStringLiteral("light") : QStringLiteral("dark")).arg(int(ratio));
                    QVERIFY(image.save(QDir(folder).filePath(name)));
                }
            }
        }
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
        if (fixture.controller())
        {
            fixture.controller()->closePopup();
        }
    }
    QApplication::setLayoutDirection(Qt::LeftToRight);
}

// ------------------------------------------------- coverage review of step 2

void AppSearchTest::normalizeDirect_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("expected");

    QTest::newRow("ascii") << "Merge_PDF-2026" << "merge pdf 2026";
    QTest::newRow("non-BMP letter case folded") << QStringLiteral("\U00010400xé") << QStringLiteral("\U00010428xe");
    QTest::newRow("trailing high surrogate") << QStringLiteral("é") + QChar(0xD800) << "e ";
    QTest::newRow("high surrogate before a letter") << QStringLiteral("é") + QChar(0xD800) + QStringLiteral("a") << "e a";
    QTest::newRow("leading low surrogate") << QString(QChar(0xDC00)) + QStringLiteral("é") << " e";
    QTest::newRow("mark only") << QStringLiteral("́") << "";
    QTest::newRow("emoji") << QStringLiteral("é\U0001F600") << "e ";
}

void AppSearchTest::normalizeDirect()
{
    QFETCH(QString, text);
    QFETCH(QString, expected);
    QCOMPARE(pdf::PDFSearchQuery::normalize(text), expected);
}

void AppSearchTest::splitWordsSurrogateCut()
{
    // A word of letters outside of the BMP is cut to MAXIMUM_WORD_LENGTH units
    // without a half of a surrogate pair at its end
    const QString letter = QStringLiteral("\U00010428");
    const QString word = QStringLiteral("a") + letter.repeated(40);
    const QStringList words = pdf::PDFSearchQuery::splitWords(word);
    QCOMPARE(words.size(), 1);
    QCOMPARE(words.front().size(), pdf::PDFSearchQuery::MAXIMUM_WORD_LENGTH - 1);
    QVERIFY(words.front().back().isLowSurrogate());
    QCOMPARE(words.front(), QStringLiteral("a") + letter.repeated(31));

    // An even cut keeps the whole limit
    const QStringList even = pdf::PDFSearchQuery::splitWords(letter.repeated(40));
    QCOMPARE(even.front().size(), pdf::PDFSearchQuery::MAXIMUM_WORD_LENGTH);
    QCOMPARE(even.front(), letter.repeated(32));

    // The query of such a word finds the word (prefix)
    QCOMPARE(pdf::PDFSearchQuery(letter.repeated(3)).matchText(letter.repeated(5)), pdf::PDFSearchMatchQuality::Prefix);
}

void AppSearchTest::isWithinOneEdit_data()
{
    QTest::addColumn<QString>("first");
    QTest::addColumn<QString>("second");
    QTest::addColumn<bool>("expected");

    QTest::newRow("equal") << "merge" << "merge" << true;
    QTest::newRow("both empty") << "" << "" << true;
    QTest::newRow("one empty") << "" << "a" << true;
    QTest::newRow("substitution first") << "merge" << "nerge" << true;
    QTest::newRow("substitution last") << "merge" << "mergx" << true;
    QTest::newRow("swap middle") << "merge" << "mrege" << true;
    QTest::newRow("swap last") << "merge" << "mereg" << true;
    QTest::newRow("swap and change") << "merge" << "rmegx" << false;
    QTest::newRow("two substitutions") << "merge" << "xergx" << false;
    QTest::newRow("insertion middle") << "merge" << "merxge" << true;
    QTest::newRow("insertion first") << "merge" << "xmerge" << true;
    QTest::newRow("insertion last") << "merge" << "mergex" << true;
    QTest::newRow("insertion and change") << "merge" << "xmergx" << false;
    QTest::newRow("two insertions") << "merge" << "mxerxge" << false;
    QTest::newRow("rotation") << "abcd" << "bcda" << false;
}

void AppSearchTest::isWithinOneEdit()
{
    QFETCH(QString, first);
    QFETCH(QString, second);
    QFETCH(bool, expected);
    QCOMPARE(pdf::PDFSearchQuery::isWithinOneEdit(first, second), expected);
    QCOMPARE(pdf::PDFSearchQuery::isWithinOneEdit(second, first), expected);
}

void AppSearchTest::toolSearchTranslations()
{
    // Translated title, description and keywords of a tool are searched together
    // with the English ones (a keyword in both lists is searched once)
    class ToolTranslator : public QTranslator
    {
    public:
        virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
        {
            Q_UNUSED(disambiguation);
            Q_UNUSED(n);

            const QByteArray source(sourceText ? sourceText : "");
            if (QByteArray(context ? context : "") != "pdf::PDFDocumentToolCatalog")
            {
                return QString();
            }
            if (source == "Merge")
            {
                return QStringLiteral("Zusammenführen");
            }
            if (source == "Combine several files into one PDF")
            {
                return QStringLiteral("Mehrere Dateien zu einem PDF vereinen");
            }
            if (source.startsWith("merge, join, combine"))
            {
                return QStringLiteral("verbinden, anfügen, join");
            }
            return QString();
        }

        virtual bool isEmpty() const override { return false; }
    };

    ToolTranslator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const pdf::PDFDocumentToolCatalogEntry* merge = nullptr;
    for (const pdf::PDFDocumentToolCatalogEntry& tool : pdf::PDFDocumentToolCatalog::getTools())
    {
        if (tool.getId() == QStringLiteral("pages.merge"))
        {
            merge = &tool;
        }
    }
    QVERIFY(merge);
    QCOMPARE(merge->getTranslatedKeywords(), QStringList({ "verbinden", QStringLiteral("anfügen"), "join" }));
    QVERIFY(merge->getDescription() != merge->getSourceDescription());

    struct Expected
    {
        QString query;
        pdf::PDFDocumentToolSearchMatch::Field field;
        QString keyword;
    };
    const Expected cases[] = { { QStringLiteral("zusammenfuhren"), pdf::PDFDocumentToolSearchMatch::Field::Title, QString() },
                               { QStringLiteral("merge"), pdf::PDFDocumentToolSearchMatch::Field::Title, QString() },
                               { QStringLiteral("verbinden"), pdf::PDFDocumentToolSearchMatch::Field::Keyword, QStringLiteral("verbinden") },
                               { QStringLiteral("join"), pdf::PDFDocumentToolSearchMatch::Field::Keyword, QStringLiteral("join") },
                               { QStringLiteral("concatenate"), pdf::PDFDocumentToolSearchMatch::Field::Keyword, QStringLiteral("concatenate") },
                               { QStringLiteral("dateien vereinen"), pdf::PDFDocumentToolSearchMatch::Field::Description, QString() },
                               { QStringLiteral("several files"), pdf::PDFDocumentToolSearchMatch::Field::Description, QString() } };
    for (const Expected& item : cases)
    {
        const std::optional<pdf::PDFDocumentToolSearchMatch> match = pdf::PDFDocumentToolSearch::matchTool(*merge, pdf::PDFSearchQuery(item.query));
        QVERIFY2(match, qPrintable(item.query));
        QCOMPARE(int(match->field), int(item.field));
        QCOMPARE(match->keyword, item.keyword);
    }

    // The title found by a translated word scores as the English title
    QCOMPARE(pdf::PDFDocumentToolSearch::matchTool(*merge, pdf::PDFSearchQuery(QStringLiteral("zusammenführen")))->score,
             pdf::PDFDocumentToolSearch::matchTool(*merge, pdf::PDFSearchQuery(QStringLiteral("merge")))->score);
    QCoreApplication::removeTranslator(&translator);

    // Without the translation the German words are not found
    QVERIFY(!pdf::PDFDocumentToolSearch::matchTool(*merge, pdf::PDFSearchQuery(QStringLiteral("verbinden"))));
    QVERIFY(!pdf::PDFDocumentToolSearch::matchTool(*merge, pdf::PDFSearchQuery(QStringLiteral("dateien vereinen"))));
}

void AppSearchTest::engineDocumentLimit()
{
    pdf::PDFAppSearchData data = SearchTestHelper::createData(nullptr, nullptr);
    const qint64 time = QDateTime(QDate(2026, 10, 1), QTime(9, 0)).toMSecsSinceEpoch();
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/Reports/annual.pdf"), time));    // folder only
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/annual report.pdf"), time));     // title word
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/report.pdf"), time));            // title starts by it
    data.recentFiles.push_back(SearchTestHelper::createFile(QStringLiteral("/a/other.pdf"), time));

    // The count of all matches is returned, the results are the best ones only
    // (a negative limit is no limit)
    const pdf::PDFAppDocumentSearchProvider provider;
    const pdf::PDFSearchQuery query(QStringLiteral("report"));
    for (const int limit : { -1, 0, 1, 2, 3, 100 })
    {
        std::vector<pdf::PDFAppSearchResult> results;
        QCOMPARE(provider.searchBest(query, data, limit, results), 3);
        QCOMPARE(int(results.size()), limit < 0 ? 3 : qMin(limit, 3));
        const QStringList best = { QStringLiteral("/a/report.pdf"), QStringLiteral("/a/annual report.pdf"), QStringLiteral("/a/Reports/annual.pdf") };
        for (size_t i = 0; i < results.size(); ++i)
        {
            QCOMPARE(results[i].key, best[qsizetype(i)]);
        }
    }

    // Results are appended to the given list
    std::vector<pdf::PDFAppSearchResult> results(2);
    QCOMPARE(provider.searchBest(query, data, 1, results), 3);
    QCOMPARE(int(results.size()), 3);
}

void AppSearchTest::engineHelpTopicFiles()
{
    // A file, whose name is not an id of a topic (no valid route), is refused by
    // the catalog; a heading without a text is not a result
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const std::pair<const char*, const char*> files[] = {
        { "bad%zz.md", "---\ntitle: Wombat broken\ncategory: settings\n---\nWombat text.\n\n## Wombat broken heading\n\nText.\n" },
        { "good.md", "---\ntitle: Wombat good\ncategory: settings\n---\nWombat text.\n\n## {#wombat-anchor}\n\nText.\n\n## Wombat details\n\nText.\n" }
    };
    for (const auto& file : files)
    {
        QFile topicFile(directory.filePath(QString::fromLatin1(file.first)));
        QVERIFY(topicFile.open(QIODevice::WriteOnly));
        topicFile.write(file.second);
    }

    const pdf::PDFAppHelpCatalog catalog = pdf::PDFAppHelpCatalog::load(directory.path());
    QCOMPARE(catalog.getErrors().size(), 1);
    QVERIFY(catalog.getErrors().front().startsWith(QStringLiteral("bad%zz.md:")));
    QCOMPARE(int(catalog.getTopics().size()), 1);
    QVERIFY(!catalog.findTopic(QStringLiteral("bad%zz")));
    const pdf::PDFAppHelpTopic* good = catalog.findTopic(QStringLiteral("good"));
    QVERIFY(good);
    QVERIFY(std::any_of(good->headings.cbegin(), good->headings.cend(), [](const pdf::PDFAppMarkdownHeading& heading) { return heading.text.isEmpty(); }));

    pdf::PDFAppSearchData data;
    data.helpCatalog = std::make_shared<const pdf::PDFAppHelpCatalog>(catalog);
    data.includeVideos = false;
    const pdf::PDFAppSearchResults results = pdf::PDFAppSearchEngine().search(QStringLiteral("wombat"), data);
    QCOMPARE(SearchTestHelper::keys(results, pdf::PDFAppSearchGroup::Help), QStringList({ "/help/good", "/help/good#wombat-details" }));
    QCOMPARE(results.getCount(pdf::PDFAppSearchGroup::Help), 2);
    for (const pdf::PDFAppSearchResult& result : results.getGroup(pdf::PDFAppSearchGroup::Help)->results)
    {
        QVERIFY(result.route.isValid());
        QVERIFY(!result.title.isEmpty());
    }
}

void AppSearchTest::engineShortcutReadError()
{
    // The shortcuts cannot be read (a damaged table): a warning, the default
    // shortcuts, the other data are read
    SearchFixture fixture;
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Shortcut probe.pdf")) });
    pdf::PDFDatabaseConnection* connection = fixture.context->getDatabase()->getConnection();
    QVERIFY(connection);
    QVERIFY(!connection->execute("DROP TABLE shortcut").isError());

    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("^The global search cannot read the shortcuts: ")));
    pdf::PDFAppSearchData data = pdf::PDFAppSearchData::load(fixture.context.get());
    QVERIFY(data.userShortcuts.empty());
    QCOMPARE(int(data.recentFiles.size()), 1);
    QVERIFY(data.commandRegistry);

    data.now = QDateTime(QDate(2026, 10, 21), QTime(12, 0));
    const pdf::PDFAppSearchResults results = pdf::PDFAppSearchEngine().search(QStringLiteral("new tab"), data);
    const pdf::PDFAppSearchResult* command = results.findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab());
    QVERIFY(command);
    QCOMPARE(command->meta, data.commandRegistry->getShortcut(pdf::PDFAppCommands::newTab(), {}).toString(QKeySequence::NativeText));
    QVERIFY(!command->meta.isEmpty());
    QCOMPARE(pdf::PDFAppSearchEngine().search(QStringLiteral("shortcut probe"), data).getCount(pdf::PDFAppSearchGroup::Documents), 1);
}

void AppSearchTest::pageWithoutDatabase()
{
    // A context without a database (not opened): no notifier, the registries and
    // the default shortcut Ctrl+K of the hints
    pdf::PDFAppContext context(pdf::PDFAppCommandLine::parse({ QStringLiteral("PDF4QT"), QStringLiteral("--portable") }, QDir::currentPath()));
    QVERIFY(!context.getDatabase());
    QVERIFY(!context.getNotifier());

    pdf::PDFAppSearchPage page(&context);
    QVERIFY(page.setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/search?q=new%20tab"))));
    QVERIFY(page.getResults().findResult(pdf::PDFAppSearchGroup::Commands, pdf::PDFAppCommands::newTab()));
    QCOMPARE(page.getResults().getCount(pdf::PDFAppSearchGroup::Documents), 0);
    QVERIFY(page.getCurrentRow());

    QVERIFY(page.setRoute(pdf::PDFAppRoute::parse(QStringLiteral("/search"))));
    QVERIFY(page.getEmptyState());
    QVERIFY(page.getRows().isEmpty());
    QVERIFY(!page.getCurrentRow());

    // The hints: Esc, then the keys of the search shortcut (the default one)
    QStringList keyCaps;
    for (const pdf::PDFAppKeyCap* keyCap : page.getEmptyState()->findChildren<pdf::PDFAppKeyCap*>())
    {
        keyCaps << keyCap->getText();
    }
    QCOMPARE(keyCaps, QStringList({ QStringLiteral("Esc") }) + pdf::PDFAppKeyCap::getKeyNames(QKeySequence(Qt::CTRL | Qt::Key_K)));

    // A chip of no group
    QVERIFY(!page.getChip(static_cast<pdf::PDFAppSearchGroup>(42)));
    QVERIFY(page.getChip(std::nullopt));
}

void AppSearchTest::pageFocusOfLaterGroup()
{
    // The focused row of a later group is focused again after a notification
    SearchFixture fixture;
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Signed later group.pdf")) });
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const QList<pdf::PDFAppSearchResultRow*> rows = page->getRows();
    QVERIFY(rows.size() >= 3);
    pdf::PDFAppSearchResultRow* focused = rows.last();
    QVERIFY(focused->getResult().group != rows.front()->getResult().group);
    const pdf::PDFAppSearchGroup group = focused->getResult().group;
    const QString key = focused->getResult().key;
    focused->setFocus(Qt::TabFocusReason);
    QCOMPARE(page->getCurrentRow(), focused);

    Q_EMIT fixture.context->getNotifier()->everythingChanged();
    SearchFixture::settle();
    QVERIFY(!page->getRows().contains(focused));
    pdf::PDFAppSearchResultRow* current = page->getCurrentRow();
    QVERIFY(current);
    QCOMPARE(current->getResult().group, group);
    QCOMPARE(current->getResult().key, key);
    QVERIFY(current->hasFocus());
    QCOMPARE(current, page->getRows().last());
    QVERIFY(!page->getRows().front()->isCurrent());
}

void AppSearchTest::pageShowAllByKeyboard()
{
    // Show all activated by the keyboard: the focus goes to the first row of the group
    SearchFixture fixture;
    QStringList paths;
    for (int i = 0; i < 8; ++i)
    {
        paths << QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Signed keyboard %1.pdf").arg(i));
    }
    fixture.addRecent(paths);
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);

    pdf::PDFAppSearchShowAllButton* documents = nullptr;
    for (pdf::PDFAppSearchShowAllButton* button : page->getShowAllButtons())
    {
        if (button->getGroup() == pdf::PDFAppSearchGroup::Documents)
        {
            documents = button;
        }
    }
    QVERIFY(documents);
    documents->setFocus(Qt::TabFocusReason);
    QVERIFY(documents->hasFocus());
    QTest::keyClick(documents, Qt::Key_Space);
    SearchFixture::settle();
    QCOMPARE(page->getGroup(), std::make_optional(pdf::PDFAppSearchGroup::Documents));
    QCOMPARE(page->getRows().size(), 8);
    QVERIFY(page->getRows().front()->hasFocus());
    QCOMPARE(page->getCurrentRow(), page->getRows().front());

    // A click by the mouse leaves the focus where it is
    fixture.navigate(QStringLiteral("/search?q=sign"));
    page = fixture.searchPage();
    QVERIFY(page);
    fixture.field()->setFocus(Qt::OtherFocusReason);
    for (pdf::PDFAppSearchShowAllButton* button : page->getShowAllButtons())
    {
        if (button->getGroup() == pdf::PDFAppSearchGroup::Documents)
        {
            button->click();
            break;
        }
    }
    SearchFixture::settle();
    QCOMPARE(page->getGroup(), std::make_optional(pdf::PDFAppSearchGroup::Documents));
    QVERIFY(!page->getRows().front()->hasFocus());
}

void AppSearchTest::pageDeletedRow()
{
    // A row deleted by the application: the lists skip it, the arrows do not move
    // into it, a refresh builds the rows again
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=sign"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const QList<pdf::PDFAppSearchResultRow*> rows = page->getRows();
    QVERIFY(rows.size() >= 3);
    const int count = rows.size();

    rows[0]->setFocus(Qt::TabFocusReason);
    delete rows[1];
    QCOMPARE(page->getRows().size(), count - 1);
    QCOMPARE(page->getCurrentRow(), rows[0]);
    QTest::keyClick(rows[0], Qt::Key_Down);
    QVERIFY(rows[0]->hasFocus());
    QTest::keyClick(rows[0], Qt::Key_End);
    QVERIFY(rows.last()->hasFocus());
    QCOMPARE(page->getCurrentRow(), rows.last());

    // The first row deleted: the current row is the next one which is left
    delete rows[0];
    rows.last()->clearFocus();
    QCOMPARE(page->getCurrentRow(), rows[2]);

    page->refresh();
    QCOMPARE(page->getRows().size(), count);
    QCOMPARE(page->getCurrentRow(), page->getRows().front());
}

void AppSearchTest::popupDisabled()
{
    // A disabled popup: no hover of the current row, the texts text/disabled
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup && popup->isOpen());
    const QPoint probe = popup->getRowRect(0).topLeft() + QPoint(popup->getRowRect(0).width() / 2, 3);
    const QColor surface = SearchTestHelper::token(pdf::PDFThemeColors::BgSurface);
    const QColor hover = SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BgHover), surface);
    QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(SearchTestHelper::render(popup), probe), hover));

    popup->setEnabled(false);
    const QImage disabled = SearchTestHelper::render(popup);
    QVERIFY2(SearchTestHelper::isClose(SearchTestHelper::pixel(disabled, probe), surface), qPrintable(SearchTestHelper::pixel(disabled, probe).name()));
    QCOMPARE(SearchTestHelper::countLeakPixels(disabled), 0);
    popup->setEnabled(true);

    // A disabled group header of the page
    pdf::PDFAppSearchGroupHeader header(QStringLiteral("Tools"), QStringLiteral("3"));
    header.resize(400, 27);
    const QImage enabledHeader = SearchTestHelper::render(&header);
    header.setEnabled(false);
    const QImage disabledHeader = SearchTestHelper::render(&header);
    QCOMPARE(SearchTestHelper::countLeakPixels(disabledHeader), 0);
    QVERIFY(enabledHeader != disabledHeader);
}

void AppSearchTest::popupLowWindow()
{
    // Little room below the field: one row only, from the first group with a result
    SearchFixture fixture;
    fixture.addRecent({ QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Signed low window.pdf")) });
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup && popup->isOpen());

    std::optional<pdf::PDFAppSearchGroup> firstGroup;
    int groups = 0;
    for (const pdf::PDFAppSearchGroup group : pdf::PDFAppSearchGroups::getGroups())
    {
        if (popup->getResults().getCount(group) > 0)
        {
            ++groups;
            firstGroup = firstGroup ? firstGroup : std::make_optional(group);
        }
    }
    QVERIFY(groups >= 2);

    const int height = fixture.window->height();
    popup->placeBelow(QRect(400, height - 110, 400, 32));
    QCOMPARE(popup->getRowCount(), 1);
    QCOMPARE(popup->getItems().size(), size_t(2));
    QCOMPARE(popup->getRowResult(0)->group, *firstGroup);
    QCOMPARE(popup->getItems().front().count, pdf::PDFAppSearchPainter::getCountText(1, popup->getResults().getCount(*firstGroup)));

    // Room again: every group with a result has a row
    const QRect fieldRect(fixture.field()->mapTo(fixture.window, QPoint(0, 0)), fixture.field()->size());
    popup->placeBelow(fieldRect);
    int headers = 0;
    for (const pdf::PDFAppSearchPopup::Item& item : popup->getItems())
    {
        headers += item.kind == pdf::PDFAppSearchPopup::Item::Kind::GroupHeader ? 1 : 0;
    }
    QCOMPARE(headers, groups);
}

void AppSearchTest::popupWithoutAnchorAndShadow()
{
    QWidget host;
    host.resize(800, 600);
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host));

    pdf::PDFAppSearchData data = SearchTestHelper::createData(nullptr, nullptr);
    data.includeVideos = false;
    const pdf::PDFAppSearchResults results = pdf::PDFAppSearchEngine().search(QStringLiteral("sign"), data);
    QVERIFY(results.getTotalCount() > 1);

    // Opened before it was placed: no room is known, one row
    QPointer<pdf::PDFAppSearchPopup> popup = new pdf::PDFAppSearchPopup(&host);
    popup->setResults(results);
    popup->open();
    QVERIFY(popup->isOpen());
    QCOMPARE(popup->getRowCount(), 1);
    QVERIFY(popup->getShadow()->isVisible());

    // The shadow deleted by the application: the popup works without it
    delete popup->getShadow();
    QVERIFY(!popup->getShadow());
    popup->close();
    QVERIFY(!popup->isOpen());
    popup->placeBelow(QRect(200, 10, 560, 32));
    popup->open();
    QVERIFY(popup->isOpen());
    QVERIFY(popup->getRowCount() > 1);
    QCOMPARE(popup->geometry().top(), 10 + 32 + pdf::PDFAppSearchPopup::ANCHOR_GAP);
    QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(popup)), 0);
    popup->close();
    delete popup.data();
}

void AppSearchTest::popupShowAllPressedOutside()
{
    // The link pressed and the pointer moved away: the link stays pressed (no
    // hover), the release outside does nothing
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup && popup->isOpen());
    const QRect link = popup->getShowAllRect();
    QVERIFY(!link.isEmpty());

    QTest::mouseMove(popup, QPoint(2, 2));
    const QImage idle = SearchTestHelper::render(popup).copy(link);
    QTest::mouseMove(popup, link.center());
    QTest::mousePress(popup, Qt::LeftButton, Qt::NoModifier, link.center());
    const QImage pressedHovered = SearchTestHelper::render(popup).copy(link);
    QTest::mouseMove(popup, QPoint(2, 2));
    const QImage pressedOutside = SearchTestHelper::render(popup).copy(link);
    QVERIFY(idle != pressedOutside);
    QCOMPARE(pressedOutside, pressedHovered);

    QSignalSpy showAll(popup, &pdf::PDFAppSearchPopup::showAllRequested);
    QTest::mouseRelease(popup, Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
    QCOMPARE(showAll.size(), 0);
    QVERIFY(popup->isOpen());
    QCOMPARE(SearchTestHelper::render(popup).copy(link), idle);
}

void AppSearchTest::popupKeysWithoutPopup()
{
    SearchFixture fixture;
    pdf::PDFAppSearchController* controller = fixture.controller();
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.data()));
    fixture.field()->setFocus(Qt::OtherFocusReason);
    QVERIFY(fixture.field()->hasFocus());

    // Down in an empty field opens nothing
    QTest::keyClick(fixture.field(), Qt::Key_Down);
    QVERIFY(!controller->isPopupOpen());

    // Down right after typing shows the results of the typed text first (the
    // current row stays the first one)
    fixture.type(QStringLiteral("mer"));
    QVERIFY(controller->isPopupOpen());
    QCOMPARE(fixture.popup()->getResults().text, QStringLiteral("mer"));
    QCOMPARE(fixture.popup()->getCurrentRow(), 0);
    QTest::keyClicks(fixture.field(), QStringLiteral("ge"));
    QVERIFY(controller->isSearchPending());
    QTest::keyClick(fixture.field(), Qt::Key_Down);
    QVERIFY(!controller->isSearchPending());
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QCOMPARE(popup->getResults().text, QStringLiteral("merge"));

    // Another text starts at its first result, the arrow has not moved it
    QCOMPARE(popup->getCurrentRow(), 0);
    QVERIFY(popup->getRowCount() > 1);
    QTest::keyClick(fixture.field(), Qt::Key_Down);
    QCOMPARE(popup->getCurrentRow(), 1);

    // Page keys and Up without the popup do nothing (the field keeps the text)
    QTest::keyClick(fixture.field(), Qt::Key_Escape);
    QVERIFY(!controller->isPopupOpen());
    for (const Qt::Key key : { Qt::Key_PageDown, Qt::Key_PageUp, Qt::Key_Up })
    {
        QTest::keyClick(fixture.field(), key);
        QVERIFY(!controller->isPopupOpen());
        QVERIFY(!controller->isSearchPending());
        QCOMPARE(fixture.field()->text(), QStringLiteral("merge"));
    }
}

void AppSearchTest::popupStartsAtFirstResult()
{
    // Enter opens the best result of the typed text, never the result of an older search, which is in the new results
    // too: the page About is the first result of "about" and one of the next results of "version"
    const QString aboutKey = pdf::PDFAppRoutes::about().toString();
    auto findRow = [&aboutKey](const pdf::PDFAppSearchPopup* popup)
    {
        for (int row = 0; row < popup->getRowCount(); ++row)
        {
            if (popup->getRowResult(row)->group == pdf::PDFAppSearchGroup::Pages && popup->getRowResult(row)->key == aboutKey)
            {
                return row;
            }
        }
        return -1;
    };

    for (const bool isClosed : { false, true })
    {
        SearchFixture fixture;
        fixture.type(QStringLiteral("about"));
        QVERIFY(fixture.controller()->isPopupOpen());
        QCOMPARE(findRow(fixture.popup()), 0);
        QCOMPARE(fixture.popup()->getCurrentRow(), 0);

        if (isClosed)
        {
            QTest::keyClick(fixture.field(), Qt::Key_Escape);
            QVERIFY(!fixture.controller()->isPopupOpen());
        }
        fixture.type(QStringLiteral("version"));
        QVERIFY(fixture.controller()->isPopupOpen());
        QVERIFY(findRow(fixture.popup()) > 0);
        QCOMPARE(fixture.popup()->getCurrentRow(), 0);

        // The same text in a popup opened again: the choice of the last time is forgotten
        QTest::keyClick(fixture.field(), Qt::Key_Down);
        QCOMPARE(fixture.popup()->getCurrentRow(), 1);
        fixture.controller()->closePopup();
        QTest::keyClick(fixture.field(), Qt::Key_Down);
        QVERIFY(fixture.controller()->isPopupOpen());
        QCOMPARE(fixture.popup()->getResults().text, QStringLiteral("version"));
        QCOMPARE(fixture.popup()->getCurrentRow(), 0);
    }
}

void AppSearchTest::popupEventsOnce()
{
    // While the popup is open, the controller filters the field and its window, and
    // a filter of the application of its own takes only the presses outside: an
    // event of the field reaches the controller once (a change of the language
    // searched twice). The files of Recent are read and normalized once per
    // opening of the popup, not for each typed text.
    SearchFixture fixture;
    const QString document = QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Quarterly report.pdf"));
    fixture.addRecent({ document, QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Other.pdf")) });
    fixture.type(QStringLiteral("quarterly"));
    pdf::PDFAppSearchController* controller = fixture.controller();
    QVERIFY(controller->isPopupOpen());
    QCOMPARE(controller->getDataLoadCount(), 1);
    const int searches = controller->getSearchCount();
    QVERIFY(searches >= 1);
    QString key;
    for (const pdf::PDFRecentFile& file : fixture.context->getRecent().getFiles())
    {
        key = file.path.contains(QStringLiteral("Quarterly")) ? file.path : key;
    }
    QVERIFY(!key.isEmpty());
    QVERIFY(controller->getPopup()->getResults().findResult(pdf::PDFAppSearchGroup::Documents, key));

    // A change of the language searches once
    QEvent languageChange(QEvent::LanguageChange);
    QCoreApplication::sendEvent(fixture.field(), &languageChange);
    QCOMPARE(controller->getSearchCount(), searches + 1);

    // A pending search is done once
    QTest::keyClicks(fixture.field(), QStringLiteral(" rep"));
    QVERIFY(controller->isSearchPending());
    QCOMPARE(controller->getSearchCount(), searches + 1);
    controller->updateSearch();
    QCOMPARE(controller->getSearchCount(), searches + 2);
    QCOMPARE(controller->getPopup()->getResults().getCount(pdf::PDFAppSearchGroup::Documents), 1);

    // More typing uses the data read at the opening
    for (int i = 0; i < 5; ++i)
    {
        QTest::keyClick(fixture.field(), Qt::Key_Backspace);
        controller->updateSearch();
    }
    QCOMPARE(controller->getDataLoadCount(), 1);
    QCOMPARE(controller->getSearchCount(), searches + 7);

    // A key, which the controller does not take (Up in the open popup is taken, Left
    // is not), goes on to the field once: the cursor moves by one character
    fixture.field()->end(false);
    const int cursor = fixture.field()->cursorPosition();
    QTest::keyClick(fixture.field(), Qt::Key_Left);
    QCOMPARE(fixture.field()->cursorPosition(), cursor - 1);
    QVERIFY(controller->isPopupOpen());

    // A resize of the window places the popup once more below the field (the popup
    // stays below the field), a press outside closes it once
    fixture.window->resize(1300, 900);
    SearchFixture::settle();
    QVERIFY(controller->isPopupOpen());
    QWidget* popup = controller->getPopup();
    const QPoint fieldBottom = fixture.field()->mapTo(fixture.window.data(), QPoint(0, fixture.field()->height()));
    QVERIFY2(qAbs(popup->geometry().top() - fieldBottom.y()) <= 20, qPrintable(QStringLiteral("%1 / %2").arg(popup->geometry().top()).arg(fieldBottom.y())));
    QWidget* header = fixture.homeTab()->getHeader()->getTitleLabel();
    QTest::mousePress(header, Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
    QTest::mouseRelease(header, Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
    QVERIFY(!controller->isPopupOpen());

    // The next opening reads the data again (never stale data)
    fixture.type(QStringLiteral("other"));
    QVERIFY(controller->isPopupOpen());
    QCOMPARE(controller->getDataLoadCount(), 2);
    controller->closePopup();
}

void AppSearchTest::preparedDocumentFields()
{
    // The fields of a search item are normalized once (PDFSearchField::prepare); a
    // prepared field matches as an unprepared one, a field of other texts is split
    pdf::PDFSearchField field({ QStringLiteral("Quarterly Report"), QStringLiteral("Čtvrtletní zpráva") }, 100, 90, 60, true);
    QVERIFY(!field.isPrepared());
    field.prepare();
    QVERIFY(field.isPrepared());
    QCOMPARE(field.words.size(), size_t(2));
    QCOMPARE(field.words[0], QStringList({ QStringLiteral("quarterly"), QStringLiteral("report") }));
    QCOMPARE(field.words[1], pdf::PDFSearchQuery::splitWords(QStringLiteral("Čtvrtletní zpráva")));
    pdf::PDFSearchField unprepared({ QStringLiteral("Quarterly Report"), QStringLiteral("Čtvrtletní zpráva") }, 100, 90, 60, true);
    for (const QString& text : { QStringLiteral("quarterly"), QStringLiteral("report quart"), QStringLiteral("ctvrtletni"), QStringLiteral("quartrely"), QStringLiteral("missing"), QStringLiteral("quarterly report") })
    {
        const pdf::PDFSearchQuery query(text);
        const std::optional<pdf::PDFSearchFieldMatch> prepared = query.match({ field });
        const std::optional<pdf::PDFSearchFieldMatch> plain = query.match({ unprepared });
        QCOMPARE(prepared.has_value(), plain.has_value());
        if (prepared)
        {
            QCOMPARE(prepared->score, plain->score);
            QCOMPARE(prepared->weakestField, plain->weakestField);
            QCOMPARE(prepared->weakestText, plain->weakestText);
        }
    }

    // A field changed after its preparation (other count of the texts) is split again
    field.texts << QStringLiteral("Extra");
    QVERIFY(!field.isPrepared());
    QVERIFY(pdf::PDFSearchQuery(QStringLiteral("extra")).match({ field }).has_value());

    // The data of the context prepare the files of Recent; data filled by hand
    // (not prepared, or prepared for other files) give the same results
    SearchFixture fixture;
    QStringList paths;
    for (int i = 0; i < 40; ++i)
    {
        paths << QDir::temp().filePath(QStringLiteral("pdf4qt-search-test/Folder %1/Report %2.pdf").arg(i % 4).arg(i));
    }
    fixture.addRecent(paths);
    const pdf::PDFAppSearchData data = pdf::PDFAppSearchData::load(fixture.context.get());
    QVERIFY(data.recentFiles.size() >= 10);
    QCOMPARE(data.documentFields.size(), data.recentFiles.size());
    for (const std::vector<pdf::PDFSearchField>& fields : data.documentFields)
    {
        QCOMPARE(fields.size(), size_t(2));
        QVERIFY(fields[0].isPrepared() && fields[1].isPrepared());
        QVERIFY(fields[0].isTitle);
    }

    pdf::PDFAppSearchData plain;
    plain.recentFiles = data.recentFiles;
    pdf::PDFAppSearchData stale;
    stale.recentFiles = data.recentFiles;
    stale.prepareDocuments();
    stale.documentFields.resize(3);
    pdf::PDFAppSearchData prepared;
    prepared.recentFiles = data.recentFiles;
    prepared.prepareDocuments();
    QCOMPARE(prepared.documentFields.size(), data.recentFiles.size());

    const pdf::PDFAppSearchEngine engine;
    for (const QString& text : { QStringLiteral("report 3"), QStringLiteral("folder 2"), QStringLiteral("reprot"), QStringLiteral("pdf4qt search"), QStringLiteral("none at all") })
    {
        const pdf::PDFAppSearchResults first = engine.search(text, prepared);
        for (const pdf::PDFAppSearchData* other : { static_cast<const pdf::PDFAppSearchData*>(&plain), static_cast<const pdf::PDFAppSearchData*>(&stale), &data })
        {
            const pdf::PDFAppSearchResults second = engine.search(text, *other);
            QCOMPARE(second.getCount(pdf::PDFAppSearchGroup::Documents), first.getCount(pdf::PDFAppSearchGroup::Documents));
            const pdf::PDFAppSearchGroupResults* firstGroup = first.getGroup(pdf::PDFAppSearchGroup::Documents);
            const pdf::PDFAppSearchGroupResults* secondGroup = second.getGroup(pdf::PDFAppSearchGroup::Documents);
            QVERIFY(firstGroup && secondGroup);
            QCOMPARE(secondGroup->results.size(), firstGroup->results.size());
            for (size_t i = 0; i < firstGroup->results.size(); ++i)
            {
                QCOMPARE(secondGroup->results[i].key, firstGroup->results[i].key);
                QCOMPARE(secondGroup->results[i].score, firstGroup->results[i].score);
            }
        }
    }
}

void AppSearchTest::popupPressOnWindow()
{
    // Presses delivered by the window of the system (QWindow first, then the
    // widget): a press on the popup keeps it, a press outside closes it
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup && popup->isOpen());
    QWindow* window = fixture.window->windowHandle();
    QVERIFY(window);

    const pdf::PDFAppSearchPopup::Item& header = popup->getItems().front();
    QCOMPARE(header.kind, pdf::PDFAppSearchPopup::Item::Kind::GroupHeader);
    const QPoint onHeader = popup->mapTo(fixture.window, header.rect.center());
    QCOMPARE(fixture.window->childAt(onHeader), static_cast<QWidget*>(popup));
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, onHeader);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, onHeader);
    SearchFixture::settle();
    QVERIFY(fixture.controller()->isPopupOpen());

    pdf::PDFAppFooter* footer = fixture.homeTab()->getFooter();
    const QPoint onFooter = footer->mapTo(fixture.window, QPoint(footer->width() / 2, footer->height() / 2));
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, onFooter);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, onFooter);
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());
}

void AppSearchTest::controllerEdgeCases()
{
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchController* controller = fixture.controller();
    QVERIFY(controller->isPopupOpen());

    // A timer of another owner is not the timer of the search
    QTimerEvent foreignTimer(123456);
    QCoreApplication::sendEvent(controller, &foreignTimer);
    QVERIFY(controller->isPopupOpen());
    QVERIFY(!controller->isSearchPending());

    // A disabled command is not run; an empty path is not opened
    const int tabs = fixture.window->getTabs().size();
    QAction* action = fixture.window->getCommandAction(pdf::PDFAppCommands::newTab());
    QVERIFY(action);
    action->setEnabled(false);
    QVERIFY(!pdf::PDFAppSearchActions::runCommand(fixture.field(), pdf::PDFAppCommands::newTab()));
    QCOMPARE(fixture.window->getTabs().size(), tabs);
    action->setEnabled(true);
    QVERIFY(pdf::PDFAppSearchActions::runCommand(fixture.field(), pdf::PDFAppCommands::newTab()));
    SearchFixture::settle();
    QCOMPARE(fixture.window->getTabs().size(), tabs + 1);

    // The field of the hidden tab (with its text) opens no popup
    QVERIFY(!fixture.field()->isVisible());
    QVERIFY(!fixture.field()->text().isEmpty());
    controller->updateSearch();
    QVERIFY(!controller->isPopupOpen());

    const int requested = fixture.window->getRequestedFiles().size();
    QVERIFY(!pdf::PDFAppSearchActions::openDocument(fixture.field(), QString()));
    QCOMPARE(fixture.window->getRequestedFiles().size(), requested);
}

void AppSearchTest::pageDeletedByRouteReplaced()
{
    // A slot of routeReplaced deletes the page (a navigation of the application):
    // the filter stops, titleChanged is not emitted by a deleted page
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=sign"));
    QPointer<pdf::PDFAppSearchPage> page = fixture.searchPage();
    QVERIFY(page);
    int titleChanges = 0;
    QObject::connect(page.data(), &pdf::PDFAppPage::titleChanged, page.data(), [&titleChanges]() { ++titleChanges; });
    QObject::connect(page.data(), &pdf::PDFAppPage::routeReplaced, page.data(), [page]() { pdftest::AppDocumentFixture::deleteNow(page.data()); });
    page->setGroupFilter(pdf::PDFAppSearchGroup::Tools);
    QVERIFY(!page);
    QCOMPARE(titleChanges, 0);
    SearchFixture::settle();
}

void AppSearchTest::popupHelpKey()
{
    // F1 in the field of the header with the popup open: the topic of the page below it,
    // the popup (a child of the window) does not stay over the manual
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/recent"));
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    pdf::PDFAppTab* home = fixture.homeTab();
    pdf::PDFAppSearchController* controller = fixture.controller();
    pdf::PDFAppSearchPopup* popup = fixture.popup();

    QTest::keyClick(fixture.field(), Qt::Key_F1);
    fixture.settle();
    QVERIFY(fixture.window->findHelpTab());
    QCOMPARE(fixture.currentTab(), fixture.window->findHelpTab());
    QCOMPARE(fixture.currentTab()->getHistory().getCurrentEntry()->route, pdf::PDFAppRoutes::help(QStringLiteral("recent-files")));
    QVERIFY(!controller->isPopupOpen());
    QVERIFY(!popup->isVisible());
    QCOMPARE(home->getPage()->getRoute().getSegment(0), QStringLiteral("recent"));
}

void AppSearchTest::popupControlEnter()
{
    // Ctrl+Enter of the field opens the page of all results of the text (the same
    // as the link Show all n results), Enter keeps opening the current result
    SearchFixture fixture;
    fixture.type(QStringLiteral("sign"));
    QVERIFY(fixture.controller()->isPopupOpen());
    QVERIFY(fixture.popup()->getCurrentResult());

    // Ctrl+Enter is not a shortcut of the window, while the field uses it
    QKeyEvent shortcutOverride(QEvent::ShortcutOverride, Qt::Key_Return, Qt::ControlModifier);
    shortcutOverride.ignore();
    QCoreApplication::sendEvent(fixture.field(), &shortcutOverride);
    QVERIFY(shortcutOverride.isAccepted());

    // The controller handles the key itself (the field does not get it, so its
    // returnPressed never asks for the page a second time)
    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    QSignalSpy requested(fixture.controller(), &pdf::PDFAppSearchController::navigationRequested);
    QSignalSpy returnPressed(fixture.field(), &QLineEdit::returnPressed);
    QTest::keyClick(fixture.field(), Qt::Key_Return, Qt::ControlModifier);
    SearchFixture::settle();
    QCOMPARE(requested.size(), 1);
    QCOMPARE(requested.front().at(0).value<pdf::PDFAppRoute>(), pdf::PDFAppRoutes::search(QStringLiteral("sign")));
    QVERIFY(returnPressed.isEmpty());
    QVERIFY(!fixture.controller()->isPopupOpen());
    QCOMPARE(navigated.size(), 1);
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), pdf::PDFAppRoutes::search(QStringLiteral("sign")));
    QVERIFY(fixture.searchPage());
    QCOMPARE(fixture.searchPage()->getSearchText(), QStringLiteral("sign"));

    // The Enter of the keypad
    fixture.window->activateTab(fixture.homeTab());
    fixture.navigate(QStringLiteral("/home"));
    fixture.type(QStringLiteral("merge"));
    QVERIFY(fixture.controller()->isPopupOpen());
    navigated.clear();
    requested.clear();
    QTest::keyClick(fixture.field(), Qt::Key_Enter, Qt::ControlModifier | Qt::KeypadModifier);
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());
    QCOMPARE(requested.size(), 1);
    QCOMPARE(navigated.size(), 1);
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), pdf::PDFAppRoutes::search(QStringLiteral("merge")));

    // A pending search (Ctrl+Enter right after typing): the typed text, no popup afterwards
    fixture.navigate(QStringLiteral("/home"));
    fixture.window->activateTab(fixture.homeTab());
    fixture.field()->setFocus(Qt::OtherFocusReason);
    fixture.field()->clear();
    QTest::keyClicks(fixture.field(), QStringLiteral("timestamp"));
    QVERIFY(fixture.controller()->isSearchPending());
    navigated.clear();
    requested.clear();
    QTest::keyClick(fixture.field(), Qt::Key_Return, Qt::ControlModifier);
    QCOMPARE(requested.size(), 1);
    QVERIFY(!fixture.controller()->isSearchPending());
    QVERIFY(!fixture.controller()->isPopupOpen());
    SearchFixture::settle();
    QVERIFY(!fixture.controller()->isPopupOpen());
    QCOMPARE(navigated.size(), 1);
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), pdf::PDFAppRoutes::search(QStringLiteral("timestamp")));

    // An empty (or blank) text does nothing, also the field does not ask for the page
    fixture.navigate(QStringLiteral("/home"));
    for (const QString& text : { QString(), QStringLiteral("   ") })
    {
        fixture.field()->setFocus(Qt::OtherFocusReason);
        fixture.field()->setText(text);
        navigated.clear();
        requested.clear();
        returnPressed.clear();
        QTest::keyClick(fixture.field(), Qt::Key_Return, Qt::ControlModifier);
        QTest::keyClick(fixture.field(), Qt::Key_Enter, Qt::ControlModifier | Qt::KeypadModifier);
        SearchFixture::settle();
        QVERIFY(navigated.isEmpty());
        QVERIFY(requested.isEmpty());
        QVERIFY(returnPressed.isEmpty());
        QVERIFY(!fixture.controller()->isPopupOpen());
        QCOMPARE(fixture.currentTab()->getHistory().getCurrentEntry()->route.toString(), QStringLiteral("/home"));
    }

    // Enter still opens the current result
    fixture.type(QStringLiteral("merge"));
    QVERIFY(fixture.popup()->getCurrentResult());
    const pdf::PDFAppSearchResult result = *fixture.popup()->getCurrentResult();
    navigated.clear();
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QCOMPARE(navigated.size(), 1);
    QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>(), result.route);
    QVERIFY(!fixture.searchPage());

    // The window deleted from the navigation of Ctrl+Enter: nothing touches the deleted objects
    fixture.navigate(QStringLiteral("/home"));
    fixture.type(QStringLiteral("sign"));
    QPointer<pdf::PDFAppSearchController> controller = fixture.controller();
    QObject::connect(fixture.navigator(), &pdf::PDFAppNavigator::navigated, fixture.window.data(), [window = fixture.window]() { pdftest::AppDocumentFixture::deleteLater(window.data()); });
    QTest::keyClick(fixture.field(), Qt::Key_Return, Qt::ControlModifier);
    SearchFixture::settle();
    QVERIFY(!fixture.window);
    QVERIFY(!controller);
}

void AppSearchTest::popupFooterHints()
{
    // The footer of 285:2519: ↑↓ navigate · Enter open · Ctrl Enter show all · Esc close, the gaps 12
#if !defined(Q_OS_MACOS)
    QCOMPARE(pdf::PDFAppSearchPainter::getShowAllKeys(), QStringList({ QStringLiteral("Ctrl"), QStringLiteral("Enter") }));
#endif
    QCOMPARE(pdf::PDFAppSearchPainter::getShowAllKeys().size(), 2);
    QCOMPARE(pdf::PDFAppSearchPainter::getShowAllKeys().last(), pdf::PDFAppSearchPainter::getEnterKeyText());

    for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
    {
        QApplication::setLayoutDirection(direction);
        SearchFixture fixture;
        fixture.type(QStringLiteral("sign"));
        pdf::PDFAppSearchPopup* popup = fixture.popup();
        QVERIFY(popup && popup->isOpen());
        QCOMPARE(popup->width(), 560);
        QCOMPARE(popup->getVisibleHintCount(), 4);
        QCOMPARE(popup->getHintText(0), QStringLiteral("↑ ↓ navigate"));
        QCOMPARE(popup->getHintText(1), QStringLiteral("Enter open"));
        QCOMPARE(popup->getHintText(2), pdf::PDFAppSearchPainter::getShowAllKeys().join(QLatin1Char(' ')) + QStringLiteral(" show all"));
        QCOMPARE(popup->getHintText(3), QStringLiteral("Esc close"));
        QVERIFY(popup->getHintText(4).isEmpty());
        QVERIFY(popup->getHintText(-1).isEmpty());
        QVERIFY(popup->getHintRect(4).isNull());
        QVERIFY(popup->getHintRect(-1).isNull());

        // The hints in a row from the leading edge (16 from the border), the gaps 12, the link at the trailing edge
        const bool isRightToLeft = direction == Qt::RightToLeft;
        const QRect link = popup->getShowAllRect();
        const int footerTop = popup->height() - 1 - pdf::PDFAppSearchPainter::FOOTER_HEIGHT;
        for (int i = 0; i < popup->getVisibleHintCount(); ++i)
        {
            const QRect hint = popup->getHintRect(i);
            QCOMPARE(hint.top(), footerTop);
            QCOMPARE(hint.height(), pdf::PDFAppSearchPainter::FOOTER_HEIGHT);
            QVERIFY(!hint.intersects(link));
            if (i == 0)
            {
                QCOMPARE(isRightToLeft ? popup->width() - 1 - hint.right() : hint.left(), 1 + 16);
            }
            else
            {
                const QRect previous = popup->getHintRect(i - 1);
                QCOMPARE(isRightToLeft ? previous.left() - hint.right() - 1 : hint.left() - previous.right() - 1, 12);
            }
        }
        const QRect last = popup->getHintRect(3);
        QVERIFY(isRightToLeft ? last.left() - link.right() - 1 >= 12 : link.left() - last.right() - 1 >= 12);

        // The key cap Ctrl: its border at the leading edge of the hint, bg/subtle inside, both themes
        const QRect hint = popup->getHintRect(2);
        const int borderX = isRightToLeft ? hint.right() : hint.left();
        const int insideX = isRightToLeft ? hint.right() - 3 : hint.left() + 3;
        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            SearchFixture::settle();
            for (const qreal ratio : { 1.0, 2.0 })
            {
                const QImage image = SearchTestHelper::render(popup, ratio);
                const QColor subtle = SearchTestHelper::token(pdf::PDFThemeColors::BgSubtle);
                const QColor border = SearchTestHelper::blend(SearchTestHelper::token(pdf::PDFThemeColors::BorderDefault), subtle);
                QVERIFY2(SearchTestHelper::isClose(SearchTestHelper::pixel(image, QPoint(borderX, hint.center().y())), border, 8),
                         qPrintable(SearchTestHelper::pixel(image, QPoint(borderX, hint.center().y())).name()));
                QVERIFY(SearchTestHelper::isClose(SearchTestHelper::pixel(image, QPoint(insideX, hint.center().y())), subtle));
                QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
            }
        }
    }
    QApplication::setLayoutDirection(Qt::LeftToRight);

    // The minimal window 720 x 480 and a narrow window: the hints, which fit, never reach the link
    SearchFixture fixture(QString(), QSize(720, 480));
    fixture.window->resize(720, 480);
    SearchFixture::settle();
    fixture.type(QStringLiteral("sign"));
    pdf::PDFAppSearchPopup* popup = fixture.popup();
    QVERIFY(popup->isOpen());
    QVERIFY(popup->getVisibleHintCount() >= 3);
    for (int i = 0; i < popup->getVisibleHintCount(); ++i)
    {
        QVERIFY(popup->rect().contains(popup->getHintRect(i)));
        QVERIFY(popup->getHintRect(i).right() + 12 < popup->getShowAllRect().left());
    }

    QWidget narrow;
    narrow.resize(300, 480);
    narrow.show();
    QVERIFY(QTest::qWaitForWindowExposed(&narrow));
    pdf::PDFAppSearchPopup* narrowPopup = new pdf::PDFAppSearchPopup(&narrow);
    narrowPopup->setResults(popup->getResults());
    narrowPopup->placeBelow(QRect(200, 10, 90, 32));
    narrowPopup->open();
    QVERIFY(narrowPopup->getVisibleHintCount() < 4);
    QVERIFY(narrowPopup->getHintRect(3).isNull());
    for (int i = 0; i < narrowPopup->getVisibleHintCount(); ++i)
    {
        QVERIFY(narrowPopup->getHintRect(i).right() + 12 < narrowPopup->getShowAllRect().left());
    }
}

void AppSearchTest::pageKeyboardShowAll()
{
    // The side column Keyboard of the page: Ctrl Enter "Show all results" after Enter
    for (const QSize& size : { QSize(1440, 977), QSize(720, 480) })
    {
        for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
        {
            QApplication::setLayoutDirection(direction);
            SearchFixture fixture(QString(), size);
            fixture.window->resize(size);
            fixture.navigate(QStringLiteral("/search?q=sign"));
            QVERIFY(fixture.searchPage());
            QWidget* card = fixture.searchPage()->findChild<QWidget*>(QStringLiteral("searchKeyboardCard"));
            QVERIFY(card);
            const QList<QWidget*> rows = card->findChildren<QWidget*>(QStringLiteral("searchKeyRow"));
            QCOMPARE(rows.size(), 5);

            QStringList labels;
            for (QWidget* row : rows)
            {
                const QList<QLabel*> rowLabels = row->findChildren<QLabel*>();
                QCOMPARE(rowLabels.size(), 1);
                labels << rowLabels.front()->text();
            }
            QCOMPARE(labels, QStringList({ QStringLiteral("Search everywhere"), QStringLiteral("Move between results"), QStringLiteral("Open the selected result"),
                                           QStringLiteral("Show all results"), QStringLiteral("Clear the search") }));

            QWidget* row = rows[3];
            QStringList keys;
            const QList<pdf::PDFAppKeyCap*> keyCaps = row->findChildren<pdf::PDFAppKeyCap*>();
            for (const pdf::PDFAppKeyCap* keyCap : keyCaps)
            {
                keys << keyCap->getText();
            }
            QCOMPARE(keys, pdf::PDFAppSearchPainter::getShowAllKeys());

            // The key caps in the column of 84 at the leading side, the text after them, inside of the card
            QLabel* label = row->findChild<QLabel*>();
            QVERIFY(label->width() > 0);
            QVERIFY(row->width() <= card->width());
            for (const pdf::PDFAppKeyCap* keyCap : keyCaps)
            {
                const QRect capRect(keyCap->mapTo(row, QPoint(0, 0)), keyCap->size());
                QVERIFY(row->rect().contains(capRect));
                if (direction == Qt::LeftToRight)
                {
                    QVERIFY(capRect.right() < 84);
                    QVERIFY(capRect.right() < label->geometry().left());
                }
                else
                {
                    QVERIFY(capRect.left() >= row->width() - 84);
                    QVERIFY(capRect.left() > label->geometry().right());
                }
            }

            // Both themes without the leak color
            for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
            {
                pdf::PDFThemeManager::getInstance()->setScheme(scheme);
                SearchFixture::settle();
                QCOMPARE(SearchTestHelper::countLeakPixels(SearchTestHelper::render(card)), 0);
            }
        }
    }
    QApplication::setLayoutDirection(Qt::LeftToRight);
}

// ------------------------------------------------- the pages of the application

void AppSearchTest::pagesOfRouteTable()
{
    // Every route of the table is a page of the search, or it is left out with a reason:
    // a new page of the application is never forgotten
    const std::vector<pdf::PDFAppSearchablePage> pages = pdf::PDFAppSearchPageCatalog::getPages(pdf::PDFAppToolCollections::merge({}));
    QStringList offeredPatterns;
    QStringList offeredRoutes;
    for (const pdf::PDFAppSearchablePage& page : pages)
    {
        offeredPatterns << page.pattern;
        offeredRoutes << page.route.toString();
    }

    const pdf::PDFAppRouteTable table = pdf::PDFAppRouteTable::createDefault();
    QVERIFY(!table.getEntries().empty());
    for (const pdf::PDFAppRouteEntry& entry : table.getEntries())
    {
        const bool isOffered = offeredPatterns.contains(entry.pattern);
        const bool isLeftOut = pdf::PDFAppSearchPageCatalog::isLeftOut(entry.pattern);
        QVERIFY2(isOffered != isLeftOut, qPrintable(QStringLiteral("%1: offered %2, left out %3").arg(entry.pattern).arg(isOffered).arg(isLeftOut)));
    }
    for (const pdf::PDFAppSearchLeftOutRoute& route : pdf::PDFAppSearchPageCatalog::getLeftOutRoutes())
    {
        QVERIFY2(table.findEntry(QString::fromLatin1(route.pattern)), route.pattern);
        QVERIFY2(QString::fromLatin1(route.reason).size() > 10, route.pattern);
    }

    // Every item of the navigation, with the icon of the item
    for (int i = int(pdf::PDFAppNavItem::Home); i <= int(pdf::PDFAppNavItem::Settings); ++i)
    {
        const pdf::PDFAppNavItem item = static_cast<pdf::PDFAppNavItem>(i);
        const qsizetype index = offeredRoutes.indexOf(pdf::PDFAppSidebar::getRoute(item).toString());
        QVERIFY2(index >= 0, qPrintable(pdf::PDFAppSidebar::getRoute(item).toString()));
        QCOMPARE(pages[size_t(index)].iconName, pdf::PDFAppSidebar::getIconName(item));
    }
    QVERIFY(pdf::PDFAppSidebar::getIconName(pdf::PDFAppNavItem::None).isEmpty());

    // Every section of Settings the route accepts, with the icon of its navigation
    const QStringList sections = table.findEntry(QStringLiteral("/settings/{section}"))->parameters.at(QStringLiteral("section")).getOptions();
    QCOMPARE(sections.size(), 10);
    for (const QString& section : sections)
    {
        const pdf::PDFAppSettingsSectionInfo* info = pdf::PDFAppSettingsSectionRegistry::findSection(section);
        QVERIFY2(info, qPrintable(section));
        const auto page = std::find_if(pages.cbegin(), pages.cend(), [&section](const pdf::PDFAppSearchablePage& candidate)
                                       { return candidate.pattern == QLatin1String("/settings/{section}") && candidate.route == pdf::PDFAppRoutes::settings(section); });
        QVERIFY2(page != pages.cend(), qPrintable(section));
        QCOMPARE(page->title, info->getTitle());
        QCOMPARE(page->iconName, info->iconName);
    }

    // Every page has its words: a subtitle, keywords and an icon that exists
    for (const pdf::PDFAppSearchablePage& page : pages)
    {
        const QString route = page.route.toString();
        QVERIFY2(page.route.isValid(), qPrintable(page.pattern));
        QVERIFY2(!page.title.isEmpty() && page.titles.contains(page.title), qPrintable(route));
        QVERIFY2(!page.subtitle.isEmpty(), qPrintable(route));
        QVERIFY2(!page.keywords.isEmpty(), qPrintable(route));
        QVERIFY2(pdf::PDFThemeIcons::hasIcon(page.iconName), qPrintable(route));
    }
}

void AppSearchTest::pagesFound_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("route");
    QTest::addColumn<QString>("title");

    // Each page by its title and by a word a user would type
    const auto add = [](const char* titleText, const char* route, std::initializer_list<const char*> keywords)
    {
        QTest::newRow(titleText) << QString::fromUtf8(titleText) << QString::fromLatin1(route) << QString::fromUtf8(titleText);
        for (const char* keyword : keywords)
        {
            QTest::newRow(qPrintable(QStringLiteral("%1 by %2").arg(QString::fromUtf8(titleText), QString::fromUtf8(keyword)))) << QString::fromUtf8(keyword) << QString::fromLatin1(route) << QString::fromUtf8(titleText);
        }
    };
    add("Home", "/home", { "start page", "open-source" });
    add("Open", "/open", { "browse", "folder" });
    add("Recent", "/recent", { "history", "last files" });
    add("Tools", "/tools", { "catalog", "category" });
    add("Manage collections", "/tools/collections/prepare-for-sharing", { "workflow", "tool collections" });
    add("New tool collection", "/tools/collections/new", { "create collection" });
    add("Prepare for sharing", "/tools?collection=prepare-for-sharing", { });
#ifndef PDF4QT_NO_MCP
    add("AI", "/ai", { "mcp", "assistant" });
#endif
    add("What's New", "/whats-new", { "release notes", "whats new", "changelog" });
    add("About", "/about", { "version", "license", "libraries" });
    add("Third-party libraries", "/about#third-party", { "licenses" });
    add("Support", "/support", { "bug", "issue", "help", "feature request", "discussion", "community" });
    add("Sponsor", "/sponsor", { "donate" });
    add("Settings", "/settings/general", { "preferences", "options" });
    add("General", "/settings/general", { "appearance" });
    add("Viewing", "/settings/viewing", { "magnifier" });
    add("Color modes", "/settings/color-modes", { "night" });
    add("Editing", "/settings/editing", { "undo" });
    add("Security", "/settings/security", { "certificates" });
#ifndef PDF4QT_NO_SPEECH
    add("Speech", "/settings/speech", { "text to speech" });
#endif
    add("Shortcuts", "/settings/shortcuts", { "keyboard", "keys", "hotkeys" });
    add("Color management", "/settings/color-management", { "icc" });
    add("Advanced", "/settings/advanced", { "developer", "cache" });
    add("Storage", "/settings/storage", { "database", "backup" });
}

void AppSearchTest::pagesFound()
{
    QFETCH(QString, text);
    QFETCH(QString, route);
    QFETCH(QString, title);

    pdf::PDFAppSearchData data;
    data.toolCollections = pdf::PDFAppToolCollections::merge({});
    const pdf::PDFAppSearchResults results = pdf::PDFAppSearchEngine().search(text, data);
    const pdf::PDFAppSearchResult* result = results.findResult(pdf::PDFAppSearchGroup::Pages, route);
    QVERIFY(result);
    QCOMPARE(result->title, title);
    QCOMPARE(result->route.toString(), route);
    QCOMPARE(result->action, pdf::PDFAppSearchResult::Action::Navigate);
    QVERIFY(!result->subtitle.isEmpty());
    if (text == title)
    {
        // The exact title is the best page
        QCOMPARE(results.getGroup(pdf::PDFAppSearchGroup::Pages)->results.front().key, route);
        QVERIFY(result->isExactTitle);
    }
}

void AppSearchTest::pagesOpenTheirPage()
{
    // Each result opens a page of the Home tab, which has the title and the subtitle of the result
    SearchFixture fixture;
    const pdf::PDFAppSearchData data = pdf::PDFAppSearchData::load(fixture.context.get());
    QCOMPARE(int(data.toolCollections.size()), 7);

    QSignalSpy navigated(fixture.navigator(), &pdf::PDFAppNavigator::navigated);
    for (const pdf::PDFAppSearchablePage& page : pdf::PDFAppSearchPageCatalog::getPages(data.toolCollections))
    {
        const QString route = page.route.toString();
        navigated.clear();
        fixture.navigate(route);
        QVERIFY2(!navigated.isEmpty(), qPrintable(route));
        QVERIFY2(!navigated.last().at(2).toBool(), qPrintable(route));
        QCOMPARE(navigated.last().at(1).value<pdf::PDFAppRoute>().toString(), route);
        QCOMPARE(fixture.currentTab(), static_cast<pdf::PDFAppTab*>(fixture.homeTab()));

        const pdf::PDFAppPage* shown = fixture.currentPage();
        QVERIFY2(shown, qPrintable(route));
        if (const pdf::PDFAppSettingsPage* settings = qobject_cast<const pdf::PDFAppSettingsPage*>(shown))
        {
            if (page.pattern == QLatin1String("/settings/{section}"))
            {
                QCOMPARE(page.title, settings->getSectionHeader()->getTitleLabel()->text());
                QCOMPARE(page.subtitle, QStringLiteral("Settings · ") + settings->getSectionHeader()->getSubtitleLabel()->text());
            }
            else
            {
                QCOMPARE(page.title, QStringLiteral("Settings"));
            }
            continue;
        }

        if (page.route.getQueryItems().isEmpty() && page.route.getFragment().isEmpty())
        {
            QVERIFY2(page.pattern == QLatin1String("/tools/collections/new") || page.title == shown->getTitle(), qPrintable(route));
            QCOMPARE(page.subtitle, shown->getHeaderSubtitle());
        }
    }
}

void AppSearchTest::pagesOrder()
{
    pdf::PDFAppCommandRegistry commands;
    pdf::PDFAppCommands::registerBuiltinCommands(&commands);
    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    pdf::PDFAppSearchData data = SearchTestHelper::createData(&commands, &settings);
    data.toolCollections = pdf::PDFAppToolCollections::merge({});
    const pdf::PDFAppSearchEngine engine;

    const auto groupOrder = [](const pdf::PDFAppSearchResults& results)
    {
        QStringList groups;
        for (const pdf::PDFAppSearchGroupResults& group : results.groups)
        {
            groups << pdf::PDFAppSearchGroups::getId(group.group);
        }
        return groups;
    };
    const QStringList fixedOrder = { QStringLiteral("tools"), QStringLiteral("commands"), QStringLiteral("settings"), QStringLiteral("pages"), QStringLiteral("documents"), QStringLiteral("help") };
    const QStringList pagesFirst = { QStringLiteral("pages"), QStringLiteral("tools"), QStringLiteral("commands"), QStringLiteral("settings"), QStringLiteral("documents"), QStringLiteral("help") };

    // The exact title of a page is the first result, before the weaker matches of the
    // groups which are above it otherwise
    for (const QString& text : { QStringLiteral("security"), QStringLiteral("settings"), QStringLiteral("Storage"), QStringLiteral("color modes") })
    {
        const pdf::PDFAppSearchResults results = engine.search(text, data);
        QVERIFY2(results.getCount(pdf::PDFAppSearchGroup::Tools) + results.getCount(pdf::PDFAppSearchGroup::Commands) + results.getCount(pdf::PDFAppSearchGroup::Settings) > 0, qPrintable(text));
        QCOMPARE(groupOrder(results), pagesFirst);
        QCOMPARE(results.groups.front().results.front().title.compare(text, Qt::CaseInsensitive), 0);
    }

    // A keyword or the beginning of a title keeps the fixed order
    for (const QString& text : { QStringLiteral("version"), QStringLiteral("secur"), QStringLiteral("merge"), QStringLiteral("zzzzzz") })
    {
        QCOMPARE(groupOrder(engine.search(text, data)), fixedOrder);
    }

    // An equal match stays above the page: the command Open…, a tool and a setting
    // with the name of a collection of the user
    const pdf::PDFAppSearchResults open = engine.search(QStringLiteral("open"), data);
    QCOMPARE(groupOrder(open), fixedOrder);
    QCOMPARE(open.getGroup(pdf::PDFAppSearchGroup::Commands)->results.front().key, pdf::PDFAppCommands::open());
    QCOMPARE(open.getGroup(pdf::PDFAppSearchGroup::Pages)->results.front().key, QStringLiteral("/open"));
    for (const QString& name : { QStringLiteral("Merge"), QStringLiteral("Color scheme") })
    {
        pdf::PDFAppToolCollection collection;
        collection.routeId = QStringLiteral("custom-1");
        collection.name = name;
        collection.iconName = QStringLiteral("star");
        pdf::PDFAppSearchData named = data;
        named.toolCollections = { collection };
        const pdf::PDFAppSearchResults results = engine.search(name, named);
        QVERIFY(results.getGroup(pdf::PDFAppSearchGroup::Pages)->results.front().isExactTitle);
        QCOMPARE(groupOrder(results), fixedOrder);
    }

    // The version of the application is on About, not in the list of the changes
    QCOMPARE(engine.search(QStringLiteral("version"), data).getGroup(pdf::PDFAppSearchGroup::Pages)->results.front().key, QStringLiteral("/about"));

    // The popup and the page show the groups in this order: Enter opens the page
    SearchFixture fixture;
    fixture.type(QStringLiteral("security"));
    QVERIFY(fixture.controller()->isPopupOpen());
    QCOMPARE(fixture.popup()->getCurrentResult()->key, QStringLiteral("/settings/security"));
    fixture.controller()->closePopup();
    fixture.navigate(QStringLiteral("/search?q=security"));
    QVERIFY(fixture.searchPage());
    QCOMPARE(fixture.searchPage()->getRows().front()->getResult().key, QStringLiteral("/settings/security"));
    fixture.type(QStringLiteral("merge"));
    QCOMPARE(fixture.popup()->getCurrentResult()->key, QStringLiteral("pages.merge"));
}

void AppSearchTest::pagesOneTargetOnce_data()
{
    QTest::addColumn<QString>("text");
    for (const char* text : { "settings", "general", "security", "settings general", "collection", "tool", "storage", "ai", "about", "help", "language", "pdf4qt", "database", "keyboard shortcuts" })
    {
        QTest::newRow(text) << QString::fromLatin1(text);
    }
}

void AppSearchTest::pagesOneTargetOnce()
{
    // No target twice in any group: the routes as the navigation opens them
    QFETCH(QString, text);

    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    pdf::PDFAppSearchData data = SearchTestHelper::createData(nullptr, &settings);
    data.toolCollections = pdf::PDFAppToolCollections::merge({});
    const pdf::PDFAppRouteTable table = pdf::PDFAppRouteTable::createDefault();

    const pdf::PDFAppSearchResults results = pdf::PDFAppSearchEngine().search(text, data);
    QVERIFY(results.getCount(pdf::PDFAppSearchGroup::Pages) > 0);
    QStringList targets;
    for (const pdf::PDFAppSearchGroupResults& group : results.groups)
    {
        QCOMPARE(group.totalCount, int(group.results.size()));
        for (const pdf::PDFAppSearchResult& result : group.results)
        {
            if (result.action != pdf::PDFAppSearchResult::Action::Navigate)
            {
                continue;
            }
            const pdf::PDFAppRouteMatch match = table.match(result.route);
            const QString target = match.result == pdf::PDFAppRouteMatch::Result::Redirect ? match.redirectedRoute.toString() : result.route.toString();
            QVERIFY2(!targets.contains(target), qPrintable(target));
            targets << target;
        }
    }

    // Settings and its first section open the same page: the one the user has typed
    const pdf::PDFAppSearchResult* general = results.findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/settings/general"));
    if (text == QLatin1String("settings"))
    {
        QVERIFY(general);
        QCOMPARE(general->title, QStringLiteral("Settings"));
    }
    else if (text == QLatin1String("general"))
    {
        QVERIFY(general);
        QCOMPARE(general->title, QStringLiteral("General"));
    }
}

void AppSearchTest::pagesTranslations()
{
    // The titles, the subtitles and the keywords are found in the language of the user
    // interface and in English
    SearchTestTranslator translator;
    translator.entries.insert(qMakePair(QByteArray("pdf::PDFAppRouteTable"), QByteArray("About")), QStringLiteral("Über"));
    translator.entries.insert(qMakePair(QByteArray("pdf::PDFAppSearchPageCatalog"), QByteArray("version, license, libraries, author, build, copyright, website")), QStringLiteral("Lizenz, Autor"));
    translator.entries.insert(qMakePair(QByteArray("pdf::PDFAppSponsorPage"), QByteArray("PDF4QT is free and open source. Your support keeps it that way and gives it time to grow.")), QStringLiteral("Kostenlos und quelloffen"));
#ifndef PDF4QT_NO_SPEECH
    translator.entries.insert(qMakePair(QByteArray("pdf::PDFAppSettingsSectionRegistry"), QByteArray("Speech")), QStringLiteral("Sprachausgabe"));
#endif
    translator.entries.insert(qMakePair(QByteArray("pdf::PDFAppGeneralSettingsSection"), QByteArray("Tool history")), QStringLiteral("Werkzeugverlauf"));
    translator.entries.insert(qMakePair(QByteArray("pdf::PDFAppSettingsSectionRegistry"), QByteArray("General")), QStringLiteral("Allgemein"));
    translator.entries.insert(qMakePair(QByteArray("pdf::PDFAppSearchPageCatalog"), QByteArray("How PDF4QT looks and works: all sections of the settings.")), QStringLiteral("Allgemein: alle Einstellungen"));
    QVERIFY(QCoreApplication::installTranslator(&translator));

    pdf::PDFSettingRegistry settings;
    pdf::PDFSettingDefinitions::registerBuiltinDefinitions(&settings);
    const pdf::PDFAppSearchData data = SearchTestHelper::createData(nullptr, &settings);
    const pdf::PDFAppSearchEngine engine;
    for (const QString& text : { QStringLiteral("uber"), QStringLiteral("about"), QStringLiteral("lizenz"), QStringLiteral("license") })
    {
        const pdf::PDFAppSearchResults results = engine.search(text, data);
        const pdf::PDFAppSearchResult* about = results.findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/about"));
        QVERIFY2(about, qPrintable(text));
        QCOMPARE(about->title, QStringLiteral("Über"));
    }
    for (const QString& text : { QStringLiteral("quelloffen"), QStringLiteral("grow") })
    {
        const pdf::PDFAppSearchResults results = engine.search(text, data);
        const pdf::PDFAppSearchResult* sponsor = results.findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/sponsor"));
        QVERIFY2(sponsor, qPrintable(text));
        QCOMPARE(sponsor->subtitle, QStringLiteral("Kostenlos und quelloffen"));
    }
    // Settings and General open one page: the better match is listed, also when it is the later one
    const pdf::PDFAppSearchResults generalResults = engine.search(QStringLiteral("allgemein"), data);
    const pdf::PDFAppSearchResult* general = generalResults.findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/settings/general"));
    QVERIFY(general);
    QCOMPARE(general->title, QStringLiteral("Allgemein"));
    QCOMPARE(generalResults.getCount(pdf::PDFAppSearchGroup::Pages), 1);
#ifndef PDF4QT_NO_SPEECH
    QVERIFY(engine.search(QStringLiteral("sprachausgabe"), data).findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/settings/speech")));
    QVERIFY(engine.search(QStringLiteral("speech"), data).findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/settings/speech")));
#else
    QVERIFY(!engine.search(QStringLiteral("speech"), data).findResult(pdf::PDFAppSearchGroup::Pages, QStringLiteral("/settings/speech")));
#endif
    for (const QString& text : { QStringLiteral("werkzeugverlauf"), QStringLiteral("tool history") })
    {
        const pdf::PDFAppSearchResults results = engine.search(text, data);
        const pdf::PDFAppSearchResult* row = results.findResult(pdf::PDFAppSearchGroup::Settings, QStringLiteral("general.tool-history"));
        QVERIFY2(row, qPrintable(text));
        QCOMPARE(row->title, QStringLiteral("Werkzeugverlauf"));
    }
    QCoreApplication::removeTranslator(&translator);
}

void AppSearchTest::pagesCollectionsOfUser()
{
    // A collection of the user is found by its name; an open page follows its changes
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=quarterly%20invoices"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    QCOMPARE(page->getResults().getCount(pdf::PDFAppSearchGroup::Pages), 0);

    pdf::PDFToolCollectionRepository repository(fixture.context->getDatabase());
    qint64 id = 0;
    QVERIFY(!repository.createCollection(QStringLiteral("Quarterly invoices"), QStringLiteral("star"), { QStringLiteral("pages.merge") }, &id).isError());
    QTRY_COMPARE(page->getResults().getCount(pdf::PDFAppSearchGroup::Pages), 1);
    const pdf::PDFAppSearchResult result = page->getResults().getGroup(pdf::PDFAppSearchGroup::Pages)->results.front();
    QCOMPARE(result.title, QStringLiteral("Quarterly invoices"));
    QCOMPARE(result.iconName, QStringLiteral("star"));
    QCOMPARE(result.route.toString(), QStringLiteral("/tools?collection=custom-%1").arg(id));

    // The open popup too
    fixture.type(QStringLiteral("quarterly invoices"));
    QCOMPARE(fixture.popup()->getResults().getCount(pdf::PDFAppSearchGroup::Pages), 1);
    QVERIFY(!repository.deleteCollection(id).isError());
    QTRY_COMPARE(page->getResults().getCount(pdf::PDFAppSearchGroup::Pages), 0);
    QTRY_COMPARE(fixture.popup()->getResults().getCount(pdf::PDFAppSearchGroup::Pages), 0);
}

void AppSearchTest::pagesOpenAsNavigation()
{
    // A page chosen in the popup opens as its item of the navigation: in the Home tab,
    // one new entry of the history, Back returns, the item is highlighted
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/recent"));
    const int historyCount = fixture.homeTab()->getHistory().getCount();
    fixture.type(QStringLiteral("about"));
    QVERIFY(fixture.controller()->isPopupOpen());
    QCOMPARE(fixture.popup()->getCurrentResult()->key, QStringLiteral("/about"));
    QTest::keyClick(fixture.field(), Qt::Key_Return);
    SearchFixture::settle();
    QCOMPARE(fixture.currentPage()->getRoute().toString(), QStringLiteral("/about"));
    QCOMPARE(fixture.homeTab()->getNavItem(), pdf::PDFAppNavItem::About);
    QCOMPARE(fixture.homeTab()->getHistory().getCount(), historyCount + 1);
    QVERIFY(fixture.navigator()->goBack());
    SearchFixture::settle();
    QCOMPARE(fixture.currentPage()->getRoute().toString(), QStringLiteral("/recent"));

    // From the Help tab: the page is shown in the Home tab, the Help tab stays
    fixture.navigate(QStringLiteral("/help/manual"));
    const QPointer<pdf::PDFAppTab> helpTab = fixture.currentTab();
    QVERIFY(helpTab);
    QCOMPARE(helpTab->getKind(), pdf::PDFAppTabKind::Help);
    pdf::PDFLineEdit* field = helpTab->getSearchField();
    QVERIFY(field);
    field->setFocus(Qt::OtherFocusReason);
    QTest::keyClicks(field, QStringLiteral("sponsor"));
    QTest::keyClick(field, Qt::Key_Return);
    SearchFixture::settle();
    QVERIFY(helpTab);
    QCOMPARE(fixture.currentTab(), static_cast<pdf::PDFAppTab*>(fixture.homeTab()));
    QCOMPARE(fixture.currentPage()->getRoute().toString(), QStringLiteral("/sponsor"));
}

void AppSearchTest::customSettingRows()
{
    // The rows of Settings without a value: every one the sections build is in the shared
    // list with its texts, and the search finds it and opens it
    SearchFixture fixture;
    const pdf::PDFAppSearchData data = pdf::PDFAppSearchData::load(fixture.context.get());
    const pdf::PDFAppSearchEngine engine;

    QStringList listed;
    for (const pdf::PDFAppSettingsCustomRowInfo& info : pdf::PDFAppSettingsSectionRegistry::getCustomRows())
    {
        const QString key = info.sectionId + QLatin1Char('.') + info.anchor;
        QVERIFY2(!listed.contains(key), qPrintable(key));
        QVERIFY2(!info.keywords.isEmpty(), qPrintable(key));
        listed << key;

        const pdf::PDFAppSearchResults results = engine.search(info.getTitle(), data);
        const pdf::PDFAppSearchResult* result = results.findResult(pdf::PDFAppSearchGroup::Settings, key);
        QVERIFY2(result, qPrintable(key));
        QCOMPARE(result->title, info.getTitle());
        QVERIFY(result->subtitle.startsWith(QStringLiteral("Settings › ") + pdf::PDFAppSettingsSectionRegistry::findSection(info.sectionId)->getTitle()));
        fixture.navigate(result->route.toString());
        const pdf::PDFAppSettingsPage* page = qobject_cast<const pdf::PDFAppSettingsPage*>(fixture.currentPage());
        QVERIFY2(page, qPrintable(key));
        QCOMPARE(page->getSectionId(), info.sectionId);
        QVERIFY2(page->getSection()->findAnchorWidget(info.anchor), qPrintable(key));
    }
    QVERIFY(listed.contains(QStringLiteral("general.tool-history")));
    QVERIFY(listed.contains(QStringLiteral("general.text-recognition-models")));

    int customRows = 0;
    for (const QString& sectionId : pdf::PDFAppSettingsSectionRegistry::getSectionIds())
    {
        QStringList definitionAnchors;
        for (const pdf::PDFSettingDefinition* definition : fixture.context->getSettingRegistry()->getSectionDefinitions(sectionId))
        {
            definitionAnchors << definition->getAnchor();
        }

        fixture.navigate(QStringLiteral("/settings/") + sectionId);
        const pdf::PDFAppSettingsPage* page = qobject_cast<const pdf::PDFAppSettingsPage*>(fixture.currentPage());
        QVERIFY(page);
        for (const pdf::PDFAppSettingRow* row : page->getSection()->getRows())
        {
            if (row->getDefinition() || definitionAnchors.contains(row->getAnchor()))
            {
                continue;
            }

            ++customRows;
            const auto& infos = pdf::PDFAppSettingsSectionRegistry::getCustomRows();
            const auto info = std::find_if(infos.cbegin(), infos.cend(), [&](const pdf::PDFAppSettingsCustomRowInfo& candidate) { return candidate.sectionId == sectionId && candidate.anchor == row->getAnchor(); });
            QVERIFY2(info != infos.cend(), qPrintable(sectionId + QLatin1Char('.') + row->getAnchor()));
            QCOMPARE(row->getTitle(), info->getTitle());
            QCOMPARE(row->getSearchKeywords(), info->keywords);
            if (!info->getDescription().isEmpty())
            {
                // A build without Tesseract says it in the row of the text recognition models
                const bool isWithoutEngine = info->anchor == QStringLiteral("text-recognition-models") && pdf::PDFOCREngineRegistry::getInstance()->getFactories().empty();
                const QString description = isWithoutEngine ? pdf::PDFAppGeneralSettingsSection::getNoEngineText() : info->getDescription();
                QVERIFY2(row->getDescription().startsWith(description), qPrintable(row->getDescription()));
            }
        }
    }

    // All but the table Trusted certificates, which is no row
    QCOMPARE(customRows, int(listed.size()) - 1);

    // The two rows of the report by words a user would type
    QVERIFY(engine.search(QStringLiteral("clear history"), data).findResult(pdf::PDFAppSearchGroup::Settings, QStringLiteral("general.tool-history")));
    QVERIFY(engine.search(QStringLiteral("tesseract"), data).findResult(pdf::PDFAppSearchGroup::Settings, QStringLiteral("general.text-recognition-models")));
    QVERIFY(engine.search(QStringLiteral("ocr language"), data).findResult(pdf::PDFAppSearchGroup::Settings, QStringLiteral("general.text-recognition-models")));
}

void AppSearchTest::pageShowsUserShortcuts()
{
    SearchFixture fixture;
    fixture.navigate(QStringLiteral("/search?q=epub"));
    pdf::PDFAppSearchPage* page = fixture.searchPage();
    QVERIFY(page);
    const pdf::PDFAppParagraph* inside = page->findChild<pdf::PDFAppParagraph*>(QStringLiteral("searchInsideText"));
    QVERIFY(inside);

    // Labels and keys of the shown rows of the card Keyboard
    const auto keyboardRows = [page]()
    {
        QStringList rows;
        const QWidget* card = page->findChild<QWidget*>(QStringLiteral("searchKeyboardCard"));
        for (const QWidget* row : card->findChildren<QWidget*>(QStringLiteral("searchKeyRow")))
        {
            QStringList texts;
            for (const pdf::PDFAppKeyCap* keyCap : row->findChildren<pdf::PDFAppKeyCap*>())
            {
                texts << keyCap->getText();
            }
            rows << row->findChild<QLabel*>()->text() + QLatin1Char(':') + texts.join(QLatin1Char('+'));
        }
        return rows;
    };
    const auto hintTexts = [page]()
    {
        QStringList texts;
        for (const QLabel* label : page->getEmptyState()->findChild<QWidget*>(QStringLiteral("searchEmptyHints"))->findChildren<QLabel*>())
        {
            texts << label->text();
        }
        return texts;
    };
    const auto keyNames = [](const QString& keys) { return pdf::PDFAppKeyCap::getKeyNames(QKeySequence(keys)).join(QLatin1Char('+')); };
    const auto nativeText = [](const QString& keys) { return QKeySequence(keys).toString(QKeySequence::NativeText); };

    // The default shortcuts
    QCOMPARE(inside->text(), QStringLiteral("To find text inside a document, open it and press %1.").arg(nativeText(QStringLiteral("Ctrl+F"))));
    QCOMPARE(keyboardRows().size(), 5);
    QCOMPARE(keyboardRows().front(), QStringLiteral("Search everywhere:") + keyNames(QStringLiteral("Ctrl+K")));
    QCOMPARE(hintTexts(), QStringList({ QStringLiteral("clear the search"), QStringLiteral("search everywhere") }));

    // The open page follows a change of the user
    pdf::PDFShortcutRepository shortcuts = fixture.context->getShortcuts();
    QVERIFY(!shortcuts.setShortcut(pdf::PDFAppCommands::find(), QStringLiteral("Ctrl+Shift+J")).isError());
    QVERIFY(!shortcuts.setShortcut(pdf::PDFAppCommands::search(), QStringLiteral("Ctrl+Alt+J")).isError());
    QTRY_COMPARE(inside->text(), QStringLiteral("To find text inside a document, open it and press %1.").arg(nativeText(QStringLiteral("Ctrl+Shift+J"))));
    QTRY_COMPARE(keyboardRows().value(0), QStringLiteral("Search everywhere:") + keyNames(QStringLiteral("Ctrl+Alt+J")));
    SearchFixture::settle();
    QCOMPARE(keyboardRows().size(), 5);

    // Without a shortcut: no key is named and the row Search everywhere is gone
    QVERIFY(!shortcuts.setShortcut(pdf::PDFAppCommands::find(), QString()).isError());
    QVERIFY(!shortcuts.setShortcut(pdf::PDFAppCommands::search(), QString()).isError());
    QTRY_COMPARE(inside->text(), QStringLiteral("To find text inside a document, open it and use the search field of its toolbar."));
    SearchFixture::settle();
    QCOMPARE(keyboardRows().size(), 4);
    QVERIFY(keyboardRows().front().startsWith(QStringLiteral("Move between results:")));
    QCOMPARE(hintTexts(), QStringList({ QStringLiteral("clear the search") }));

    // A key the user gave to another command is not the shortcut of the search in a document
    QVERIFY(!shortcuts.resetShortcut(pdf::PDFAppCommands::find()).isError());
    QVERIFY(!shortcuts.setShortcut(pdf::PDFAppCommands::newTab(), QStringLiteral("Ctrl+F")).isError());
    SearchFixture::settle();
    QCOMPARE(inside->text(), QStringLiteral("To find text inside a document, open it and use the search field of its toolbar."));

    // The default again
    QVERIFY(!shortcuts.resetAll().isError());
    QTRY_COMPARE(inside->text(), QStringLiteral("To find text inside a document, open it and press %1.").arg(nativeText(QStringLiteral("Ctrl+F"))));
    QTRY_COMPARE(keyboardRows().value(0), QStringLiteral("Search everywhere:") + keyNames(QStringLiteral("Ctrl+K")));
}

void AppSearchTest::screenshotsPages()
{
    // PDF4QT_APP_SCREENSHOTS=<folder>: the pages in the popup and on the page of the
    // results in both themes; no leaked color
    const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    SearchFixture fixture(QString(), QSize(1440, 1240));
    struct Shot
    {
        QString route;
        QString name;
        QString typed;
    };
    const Shot shots[] = { { QStringLiteral("/search?q=settings"), QStringLiteral("pages-settings"), QString() },
                           { QStringLiteral("/search?q=tool&group=pages"), QStringLiteral("pages-group"), QString() },
                           { QStringLiteral("/search?q=pdf4qt&group=pages"), QStringLiteral("pages-navigation"), QString() },
                           { QStringLiteral("/home"), QStringLiteral("pages-popup-about"), QStringLiteral("about") },
                           { QStringLiteral("/home"), QStringLiteral("pages-popup-version"), QStringLiteral("version") } };

    for (const Shot& shot : shots)
    {
        fixture.navigate(shot.route);
        if (!shot.typed.isEmpty())
        {
            fixture.type(shot.typed);
            QVERIFY(fixture.controller()->isPopupOpen());
        }
        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            SearchFixture::settle();
            const QImage image = SearchTestHelper::render(fixture.window, 1.0);
            QVERIFY(!image.isNull());
            QCOMPARE(SearchTestHelper::countLeakPixels(image), 0);
            if (!folder.isEmpty())
            {
                QDir().mkpath(folder);
                QVERIFY(image.save(QDir(folder).filePath(QStringLiteral("%1-%2.png").arg(shot.name, scheme == pdf::PDFThemeColors::Scheme::Light ? QStringLiteral("light") : QStringLiteral("dark")))));
            }
        }
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
        if (fixture.controller())
        {
            fixture.controller()->closePopup();
        }
    }
}

QTEST_MAIN(AppSearchTest)

#include "tst_appsearchtest.moc"
