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

#ifndef PDFAPPCONTEXT_H
#define PDFAPPCONTEXT_H

#include "pdfappglobal.h"
#include "pdfappcommand.h"
#include "pdfappcommandline.h"
#include "pdfappinstance.h"
#include "pdfdatabase.h"
#include "pdfdatabasenotifier.h"
#include "pdfsettingdefinition.h"
#include "pdfsettingsrepository.h"
#include "pdfshortcutrepository.h"
#include "pdfrecentrepository.h"
#include "pdfsessionrepository.h"
#include "pdfworkspacerepository.h"
#include "pdftoolrepository.h"
#include "pdftoolcollectionrepository.h"
#include "pdfappthumbnailer.h"
#include "pdfappfolderinfo.h"
#include "pdfappdocumentregistry.h"
#include "pdfapptranslator.h"
#include "pdfappminuteticker.h"

#include <QObject>
#include <QPointer>
#include <QUrl>

#include <memory>
#include <vector>

namespace pdf
{

class PDFAppAnnotationStyleStorage;
class PDFAppMcpController;
class PDFAppToolTemporaryFolder;
class PDFOCRRuntime;
class PDFScannerBackend;
class PDFScannerService;
class PDFSpeechSynthesizerFactory;

/// Context of the running application: the storage, its notifier, the registries
/// of the settings and of the commands, the command line and the server of the
/// running instance. It is created by main and lives for the whole run; the shell
/// gets it from PDFAppWindowFactory::createMainWindow and passes it to the pages.
/// It holds no data of the user (everything is read from the database).
///
/// The context also applies the setting appearance.colorScheme to PDFThemeManager
/// (Auto follows the color scheme of the system) at the start and after every
/// change in any instance.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppContext : public QObject
{
    Q_OBJECT

public:
    explicit PDFAppContext(const PDFAppCommandLine& commandLine, QObject* parent = nullptr);
    virtual ~PDFAppContext() override;

    /// Opens the storage (GUI thread): the database of PDFAppPaths, or the memory
    /// database in the portable mode. \p options replaces the default options
    /// (tests); without a filePath and a directory the folder of the data
    /// (PDFAppPaths::getDataDirectory) with the file of the schema version.
    void open(PDFDatabaseOptions options = PDFDatabaseOptions());

    /// Closes the storage (also done by the destructor)
    void close();

    const PDFAppCommandLine& getCommandLine() const { return m_commandLine; }
    bool isPortable() const { return m_commandLine.isPortable(); }

    PDFDatabase* getDatabase() const { return m_database; }
    PDFDatabaseNotifier* getNotifier() const { return m_notifier; }
    const PDFSettingRegistry* getSettingRegistry() const { return &m_settingRegistry; }
    const PDFAppCommandRegistry* getCommandRegistry() const { return &m_commandRegistry; }

    /// Repositories (value objects, they read the database at each call)
    PDFSettingsRepository getSettings() const;
    PDFShortcutRepository getShortcuts() const;
    PDFRecentRepository getRecent() const;
    PDFWorkspaceRepository getWorkspaces() const;
    PDFSessionRepository getSessions() const;
    PDFToolRepository getTools() const;
    PDFToolCollectionRepository getToolCollections() const;

    /// Services of step 2, owned by the context (created by open, destroyed by
    /// close before the database); nullptr when the storage is not open.
    /// Thumbnails of the recent files (worker thread, results by the notifier)
    PDFAppThumbnailer* getThumbnailer() const { return m_thumbnailer; }

    /// Existence of paths and PDF counts of folders (worker threads, signal infoReady)
    PDFAppFolderInfoService* getFolderInfo() const { return m_folderInfo; }

    /// Open documents of the process (step 3): the document tabs register their
    /// documents, Recent and MCP list them. It lives as long as the context.
    PDFAppDocumentRegistry* getDocumentRegistry() const { return m_documentRegistry; }

    /// Storage of the styles of the annotation tools (step 4): installed into
    /// PDFAnnotationStyleSettings of the engine while the database is open
    /// (nullptr when it is closed)
    PDFAppAnnotationStyleStorage* getAnnotationStyleStorage() const { return m_annotationStyleStorage.get(); }

#ifndef PDF4QT_NO_MCP
    /// The controller of the MCP server (step 7): created by open, shut down and
    /// destroyed by close before the services and the database (the quit order
    /// of plan 2.6); nullptr when the storage is not open
    PDFAppMcpController* getMcpController() const;
#endif

    /// The folder of the temporary files of the runs of the tools (step 4 of phase 2, R4-1:
    /// PDFAppToolTemporaryFolder, created with the context, which also deletes the leftovers of
    /// earlier processes); empty, when it could not be created (the runs use the system folder)
    QString getToolTemporaryFolder() const;

#ifndef PDF4QT_NO_SPEECH
    /// The factory of the speech synthesizers of the runs (step 4 of phase 2, R4-15: Create Audio
    /// Book, Pdf4QtSpeech), created at the first call; GUI thread. The one place of the factory:
    /// the runner of a tab, the own tab of a tool, MCP and the GUI of Create Audio Book (its
    /// voices) take it from here. A shared plain object (no QObject): a run keeps it by its
    /// context, so it lives as long as the last run, which uses it.
    std::shared_ptr<PDFSpeechSynthesizerFactory> getSpeechSynthesizerFactory() const;

    /// Replaces the factory of the speech synthesizers (a test: a fake engine, never the voices
    /// of the system); null = the factory of Pdf4QtSpeech again, created at the next call. GUI
    /// thread; a running run keeps the factory of its context.
    void setSpeechSynthesizerFactory(std::shared_ptr<PDFSpeechSynthesizerFactory> factory);
#endif

    /// The runtime of the recognition (Recognize Text, stage O1; pdfocrruntime.h): the one model
    /// manager, the count of the running recognitions and the job controllers of all tabs. Created
    /// by open; close stops every job and JOINS its workers (PDFOCRRuntime::shutdown) after the MCP
    /// server and before the database closes, then destroys it. nullptr when the storage is not
    /// open; a page holds it by QPointer.
    PDFOCRRuntime* getOcrRuntime() const;

    /// The scanners (Scan to PDF; pdfscannerservice.h): one service of the application, created at the first call, so
    /// nothing looks for a scanner before the tool is opened. close ends it: it waits for the driver of a scanner at
    /// most 5 s, then a thread, which hangs in a driver, goes with the process. nullptr when the storage is not open; a
    /// page holds it by QPointer. GUI thread.
    PDFScannerService* getScannerService();

    /// Replaces the scanners of the system (a test: a fake scanner, UnitTests/testscannerbackend.h); a service, which
    /// exists, ends. nullptr = the scanners of the system again. Used by the next getScannerService.
    void setScannerBackend(std::shared_ptr<PDFScannerBackend> backend);

    /// Applies the author of new annotations (annotations.authorMode and
    /// annotations.customAuthorName) to PDFAuthorSettings of the engine; called at
    /// the opening and at every change of the two settings
    void applyAuthorSettings();

    /// Custom author name without control characters, bounded to 256 characters
    static QString sanitizeAuthorName(const QString& name);

    /// State of the storage for the banners of the Home tab
    PDFDatabaseState getStorageState() const;

    /// Takes the ownership of the server of the running instance (main creates it
    /// before the context, when it decides about the forwarding); its requests are
    /// re-emitted by openRequested. nullptr = no server (portable, --new-window, failure).
    void setInstanceServer(PDFAppInstanceServer* server);
    PDFAppInstanceServer* getInstanceServer() const { return m_instanceServer; }

    /// Folder and current file of the logs (About), empty in the portable mode
    QString getLogDirectory() const;

    /// Applies the color scheme of the settings (or of the system for Auto)
    void applyColorScheme();

    /// Language of the user interface (step 5): the translator of the application,
    /// which applies appearance.language at the opening of the storage and after
    /// every change of any instance. It lives as long as the context.
    PDFAppTranslator* getTranslator() const { return m_translator; }

    /// Shared minute timer of the relative times of recent activity (owner
    /// decision O25): the pages and panels, which show them, subscribe their
    /// widgets. It lives as long as the context.
    PDFAppMinuteTicker* getMinuteTicker() const { return m_minuteTicker; }

    /// Applies the setting appearance.language (the translator)
    void applyLanguage();

    /// Removes the unpinned recent files over recent.maxFiles (a lowered limit
    /// trims the history at once - step 5); the writes of another instance too
    void applyRecentLimit();

    /// Pages of the application (PDFAppPageRegistry) are registered by the navigator
    /// of a new window. false = the window is the shell only, every route ends on
    /// Page Not Found until a factory is set (tests of the shell). Default true.
    void setPagesEnabled(bool enabled) { m_isPagesEnabled = enabled; }
    bool isPagesEnabled() const { return m_isPagesEnabled; }

    /// The request of a file, which the system asks to open by QFileOpenEvent (macOS:
    /// a document opened in the Finder; step 9, N2): a local file goes the way of a
    /// file of the command line (PDFAppInstanceProtocol::createRequest), any other
    /// URL is refused with the error of an invalid argument
    static PDFAppInstanceRequest createFileOpenRequest(const QUrl& url);

    /// Maximal number of the requests of QFileOpenEvent held until a window exists
    static constexpr int MAXIMUM_PENDING_FILE_OPENS = 64;

Q_SIGNALS:
    /// Another process asks to open the files (absolute paths) at the page, or only
    /// to raise the window (no files). The shell opens them as new tabs of the last
    /// active window, raises and activates it.
    void openRequested(const pdf::PDFAppInstanceRequest& request);

    /// The state of the storage has changed (banners)
    void storageStateChanged();

protected:
    /// QFileOpenEvent of the application is opened as a forwarded request (openRequested)
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

    /// A window, which connects openRequested, gets the held requests of QFileOpenEvent
    virtual void connectNotify(const QMetaMethod& signal) override;

private:
    /// Ends the service of the scanners (nothing, when there is none)
    void closeScannerService();

    /// Emits openRequested, or holds the request until a window connects it
    void requestOpen(const PDFAppInstanceRequest& request);
    void deliverPendingRequests();

    void onSettingChanged(const QString& topic, const QString& key);
    void onEverythingChanged();
    void onSystemColorSchemeChanged();
    void onOpenRequested(const pdf::PDFAppInstanceRequest& request);
    void onDatabaseStateChanged();

    PDFAppCommandLine m_commandLine;
    PDFSettingRegistry m_settingRegistry;
    PDFAppCommandRegistry m_commandRegistry;
    QPointer<PDFDatabase> m_database;
    QPointer<PDFDatabaseNotifier> m_notifier;
    QPointer<PDFAppInstanceServer> m_instanceServer;
    QPointer<PDFAppThumbnailer> m_thumbnailer;
    QPointer<PDFAppFolderInfoService> m_folderInfo;
    QPointer<PDFAppDocumentRegistry> m_documentRegistry;
    QPointer<PDFAppTranslator> m_translator;
    QPointer<PDFAppMinuteTicker> m_minuteTicker;
#ifndef PDF4QT_NO_MCP
    QPointer<PDFAppMcpController> m_mcpController;
#endif
    QPointer<PDFOCRRuntime> m_ocrRuntime;
    QPointer<PDFScannerService> m_scannerService;
    std::shared_ptr<PDFScannerBackend> m_scannerBackend;    ///< Given by setScannerBackend, null = the scanners of the system
    std::unique_ptr<PDFAppAnnotationStyleStorage> m_annotationStyleStorage;
    std::unique_ptr<PDFAppToolTemporaryFolder> m_toolTemporaryFolder;
#ifndef PDF4QT_NO_SPEECH
    mutable std::shared_ptr<PDFSpeechSynthesizerFactory> m_speechSynthesizerFactory;
#endif
    bool m_isPagesEnabled = true;
    std::vector<PDFAppInstanceRequest> m_pendingRequests;   ///< QFileOpenEvent before a window exists
};

}   // namespace pdf

#endif // PDFAPPCONTEXT_H
