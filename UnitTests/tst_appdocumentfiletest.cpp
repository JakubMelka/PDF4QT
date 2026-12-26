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

// Package E of step 3 (file operations): Save (safe write, incremental update of a
// signed document with the dialog save-signed, read-only file and failed write with
// save-error), Save as, Recent after a save, the automatic refresh (reload keeping
// the view, own saves ignored, unsaved changes - refresh-unsaved, the switch of the
// document and the setting), printing (the own print dialog on every platform with
// the injected printers writing PDF files, the preview, no printer, the job in a
// worker with Stop, the error with Print the Rest…, Printer properties… by a test
// handler, the print permission, the narrow window) and the e-mail (injected
// launcher, Save first). The deletion matrix deletes the tab, the window and the
// dialogs during the asynchronous work. PDF4QT_APP_SCREENSHOTS=<folder> writes
// pictures of the dialogs (both themes; run with QT_SCALE_FACTOR=2 for 2x).

#include "appasyncdialogs.h"
#include "appdocumentfixture.h"
#include "applocaleguard.h"

#include "pdfappautorefresh.h"
#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumentcommands.h"
#include "pdfappdocumentpanels_attachments.h"
#include "pdfappdocumentsave.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentinfobar.h"
#include "pdfappdocumentloader.h"
#include "pdfappdocumentview.h"
#include "pdfappfiledrop.h"
#include "pdfapppassworddialog.h"
#include "pdfappprint.h"
#include "pdfappprintdialog.h"
#include "pdfapprestoredfilebar.h"
#include "pdfappsendmail.h"
#include "pdfappundostack.h"
#include "pdfrecentrepository.h"
#include "pdfsettingdefinitions.h"

#include "pdfaccenthue.h"
#include "pdfcomponentbadges.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdrawwidget.h"
#include "pdffluentwidgets.h"
#include "pdfmessagebox.h"
#include "pdfthemecolors.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QCheckBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QMutex>
#include <QPrinter>
#include <QPushButton>
#include <QSaveFile>
#include <QSemaphore>
#include <QSignalSpy>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <functional>
#include <vector>

/// The member slot of a requester, which waits for the end of a save (PDFAppDocumentSaveRequest, A0)
class SaveRequestReceiver : public QObject
{
public:
    explicit SaveRequestReceiver(std::vector<bool>* results) : m_results(results) { }

    void onSaved(bool isSaved) { m_results->push_back(isSaved); }

private:
    std::vector<bool>* m_results;
};

/// A requester of a save, which runs a check of the test with each answer (the state at the delivery)
class SaveRequestCheckReceiver : public QObject
{
public:
    explicit SaveRequestCheckReceiver(std::vector<bool>* results, std::function<void()> check) :
        m_results(results),
        m_check(std::move(check))
    {
    }

    void onSaved(bool isSaved)
    {
        m_results->push_back(isSaved);
        m_check();
    }

private:
    std::vector<bool>* m_results;
    std::function<void()> m_check;
};

/// The member slot of a requester of a file dialog (PDFAppFileDialogs::request*, A0)
class SaveFileReceiver : public QObject
{
public:
    explicit SaveFileReceiver(QStringList* files) : m_files(files) { }

    void onFile(const QString& file) { m_files->append(file); }

private:
    QStringList* m_files;
};

/// Helpers of the tests of package E
class FileTestHelper
{
public:
    FileTestHelper() = delete;

    /// Opens the file and waits until the document is shown
    static pdf::PDFAppDocumentTab* openReady(pdftest::AppDocumentFixture& fixture, const QString& filePath)
    {
        pdf::PDFAppDocumentTab* tab = fixture.open(filePath);
        if (!tab)
        {
            return nullptr;
        }
        QPointer<pdf::PDFAppDocumentTab> guard(tab);
        if (!QTest::qWaitFor([&guard]() { return !guard || (guard->getDocument() && guard->getDocument()->isReady()); }, 20000))
        {
            return nullptr;
        }
        return guard.data();
    }

    static pdf::PDFAppDocumentFileCommandHandler* handler(pdf::PDFAppDocumentTab* tab)
    {
        return pdf::PDFAppDocumentFileCommandHandler::find(tab);
    }

    /// Waits (at most \p timeout ms) until \p results has an answer of a save request, by passes of the event loop as
    /// the application runs them: a pass sends the posted events in their order, so the deferred deletion of a tab
    /// retired in a slot comes after a queued call posted before it. QTRY_* and QTest::qWait send the posted deferred
    /// deletions explicitly after a pass, ahead of the queued calls (qtestsupport_core.cpp of Qt) - the order of the
    /// application is then not kept, whenever the pass ends after the deadline of the step (a loaded machine).
    /// \returns false on the timeout
    static bool waitForAnswer(const std::vector<bool>& results, int timeout)
    {
        QDeadlineTimer deadline(timeout);
        while (results.empty() && !deadline.hasExpired())
        {
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            if (results.empty())
            {
                QTest::qSleep(10);
            }
        }
        return !results.empty();
    }

    /// Changes the title of the document (one undo step)
    static bool modify(pdf::PDFAppDocument* document, const QString& title)
    {
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        builder.setDocumentTitle(title);
        pdf::PDFDocumentPointer pointer(new pdf::PDFDocument(builder.build()));
        return document->commit(pdf::PDFModifiedDocument(pointer, nullptr, pdf::PDFModifiedDocument::None), title, document->getVersion(),
                                pdf::PDFAppChangeSource::User);
    }

    static QByteArray readFile(const QString& filePath)
    {
        QFile file(filePath);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    /// Replaces the file atomically (as an editor saves it)
    static bool replaceFile(const QString& filePath, const QByteArray& data)
    {
        // A reader of the file (the thumbnail of Recent) blocks the replacement on
        // Windows for a moment: an editor tries it again
        for (int attempt = 0; attempt < 20; ++attempt)
        {
            QSaveFile file(filePath);
            if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
            {
                return true;
            }
            QTest::qWait(100);
        }
        return false;
    }

    /// Page count of a PDF file (-1 for an invalid file)
    static int getPageCount(const QString& filePath)
    {
        pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
        const pdf::PDFDocument document = reader.readFromFile(filePath);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? int(document.getCatalog()->getPageCount()) : -1;
    }

    /// Title of the document info of a PDF file
    static QString getTitle(const QString& filePath)
    {
        pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
        const pdf::PDFDocument document = reader.readFromFile(filePath);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? document.getInfo()->title : QString();
    }

    /// Visible message box of the object name
    static pdf::PDFMessageBox* findDialog(pdftest::AppDocumentFixture& fixture, const QString& name)
    {
        for (pdf::PDFMessageBox* box : fixture.window->findChildren<pdf::PDFMessageBox*>(name))
        {
            if (box->isVisible())
            {
                return box;
            }
        }
        return nullptr;
    }

    /// Texts of the labels of a widget, joined
    static QString texts(const QWidget* widget)
    {
        QStringList result;
        for (const QLabel* label : widget ? widget->findChildren<QLabel*>() : QList<QLabel*>())
        {
            result << label->text();
        }
        return result.join(QLatin1Char('\n'));
    }

    /// The bar of a restored file shown by the view of the tab (nullptr = none)
    static const pdf::PDFAppInfoBarRequest* restoredBar(pdf::PDFAppDocumentTab* tab)
    {
        return tab && tab->getView() ? tab->getView()->findInfoBar(pdf::PDFAppRestoredFileBar::getBarId()) : nullptr;
    }

    /// The file is a whole file of one revision, which the strict reader reads by its table
    static bool isWholeValidFile(const QByteArray& data)
    {
        pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
        reader.readFromBuffer(data);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK && !reader.isDocumentRestored() && data.count("%%EOF") == 1;
    }

    static void click(QWidget* dialog, const QString& buttonName)
    {
        QPushButton* button = dialog ? dialog->findChild<QPushButton*>(buttonName) : nullptr;
        QVERIFY2(button, qPrintable(buttonName));
        button->click();
    }

    /// Printers writing PDF files into the folder
    static void setTestPrinters(const QString& folder, int count = 1)
    {
        pdf::PDFAppPrinters::setProvider([folder, count]()
        {
            std::vector<pdf::PDFAppPrinterInfo> printers;
            for (int i = 0; i < count; ++i)
            {
                pdf::PDFAppPrinterInfo info;
                info.name = QStringLiteral("Test Printer %1").arg(i + 1);
                info.location = QStringLiteral("Office");
                info.isDefault = i == 0;
                info.stateText = QStringLiteral("Ready");
                info.outputFile = QDir(folder).absoluteFilePath(QStringLiteral("printed-%1.pdf").arg(i + 1));
                printers.push_back(info);
            }
            return printers;
        });
    }

    /// Opens the print dialog of the tab
    static pdf::PDFAppPrintDialog* openPrintDialog(pdf::PDFAppDocumentTab* tab)
    {
        pdf::PDFAppDocumentFileCommandHandler* fileHandler = handler(tab);
        if (!fileHandler || !fileHandler->isEnabled(pdf::PDFAppCommands::print()))
        {
            return nullptr;
        }
        fileHandler->execute(pdf::PDFAppCommands::print());
        return fileHandler->getPrintController()->getDialog();
    }

    /// Number of the pixels of the leak color in the picture
    static int countLeakPixels(const QImage& image)
    {
        const QRgb leak = pdf::PDFThemeColors::getLeakColor().rgb() & 0xFFFFFF;
        int count = 0;
        const QImage converted = image.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < converted.height(); ++y)
        {
            const QRgb* line = reinterpret_cast<const QRgb*>(converted.constScanLine(y));
            for (int x = 0; x < converted.width(); ++x)
            {
                if ((line[x] & 0xFFFFFF) == leak && qAlpha(line[x]) > 0)
                {
                    ++count;
                }
            }
        }
        return count;
    }
};

class AppDocumentFileTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    // Commands and the API of wave 0
    void commands();
    void commandStates();
    void saveDialogHandler();
    void originalDataAndSavedVersion();
    void ownerPasswordSample();

    // Save
    void saveModified();
    void saveRecordsRecent();
    void saveAs();
    void saveMarkOfTheWeb();
    void saveAsCanceled();
    void saveAsFileDialog();
    void saveRequest();
    void saveRequestEndsAtRetire();
    void saveRetiredAfterWrite_data();
    void saveRetiredAfterWrite();
    void saveAsOpenInAnotherTab();
    void saveReadOnlyFile();
    void saveIntoMissingFolder();
    void saveWriteFailure();
    void saveSignedIncremental();
    void saveSignedCanceled();
    void saveSignedAsCopy();
    void saveRestoredSigned();
    void saveRestoredSignedOwnFile();
    void saveRestoredUnsigned();
    void saveOldestContent();
    void restoredFileBar();
    void restoredFileBarStates();
    void restoredFileDetails();
    void restorationReasons();
    void restoredFileBarLook();
    void restoredFileBarDeletion_data();
    void restoredFileBarDeletion();
    void saveChangedDuringWrite();
    void writerUnitCases();

    // Automatic refresh
    void autoRefreshReload();
    void autoRefreshOwnSaveIgnored();
    void autoRefreshUnsavedKeep();
    void autoRefreshUnsavedReload();
    void autoRefreshSwitch();
    void autoRefreshSettingOff();
    void autoRefreshHostileFiles();
    void autoRefreshReaderUnit();
    void autoRefreshQueuedChecks();
    void autoRefreshFileRecreated();

    // Print
    void printDialogDefaults();
    void printSelectedPagesPreselected();
    void printToFile();
    void printPortPrompt();
    void printPortPromptFileDialog();
    void printPortPromptDocumentNotReady();
    void printCopiesAndCollate();
    void printPreview();
    void printNoPrinter();
    void helpKeyBlockedByPrintDialog();
    void printStop();
    void printErrorPrintTheRest();
    void printPrinterProperties();
    void printPermission();
    void printGeometry();
    void printUnitCases();
    void printNarrowWindow();
    void printDialogDesignWidths();
    void printThemesAndDirection();
    void neutralBadge();

    // E-mail
    void mailSendsSavedFile();
    void mailSafeAttachment();
    void mailSaveFirst();
    void mailError();
    void mailArguments();
    void mailReviewCases();

    // Lifetime
    void deleteTabDuringSave();
    void deleteTabDuringPrint();
    void deleteTabWithDialogs_data();
    void deleteTabWithDialogs();
    void deleteWindowWithPrintDialog();
    void deleteTabFromOwnSignals_data();
    void deleteTabFromOwnSignals();
    void retireTabFromOwnSignals_data();
    void retireTabFromOwnSignals();

    // Review RC-DE
    void reviewSaveAsErrorNamesFile();
    void reviewAutoRefreshStaleCheck();
    void reviewPrintableArea();

    // O17
    void printUiLanguage();

    // Pictures for the comparison with Figma
    void screenshots();
};

void AppDocumentFileTest::printUiLanguage()
{
    // O17: the dialog of a window on a Czech system speaks the language of the user
    // interface - the context makes it the default locale ("%Ln" of the summary)
    pdftest::AppSystemLocaleGuard guard(pdftest::AppSystemLocaleGuard::czech());
    pdftest::AppDocumentFixture fixture;
    QCOMPARE(QLocale(), pdf::PDFAppLocale::getUiLocale());
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::large(fixture.folder(), 1500));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->setCopies(2);
    QCOMPARE(dialog->getSummaryText(), QStringLiteral("3,000 pages on 3,000 sheets – 2 copies"));
    dialog->reject();
}

void AppDocumentFileTest::initTestCase()
{
    // The style of the application (the dialogs are drawn by the tokens of the theme)
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppDocumentFileTest::cleanup()
{
    pdf::PDFAppPrinters::setProvider(pdf::PDFAppPrinters::Provider());
    pdf::PDFAppFileDialogs::setPrintFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    pdf::PDFAppPrinters::setPropertiesHandler(pdf::PDFAppPrinters::PropertiesHandler());
    pdf::PDFAppSendMail::setLauncher(pdf::PDFAppSendMail::Launcher());
    pdf::PDFAppSendMail::setXdgOverride(std::nullopt);
    QThreadPool::globalInstance()->waitForDone(30000);
}

void AppDocumentFileTest::commands()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("File.pdf"), 1));
    QVERIFY(tab);

    for (const QString& id : pdf::PDFAppDocumentCommandTable::getCommands(pdf::PDFAppDocumentPackage::File))
    {
        QVERIFY2(tab->findHandler(id), qPrintable(id));
    }
    QCOMPARE(fixture.window->getCommandAction(pdf::PDFAppCommands::save())->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_S));
    QCOMPARE(fixture.window->getCommandAction(pdf::PDFAppCommands::print())->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_P));
    QVERIFY(FileTestHelper::handler(tab));
    QVERIFY(!pdf::PDFAppDocumentFileCommandHandler::find(nullptr));
}

void AppDocumentFileTest::commandStates()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("States.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(handler);

    // Save needs a change, the others are available
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::save()));
    QVERIFY(handler->isEnabled(pdf::PDFAppCommands::saveAs()));
    QVERIFY(handler->isEnabled(pdf::PDFAppCommands::print()));
    QCOMPARE(handler->isEnabled(pdf::PDFAppCommands::sendMail()), pdf::PDFAppSendMail::isAvailable());
    QVERIFY(handler->isEnabled(pdf::PDFAppCommands::autoRefresh()));
    QVERIFY(handler->isChecked(pdf::PDFAppCommands::autoRefresh()));
    QVERIFY(!handler->isChecked(pdf::PDFAppCommands::save()));

    QSignalSpy stateSpy(handler, &pdf::PDFAppDocumentCommandHandler::stateChanged);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Changed")));
    QVERIFY(stateSpy.count() > 0);
    QVERIFY(handler->isEnabled(pdf::PDFAppCommands::save()));
    QVERIFY(tab->isCommandEnabled(pdf::PDFAppCommands::save()));

    // The window follows the tab
    fixture.window->updateCommandStates();
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::save())->isEnabled());

    // A locked document is not saved (Save as is)
    tab->getDocument()->setLocked(true);
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::save()));
    QVERIFY(handler->isEnabled(pdf::PDFAppCommands::saveAs()));
    tab->getDocument()->setLocked(false);

    // The switch of the automatic refresh
    handler->execute(pdf::PDFAppCommands::autoRefresh());
    QVERIFY(!handler->isChecked(pdf::PDFAppCommands::autoRefresh()));
    handler->execute(pdf::PDFAppCommands::autoRefresh());
    QVERIFY(handler->isChecked(pdf::PDFAppCommands::autoRefresh()));

    // An unknown command is not handled
    handler->execute(QStringLiteral("unknown.command"));
    QVERIFY(!handler->isEnabled(QStringLiteral("unknown.command")));
}

void AppDocumentFileTest::saveDialogHandler()
{
    pdftest::AppDocumentFixture fixture;
    QString proposed;
    pdf::PDFAppFileDialogs::setSaveFileHandler([&proposed](QWidget*, const QString& filePath)
    {
        proposed = filePath;
        return QStringLiteral("C:/saved.pdf");
    });
    QStringList files;
    SaveFileReceiver receiver(&files);
    QVERIFY(pdf::PDFAppFileDialogs::requestSaveFileName(fixture.window, QStringLiteral("D:/a.pdf"), &receiver, &SaveFileReceiver::onFile));
    pdftest::AppAsyncDialogs::settle();
    QCOMPARE(files, QStringList(QStringLiteral("C:/saved.pdf")));
    QCOMPARE(proposed, QStringLiteral("D:/a.pdf"));
}

void AppDocumentFileTest::originalDataAndSavedVersion()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Original.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();

    QCOMPARE(document->getOriginalData(), FileTestHelper::readFile(file));

    const pdf::PDFAppDocumentSnapshot snapshot = document->getSnapshot();
    QVERIFY(snapshot.isValid());
    QCOMPARE(snapshot.filePath, QFileInfo(file).canonicalFilePath());
    pdf::PDFDocumentPointer copy(new pdf::PDFDocument(*snapshot.document));
    QVERIFY(document->commit(pdf::PDFModifiedDocument(copy, nullptr, pdf::PDFModifiedDocument::Annotation), QStringLiteral("Change"), snapshot.version, pdf::PDFAppChangeSource::User));
    QVERIFY(document->isModified());
    document->setSaved();
    QVERIFY(!document->isModified());
}

void AppDocumentFileTest::ownerPasswordSample()
{
    // A document with an owner password only opens without a password
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::ownerPassword(fixture.folder()));
    QVERIFY(tab);
    QVERIFY(tab->getDocument()->isPasswordProtected());
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(2));
}

void AppDocumentFileTest::saveModified()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Save.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);

    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Saved title")));
    QVERIFY(document->isModified());

    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    fixture.window->updateCommandStates();
    fixture.window->getCommandAction(pdf::PDFAppCommands::save())->trigger();
    QVERIFY(handler->getSaver()->isRunning() || finishedSpy.count() == 1);
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::save()));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(finishedSpy.at(0).at(0).toBool(), true);

    // The file has the change, the document is saved and holds the bytes of the file
    QVERIFY(!document->isModified());
    QCOMPARE(FileTestHelper::getTitle(file), QStringLiteral("Saved title"));
    QCOMPARE(document->getOriginalData(), FileTestHelper::readFile(file));
    QVERIFY(!handler->getSaver()->isRunning());
    QVERIFY(document->getOperations().empty());

    // No temporary file is left
    const QStringList files = QDir(fixture.folder()).entryList(QDir::Files);
    for (const QString& name : files)
    {
        QVERIFY2(!name.contains(QStringLiteral(".tmp")) && !name.endsWith(QStringLiteral("~")), qPrintable(name));
    }

    // A second save without a change is not possible (Save is disabled), save() still works
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::save()));
    QVERIFY(handler->save());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(finishedSpy.at(1).at(0).toBool(), true);
}

void AppDocumentFileTest::saveRecordsRecent()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Recent.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);

    const QString target = fixture.path(QStringLiteral("Recent copy.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->saveAs());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());

    const QString canonical = QFileInfo(target).canonicalFilePath();
    QVERIFY(fixture.context->getRecent().getFile(canonical).has_value());
}

void AppDocumentFileTest::saveMarkOfTheWeb()
{
#ifdef Q_OS_WIN
    // O18: a document from the internet keeps its Mark of the Web, when it is saved
    // (the file is replaced by a temporary file) or saved as another file, and a PDF
    // attachment opened from the memory gives the mark of its origin to its file
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Downloaded.pdf"), 2);
    const QByteArray zone("[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=https://example.com/Downloaded.pdf\r\n");
    const auto zoneOf = [](const QString& filePath) { return FileTestHelper::readFile(QDir::toNativeSeparators(filePath) + QStringLiteral(":Zone.Identifier")); };
    {
        QFile stream(QDir::toNativeSeparators(file) + QStringLiteral(":Zone.Identifier"));
        if (!stream.open(QIODevice::WriteOnly) || stream.write(zone) != zone.size())
        {
            QSKIP("The folder of the test has no alternate data streams (not NTFS)");
        }
    }
    QCOMPARE(pdf::PDFAppAttachments::readMarkOfTheWeb(file), zone);

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);

    // Save: the same file with its mark
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Saved")));
    QVERIFY(handler->save());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QVERIFY(!document->isModified());
    QCOMPARE(zoneOf(file), zone);

    // Save As: the new file takes the mark of the document
    const QString target = fixture.path(QStringLiteral("Saved as.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Saved as")));
    QVERIFY(handler->saveAs());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(1).at(0).toBool());
    QCOMPARE(zoneOf(target), zone);

    // A PDF attachment opened from the memory: its file takes the mark of its origin.
    // The tab opens after the tab of its source also when another tab is current.
    const QByteArray inner = FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Inner.pdf"), 1));
    pdf::PDFAppDocumentTab* otherTab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Other.pdf"), 1));
    QVERIFY(otherTab);
    QCOMPARE(fixture.currentDocumentTab(), otherTab);
    const int sourceIndex = fixture.window->getDocumentTabs().indexOf(tab);
    QVERIFY(sourceIndex >= 0);
    QCOMPARE(fixture.window->getTabIndexAfter(document), fixture.window->getTabIndexAfter(static_cast<const pdf::PDFAppDocument*>(nullptr)) - 1);
    QPointer<pdf::PDFAppDocumentTab> memoryTab = fixture.window->openDocumentFromMemory(inner, QStringLiteral("Inner.pdf"), document->getOriginFilePath(), document);
    QVERIFY(memoryTab);
    QCOMPARE(fixture.window->getDocumentTabs().indexOf(memoryTab.data()), sourceIndex + 1);
    QTRY_VERIFY(memoryTab->getDocument()->isReady());
    QVERIFY(memoryTab->getDocument()->getFilePath().isEmpty());

    const QString attachmentTarget = fixture.path(QStringLiteral("Inner saved.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([attachmentTarget](QWidget*, const QString&) { return attachmentTarget; });
    pdf::PDFAppDocumentFileCommandHandler* memoryHandler = FileTestHelper::handler(memoryTab);
    QSignalSpy memorySpy(memoryHandler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(memoryHandler->saveAs());
    QTRY_COMPARE_WITH_TIMEOUT(memorySpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(memorySpy.at(0).at(0).toBool());
    QCOMPARE(FileTestHelper::readFile(attachmentTarget).isEmpty(), false);
    QCOMPARE(zoneOf(attachmentTarget), zone);

    // A document without a mark writes none
    const QString plainFile = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Plain.pdf"), 1);
    pdf::PDFAppDocumentTab* plainTab = FileTestHelper::openReady(fixture, plainFile);
    QVERIFY(plainTab);
    pdf::PDFAppDocumentFileCommandHandler* plainHandler = FileTestHelper::handler(plainTab);
    QSignalSpy plainSpy(plainHandler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(FileTestHelper::modify(plainTab->getDocument(), QStringLiteral("Plain")));
    QVERIFY(plainHandler->save());
    QTRY_COMPARE_WITH_TIMEOUT(plainSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(plainSpy.at(0).at(0).toBool());
    QVERIFY(!QFile::exists(QDir::toNativeSeparators(plainFile) + QStringLiteral(":Zone.Identifier")));
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
#else
    QVERIFY(pdf::PDFAppAttachments::readMarkOfTheWeb(QStringLiteral("/tmp/a.pdf")).isEmpty());
    QVERIFY(!pdf::PDFAppAttachments::writeMarkOfTheWeb(QStringLiteral("/tmp/a.pdf"), QByteArray("x")));
    QSKIP("The Mark of the Web is a stream of NTFS (Windows only)");
#endif
}

void AppDocumentFileTest::saveAs()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Source.pdf"), 3);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("New file")));

    const QString target = fixture.path(QStringLiteral("Target.pdf"));
    QString proposed;
    pdf::PDFAppFileDialogs::setSaveFileHandler([target, &proposed](QWidget*, const QString& filePath)
    {
        proposed = filePath;
        return target;
    });

    QSignalSpy titleSpy(tab, &pdf::PDFAppTab::pageTitleChanged);
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    handler->execute(pdf::PDFAppCommands::saveAs());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());

    QCOMPARE(proposed, QFileInfo(file).canonicalFilePath());
    QCOMPARE(document->getFilePath(), QFileInfo(target).canonicalFilePath());
    QCOMPARE(document->getTitle(), QStringLiteral("Target.pdf"));
    QCOMPARE(tab->getTabTitle(), QStringLiteral("Target.pdf"));
    QVERIFY(titleSpy.count() > 0);
    QVERIFY(!document->isModified());
    QCOMPARE(FileTestHelper::getTitle(target), QStringLiteral("New file"));
    QVERIFY(FileTestHelper::getTitle(file) != QStringLiteral("New file"));
    QCOMPARE(fixture.context->getDocumentRegistry()->findByCanonicalPath(QFileInfo(target).canonicalFilePath()), document);

    // The automatic refresh watches the new file
    QCOMPARE(handler->getAutoRefresh()->getWatchedPath(), QFileInfo(target).canonicalFilePath());
}

void AppDocumentFileTest::saveAsCanceled()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Cancel.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));

    // A0: the file dialog answers from the event loop - the save runs after the call
    // (Save as cannot be used meanwhile) and ends canceled, once
    pdftest::NestedEventLoopGuard loopGuard;
    pdf::PDFAppFileDialogs::setSaveFileHandler([](QWidget*, const QString&) { return QString(); });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->saveAs());
    QCOMPARE(finishedSpy.count(), 0);
    QVERIFY(handler->getSaver()->isRunning());
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::saveAs()));
    fixture.settle();
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toBool(), false);
    QVERIFY(tab->getDocument()->isModified());
    QVERIFY(!handler->getSaver()->isRunning());
}

void AppDocumentFileTest::saveAsFileDialog()
{
    // A0 (no nested event loop): Save As shows the file dialog of the system by QFileDialog shown modal (no exec,
    // no static getSaveFileName) as a child of the window; the chosen file comes later and is written
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Dialog.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("By the dialog")));

    pdftest::NestedEventLoopGuard loopGuard;
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->saveAs());
    pdf::PDFAppFileDialogRequest* request = pdftest::AppAsyncDialogs::findFileRequest();
    QVERIFY(request);
    QCOMPARE(request->getSettings().mode, pdf::PDFAppFileDialogRequest::Mode::SaveFile);
    QCOMPARE(request->getSettings().title, QStringLiteral("Save As"));
    QCOMPARE(request->getSettings().path, tab->getDocument()->getFilePath());
    QFileDialog* dialog = request->getDialog();
    QVERIFY(dialog && dialog->isVisible());
    QCOMPARE(dialog->parentWidget(), static_cast<QWidget*>(tab->window()));
    QCOMPARE(QApplication::activeModalWidget(), static_cast<QWidget*>(dialog));
    QCOMPARE(dialog->acceptMode(), QFileDialog::AcceptSave);
    QVERIFY(handler->getSaver()->isRunning());
    fixture.settle();
    QCOMPARE(finishedSpy.count(), 0);

    const QString target = fixture.path(QStringLiteral("Chosen by the dialog.pdf"));
    QVERIFY(pdftest::AppAsyncDialogs::answerFile(target));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(tab->getDocument()->getFilePath(), QFileInfo(target).canonicalFilePath());
    QCOMPARE(FileTestHelper::getTitle(target), QStringLiteral("By the dialog"));
    QVERIFY2(pdftest::AppAsyncDialogs::isNothingOpen(), qPrintable(pdftest::AppAsyncDialogs::describeOpen().join(QLatin1Char('|'))));

    // Esc of the dialog: canceled, nothing written
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Not saved")));
    QVERIFY(handler->saveAs());
    QVERIFY(pdftest::AppAsyncDialogs::findFileRequest());
    QVERIFY(pdftest::AppAsyncDialogs::cancelFile());
    QCOMPARE(finishedSpy.count(), 2);
    QCOMPARE(finishedSpy.at(1).at(0).toBool(), false);
    QCOMPARE(FileTestHelper::getTitle(target), QStringLiteral("By the dialog"));
    QVERIFY(!handler->getSaver()->isRunning());
}

void AppDocumentFileTest::saveRequest()
{
    // The asynchronous save of a requester (the step of the close of a tab, A0): the end comes to its member slot
    // exactly once and never inside the call; false, when nothing can be saved or the tab goes away; nothing, when
    // the requester has gone
    pdftest::AppDocumentFixture fixture;
    pdftest::NestedEventLoopGuard loopGuard;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Request.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Requested")));
    const QString target = fixture.path(QStringLiteral("Requested.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });

    // Save As: true after the write, once
    std::vector<bool> results;
    SaveRequestReceiver receiver(&results);
    QPointer<pdf::PDFAppDocumentSaveRequest> request = handler->requestSaveAs(&receiver, &SaveRequestReceiver::onSaved);
    QVERIFY(request);
    QVERIFY(results.empty());
    QVERIFY(request->isPending());
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), size_t(1), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(results.front());
    QCOMPARE(tab->getDocument()->getFilePath(), QFileInfo(target).canonicalFilePath());
    QVERIFY(!tab->getDocument()->isModified());
    fixture.settle();
    QCOMPARE(results.size(), size_t(1));
    QVERIFY(!request);

    // Canceled file dialog: false from the event loop
    pdf::PDFAppFileDialogs::setSaveFileHandler([](QWidget*, const QString&) { return QString(); });
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Canceled")));
    results.clear();
    QVERIFY(handler->requestSaveAs(&receiver, &SaveRequestReceiver::onSaved));
    QVERIFY(results.empty());
    fixture.settle();
    QVERIFY(results == std::vector<bool>({ false }));
    QVERIFY(tab->getDocument()->isModified());

    // Save of a file, which can be written: no dialog, true
    results.clear();
    QVERIFY(handler->requestSave(&receiver, &SaveRequestReceiver::onSaved));
    QVERIFY(results.empty());
    QTRY_COMPARE_WITH_TIMEOUT(results.size(), size_t(1), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(results.front());
    QVERIFY(!tab->getDocument()->isModified());

    // Nothing can be saved (no saver): false from the event loop, never inside the call
    results.clear();
    QVERIFY(pdf::PDFAppDocumentSaveRequest::start(nullptr, pdf::PDFAppDocumentSaveRequest::Kind::Save, &receiver, &SaveRequestReceiver::onSaved));
    QVERIFY(results.empty());
    fixture.settle();
    QVERIFY(results == std::vector<bool>({ false }));
    QVERIFY(!pdf::PDFAppDocumentSaveRequest::start(handler->getSaver(), pdf::PDFAppDocumentSaveRequest::Kind::Save, static_cast<SaveRequestReceiver*>(nullptr), &SaveRequestReceiver::onSaved));

    // The requester gone before the end: nothing is delivered, the save itself ends
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Requester gone")));
    results.clear();
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    SaveRequestReceiver* gone = new SaveRequestReceiver(&results);
    QPointer<pdf::PDFAppDocumentSaveRequest> goneRequest = handler->requestSaveAs(gone, &SaveRequestReceiver::onSaved);
    QVERIFY(goneRequest);
    delete gone;
    QVERIFY(!goneRequest);
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    fixture.settle();
    QVERIFY(results.empty());

    // The tab closed while the file dialog is open (the saver goes): false from the event loop; the dialog of the
    // system stays until the user closes it (its answer is dropped)
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Tab gone")));
    results.clear();
    QVERIFY(handler->requestSaveAs(&receiver, &SaveRequestReceiver::onSaved));
    QPointer<QFileDialog> dialog = pdftest::AppAsyncDialogs::findFileRequest() ? pdftest::AppAsyncDialogs::findFileRequest()->getDialog() : nullptr;
    QVERIFY(dialog);
    pdftest::AppDocumentFixture::deleteNow(tab);
    QVERIFY(results.empty());
    fixture.settle();
    QVERIFY(results == std::vector<bool>({ false }));
    QVERIFY(!pdftest::AppAsyncDialogs::findFileRequest());
    QVERIFY(dialog && dialog->isVisible());
    dialog->reject();
    fixture.settle();
    QCOMPARE(results.size(), size_t(1));
}

void AppDocumentFileTest::saveRequestEndsAtRetire()
{
    // The end of the saver is its retire (aboutToBeDeleted of its notifier, PA6), not its deletion: a request, which
    // waits in the file dialog, answers false from the event loop while the closed tab is still alive (inert,
    // deleted later). A request started on a retired saver (its notifier has emitted already) answers false from
    // the event loop too, never nothing (RC6-L1).
    pdftest::AppDocumentFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Retired request.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QPointer<pdf::PDFAppDocumentSaver> saver = handler->getSaver();
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Retired request")));

    std::vector<bool> results;
    std::vector<bool> isTabAlive;
    SaveRequestCheckReceiver receiver(&results, [&isTabAlive, &tab]() { isTabAlive.push_back(!tab.isNull()); });
    QVERIFY(handler->requestSaveAs(&receiver, &SaveRequestCheckReceiver::onSaved));
    QPointer<QFileDialog> dialog = pdftest::AppAsyncDialogs::findFileRequest() ? pdftest::AppAsyncDialogs::findFileRequest()->getDialog() : nullptr;
    QVERIFY(dialog);

    // A direct retire (the close of the window would ask about the unsaved changes first)
    pdf::PDFDeferredDeletion::retire(tab.data());
    QVERIFY(results.empty());

    // A request on the retired saver, before the event loop deletes it
    std::vector<bool> lateResults;
    SaveRequestReceiver lateReceiver(&lateResults);
    QVERIFY(saver);
    QVERIFY(pdf::PDFAppDocumentSaveRequest::start(saver.data(), pdf::PDFAppDocumentSaveRequest::Kind::Save, &lateReceiver, &SaveRequestReceiver::onSaved));
    QVERIFY(lateResults.empty());

    // The posted events in their order, without the deferred deletion of the tab (the test body is the outermost
    // level, settle would delete it first): both answers come while the tab is alive
    QCoreApplication::processEvents();
    QVERIFY(results == std::vector<bool>({ false }));
    QVERIFY(isTabAlive == std::vector<bool>({ true }));
    QVERIFY(lateResults == std::vector<bool>({ false }));
    QVERIFY(tab);

    fixture.settle();
    QVERIFY(!tab);
    if (dialog)
    {
        dialog->reject();
    }
    fixture.settle();
    QCOMPARE(results.size(), size_t(1));
    QCOMPARE(lateResults.size(), size_t(1));
}

void AppDocumentFileTest::saveRetiredAfterWrite_data()
{
    QTest::addColumn<QString>("signal");
    QTest::newRow("operationFinished") << QStringLiteral("operationFinished");
    QTest::newRow("fileWritten") << QStringLiteral("fileWritten");
}

void AppDocumentFileTest::saveRetiredAfterWrite()
{
    // Coordinator decision of 2026-11-23 (RC6-L5 = RD6-L1, as before step A): once the worker has written the file,
    // a tab closed by a slot of the end of the write (retired: inert, deleted later) still finishes the save - the
    // document is marked saved, the file is recorded in Recent, and the request (of a quit, of a session end)
    // answers true. operationFinished: a slot of the end of the operation Save, before the document is marked saved
    // (a direct retire: the close of the window would ask about the unsaved changes); fileWritten: the close of the
    // window after the document has been marked saved.
    QFETCH(QString, signal);
    pdftest::AppDocumentFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Retired save.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QPointer<pdf::PDFAppDocument> document = tab->getDocument();
    QPointer<pdf::PDFAppDocumentSaver> saver = handler->getSaver();
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Retired after write")));
    const QString target = fixture.path(QStringLiteral("Retired after write.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });

    bool isRetiredInSlot = false;
    bool isModifiedAtRetire = true;
    if (signal == QStringLiteral("operationFinished"))
    {
        connect(document, &pdf::PDFAppDocument::operationsChanged, fixture.window.data(), [&]()
        {
            if (tab && !isRetiredInSlot && saver && saver->isWriting() && document->getOperations().empty())
            {
                isModifiedAtRetire = document->isModified();
                pdf::PDFDeferredDeletion::retire(tab.data());
                isRetiredInSlot = pdf::PDFDeferredDeletion::isRetired(tab.data());
            }
        });
    }
    else
    {
        connect(saver, &pdf::PDFAppDocumentSaver::fileWritten, fixture.window.data(), [&]()
        {
            isModifiedAtRetire = document->isModified();
            isRetiredInSlot = fixture.retire(tab.data()) && pdf::PDFDeferredDeletion::isRetired(tab.data());
        });
    }

    // The state at the answer (from the event loop, before the deletion of the closed tab: the retire posts the
    // answer before the deletion, waitForAnswer keeps that order as the event loop of the application does)
    std::vector<bool> results;
    bool isTabAliveAtAnswer = false;
    bool isSavedAtAnswer = false;
    bool isRecordedAtAnswer = false;
    SaveRequestCheckReceiver receiver(&results, [&]()
    {
        isTabAliveAtAnswer = !tab.isNull();
        isSavedAtAnswer = document && !document->isModified() && document->getFilePath() == QFileInfo(target).canonicalFilePath();
        isRecordedAtAnswer = fixture.context->getRecent().getFile(QFileInfo(target).canonicalFilePath()).has_value();
    });
    QVERIFY(handler->requestSaveAs(&receiver, &SaveRequestCheckReceiver::onSaved));
    QVERIFY(FileTestHelper::waitForAnswer(results, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor()));
    QCOMPARE(results.size(), size_t(1));
    QVERIFY(isRetiredInSlot);
    QCOMPARE(isModifiedAtRetire, signal == QStringLiteral("operationFinished"));

    // The bookkeeping of the written file has been finished
    QVERIFY(results.front());
    QVERIFY(isTabAliveAtAnswer);
    QVERIFY(isSavedAtAnswer);
    QVERIFY(isRecordedAtAnswer);
    QCOMPARE(FileTestHelper::getTitle(target), QStringLiteral("Retired after write"));

    fixture.settle();
    QCOMPARE(results.size(), size_t(1));
    QVERIFY(!tab);
}

void AppDocumentFileTest::saveAsOpenInAnotherTab()
{
    pdftest::AppDocumentFixture fixture;
    const QString first = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("First.pdf"), 1);
    const QString second = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Second.pdf"), 1);
    pdf::PDFAppDocumentTab* firstTab = FileTestHelper::openReady(fixture, first);
    pdf::PDFAppDocumentTab* secondTab = FileTestHelper::openReady(fixture, second);
    QVERIFY(firstTab && secondTab);

    pdf::PDFAppFileDialogs::setSaveFileHandler([second](QWidget*, const QString&) { return second; });
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(firstTab);
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->saveAs());
    fixture.settle();

    // The file of the other tab is not overwritten: save-error offers another file
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveErrorDialog"));
    QVERIFY(dialog);
    QCOMPARE(finishedSpy.count(), 0);
    FileTestHelper::click(dialog, QStringLiteral("cancelButton"));
    QTRY_COMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toBool(), false);
    QCOMPARE(FileTestHelper::readFile(second), secondTab->getDocument()->getOriginalData());
}

void AppDocumentFileTest::saveReadOnlyFile()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("ReadOnly.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Changed")));
    const QByteArray original = FileTestHelper::readFile(file);

    QVERIFY(QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::ReadUser));
    QVERIFY(!pdf::PDFAppDocumentFileWriter::isWritable(file));

    // D1-3 of the review of the manual: the command Save is not gray, it leads to the dialog save-error, which says why
    // and offers Save As… to another file
    QVERIFY(handler->isEnabled(pdf::PDFAppCommands::save()));
    const QString target = fixture.path(QStringLiteral("Writable.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::save()));
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveErrorDialog"));
    QVERIFY(dialog);
    QVERIFY(dialog->windowTitle().size() >= 0);
    QCOMPARE(handler->getSaver()->getDialog(), dialog);
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::saveAs()));
    FileTestHelper::click(dialog, QStringLiteral("saveAsButton"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());

    QCOMPARE(FileTestHelper::readFile(file), original);
    QCOMPARE(document->getFilePath(), QFileInfo(target).canonicalFilePath());
    QVERIFY(!document->isModified());
    QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser);
}

void AppDocumentFileTest::saveIntoMissingFolder()
{
    // D1-3: the folder of the file is gone (an unplugged drive); an unchanged document has nothing to save
    pdftest::AppDocumentFixture fixture;
    const QString folder = fixture.path(QStringLiteral("unplugged"));
    QVERIFY(QDir().mkpath(folder));
    const QString file = folder + QStringLiteral("/Gone.pdf");
    QVERIFY(QFile::copy(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Source.pdf"), 1), file));
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(QDir(folder).removeRecursively());
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::save()));
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Changed")));
    fixture.closeMessageBoxes();

    QVERIFY(handler->isEnabled(pdf::PDFAppCommands::save()));
    const QString target = fixture.path(QStringLiteral("Elsewhere.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::save()));
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveErrorDialog"));
    QVERIFY(dialog);
    FileTestHelper::click(dialog, QStringLiteral("saveAsButton"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QVERIFY(QFileInfo::exists(target));
    QVERIFY(!QFileInfo::exists(file));
    QVERIFY(!tab->getDocument()->isModified());
}

void AppDocumentFileTest::saveWriteFailure()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Failure.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Changed")));

    // A folder, which does not exist: the dialog save-error, Escape ends the flow
    const QString target = fixture.path(QStringLiteral("missing/folder/Target.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->saveAs());
    fixture.settle();
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveErrorDialog"));
    QVERIFY(dialog);
    QTest::keyClick(dialog, Qt::Key_Escape);
    QTRY_COMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toBool(), false);
    QVERIFY(tab->getDocument()->isModified());
    QVERIFY(!QFileInfo::exists(target));

    // The writer reports an error of the system
    pdf::PDFAppDocumentFileWriter::Request request;
    request.document = tab->getDocument()->getDocument();
    request.filePath = target;
    const pdf::PDFAppDocumentFileWriter::Result result = pdf::PDFAppDocumentFileWriter::write(request);
    QVERIFY(!result.isSaved);
    QVERIFY(!result.errorMessage.isEmpty());
}

void AppDocumentFileTest::saveSignedIncremental()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::signedDocument(fixture.folder());
    QVERIFY(!file.isEmpty());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QCOMPARE(pdf::PDFAppDocumentFileWriter::getSignatureCount(document->getDocument().data()), 1);
    const QByteArray original = FileTestHelper::readFile(file);

    QVERIFY(FileTestHelper::modify(document, QStringLiteral("After signing")));
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->save());

    // The dialog save-signed: Save Incrementally
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveSignedDialog"));
    QVERIFY(dialog);
    QCOMPARE(dialog->getActionButtons().size(), 3);
    QCOMPARE(dialog->getActionButtons().at(0)->objectName(), QStringLiteral("saveCopyButton"));
    QCOMPARE(dialog->getActionButtons().at(2)->objectName(), QStringLiteral("saveButton"));
    FileTestHelper::click(dialog, QStringLiteral("saveButton"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());

    // The signed revision is kept byte by byte, the update follows it
    const QByteArray saved = FileTestHelper::readFile(file);
    QVERIFY(saved.size() > original.size());
    QVERIFY(saved.startsWith(original));
    QCOMPARE(FileTestHelper::getTitle(file), QStringLiteral("After signing"));
    QVERIFY(handler->getSaver()->isSignedSaveConfirmed());

    // The next save of the tab does not ask again
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Second change")));
    QVERIFY(handler->save());
    QVERIFY(!FileTestHelper::findDialog(fixture, QStringLiteral("saveSignedDialog")));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(FileTestHelper::readFile(file).startsWith(saved));
}

void AppDocumentFileTest::saveSignedCanceled()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::signedDocument(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    const QByteArray original = FileTestHelper::readFile(file);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));

    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->save());
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveSignedDialog"));
    QVERIFY(dialog);

    // A second request joins the running one
    QVERIFY(handler->save());
    FileTestHelper::click(dialog, QStringLiteral("cancelButton"));
    QTRY_COMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toBool(), false);
    QCOMPARE(FileTestHelper::readFile(file), original);
    QVERIFY(!handler->getSaver()->isSignedSaveConfirmed());

    // Escape cancels too
    QVERIFY(handler->save());
    dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveSignedDialog"));
    QVERIFY(dialog);
    QTest::keyClick(dialog, Qt::Key_Escape);
    QTRY_COMPARE(finishedSpy.count(), 2);
    QCOMPARE(finishedSpy.at(1).at(0).toBool(), false);
}

void AppDocumentFileTest::saveSignedAsCopy()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::signedDocument(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    const QByteArray original = FileTestHelper::readFile(file);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Copy")));

    const QString target = fixture.path(QStringLiteral("Signed copy.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->save());
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveSignedDialog"));
    QVERIFY(dialog);
    FileTestHelper::click(dialog, QStringLiteral("saveCopyButton"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());

    // The original is untouched, the copy keeps the signed revision
    QCOMPARE(FileTestHelper::readFile(file), original);
    QVERIFY(FileTestHelper::readFile(target).startsWith(original));
    QCOMPARE(tab->getDocument()->getFilePath(), QFileInfo(target).canonicalFilePath());
}

void AppDocumentFileTest::saveRestoredSigned()
{
    // Signature/invalid/isa.pdf: a signature over the whole of a damaged file. No update goes by the table of its
    // bytes, so Save Incrementally can only fail and is not offered; the file stays as it is, the copy is written
    // whole and the dialog says, that the signature does not hold in it (owner 2026-11-05)
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::restoredSignedDocument(fixture.folder());
    QVERIFY(!file.isEmpty());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QCOMPARE(document->getRestoration(), pdf::PDFAppDocumentRestoration::Restored);
    QCOMPARE(pdf::PDFAppDocumentFileWriter::getSignatureCount(document->getDocument().data()), 1);
    QVERIFY(pdf::PDFAppDocumentFileWriter::isOnlyCopyWritable(document->getSnapshot()));
    QCOMPARE(pdf::PDFAppDocumentFileWriter::getIncrementalSignatureCount(document->getSnapshot()), 0);
    QVERIFY(document->isSignatureLostOnSave());
    const QByteArray original = FileTestHelper::readFile(file);
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Restored and changed")));

    QStringList proposedPaths;
    const QString target = fixture.path(QStringLiteral("Restored copy.pdf"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([&proposedPaths, target](QWidget*, const QString& proposed) { proposedPaths << proposed; return target; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);

    // Save: the question of a copy, never the dialog of an incremental save
    QVERIFY(handler->save());
    QVERIFY(!FileTestHelper::findDialog(fixture, QStringLiteral("saveSignedDialog")));
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog"));
    QVERIFY(dialog);
    QCOMPARE(dialog->getActionButtons().size(), 2);
    QCOMPARE(dialog->getActionButtons().at(0)->objectName(), QStringLiteral("cancelButton"));
    QCOMPARE(dialog->getActionButtons().at(1)->objectName(), QStringLiteral("saveCopyButton"));
    QVERIFY(!dialog->findChild<QPushButton*>(QStringLiteral("saveButton")));
    const QString text = FileTestHelper::texts(dialog);
    QVERIFY2(text.contains(QStringLiteral("restored-signed.pdf is damaged and has a signature")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("the signature will not be valid in it")), qPrintable(text));

    // Cancel: nothing is written, no file is asked for
    FileTestHelper::click(dialog, QStringLiteral("cancelButton"));
    QTRY_COMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toBool(), false);
    QVERIFY(proposedPaths.isEmpty());
    QCOMPARE(FileTestHelper::readFile(file), original);

    // Save as Copy…: the proposed file is a copy, the copy is one whole revision
    QVERIFY(handler->save());
    dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog"));
    QVERIFY(dialog);
    FileTestHelper::click(dialog, QStringLiteral("saveCopyButton"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(1).at(0).toBool());
    QCOMPARE(proposedPaths.size(), 1);
    QCOMPARE(QFileInfo(proposedPaths.front()).fileName(), QStringLiteral("restored-signed_copy.pdf"));
    QCOMPARE(FileTestHelper::readFile(file), original);
    const QByteArray copy = FileTestHelper::readFile(target);
    QVERIFY(!copy.startsWith(original));
    QVERIFY(FileTestHelper::isWholeValidFile(copy));
    QCOMPARE(FileTestHelper::getTitle(target), QStringLiteral("Restored and changed"));

    // The tab has the copy: a whole file, it is no damaged file any more and its bar is gone
    QCOMPARE(document->getFilePath(), QFileInfo(target).canonicalFilePath());
    QCOMPARE(document->getRestoration(), pdf::PDFAppDocumentRestoration::None);
    QVERIFY(!pdf::PDFAppDocumentFileWriter::isOnlyCopyWritable(document->getSnapshot()));
    QVERIFY(!document->isSignatureLostOnSave());
    QVERIFY(!FileTestHelper::restoredBar(tab));
}

void AppDocumentFileTest::saveRestoredSignedOwnFile()
{
    // Save As of a damaged signed file asks the same question; the file itself is no target of the copy, also when
    // the file dialog has asked, whether it is replaced; the silent write of a tool refuses it as well
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::restoredSignedDocument(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    const QByteArray original = FileTestHelper::readFile(file);
    QVERIFY(!tab->getDocument()->isModified());

    QString answer = file;
    pdf::PDFAppFileDialogs::setSaveFileHandler([&answer](QWidget*, const QString&) { return answer; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->saveAs());
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog"));
    QVERIFY(dialog);
    FileTestHelper::click(dialog, QStringLiteral("saveCopyButton"));
    pdf::PDFMessageBox* error = nullptr;
    QTRY_VERIFY((error = FileTestHelper::findDialog(fixture, QStringLiteral("saveErrorDialog"))) != nullptr);
    QVERIFY2(FileTestHelper::texts(error).contains(QStringLiteral("This is the damaged file itself")), qPrintable(FileTestHelper::texts(error)));
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(FileTestHelper::readFile(file), original);

    // Save As… of the error: another file is the copy
    answer = fixture.path(QStringLiteral("Other copy.pdf"));
    FileTestHelper::click(error, QStringLiteral("saveAsButton"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QCOMPARE(FileTestHelper::readFile(file), original);
    QVERIFY(FileTestHelper::isWholeValidFile(FileTestHelper::readFile(answer)));

    // The silent write of an overwrite (a tool) is refused before it starts
    pdf::PDFAppDocumentTab* second = FileTestHelper::openReady(fixture, file);
    QVERIFY(second && second != tab);
    pdf::PDFAppDocumentFileWriter::Request request;
    request.document = second->getDocument()->getDocument();
    request.filePath = file;
    QString silentError;
    QVERIFY(!FileTestHelper::handler(second)->getSaver()->writeSilently(request, &silentError));
    QCOMPARE(silentError, QStringLiteral("The file is damaged, so it stays as it is. Only a copy can be saved."));
    QCOMPARE(FileTestHelper::readFile(file), original);
}

void AppDocumentFileTest::saveRestoredUnsigned()
{
    // A damaged file without a signature keeps its whole write: Save writes the shown document over the file,
    // which is valid then (no question, the bar goes)
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::damagedCopy(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Source.pdf"), 2), QStringLiteral("Damaged.pdf"));
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QCOMPARE(document->getRestoration(), pdf::PDFAppDocumentRestoration::Restored);
    QVERIFY(!pdf::PDFAppDocumentFileWriter::isOnlyCopyWritable(document->getSnapshot()));
    QVERIFY(FileTestHelper::restoredBar(tab));
    QVERIFY(!FileTestHelper::isWholeValidFile(FileTestHelper::readFile(file)));

    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Repaired")));
    QSignalSpy finishedSpy(FileTestHelper::handler(tab), &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(FileTestHelper::handler(tab)->save());
    QVERIFY(!FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog")));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(finishedSpy.at(0).at(0).toBool());
    QVERIFY(FileTestHelper::isWholeValidFile(FileTestHelper::readFile(file)));
    QCOMPARE(FileTestHelper::getTitle(file), QStringLiteral("Repaired"));
    QCOMPARE(document->getRestoration(), pdf::PDFAppDocumentRestoration::None);
    QVERIFY(!FileTestHelper::restoredBar(tab));
}

void AppDocumentFileTest::saveOldestContent()
{
    // The last changes of the file cannot be read (Signature/invalid/pdf-wrapping-6.pdf): the oldest content has no
    // signature, the bytes of the file have one. A Save would replace them by the oldest content, so only a copy
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::oldestContentSignedDocument(fixture.folder());
    QVERIFY(!file.isEmpty());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QCOMPARE(document->getRestoration(), pdf::PDFAppDocumentRestoration::OldestContent);
    QCOMPARE(pdf::PDFAppDocumentFileWriter::getSignatureCount(document->getDocument().data()), 0);
    QVERIFY(FileTestHelper::readFile(file).contains("/ByteRange"));
    QVERIFY(pdf::PDFAppDocumentFileWriter::isOnlyCopyWritable(document->getSnapshot()));
    const QByteArray original = FileTestHelper::readFile(file);

    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Old")));
    QSignalSpy finishedSpy(FileTestHelper::handler(tab), &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(FileTestHelper::handler(tab)->save());
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog"));
    QVERIFY(dialog);
    QVERIFY2(FileTestHelper::texts(dialog).contains(QStringLiteral("Only the oldest content of oldest-content-signed.pdf can be read")), qPrintable(FileTestHelper::texts(dialog)));
    QTest::keyClick(dialog, Qt::Key_Escape);
    QTRY_COMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).toBool(), false);
    QCOMPARE(FileTestHelper::readFile(file), original);
}

void AppDocumentFileTest::restoredFileBar()
{
    // The info bar of a restored document (no frame: the tone Warning of 1028:24277); a closed bar stays closed for
    // the bytes, a reload of other damaged bytes shows it again, a valid file removes it
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::restoredSignedDocument(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentView* view = tab->getView();
    const pdf::PDFAppInfoBarRequest* request = FileTestHelper::restoredBar(tab);
    QVERIFY(request);
    QCOMPARE(request->tone, pdf::PDFAppInfoBarTone::Warning);
    QCOMPARE(request->title, QStringLiteral("This file is damaged"));
    QCOMPARE(request->text, QStringLiteral("PDF4QT repaired it to open it, so something may be missing or differ from the original."));
    QVERIFY(request->isClosable);
    QCOMPARE(request->actions.size(), size_t(1));
    QCOMPARE(request->actions.front().text, QStringLiteral("Details"));
    pdf::PDFAppInfoBar* bar = view->findInfoBarWidget(pdf::PDFAppRestoredFileBar::getBarId());
    QVERIFY(bar);
    QTRY_VERIFY(bar->isVisible());
    QCOMPARE(bar->findChild<QLabel*>(QStringLiteral("infoBarTitle"))->text(), QStringLiteral("This file is damaged"));

    // A change of the user keeps it, the close button removes it
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));
    QVERIFY(FileTestHelper::restoredBar(tab));
    tab->getDocument()->setSaved();
    bar->getCloseButton()->click();
    QTRY_VERIFY(!FileTestHelper::restoredBar(tab));
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("y")));
    tab->getDocument()->setSaved();
    QVERIFY(!FileTestHelper::restoredBar(tab));

    // Closed for these bytes also over a new language of the user interface (the bar is built again then)
    QEvent languageChange(QEvent::LanguageChange);
    QCoreApplication::sendEvent(view, &languageChange);
    QVERIFY(!FileTestHelper::restoredBar(tab));

    // The automatic refresh reads other damaged bytes: they are told again
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QSignalSpy reloadedSpy(refresh, &pdf::PDFAppAutoRefresh::reloaded);
    const QString other = pdftest::AppDocumentSamples::damagedCopy(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Other.pdf"), 3), QStringLiteral("OtherDamaged.pdf"));
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(other)));
    if (!reloadedSpy.wait(5000))
    {
        refresh->checkNow();
    }
    QTRY_VERIFY_WITH_TIMEOUT(reloadedSpy.count() >= 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(3));
    QCOMPARE(tab->getDocument()->getRestoration(), pdf::PDFAppDocumentRestoration::Restored);
    QVERIFY(FileTestHelper::restoredBar(tab));

    // A valid file: the bar goes
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Valid.pdf"), 4))));
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->getPageCount() == 4, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(tab->getDocument()->getRestoration(), pdf::PDFAppDocumentRestoration::None);
    QVERIFY(!FileTestHelper::restoredBar(tab));

    // The last changes, which cannot be read: the stronger text. The sample is made in its own folder: it is written under
    // the name of the file of the first tab, whose automatic refresh would read it and hold it against the rename
    const QString oldestFolder = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("oldest"));
    QVERIFY(QDir().mkpath(oldestFolder));
    pdf::PDFAppDocumentTab* oldest = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::oldestContentSignedDocument(oldestFolder));
    QVERIFY(oldest);
    request = FileTestHelper::restoredBar(oldest);
    QVERIFY(request);
    QCOMPARE(request->title, QStringLiteral("This file is damaged and you may be seeing an old version"));
    QCOMPARE(request->text, QStringLiteral("Its latest changes cannot be read and are not shown. You can save it only as a copy."));

    // A valid file has none
    pdf::PDFAppDocumentTab* valid = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::signedDocument(fixture.folder()));
    QVERIFY(valid);
    QVERIFY(!FileTestHelper::restoredBar(valid));
}

void AppDocumentFileTest::restoredFileBarStates()
{
    pdftest::AppDocumentFixture fixture;

    // A password: the state screen first, the bar with the document
    const QString encrypted = pdftest::AppDocumentSamples::damagedCopy(pdftest::AppDocumentSamples::userPassword(fixture.folder()), QStringLiteral("DamagedEncrypted.pdf"));
    pdf::PDFAppDocumentTab* tab = fixture.open(encrypted);
    QVERIFY(tab);
    QTRY_COMPARE_WITH_TIMEOUT(tab->getDocument()->getState(), pdf::PDFAppDocumentState::PasswordRequired, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(!FileTestHelper::restoredBar(tab));
    QVERIFY(tab->getLoader()->setPassword(pdftest::AppDocumentSamples::getUserPassword()));
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->isReady(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(tab->getDocument()->getRestoration(), pdf::PDFAppDocumentRestoration::Restored);
    QVERIFY(FileTestHelper::restoredBar(tab));

    // An attachment opened from the memory (O18) and Edit a Copy are restored documents too; the copy is no file,
    // which a save could change, and it keeps the question of a signed one
    const QString signedFile = pdftest::AppDocumentSamples::restoredSignedDocument(fixture.folder());
    pdf::PDFAppDocumentTab* memory = fixture.window->openDocumentFromMemory(FileTestHelper::readFile(signedFile), QStringLiteral("Attachment.pdf"), encrypted);
    QVERIFY(memory);
    QTRY_VERIFY_WITH_TIMEOUT(memory->getDocument()->isReady(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(memory->getDocument()->getRestoration(), pdf::PDFAppDocumentRestoration::Restored);
    QVERIFY(FileTestHelper::restoredBar(memory));
    QVERIFY(pdf::PDFAppDocumentFileWriter::isOnlyCopyWritable(memory->getDocument()->getSnapshot()));
    pdf::PDFAppFileDialogs::setSaveFileHandler([](QWidget*, const QString&) { return QString(); });
    QSignalSpy finishedSpy(FileTestHelper::handler(memory), &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(FileTestHelper::handler(memory)->save());
    QVERIFY(FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog")));
    FileTestHelper::click(FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog")), QStringLiteral("cancelButton"));
    QTRY_COMPARE(finishedSpy.count(), 1);

    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(memory->getDocument());
    QVERIFY(copy);
    QCOMPARE(copy->getDocument()->getRestoration(), pdf::PDFAppDocumentRestoration::Restored);
    QVERIFY(FileTestHelper::restoredBar(copy));
}

void AppDocumentFileTest::restoredFileDetails()
{
    // Details: the reasons of the reader. One object of a valid table cannot be read - its number is in the list
    pdftest::AppDocumentFixture fixture;
    const QString source = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Source.pdf"), 2);
    const QString file = fixture.path(QStringLiteral("Damaged.pdf"));
    QByteArray data = FileTestHelper::readFile(source);
    const qsizetype lengthOffset = data.indexOf("/Length ");
    QVERIFY(lengthOffset > 0);
    data.replace(lengthOffset, 7, "/Lengtx");
    const qsizetype objectEnd = data.lastIndexOf(" 0 obj", lengthOffset);
    const qsizetype objectStart = data.lastIndexOf('\n', objectEnd) + 1;
    const QByteArray objectNumber = data.mid(objectStart, objectEnd - objectStart);
    QVERIFY(objectNumber.toInt() > 0);
    QVERIFY(FileTestHelper::replaceFile(file, data));

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    QCOMPARE(tab->getDocument()->getRestoration(), pdf::PDFAppDocumentRestoration::Restored);
    const QStringList reasons = tab->getDocument()->getRestorationReasons();
    QCOMPARE(reasons.size(), 1);
    QVERIFY2(reasons.front().startsWith(QStringLiteral("Object %1: ").arg(QString::fromLatin1(objectNumber))), qPrintable(reasons.front()));

    pdf::PDFAppInfoBar* bar = tab->getView()->findInfoBarWidget(pdf::PDFAppRestoredFileBar::getBarId());
    QVERIFY(bar);
    QCOMPARE(bar->getActionButtons().size(), size_t(1));
    bar->getActionButtons().front()->click();
    pdf::PDFMessageBox* dialog = nullptr;
    QTRY_VERIFY((dialog = FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog"))) != nullptr);
    const QString text = FileTestHelper::texts(dialog);
    QVERIFY2(text.contains(QStringLiteral("What is wrong in this file")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("Damaged.pdf")), qPrintable(text));
    QVERIFY2(text.contains(reasons.front()), qPrintable(text));

    // Close: the bar stays, the button works again
    FileTestHelper::click(dialog, QStringLiteral("closeButton"));
    QTRY_VERIFY(!FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog")));
    QVERIFY(FileTestHelper::restoredBar(tab));
    fixture.settle();
    bar->getActionButtons().front()->click();
    QTRY_VERIFY(FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog")));

    // A copy has the reasons too
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(tab->getDocument());
    QVERIFY(copy);
    QCOMPARE(copy->getDocument()->getRestorationReasons(), reasons);

    // The file is replaced by a valid one: the list of the old bytes goes with the bar
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Valid.pdf"), 4))));
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->getPageCount() == 4, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(tab->getDocument()->getRestorationReasons().isEmpty());
    QTRY_VERIFY(!FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog")));
    QVERIFY(!FileTestHelper::restoredBar(tab));
}

void AppDocumentFileTest::restorationReasons()
{
    // One line for a reason, each once, bounded: a badly damaged file has a warning for each of its objects
    using Document = pdf::PDFAppDocument;
    QCOMPARE(Document::getRestorationReasons(QStringList()), QStringList());
    QCOMPARE(Document::getRestorationReasons(QStringList({ "First\nline", " ", "Second", "First line" })), QStringList({ "First line", "Second" }));

    QStringList warnings;
    for (int i = 0; i < Document::MAXIMUM_RESTORATION_REASONS; ++i)
    {
        warnings << QStringLiteral("Object %1").arg(i);
    }
    QCOMPARE(Document::getRestorationReasons(warnings), warnings);
    warnings << QStringLiteral("Object A") << QStringLiteral("Object 1") << QStringLiteral("Object B");
    const QStringList bounded = Document::getRestorationReasons(warnings);
    QCOMPARE(bounded.size(), Document::MAXIMUM_RESTORATION_REASONS + 1);
    QCOMPARE(bounded.back(), QStringLiteral("\u2026 and 2 more"));

    const QStringList longReason = Document::getRestorationReasons(QStringList(QString(5000, QLatin1Char('x'))));
    QCOMPARE(longReason.size(), 1);
    QCOMPARE(longReason.front().size(), Document::MAXIMUM_RESTORATION_REASON_LENGTH);
    QVERIFY(longReason.front().endsWith(QChar(0x2026)));
}

void AppDocumentFileTest::restoredFileBarLook()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::restoredSignedDocument(fixture.folder()));
    QVERIFY(tab);
    pdf::PDFAppDocumentView* view = tab->getView();
    QPointer<pdf::PDFAppInfoBar> bar = view->findInfoBarWidget(pdf::PDFAppRestoredFileBar::getBarId());
    QVERIFY(bar);
    fixture.settle();

    // Both themes at 1 / 1.5 / 2: the card bg/surface, the badge of the tone Warning (accent/amber), no leak color
    pdf::PDFThemeManager* manager = pdf::PDFThemeManager::getInstance();
    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        manager->setScheme(scheme);
        for (const qreal ratio : { 1.0, 1.5, 2.0 })
        {
            QImage image((QSizeF(bar->size()) * ratio).toSize(), QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(ratio);
            image.fill(Qt::transparent);
            // The bar is masked to its card: without IgnoreMask QWidget::render places the card at the origin
            bar->render(&image, QPoint(), QRegion(), QWidget::RenderFlags(QWidget::DrawChildren | QWidget::IgnoreMask));
            QCOMPARE(FileTestHelper::countLeakPixels(image), 0);

            const QRect card = bar->getCardRect();
            const QPoint surface = (QPointF(card.center().x(), card.top() + 3) * ratio).toPoint();
            QCOMPARE(QColor(image.pixel(surface)).rgb() & 0xFFFFFF, manager->getColor(pdf::PDFThemeColors::BgSurface).rgb() & 0xFFFFFF);
            const pdf::PDFIconBadge* badge = bar->findChild<pdf::PDFIconBadge*>();
            QVERIFY(badge);
            // The circle of the badge beside its icon, in the coordinates of the bar
            const QPointF badgePoint = QPointF(badge->geometry().center()) + QPointF(-9, 0);
            const QColor amber = manager->getColor(pdf::PDFAccentHueColors::getColor(pdf::PDFAccentHue::Amber, pdf::PDFAccentHueColors::Role::Background));
            QCOMPARE(QColor(image.pixel((badgePoint * ratio).toPoint())).rgb() & 0xFFFFFF, amber.rgb() & 0xFFFFFF);
        }
    }
    manager->setScheme(pdf::PDFThemeColors::Scheme::Light);

    // Right-to-left: the badge at the right, the close button at the left
    QApplication::setLayoutDirection(Qt::RightToLeft);
    fixture.settle();
    QTRY_VERIFY(bar->findChild<pdf::PDFIconBadge*>()->geometry().center().x() > bar->width() / 2);
    QVERIFY(bar->getCloseButton()->geometry().center().x() < bar->width() / 2);
    QApplication::setLayoutDirection(Qt::LeftToRight);
    fixture.settle();

    // 720 x 480: the card inside the canvas
    fixture.window->resize(720, 480);
    fixture.settle();
    QTRY_VERIFY(bar->geometry().width() > 0);
    const QRect canvas = view->getPdfWidget()->geometry();
    const QRect card = bar->getCardRect().translated(bar->pos());
    QVERIFY2(canvas.contains(card), qPrintable(QStringLiteral("%1 %2 %3 %4 / %5 %6 %7 %8").arg(card.x()).arg(card.y()).arg(card.width()).arg(card.height()).arg(canvas.x()).arg(canvas.y()).arg(canvas.width()).arg(canvas.height())));

    // A change of the language: the texts of the bar in the new language
    class Translator : public QTranslator
    {
    public:
        virtual bool isEmpty() const override { return false; }
        virtual QString translate(const char* context, const char* sourceText, const char*, int) const override
        {
            return QByteArray(context) == "pdf::PDFAppRestoredFileBar" ? QStringLiteral("§") + QString::fromUtf8(sourceText) : QString();
        }
    };
    Translator translator;
    QCoreApplication::installTranslator(&translator);
    fixture.settle();
    QTRY_COMPARE(FileTestHelper::restoredBar(tab)->title, QStringLiteral("§This file is damaged"));
    QCOMPARE(bar->findChild<QLabel*>(QStringLiteral("infoBarTitle"))->text(), QStringLiteral("§This file is damaged"));
    QCoreApplication::removeTranslator(&translator);
    fixture.settle();
    QTRY_COMPARE(FileTestHelper::restoredBar(tab)->title, QStringLiteral("This file is damaged"));
}

void AppDocumentFileTest::restoredFileBarDeletion_data()
{
    QTest::addColumn<QString>("site");
    QTest::addColumn<bool>("deleteWindow");
    for (const char* site : { "barClosed", "restoredDialog", "details" })
    {
        QTest::newRow(QStringLiteral("%1-tab").arg(QLatin1String(site)).toLatin1().constData()) << QString::fromLatin1(site) << false;
        QTest::newRow(QStringLiteral("%1-window").arg(QLatin1String(site)).toLatin1().constData()) << QString::fromLatin1(site) << true;
    }
}

void AppDocumentFileTest::restoredFileBarDeletion()
{
    // The tab or the window deleted synchronously from the close of the bar and with the question of the copy open
    QFETCH(QString, site);
    QFETCH(bool, deleteWindow);

    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::restoredSignedDocument(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocumentTab> tabGuard(tab);
    const QByteArray original = FileTestHelper::readFile(file);
    std::function<void()> remove = [&fixture, tabGuard, deleteWindow]()
    {
        if (deleteWindow)
        {
            pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
        }
        else
        {
            pdftest::AppDocumentFixture::deleteNow(tabGuard.data());
        }
    };

    QPointer<QWidget> shown;
    if (site == QStringLiteral("barClosed"))
    {
        pdf::PDFAppInfoBar* bar = tab->getView()->findInfoBarWidget(pdf::PDFAppRestoredFileBar::getBarId());
        QVERIFY(bar);
        shown = bar;
        connect(tab->getView(), &pdf::PDFAppDocumentView::infoBarActionTriggered, tab, [&remove](const QString&, const QString&) { remove(); });
        bar->getCloseButton()->click();
        QTRY_VERIFY(!tabGuard || !fixture.window);
    }
    else if (site == QStringLiteral("details"))
    {
        pdf::PDFAppInfoBar* bar = tab->getView()->findInfoBarWidget(pdf::PDFAppRestoredFileBar::getBarId());
        QVERIFY(bar && !bar->getActionButtons().empty());
        bar->getActionButtons().front()->click();
        QTRY_VERIFY((shown = FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog"))) != nullptr);
        remove();
    }
    else
    {
        QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));
        QVERIFY(FileTestHelper::handler(tab)->save());
        shown = FileTestHelper::findDialog(fixture, QStringLiteral("saveRestoredDialog"));
        QVERIFY(shown);
        remove();
    }

    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(30000);
    QTest::qWait(200);
    fixture.settle();
    QVERIFY(!tabGuard);
    QVERIFY(!shown || !shown->isVisible());
    QCOMPARE(FileTestHelper::readFile(file), original);
}

void AppDocumentFileTest::saveChangedDuringWrite()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::large(fixture.folder(), 300);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("First")));
    const quint64 writtenVersion = document->getVersion();

    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->save());
    if (handler->getSaver()->isWriting())
    {
        // The document stays usable: a change during the writing keeps it modified
        QVERIFY(FileTestHelper::modify(document, QStringLiteral("Second")));
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        QVERIFY(finishedSpy.at(0).at(0).toBool());
        QVERIFY(document->isModified());
        QCOMPARE(document->getSavedVersion(), writtenVersion);
        QCOMPARE(FileTestHelper::getTitle(file), QStringLiteral("First"));
    }
    else
    {
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    }
}

void AppDocumentFileTest::writerUnitCases()
{
    // No document, an incremental update of no original data
    pdf::PDFAppDocumentFileWriter::Request request;
    pdf::PDFAppDocumentFileWriter::Result result = pdf::PDFAppDocumentFileWriter::write(request);
    QVERIFY(!result.isSaved);
    QVERIFY(!result.errorMessage.isEmpty());

    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Unit.pdf"), 1));
    QVERIFY(tab);
    request.document = tab->getDocument()->getDocument();
    request.filePath = fixture.path(QStringLiteral("Incremental.pdf"));
    request.isIncremental = true;
    request.originalData = QByteArray("not a pdf");
    result = pdf::PDFAppDocumentFileWriter::write(request);
    QVERIFY(!result.isSaved);
    QVERIFY(!QFileInfo::exists(request.filePath));

    request.originalData = tab->getDocument()->getOriginalData();
    request.version = 7;
    result = pdf::PDFAppDocumentFileWriter::write(request);
    QVERIFY(result.isSaved);
    QCOMPARE(result.version, quint64(7));
    QVERIFY(result.isIncremental);
    QCOMPARE(result.data, FileTestHelper::readFile(request.filePath));

    QCOMPARE(pdf::PDFAppDocumentFileWriter::getSignatureCount(nullptr), 0);
    QVERIFY(!pdf::PDFAppDocumentFileWriter::isWritable(QString()));
    QVERIFY(!pdf::PDFAppDocumentFileWriter::isWritable(fixture.folder()));
    QVERIFY(pdf::PDFAppDocumentFileWriter::isWritable(fixture.path(QStringLiteral("New.pdf"))));
}

void AppDocumentFileTest::autoRefreshReload()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Refresh.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QVERIFY(refresh->isEnabled());
    QCOMPARE(refresh->getWatchedPath(), QFileInfo(file).canonicalFilePath());

    // The undo history is cleared by a reload
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("x")));
    document->setSaved();
    QVERIFY(document->getUndoStack()->canUndo());

    // Another program replaces the file by a document with 5 pages
    const QString other = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Other.pdf"), 5);
    QSignalSpy reloadedSpy(refresh, &pdf::PDFAppAutoRefresh::reloaded);
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(other)));
    if (!reloadedSpy.wait(5000))
    {
        // The watcher of the platform may be slow: the check is forced
        refresh->checkNow();
    }
    QTRY_VERIFY_WITH_TIMEOUT(reloadedSpy.count() >= 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(5));
    QVERIFY(!document->isModified());
    QVERIFY(!document->getUndoStack()->canUndo());
    QCOMPARE(document->getOriginalData(), FileTestHelper::readFile(file));

    // The atomic replace removed the path from the watcher; it is watched again
    QTRY_COMPARE(refresh->getWatchedPath(), QFileInfo(file).canonicalFilePath());
    QVERIFY(refresh->getReloadCount() >= 1);
}

void AppDocumentFileTest::autoRefreshOwnSaveIgnored()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Own.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    pdf::PDFAppAutoRefresh* refresh = handler->getAutoRefresh();

    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Own")));
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->save());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());

    QSignalSpy checkedSpy(refresh, &pdf::PDFAppAutoRefresh::checked);
    QSignalSpy reloadedSpy(refresh, &pdf::PDFAppAutoRefresh::reloaded);
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(checkedSpy.count() >= 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(checkedSpy.last().at(0).value<pdf::PDFAppAutoRefreshReader::Outcome>(), pdf::PDFAppAutoRefreshReader::Outcome::Unchanged);
    QTest::qWait(pdf::PDFAppAutoRefresh::CHECK_DELAY + 300);
    QCOMPARE(reloadedSpy.count(), 0);
    QCOMPARE(tab->getDocument()->getSavedVersion(), tab->getDocument()->getVersion());
}

void AppDocumentFileTest::autoRefreshUnsavedKeep()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Keep.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Mine")));

    const QString other = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Theirs.pdf"), 4);
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(other)));
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(refresh->getDialog(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    pdf::PDFMessageBox* dialog = refresh->getDialog();
    QCOMPARE(dialog->objectName(), QStringLiteral("refreshUnsavedDialog"));
    QCOMPARE(dialog->getActionButtons().at(0)->objectName(), QStringLiteral("reloadButton"));

    // Keep My Version: the document is not touched, the kept file is not offered again
    QSignalSpy checkedSpy(refresh, &pdf::PDFAppAutoRefresh::checked);
    FileTestHelper::click(dialog, QStringLiteral("keepButton"));
    QTRY_VERIFY(!refresh->getDialog());
    QVERIFY(document->isModified());
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(2));

    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(checkedSpy.count() >= 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QTest::qWait(100);
    QVERIFY(!refresh->getDialog());

    // My version replaces the file by Save
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->save());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(FileTestHelper::getPageCount(file), 2);
}

void AppDocumentFileTest::autoRefreshUnsavedReload()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Lose.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Mine")));

    const QString other = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Theirs.pdf"), 3);
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(other)));
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(refresh->getDialog(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());

    QSignalSpy reloadedSpy(refresh, &pdf::PDFAppAutoRefresh::reloaded);
    FileTestHelper::click(refresh->getDialog(), QStringLiteral("reloadButton"));
    QTRY_COMPARE(reloadedSpy.count(), 1);
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(3));
    QVERIFY(!document->isModified());
}

void AppDocumentFileTest::autoRefreshSwitch()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Switch.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    pdf::PDFAppAutoRefresh* refresh = handler->getAutoRefresh();

    QSignalSpy stateSpy(handler, &pdf::PDFAppDocumentCommandHandler::stateChanged);
    fixture.window->updateCommandStates();
    QVERIFY(fixture.window->getCommandAction(pdf::PDFAppCommands::autoRefresh())->isChecked());
    handler->execute(pdf::PDFAppCommands::autoRefresh());
    QVERIFY(stateSpy.count() > 0);
    QVERIFY(!refresh->isEnabled());
    QVERIFY(refresh->getWatchedPath().isEmpty());

    // A changed file is not read while the switch is off
    QSignalSpy checkedSpy(refresh, &pdf::PDFAppAutoRefresh::checked);
    const QString other = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Off.pdf"), 6);
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(other)));
    refresh->checkNow();
    QTest::qWait(pdf::PDFAppAutoRefresh::CHECK_DELAY + 300);
    QCOMPARE(checkedSpy.count(), 0);
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(2));

    // The switch on again checks the next change
    refresh->setEnabled(true);
    QCOMPARE(refresh->getWatchedPath(), QFileInfo(file).canonicalFilePath());
    QSignalSpy reloadedSpy(refresh, &pdf::PDFAppAutoRefresh::reloaded);
    refresh->checkNow();
    QTRY_COMPARE_WITH_TIMEOUT(reloadedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(6));
}

void AppDocumentFileTest::autoRefreshSettingOff()
{
    pdftest::AppDocumentFixture fixture;
    QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::documentAutoRefresh(), false).isError());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Setting.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(!handler->getAutoRefresh()->isEnabled());
    QVERIFY(!handler->isChecked(pdf::PDFAppCommands::autoRefresh()));
    QVERIFY(handler->getAutoRefresh()->getWatchedPath().isEmpty());
}

void AppDocumentFileTest::autoRefreshHostileFiles()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Hostile.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QSignalSpy checkedSpy(refresh, &pdf::PDFAppAutoRefresh::checked);
    QSignalSpy reloadedSpy(refresh, &pdf::PDFAppAutoRefresh::reloaded);
    const QByteArray original = FileTestHelper::readFile(file);

    // Garbage, a truncated file and an empty file are ignored (a file being written)
    for (const QByteArray& data : { QByteArray("garbage %PDF"), original.left(original.size() / 2), QByteArray() })
    {
        QVERIFY(FileTestHelper::replaceFile(file, data));
        const int count = checkedSpy.count();
        refresh->checkNow();
        QTRY_VERIFY_WITH_TIMEOUT(checkedSpy.count() > count, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        QCOMPARE(reloadedSpy.count(), 0);
        QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(2));
    }

    // A missing file is watched again, when it appears
    QVERIFY(QFile::remove(file));
    const int count = checkedSpy.count();
    refresh->checkNow();
    // A check of a notification of the previous write may still end before it
    QTRY_VERIFY_WITH_TIMEOUT(checkedSpy.count() > count &&
                             checkedSpy.last().at(0).value<pdf::PDFAppAutoRefreshReader::Outcome>() == pdf::PDFAppAutoRefreshReader::Outcome::Missing, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    const QString other = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Back.pdf"), 4);
    QVERIFY(QFile::copy(other, file));
    refresh->checkNow();
    QTRY_COMPARE_WITH_TIMEOUT(reloadedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(4));
}

void AppDocumentFileTest::autoRefreshReaderUnit()
{
    using Reader = pdf::PDFAppAutoRefreshReader;
    QTemporaryDir directory;
    const QString missing = QDir(directory.path()).absoluteFilePath(QStringLiteral("missing.pdf"));
    QCOMPARE(Reader::read(missing, QByteArray()).outcome, Reader::Outcome::Missing);
    QCOMPARE(Reader::read(directory.path(), QByteArray()).outcome, Reader::Outcome::Failed);

    const QString file = pdftest::AppDocumentSamples::simple(directory.path(), QStringLiteral("Unit.pdf"), 1);
    const QByteArray data = FileTestHelper::readFile(file);
    QCOMPARE(Reader::read(file, data).outcome, Reader::Outcome::Unchanged);
    const Reader::Result changed = Reader::read(file, QByteArray("other"));
    QCOMPARE(changed.outcome, Reader::Outcome::Changed);
    QVERIFY(!changed.document.isNull());
    QCOMPARE(changed.data, data);
    QVERIFY(!changed.isPasswordProtected);

    const QString encrypted = pdftest::AppDocumentSamples::userPassword(directory.path());
    QCOMPARE(Reader::read(encrypted, QByteArray()).outcome, Reader::Outcome::PasswordRequired);
    const QString owner = pdftest::AppDocumentSamples::ownerPassword(directory.path());
    const Reader::Result ownerResult = Reader::read(owner, QByteArray());
    QCOMPARE(ownerResult.outcome, Reader::Outcome::Changed);
    QVERIFY(ownerResult.isPasswordProtected);
}

void AppDocumentFileTest::autoRefreshQueuedChecks()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Queued.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    QPointer<pdf::PDFAppDocument> document = tab->getDocument();
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    pdf::PDFAppAutoRefresh* refresh = handler->getAutoRefresh();
    QSignalSpy checkedSpy(refresh, &pdf::PDFAppAutoRefresh::checked);

    // A check requested while another one reads the file is done after it: the
    // newest file is shown
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::large(fixture.folder(), 400))));
    refresh->checkNow();
    QVERIFY(refresh->isChecking());
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Third.pdf"), 3))));
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(document->getPageCount() == 3 && !refresh->isChecking(), 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(checkedSpy.count() >= 2);

    // A check during an own save waits for the save (the written file is not a
    // change of another program)
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Saving")));
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->save());
    const int checks = checkedSpy.count();
    refresh->checkNow();
    QVERIFY(!refresh->isChecking());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QTRY_VERIFY_WITH_TIMEOUT(checkedSpy.count() > checks, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(!refresh->getDialog());
    QVERIFY(!document->isModified());

    // More unsaved changes are counted in the question
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("One")));
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Two")));
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Fourth.pdf"), 4))));
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(refresh->getDialog(), 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    bool hasCount = false;
    for (const QLabel* label : refresh->getDialog()->findChildren<QLabel*>())
    {
        hasCount = hasCount || label->text().contains(QStringLiteral("2 changes"));
    }
    QVERIFY(hasCount);
    FileTestHelper::click(refresh->getDialog(), QStringLiteral("keepButton"));
    QTRY_VERIFY(!refresh->getDialog());
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(3));

    // The file replaced by an encrypted one (no unsaved changes): the tab asks for
    // its password
    document->setSaved();
    QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::userPassword(fixture.folder()))));
    refresh->checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(document && document->getState() == pdf::PDFAppDocumentState::PasswordRequired, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(refresh->getReloadCount() > 0, true);
}

void AppDocumentFileTest::autoRefreshFileRecreated()
{
    // The file is deleted and written again later (a program writes a new file in
    // place of the old one): the path is watched again and the new file is shown
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Recreated.pdf"), 2);
    const QByteArray other = FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Other.pdf"), 5));
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QCOMPARE(refresh->getWatchedPath(), QFileInfo(file).canonicalFilePath());

    // A reader of the file (the thumbnail of Recent) blocks the deletion on Windows for a moment
    QTRY_VERIFY_WITH_TIMEOUT(QFile::remove(file) || !QFile::exists(file), 10000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QTest::qWait(pdf::PDFAppAutoRefresh::REWATCH_INTERVAL + pdf::PDFAppAutoRefresh::CHECK_DELAY);
    QCOMPARE(document->getPageCount(), pdf::PDFInteger(2));

    QFile written(file);
    QVERIFY(written.open(QIODevice::WriteOnly));
    QCOMPARE(written.write(other), other.size());
    written.close();
    QTRY_COMPARE_WITH_TIMEOUT(document->getPageCount(), pdf::PDFInteger(5), 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
}

void AppDocumentFileTest::printDialogDefaults()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder(), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Print.pdf"), 4));
    QVERIFY(tab);

    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->isVisible());
    QVERIFY(!FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));

    // Two printers, the default first; the state of the printer
    QCOMPARE(dialog->getPrinters().size(), size_t(2));
    QCOMPARE(dialog->getPrinterIndex(), 0);
    QCOMPARE(dialog->getPrinterCombo()->currentText(), QStringLiteral("Test Printer 1"));
    QCOMPARE(dialog->getPrinterStatusText(), QStringLiteral("Ready · Office"));
    QVERIFY(dialog->getPrinter());
    QVERIFY(!dialog->getNoPrinterNote()->isVisibleTo(dialog));

    // printer-line 1232:28722: Printer properties… right of the printer (Windows), here
    // disabled - a test printer writes a file, it has no driver
    QCOMPARE(dialog->getPropertiesButton()->isVisibleTo(dialog), pdf::PDFAppPrinters::isPrinterPropertiesSupported());
    QVERIFY(!dialog->getPropertiesButton()->isEnabled());

    // All pages, one copy, Auto, fit to page, color
    QCOMPARE(dialog->getPageSelection()->getMode(), pdf::PDFPageSelection::Mode::All);
    const pdf::PDFAppPrintSettings settings = dialog->getSettings();
    QCOMPARE(settings.pages.size(), size_t(4));
    QCOMPARE(settings.copies, 1);
    QCOMPARE(settings.orientation, pdf::PDFAppPrintOrientation::Auto);
    QCOMPARE(settings.scaling, pdf::PDFAppPrintScaling::FitToPage);
    QVERIFY(!settings.isGrayscale);
    QVERIFY(settings.pageSize.isValid());
    QVERIFY(!dialog->getScaleSpinBox()->isEnabled());
    QVERIFY(!dialog->getCollateCheckBox()->isEnabled());
    QVERIFY(dialog->getPrintButton()->isEnabled());
    QVERIFY(dialog->getPrintButton()->isDefault());
    QVERIFY(dialog->getSummaryText().contains(QStringLiteral("4")));
    QVERIFY(dialog->getPreviewText().startsWith(QStringLiteral("Page 1")));
    QVERIFY(dialog->getPaperText().contains(QStringLiteral("fit to page")));

    // Custom scaling enables the field; grayscale; another printer
    dialog->getScalingControl()->setCurrentIndex(2);
    QVERIFY(dialog->getScaleSpinBox()->isEnabled());
    dialog->getScaleSpinBox()->setValue(150);
    dialog->getColorControl()->setCurrentIndex(1);
    dialog->getOrientationControl()->setCurrentIndex(2);
    const pdf::PDFAppPrintSettings changed = dialog->getSettings();
    QCOMPARE(changed.scaling, pdf::PDFAppPrintScaling::Custom);
    QCOMPARE(changed.customScale, 150);
    QVERIFY(changed.isGrayscale);
    QCOMPARE(changed.orientation, pdf::PDFAppPrintOrientation::Landscape);
    QVERIFY(dialog->getPaperText().contains(QStringLiteral("150")));
    dialog->setPrinterIndex(1);
    QCOMPARE(dialog->getPrinterIndex(), 1);
    QVERIFY(dialog->getPrinter()->outputFileName().endsWith(QStringLiteral("printed-2.pdf")));

    // An invalid range disables Print
    dialog->setRange(QStringLiteral("9-12"));
    QVERIFY(!dialog->getPageSelection()->isValid());
    QVERIFY(!dialog->getPrintButton()->isEnabled());
    QVERIFY(dialog->getSettings().pages.empty());

    // Cancel closes the dialog, no job
    dialog->getCancelButton()->click();
    QTRY_VERIFY(!FileTestHelper::handler(tab)->getPrintController()->getDialog());
    QVERIFY(!FileTestHelper::handler(tab)->getPrintController()->isPrinting());
    QVERIFY(FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));
}

void AppDocumentFileTest::printSelectedPagesPreselected()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Selected.pdf"), 6));
    QVERIFY(tab);

    // Thumbnails 2, 4, 5 selected (O9): the mode Selected
    tab->getView()->setSelectedPages({ 1, 3, 4 });
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    QCOMPARE(dialog->getPageSelection()->getMode(), pdf::PDFPageSelection::Mode::Selected);
    const std::vector<pdf::PDFInteger> expected = { 1, 3, 4 };
    QCOMPARE(dialog->getSettings().pages, expected);
    dialog->reject();
    QTRY_VERIFY(!FileTestHelper::handler(tab)->getPrintController()->getDialog());

    // Only the current page selected: All
    tab->getView()->setSelectedPages({});
    dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    QCOMPARE(dialog->getPageSelection()->getMode(), pdf::PDFPageSelection::Mode::All);
    dialog->reject();
}

void AppDocumentFileTest::printToFile()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("ToFile.pdf"), 5));
    QVERIFY(tab);
    pdf::PDFAppPrintController* controller = FileTestHelper::handler(tab)->getPrintController();

    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->setRange(QStringLiteral("2-4"));
    QCOMPARE(dialog->getSettings().pages.size(), size_t(3));

    QSignalSpy finishedSpy(controller, &pdf::PDFAppPrintController::printFinished);
    dialog->getPrintButton()->click();
    QVERIFY(controller->isPrinting() || finishedSpy.count() == 1);
    if (controller->isPrinting())
    {
        // The document stays usable; the operation Print shows the progress on the tab
        QVERIFY(!tab->getDocument()->isBlockedByOperation());
        QVERIFY(FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::saveAs()));
        QVERIFY(!FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));
    }
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());

    QVERIFY(controller->getLastResult().isCompleted);
    QCOMPARE(controller->getLastResult().printedCount, 3);
    QCOMPARE(FileTestHelper::getPageCount(fixture.path(QStringLiteral("printed-1.pdf"))), 3);
    QVERIFY(!tab->getView()->findInfoBar(pdf::PDFAppPrintController::getInfoBarId()));
    QVERIFY(tab->getDocument()->getOperations().empty());
    QVERIFY(tab->getView()->getStatusBar()->getMessage().contains(QStringLiteral("Test Printer 1")));
}

void AppDocumentFileTest::printPortPrompt()
{
    // Step 9, N5: a printer, whose port asks for a file (Windows PORTPROMPT: -
    // Microsoft Print to PDF, XPS Document Writer), gets its file from a dialog in the
    // thread of the user interface before the job; the driver never asks from the
    // worker of the job, and a cancel is no error of the printer
    pdftest::AppDocumentFixture fixture;
    const QString folder = fixture.folder();
    pdf::PDFAppPrinters::setProvider([folder]()
    {
        pdf::PDFAppPrinterInfo info;
        info.name = QStringLiteral("Print to File Printer");
        info.isDefault = true;
        info.stateText = QStringLiteral("Ready");
        info.outputFile = QDir(folder).absoluteFilePath(QStringLiteral("driver-default.pdf"));
        info.isPortPrompt = true;
        info.outputSuffix = QStringLiteral("pdf");
        return std::vector<pdf::PDFAppPrinterInfo>{ info };
    });

    struct Request
    {
        QWidget* parent = nullptr;
        QString proposedPath;
        bool isGuiThread = false;
    };
    std::vector<Request> requests;
    QString answer;
    pdf::PDFAppFileDialogs::setPrintFileHandler([&requests, &answer](QWidget* parent, const QString& proposedPath)
    {
        requests.push_back(Request{ parent, proposedPath, QThread::currentThread() == qApp->thread() });
        return answer;
    });

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Contract.pdf"), 3));
    QVERIFY(tab);
    pdf::PDFAppPrintController* controller = FileTestHelper::handler(tab)->getPrintController();
    QSignalSpy finishedSpy(controller, &pdf::PDFAppPrintController::printFinished);

    // Cancel of the file dialog: nothing printed, no error, the printing can start again
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();

    // A0: the answer of the file dialog comes from the event loop; meanwhile the job waits and Print cannot be used
    QVERIFY(!controller->isPrinting());
    QVERIFY(!FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));
    pdftest::AppDocumentFixture::settle();
    QCOMPARE(requests.size(), size_t(1));
    QVERIFY(requests[0].isGuiThread);
    QCOMPARE(requests[0].parent, tab->window());
    QCOMPARE(QDir::cleanPath(requests[0].proposedPath), QDir::cleanPath(QDir(folder).absoluteFilePath(QStringLiteral("Contract.pdf"))));
    QVERIFY(!controller->isPrinting());
    QVERIFY(!controller->getErrorDialog());
    QCOMPARE(finishedSpy.count(), 0);
    QVERIFY(!QFileInfo::exists(QDir(folder).absoluteFilePath(QStringLiteral("driver-default.pdf"))));
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), QStringLiteral("Printing canceled"));
    QVERIFY(FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));

    // A chosen file: the job writes the file, which the user has chosen
    answer = QDir(folder).absoluteFilePath(QStringLiteral("chosen output.pdf"));
    dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    pdftest::AppDocumentFixture::settle();    // A0: the handler answers from the event loop
    QCOMPARE(requests.size(), size_t(2));
    QVERIFY(requests[1].isGuiThread);
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(controller->getLastResult().isCompleted);
    QCOMPARE(FileTestHelper::getPageCount(answer), 3);
    QVERIFY(!QFileInfo::exists(QDir(folder).absoluteFilePath(QStringLiteral("driver-default.pdf"))));

    // A printer without a port prompt never asks
    FileTestHelper::setTestPrinters(folder);
    dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(requests.size(), size_t(2));
    QCOMPARE(FileTestHelper::getPageCount(fixture.path(QStringLiteral("printed-1.pdf"))), 3);

    // The tab deleted from the file dialog: nothing printed, no crash of the controller
    pdf::PDFAppPrinters::setProvider([folder]()
    {
        pdf::PDFAppPrinterInfo info;
        info.name = QStringLiteral("Print to File Printer");
        info.isDefault = true;
        info.outputFile = QDir(folder).absoluteFilePath(QStringLiteral("driver-default.pdf"));
        info.isPortPrompt = true;
        info.outputSuffix = QStringLiteral("pdf");
        return std::vector<pdf::PDFAppPrinterInfo>{ info };
    });
    QPointer<pdf::PDFAppDocumentTab> tabGuard(tab);
    const QString deletedAnswer = QDir(folder).absoluteFilePath(QStringLiteral("deleted.pdf"));
    pdf::PDFAppFileDialogs::setPrintFileHandler([&tabGuard, deletedAnswer](QWidget*, const QString&)
    {
        pdftest::AppDocumentFixture::deleteNow(tabGuard.data());
        return deletedAnswer;
    });
    dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    pdftest::AppDocumentFixture::settle();
    QVERIFY(!tabGuard);
    QVERIFY(!QFileInfo::exists(deletedAnswer));
}

void AppDocumentFileTest::printPortPromptFileDialog()
{
    // A0: the file of a printer with a port prompt comes from the file dialog of the system shown without a nested
    // event loop (a child of the window, modal); the job prints, when the file comes
    pdftest::AppDocumentFixture fixture;
    const QString folder = fixture.folder();
    pdf::PDFAppPrinters::setProvider([folder]()
    {
        pdf::PDFAppPrinterInfo info;
        info.name = QStringLiteral("Print to File Printer");
        info.isDefault = true;
        info.stateText = QStringLiteral("Ready");
        info.outputFile = QDir(folder).absoluteFilePath(QStringLiteral("driver-default.pdf"));
        info.isPortPrompt = true;
        info.outputSuffix = QStringLiteral("pdf");
        return std::vector<pdf::PDFAppPrinterInfo>{ info };
    });
    pdf::PDFAppFileDialogs::setPrintFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Dialog print.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppPrintController* controller = FileTestHelper::handler(tab)->getPrintController();
    QSignalSpy finishedSpy(controller, &pdf::PDFAppPrintController::printFinished);

    pdftest::NestedEventLoopGuard loopGuard;
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    pdf::PDFAppFileDialogRequest* request = pdftest::AppAsyncDialogs::findFileRequest();
    QVERIFY(request);
    QCOMPARE(request->getSettings().title, QStringLiteral("Print to File"));
    QCOMPARE(QFileInfo(request->getSettings().path).fileName(), QStringLiteral("Dialog print.pdf"));
    QVERIFY(request->getDialog() && request->getDialog()->isVisible());
    QCOMPARE(request->getDialog()->parentWidget(), static_cast<QWidget*>(tab->window()));
    fixture.settle();
    QVERIFY(!controller->isPrinting());
    QCOMPARE(finishedSpy.count(), 0);

    const QString chosen = QDir(folder).absoluteFilePath(QStringLiteral("chosen by the dialog.pdf"));
    QVERIFY(pdftest::AppAsyncDialogs::answerFile(chosen));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(controller->getLastResult().isCompleted);
    QCOMPARE(FileTestHelper::getPageCount(chosen), 2);
    QVERIFY(!QFileInfo::exists(QDir(folder).absoluteFilePath(QStringLiteral("driver-default.pdf"))));

    // The tab closed while the file dialog is open: nothing is printed, the dialog stays until the user closes it
    dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    QPointer<QFileDialog> fileDialog = pdftest::AppAsyncDialogs::findFileRequest() ? pdftest::AppAsyncDialogs::findFileRequest()->getDialog() : nullptr;
    QVERIFY(fileDialog);
    pdftest::AppDocumentFixture::deleteNow(tab);
    fixture.settle();
    QVERIFY(!pdftest::AppAsyncDialogs::findFileRequest());
    QVERIFY(fileDialog);
    fileDialog->reject();
    fixture.settle();
    QCOMPARE(finishedSpy.count(), 1);
}

void AppDocumentFileTest::printPortPromptDocumentNotReady()
{
    // The document is not shown any more, when the file of a port prompt comes (read again while the dialog was
    // open): nothing is printed and the controller announces its state again - the end of the dialog enables Print,
    // which the open dialog has disabled, so the command does not keep a stale state
    pdftest::AppDocumentFixture fixture;
    const QString folder = fixture.folder();
    pdf::PDFAppPrinters::setProvider([folder]()
    {
        pdf::PDFAppPrinterInfo info;
        info.name = QStringLiteral("Print to File Printer");
        info.isDefault = true;
        info.stateText = QStringLiteral("Ready");
        info.outputFile = QDir(folder).absoluteFilePath(QStringLiteral("driver-default.pdf"));
        info.isPortPrompt = true;
        info.outputSuffix = QStringLiteral("pdf");
        return std::vector<pdf::PDFAppPrinterInfo>{ info };
    });
    const QString chosen = QDir(folder).absoluteFilePath(QStringLiteral("not printed.pdf"));
    pdf::PDFAppFileDialogs::setPrintFileHandler([chosen](QWidget*, const QString&) { return chosen; });

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Not ready.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    pdf::PDFAppPrintController* controller = handler->getPrintController();
    QSignalSpy finishedSpy(controller, &pdf::PDFAppPrintController::printFinished);

    pdftest::NestedEventLoopGuard loopGuard;
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    QVERIFY(!handler->isEnabled(pdf::PDFAppCommands::print()));

    pdf::PDFAppDocument* document = tab->getDocument();
    document->setPasswordRequired(document->getFilePath());
    QVERIFY(!document->isReady());
    QSignalSpy stateSpy(controller, &pdf::PDFAppPrintController::stateChanged);
    fixture.settle();
    QVERIFY(stateSpy.count() >= 1);
    QVERIFY(!controller->isPrinting());
    QVERIFY(!controller->canPrint());
    QCOMPARE(finishedSpy.count(), 0);
    QVERIFY(!QFileInfo::exists(chosen));
}

void AppDocumentFileTest::printCopiesAndCollate()
{
    pdf::PDFAppPrintSettings settings;
    settings.pages = { 0, 1, 2 };
    settings.copies = 2;
    settings.collate = true;
    std::vector<pdf::PDFAppPrintJob::Item> items = pdf::PDFAppPrintJob::getItems(settings);
    QCOMPARE(items.size(), size_t(6));
    QCOMPARE(items[2].pageIndex, pdf::PDFInteger(2));
    QCOMPARE(items[3].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(items[3].copy, 1);

    settings.collate = false;
    items = pdf::PDFAppPrintJob::getItems(settings);
    QCOMPARE(items[0].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(items[1].pageIndex, pdf::PDFInteger(0));
    QCOMPARE(items[1].copy, 1);
    QCOMPARE(items[2].pageIndex, pdf::PDFInteger(1));

    // Hostile values are bounded
    settings.copies = 100000;
    settings.pages = { 0 };
    QCOMPARE(pdf::PDFAppPrintJob::getItems(settings).size(), size_t(pdf::PDFAppPrintSettings::MAXIMUM_COPIES));
    settings.copies = -5;
    QCOMPARE(pdf::PDFAppPrintJob::getItems(settings).size(), size_t(1));

    // The job prints the copies (two copies of two pages = four pages)
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Copies.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->setCopies(2);
    QVERIFY(dialog->getCollateCheckBox()->isEnabled());
    dialog->getCollateCheckBox()->setChecked(false);
    QVERIFY(dialog->getSummaryText().contains(QStringLiteral("2 copies")));
    // Phase 1 has no two-sided printing (O14): the summary never speaks of sides
    QVERIFY(!dialog->getSummaryText().contains(QStringLiteral("side")));
    pdf::PDFAppPrintController* controller = FileTestHelper::handler(tab)->getPrintController();
    QSignalSpy finishedSpy(controller, &pdf::PDFAppPrintController::printFinished);
    dialog->getPrintButton()->click();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(FileTestHelper::getPageCount(fixture.path(QStringLiteral("printed-1.pdf"))), 4);
}

void AppDocumentFileTest::printPreview()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Preview.pdf"), 3));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);

    QTRY_VERIFY_WITH_TIMEOUT(!dialog->getPreview()->getImage().isNull(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(!dialog->getPreviousButton()->isEnabled());
    QVERIFY(dialog->getNextButton()->isEnabled());
    QCOMPARE(dialog->getPreviewText(), QStringLiteral("Page 1 · 1 of 3"));

    // The page has dark text on the white paper
    const QImage image = dialog->getPreview()->getImage().convertToFormat(QImage::Format_ARGB32);
    int darkPixels = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            darkPixels += qGray(image.pixel(x, y)) < 128 ? 1 : 0;
        }
    }
    QVERIFY(darkPixels > 0);

    QSignalSpy renderedSpy(dialog, &pdf::PDFAppPrintDialog::previewRendered);
    dialog->getNextButton()->click();
    QCOMPARE(dialog->getPreviewIndex(), 1);
    QCOMPARE(dialog->getPreviewText(), QStringLiteral("Page 2 · 2 of 3"));
    QTRY_VERIFY_WITH_TIMEOUT(renderedSpy.count() >= 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    dialog->getNextButton()->click();
    QVERIFY(!dialog->getNextButton()->isEnabled());
    dialog->getPreviousButton()->click();
    QCOMPARE(dialog->getPreviewIndex(), 1);

    // Landscape paper in the preview; grayscale preview
    dialog->getOrientationControl()->setCurrentIndex(2);
    QVERIFY(dialog->getPreview()->getPaperSize().width() > dialog->getPreview()->getPaperSize().height());
    dialog->getColorControl()->setCurrentIndex(1);
    renderedSpy.clear();
    QTRY_VERIFY_WITH_TIMEOUT(renderedSpy.count() >= 1 && !dialog->isPreviewRendering(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(dialog->getPreview()->getImage().isGrayscale());

    // A smaller range moves the preview back into it
    dialog->setRange(QStringLiteral("1"));
    QCOMPARE(dialog->getPreviewIndex(), 0);
    dialog->reject();
}

void AppDocumentFileTest::helpKeyBlockedByPrintDialog()
{
    // The print dialog is a modal dialog (the plan, chapter 5): F1 does nothing, the
    // dialog stays; closed, F1 opens the topic of the document
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("HelpPrint.pdf"), 2));
    QVERIFY(tab);
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.data()));
    QPointer<pdf::PDFAppPrintDialog> dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->isVisible() && dialog->isActiveWindow());
    QVERIFY(dialog->isModal());

    fixture.pressHelpKey();
    QVERIFY(!fixture.window->findHelpTab());
    QCOMPARE(fixture.currentDocumentTab(), tab);
    QVERIFY(dialog && dialog->isVisible());

    dialog->reject();
    fixture.settle();
    QVERIFY(!dialog || !dialog->isVisible());
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.data()));
    fixture.pressHelpKey();
    QCOMPARE(fixture.getShownHelpTopic(), QStringLiteral("read-documents"));
}

void AppDocumentFileTest::printNoPrinter()
{
    pdftest::AppDocumentFixture fixture;
    bool hasPrinter = false;
    const QString folder = fixture.folder();
    pdf::PDFAppPrinters::setProvider([&hasPrinter, folder]()
    {
        std::vector<pdf::PDFAppPrinterInfo> printers;
        if (hasPrinter)
        {
            pdf::PDFAppPrinterInfo info;
            info.name = QStringLiteral("Added Printer");
            info.isReady = false;
            info.stateText = QStringLiteral("Not responding");
            info.outputFile = QDir(folder).absoluteFilePath(QStringLiteral("added.pdf"));
            info.pageSizes = { QPageSize(QPageSize::A5) };
            printers.push_back(info);
        }
        return printers;
    });

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("NoPrinter.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);

    // 1029:24881: the printer-bound controls are disabled, the note with Refresh
    QCOMPARE(dialog->getPrinterIndex(), -1);
    QVERIFY(!dialog->getPrinter());
    QVERIFY(dialog->getNoPrinterNote()->isVisibleTo(dialog));
    QVERIFY(!dialog->getPrintButton()->isEnabled());
    QVERIFY(!dialog->getPrinterCombo()->isEnabled());
    QCOMPARE(dialog->getPrinterCombo()->currentText(), QStringLiteral("No printer found"));
    QVERIFY(!dialog->getCopiesSpinBox()->isEnabled());
    QVERIFY(!dialog->getPaperCombo()->isEnabled());
    QVERIFY(dialog->getOrientationControl()->isEnabled());
    QVERIFY(dialog->getPaperCombo()->count() > 0);

    // printer-line 1232:28729: Printer properties… keeps its place disabled (stable
    // button order), a platform without the settings of a driver has none (1237:166095)
    QCOMPARE(dialog->getPropertiesButton()->isVisibleTo(dialog), pdf::PDFAppPrinters::isPrinterPropertiesSupported());
    QVERIFY(!dialog->getPropertiesButton()->isEnabled());
    pdf::PDFAppPrinters::setPropertiesHandler([](QWidget*, QPrinter*, const pdf::PDFAppPrinterInfo&) { return false; });
    QVERIFY(pdf::PDFAppPrinters::isPrinterPropertiesSupported());
    dialog->getRefreshButton()->click();
    QVERIFY(dialog->getPropertiesButton()->isVisibleTo(dialog));
    QVERIFY(!dialog->getPropertiesButton()->isEnabled());
    fixture.settle();
    {
        QWidget* combo = dialog->getPrinterCombo();
        QWidget* button = dialog->getPropertiesButton();
        QCOMPARE(button->parentWidget(), combo->parentWidget());
        QCOMPARE(button->geometry().left(), combo->geometry().right() + 1 + 8);
        QCOMPARE(button->geometry().center().y(), combo->geometry().center().y());
    }

    // A printer added in the system: Refresh keeps the settings
    dialog->getColorControl()->setCurrentIndex(1);
    hasPrinter = true;
    dialog->getRefreshButton()->click();
    QCOMPARE(dialog->getPrinterIndex(), 0);
    QVERIFY(!dialog->getNoPrinterNote()->isVisibleTo(dialog));
    QVERIFY(dialog->getPrintButton()->isEnabled());
    QVERIFY(dialog->getSettings().isGrayscale);
    QCOMPARE(dialog->getPaperCombo()->count(), 1);
    QVERIFY(dialog->getPrinterStatusText().startsWith(QStringLiteral("Not responding")));
    QVERIFY(dialog->getPropertiesButton()->isVisibleTo(dialog));
    QVERIFY(dialog->getPropertiesButton()->isEnabled());
    dialog->reject();
    pdf::PDFAppPrinters::setPropertiesHandler(pdf::PDFAppPrinters::PropertiesHandler());
}

void AppDocumentFileTest::printStop()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::large(fixture.folder(), 400));
    QVERIFY(tab);
    pdf::PDFAppPrintController* controller = FileTestHelper::handler(tab)->getPrintController();
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->setCopies(3);

    QSignalSpy finishedSpy(controller, &pdf::PDFAppPrintController::printFinished);
    dialog->getPrintButton()->click();
    QVERIFY(controller->isPrinting());

    // The notification bar 1030:25657 with Stop
    const pdf::PDFAppInfoBarRequest* bar = tab->getView()->findInfoBar(pdf::PDFAppPrintController::getInfoBarId());
    QVERIFY(bar);
    QCOMPARE(bar->tone, pdf::PDFAppInfoBarTone::Progress);
    QVERIFY(bar->title.contains(QStringLiteral("Test Printer 1")));
    QCOMPARE(bar->actions.size(), size_t(1));
    QVERIFY(!bar->isClosable);
    QCOMPARE(tab->getDocument()->getOperations().size(), size_t(1));
    QCOMPARE(tab->getDocument()->getOperations().front()->getKind(), pdf::PDFAppDocumentOperationKind::Print);

    // Stop from the bar
    Q_EMIT tab->getView()->infoBarActionTriggered(pdf::PDFAppPrintController::getInfoBarId(), QStringLiteral("stop"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(controller->getLastResult().isCanceled || controller->getLastResult().isCompleted);
    QVERIFY(!controller->getErrorDialog());
    QVERIFY(!tab->getView()->findInfoBar(pdf::PDFAppPrintController::getInfoBarId()));

    // The close-running dialog of package A stops the job by the operation
    dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    QVERIFY(controller->isPrinting());
    tab->getDocument()->getOperations().front()->requestCancel();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(controller->getLastResult().isCanceled || controller->getLastResult().isCompleted);
}

void AppDocumentFileTest::printErrorPrintTheRest()
{
    pdftest::AppDocumentFixture fixture;
    const QString badOutput = fixture.path(QStringLiteral("missing/folder/out.pdf"));
    pdf::PDFAppPrinters::setProvider([badOutput]()
    {
        pdf::PDFAppPrinterInfo info;
        info.name = QStringLiteral("Broken Printer");
        info.outputFile = badOutput;
        return std::vector<pdf::PDFAppPrinterInfo>{ info };
    });

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Error.pdf"), 4));
    QVERIFY(tab);
    pdf::PDFAppPrintController* controller = FileTestHelper::handler(tab)->getPrintController();
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->setRange(QStringLiteral("2-3"));
    dialog->getPrintButton()->click();

    // 1030:25672: Printing stopped - Close / Print the Rest…
    QTRY_VERIFY_WITH_TIMEOUT(controller->getErrorDialog(), 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    pdf::PDFMessageBox* errorDialog = controller->getErrorDialog();
    QCOMPARE(errorDialog->objectName(), QStringLiteral("printErrorDialog"));
    QVERIFY(!controller->getLastResult().isCompleted);
    QCOMPARE(controller->getLastResult().remainingItems.size(), size_t(2));
    QVERIFY(!FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));

    FileTestHelper::click(errorDialog, QStringLiteral("printRestButton"));
    QTRY_VERIFY(controller->getDialog());
    dialog = controller->getDialog();
    QCOMPARE(dialog->getPageSelection()->getMode(), pdf::PDFPageSelection::Mode::Range);
    QCOMPARE(dialog->getPageSelection()->getRange(), QStringLiteral("2-3"));
    dialog->reject();
    QTRY_VERIFY(!controller->getDialog());

    // Close ends the error
    dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(controller->getErrorDialog(), 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    FileTestHelper::click(controller->getErrorDialog(), QStringLiteral("closeButton"));
    QTRY_VERIFY(!controller->getErrorDialog());
    QVERIFY(!controller->getDialog());
}

void AppDocumentFileTest::printPrinterProperties()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    int calls = 0;
    pdf::PDFAppPrinters::setPropertiesHandler([&calls](QWidget* parent, QPrinter* printer, const pdf::PDFAppPrinterInfo& info)
    {
        ++calls;
        if (!parent || !printer || info.name.isEmpty())
        {
            return false;
        }

        // The driver changes the paper, the orientation and the copies
        printer->setPageSize(QPageSize(QPageSize::Letter));
        printer->setPageOrientation(QPageLayout::Landscape);
        printer->setColorMode(QPrinter::GrayScale);
        printer->setCopyCount(3);
        return true;
    });

    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Properties.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    QVERIFY(dialog->getPropertiesButton()->isVisibleTo(dialog));
    QCOMPARE(dialog->getPropertiesButton()->text(), QStringLiteral("Printer properties…"));

    dialog->getOrientationControl()->setCurrentIndex(1);
    dialog->getPropertiesButton()->click();
    QCOMPARE(calls, 1);
    QVERIFY(dialog->getSettings().pageSize.isEquivalentTo(QPageSize(QPageSize::Letter)));
    QCOMPARE(dialog->getSettings().orientation, pdf::PDFAppPrintOrientation::Landscape);
    QVERIFY(dialog->getSettings().isGrayscale);
    QCOMPARE(dialog->getSettings().copies, 3);
    QCOMPARE(dialog->getPrinter()->copyCount(), 1);

    // A refused dialog of the driver changes nothing
    pdf::PDFAppPrinters::setPropertiesHandler([&calls](QWidget*, QPrinter* printer, const pdf::PDFAppPrinterInfo&)
    {
        ++calls;
        printer->setPageSize(QPageSize(QPageSize::A3));
        return false;
    });
    dialog->getPropertiesButton()->click();
    QCOMPARE(calls, 2);
    QVERIFY(dialog->getSettings().pageSize.isEquivalentTo(QPageSize(QPageSize::Letter)));
    dialog->reject();

    // Without a handler, a printer writing a file has no properties of a driver
    pdf::PDFAppPrinters::setPropertiesHandler(pdf::PDFAppPrinters::PropertiesHandler());
    pdf::PDFAppPrinterInfo fileInfo;
    fileInfo.name = QStringLiteral("File");
    fileInfo.outputFile = fixture.path(QStringLiteral("x.pdf"));
    QVERIFY(!pdf::PDFAppPrinters::hasPrinterProperties(fileInfo));
    QVERIFY(!pdf::PDFAppPrinters::showPrinterProperties(nullptr, nullptr, fileInfo));
}

void AppDocumentFileTest::printPermission()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::ownerPassword(fixture.folder()));
    QVERIFY(tab);

    // The owner password sample does not allow printing: Print asks for the owner password
    // (owner 2026-11-08), no print dialog opens
    QVERIFY(!pdf::PDFAppPrintController::isPrintAllowed(tab->getDocument()->getDocument().data()));
    QVERIFY(FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));
    QVERIFY(!FileTestHelper::openPrintDialog(tab));
    QPointer<pdf::PDFAppPasswordDialog> ownerDialog = pdftest::AppDocumentFixture::findDialog<pdf::PDFAppPasswordDialog>();
    QVERIFY(ownerDialog && ownerDialog->isDocumentMode());
    ownerDialog->reject();
    pdftest::AppDocumentFixture::settle();
    QVERIFY(!ownerDialog);
    QVERIFY(!pdf::PDFAppPrintController::isPrintAllowed(nullptr));
    QVERIFY(!pdf::PDFAppPrintController::isHighResolutionAllowed(nullptr));

    pdf::PDFAppDocumentTab* plain = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Plain.pdf"), 1));
    QVERIFY(plain);
    QVERIFY(pdf::PDFAppPrintController::isHighResolutionAllowed(plain->getDocument()->getDocument().data()));
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(plain);
    QVERIFY(dialog);
    QVERIFY(!dialog->isLowResolution());
    dialog->reject();
}

void AppDocumentFileTest::printUnitCases()
{
    pdftest::AppDocumentFixture fixture;

    // A job without a document or a printer, a job without pages
    pdf::PDFAppPrintJob::Result result = pdf::PDFAppPrintJob::run(pdf::PDFAppPrintJob::Data());
    QVERIFY(!result.isCompleted);
    QVERIFY(!result.errorMessage.isEmpty());

    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Unit.pdf"), 2);
    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    pdf::PDFDocument read = reader.readFromFile(file);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    const pdf::PDFDocumentPointer document(new pdf::PDFDocument(std::move(read)));

    auto createData = [&document](const QString& outputFile)
    {
        pdf::PDFAppPrintJob::Data data;
        data.document = document;
        data.printer = std::make_shared<QPrinter>(QPrinter::ScreenResolution);
        data.printer->setOutputFormat(QPrinter::PdfFormat);
        data.printer->setOutputFileName(outputFile);
        data.state = std::make_shared<pdf::PDFAppPrintJobState>();
        return data;
    };

    result = pdf::PDFAppPrintJob::run(createData(fixture.path(QStringLiteral("empty.pdf"))));
    QVERIFY(result.isCompleted);
    QCOMPARE(result.printedCount, 0);

    // Stopped before the first page: nothing is printed
    pdf::PDFAppPrintJob::Data canceled = createData(fixture.path(QStringLiteral("canceled.pdf")));
    canceled.settings.pages = { 0, 1 };
    canceled.state->isCancelRequested.store(true);
    result = pdf::PDFAppPrintJob::run(canceled);
    QVERIFY(result.isCanceled);
    QCOMPARE(result.printedCount, 0);

    // The printer cannot be started (a folder, which does not exist)
    pdf::PDFAppPrintJob::Data failed = createData(fixture.path(QStringLiteral("no/such/folder/x.pdf")));
    failed.settings.pages = { 0 };
    result = pdf::PDFAppPrintJob::run(failed);
    QVERIFY(!result.isCompleted);
    QVERIFY(!result.errorMessage.isEmpty());
    QCOMPARE(result.remainingItems.size(), size_t(1));

    // The preview of invalid requests is empty, a grayscale preview is gray
    pdf::PDFAppPrintSettings settings;
    settings.pages = { 0 };
    const QRectF paper(0, 0, 300, 400);
    QVERIFY(pdf::PDFAppPrintRenderer::renderPreview(pdf::PDFDocumentPointer(), pdf::PDFCMSSettings(), 0, settings, paper, QRectF(), QSize(30, 40), false).isNull());
    QVERIFY(pdf::PDFAppPrintRenderer::renderPreview(document, pdf::PDFCMSSettings(), 5, settings, paper, QRectF(), QSize(30, 40), false).isNull());
    QVERIFY(pdf::PDFAppPrintRenderer::renderPreview(document, pdf::PDFCMSSettings(), 0, settings, QRectF(), QRectF(), QSize(30, 40), false).isNull());
    QVERIFY(pdf::PDFAppPrintRenderer::renderPreview(document, pdf::PDFCMSSettings(), 0, settings, paper, QRectF(), QSize(), false).isNull());
    settings.isGrayscale = true;
    const QImage gray = pdf::PDFAppPrintRenderer::renderPreview(document, pdf::PDFCMSSettings(), 0, settings, paper, QRectF(), QSize(30, 40), true);
    QVERIFY(!gray.isNull());
    QCOMPARE(gray.format(), QImage::Format_Grayscale8);

    // Geometry without a page and without a printable area (the whole paper)
    QVERIFY(!pdf::PDFAppPrintRenderer::getPageSize(nullptr).isValid());
    const QRectF target = pdf::PDFAppPrintRenderer::getTargetRect(QSizeF(100, 200), QRectF(0, 0, 300, 300), QRectF(), 1.0, pdf::PDFAppPrintScaling::FitToPage, 100);
    QCOMPARE(target.size(), QSizeF(150, 300));
    QCOMPARE(target.center(), QPointF(150, 150));

    // The paper of the region of the system, not of the language of the user
    // interface (O17: an English interface in Czechia prints on A4)
    QCOMPARE(pdf::PDFAppPrinters::getDefaultPageSize(QLocale::UnitedStates).id(), QPageSize::Letter);
    QCOMPARE(pdf::PDFAppPrinters::getDefaultPageSize(QLocale::Canada).id(), QPageSize::Letter);
    QCOMPARE(pdf::PDFAppPrinters::getDefaultPageSize(QLocale::Czechia).id(), QPageSize::A4);
    QCOMPARE(pdf::PDFAppPrinters::getDefaultPageSize(QLocale::AnyTerritory).id(), QPageSize::A4);
    {
        pdftest::AppSystemLocaleGuard guard(QLocale(QLocale::English, QLocale::UnitedStates));
        QCOMPARE(pdf::PDFAppPrinters::getLocaleDefaultPageSize().id(), pdf::PDFAppPrinters::getDefaultPageSize(QLocale::system().territory()).id());
    }
    {
        pdftest::AppSystemLocaleGuard guard(QLocale(QLocale::Czech, QLocale::Czechia));
        QCOMPARE(pdf::PDFAppPrinters::getLocaleDefaultPageSize().id(), pdf::PDFAppPrinters::getDefaultPageSize(QLocale::system().territory()).id());
    }

    // The printers of the system (no test provider): named, the default one first;
    // a printer of the system is created without printing anything
    pdf::PDFAppPrinters::setProvider(pdf::PDFAppPrinters::Provider());
    const std::vector<pdf::PDFAppPrinterInfo> printers = pdf::PDFAppPrinters::getPrinters();
    for (size_t i = 0; i < printers.size(); ++i)
    {
        QVERIFY(!printers[i].name.isEmpty());
        QVERIFY(i == 0 || !printers[i].isDefault);
    }
    if (!printers.empty())
    {
        std::unique_ptr<QPrinter> printer = pdf::PDFAppPrinters::createPrinter(printers.front(), QPrinter::ScreenResolution);
        QVERIFY(printer);
        QCOMPARE(printer->printerName(), printers.front().name);
    }
}

void AppDocumentFileTest::printGeometry()
{
    using Renderer = pdf::PDFAppPrintRenderer;
    const QRectF paper(0, 0, 600, 800);
    const QRectF printable(50, 50, 500, 700);

    // Fit to page: the printable area, aspect kept, centered
    QRectF rect = Renderer::getTargetRect(QSizeF(200, 100), paper, printable, 1.0, pdf::PDFAppPrintScaling::FitToPage, 100);
    QCOMPARE(rect.width(), 500.0);
    QCOMPARE(rect.height(), 250.0);
    QCOMPARE(rect.center(), printable.center());

    // Actual size: points to device units, centered on the paper
    rect = Renderer::getTargetRect(QSizeF(200, 100), paper, printable, 2.0, pdf::PDFAppPrintScaling::ActualSize, 100);
    QCOMPARE(rect.size(), QSizeF(400, 200));
    QCOMPARE(rect.center(), paper.center());

    // Custom: bounded percentage
    rect = Renderer::getTargetRect(QSizeF(200, 100), paper, printable, 1.0, pdf::PDFAppPrintScaling::Custom, 50);
    QCOMPARE(rect.size(), QSizeF(100, 50));
    rect = Renderer::getTargetRect(QSizeF(200, 100), paper, printable, 1.0, pdf::PDFAppPrintScaling::Custom, 100000);
    QCOMPARE(rect.size(), QSizeF(800, 400));

    // Hostile input
    QVERIFY(Renderer::getTargetRect(QSizeF(), paper, printable, 1.0, pdf::PDFAppPrintScaling::FitToPage, 100).isNull());
    QVERIFY(Renderer::getTargetRect(QSizeF(10, 10), QRectF(), printable, 1.0, pdf::PDFAppPrintScaling::FitToPage, 100).isNull());
    QVERIFY(Renderer::getTargetRect(QSizeF(10, 10), paper, printable, 0.0, pdf::PDFAppPrintScaling::ActualSize, 100).isNull());
    QVERIFY(!Renderer::getTargetRect(QSizeF(10, 10), paper, QRectF(), 1.0, pdf::PDFAppPrintScaling::FitToPage, 100).isNull());
    QCOMPARE(Renderer::getPageSize(nullptr), QSizeF());
    QCOMPARE(Renderer::getPaperOrientation(nullptr, pdf::PDFAppPrintOrientation::Auto), QPageLayout::Portrait);
    QCOMPARE(Renderer::getPaperOrientation(nullptr, pdf::PDFAppPrintOrientation::Landscape), QPageLayout::Landscape);
    QVERIFY(Renderer::renderPreview(pdf::PDFDocumentPointer(), pdf::PDFCMSSettings(), 0, pdf::PDFAppPrintSettings(), paper, printable, QSize(10, 10), false).isNull());

    QVERIFY(pdf::PDFAppPrinters::getStandardPageSizes().size() >= 4);
    QVERIFY(pdf::PDFAppPrinters::getLocaleDefaultPageSize().isValid());
}

void AppDocumentFileTest::printNarrowWindow()
{
    // The minimal window 720 x 480: the preview is hidden, the card fits the window
    pdftest::AppDocumentFixture fixture(QSize(720, 480));
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Narrow.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->isVisible());
    fixture.settle();

    QVERIFY(!dialog->getPreview()->isVisibleTo(dialog));
    const QMargins shadow = dialog->getShadowMargins();
    QVERIFY2(dialog->width() - shadow.left() - shadow.right() <= 720, qPrintable(QString::number(dialog->width())));
    QVERIFY2(dialog->height() - shadow.top() - shadow.bottom() <= 480, qPrintable(QString::number(dialog->height())));
    QVERIFY(dialog->getPrintButton()->isVisible());

    // The scrolled body takes the whole height of the body of the window: the card
    // (without the shadow margins of its window) is 16 px from the edges
    QWidget* host = fixture.window->getDialogHost();
    QVERIFY(host);
    const int cardHeight = dialog->height() - shadow.top() - shadow.bottom();
    QVERIFY2(cardHeight >= host->height() - 2 * 16 - 1, qPrintable(QStringLiteral("card %1, host %2").arg(cardHeight).arg(host->height())));
    QVERIFY2(cardHeight <= host->height() - 2 * 16, qPrintable(QStringLiteral("card %1, host %2").arg(cardHeight).arg(host->height())));

    // A larger window shows the preview again
    fixture.window->resize(1440, 960);
    fixture.settle();
    QTRY_VERIFY(dialog->getPreview()->isVisibleTo(dialog));
    dialog->reject();
}

void AppDocumentFileTest::printDialogDesignWidths()
{
    // 1029:24633: the segments of Orientation are 112 px wide, the segments of
    // Scaling and Color 104 px (not as wide as their longest text)
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Widths.pdf"), 2));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->isVisible());
    fixture.settle();

    QCOMPARE(dialog->getOrientationControl()->width(), 3 * 112);
    QCOMPARE(dialog->getScalingControl()->width(), 3 * 104);
    QCOMPARE(dialog->getColorControl()->width(), 2 * 104);
    dialog->reject();
}

void AppDocumentFileTest::printThemesAndDirection()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Themes.pdf"), 2));
    QVERIFY(tab);

    for (const Qt::LayoutDirection direction : { Qt::LeftToRight, Qt::RightToLeft })
    {
        QApplication::setLayoutDirection(direction);
        for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
        {
            pdf::PDFThemeManager::getInstance()->setScheme(scheme);
            pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->isVisible());
            QTRY_VERIFY_WITH_TIMEOUT(!dialog->getPreview()->getImage().isNull(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
            fixture.settle();
            QCOMPARE(dialog->layoutDirection(), direction);
            const QImage image = dialog->grab().toImage();
            QCOMPARE(FileTestHelper::countLeakPixels(image), 0);
            dialog->reject();
            QTRY_VERIFY(!FileTestHelper::handler(tab)->getPrintController()->getDialog());
        }
    }
}

void AppDocumentFileTest::neutralBadge()
{
    // The badge of the print dialog (1029:24635): accent/neutral/bg with the printer
    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);
        QImage image(36, 36, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            pdf::PDFThemeIcons::paintBadge(&painter, QRectF(0, 0, 36, 36), pdf::PDFThemeIcons::Badge::Neutral, QStringLiteral("printer"));
        }
        const QColor expected = pdf::PDFThemeManager::getInstance()->getTheme().getColor(pdf::PDFThemeColors::AccentNeutralBg);
        QCOMPARE(QColor(image.pixel(5, 18)).rgb() & 0xFFFFFF, expected.rgb() & 0xFFFFFF);
    }
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);

    pdf::PDFMessageBox box(pdf::PDFThemeIcons::Badge::Neutral, QStringLiteral("Title"), QStringLiteral("Text"));
    box.setBadgeIconName(QStringLiteral("printer"));
    QCOMPARE(box.getBadgeIconName(), QStringLiteral("printer"));
    QVERIFY(box.isBadgeVisible());
}

void AppDocumentFileTest::mailSendsSavedFile()
{
    pdftest::AppDocumentFixture fixture;
    QMutex mutex;
    QStringList calls;
    pdf::PDFAppSendMail::setLauncher([&mutex, &calls](const QString& filePath, const QString& subject)
    {
        QMutexLocker locker(&mutex);
        calls << filePath << subject;
        return pdf::PDFAppMailResult::Created;
    });

    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Mail.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppSendMail* mail = FileTestHelper::handler(tab)->getSendMail();
    QVERIFY(pdf::PDFAppSendMail::isAvailable());
    QVERIFY(FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::sendMail()));

    QSignalSpy finishedSpy(mail, &pdf::PDFAppSendMail::finished);
    FileTestHelper::handler(tab)->execute(pdf::PDFAppCommands::sendMail());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(finishedSpy.at(0).at(0).value<pdf::PDFAppMailResult>(), pdf::PDFAppMailResult::Created);
    QMutexLocker locker(&mutex);
    QCOMPARE(calls.size(), 2);
    QCOMPARE(calls.at(0), QFileInfo(file).canonicalFilePath());
    QCOMPARE(calls.at(1), QStringLiteral("Mail.pdf"));
    QVERIFY(!mail->getDialog());
}

void AppDocumentFileTest::mailSafeAttachment()
{
    // xdg-email: a path with an apostrophe or a comma would inject fields into
    // attachment='...' of Thunderbird - a copy with a safe name is attached
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppSendMail::setXdgOverride(true);
    QMutex mutex;
    QStringList calls;
    pdf::PDFAppSendMail::setLauncher([&mutex, &calls](const QString& filePath, const QString& subject)
    {
        QMutexLocker locker(&mutex);
        calls << filePath << subject;
        return pdf::PDFAppMailResult::Created;
    });

    const QString hostileName = QStringLiteral("O'Brien,attachment='secret.pdf");
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), hostileName + QStringLiteral(".pdf"), 1);
    QVERIFY(QFile::exists(file));
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppSendMail* mail = FileTestHelper::handler(tab)->getSendMail();
    QSignalSpy finishedSpy(mail, &pdf::PDFAppSendMail::finished);
    mail->send();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(finishedSpy.at(0).at(0).value<pdf::PDFAppMailResult>(), pdf::PDFAppMailResult::Created);

    QString attached;
    {
        QMutexLocker locker(&mutex);
        QCOMPARE(calls.size(), 2);
        attached = calls.at(0);
    }
    QVERIFY(attached != QFileInfo(file).canonicalFilePath());
    QVERIFY(pdf::PDFAppSendMail::isSafeXdgAttachmentPath(attached));
    QCOMPARE(QFileInfo(attached).fileName(), QStringLiteral("O_Brien_attachment=_secret.pdf.pdf"));
    QCOMPARE(FileTestHelper::readFile(attached), FileTestHelper::readFile(file));

    // The arguments of xdg-email: one --attach with the safe copy
    const QStringList arguments = pdf::PDFAppSendMail::getXdgEmailArguments(attached, tab->getDocument()->getTitle());
    QCOMPARE(arguments.size(), 4);
    QCOMPARE(arguments.at(2), QStringLiteral("--attach"));
    QCOMPARE(arguments.at(3), attached);
    QVERIFY(!arguments.at(3).contains(QLatin1Char('\'')) && !arguments.at(3).contains(QLatin1Char(',')));
    QVERIFY(!arguments.at(1).contains(QLatin1Char('\'')));

    // A safe path is attached as it is; another copy goes to another subfolder
    const QString safe = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Safe name.pdf"), 1);
    QCOMPARE(pdf::PDFAppSendMail::getXdgAttachmentPath(safe), QFileInfo(safe).absoluteFilePath());
    const QString second = pdf::PDFAppSendMail::getXdgAttachmentPath(file);
    QVERIFY(!second.isEmpty() && second != attached);
    QVERIFY(!pdf::PDFAppSendMail::isSafeXdgAttachmentPath(QString()));
    QVERIFY(!pdf::PDFAppSendMail::isSafeXdgAttachmentPath(QStringLiteral("/tmp/a\nb.pdf")));
    QVERIFY(!pdf::PDFAppSendMail::isSafeXdgAttachmentPath(QStringLiteral("/tmp/a") + QChar(0x202E) + QStringLiteral("b.pdf")));

    // A file, which cannot be copied: the e-mail is not created, the error is shown
    QVERIFY(pdf::PDFAppSendMail::getXdgAttachmentPath(fixture.path(QStringLiteral("missing'file.pdf"))).isEmpty());
    QVERIFY(QFile::remove(file));
    mail->send();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(finishedSpy.at(1).at(0).value<pdf::PDFAppMailResult>(), pdf::PDFAppMailResult::AttachmentFailed);
    QVERIFY(mail->getDialog());
    QCOMPARE(mail->getDialog()->objectName(), QStringLiteral("mailErrorDialog"));
    {
        QMutexLocker locker(&mutex);
        QCOMPARE(calls.size(), 2);
    }
    fixture.closeMessageBoxes();
    pdf::PDFAppSendMail::setXdgOverride(std::nullopt);
}

void AppDocumentFileTest::mailSaveFirst()
{
    pdftest::AppDocumentFixture fixture;
    std::atomic<int> calls = 0;
    pdf::PDFAppSendMail::setLauncher([&calls](const QString&, const QString&)
    {
        ++calls;
        return pdf::PDFAppMailResult::Created;
    });

    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("SaveFirst.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppSendMail* mail = FileTestHelper::handler(tab)->getSendMail();
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Mailed")));

    // Cancel: nothing is sent
    mail->send();
    QVERIFY(mail->getDialog());
    QCOMPARE(mail->getDialog()->objectName(), QStringLiteral("saveFirstDialog"));
    FileTestHelper::click(mail->getDialog(), QStringLiteral("cancelButton"));
    QTRY_VERIFY(!mail->getDialog());
    QTest::qWait(50);
    QCOMPARE(calls.load(), 0);

    // Save and Send: the saved file goes to the e-mail
    QSignalSpy finishedSpy(mail, &pdf::PDFAppSendMail::finished);
    mail->send();
    FileTestHelper::click(mail->getDialog(), QStringLiteral("saveButton"));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(calls.load(), 1);
    QVERIFY(!tab->getDocument()->isModified());
    QCOMPARE(FileTestHelper::getTitle(file), QStringLiteral("Mailed"));
}

void AppDocumentFileTest::mailError()
{
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppSendMail::setLauncher([](const QString&, const QString&) { return pdf::PDFAppMailResult::NoMailProgram; });
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("NoMail.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppSendMail* mail = FileTestHelper::handler(tab)->getSendMail();
    QSignalSpy finishedSpy(mail, &pdf::PDFAppSendMail::finished);
    mail->send();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(mail->getDialog());
    QCOMPARE(mail->getDialog()->objectName(), QStringLiteral("mailErrorDialog"));
    fixture.closeMessageBoxes();
    QTRY_VERIFY(!mail->getDialog());

    pdf::PDFAppSendMail::setLauncher([](const QString&, const QString&) { return pdf::PDFAppMailResult::Failed; });
    mail->send();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QVERIFY(mail->getDialog());
}

void AppDocumentFileTest::mailReviewCases()
{
    pdftest::AppDocumentFixture fixture;
    QSemaphore release;
    std::atomic<int> calls = 0;
    pdf::PDFAppSendMail::setLauncher([&calls, &release](const QString&, const QString&)
    {
        ++calls;
        release.tryAcquire(1, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        return pdf::PDFAppMailResult::Created;
    });

    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Twice.pdf"), 1);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppSendMail* mail = FileTestHelper::handler(tab)->getSendMail();
    QSignalSpy finishedSpy(mail, &pdf::PDFAppSendMail::finished);

    // A second request while the e-mail is being created is ignored
    mail->send();
    QVERIFY(mail->isSending());
    QVERIFY(!mail->canSend());
    mail->send();
    release.release();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QCOMPARE(calls.load(), 1);
    QVERIFY(mail->canSend());

    // Save and Send of a file, which cannot be written: the save fails, nothing is
    // sent and the command can be used again
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Read-only")));
    QVERIFY(QFile::setPermissions(file, QFile::ReadOwner | QFile::ReadUser));
    mail->send();
    QVERIFY(mail->getDialog());
    FileTestHelper::click(mail->getDialog(), QStringLiteral("saveButton"));
    QTRY_VERIFY_WITH_TIMEOUT(mail->canSend() || fixture.closeMessageBoxes() > 0, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    fixture.closeMessageBoxes();
    QTRY_VERIFY_WITH_TIMEOUT(mail->canSend(), 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QTest::qWait(50);
    QCOMPARE(calls.load(), 1);
    QVERIFY(tab->getDocument()->isModified());
    QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
}

void AppDocumentFileTest::mailArguments()
{
    // xdg-email: one argument per value, no shell; hostile names stay one argument
    const QString hostile = QStringLiteral("a\"; rm -rf ~; $(x) `y`.pdf");
    const QStringList arguments = pdf::PDFAppSendMail::getXdgEmailArguments(QStringLiteral("/tmp/") + hostile, hostile);
    QCOMPARE(arguments.size(), 4);
    QCOMPARE(arguments.at(0), QStringLiteral("--subject"));
    QCOMPARE(arguments.at(1), hostile);
    QCOMPARE(arguments.at(2), QStringLiteral("--attach"));
    QVERIFY(arguments.at(3).endsWith(hostile));

    // xdg-email gives the subject to Thunderbird in single quotes of -compose: an
    // apostrophe of the name would add a field attaching a file of the user
    const QString injected = QStringLiteral("x',attachment='.bash_history',y='.pdf");
    const QStringList safe = pdf::PDFAppSendMail::getXdgEmailArguments(QStringLiteral("/tmp/a.pdf"), injected);
    QCOMPARE(safe.size(), 4);
    QVERIFY(!safe.at(1).contains(QLatin1Char('\'')));
    QCOMPARE(safe.at(1), QString(injected).replace(QLatin1Char('\''), QChar(0x2019)));
    QCOMPARE(pdf::PDFAppSendMail::getXdgEmailArguments(QStringLiteral("/tmp/a.pdf"), QStringLiteral("a") + QChar(0x202E) + QStringLiteral("\nb")).at(1), QStringLiteral("a  b"));
    QCOMPARE(pdf::PDFAppSendMail::getXdgEmailArguments(QStringLiteral("/tmp/a.pdf"), QString(10000, QLatin1Char('a'))).at(1).size(), qsizetype(pdf::PDFAppSendMail::MAXIMUM_SUBJECT_LENGTH));
}

void AppDocumentFileTest::deleteTabDuringSave()
{
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::large(fixture.folder(), 300);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Deleted")));
    QVERIFY(FileTestHelper::handler(tab)->save());

    // The worker writes its snapshot; nothing is delivered to the deleted tab
    pdftest::AppDocumentFixture::deleteNow(tab);
    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(30000);
    fixture.settle();
    QCOMPARE(FileTestHelper::getTitle(file), QStringLiteral("Deleted"));
}

void AppDocumentFileTest::deleteTabDuringPrint()
{
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::large(fixture.folder(), 300));
    QVERIFY(tab);
    pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    dialog->getPrintButton()->click();
    QVERIFY(FileTestHelper::handler(tab)->getPrintController()->isPrinting());

    // The job is stopped after its page and keeps its printer and its snapshot
    pdftest::AppDocumentFixture::deleteNow(tab);
    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(60000);
    fixture.settle();
}

void AppDocumentFileTest::deleteTabWithDialogs_data()
{
    QTest::addColumn<QString>("dialog");
    QTest::addColumn<bool>("deleteWindow");
    for (const char* name : { "saveSigned", "saveError", "refreshUnsaved", "print", "printPreviewRunning", "saveFirst", "mailRunning", "refreshReading" })
    {
        QTest::newRow(QStringLiteral("%1-tab").arg(QLatin1String(name)).toLatin1().constData()) << QString::fromLatin1(name) << false;
        QTest::newRow(QStringLiteral("%1-window").arg(QLatin1String(name)).toLatin1().constData()) << QString::fromLatin1(name) << true;
    }
}

void AppDocumentFileTest::deleteTabWithDialogs()
{
    QFETCH(QString, dialog);
    QFETCH(bool, deleteWindow);

    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    const bool isSigned = dialog == QStringLiteral("saveSigned");
    const QString file = isSigned ? pdftest::AppDocumentSamples::signedDocument(fixture.folder())
                                  : pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Dialogs.pdf"), 3);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QPointer<QWidget> shown;

    if (isSigned)
    {
        QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));
        QVERIFY(handler->save());
        shown = handler->getSaver()->getDialog();
    }
    else if (dialog == QStringLiteral("saveError"))
    {
        pdf::PDFAppFileDialogs::setSaveFileHandler([&fixture](QWidget*, const QString&) { return fixture.path(QStringLiteral("no/such/x.pdf")); });
        QVERIFY(handler->saveAs());
        fixture.settle();
        shown = handler->getSaver()->getDialog();
    }
    else if (dialog == QStringLiteral("refreshUnsaved"))
    {
        QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));
        QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Other.pdf"), 1))));
        handler->getAutoRefresh()->checkNow();
        QTRY_VERIFY_WITH_TIMEOUT(handler->getAutoRefresh()->getDialog(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        shown = handler->getAutoRefresh()->getDialog();
    }
    else if (dialog == QStringLiteral("print") || dialog == QStringLiteral("printPreviewRunning"))
    {
        pdf::PDFAppPrintDialog* printDialog = FileTestHelper::openPrintDialog(tab);
        QVERIFY(printDialog);
        if (dialog == QStringLiteral("print"))
        {
            QTRY_VERIFY_WITH_TIMEOUT(!printDialog->isPreviewRendering(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        }
        else
        {
            printDialog->getNextButton()->click();
        }
        shown = printDialog;
    }
    else if (dialog == QStringLiteral("saveFirst"))
    {
        QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));
        handler->getSendMail()->send();
        shown = handler->getSendMail()->getDialog();
    }
    else if (dialog == QStringLiteral("mailRunning"))
    {
        pdf::PDFAppSendMail::setLauncher([](const QString&, const QString&)
        {
            QThread::msleep(300);
            return pdf::PDFAppMailResult::Created;
        });
        handler->getSendMail()->send();
        QVERIFY(handler->getSendMail()->isSending());
    }

    else if (dialog == QStringLiteral("refreshReading"))
    {
        // The file is replaced by a large one: the reader of the automatic refresh
        // reads it in a worker thread
        QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::large(fixture.folder(), 600))));
        handler->getAutoRefresh()->checkNow();
        QVERIFY(handler->getAutoRefresh()->isChecking());
    }

    if (dialog != QStringLiteral("mailRunning") && !dialog.endsWith(QStringLiteral("Reading")))
    {
        QVERIFY(shown);
        QVERIFY(shown->isVisible());
    }

    if (deleteWindow)
    {
        pdftest::AppDocumentFixture::deleteNow(fixture.window.data());
    }
    else
    {
        pdftest::AppDocumentFixture::deleteNow(tab);
    }
    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(30000);
    QTest::qWait(400);
    fixture.settle();
    QVERIFY(!shown || !shown->isVisible());
}

void AppDocumentFileTest::deleteWindowWithPrintDialog()
{
    // The dialog deleted by the application from its own signal (a click on Print)
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Own.pdf"), 2));
    QVERIFY(tab);
    QPointer<pdf::PDFAppPrintDialog> dialog = FileTestHelper::openPrintDialog(tab);
    QVERIFY(dialog);
    connect(dialog.data(), &QDialog::finished, dialog.data(), &QObject::deleteLater);
    dialog->getPrintButton()->click();
    fixture.settle();
    QVERIFY(!dialog);
    QThreadPool::globalInstance()->waitForDone(60000);
    fixture.settle();

    // The dialog deleted directly while the controller watches it
    dialog = FileTestHelper::openPrintDialog(tab);
    QTRY_VERIFY_WITH_TIMEOUT(FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()) || dialog, 60000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    if (!dialog)
    {
        dialog = FileTestHelper::openPrintDialog(tab);
    }
    QVERIFY(dialog);
    delete dialog.data();
    fixture.settle();
    QVERIFY(!FileTestHelper::handler(tab)->getPrintController()->getDialog());
    QVERIFY(FileTestHelper::handler(tab)->isEnabled(pdf::PDFAppCommands::print()));
}

void AppDocumentFileTest::deleteTabFromOwnSignals_data()
{
    QTest::addColumn<QString>("signal");
    for (const char* name : { "saveFinished", "saveStateChanged", "fileWritten", "reloaded", "checked", "printFinished", "printStateChanged", "mailFinished",
                              "saveOperationStarted", "saveOperationFinished", "printOperationStarted", "printOperationProgress", "printOperationFinished" })
    {
        QTest::newRow(name) << QString::fromLatin1(name);
    }
}

void AppDocumentFileTest::deleteTabFromOwnSignals()
{
    // The application deletes the tab from a signal of package E (the code of the
    // package must not use anything of the tab after the signal)
    QFETCH(QString, signal);
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppSendMail::setLauncher([](const QString&, const QString&) { return pdf::PDFAppMailResult::Created; });
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Own signal.pdf"), 2);
    QPointer<pdf::PDFAppDocumentTab> tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    auto deleteTab = [&tab]()
    {
        pdftest::AppDocumentFixture::deleteNow(tab.data());
    };

    if (signal.contains(QStringLiteral("Operation")))
    {
        // The operation of the save / print job (the progress of the tab) begins,
        // changes its progress and ends: the document announces it
        pdf::PDFAppDocument* document = tab->getDocument();
        const bool isFinished = signal.endsWith(QStringLiteral("Finished"));
        const bool isProgress = signal.endsWith(QStringLiteral("Progress"));
        if (isProgress)
        {
            connect(document, &pdf::PDFAppDocument::operationProgressChanged, fixture.window.data(), deleteTab);
        }
        else
        {
            connect(document, &pdf::PDFAppDocument::operationsChanged, fixture.window.data(), [document, isFinished, deleteTab]()
            {
                const std::vector<pdf::PDFAppDocumentOperation*> operations = document->getOperations();
                if (isFinished ? operations.empty() : !operations.empty())
                {
                    deleteTab();
                }
            });
        }
        if (signal.startsWith(QStringLiteral("save")))
        {
            QVERIFY(FileTestHelper::modify(document, QStringLiteral("x")));
            QVERIFY(handler->save());
        }
        else
        {
            pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
            QVERIFY(dialog);
            dialog->getPrintButton()->click();
        }
    }
    else if (signal == QStringLiteral("saveFinished") || signal == QStringLiteral("saveStateChanged") || signal == QStringLiteral("fileWritten"))
    {
        QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));
        if (signal == QStringLiteral("saveFinished"))
        {
            connect(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished, fixture.window.data(), deleteTab);
        }
        else if (signal == QStringLiteral("fileWritten"))
        {
            connect(handler->getSaver(), &pdf::PDFAppDocumentSaver::fileWritten, fixture.window.data(), deleteTab);
        }
        QVERIFY(handler->save());
        if (signal == QStringLiteral("saveStateChanged"))
        {
            connect(handler->getSaver(), &pdf::PDFAppDocumentSaver::stateChanged, fixture.window.data(), deleteTab);
        }
    }
    else if (signal == QStringLiteral("reloaded") || signal == QStringLiteral("checked"))
    {
        pdf::PDFAppAutoRefresh* refresh = handler->getAutoRefresh();
        if (signal == QStringLiteral("reloaded"))
        {
            connect(refresh, &pdf::PDFAppAutoRefresh::reloaded, fixture.window.data(), deleteTab);
        }
        else
        {
            connect(refresh, &pdf::PDFAppAutoRefresh::checked, fixture.window.data(), deleteTab);
        }
        QVERIFY(FileTestHelper::replaceFile(file, FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("New.pdf"), 3))));
        refresh->checkNow();
    }
    else if (signal == QStringLiteral("printFinished") || signal == QStringLiteral("printStateChanged"))
    {
        pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
        QVERIFY(dialog);
        dialog->getPrintButton()->click();
        pdf::PDFAppPrintController* controller = handler->getPrintController();
        if (signal == QStringLiteral("printFinished"))
        {
            connect(controller, &pdf::PDFAppPrintController::printFinished, fixture.window.data(), deleteTab);
        }
        else
        {
            connect(controller, &pdf::PDFAppPrintController::stateChanged, fixture.window.data(), deleteTab);
        }
    }
    else if (signal == QStringLiteral("mailFinished"))
    {
        connect(handler->getSendMail(), &pdf::PDFAppSendMail::finished, fixture.window.data(), deleteTab);
        handler->getSendMail()->send();
    }

    QTRY_VERIFY_WITH_TIMEOUT(!tab, 30000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    QThreadPool::globalInstance()->waitForDone(30000);
    fixture.settle();
}

void AppDocumentFileTest::retireTabFromOwnSignals_data()
{
    QTest::addColumn<QString>("signal");
    for (const char* name : { "saveCommit", "saveAsStateChanged", "printCommit", "printOperationStarted" })
    {
        QTest::newRow(name) << QString::fromLatin1(name);
    }
}

void AppDocumentFileTest::retireTabFromOwnSignals()
{
    // The retire variant of deleteTabFromOwnSignals (RD6-H1): a slot of a signal of package E closes the tab by
    // retire (inert, deleted later - never the synchronous deletion of deleteNow, which takes the other half of
    // the guards), and the work after the signal starts nothing for the closed tab. A direct retire: the close of
    // the window would ask about the unsaved changes or the running operation first.
    // - saveCommit: Save commits the open editor of a form field first; no file is written;
    // - saveAsStateChanged: Save As announces its file dialog; no file dialog is requested;
    // - printCommit: Print commits the open editor first; no print dialog is opened;
    // - printOperationStarted: the job announces its operation; nothing is printed.
    QFETCH(QString, signal);
    pdftest::AppDocumentFixture fixture;
    FileTestHelper::setTestPrinters(fixture.folder());
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Retired by own signal.pdf"), 2);
    const QByteArray original = FileTestHelper::readFile(file);
    QPointer<pdf::PDFAppDocumentTab> tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    QObject receiver;
    bool isRetiredInSlot = false;
    auto retireTab = [&tab, &isRetiredInSlot]()
    {
        if (tab && !isRetiredInSlot)
        {
            pdf::PDFDeferredDeletion::retire(tab.data());
            isRetiredInSlot = pdf::PDFDeferredDeletion::isRetired(tab.data());
        }
    };

    if (signal == QStringLiteral("saveCommit") || signal == QStringLiteral("printCommit"))
    {
        // An open editor of a field (its commit is the signal pendingEditsCommitRequested)
        if (signal == QStringLiteral("saveCommit"))
        {
            QVERIFY(FileTestHelper::modify(document, QStringLiteral("Not written")));
        }
        document->setPendingEdits(true);
        connect(document, &pdf::PDFAppDocument::pendingEditsCommitRequested, &receiver, retireTab);
        if (signal == QStringLiteral("saveCommit"))
        {
            QVERIFY(handler->save());
        }
        else
        {
            handler->execute(pdf::PDFAppCommands::print());
        }
    }
    else if (signal == QStringLiteral("saveAsStateChanged"))
    {
        connect(handler->getSaver(), &pdf::PDFAppDocumentSaver::stateChanged, &receiver, retireTab);
        QVERIFY(handler->saveAs());
    }
    else
    {
        connect(document, &pdf::PDFAppDocument::operationsChanged, &receiver, [document, retireTab]()
        {
            if (!document->getOperations().empty())
            {
                retireTab();
            }
        });
        pdf::PDFAppPrintDialog* dialog = FileTestHelper::openPrintDialog(tab);
        QVERIFY(dialog);
        dialog->getPrintButton()->click();
    }

    // Nothing has been started for the closed tab: no dialog, no file request, no job
    QVERIFY(isRetiredInSlot);
    QVERIFY2(pdftest::AppAsyncDialogs::isNothingOpen(), qPrintable(pdftest::AppAsyncDialogs::describeOpen().join(QStringLiteral(", "))));
    QVERIFY(handler->getSaver() && !handler->getSaver()->isWriting());
    QVERIFY(!handler->getPrintController()->isPrinting());

    fixture.settle();
    QThreadPool::globalInstance()->waitForDone(30000);
    fixture.settle();
    QVERIFY(!tab);
    QVERIFY2(pdftest::AppAsyncDialogs::isNothingOpen(), qPrintable(pdftest::AppAsyncDialogs::describeOpen().join(QStringLiteral(", "))));
    QCOMPARE(FileTestHelper::readFile(file), original);
    QVERIFY(!QFileInfo::exists(fixture.path(QStringLiteral("printed-1.pdf"))));
}

void AppDocumentFileTest::reviewSaveAsErrorNamesFile()
{
    // Save As to a file, which the worker cannot write (the folder exists, the
    // name is too long for the file system): the error names the file of Save As,
    // not the file of the document
    pdftest::AppDocumentFixture fixture;
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Original.pdf"), 1));
    QVERIFY(tab);
    pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);
    QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("Changed")));

    const QString name = QString(300, QLatin1Char('n')) + QStringLiteral(".pdf");
    const QString target = fixture.path(name);
    QVERIFY(pdf::PDFAppDocumentFileWriter::isWritable(target));
    pdf::PDFAppFileDialogs::setSaveFileHandler([target](QWidget*, const QString&) { return target; });
    QSignalSpy finishedSpy(handler, &pdf::PDFAppDocumentFileCommandHandler::saveFinished);
    QVERIFY(handler->saveAs());

    QTRY_VERIFY_WITH_TIMEOUT(FileTestHelper::findDialog(fixture, QStringLiteral("saveErrorDialog")), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    pdf::PDFMessageBox* dialog = FileTestHelper::findDialog(fixture, QStringLiteral("saveErrorDialog"));
    QVERIFY(dialog);
    QString texts;
    for (const QLabel* label : dialog->findChildren<QLabel*>())
    {
        texts += label->text() + QLatin1Char('\n');
    }
    QVERIFY2(texts.contains(name.left(64)), qPrintable(texts.left(400)));
    QVERIFY2(!texts.contains(QStringLiteral("Original.pdf")), qPrintable(texts.left(400)));

    QTest::keyClick(dialog, Qt::Key_Escape);
    QTRY_COMPARE(finishedSpy.count(), 1);
    QVERIFY(tab->getDocument()->isModified());
}

void AppDocumentFileTest::reviewAutoRefreshStaleCheck()
{
    // A check of the file, which started before an own save and ends after it,
    // compares the file with the old bytes of the document: the file written by
    // the save must not be taken for a change of another program (a reload would
    // clear the undo of the document)
    pdftest::AppDocumentFixture fixture;
    const QString file = pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Race.pdf"), 2);
    pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, file);
    QVERIFY(tab);
    pdf::PDFAppDocument* document = tab->getDocument();
    pdf::PDFAppAutoRefresh* refresh = FileTestHelper::handler(tab)->getAutoRefresh();
    QVERIFY(refresh->isEnabled());
    QVERIFY(FileTestHelper::modify(document, QStringLiteral("Mine")));
    const quint64 version = document->getVersion();

    // The reader of the check waits in the pool, while the save writes the file
    QThreadPool* pool = QThreadPool::globalInstance();
    QVERIFY(pool->waitForDone(30000));
    const int maximumThreadCount = pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    QSemaphore started;
    QSemaphore release;
    pool->start([&started, &release]() { started.release(); release.acquire(); });
    started.acquire();

    QSignalSpy checkedSpy(refresh, &pdf::PDFAppAutoRefresh::checked);
    QSignalSpy reloadedSpy(refresh, &pdf::PDFAppAutoRefresh::reloaded);
    refresh->checkNow();

    pdf::PDFAppDocumentFileWriter::Request request;
    request.document = document->getDocument();
    request.filePath = file;
    request.version = version;
    const pdf::PDFAppDocumentFileWriter::Result result = pdf::PDFAppDocumentFileWriter::write(request);
    QVERIFY(result.isSaved);
    document->setSavedAs(result.version, result.filePath, result.data);
    QVERIFY(!document->isModified());

    release.release();
    QTRY_VERIFY_WITH_TIMEOUT(checkedSpy.count() >= 2, 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
    pool->setMaxThreadCount(maximumThreadCount);
    QCOMPARE(checkedSpy.last().at(0).value<pdf::PDFAppAutoRefreshReader::Outcome>(), pdf::PDFAppAutoRefreshReader::Outcome::Unchanged);
    QTest::qWait(pdf::PDFAppAutoRefresh::CHECK_DELAY + 300);
    QCOMPARE(reloadedSpy.count(), 0);
    QVERIFY(!refresh->getDialog());
    QCOMPARE(document->getVersion(), version);
    QVERIFY(!document->isModified());
}

void AppDocumentFileTest::reviewPrintableArea()
{
    // The printer prints a full page: the paint rectangle of its layout is the
    // whole paper, so Fit to page must take the printable area from the minimal
    // margins of the printer (the content would be cut by the hardware margins)
    QPageLayout layout(QPageSize(QPageSize::A4), QPageLayout::Portrait, QMarginsF(20, 20, 20, 20), QPageLayout::Point, QMarginsF(15, 10, 12, 8));
    layout.setMode(QPageLayout::FullPageMode);
    QCOMPARE(layout.paintRect(QPageLayout::Point), layout.fullRect(QPageLayout::Point));

    const QRectF paper = layout.fullRect(QPageLayout::Point);
    const QRectF printable = pdf::PDFAppPrinters::getPrintableLayout(layout).paintRect(QPageLayout::Point);
    QCOMPARE(printable, QRectF(15, 10, paper.width() - 27, paper.height() - 18));
    const QRectF target = pdf::PDFAppPrintRenderer::getTargetRect(paper.size(), paper, printable, 1.0, pdf::PDFAppPrintScaling::FitToPage, 100);
    QVERIFY(printable.adjusted(-0.01, -0.01, 0.01, 0.01).contains(target));
    QVERIFY(target.width() < paper.width());

    // Landscape and pixels of a resolution; a printer without margins prints the
    // whole paper
    layout.setOrientation(QPageLayout::Landscape);
    const QRect pixels = pdf::PDFAppPrinters::getPrintableLayout(layout).paintRectPixels(600);
    QVERIFY(pixels.left() > 0 && pixels.top() > 0);
    QVERIFY(pixels.width() < layout.fullRectPixels(600).width());
    const QPageLayout noMargins(QPageSize(QPageSize::A4), QPageLayout::Portrait, QMarginsF());
    QCOMPARE(pdf::PDFAppPrinters::getPrintableLayout(noMargins).paintRect(QPageLayout::Point), noMargins.fullRect(QPageLayout::Point));

    // A printer of a PDF file has no margins: the preview geometry is unchanged
    pdf::PDFAppPrinterInfo info;
    info.name = QStringLiteral("PDF");
    info.outputFile = QDir::temp().absoluteFilePath(QStringLiteral("rcde-printable.pdf"));
    std::unique_ptr<QPrinter> printer = pdf::PDFAppPrinters::createPrinter(info, QPrinter::HighResolution);
    QVERIFY(printer);
    QCOMPARE(pdf::PDFAppPrinters::getPrintableLayout(printer->pageLayout()).paintRect(QPageLayout::Point), printer->pageLayout().fullRect(QPageLayout::Point));
}

void AppDocumentFileTest::screenshots()
{
    const QString folder = qEnvironmentVariable("PDF4QT_APP_SCREENSHOTS");
    if (folder.isEmpty())
    {
        QSKIP("PDF4QT_APP_SCREENSHOTS is not set");
    }
    QDir().mkpath(folder);
    const QString scale = QString::number(qApp->devicePixelRatio());

    for (const pdf::PDFThemeColors::Scheme scheme : { pdf::PDFThemeColors::Scheme::Light, pdf::PDFThemeColors::Scheme::Dark })
    {
        const QString theme = scheme == pdf::PDFThemeColors::Scheme::Dark ? QStringLiteral("dark") : QStringLiteral("light");
        auto save = [&folder, &theme, &scale](QWidget* widget, const QString& name)
        {
            QVERIFY(widget);
            widget->grab().save(QDir(folder).absoluteFilePath(QStringLiteral("file-%1-%2-%3x.png").arg(name, theme, scale)));
        };

        pdftest::AppDocumentFixture fixture;
        pdf::PDFThemeManager::getInstance()->setScheme(scheme);
        FileTestHelper::setTestPrinters(fixture.folder());
        const QString signedFile = pdftest::AppDocumentSamples::signedDocument(fixture.folder());
        pdf::PDFAppDocumentTab* tab = FileTestHelper::openReady(fixture, signedFile);
        QVERIFY(tab);
        pdf::PDFAppDocumentFileCommandHandler* handler = FileTestHelper::handler(tab);

        // Print dialog 1029:24633
        pdf::PDFAppPrintDialog* printDialog = FileTestHelper::openPrintDialog(tab);
        QVERIFY(printDialog);
        printDialog->setCopies(2);
        QTRY_VERIFY_WITH_TIMEOUT(!printDialog->getPreview()->getImage().isNull() && !printDialog->isPreviewRendering(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        fixture.settle();
        save(printDialog, QStringLiteral("print"));
        printDialog->reject();
        fixture.settle();

        // Save signed 955:146677, save error 955:147112
        QVERIFY(FileTestHelper::modify(tab->getDocument(), QStringLiteral("x")));
        QVERIFY(handler->save());
        fixture.settle();
        save(handler->getSaver()->getDialog(), QStringLiteral("save-signed"));
        FileTestHelper::click(handler->getSaver()->getDialog(), QStringLiteral("cancelButton"));
        fixture.settle();
        pdf::PDFAppFileDialogs::setSaveFileHandler([&fixture](QWidget*, const QString&) { return fixture.path(QStringLiteral("no/such/x.pdf")); });
        QVERIFY(handler->saveAs());
        fixture.settle();
        save(handler->getSaver()->getDialog(), QStringLiteral("save-error"));
        FileTestHelper::click(handler->getSaver()->getDialog(), QStringLiteral("cancelButton"));
        fixture.settle();

        // Refresh unsaved 955:146242
        QVERIFY(FileTestHelper::replaceFile(signedFile, FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("O.pdf"), 1))));
        handler->getAutoRefresh()->checkNow();
        QTRY_VERIFY_WITH_TIMEOUT(handler->getAutoRefresh()->getDialog(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        fixture.settle();
        save(handler->getAutoRefresh()->getDialog(), QStringLiteral("refresh-unsaved"));
        FileTestHelper::click(handler->getAutoRefresh()->getDialog(), QStringLiteral("keepButton"));
        fixture.settle();

        // No printer 1029:24881, the narrow window
        pdf::PDFAppPrinters::setProvider([]() { return std::vector<pdf::PDFAppPrinterInfo>(); });
        printDialog = FileTestHelper::openPrintDialog(tab);
        QVERIFY(printDialog);
        QTRY_VERIFY_WITH_TIMEOUT(!printDialog->isPreviewRendering(), 20000 * pdftest::AppDocumentFixture::getTimeoutFactor());
        fixture.settle();
        save(printDialog, QStringLiteral("print-no-printer"));
        fixture.window->resize(720, 480);
        fixture.settle();
        save(printDialog, QStringLiteral("print-720x480"));
        printDialog->reject();
        fixture.window->resize(1440, 960);
        fixture.settle();

        // The bar of a damaged file and its Details (no frame of the design)
        QByteArray damaged = FileTestHelper::readFile(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Whole.pdf"), 3));
        damaged.replace("/Length ", "/Lengtx ");
        const QString damagedFile = fixture.path(QStringLiteral("Report.pdf"));
        QVERIFY(FileTestHelper::replaceFile(damagedFile, damaged));
        pdf::PDFAppDocumentTab* damagedTab = FileTestHelper::openReady(fixture, damagedFile);
        QVERIFY(damagedTab);
        fixture.settle();
        save(fixture.window, QStringLiteral("damaged-bar"));
        damagedTab->getView()->findInfoBarWidget(pdf::PDFAppRestoredFileBar::getBarId())->getActionButtons().front()->click();
        QTRY_VERIFY(FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog")));
        fixture.settle();
        save(FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog")), QStringLiteral("damaged-details"));
        FileTestHelper::click(FileTestHelper::findDialog(fixture, QStringLiteral("restoredDetailsDialog")), QStringLiteral("closeButton"));
        fixture.settle();
    }
}

QTEST_MAIN(AppDocumentFileTest)
#include "tst_appdocumentfiletest.moc"
