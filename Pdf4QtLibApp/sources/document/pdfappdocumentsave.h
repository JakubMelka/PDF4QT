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

#ifndef PDFAPPDOCUMENTSAVE_H
#define PDFAPPDOCUMENTSAVE_H

#include "pdfappdocumentcommands.h"

#include "pdfdocument.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QFutureWatcher>
#include <QPointer>
#include <QString>

#include <vector>

namespace pdf
{

class PDFAppAutoRefresh;
class PDFAppDocumentOperation;
class PDFAppDocumentSnapshot;
class PDFAppDocumentTab;
class PDFAppFileDialogRequest;
class PDFAppPage;
class PDFAppPrintController;
class PDFAppRestoredFileBar;
class PDFAppSendMail;
class PDFMessageBox;

/// Writing of the file of a document (package E): runs in a worker thread, it
/// uses no widgets and nothing of the document tab. The document is written into
/// memory first (the bytes become the original data of the document), then into
/// the file by QSaveFile (a temporary file renamed over the target, so a failure
/// never leaves a damaged file).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentFileWriter
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppDocumentFileWriter)

public:
    PDFAppDocumentFileWriter() = delete;

    /// Largest file written (the limit of a QByteArray)
    static constexpr qint64 MAXIMUM_FILE_SIZE = qint64(2047) * 1024 * 1024;

    /// What is written
    class Request
    {
    public:
        PDFDocumentPointer document;    ///< Document of one version (immutable)
        QByteArray originalData;        ///< Bytes of the opened file (incremental update)
        QString filePath;               ///< Target file
        bool isIncremental = false;     ///< Append an incremental update to the original data (signed documents)
        bool isOriginalData = false;    ///< Write \p originalData unchanged - \p document is a display version (the paged layout of an XFA form, step 8)
        quint64 version = 0;            ///< Version of the document (given back in the result)
        QString markSourceFilePath;     ///< File, whose Mark of the Web the written file takes over (the file of the document or of its origin, O18)
        std::vector<QByteArray> knownFiles;     ///< When not empty, an existing file is replaced only if it has one of these bytes (Result::isFileChanged): another program may have changed it
    };

    /// Result of the writing
    class Result
    {
    public:
        bool isSaved = false;           ///< The file has been written
        QString filePath;               ///< Canonical path of the written file (empty on an error)
        QString requestedFilePath;      ///< Path of the request (also on an error - the file of Save As)
        QByteArray data;                ///< Written bytes
        quint64 version = 0;            ///< Version of the request
        bool isIncremental = false;     ///< The file is an incremental update
        bool isFileChanged = false;     ///< Not written: another program has changed the file (Request::knownFiles)
        QString errorMessage;           ///< Error of the system or of the writer (translated)
    };

    /// Writes the document (thread safe, called by a worker)
    static Result write(Request request);

    /// Writes the bytes of a file, which is no document of a tab (a file of the result
    /// of a tool), by the same safe replacement (thread safe, called by a worker)
    static Result writeData(QString filePath, QByteArray data, QString markSourceFilePath);

    /// Number of the signed signature fields of the document (fields of the type
    /// Signature with a value); 0 for nullptr
    static int getSignatureCount(const PDFDocument* document);

    /// Number of the signatures a save of the version keeps by an incremental update of the
    /// original bytes; 0 means a whole write: no signature, no original bytes (a document
    /// without any file), a display version of an XFA form (written from its original bytes,
    /// which keep its signatures), the result of a tool, which rewrites the file (O31), or a
    /// damaged file (no update goes by the table of its bytes, isOnlyCopyWritable)
    static int getIncrementalSignatureCount(const PDFAppDocumentSnapshot& snapshot);

    /// The file of the document is damaged and a whole write over it would lose what is not in the
    /// shown document: its signed revision, or its last changes, which cannot be read (they may hold
    /// signatures too). Nothing may replace the file nor update it, what can be written is a copy,
    /// written whole; the signatures do not hold in it (owner 2026-11-05). A damaged file with neither
    /// keeps its whole write, a display version of an XFA form writes the original bytes.
    static bool isOnlyCopyWritable(const PDFAppDocumentSnapshot& snapshot);

    /// The file can be written: an existing file, which is writable, or a new file
    /// in an existing folder
    static bool isWritable(const QString& filePath);

    /// Attempts of the replacement of the file and the delay between them (ms)
    static constexpr int WRITE_ATTEMPTS = 5;
    static constexpr int WRITE_RETRY_DELAY = 200;

private:
    /// The existing file has none of the bytes \p knownFiles (false for a missing file and without known bytes)
    static bool isFileChanged(const QString& filePath, const std::vector<QByteArray>& knownFiles);

    /// Writes the bytes by QSaveFile (retried, when the replacement fails)
    static bool writeFile(const QString& filePath, const QByteArray& data, QString* errorMessage);

    /// The common end of a write: the limit of the size, the Mark of the Web, the
    /// replacement of the file and the fields of the result
    static void writeBytes(QByteArray data, const QString& filePath, const QString& markSourceFilePath, Result* result);
};

/// Save and Save as of a document tab (package E, Figma 955:146677 save-signed,
/// 955:147112 save-error). The flow is asynchronous: the dialogs of the design
/// are opened without a nested event loop (QDialog::open), the native file dialog
/// of Save as too (A0: PDFAppFileDialogs::requestSaveFileName, its answer comes from
/// the event loop), and the file is written by PDFAppDocumentFileWriter in a worker
/// thread from a snapshot of the document, so the document stays usable. Each call
/// of \p save or \p saveAs, which returns true, ends by exactly one signal \p finished
/// (also, when the user cancels a dialog); a call during a running save joins it.
/// A requester, which waits for the end in a member slot (a step of the close of a
/// tab), uses PDFAppDocumentSaveRequest.
///
/// - A document without a file (Edit a Copy) is saved by Save as.
/// - A signed document is written as an incremental update (the signed revisions
///   stay in the file); the first Save of the tab asks by the dialog save-signed
///   (Save as Copy… / Cancel / Save Incrementally), later saves of the same tab do
///   not ask again until the document is opened again or reloaded from the disk.
/// - A file, which cannot be written (read-only), is not touched: the dialog
///   save-error offers Save As…; it also reports a failed writing (a full disk).
/// - A file, which another program has changed while its check waits, is not replaced
///   (PDFAppAutoRefresh::isCheckWaiting): the save ends by false and the question of the
///   automatic refresh comes (Keep My Version, then the next save replaces the file).
/// - A damaged file, which only a copy may leave (isOnlyCopyWritable), is never replaced:
///   Save and Save as ask by the dialog save-restored (Cancel / Save as Copy…, no frame of
///   the design), the copy is written whole and the file itself is refused as its target.
/// - The document stays usable while it is written (the operation Save does not
///   block changes); a change made meanwhile keeps the document modified.
/// - After a successful save the written version is the saved one with the file and
///   its bytes (PDFAppDocument::setSavedAs), the file is recorded in Recent and its
///   thumbnail is requested.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentSaver : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppDocumentSaver(PDFAppDocumentTab* tab, QObject* parent);
    virtual ~PDFAppDocumentSaver() override;

    /// Save. \returns false, when nothing can be saved (no document shown); then
    /// no signal \p finished comes. Connect to \p finished first: it is emitted
    /// before the call returns only, when the document cannot be saved after its
    /// open editor has been committed (A0: a canceled file dialog answers from the
    /// event loop, after the call).
    bool save();

    /// Save as (the native file dialog). As \p save.
    bool saveAs();

    /// The silent mode (a result of a tool overwrites the file of its document, plan
    /// of the first batch, F6): the document of \p request - not committed yet - is
    /// written over the file, no dialog is ever shown. The file comes first: a failed
    /// write changes nothing. \p silentWriteFinished comes from the event loop (the
    /// automatic refresh knows the write before it), its receiver commits the
    /// document and calls \p completeSilentWrite with the new version. \returns
    /// false with the translated reason, when the write cannot start (a save runs, the
    /// file cannot be written, it is open in another tab); then no signal comes.
    bool writeSilently(PDFAppDocumentFileWriter::Request request, QString* errorMessage);

    /// The end of a silent write: the version \p version is the saved one with the
    /// file and its bytes, the file is recorded in Recent
    void completeSilentWrite(quint64 version, const PDFAppDocumentFileWriter::Result& result);

    /// A save runs (a dialog is open or the file is being written)
    bool isRunning() const { return m_step != Step::Idle; }

    /// The file is being written by the worker
    bool isWriting() const { return m_step == Step::Writing; }

    /// The worker has written the file of the running Save / Save as (from the end of the write until the next
    /// start): the save is done, also when the saver is retired meanwhile (its tab closed by a slot of the end
    /// of the write - PDFAppDocumentSaveRequest answers true then)
    bool hasWrittenFile() const { return m_isFileWritten; }

    /// Save can be used now (state of the command file.save): a shown document,
    /// which has changes or has no file yet, is not locked and no save runs. A
    /// read-only file or a missing folder does not matter: the save of the changes
    /// says it and offers Save As
    bool canSave() const;

    /// Save could write the file, once the document had changes of its own: a shown document,
    /// not locked, no save runs, and no file yet or a writable file. The save question of an open
    /// tool (PDFAppPage::hasSaveQuestion) enables Save of a document without changes only with it (Edit Content, zadani.md KE.3: the question
    /// offers to apply the work of the tool and save then - for a file, which Save can never
    /// write, the user takes Save As, which asks the same question).
    bool canSaveWhenModified() const;

    /// Save as can be used now: a shown document and no save runs
    bool canSaveAs() const;

    /// The user has confirmed the incremental save of the signed document in this tab
    bool isSignedSaveConfirmed() const { return m_isSignedSaveConfirmed; }

    /// The shown dialog of the flow (save-signed or save-error), nullptr if none
    PDFMessageBox* getDialog() const;

    /// Folder and name proposed by Save as for the document
    QString getProposedFilePath() const;

    /// PDFAppDocumentFileWriter::Request::knownFiles of a write over \p filePath, which the user has not chosen in a file
    /// dialog: a changed file of the document may wait (PDFAppAutoRefresh::isCheckWaiting), then only the bytes, which
    /// the document knows, are replaced; otherwise empty
    std::vector<QByteArray> getKnownFiles(const QString& filePath) const;

Q_SIGNALS:
    /// The save has ended: \p isSaved = the version of the start is in the file;
    /// false = canceled by the user or failed (the error has been shown)
    void finished(bool isSaved);

    /// The saver has started or ended a step (the state of the commands may change)
    void stateChanged();

    /// A file has been written by the saver (the automatic refresh ignores it)
    void fileWritten(const QString& filePath);

    /// A silent write has ended (writeSilently)
    void silentWriteFinished(const pdf::PDFAppDocumentFileWriter::Result& result);

private:
    enum class Step
    {
        Idle,           ///< Nothing runs
        SignedDialog,   ///< The dialog save-signed is open
        RestoredDialog, ///< The dialog save-restored is open
        FileDialog,     ///< The native file dialog runs
        Writing,        ///< The worker writes the file
        ErrorDialog     ///< The dialog save-error is open
    };

    /// Starts the flow (Save or Save as)
    void start(bool isSaveAs);

    /// Asks for a file by the native dialog (without a nested event loop: the file
    /// comes to onFileChosen) and writes it. \p isIncremental is used for a signed
    /// document.
    void chooseFileAndWrite(bool isIncremental);

    /// The answer of the file dialog of chooseFileAndWrite (empty = canceled)
    void onFileChosen(const QString& filePath);

    /// Writes the file (or opens save-error for a file, which cannot be written).
    /// \p isChosen = the user has chosen the file, also when it exists (Save as)
    void writeFile(const QString& filePath, bool isIncremental, bool isChosen);

    PDFAppAutoRefresh* getAutoRefresh() const;

    void showSignedDialog(int signatureCount);
    void showRestoredDialog(const PDFAppDocumentSnapshot& snapshot);
    void showErrorDialog(const QString& filePath, const QString& text, const QString& details);
    void closeDialog();

    void onSignedDialogFinished(int result);
    void onSignedDialogSaveAsCopy();
    void onRestoredDialogFinished(int result);
    void onErrorDialogSaveAs();
    void onErrorDialogRejected();
    void onWriterFinished();
    void onDocumentStateChanged();

    /// Ends the flow and emits \p finished
    void finish(bool isSaved);

    /// Records the saved file in Recent and requests its thumbnail
    void recordSavedFile(const QString& filePath);

    /// Starts the worker and the operation Save of a request
    void startWriter(PDFAppDocumentFileWriter::Request request, const QString& filePath);

    /// The file is open in another document tab of the process
    bool isOpenInAnotherDocument(const QString& filePath) const;

    QWidget* getDialogParent() const;
    PDFAppDocument* getDocument() const;

    QPointer<PDFAppDocumentTab> m_tab;
    QPointer<PDFAppDocument> m_document;
    Step m_step = Step::Idle;
    bool m_isSilent = false;            ///< The running write is a silent one
    bool m_isSignedSaveConfirmed = false;
    bool m_isFileIncremental = false;   ///< The file of the file dialog is written incrementally
    bool m_isFileWritten = false;       ///< hasWrittenFile
    QPointer<PDFMessageBox> m_dialog;
    QPointer<PDFAppFileDialogRequest> m_fileRequest;    ///< The file dialog of Save as (a child of the saver)
    QPointer<QFutureWatcher<PDFAppDocumentFileWriter::Result>> m_watcher;
    QPointer<PDFAppDocumentOperation> m_operation;
};

/// One Save or Save as of a document tab for a requester, which waits for its end in
/// a member slot without a nested event loop (A0; a step of the close of a tab, of the
/// quit of a window, of Save All). The request starts PDFAppDocumentSaver::save /
/// saveAs (a call during a running save joins it, as there) and delivers the end of
/// the save to the slot:
/// - exactly once, never inside the call of start (the requester may connect and
///   record its state after it): the result of PDFAppDocumentSaver::finished (true =
///   the version of the start is in the file; false = canceled or failed, the error
///   has been shown) in the emission of finished, or from the event loop, when the
///   saver has finished inside the call;
/// - false from the event loop, when nothing can be saved (no saver, no document
///   shown: save / saveAs returned false, or a retired saver) or when the saver is retired
///   or deleted before its end (the tab has been closed); true from the event loop, when the
///   saver is retired after its worker has written the file (the save has been finished);
/// - nothing, when the requester has gone: the request is its child.
/// The request deletes itself (deleteLater) after the delivery. GUI thread only.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentSaveRequest : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// What is started
    enum class Kind
    {
        Save,       ///< PDFAppDocumentSaver::save (Save as for a document without a file)
        SaveAs      ///< PDFAppDocumentSaver::saveAs
    };

    virtual ~PDFAppDocumentSaveRequest() override;

    /// Starts \p kind on \p saver for \p receiver: the end comes to \p slot (isSaved).
    /// \returns the request (a child of the receiver), nullptr without a receiver
    /// (nothing is started then).
    template<typename Receiver>
    static PDFAppDocumentSaveRequest* start(PDFAppDocumentSaver* saver, Kind kind, Receiver* receiver, void (Receiver::*slot)(bool))
    {
        PDFAppDocumentSaveRequest* request = receiver ? new PDFAppDocumentSaveRequest(saver, receiver) : nullptr;
        if (request)
        {
            QObject::connect(request, &PDFAppDocumentSaveRequest::finished, receiver, slot);
            request->begin(kind);
        }
        return request;
    }

    /// The end has not been delivered yet
    bool isPending() const { return m_isPending; }

Q_SIGNALS:
    /// The end of the save (the last call of the request)
    void finished(bool isSaved);

private:
    explicit PDFAppDocumentSaveRequest(PDFAppDocumentSaver* saver, QObject* receiver);

    /// Starts the save (save / saveAs) - foreign code runs in it
    void begin(Kind kind);

    void onSaverFinished(bool isSaved);
    void onSaverDestroyed();
    void onDeliverLater();
    void deliver(bool isSaved);

    QPointer<PDFAppDocumentSaver> m_saver;
    bool m_isPending = true;
    bool m_isInCall = false;        ///< begin runs: a result is delivered from the event loop
    bool m_isDeliveryQueued = false;
    bool m_laterResult = false;
};

/// Commands of package E (file operations): Save, Save as, Print, Send by e-mail,
/// Automatic refresh. The handler owns the saver, the automatic refresh, the
/// printing and the e-mail of its tab.
///
/// Package A (dialogs close-unsaved and quit-unsaved) saves a document by
/// \p save and waits for \p saveFinished.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentFileCommandHandler : public PDFAppDocumentCommandHandler
{
    Q_OBJECT

private:
    using BaseClass = PDFAppDocumentCommandHandler;

public:
    explicit PDFAppDocumentFileCommandHandler(PDFAppDocumentTab* tab);
    virtual ~PDFAppDocumentFileCommandHandler() override;

    /// The handler of package E of the tab (nullptr, if the tab has none)
    static PDFAppDocumentFileCommandHandler* find(const PDFAppDocumentTab* tab);

    /// The commands Save and Save As ask the shown page of the tab first (PDFAppPage::requestSaveQuestion: an open
    /// tool with work, which is not in the document yet; zadani.md KE.3): true = the question of the page is open
    /// and nothing more is done here - its answer saves by save / saveAs or not at all.
    virtual void execute(const QString& commandId) override;

    /// Save is enabled also for a document without changes of its own, while the shown page has a save question
    /// (PDFAppPage::hasSaveQuestion) and no save runs
    virtual bool isEnabled(const QString& commandId) const override;
    virtual bool isChecked(const QString& commandId) const override;

protected:
    virtual PDFAppCommandAvailability getRefusal(const QString& commandId) const override;

public:

    /// Saves the document (as the command Save, PDFAppDocumentSaver::save): the
    /// result comes by \p saveFinished. \returns false, when nothing can be saved
    /// (then no signal comes). Never asks the shown page (the close of a tab, the save choice of the question of a
    /// tool - PDFDocumentToolShell).
    bool save();

    /// Save as (PDFAppDocumentSaver::saveAs); never asks the shown page either
    bool saveAs();

    /// save / saveAs for a requester, which waits in a member slot (A0, the close of
    /// a tab): PDFAppDocumentSaveRequest - the end comes to \p slot exactly once,
    /// never inside this call; false also, when nothing can be saved or the tab goes
    /// away first; nothing, when the receiver has gone
    template<typename Receiver>
    PDFAppDocumentSaveRequest* requestSave(Receiver* receiver, void (Receiver::*slot)(bool))
    {
        return PDFAppDocumentSaveRequest::start(getSaver(), PDFAppDocumentSaveRequest::Kind::Save, receiver, slot);
    }

    template<typename Receiver>
    PDFAppDocumentSaveRequest* requestSaveAs(Receiver* receiver, void (Receiver::*slot)(bool))
    {
        return PDFAppDocumentSaveRequest::start(getSaver(), PDFAppDocumentSaveRequest::Kind::SaveAs, receiver, slot);
    }

    PDFAppDocumentSaver* getSaver() const;
    PDFAppAutoRefresh* getAutoRefresh() const;
    PDFAppPrintController* getPrintController() const;
    PDFAppSendMail* getSendMail() const;

Q_SIGNALS:
    /// A save has ended (PDFAppDocumentSaver::finished)
    void saveFinished(bool isSaved);

private:
    void onPartStateChanged();
    void onSaverFinished(bool isSaved);

    /// The page the tab shows (nullptr = none, or the tab is being destroyed)
    PDFAppPage* getShownPage() const;

    QPointer<PDFAppDocumentSaver> m_saver;
    QPointer<PDFAppAutoRefresh> m_autoRefresh;
    QPointer<PDFAppPrintController> m_printController;
    QPointer<PDFAppSendMail> m_sendMail;
    QPointer<PDFAppRestoredFileBar> m_restoredFileBar;
};

}   // namespace pdf

#endif // PDFAPPDOCUMENTSAVE_H
