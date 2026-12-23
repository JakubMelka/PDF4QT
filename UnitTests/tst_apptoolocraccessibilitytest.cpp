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

// The accessibility of Recognize Text, Batch Recognize Text, Prepare Scanned Pages and the language manager (stage O7,
// package A11Y; ocr_o7_k13_state.md section F): what a screen reader asks QAccessibleInterface for - a name, a role and
// the reason of every control, the states and the headers of the tables and lists, the canvases, the order of the focus -
// and the polite announcements of the works. The tools are the real ones over the test engine, a scripted batch and the
// network of the language tests; nothing touches a real network.

#include "apptoolowntabfixture.h"
#include "ocraccessibilityclient.h"
#include "ocrbatchscriptedjob.h"
#include "ocrlanguagestestnetwork.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumenttab.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrbatchdialogs.h"
#include "pdfappocrbatchfiles.h"
#include "pdfappocrbatchpanels.h"
#include "pdfappocrbatchtoolbar.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrexport.h"
#include "pdfappocrexportdialog.h"
#include "pdfappocrfind.h"
#include "pdfappocrlanguagemanager.h"
#include "pdfappocrlanguagemanagerdialogs.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrpanel.h"
#include "pdfappocrperspective.h"
#include "pdfappocrregions.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrworkspace.h"
#include "pdfapppreparecanvas.h"
#include "pdfapppreparelist.h"
#include "pdfapppreparepage.h"
#include "pdfapppreparepanel.h"
#include "pdfappprepareresult.h"
#include "pdfapppreparetable.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolhost.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttool_ocrbatch.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfdocumenttoolshell.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrpagepass.h"
#include "pdfocrregionedits.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"
#include "pdfocrsession.h"
#include "pdfscanpreparationsession.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAccessible>
#include <QApplication>
#include <QComboBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QtTest>

#include <atomic>
#include <memory>
#include <vector>

using pdftest::AppToolOwnTabFixture;
using pdftest::AppToolShellFixture;
using pdftest::OcrAccessibilityClient;
using pdf::PDFInteger;

/// The questions of a screen reader asked over a tree of widgets; every failure is a line of text
class AccessibilityAudit
{
public:
    AccessibilityAudit() = delete;

    static QString getPath(const QWidget* widget)
    {
        QStringList names;
        for (const QWidget* current = widget; current && names.size() < 4; current = current->parentWidget())
        {
            names.prepend(current->objectName().isEmpty() ? QString::fromLatin1(current->metaObject()->className()) : current->objectName());
        }
        return names.join(QLatin1Char('/'));
    }

    /// A control the user operates or reads by itself; the inner parts of a control (the field of a spin box or of a
    /// select, the corner of a scroll area, the clear button of a field) and the headers belong to their control
    static bool isControl(const QWidget* widget)
    {
        for (const QWidget* parent = widget->parentWidget(); parent; parent = parent->parentWidget())
        {
            if (qobject_cast<const QAbstractSpinBox*>(parent) || qobject_cast<const QComboBox*>(parent) || qobject_cast<const QLineEdit*>(parent) ||
                qobject_cast<const QAbstractItemView*>(parent))
            {
                return false;
            }
        }
        if (qobject_cast<const QHeaderView*>(widget) || qobject_cast<const QScrollBar*>(widget))
        {
            return false;
        }
        if (widget->focusProxy())
        {
            // The focus goes to the proxy, which is asked by itself
            return false;
        }
        return qobject_cast<const QAbstractButton*>(widget) || qobject_cast<const QAbstractItemView*>(widget) || qobject_cast<const QLineEdit*>(widget) ||
               qobject_cast<const QAbstractSpinBox*>(widget) || qobject_cast<const QComboBox*>(widget) || qobject_cast<const QAbstractSlider*>(widget) ||
               qobject_cast<const QTextEdit*>(widget) || qobject_cast<const QPlainTextEdit*>(widget) || qobject_cast<const QProgressBar*>(widget) ||
               (widget->focusPolicy() & Qt::TabFocus) == Qt::TabFocus;
    }

    static bool hasMarkup(const QString& text)
    {
        // A mnemonic is "&" before a letter; "&" between spaces is a text
        static const QRegularExpression mnemonic(QStringLiteral("&\\S"));
        return Qt::mightBeRichText(text) || text.contains(mnemonic);
    }

    static QStringList getControlProblems(QWidget* root, int* count = nullptr)
    {
        QStringList problems;
        QList<QWidget*> widgets = root->findChildren<QWidget*>();
        widgets.prepend(root);
        for (QWidget* widget : std::as_const(widgets))
        {
            if (!widget->isVisible() || !isControl(widget) || pdf::PDFDeferredDeletion::isRetired(widget))
            {
                continue;
            }
            if (count)
            {
                ++*count;
            }

            QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(widget);
            const QString path = QStringLiteral("%1 (%2)").arg(getPath(widget), QString::fromLatin1(widget->metaObject()->className()));
            if (!accessible)
            {
                problems << path + QStringLiteral(": no interface");
                continue;
            }

            const QString name = accessible->text(QAccessible::Name);
            const QString description = accessible->text(QAccessible::Description);
            if (name.trimmed().isEmpty())
            {
                problems << path + QStringLiteral(": no name");
            }
            if (hasMarkup(name))
            {
                problems << path + QStringLiteral(": markup in the name ") + name;
            }
            if (hasMarkup(description))
            {
                problems << path + QStringLiteral(": markup in the description ") + description;
            }
            if (accessible->role() == QAccessible::NoRole || accessible->role() == QAccessible::Client)
            {
                problems << path + QStringLiteral(": no role, name ") + name;
            }
            if (!widget->isEnabled() && !widget->toolTip().isEmpty() && description.isEmpty())
            {
                problems << path + QStringLiteral(": the reason is only a tooltip");
            }
        }
        return problems;
    }

    /// The controls the Tab key visits from the first visible one of \p root, in their order
    static QList<QWidget*> getFocusOrder(QWidget* window)
    {
        QList<QWidget*> order;
        QWidget* widget = window;
        do
        {
            widget = widget->nextInFocusChain();
            if (widget != window && widget->isVisible() && widget->isEnabled() && (widget->focusPolicy() & Qt::TabFocus) == Qt::TabFocus && !widget->focusProxy())
            {
                order << widget;
            }
        }
        while (widget && widget != window);
        return order;
    }

    /// The zones in the order the focus visits them (a zone left and entered again is there twice)
    static QStringList getZoneOrder(QWidget* window, const std::vector<std::pair<QString, QWidget*>>& zones)
    {
        QStringList result;
        for (const QWidget* widget : getFocusOrder(window))
        {
            for (const auto& [name, zone] : zones)
            {
                if (zone && (zone == widget || zone->isAncestorOf(widget)))
                {
                    if (result.isEmpty() || result.back() != name)
                    {
                        result << name;
                    }
                    break;
                }
            }
        }
        return result;
    }

    /// What is wrong with the order of the four zones: every zone is visited in one stretch, the toolbar first, the
    /// canvas before the right panel. (The place of the left panel is the one the shared shell of all tools gives it.)
    static QString getZoneOrderProblem(const QStringList& order)
    {
        const bool isWhole = order.size() == 4 && QSet<QString>(order.cbegin(), order.cend()).size() == 4;
        const bool isOrdered = isWhole && order.front() == QStringLiteral("toolbar") && order.indexOf(QStringLiteral("canvas")) < order.indexOf(QStringLiteral("panel"));
        return isOrdered ? QString() : order.join(QStringLiteral(" > "));
    }

    /// Walks the whole window by Tab (Shift+Tab) from \p start. \returns the widget the focus does not leave or the last
    /// one when \p start was not reached again, nullptr = no trap
    static QWidget* getTrap(QWidget* window, QWidget* start, bool isForward)
    {
        const int limit = 2 * int(getFocusOrder(window).size()) + 10;
        start->setFocus(Qt::TabFocusReason);
        for (int i = 0; i < limit; ++i)
        {
            QWidget* focus = window->focusWidget();
            if (!focus)
            {
                return window;
            }
            QTest::keyClick(focus, isForward ? Qt::Key_Tab : Qt::Key_Backtab, isForward ? Qt::NoModifier : Qt::ShiftModifier);
            if (window->focusWidget() == focus)
            {
                return focus;
            }
            if (i > 0 && window->focusWidget() == start)
            {
                return nullptr;
            }
        }
        return window->focusWidget();
    }

    /// The name of a header cell as a client reads it
    static QStringList getHeaderNames(QAbstractItemView* view)
    {
        QStringList names;
        QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(view);
        QAccessibleTableInterface* table = accessible ? accessible->tableInterface() : nullptr;
        for (int column = 0; table && column < view->model()->columnCount(); ++column)
        {
            QAccessibleInterface* cell = table->cellAt(0, column);
            QAccessibleTableCellInterface* cellInterface = cell ? cell->tableCellInterface() : nullptr;
            const QList<QAccessibleInterface*> headers = cellInterface ? cellInterface->columnHeaderCells() : QList<QAccessibleInterface*>();
            names << (headers.isEmpty() || !headers.front() ? QString() : headers.front()->text(QAccessible::Name));

            // Qt makes new header cells for each call and keeps none of them: the caller registers and deletes them
            for (QAccessibleInterface* header : headers)
            {
                if (header)
                {
                    QAccessible::deleteAccessibleInterface(QAccessible::registerAccessibleInterface(header));
                }
            }
        }
        return names;
    }

    static QString getText(QWidget* widget, QAccessible::Text type)
    {
        QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(widget);
        return accessible ? accessible->text(type) : QString();
    }

    /// The name of the cell as a client reads it from the table of the view
    static QString getCellName(QAbstractItemView* view, int row, int column)
    {
        QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(view);
        QAccessibleTableInterface* table = accessible ? accessible->tableInterface() : nullptr;
        QAccessibleInterface* cell = table ? table->cellAt(row, column) : nullptr;
        return cell ? cell->text(QAccessible::Name) : QString();
    }

    static QStringList getRowNames(QAbstractItemView* view, int row)
    {
        QStringList names;
        for (int column = 0; column < view->model()->columnCount(); ++column)
        {
            names << getCellName(view, row, column);
        }
        return names;
    }
};

class AppToolOcrAccessibilityTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void announcerTexts();
    void announcerWork();

    void ocrControls();
    void ocrFocusOrder();
    void ocrPageList();
    void ocrPerspective();
    void transientMessages();
    void ocrAnnouncements();

    void batchControls();
    void batchFocusOrder();
    void batchTable();
    void batchAnnouncements();

    void prepareControls();
    void prepareFocusOrder();
    void prepareTable();
    void prepareAnnouncements();

    void languagesControls();
    void languagesTable();
    void languagesAnnouncements();

private:
    /// Recognize Text over a scan of \p pageCount pages with the test engine
    struct OcrTool
    {
        pdf::PDFAppDocumentTab* tab = nullptr;
        QPointer<pdf::PDFDocumentToolShell> shell;
        QPointer<pdf::PDFAppToolGUIOcr> gui;
        QPointer<pdf::PDFAppOcrWorkspace> workspace;
    };
    bool openOcr(AppToolShellFixture& fixture, int pageCount, OcrTool* tool) const;

    struct BatchTool
    {
        QPointer<pdf::PDFAppToolTab> tab;
        QPointer<pdf::PDFAppToolGUIOcrBatch> gui;
        QPointer<pdftest::OcrBatchScriptedJob> job;
    };
    bool openBatch(AppToolOwnTabFixture& fixture, BatchTool* tool);

    struct PrepareTool
    {
        pdf::PDFAppDocumentTab* tab = nullptr;
        QPointer<pdf::PDFDocumentToolShell> shell;
        QPointer<pdf::PDFAppToolGUIPrepareScans> gui;
    };
    static bool openPrepare(AppToolShellFixture& fixture, int pageCount, PrepareTool* tool);

    /// The language manager over the test network with a catalog of \p entries (empty = the one of the application)
    static pdf::PDFAppOcrLanguageManagerDialog* openLanguages(AppToolShellFixture& fixture, pdftest::OcrTestNetwork& network, const std::vector<pdf::PDFOCRCatalogEntry>& entries = {});

    /// Selects the model, asks its download and answers the question by "Download"
    static bool startDownload(pdf::PDFAppOcrLanguageManagerDialog* dialog, const QString& modelId);

    static QString writeScan(AppToolShellFixture& fixture, int pageCount);

    static int getTimeLimit() { return 30000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")); }

    /// Every visible window but the main one: the panels, the menus and the dialogs over the tool
    static QList<QWidget*> getPopups(const QWidget* mainWindow)
    {
        QList<QWidget*> popups;
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            if (widget->isVisible() && widget != mainWindow)
            {
                popups << widget;
            }
        }
        return popups;
    }

    /// The problems of a state, each with its name in front; the lines go to the log for the reader of a failure
    static void collect(QStringList* problems, const QString& state, QWidget* root)
    {
        int count = 0;
        for (const QString& problem : AccessibilityAudit::getControlProblems(root, &count))
        {
            *problems << state + QStringLiteral(": ") + problem;
        }
        if (count == 0)
        {
            *problems << state + QStringLiteral(": no control found");
        }
    }

    static QByteArray join(const QStringList& problems) { return QByteArrayLiteral("\n") + problems.join(QLatin1Char('\n')).toLocal8Bit(); }

    std::shared_ptr<pdf::PDFOCRTestEngineFactory> m_engine;
    std::atomic<int> m_allowedPages = 0;        ///< The pages the engine may finish
    std::atomic<int> m_finishedPages = 0;
    std::atomic<bool> m_isFailing = false;
    QPointer<pdftest::OcrBatchScriptedJob> m_lastJob;
    QTemporaryDir m_temporaryDirectory;
};

void AppToolOcrAccessibilityTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
    pdf::PDFAppLocale::setUiLocale(pdf::PDFAppLocale::getDefaultUiLocale());
    m_engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
}

void AppToolOcrAccessibilityTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrAccessibilityTest::init()
{
    m_allowedPages = 1000000;
    m_finishedPages = 0;
    m_isFailing = false;
    m_engine->setRecognitionDelay(0);
    m_engine->setHandler([this](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl* control)
    {
        // Bounded: the row allows the page, the job is stopped, or the limit of the test passes
        QElapsedTimer timer;
        timer.start();
        while (m_finishedPages >= m_allowedPages && !pdf::PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < getTimeLimit())
        {
            QThread::msleep(1);
        }
        ++m_finishedPages;

        pdf::PDFOCRRecognitionOutput output;
        if (m_isFailing)
        {
            output.error = pdf::PDFOCRError(pdf::PDFOCRErrorCode::InvalidEngineOutput, QStringLiteral("The engine failed."));
            return output;
        }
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
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_engine);
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
}

void AppToolOcrAccessibilityTest::cleanup()
{
    m_allowedPages = 1000000;
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    pdf::PDFAppToolGUIOcrBatch::setJobFactory(pdf::PDFAppToolGUIOcrBatch::JobFactory());
}

QString AppToolOcrAccessibilityTest::writeScan(AppToolShellFixture& fixture, int pageCount)
{
    const QString path = fixture.path(QStringLiteral("Scan.pdf"));
    return pdftest::OcrBatchTestFiles::write(*pdftest::OcrBatchTestFiles::createDocument(pageCount), path) ? path : QString();
}

bool AppToolOcrAccessibilityTest::openOcr(AppToolShellFixture& fixture, int pageCount, OcrTool* tool) const
{
    tool->tab = fixture.open(writeScan(fixture, pageCount));
    if (!tool->tab || !AppToolShellFixture::waitFor([tool]() { return tool->tab->getDocument() && tool->tab->getDocument()->isReady(); }))
    {
        return false;
    }
    AppToolShellFixture::settle();
    tool->shell = fixture.openTool(tool->tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    AppToolShellFixture::settle();
    tool->gui = tool->shell ? qobject_cast<pdf::PDFAppToolGUIOcr*>(tool->shell->getGUI()) : nullptr;
    tool->workspace = tool->gui ? tool->gui->getWorkspace() : nullptr;
    if (!tool->workspace)
    {
        return false;
    }

    // The test engine, one worker; the pass over the pages is over
    pdf::PDFOCRDocumentState* state = tool->workspace->getState();
    pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = 1;
    configuration.detectBlankPages = false;
    state->getSession()->setConfiguration(configuration);
    pdf::PDFAppOcrWorkspace* workspace = tool->workspace;
    const bool isPassDone = AppToolShellFixture::waitFor([workspace, state, pageCount]() { return state->getPageFingerprints().size() == size_t(pageCount) && !workspace->getPagePass()->isRunning(); });
    AppToolShellFixture::settle();
    return isPassDone;
}

bool AppToolOcrAccessibilityTest::openBatch(AppToolOwnTabFixture& fixture, BatchTool* tool)
{
    pdf::PDFAppToolGUIOcrBatch::setJobFactory([this](pdf::PDFOCRRuntime* runtime, QObject* parent) -> pdf::PDFOCRBatchJob*
    {
        m_lastJob = new pdftest::OcrBatchScriptedJob(runtime, parent);
        return m_lastJob.data();
    });
    tool->tab = fixture.createToolTab(QString::fromLatin1(pdf::PDFDocumentToolOcrBatch::TOOL_ID));
    AppToolShellFixture::settle();
    pdf::PDFDocumentToolShell* shell = AppToolOwnTabFixture::getShell(tool->tab.data());
    tool->gui = shell ? qobject_cast<pdf::PDFAppToolGUIOcrBatch*>(shell->getGUI()) : nullptr;
    tool->job = m_lastJob;
    return tool->gui && tool->job;
}

bool AppToolOcrAccessibilityTest::openPrepare(AppToolShellFixture& fixture, int pageCount, PrepareTool* tool)
{
    tool->tab = fixture.open(writeScan(fixture, pageCount));
    if (!tool->tab || !AppToolShellFixture::waitFor([tool]() { return tool->tab->getDocument() && tool->tab->getDocument()->isReady(); }))
    {
        return false;
    }
    AppToolShellFixture::settle();
    tool->shell = fixture.openTool(tool->tab, QString::fromLatin1(pdf::PDFDocumentToolPrepareScans::TOOL_ID));
    AppToolShellFixture::settle();
    tool->gui = tool->shell ? qobject_cast<pdf::PDFAppToolGUIPrepareScans*>(tool->shell->getGUI()) : nullptr;
    return tool->gui && tool->gui->getSession();
}

bool AppToolOcrAccessibilityTest::startDownload(pdf::PDFAppOcrLanguageManagerDialog* dialog, const QString& modelId)
{
    pdf::PDFOCRRuntime* runtime = dialog->getRuntime();
    if (!AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning() && !runtime->isDownloading(); }))
    {
        return false;
    }
    AppToolShellFixture::settle();
    dialog->selectModels({ modelId });
    AppToolShellFixture::settle();
    dialog->requestDownload();
    if (!dialog->getQuestion())
    {
        return false;
    }
    dialog->getQuestion()->getChoiceButton(pdf::PDFAppDocumentChoice::Save)->click();
    return true;
}

pdf::PDFAppOcrLanguageManagerDialog* AppToolOcrAccessibilityTest::openLanguages(AppToolShellFixture& fixture, pdftest::OcrTestNetwork& network, const std::vector<pdf::PDFOCRCatalogEntry>& entries)
{
    pdf::PDFOCRRuntime* runtime = fixture.context ? fixture.context->getOcrRuntime() : nullptr;
    if (!runtime)
    {
        return nullptr;
    }

    runtime->setNetworkAccessManager(&network);
    if (runtime->setModelDirectories(fixture.path(QStringLiteral("ocr-user")), fixture.path(QStringLiteral("ocr-built-in"))) != pdf::PDFOCRRuntimeRefusal::None ||
        !AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); }))
    {
        return nullptr;
    }

    if (!entries.empty())
    {
        pdf::PDFOCRCatalog catalog;
        catalog.version = 1;
        catalog.engineId = QStringLiteral("tesseract");
        catalog.sourceRepositories[QStringLiteral("fast")] = QStringLiteral("https://models.test/tessdata_fast");
        catalog.entries = entries;
        pdf::PDFOCRModelManager* manager = const_cast<pdf::PDFOCRModelManager*>(runtime->getModelManager());
        manager->setModelValidator([](const QString&, const QString&, const QString&) { return pdf::PDFOCRError::none(); });
        manager->setCatalog(catalog);
    }

    pdf::PDFOCRLanguageManagerRequest request;
    request.engineId = QStringLiteral("tesseract");
    request.requester = fixture.window.data();
    if (!pdf::PDFAppOcrLanguageManagerOpener::install(runtime) || !runtime->openLanguageManager(request))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();
    return fixture.window ? fixture.window->findChild<pdf::PDFAppOcrLanguageManagerDialog*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

// -------------------------------------------------------------------------
// The announcer
// -------------------------------------------------------------------------

void AppToolOcrAccessibilityTest::announcerTexts()
{
    // One polite event per turn of the event loop with the texts of the turn; nothing without a client, nothing of a
    // retired widget
    QWidget widget;
    pdf::PDFAppOcrAnnouncer* announcer = pdf::PDFAppOcrAnnouncer::get(&widget);
    QCOMPARE(pdf::PDFAppOcrAnnouncer::get(&widget), announcer);
    QCOMPARE(pdf::PDFAppOcrAnnouncer::get(nullptr), nullptr);
    {
        const bool wasActive = QAccessible::isActive();
        QAccessible::setActive(false);
        announcer->announce(QStringLiteral("Nobody listens."));
        QAccessible::setActive(wasActive);
    }

    OcrAccessibilityClient client;
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements().size(), 0);

    announcer->announce(QStringLiteral("One."));
    announcer->announce(QString());
    announcer->announce(QStringLiteral("Two."));
    announcer->announce(QStringLiteral("One."));
    QCOMPARE(client.getAnnouncements().size(), 0);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Two. One.") });
    QCOMPARE(client.getAssertiveCount(), 0);
    QCOMPARE(client.getLastObject(), &widget);
    client.clear();

    // At most four texts of a turn, the last ones
    for (int i = 1; i <= 6; ++i)
    {
        announcer->announce(QString::number(i));
    }
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("3 4 5 6") });
    client.clear();

    QPointer<QWidget> closed = new QWidget();
    pdf::PDFAppOcrAnnouncer::get(closed)->announce(QStringLiteral("Too late."));
    pdf::PDFDeferredDeletion::retire(closed.data());
    QVERIFY(closed);
    pdf::PDFAppOcrAnnouncer::get(closed)->announce(QStringLiteral("Too late as well."));
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements().size(), 0);
}

void AppToolOcrAccessibilityTest::announcerWork()
{
    // The start, every 10 percent once, the stop once, the end once; a work with a thousand pages says no more
    QWidget widget;
    pdf::PDFAppOcrAnnouncer* announcer = pdf::PDFAppOcrAnnouncer::get(&widget);
    QVERIFY(QAccessible::isActive() || !announcer->isWorkWanted());
    OcrAccessibilityClient client;
    QVERIFY(announcer->isWorkWanted());

    pdf::PDFAppOcrAnnouncer::Work work;
    work.name = QStringLiteral("Work");
    work.startText = QStringLiteral("Started.");
    work.stopText = QStringLiteral("Stopping.");
    work.endText = QStringLiteral("Ended.");
    work.total = 1000;
    announcer->updateWork(work);
    work.isRunning = true;
    for (int i = 0; i <= 1000; ++i)
    {
        work.done = i;
        announcer->updateWork(work);
        QCoreApplication::processEvents();
    }
    QStringList expected{ QStringLiteral("Started.") };
    for (int percent = 10; percent < 100; percent += 10)
    {
        expected << QStringLiteral("Work: %1 % done").arg(percent);
    }
    QCOMPARE(client.getAnnouncements(), expected);
    client.clear();

    work.isRunning = false;
    announcer->updateWork(work);
    announcer->updateWork(work);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Ended.") });
    client.clear();

    // The next work counts from its start; a jump over several steps is one text; a stopping work has no progress
    work.isRunning = true;
    work.done = 550;
    announcer->updateWork(work);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Started. Work: 50 % done") });
    client.clear();
    work.isStopping = true;
    for (int i = 600; i < 900; i += 50)
    {
        work.done = i;
        announcer->updateWork(work);
        QCoreApplication::processEvents();
    }
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Stopping.") });
}

// -------------------------------------------------------------------------
// Recognize Text
// -------------------------------------------------------------------------

void AppToolOcrAccessibilityTest::ocrControls()
{
    AppToolShellFixture fixture;
    OcrTool tool;
    QVERIFY(openOcr(fixture, 3, &tool));
    QStringList problems;
    collect(&problems, QStringLiteral("setup"), tool.tab);

    // The panels and the menus of the toolbar
    for (const pdf::PDFAppOcrFeature feature : pdf::PDFAppOcrToolbarPart::getButtonFeatures())
    {
        QToolButton* button = tool.tab->findChild<QToolButton*>(QStringLiteral("ocrAction-") + QString::fromLatin1(pdf::PDFAppOcrFeatures::getName(feature)));
        QVERIFY(button);
        if (!button->isEnabled())
        {
            continue;
        }
        button->click();
        AppToolShellFixture::settle();
        const QList<QWidget*> popups = getPopups(fixture.window);
        for (QWidget* popup : popups)
        {
            if (!qobject_cast<QMenu*>(popup))
            {
                collect(&problems, QStringLiteral("panel ") + button->objectName(), popup);
            }
            popup->close();
        }
        AppToolShellFixture::settle();
    }

    // A result: the tabs of the panel
    QVERIFY(tool.workspace->startRecognition().isDone());
    pdf::PDFOCRDocumentState* state = tool.workspace->getState();
    QTRY_COMPARE_WITH_TIMEOUT(state->getPhase(), pdf::PDFOCRPhase::Result, getTimeLimit());
    AppToolShellFixture::settle();
    pdf::PDFAppOcrPanelPart* panel = tool.tab->findChild<pdf::PDFAppOcrPanelPart*>();
    QVERIFY(panel);
    for (int index = 0; index < 3; ++index)
    {
        panel->setCurrentTab(pdf::PDFAppOcrPanelPart::Tab(index));
        AppToolShellFixture::settle();
        collect(&problems, QStringLiteral("result, tab %1").arg(index), tool.tab);
    }

    // The dialogs: the page settings, a region, the export
    QVERIFY(pdf::PDFAppOcrPageSettingsPart::get(tool.workspace)->openDialog(0, fixture.window).isDone());
    AppToolShellFixture::settle();
    QVERIFY(!getPopups(fixture.window).isEmpty() || QApplication::activeModalWidget());
    for (QWidget* popup : getPopups(fixture.window))
    {
        collect(&problems, QStringLiteral("page settings"), popup);
        popup->close();
    }
    AppToolShellFixture::settle();

    int regionId = 0;
    pdf::PDFOCRRegion region;
    region.rect = QRectF(20, 20, 60, 50);
    region.name = QStringLiteral("Region 1");
    QVERIFY(pdf::PDFOCRRegionEdits(state).addRegion(0, region, &regionId).isDone());
    QVERIFY(pdf::PDFAppOcrCanvasRegions::get(tool.workspace)->executeCommand(pdf::PDFAppOcrCanvasRegions::Command::Properties, pdf::PDFAppOcrMenuTarget{ 0, 0, 0, regionId }).isDone());
    AppToolShellFixture::settle();
    QVERIFY(!getPopups(fixture.window).isEmpty());
    for (QWidget* popup : getPopups(fixture.window))
    {
        collect(&problems, QStringLiteral("region"), popup);
        popup->close();
    }
    AppToolShellFixture::settle();

    pdf::PDFAppOcrExportDialog* exportDialog = pdf::PDFAppOcrExportCommands::get(tool.workspace)->openDialog(pdf::PDFOCRExportOptions::Format::Text, fixture.window);
    QVERIFY(exportDialog);
    AppToolShellFixture::settle();
    collect(&problems, QStringLiteral("export"), exportDialog);
    exportDialog->close();
    AppToolShellFixture::settle();

    QVERIFY2(problems.isEmpty(), join(problems).constData());
}

void AppToolOcrAccessibilityTest::ocrFocusOrder()
{
    AppToolShellFixture fixture;
    OcrTool tool;
    QVERIFY(openOcr(fixture, 2, &tool));
    pdf::PDFAppOcrToolbarPart* toolbar = tool.tab->findChild<pdf::PDFAppOcrToolbarPart*>();
    pdf::PDFAppOcrPageListPart* pages = tool.tab->findChild<pdf::PDFAppOcrPageListPart*>();
    pdf::PDFAppOcrCanvasPart* canvas = tool.tab->findChild<pdf::PDFAppOcrCanvasPart*>();
    pdf::PDFAppOcrPanelPart* panel = tool.tab->findChild<pdf::PDFAppOcrPanelPart*>();
    QVERIFY(toolbar && pages && canvas && panel);
    const QString problem = AccessibilityAudit::getZoneOrderProblem(AccessibilityAudit::getZoneOrder(fixture.window, { { QStringLiteral("toolbar"), toolbar }, { QStringLiteral("left"), pages },
                                                                                                                       { QStringLiteral("canvas"), canvas }, { QStringLiteral("panel"), panel } }));
    QVERIFY2(problem.isEmpty(), qPrintable(problem));

    // No trap: Tab and Shift+Tab leave every control and come back
    for (const bool isForward : { true, false })
    {
        QWidget* trap = AccessibilityAudit::getTrap(fixture.window, canvas->getCanvasView(), isForward);
        QVERIFY2(!trap, trap ? qPrintable(AccessibilityAudit::getPath(trap)) : "");
    }

    // A run started and ended by the keyboard: the button in the focus goes away, the focus is on a visible control
    pdf::PDFAppToolToolbar* shellToolbar = tool.tab->findChild<pdf::PDFAppToolToolbar*>();
    QVERIFY(shellToolbar);
    m_allowedPages = 0;
    QVERIFY(tool.workspace->startRecognition().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(shellToolbar->getStopButton()->isVisible() && shellToolbar->getStopButton()->isEnabled(), getTimeLimit());
    shellToolbar->getStopButton()->setFocus();
    QCOMPARE(fixture.window->focusWidget(), shellToolbar->getStopButton());
    m_allowedPages = 1000000;
    QTRY_COMPARE_WITH_TIMEOUT(tool.workspace->getState()->getPhase(), pdf::PDFOCRPhase::Result, getTimeLimit());
    AppToolShellFixture::settle();
    QWidget* focus = fixture.window->focusWidget();
    QVERIFY(focus);
    QVERIFY2(focus->isVisible() && focus->isEnabled(), qPrintable(AccessibilityAudit::getPath(focus)));

    // A closed dialog gives the focus back (the window is activated by hand: the offscreen platform has no window manager)
    canvas->getCanvasView()->setFocus();
    pdf::PDFAppOcrExportDialog* dialog = pdf::PDFAppOcrExportCommands::get(tool.workspace)->openDialog(pdf::PDFOCRExportOptions::Format::Text, fixture.window);
    QVERIFY(dialog);
    AppToolShellFixture::settle();
    dialog->close();
    AppToolShellFixture::settle();
    fixture.window->activateWindow();
    QTRY_COMPARE_WITH_TIMEOUT(QApplication::focusWidget(), canvas->getCanvasView(), getTimeLimit());
}

void AppToolOcrAccessibilityTest::ocrPageList()
{
    // The row of a page: its number and whether it is checked in words; the canvas: a name, a role, the keys
    AppToolShellFixture fixture;
    OcrTool tool;
    QVERIFY(openOcr(fixture, 3, &tool));
    pdf::PDFAppOcrPageListPart* pages = tool.tab->findChild<pdf::PDFAppOcrPageListPart*>();
    QAbstractItemView* list = pages ? pages->findChild<QAbstractItemView*>() : nullptr;
    QVERIFY(list);
    QCOMPARE(list->model()->rowCount(), 3);
    const QString checked = AccessibilityAudit::getCellName(list, 1, 0);
    QVERIFY(list->model()->setData(list->model()->index(1, 0), int(Qt::Unchecked), Qt::CheckStateRole));
    const QString unchecked = AccessibilityAudit::getCellName(list, 1, 0);
    QVERIFY2(checked.startsWith(QStringLiteral("Page 2")) && checked.contains(QStringLiteral("checked")) && !checked.contains(QStringLiteral("not checked")), qPrintable(checked));
    QVERIFY2(unchecked.startsWith(QStringLiteral("Page 2")) && unchecked.contains(QStringLiteral("not checked")), qPrintable(unchecked));

    // A failed page says so
    m_isFailing = true;
    QVERIFY(tool.workspace->startRecognition().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(m_finishedPages >= 2 && tool.workspace->getState()->getActivity() == pdf::PDFOCRActivity::None, getTimeLimit());
    AppToolShellFixture::settle();
    const QString failed = AccessibilityAudit::getCellName(list, 0, 0);
    QVERIFY2(failed.contains(QStringLiteral("failed"), Qt::CaseInsensitive), qPrintable(failed));

    pdf::PDFAppOcrCanvasPart* canvas = tool.tab->findChild<pdf::PDFAppOcrCanvasPart*>();
    QVERIFY(canvas);
    pdf::PDFAppOcrCanvasView* view = canvas->getCanvasView();
    QVERIFY(!AccessibilityAudit::getText(view, QAccessible::Name).isEmpty());
    QCOMPARE(QAccessible::queryAccessibleInterface(view)->role(), QAccessible::Grouping);
    const QString keys = AccessibilityAudit::getText(view, QAccessible::Description);
    for (const char* key : { "Plus and minus zoom", "0 fits the page", "R and Shift+R go through the regions", "Delete removes the selected region", "Enter edits the current word" })
    {
        QVERIFY2(keys.contains(QLatin1String(key)), qPrintable(keys));
    }
}

void AppToolOcrAccessibilityTest::ocrPerspective()
{
    // The corners by the keyboard: the start says the keys and the corner, Tab the next corner at once, the arrows the
    // place once after the last key, a refused shape its reason
    AppToolShellFixture fixture;
    OcrTool tool;
    QVERIFY(openOcr(fixture, 1, &tool));
    pdf::PDFAppOcrPerspectiveCorners* corners = pdf::PDFAppOcrPerspectiveCorners::get(tool.workspace);
    QVERIFY(corners);
    OcrAccessibilityClient client;
    QVERIFY(corners->startCorners(0).isDone());
    AppToolShellFixture::settle();
    QVERIFY(client.isAnnounced(QStringLiteral("Tab goes to the next corner")));
    pdf::PDFAppOcrCanvasView* view = corners->getCanvas()->getCanvasView();
    QVERIFY(AccessibilityAudit::getText(view, QAccessible::Description).contains(QStringLiteral("drag the four corners")));

    // The corners of the whole page from the first point of the quadrilateral (the bottom left one, PDFOCRQuad); the
    // fourth Tab is the first corner again
    const QString first = QStringLiteral("Bottom left corner: 0 % from the left, 100 % from the top");
    QCOMPARE(corners->getMode()->getFocusedCornerText(), first);
    QVERIFY2(client.isAnnounced(first), join(client.getAnnouncements()).constData());
    client.clear();
    for (int i = 0; i < 4; ++i)
    {
        QTest::keyClick(view, Qt::Key_Tab);
        QCoreApplication::processEvents();
    }
    QCOMPARE(client.getAnnouncements().size(), 4);
    QCOMPARE(client.getAnnouncements().back(), first);
    QStringList places = client.getAnnouncements();
    places.sort();
    QCOMPARE(places, QStringList({ QStringLiteral("Bottom left corner: 0 % from the left, 100 % from the top"), QStringLiteral("Bottom right corner: 100 % from the left, 100 % from the top"),
                                   QStringLiteral("Top left corner: 0 % from the left, 0 % from the top"), QStringLiteral("Top right corner: 100 % from the left, 0 % from the top") }));
    client.clear();

    // Five steps of ten pixels to the inside of the page: one text with the last place
    for (int i = 0; i < 5; ++i)
    {
        QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
        QCoreApplication::processEvents();
    }
    QCOMPARE(client.getAnnouncements().size(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(client.getAnnouncements().size(), 1, getTimeLimit());
    const QString moved = client.getAnnouncements().front();
    const std::optional<QTransform> pageToView = corners->getCanvas()->getPageToView(pdf::PDFOCRCanvasImageRequest::Kind::Original);
    QVERIFY(pageToView);
    const int percent = qRound(50.0 / pageToView->mapRect(QRectF(0, 0, 200, 100)).width() * 100.0);
    QVERIFY(percent > 0);
    QCOMPARE(moved, QStringLiteral("Bottom left corner: %1 % from the left, 100 % from the top").arg(percent));
    client.clear();

    // Across the page: the quadrilateral crosses itself, Enter is refused and the mode goes on
    for (int i = 0; i < 300 && corners->getMode()->getValidation().isDone(); ++i)
    {
        QTest::keyClick(view, Qt::Key_Right, Qt::ShiftModifier);
    }
    QVERIFY(!corners->getMode()->getValidation().isDone());
    QTest::keyClick(view, Qt::Key_Return);
    QCoreApplication::processEvents();
    // The host of the tool tells it with its message (O7, row 22), nobody a second time
    QVERIFY2(client.getAnnouncements().filter(QStringLiteral("The corners are not used: ")).size() == 1, join(client.getAnnouncements()).constData());
    QVERIFY(corners->isActive());
    corners->endCorners();
}

void AppToolOcrAccessibilityTest::transientMessages()
{
    // O7, row 22: a message for a moment is only a text of the status bar, which a screen reader does not read: the host
    // of a tool tells it, once, polite, plain and bounded. Without a client nothing is made
    const QString message = QStringLiteral("The file <b>A&amp;B.pdf</b> is not used.");
    {
        // A refusal of Recognize Text: the end of a drawn band (of the pointer or of the keyboard) that is too small
        AppToolShellFixture fixture;
        OcrTool tool;
        QVERIFY(openOcr(fixture, 1, &tool));
        pdf::PDFAppOcrCanvasRegions* regions = tool.tab->findChild<pdf::PDFAppOcrCanvasRegions*>();
        QVERIFY(regions);
        OcrAccessibilityClient client;
        QVERIFY(!regions->finishDrawing(0, pdf::PDFOCRRegionType::Recognize, QRectF(50, 50, 40, 0.1)).isDone());
        QCOMPARE(client.getAnnouncements().size(), 0);      // From the event loop
        AppToolShellFixture::settle();
        QCOMPARE(client.getAnnouncements(), QStringList{ pdf::PDFOCRRegionEdits::getRegionTooSmallText() });
        QCOMPARE(client.getAssertiveCount(), 0);
    }
    {
        // Another tool of a document tab
        AppToolShellFixture fixture;
        pdf::PDFAppDocumentTab* tab = fixture.openDocument(2);
        QVERIFY(tab && AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }));
        pdf::PDFDocumentToolShell* shell = fixture.openTool(tab, QStringLiteral("pages.crop"));
        QVERIFY(shell && shell->getHost());
        AppToolShellFixture::settle();
        if (!QAccessible::isActive())
        {
            shell->getHost()->showTransientMessage(message);
            AppToolShellFixture::settle();
            QCOMPARE(tab->findChildren<pdf::PDFAppOcrAnnouncer*>().size(), 0);
        }
        OcrAccessibilityClient client;
        shell->getHost()->showTransientMessage(message);
        AppToolShellFixture::settle();
        QCOMPARE(client.getAnnouncements(), QStringList{ message });
        QCOMPARE(client.getAssertiveCount(), 0);
        client.clear();
        shell->getHost()->showTransientMessage(QString(2000, QLatin1Char('x')));
        AppToolShellFixture::settle();
        QCOMPARE(client.getAnnouncements(), QStringList{ QString(pdf::PDFAppToolHost::MAXIMUM_ANNOUNCED_LENGTH, QLatin1Char('x')) });

        // R14c-9: the cut at 512 goes through a character outside of the BMP (U+1F4C4, two UTF-16 units) after 511
        // letters: it is left out whole; one that ends exactly there stays
        const QString page = QString::fromUcs4(U"\U0001F4C4");
        QCOMPARE(page.size(), 2);
        client.clear();
        shell->getHost()->showTransientMessage(QString(511, QLatin1Char('x')) + page);
        AppToolShellFixture::settle();
        QCOMPARE(client.getAnnouncements(), QStringList{ QString(511, QLatin1Char('x')) });
        client.clear();
        shell->getHost()->showTransientMessage(QString(510, QLatin1Char('x')) + page + QStringLiteral("yz"));
        AppToolShellFixture::settle();
        QCOMPARE(client.getAnnouncements(), QStringList{ QString(510, QLatin1Char('x')) + page });
    }
    {
        // A tool with a tab of its own
        AppToolOwnTabFixture fixture;
        BatchTool tool;
        QVERIFY(openBatch(fixture, &tool));
        pdf::PDFDocumentToolShell* shell = AppToolOwnTabFixture::getShell(tool.tab.data());
        QVERIFY(shell && shell->getHost());
        OcrAccessibilityClient client;
        shell->getHost()->showTransientMessage(message);
        AppToolShellFixture::settle();
        QCOMPARE(client.getAnnouncements(), QStringList{ message });
        QCOMPARE(client.getAssertiveCount(), 0);
    }
}

void AppToolOcrAccessibilityTest::ocrAnnouncements()
{
    // A run of 20 pages: its start, its progress at most every 10 percent, its end; a stopped run says that it stops and
    // that it was stopped; a failed page is in the text of the end
    AppToolShellFixture fixture;
    OcrTool tool;
    QVERIFY(openOcr(fixture, 20, &tool));
    pdf::PDFOCRDocumentState* state = tool.workspace->getState();
    OcrAccessibilityClient client;

    QVERIFY(tool.workspace->startRecognition().isDone());
    QTRY_COMPARE_WITH_TIMEOUT(state->getPhase(), pdf::PDFOCRPhase::Result, getTimeLimit());
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("Recognition finished in")), getTimeLimit());
    AppToolShellFixture::settle();
    QVERIFY(client.isAnnounced(QStringLiteral("The recognition has started.")));
    QVERIFY2(client.getAnnouncements().size() <= 11, join(client.getAnnouncements()).constData());
    QCOMPARE(client.getAnnouncements().filter(QStringLiteral("Recognition finished in")).size(), 1);
    QCOMPARE(client.getAssertiveCount(), 0);
    client.clear();

    // Stopped after three pages: the stop, then the end that says it; no end of a finished run
    m_finishedPages = 0;
    m_allowedPages = 3;
    QVERIFY(tool.workspace->startRecognition().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(m_finishedPages >= 3, getTimeLimit());
    tool.workspace->stopRecognition();
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("Stopped after")), getTimeLimit());
    AppToolShellFixture::settle();
    QVERIFY2(client.isAnnounced(QStringLiteral("Stopping: ")), join(client.getAnnouncements()).constData());
    QVERIFY(!client.isAnnounced(QStringLiteral("Recognition finished in")));
    client.clear();

    // Every page fails
    m_allowedPages = 1000000;
    m_isFailing = true;
    QVERIFY(tool.workspace->startRecognition().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("20 pages failed")), getTimeLimit());
    client.clear();

    // Replace All: the text of the find part is told as it is
    pdf::PDFAppOcrPanelPart* panel = tool.tab->findChild<pdf::PDFAppOcrPanelPart*>();
    QVERIFY(panel);
    panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind);
    AppToolShellFixture::settle();
    pdf::PDFAppOcrFindPart* find = tool.tab->findChild<pdf::PDFAppOcrFindPart*>();
    QVERIFY(find);
    Q_EMIT find->announcementRequested(QStringLiteral("Replacing is a test."));
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Replacing is a test.") });
}

// -------------------------------------------------------------------------
// Batch Recognize Text
// -------------------------------------------------------------------------

void AppToolOcrAccessibilityTest::batchControls()
{
    AppToolOwnTabFixture fixture;
    BatchTool tool;
    QVERIFY(openBatch(fixture, &tool));
    QStringList problems;
    collect(&problems, QStringLiteral("empty"), tool.tab);

    QStringList files;
    for (int i = 1; i <= 3; ++i)
    {
        files << m_temporaryDirectory.filePath(QStringLiteral("Scan_%1.pdf").arg(i));
    }
    tool.gui->addFiles(files);
    AppToolShellFixture::settle();
    collect(&problems, QStringLiteral("files"), tool.tab);
    QVERIFY2(problems.isEmpty(), join(problems).constData());
}

void AppToolOcrAccessibilityTest::batchFocusOrder()
{
    AppToolOwnTabFixture fixture;
    BatchTool tool;
    QVERIFY(openBatch(fixture, &tool));
    tool.gui->addFiles({ m_temporaryDirectory.filePath(QStringLiteral("Scan.pdf")) });
    AppToolShellFixture::settle();
    const QString problem = AccessibilityAudit::getZoneOrderProblem(AccessibilityAudit::getZoneOrder(fixture.window, { { QStringLiteral("toolbar"), tool.gui->getToolbarZone() }, { QStringLiteral("left"), tool.gui->getFilesZone() },
                                                                                                                       { QStringLiteral("canvas"), tool.gui->getCanvasZone() }, { QStringLiteral("panel"), tool.gui->getPanelZone() } }));
    QVERIFY2(problem.isEmpty(), qPrintable(problem));

    pdf::PDFAppOcrBatchFilesView* files = tool.gui->getFilesView();
    QVERIFY(files);
    for (const bool isForward : { true, false })
    {
        QWidget* trap = AccessibilityAudit::getTrap(fixture.window, files->getTable(), isForward);
        QVERIFY2(!trap, trap ? qPrintable(AccessibilityAudit::getPath(trap)) : "");
    }

    // A removed row: the row that took its place, after the last one the row before, after the only one "Add Files…" of
    // the drop zone (a button beside the zone)
    tool.gui->addFiles({ m_temporaryDirectory.filePath(QStringLiteral("Scan_2.pdf")), m_temporaryDirectory.filePath(QStringLiteral("Scan_3.pdf")) });
    AppToolShellFixture::settle();
    tool.gui->removeFile(1);
    AppToolShellFixture::settle();
    QCOMPARE(fixture.window->focusWidget(), files->getTable());
    QCOMPARE(files->getCurrentRow(), 1);
    QCOMPARE(AccessibilityAudit::getCellName(files->getTable(), 1, 0), QStringLiteral("Scan_3.pdf"));
    tool.gui->removeFile(1);
    AppToolShellFixture::settle();
    QCOMPARE(files->getCurrentRow(), 0);
    tool.gui->removeFile(0);
    AppToolShellFixture::settle();
    QCOMPARE(fixture.window->focusWidget(), files->getAddFilesButton());
    QVERIFY(files->getAddFolderButton()->isVisible());

    tool.gui->addFiles({ m_temporaryDirectory.filePath(QStringLiteral("Scan.pdf")) });
    AppToolShellFixture::settle();
    tool.gui->clearFiles();
    AppToolShellFixture::settle();
    QCOMPARE(fixture.window->focusWidget(), files->getAddFilesButton());
}

void AppToolOcrAccessibilityTest::batchTable()
{
    // The states of the files in words, a value not known yet in words, the headers with names
    AppToolOwnTabFixture fixture;
    BatchTool tool;
    QVERIFY(openBatch(fixture, &tool));
    tool.gui->addFiles({ m_temporaryDirectory.filePath(QStringLiteral("Scan_1.pdf")), m_temporaryDirectory.filePath(QStringLiteral("Scan_2.pdf")) });
    AppToolShellFixture::settle();
    pdf::PDFOCRBatchFileRecord record = tool.job->getFile(1);
    record.status = pdf::PDFOCRBatchFileStatus::Failed;
    record.pageCount = 5;
    record.message = QStringLiteral("The file is damaged.");
    tool.job->setRecord(1, record);
    AppToolShellFixture::settle();

    QAbstractItemView* table = tool.gui->getFilesView()->getTable();
    QCOMPARE(AccessibilityAudit::getText(table, QAccessible::Name), QStringLiteral("Files of the batch"));
    QCOMPARE(AccessibilityAudit::getHeaderNames(table), QStringList({ QStringLiteral("File"), QStringLiteral("Status"), QStringLiteral("Pages"), QStringLiteral("Recognized"), QStringLiteral("Failed"),
                                                                      QStringLiteral("Words"), QStringLiteral("To review"), QStringLiteral("Time [s]"), QStringLiteral("Message") }));
    const QStringList waiting = AccessibilityAudit::getRowNames(table, 0);
    QCOMPARE(waiting.mid(0, 3), QStringList({ QStringLiteral("Scan_1.pdf"), QStringLiteral("Waiting"), QStringLiteral("not known yet") }));
    QCOMPARE(waiting.at(pdf::PDFAppOcrBatchFileModel::WordsColumn), QStringLiteral("not known yet"));
    const QStringList failed = AccessibilityAudit::getRowNames(table, 1);
    QCOMPARE(failed.mid(0, 3), QStringList({ QStringLiteral("Scan_2.pdf"), QStringLiteral("Failed"), QStringLiteral("5") }));
    QCOMPARE(failed.at(pdf::PDFAppOcrBatchFileModel::MessageColumn), QStringLiteral("The file is damaged."));

    // "not known yet" is only for a file that waits or is in work (R14b-3): a finished file says in every column what is
    // true for good. A file that cannot be read, a skipped one, a stopped one; one in work
    const QString message = QStringLiteral("The file cannot be read.");
    const auto getNames = [&tool, table, &message](pdf::PDFOCRBatchFileStatus status)
    {
        pdf::PDFOCRBatchFileRecord missing = tool.job->getFile(1);
        missing.status = status;
        missing.pageCount = -1;
        missing.pagesToRecognize = 0;
        missing.message = message;
        tool.job->setRecord(1, missing);
        AppToolShellFixture::settle();
        return AccessibilityAudit::getRowNames(table, 1);
    };
    const QString none = QStringLiteral("none");
    const QString notKnown = QStringLiteral("not known");
    const QString notYet = QStringLiteral("not known yet");
    QCOMPARE(getNames(pdf::PDFOCRBatchFileStatus::Failed), QStringList({ QStringLiteral("Scan_2.pdf"), QStringLiteral("Failed"), notKnown, none, none, none, none, notKnown, message }));
    QCOMPARE(getNames(pdf::PDFOCRBatchFileStatus::Skipped), QStringList({ QStringLiteral("Scan_2.pdf"), QStringLiteral("Skipped"), notKnown, none, none, none, none, notKnown, message }));
    QCOMPARE(getNames(pdf::PDFOCRBatchFileStatus::Stopped), QStringList({ QStringLiteral("Scan_2.pdf"), QStringLiteral("Stopped"), notKnown, none, none, none, none, notKnown, message }));
    for (const pdf::PDFOCRBatchFileStatus status : { pdf::PDFOCRBatchFileStatus::Waiting, pdf::PDFOCRBatchFileStatus::Opening, pdf::PDFOCRBatchFileStatus::Writing })
    {
        const QStringList names = getNames(status);
        QCOMPARE(names.at(pdf::PDFAppOcrBatchFileModel::PagesColumn), notYet);
        QCOMPARE(names.at(pdf::PDFAppOcrBatchFileModel::WordsColumn), notYet);
        QCOMPARE(names.at(pdf::PDFAppOcrBatchFileModel::TimeColumn), notYet);
    }

    // What the eye sees stays the dash of the frame
    QCOMPARE(table->model()->index(0, pdf::PDFAppOcrBatchFileModel::WordsColumn).data().toString(), QString::fromUtf8("\xE2\x80\x93"));
}

void AppToolOcrAccessibilityTest::batchAnnouncements()
{
    // The start with the count of the files, the progress by tens, the end with its counts; a stopped batch says that
    AppToolOwnTabFixture fixture;
    BatchTool tool;
    QVERIFY(openBatch(fixture, &tool));
    QStringList files;
    for (int i = 1; i <= 4; ++i)
    {
        files << m_temporaryDirectory.filePath(QStringLiteral("Scan_%1.pdf").arg(i));
    }
    tool.gui->addFiles(files);
    AppToolShellFixture::settle();
    OcrAccessibilityClient client;

    QVERIFY(tool.gui->confirmWithoutRun());
    tool.job->deliverPlan(tool.job->createPlan());
    QVERIFY(tool.job->isRunning());
    AppToolShellFixture::settle();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("The batch has started: 4 files.") });
    client.clear();
    tool.job->progress.finishedFiles = 2;
    QTRY_VERIFY_WITH_TIMEOUT(!client.getAnnouncements().isEmpty(), getTimeLimit());
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Batch: 50 % done") });
    client.clear();

    pdf::PDFOCRBatchSummary summary;
    summary.outcome = pdf::PDFOCRPartOutcome::done();
    summary.succeededFiles = 3;
    summary.failedFiles = 1;
    tool.job->finish(summary);
    AppToolShellFixture::settle();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Finished: 3 succeeded, 0 skipped, 1 failed") });
    QCOMPARE(client.getAssertiveCount(), 0);
    client.clear();
    for (QWidget* popup : getPopups(fixture.window))
    {
        popup->close();
    }
    AppToolShellFixture::settle();

    // Another list starts another batch, which is stopped
    tool.gui->removeFile(0);
    AppToolShellFixture::settle();
    client.clear();
    tool.job->progress = pdf::PDFOCRBatchProgress();
    QVERIFY(tool.gui->confirmWithoutRun());
    tool.job->deliverPlan(tool.job->createPlan());
    QVERIFY(tool.job->isRunning());
    AppToolShellFixture::settle();
    tool.gui->stopOwnRun();
    AppToolShellFixture::settle();
    QVERIFY2(client.isAnnounced(QStringLiteral("Stopping the batch")), join(client.getAnnouncements()).constData());
    tool.job->finishCanceled();
    AppToolShellFixture::settle();
    QCOMPARE(client.getAnnouncements().back(), QStringLiteral("Stopped: 0 succeeded, 0 skipped, 0 failed, 3 stopped"));
}

// -------------------------------------------------------------------------
// Prepare Scanned Pages
// -------------------------------------------------------------------------

void AppToolOcrAccessibilityTest::prepareControls()
{
    AppToolShellFixture fixture;
    PrepareTool tool;
    QVERIFY(openPrepare(fixture, 3, &tool));
    QStringList problems;
    pdf::PDFAppPrepareCanvasHost* host = tool.gui->getCanvasHost();
    QVERIFY(host);
    for (const pdf::PDFAppPrepareViewKind kind : { pdf::PDFAppPrepareViewKind::Page, pdf::PDFAppPrepareViewKind::Table, pdf::PDFAppPrepareViewKind::Result })
    {
        host->setCurrentKind(kind);
        AppToolShellFixture::settle();
        collect(&problems, pdf::PDFAppPrepareCanvasHost::getViewName(kind), tool.tab);
    }
    QVERIFY2(problems.isEmpty(), join(problems).constData());
}

void AppToolOcrAccessibilityTest::prepareFocusOrder()
{
    AppToolShellFixture fixture;
    PrepareTool tool;
    QVERIFY(openPrepare(fixture, 3, &tool));
    const QString problem = AccessibilityAudit::getZoneOrderProblem(AccessibilityAudit::getZoneOrder(fixture.window, { { QStringLiteral("toolbar"), tool.gui->getToolbarZone() }, { QStringLiteral("left"), tool.gui->getPagesZone() },
                                                                                                                       { QStringLiteral("canvas"), tool.gui->getCanvasZone() }, { QStringLiteral("panel"), tool.gui->getPanelZone() } }));
    QVERIFY2(problem.isEmpty(), qPrintable(problem));

    for (const pdf::PDFAppPrepareViewKind kind : { pdf::PDFAppPrepareViewKind::Page, pdf::PDFAppPrepareViewKind::Table })
    {
        QVERIFY(tool.gui->getCanvasHost()->setCurrentKind(kind));
        AppToolShellFixture::settle();
        QWidget* start = kind == pdf::PDFAppPrepareViewKind::Page ? static_cast<QWidget*>(tool.gui->getPageCanvas()) : static_cast<QWidget*>(tool.gui->getTableView()->getTree());
        for (const bool isForward : { true, false })
        {
            QWidget* trap = AccessibilityAudit::getTrap(fixture.window, start, isForward);
            QVERIFY2(!trap, trap ? qPrintable(AccessibilityAudit::getPath(trap)) : "");
        }
    }
}

void AppToolOcrAccessibilityTest::prepareTable()
{
    // The rows before a detection in words, the headers, the sort by the keyboard and its announcement; the page list
    // with the check; the page canvas with its keys
    AppToolShellFixture fixture;
    PrepareTool tool;
    QVERIFY(openPrepare(fixture, 3, &tool));
    QVERIFY(tool.gui->getCanvasHost()->setCurrentKind(pdf::PDFAppPrepareViewKind::Table));
    AppToolShellFixture::settle();
    pdf::PDFAppPrepareTableTree* tree = tool.gui->getTableView()->getTree();
    QCOMPARE(AccessibilityAudit::getHeaderNames(tree), QStringList({ QStringLiteral("Page"), QStringLiteral("Class"), QStringLiteral("Detected skew"), QStringLiteral("Applied skew"), QStringLiteral("Split"),
                                                                     QStringLiteral("Crop"), QStringLiteral("Warnings") }));
    const QStringList row = AccessibilityAudit::getRowNames(tree, 0);
    QCOMPARE(row.mid(0, 3), QStringList({ QStringLiteral("Page 1"), QStringLiteral("not detected yet"), QStringLiteral("no detected skew") }));
    QCOMPARE(row.back(), QStringLiteral("no warnings"));
    for (const QString& cell : row)
    {
        QVERIFY(!cell.isEmpty() && cell != QString::fromUtf8("\xE2\x80\x93"));
    }

    OcrAccessibilityClient client;
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_Down, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Sorted by Page, descending") });
    QCOMPARE(AccessibilityAudit::getCellName(tree, 0, 0), QStringLiteral("Page 3"));
    client.clear();
    QTest::keyClick(tree, Qt::Key_Right, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Sorted by Class, descending") });

    // The list of the pages
    QAbstractItemView* list = tool.gui->getPagesZone()->findChild<QAbstractItemView*>();
    QVERIFY(list);
    QVERIFY(tool.gui->getSession()->setCheckedPages({ 0, 2 }).isDone());
    AppToolShellFixture::settle();
    QCOMPARE(AccessibilityAudit::getCellName(list, 0, 0), QStringLiteral("Page 1, checked"));
    QCOMPARE(AccessibilityAudit::getCellName(list, 1, 0), QStringLiteral("Page 2, not checked"));

    // The canvas of the page
    QVERIFY(tool.gui->getCanvasHost()->setCurrentKind(pdf::PDFAppPrepareViewKind::Page));
    AppToolShellFixture::settle();
    pdf::PDFAppPreparePageCanvas* canvas = tool.gui->getPageCanvas();
    QVERIFY(!AccessibilityAudit::getText(canvas, QAccessible::Name).isEmpty());
    QCOMPARE(QAccessible::queryAccessibleInterface(canvas)->role(), QAccessible::Grouping);
    const QString description = AccessibilityAudit::getText(canvas, QAccessible::Description);
    QVERIFY2(description.contains(pdf::PDFAppPreparePageCanvas::getKeysText()), qPrintable(description));

    // An angle over the bound is refused: the reason of the canvas and of the table is told, not only shown
    client.clear();
    canvas->setFocus();
    for (int i = 0; i < 1000 && client.getAnnouncements().isEmpty(); ++i)
    {
        QTest::keyClick(canvas, Qt::Key_BracketRight, Qt::ShiftModifier);
        QCoreApplication::processEvents();
    }
    QCOMPARE(client.getAnnouncements().size(), 1);
    const QString reason = client.getAnnouncements().front();
    QCOMPARE(tool.gui->getStatusText(), reason);
    client.clear();
    pdf::PDFAppPrepareTableModel* model = tool.gui->getTableView()->getModel();
    QVERIFY(!model->setData(model->index(0, pdf::PDFAppPrepareTableModel::AppliedSkewColumn), 1000.0, Qt::EditRole));
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ reason });
}

void AppToolOcrAccessibilityTest::prepareAnnouncements()
{
    // The real detection of 20 pages: its start, at most a text per 10 percent, its end; of one page in the singular
    AppToolShellFixture fixture;
    PrepareTool tool;
    QVERIFY(openPrepare(fixture, 20, &tool));
    OcrAccessibilityClient client;
    QVERIFY(tool.gui->startDetection().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("The detection has finished.")), getTimeLimit());
    AppToolShellFixture::settle();
    QVERIFY2(client.isAnnounced(QStringLiteral("The detection has started: 20 pages.")), join(client.getAnnouncements()).constData());
    QVERIFY2(client.getAnnouncements().size() <= 11, join(client.getAnnouncements()).constData());
    QCOMPARE(client.getAssertiveCount(), 0);
    client.clear();

    QVERIFY(tool.gui->startDetection({ 1 }).isDone());
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("The detection has finished.")), getTimeLimit());
    QVERIFY2(client.isAnnounced(QStringLiteral("The detection has started: 1 page.")), join(client.getAnnouncements()).constData());
    client.clear();

    // Stopped at once
    QVERIFY(tool.gui->startDetection().isDone());
    tool.gui->stopOwnRun();
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("The detection was stopped. The detected values stay.")), getTimeLimit());
    QVERIFY(!client.isAnnounced(QStringLiteral("The detection has finished.")));
}

// -------------------------------------------------------------------------
// The language manager
// -------------------------------------------------------------------------

void AppToolOcrAccessibilityTest::languagesControls()
{
    pdftest::OcrTestNetwork network;            // Outlives the runtime of the fixture
    AppToolShellFixture fixture;
    pdf::PDFAppOcrLanguageManagerDialog* dialog = openLanguages(fixture, network);
    QVERIFY(dialog);
    QStringList problems;
    collect(&problems, QStringLiteral("manager"), dialog);
    dialog->requestImport();
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppOcrLanguageImportDialog> import = dialog->getImportDialog();
    QVERIFY(import);
    collect(&problems, QStringLiteral("import"), import);
    import->close();
    AppToolShellFixture::settle();
    QVERIFY2(problems.isEmpty(), join(problems).constData());
}

void AppToolOcrAccessibilityTest::languagesTable()
{
    // The state of a model in words, the headers, the sort by Alt with the arrows (Ctrl moves the current row there)
    pdftest::OcrTestNetwork network;            // Outlives the runtime of the fixture
    AppToolShellFixture fixture;
    const pdf::PDFOCRCatalogEntry first = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xaa"), QStringLiteral("Test A"), pdf::PDFOCRModelProfile::Fast, QByteArray(1000, 'a'));
    const pdf::PDFOCRCatalogEntry second = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xab"), QStringLiteral("Test B"), pdf::PDFOCRModelProfile::Fast, QByteArray(2000, 'b'));
    pdf::PDFAppOcrLanguageManagerDialog* dialog = openLanguages(fixture, network, { first, second });
    QVERIFY(dialog);
    pdf::PDFTreeView* table = dialog->getView();
    QVERIFY(AppToolShellFixture::waitFor([dialog]() { return dialog->getModel()->rowCount() == 2; }));
    QCOMPARE(AccessibilityAudit::getHeaderNames(table), QStringList({ QStringLiteral("Language"), QStringLiteral("Code"), QStringLiteral("Models"), QStringLiteral("Origin"), QStringLiteral("Version"),
                                                                      QStringLiteral("Size"), QStringLiteral("State") }));
    QCOMPARE(AccessibilityAudit::getCellName(table, 0, pdf::PDFAppOcrLanguageTableModel::StateColumn), QStringLiteral("Available for download"));

    OcrAccessibilityClient client;
    table->header()->setSortIndicator(pdf::PDFAppOcrLanguageTableModel::CodeColumn, Qt::AscendingOrder);
    QCoreApplication::processEvents();
    client.clear();
    table->setFocus();
    QTest::keyClick(table, Qt::Key_Down, Qt::AltModifier);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Sorted by Code, descending") });
    QCOMPARE(AccessibilityAudit::getCellName(table, 0, pdf::PDFAppOcrLanguageTableModel::CodeColumn), QStringLiteral("xab"));
    client.clear();
    QTest::keyClick(table, Qt::Key_Left, Qt::AltModifier);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Sorted by Language, descending") });
    client.clear();

    // At the first column nothing changes; Ctrl does not sort (the up arrow would turn the descending order)
    QTest::keyClick(table, Qt::Key_Left, Qt::AltModifier);
    QTest::keyClick(table, Qt::Key_Up, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements().size(), 0);
    QCOMPARE(table->header()->sortIndicatorOrder(), Qt::DescendingOrder);

    for (const bool isForward : { true, false })
    {
        QWidget* trap = AccessibilityAudit::getTrap(dialog, table, isForward);
        QVERIFY2(!trap, trap ? qPrintable(AccessibilityAudit::getPath(trap)) : "");
    }
}

void AppToolOcrAccessibilityTest::languagesAnnouncements()
{
    // A failed download says the model and the reason, a good one its start and its end, a canceled one no failure
    pdftest::OcrTestNetwork network;            // Outlives the runtime of the fixture
    AppToolShellFixture fixture;
    const QByteArray body(20000, 'c');
    const pdf::PDFOCRCatalogEntry entry = pdftest::OcrTestNetwork::createEntry(QStringLiteral("xac"), QStringLiteral("Test C"), pdf::PDFOCRModelProfile::Fast, body);
    pdftest::OcrTestResponse response;
    response.kind = pdftest::OcrTestResponse::Kind::Error;
    network.setResponse(QUrl(entry.url), response);
    QPointer<pdf::PDFAppOcrLanguageManagerDialog> dialog = openLanguages(fixture, network, { entry });
    QVERIFY(dialog);
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog->getModel()->rowCount() == 1; }));
    OcrAccessibilityClient client;

    QVERIFY(startDownload(dialog, entry.id));
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("was not downloaded: ")), getTimeLimit());
    AppToolShellFixture::settle();
    QVERIFY2(client.isAnnounced(QStringLiteral("The model Test C")), join(client.getAnnouncements()).constData());
    QVERIFY2(client.isAnnounced(QStringLiteral("Host models.test not found")), join(client.getAnnouncements()).constData());
    client.clear();

    response.kind = pdftest::OcrTestResponse::Kind::Endless;
    response.body = body.left(5000);
    network.setResponse(QUrl(entry.url), response);
    QVERIFY(startDownload(dialog, entry.id));
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("The download of 1 model has started.")), getTimeLimit());
    QTRY_VERIFY_WITH_TIMEOUT(dialog->getCancelDownloadButton()->isEnabled(), getTimeLimit());
    dialog->requestCancelDownload();
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("The download has ended.")), getTimeLimit());
    AppToolShellFixture::settle();
    QVERIFY2(!client.isAnnounced(QStringLiteral("was not downloaded")), join(client.getAnnouncements()).constData());
    client.clear();

    response.kind = pdftest::OcrTestResponse::Kind::Body;
    response.body = body;
    response.chunks = 100;
    network.setResponse(QUrl(entry.url), response);
    QVERIFY(startDownload(dialog, entry.id));
    QTRY_VERIFY_WITH_TIMEOUT(client.isAnnounced(QStringLiteral("The download has ended.")), getTimeLimit());
    AppToolShellFixture::settle();
    QVERIFY(client.isAnnounced(QStringLiteral("The download of 1 model has started.")));
    QVERIFY(!client.isAnnounced(QStringLiteral("was not downloaded")));
    QVERIFY2(client.getAnnouncements().size() <= 11, join(client.getAnnouncements()).constData());
    QCOMPARE(client.getAssertiveCount(), 0);
}

QTEST_MAIN(AppToolOcrAccessibilityTest)

#include "tst_apptoolocraccessibilitytest.moc"
