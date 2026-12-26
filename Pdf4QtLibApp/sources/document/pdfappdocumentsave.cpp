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

#include "pdfappdocumentsave.h"
#include "pdfappautorefresh.h"
#include "pdfappcommand.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentpanels_attachments.h"
#include "pdfappdocumentpermissions.h"
#include "pdfappdocumentregistry.h"
#include "pdfappdocumenttab.h"
#include "pdfappfiledrop.h"
#include "pdfappmainwindow.h"
#include "pdfapppage.h"
#include "pdfappprint.h"
#include "pdfapprestoredfilebar.h"
#include "pdfappsendmail.h"
#include "pdfappthumbnailer.h"
#include "pdfrecentrepository.h"

#include "pdfdeferreddeletion.h"
#include "pdfdocumentwriter.h"
#include "pdfexception.h"
#include "pdfexecutionpolicy.h"
#include "pdfform.h"
#include "pdfmessagebox.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPushButton>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QThread>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

namespace pdf
{

/// Helpers of the saving
class PDFAppDocumentSaveHelper
{
public:
    PDFAppDocumentSaveHelper() = delete;

    /// Width of the message boxes of a document tab (958:28033)
    static constexpr int MESSAGE_BOX_WIDTH = 440;
};

PDFAppDocumentFileWriter::Result PDFAppDocumentFileWriter::write(Request request)
{
    // A worker thread: the encryption of the written file may use OpenSSL - its state of the thread
    // goes with the job (PDFExecutionPolicy::releaseThreadResources, ASan C), whichever way it ends
    const auto threadResourcesGuard = qScopeGuard(&PDFExecutionPolicy::releaseThreadResources);

    Result result;
    result.version = request.version;
    result.isIncremental = request.isIncremental;
    result.requestedFilePath = request.filePath;

    if (request.document.isNull() || request.filePath.isEmpty() || (request.isOriginalData && request.originalData.isEmpty()))
    {
        result.errorMessage = tr("There is no document to save.");
        return result;
    }

    try
    {
        // The document is written into the memory first: its bytes become the
        // original data of the document (the next incremental save, the automatic
        // refresh compares the file with them)
        QByteArray data;
        if (request.isOriginalData)
        {
            // The shown document is a display version (the paged layout of an XFA
            // form): the file keeps the original PDF, byte for byte
            result.isIncremental = false;
            data = request.originalData;
        }
        else
        {
            QBuffer buffer(&data);
            if (!buffer.open(QIODevice::WriteOnly))
            {
                result.errorMessage = tr("The document cannot be written into the memory.");
                return result;
            }

            PDFDocumentWriter writer(nullptr);
            const PDFOperationResult writeResult = request.isIncremental ? writer.writeIncrementalUpdate(&buffer, request.originalData, request.document.data())
                                                                         : writer.write(&buffer, request.document.data());
            buffer.close();
            if (!writeResult)
            {
                result.errorMessage = writeResult.getErrorMessage();
                return result;
            }
        }

        if (isFileChanged(request.filePath, request.knownFiles))
        {
            result.isFileChanged = true;
            result.errorMessage = tr("Another program has changed the file meanwhile, so it was not replaced.");
            return result;
        }
        writeBytes(std::move(data), request.filePath, request.markSourceFilePath, &result);
    }
    catch (const PDFException& exception)
    {
        result.errorMessage = exception.getMessage();
    }

    return result;
}

PDFAppDocumentFileWriter::Result PDFAppDocumentFileWriter::writeData(QString filePath, QByteArray data, QString markSourceFilePath)
{
    Result result;
    result.requestedFilePath = filePath;
    writeBytes(std::move(data), filePath, markSourceFilePath, &result);
    return result;
}

bool PDFAppDocumentFileWriter::isFileChanged(const QString& filePath, const std::vector<QByteArray>& knownFiles)
{
    QFile file(filePath);
    if (knownFiles.empty() || !file.open(QIODevice::ReadOnly))
    {
        return false;
    }

    // A file of another size is not read
    bool isSizeKnown = false;
    for (const QByteArray& knownFile : knownFiles)
    {
        isSizeKnown = isSizeKnown || knownFile.size() == file.size();
    }
    return !isSizeKnown || std::find(knownFiles.cbegin(), knownFiles.cend(), file.readAll()) == knownFiles.cend();
}

void PDFAppDocumentFileWriter::writeBytes(QByteArray data, const QString& filePath, const QString& markSourceFilePath, Result* result)
{
    if (data.isEmpty() || data.size() > MAXIMUM_FILE_SIZE)
    {
        result->errorMessage = tr("The document is too large to be saved.");
        return;
    }

    // The Mark of the Web of a document from the internet (Windows) is read before
    // the file is replaced: the replacement by a temporary file has no stream
    // of the old file, the saved file (also of an attachment opened from the
    // memory, O18) keeps the mark
    const QByteArray markOfTheWeb = PDFAppAttachments::readMarkOfTheWeb(markSourceFilePath);

    // A temporary file renamed over the target: a failure leaves the old file. A
    // program, which reads the file at the moment (a thumbnail, an indexer of the
    // system), blocks the replacement on Windows for a short time: it is retried.
    if (!writeFile(filePath, data, &result->errorMessage))
    {
        return;
    }

    if (!markOfTheWeb.isEmpty())
    {
        // Best effort: the document is saved also without its mark
        PDFAppAttachments::writeMarkOfTheWeb(filePath, markOfTheWeb);
    }

    result->filePath = QFileInfo(filePath).canonicalFilePath();
    if (result->filePath.isEmpty())
    {
        result->filePath = QFileInfo(filePath).absoluteFilePath();
    }
    result->data = std::move(data);
    result->isSaved = true;
}

bool PDFAppDocumentFileWriter::writeFile(const QString& filePath, const QByteArray& data, QString* errorMessage)
{
    for (int attempt = 0; attempt < WRITE_ATTEMPTS; ++attempt)
    {
        if (attempt > 0)
        {
            QThread::msleep(WRITE_RETRY_DELAY);
        }

        QSaveFile file(filePath);
        if (!file.open(QIODevice::WriteOnly))
        {
            *errorMessage = file.errorString();
            if (!QFileInfo(filePath).absoluteDir().exists())
            {
                // A missing folder does not appear by waiting
                return false;
            }
            continue;
        }

        if (file.write(data) != data.size())
        {
            *errorMessage = file.errorString();
            file.cancelWriting();
            return false;
        }

        if (file.commit())
        {
            errorMessage->clear();
            return true;
        }
        *errorMessage = file.errorString();
    }
    return false;
}

int PDFAppDocumentFileWriter::getSignatureCount(const PDFDocument* document)
{
    return PDFForm::getSignatureCount(document);
}

int PDFAppDocumentFileWriter::getIncrementalSignatureCount(const PDFAppDocumentSnapshot& snapshot)
{
    if (snapshot.originalData.isEmpty() || snapshot.isOriginalDataWritten() || snapshot.isWholeFileRewritten || snapshot.isSignedRevisionGone ||
        snapshot.restoration != PDFAppDocumentRestoration::None)
    {
        return 0;
    }
    return getSignatureCount(snapshot.document.data());
}

bool PDFAppDocumentFileWriter::isOnlyCopyWritable(const PDFAppDocumentSnapshot& snapshot)
{
    // The original bytes of the file are written: nothing of the signed bytes changes
    if (snapshot.isOriginalDataWritten())
    {
        return false;
    }

    switch (snapshot.restoration)
    {
        case PDFAppDocumentRestoration::None:
            return false;

        case PDFAppDocumentRestoration::Restored:
            return getSignatureCount(snapshot.document.data()) > 0;

        case PDFAppDocumentRestoration::OldestContent:
            // The signatures of the last changes are not in the shown document, so it cannot tell
            return true;
    }
    return false;
}

bool PDFAppDocumentFileWriter::isWritable(const QString& filePath)
{
    if (filePath.isEmpty())
    {
        return false;
    }

    const QFileInfo fileInfo(filePath);
    if (fileInfo.exists())
    {
        return fileInfo.isFile() && fileInfo.isWritable();
    }

    const QFileInfo folderInfo(fileInfo.absolutePath());
    return folderInfo.isDir();
}

PDFAppDocumentSaver::PDFAppDocumentSaver(PDFAppDocumentTab* tab, QObject* parent) :
    BaseClass(parent),
    m_tab(tab),
    m_document(tab ? tab->getDocument() : nullptr)
{
    if (m_document)
    {
        // A document read again from the disk (a reload, another file) asks again
        // before its signatures are saved incrementally
        PDFDeferredDeletion::connect(m_document.data(), &PDFAppDocument::stateChanged, this, &PDFAppDocumentSaver::onDocumentStateChanged);
    }
}

PDFAppDocumentSaver::~PDFAppDocumentSaver()
{
    // The worker keeps its snapshot and ends by itself; nothing is delivered
    if (m_watcher)
    {
        m_watcher->disconnect(this);
    }

    if (m_operation)
    {
        m_operation->finish();
    }

    if (PDFMessageBox* dialog = m_dialog.data())
    {
        dialog->disconnect(this);
        dialog->hide();
        dialog->deleteLater();
    }
}

PDFMessageBox* PDFAppDocumentSaver::getDialog() const
{
    return m_dialog.data();
}

PDFAppDocument* PDFAppDocumentSaver::getDocument() const
{
    return m_document.data();
}

QWidget* PDFAppDocumentSaver::getDialogParent() const
{
    return m_tab ? m_tab->window() : nullptr;
}

bool PDFAppDocumentSaver::save()
{
    PDFAppDocument* document = getDocument();
    if (!document || !document->isReady())
    {
        return false;
    }

    if (!isRunning())
    {
        start(false);
    }
    return true;
}

bool PDFAppDocumentSaver::saveAs()
{
    PDFAppDocument* document = getDocument();
    if (!document || !document->isReady())
    {
        return false;
    }

    if (!isRunning())
    {
        start(true);
    }
    return true;
}

bool PDFAppDocumentSaver::canSave() const
{
    const PDFAppDocument* document = getDocument();
    if (!document || !document->isReady() || isRunning() || document->isLocked())
    {
        return false;
    }

    if (document->getFilePath().isEmpty())
    {
        // A copy, which has no file yet, is saved by Save as
        return true;
    }

    // An open editor of a form field is committed by the save (step 4, package D). A file that
    // cannot be written does not disable Save of the changes: the save says why and offers
    // Save As (writeFile), a gray Save would say nothing.
    return document->isModified() || document->hasPendingEdits();
}

bool PDFAppDocumentSaver::canSaveWhenModified() const
{
    const PDFAppDocument* document = getDocument();
    if (!document || !document->isReady() || isRunning() || document->isLocked())
    {
        return false;
    }

    // A copy without a file is saved by Save as; a file must be writable
    return document->getFilePath().isEmpty() || PDFAppDocumentFileWriter::isWritable(document->getFilePath());
}

bool PDFAppDocumentSaver::canSaveAs() const
{
    const PDFAppDocument* document = getDocument();
    return document && document->isReady() && !isRunning();
}

QString PDFAppDocumentSaver::getProposedFilePath() const
{
    const PDFAppDocument* document = getDocument();
    if (!document)
    {
        return QString();
    }

    if (!document->getFilePath().isEmpty())
    {
        // A file, which only a copy may leave, is not the proposed target
        if (PDFAppDocumentFileWriter::isOnlyCopyWritable(document->getSnapshot()))
        {
            const QFileInfo fileInfo(document->getFilePath());
            return fileInfo.dir().absoluteFilePath(QStringLiteral("%1_copy.pdf").arg(fileInfo.completeBaseName()));
        }
        return document->getFilePath();
    }

    // A copy without a file: its title in the documents of the user
    QString name = document->getTitle();
    if (!name.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
    {
        name += QStringLiteral(".pdf");
    }
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return folder.isEmpty() ? name : QDir(folder).absoluteFilePath(name);
}

void PDFAppDocumentSaver::start(bool isSaveAs)
{
    m_isFileWritten = false;
    PDFAppDocument* document = getDocument();
    if (!document)
    {
        return;
    }

    // An open editor of a form field is saved too (step 4, package D); a slot may close the tab:
    // a retired saver writes nothing
    QPointer<PDFAppDocumentSaver> guard(this);
    document->commitPendingEdits();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    document = getDocument();
    if (!document || !document->isReady())
    {
        finish(false);
        return;
    }

    // A damaged file only a copy may leave: the same question for Save and for Save as, the
    // signatures do not hold in the copy
    const PDFAppDocumentSnapshot snapshot = document->getSnapshot();
    if (PDFAppDocumentFileWriter::isOnlyCopyWritable(snapshot))
    {
        showRestoredDialog(snapshot);
        return;
    }

    // No incremental update and no question for a display version of an XFA form (step 8)
    // and for the result of a tool, which rewrites the file (O31)
    const int signatureCount = PDFAppDocumentFileWriter::getIncrementalSignatureCount(snapshot);
    const bool isIncremental = signatureCount > 0;

    if (isSaveAs || document->getFilePath().isEmpty())
    {
        // Save as: a signed document keeps its signatures in the new file as well
        chooseFileAndWrite(isIncremental);
        return;
    }

    if (isIncremental && !m_isSignedSaveConfirmed)
    {
        showSignedDialog(signatureCount);
        return;
    }

    writeFile(document->getFilePath(), isIncremental, false);
}

void PDFAppDocumentSaver::chooseFileAndWrite(bool isIncremental)
{
    m_step = Step::FileDialog;
    m_isFileIncremental = isIncremental;

    // A slot of the state may close the tab with the saver: a retired saver asks for no file
    QPointer<PDFAppDocumentSaver> guard(this);
    Q_EMIT stateChanged();
    if (!guard || PDFDeferredDeletion::isRetired(this) || m_step != Step::FileDialog)
    {
        return;
    }

    // The native dialog without a nested event loop (A0): the file comes to onFileChosen,
    // never inside this call. The request is a child of the saver: a saver deleted meanwhile
    // gets nothing (the dialog stays, until the user closes it). The handler of the tests is
    // foreign code, which may delete the saver.
    PDFAppFileDialogRequest* request = PDFAppFileDialogs::requestSaveFileName(getDialogParent(), getProposedFilePath(), this, &PDFAppDocumentSaver::onFileChosen);
    if (guard)
    {
        m_fileRequest = request;
    }
}

void PDFAppDocumentSaver::onFileChosen(const QString& filePath)
{
    m_fileRequest = nullptr;
    if (m_step != Step::FileDialog)
    {
        return;
    }

    if (filePath.isEmpty() || !getDocument() || !getDocument()->isReady())
    {
        finish(false);
        return;
    }

    writeFile(filePath, m_isFileIncremental, true);
}

PDFAppAutoRefresh* PDFAppDocumentSaver::getAutoRefresh() const
{
    const PDFAppDocumentFileCommandHandler* handler = PDFAppDocumentFileCommandHandler::find(m_tab);
    return handler ? handler->getAutoRefresh() : nullptr;
}

std::vector<QByteArray> PDFAppDocumentSaver::getKnownFiles(const QString& filePath) const
{
    // The bytes the document was read from or saved as, and those the user has kept his version against
    std::vector<QByteArray> knownFiles;
    const PDFAppDocument* document = getDocument();
    const PDFAppAutoRefresh* refresh = getAutoRefresh();
    if (document && refresh && refresh->isCheckWaiting() && !document->getOriginalData().isEmpty() && QFileInfo(filePath) == QFileInfo(refresh->getWatchedPath()))
    {
        knownFiles.push_back(document->getOriginalData());
        if (!refresh->getKeptData().isEmpty())
        {
            knownFiles.push_back(refresh->getKeptData());
        }
    }
    return knownFiles;
}

void PDFAppDocumentSaver::writeFile(const QString& filePath, bool isIncremental, bool isChosen)
{
    PDFAppDocument* document = getDocument();
    if (!document || !document->isReady())
    {
        finish(false);
        return;
    }

    const QString nativePath = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath());

    // The copy of a damaged file never replaces it: the name of the file, chosen with the
    // question of the file dialog, is not the word of the user about the signed bytes
    if (!document->getFilePath().isEmpty() && PDFAppDocumentFileWriter::isOnlyCopyWritable(document->getSnapshot()) && QFileInfo(filePath) == QFileInfo(document->getFilePath()))
    {
        showErrorDialog(filePath, tr("This is the damaged file itself, and it stays as it is. Choose another name for the copy."), nativePath);
        return;
    }

    if (isOpenInAnotherDocument(filePath))
    {
        showErrorDialog(filePath, tr("The file is open in another tab. Your changes are still in the document – save them to another file, or close the other tab and save again."),
                        nativePath);
        return;
    }

    if (!PDFAppDocumentFileWriter::isWritable(filePath))
    {
        // The file is not touched: the user saves the changes elsewhere
        if (QFileInfo::exists(filePath))
        {
            showErrorDialog(filePath, tr("The file is read-only. Your changes are still in the document – save them to another file, or make the file writable and save again."),
                            tr("%1\nAccess is denied: the file is read-only.").arg(nativePath));
        }
        else
        {
            showErrorDialog(filePath, tr("The folder of the file does not exist. Your changes are still in the document – save them to another file."),
                            tr("%1\nThe folder was not found.").arg(nativePath));
        }
        return;
    }

    const PDFAppDocumentSnapshot snapshot = document->getSnapshot();
    PDFAppDocumentFileWriter::Request request;
    request.document = snapshot.document;
    request.originalData = snapshot.originalData;
    request.filePath = filePath;
    // A display version of an XFA form and a document with encrypted attachments (Q5.9 c, owner
    // 2026-11-15) are written as the original file, byte for byte
    request.isIncremental = isIncremental && !snapshot.isOriginalDataWritten();
    request.isOriginalData = snapshot.isOriginalDataWritten();
    request.version = snapshot.version;
    request.markSourceFilePath = document->getOriginFilePath();
    if (!isChosen && document->isModified())
    {
        // Only a document with changes has the question about the changed file
        request.knownFiles = getKnownFiles(filePath);
    }
    startWriter(std::move(request), filePath);
}

void PDFAppDocumentSaver::startWriter(PDFAppDocumentFileWriter::Request request, const QString& filePath)
{
    PDFAppDocument* document = getDocument();

    // The document stays usable: the worker writes the snapshot
    m_step = Step::Writing;
    QFutureWatcher<PDFAppDocumentFileWriter::Result>* watcher = new QFutureWatcher<PDFAppDocumentFileWriter::Result>(this);
    m_watcher = watcher;
    connect(watcher, &QFutureWatcher<PDFAppDocumentFileWriter::Result>::finished, this, &PDFAppDocumentSaver::onWriterFinished);
    watcher->setFuture(QtConcurrent::run(&PDFAppDocumentFileWriter::write, std::move(request)));

    // The document announces the operation (operationsChanged): a slot may delete
    // the tab (the started worker writes the file anyway)
    const QString fileName = QFileInfo(filePath).fileName();
    QPointer<PDFAppDocumentSaver> guard(this);
    PDFAppDocumentOperation* operation = document->beginOperation(PDFAppDocumentOperationKind::Save, tr("Saving %1").arg(fileName), false);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_operation = operation;
    Q_EMIT stateChanged();
}

bool PDFAppDocumentSaver::writeSilently(PDFAppDocumentFileWriter::Request request, QString* errorMessage)
{
    QString error;
    PDFAppDocument* document = getDocument();
    if (!document || !document->isReady())
    {
        error = tr("The document is not available any more.");
    }
    else if (isRunning())
    {
        error = tr("The document is being saved. Try it again when it ends.");
    }
    else if (PDFAppDocumentFileWriter::isOnlyCopyWritable(document->getSnapshot()))
    {
        error = tr("The file is damaged, so it stays as it is. Only a copy can be saved.");
    }
    else if (isOpenInAnotherDocument(request.filePath))
    {
        error = tr("The file is open in another tab.");
    }
    else if (!PDFAppDocumentFileWriter::isWritable(request.filePath))
    {
        error = QFileInfo::exists(request.filePath) ? tr("The file is read-only.") : tr("The folder of the file does not exist.");
    }

    if (!error.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = error;
        }
        return false;
    }

    m_isSilent = true;
    const QString filePath = request.filePath;
    request.knownFiles = getKnownFiles(filePath);
    startWriter(std::move(request), filePath);
    return true;
}

void PDFAppDocumentSaver::completeSilentWrite(quint64 version, const PDFAppDocumentFileWriter::Result& result)
{
    // The file has been written: a saver retired by a slot of the document state (its tab closed) still
    // records it in Recent (coordinator 2026-11-23, as before step A)
    QPointer<PDFAppDocumentSaver> guard(this);
    if (PDFAppDocument* document = getDocument(); document && document->isReady())
    {
        document->setSavedAs(version, result.filePath, result.data);
    }

    if (guard)
    {
        recordSavedFile(result.filePath);
    }
}

void PDFAppDocumentSaver::onWriterFinished()
{
    QFutureWatcher<PDFAppDocumentFileWriter::Result>* watcher = m_watcher.data();
    if (!watcher || sender() != watcher)
    {
        return;
    }

    const PDFAppDocumentFileWriter::Result result = watcher->future().result();
    m_watcher = nullptr;
    watcher->deleteLater();
    QPointer<PDFAppDocumentSaver> guard(this);

    // Once the file is written, the save is done also for a saver retired by a slot below (its tab closed;
    // coordinator 2026-11-23, as before step A): the document is marked saved, the file is recorded in Recent
    // and a save request answers true (a quit or a session end saved). Only new work (a question, UI of the
    // tab, a signal) stops.
    m_isFileWritten = !m_isSilent && result.isSaved;

    // The document announces the finished operation (a slot may close the tab)
    if (PDFAppDocumentOperation* operation = m_operation.data())
    {
        m_operation = nullptr;
        operation->finish();
        if (!guard || (PDFDeferredDeletion::isRetired(this) && !m_isFileWritten))
        {
            return;
        }
    }

    if (m_isSilent)
    {
        // No dialog: the receiver says what happens. The automatic refresh learns
        // the write first (F6, the file has the bytes of the new document).
        m_isSilent = false;
        m_step = Step::Idle;

        if (result.isSaved)
        {
            Q_EMIT fileWritten(result.filePath);
        }
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            Q_EMIT stateChanged();
        }
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            Q_EMIT silentWriteFinished(result);
        }
        return;
    }

    PDFAppDocument* document = getDocument();
    if (!document)
    {
        finish(false);
        return;
    }

    if (result.isFileChanged)
    {
        // The question of the automatic refresh says it, after the save has ended (its slots may close the tab)
        QPointer<PDFAppAutoRefresh> refresh = getAutoRefresh();
        finish(false);
        if (refresh && !PDFDeferredDeletion::isRetired(refresh.data()))
        {
            refresh->askAboutChangedFile();
        }
        return;
    }

    if (!result.isSaved)
    {
        // The file of the request (Save As writes another file than the document has)
        const QString failedPath = !result.requestedFilePath.isEmpty() ? result.requestedFilePath : document->getFilePath();
        const QString nativePath = failedPath.isEmpty() ? QString() : QDir::toNativeSeparators(QFileInfo(failedPath).absoluteFilePath());
        showErrorDialog(failedPath, tr("The file could not be written. Your changes are still in the document – save them to another file, or try it again."),
                        result.errorMessage.isEmpty() ? nativePath : QStringLiteral("%1\n%2").arg(nativePath, result.errorMessage));
        return;
    }

    if (document->isReady())
    {
        // The written version (a document changed meanwhile stays modified)
        document->setSavedAs(result.version, result.filePath, result.data);
    }
    if (!guard)
    {
        return;
    }

    if (!PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT fileWritten(result.filePath);
        if (!guard)
        {
            return;
        }
    }

    recordSavedFile(result.filePath);
    if (PDFDeferredDeletion::isRetired(this))
    {
        // The save request has its answer from the retire (hasWrittenFile); no signal of a retired saver
        m_step = Step::Idle;
        return;
    }
    finish(true);
}

void PDFAppDocumentSaver::recordSavedFile(const QString& filePath)
{
    // Recent: the saved file and its new thumbnail
    PDFAppContext* context = m_tab ? m_tab->getContext() : nullptr;
    if (context && context->getDatabase())
    {
        QString storedPath;
        const PDFDatabaseError error = context->getRecent().recordOpened(filePath, &storedPath);
        if (error.isError())
        {
            qWarning("The saved file was not recorded in Recent: %s", qPrintable(error.toString()));
        }
        else if (PDFAppThumbnailer* thumbnailer = context->getThumbnailer())
        {
            thumbnailer->requestThumbnail(storedPath.isEmpty() ? filePath : storedPath);
        }
    }
}

void PDFAppDocumentSaver::showSignedDialog(int signatureCount)
{
    PDFAppDocument* document = getDocument();
    if (!document)
    {
        finish(false);
        return;
    }

    closeDialog();

    PDFMessageBox* dialog = new PDFMessageBox(PDFThemeIcons::Badge::Information, tr("Save the signed document?"),
                                              (signatureCount == 1 ? tr("%1 has a signature. Your changes are saved as an incremental update: the signed version stays in the file and the signature can still be verified.")
                                                                   : tr("%1 has %Ln signatures. Your changes are saved as an incremental update: the signed versions stay in the file and the signatures can still be verified.", nullptr, signatureCount))
                                                  .arg(document->getTitle()),
                                              QDialogButtonBox::NoButton, getDialogParent());
    dialog->setObjectName(QStringLiteral("saveSignedDialog"));
    dialog->setCardWidth(PDFAppDocumentSaveHelper::MESSAGE_BOX_WIDTH);
    const int changeCount = document->getUnsavedChangeCount();
    dialog->setDetailedText(changeCount == 1 ? tr("Verification lists the changes made after signing (1 change).")
                                             : changeCount > 1 ? tr("Verification lists the changes made after signing (%Ln changes).", nullptr, changeCount)
                                                               : tr("Verification lists the changes made after signing."));
    PDFAppMainWindow::prepareDialog(dialog, m_tab);

    // destructive / other action leading, Cancel next to the primary button (958:28033)
    QPushButton* saveCopyButton = dialog->addActionButton(tr("Save as Copy…"), PDFMessageBox::ActionPosition::Leading, false);
    saveCopyButton->setObjectName(QStringLiteral("saveCopyButton"));
    QPushButton* cancelButton = dialog->addActionButton(tr("Cancel"), PDFMessageBox::ActionPosition::Trailing, false);
    cancelButton->setObjectName(QStringLiteral("cancelButton"));
    QPushButton* saveButton = dialog->addActionButton(tr("Save Incrementally"), PDFMessageBox::ActionPosition::Trailing, true);
    saveButton->setObjectName(QStringLiteral("saveButton"));

    connect(saveCopyButton, &QPushButton::clicked, this, &PDFAppDocumentSaver::onSignedDialogSaveAsCopy);
    connect(cancelButton, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(saveButton, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(dialog, &QDialog::finished, this, &PDFAppDocumentSaver::onSignedDialogFinished);

    m_dialog = dialog;
    m_step = Step::SignedDialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    PDFDeferredDeletion::setOwner(dialog, this);
    dialog->open();
    Q_EMIT stateChanged();
}

void PDFAppDocumentSaver::showRestoredDialog(const PDFAppDocumentSnapshot& snapshot)
{
    PDFAppDocument* document = getDocument();
    if (!document)
    {
        finish(false);
        return;
    }

    closeDialog();

    // The two reasons of PDFAppDocumentFileWriter::isOnlyCopyWritable, what the user can see of them
    const int signatureCount = PDFAppDocumentFileWriter::getSignatureCount(snapshot.document.data());
    QString text;
    if (signatureCount == 1)
    {
        text = tr("%1 is damaged and has a signature. PDF4QT cannot add your changes to the signed file, so it stays as it is. The copy is a new, whole file, and the signature will not be valid in it.");
    }
    else if (signatureCount > 1)
    {
        text = tr("%1 is damaged and has %Ln signatures. PDF4QT cannot add your changes to the signed file, so it stays as it is. The copy is a new, whole file, and the signatures will not be valid in it.", nullptr, signatureCount);
    }
    else
    {
        text = tr("Only the oldest content of %1 can be read. Saving over the file would lose the rest of it, so it stays as it is. The copy is a new file with what you see.");
    }

    PDFMessageBox* dialog = new PDFMessageBox(PDFThemeIcons::Badge::Warning, tr("This damaged file can be saved only as a copy"), text.arg(document->getTitle()),
                                              QDialogButtonBox::NoButton, getDialogParent());
    dialog->setObjectName(QStringLiteral("saveRestoredDialog"));
    dialog->setCardWidth(PDFAppDocumentSaveHelper::MESSAGE_BOX_WIDTH);
    PDFAppMainWindow::prepareDialog(dialog, m_tab);

    // No button of Save over the file: it could only fail. Cancel next to the primary button (958:28033)
    QPushButton* cancelButton = dialog->addActionButton(tr("Cancel"), PDFMessageBox::ActionPosition::Trailing, false);
    cancelButton->setObjectName(QStringLiteral("cancelButton"));
    QPushButton* saveCopyButton = dialog->addActionButton(tr("Save as Copy…"), PDFMessageBox::ActionPosition::Trailing, true);
    saveCopyButton->setObjectName(QStringLiteral("saveCopyButton"));

    connect(cancelButton, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(saveCopyButton, &QPushButton::clicked, dialog, &QDialog::accept);
    connect(dialog, &QDialog::finished, this, &PDFAppDocumentSaver::onRestoredDialogFinished);

    m_dialog = dialog;
    m_step = Step::RestoredDialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    PDFDeferredDeletion::setOwner(dialog, this);
    dialog->open();
    Q_EMIT stateChanged();
}

void PDFAppDocumentSaver::onRestoredDialogFinished(int result)
{
    if (sender() != m_dialog.data() || m_step != Step::RestoredDialog)
    {
        return;
    }

    m_dialog = nullptr;
    PDFAppDocument* document = getDocument();
    if (result != QDialog::Accepted || !document || !document->isReady())
    {
        finish(false);
        return;
    }

    chooseFileAndWrite(false);
}

void PDFAppDocumentSaver::onSignedDialogFinished(int result)
{
    if (sender() != m_dialog.data() || m_step != Step::SignedDialog)
    {
        // Save as Copy… has already taken over the flow
        return;
    }

    m_dialog = nullptr;
    PDFAppDocument* document = getDocument();
    if (result != QDialog::Accepted || !document || !document->isReady())
    {
        finish(false);
        return;
    }

    m_isSignedSaveConfirmed = true;
    writeFile(document->getFilePath(), true, false);
}

void PDFAppDocumentSaver::onSignedDialogSaveAsCopy()
{
    if (m_step != Step::SignedDialog)
    {
        return;
    }

    // The dialog is closed without its result: the file dialog continues the flow
    if (PDFMessageBox* dialog = m_dialog.data())
    {
        m_dialog = nullptr;
        dialog->disconnect(this);
        dialog->hide();
        dialog->deleteLater();
    }

    chooseFileAndWrite(true);
}

void PDFAppDocumentSaver::showErrorDialog(const QString& filePath, const QString& text, const QString& details)
{
    closeDialog();

    const QString name = filePath.isEmpty() ? (getDocument() ? getDocument()->getTitle() : QString()) : QFileInfo(filePath).fileName();
    PDFMessageBox* dialog = new PDFMessageBox(PDFThemeIcons::Badge::Critical, tr("%1 could not be saved").arg(name), text, QDialogButtonBox::NoButton, getDialogParent());
    dialog->setObjectName(QStringLiteral("saveErrorDialog"));
    dialog->setCardWidth(PDFAppDocumentSaveHelper::MESSAGE_BOX_WIDTH);
    dialog->setDetailedText(details);
    PDFAppMainWindow::prepareDialog(dialog, m_tab);

    QPushButton* cancelButton = dialog->addActionButton(tr("Cancel"), PDFMessageBox::ActionPosition::Trailing, false);
    cancelButton->setObjectName(QStringLiteral("cancelButton"));
    QPushButton* saveAsButton = dialog->addActionButton(tr("Save As…"), PDFMessageBox::ActionPosition::Trailing, true);
    saveAsButton->setObjectName(QStringLiteral("saveAsButton"));

    connect(cancelButton, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(saveAsButton, &QPushButton::clicked, this, &PDFAppDocumentSaver::onErrorDialogSaveAs);
    connect(dialog, &QDialog::rejected, this, &PDFAppDocumentSaver::onErrorDialogRejected);

    m_dialog = dialog;
    m_step = Step::ErrorDialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    PDFDeferredDeletion::setOwner(dialog, this);
    dialog->open();
    Q_EMIT stateChanged();
}

void PDFAppDocumentSaver::onErrorDialogSaveAs()
{
    if (m_step != Step::ErrorDialog)
    {
        return;
    }

    if (PDFMessageBox* dialog = m_dialog.data())
    {
        m_dialog = nullptr;
        dialog->disconnect(this);
        dialog->hide();
        dialog->deleteLater();
    }

    const PDFAppDocument* document = getDocument();
    chooseFileAndWrite(document && PDFAppDocumentFileWriter::getIncrementalSignatureCount(document->getSnapshot()) > 0);
}

void PDFAppDocumentSaver::closeDialog()
{
    if (PDFMessageBox* dialog = m_dialog.data())
    {
        m_dialog = nullptr;
        dialog->disconnect(this);
        dialog->hide();
        dialog->deleteLater();
    }
}

void PDFAppDocumentSaver::onErrorDialogRejected()
{
    // Cancel or Escape of save-error ends the flow
    if (sender() != m_dialog.data() || m_step != Step::ErrorDialog)
    {
        return;
    }

    m_dialog = nullptr;
    finish(false);
}

void PDFAppDocumentSaver::onDocumentStateChanged()
{
    // The document has been opened again (another file, a password entered)
    m_isSignedSaveConfirmed = false;
}

void PDFAppDocumentSaver::finish(bool isSaved)
{
    m_step = Step::Idle;

    QPointer<PDFAppDocumentSaver> guard(this);
    Q_EMIT stateChanged();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT finished(isSaved);
    }
}

bool PDFAppDocumentSaver::isOpenInAnotherDocument(const QString& filePath) const
{
    PDFAppContext* context = m_tab ? m_tab->getContext() : nullptr;
    PDFAppDocumentRegistry* registry = context ? context->getDocumentRegistry() : nullptr;
    const QString canonicalPath = QFileInfo(filePath).canonicalFilePath();
    if (!registry || canonicalPath.isEmpty())
    {
        return false;
    }

    const PDFAppDocument* other = registry->findByCanonicalPath(canonicalPath);
    return other && other != getDocument();
}

PDFAppDocumentSaveRequest::PDFAppDocumentSaveRequest(PDFAppDocumentSaver* saver, QObject* receiver) :
    BaseClass(receiver),
    m_saver(saver)
{
    setObjectName(QStringLiteral("documentSaveRequest"));
}

PDFAppDocumentSaveRequest::~PDFAppDocumentSaveRequest() = default;

void PDFAppDocumentSaveRequest::begin(Kind kind)
{
    // Every result of this call is delivered from the event loop (never inside start)
    m_isInCall = true;

    PDFAppDocumentSaver* saver = m_saver.data();
    if (!saver || PDFDeferredDeletion::isRetired(saver))
    {
        // No tab, which can save (a retired saver starts nothing, and its notifier has emitted already)
        deliver(false);
        m_isInCall = false;
        return;
    }

    // Connected before the start: a save, which ends inside the call (a document, which
    // cannot be saved after the commit of its editor), is delivered from the event loop
    connect(saver, &PDFAppDocumentSaver::finished, this, &PDFAppDocumentSaveRequest::onSaverFinished);
    // The end of the saver (its tab closed: retire, or a deletion) is aboutToBeDeleted of its notifier
    PDFDeferredDeletion::connect(PDFDeferredDeletion::getNotifier(saver), &PDFLifetimeNotifier::aboutToBeDeleted, this, &PDFAppDocumentSaveRequest::onSaverDestroyed);

    // The saver runs code of the application (the commit of an editor, its state): the
    // receiver and this request with it may be deleted meanwhile (the receiver is any object, also one
    // without deferred deletion: this guard stays)
    QPointer<PDFAppDocumentSaveRequest> guard(this);
    const bool isStarted = kind == Kind::SaveAs ? saver->saveAs() : saver->save();
    if (!guard)
    {
        return;
    }

    if (!isStarted)
    {
        // Nothing can be saved (no signal of the saver comes)
        deliver(false);
    }
    m_isInCall = false;
}

void PDFAppDocumentSaveRequest::onSaverFinished(bool isSaved)
{
    deliver(isSaved);
}

void PDFAppDocumentSaveRequest::onSaverDestroyed()
{
    // The saver is retired or dying: only the pointer is forgotten here (arch/conventions.md), the end is
    // delivered from the event loop, never inside the retire or the destruction of the saver. A saver retired
    // after its worker has written the file finishes the save (true); a deleted one is gone already here.
    const PDFAppDocumentSaver* saver = m_saver.data();
    const bool isSaved = saver && saver->hasWrittenFile();
    m_saver = nullptr;
    if (m_isPending && !m_isDeliveryQueued)
    {
        m_isDeliveryQueued = true;
        m_laterResult = isSaved;
        QMetaObject::invokeMethod(this, &PDFAppDocumentSaveRequest::onDeliverLater, Qt::QueuedConnection);
    }
}

void PDFAppDocumentSaveRequest::deliver(bool isSaved)
{
    if (!m_isPending || m_isDeliveryQueued)
    {
        return;
    }

    if (m_isInCall || !m_saver)
    {
        // Never inside the call of start: from the event loop
        m_isDeliveryQueued = true;
        m_laterResult = isSaved;
        QMetaObject::invokeMethod(this, &PDFAppDocumentSaveRequest::onDeliverLater, Qt::QueuedConnection);
        return;
    }

    m_isDeliveryQueued = true;
    m_laterResult = isSaved;
    onDeliverLater();
}

void PDFAppDocumentSaveRequest::onDeliverLater()
{
    if (!m_isPending)
    {
        return;
    }

    // The state first, the signal last (its slot may delete the saver, the tab, anything)
    m_isPending = false;
    if (PDFAppDocumentSaver* saver = m_saver.data())
    {
        saver->disconnect(this);
    }
    deleteLater();
    Q_EMIT finished(m_laterResult);
}

PDFAppDocumentFileCommandHandler::PDFAppDocumentFileCommandHandler(PDFAppDocumentTab* tab) :
    BaseClass(PDFAppDocumentPackage::File, tab)
{
    m_saver = new PDFAppDocumentSaver(tab, this);
    m_autoRefresh = new PDFAppAutoRefresh(tab, this);
    m_printController = new PDFAppPrintController(tab, this);
    m_sendMail = new PDFAppSendMail(tab, m_saver, this);
    m_restoredFileBar = new PDFAppRestoredFileBar(tab, this);

    connect(m_saver, &PDFAppDocumentSaver::stateChanged, this, &PDFAppDocumentFileCommandHandler::onPartStateChanged);
    connect(m_saver, &PDFAppDocumentSaver::finished, this, &PDFAppDocumentFileCommandHandler::onSaverFinished);
    PDFDeferredDeletion::connect(m_saver.data(), &PDFAppDocumentSaver::fileWritten, m_autoRefresh.data(), &PDFAppAutoRefresh::ignoreOwnWrite);
    connect(m_autoRefresh, &PDFAppAutoRefresh::stateChanged, this, &PDFAppDocumentFileCommandHandler::onPartStateChanged);
    connect(m_printController, &PDFAppPrintController::stateChanged, this, &PDFAppDocumentFileCommandHandler::onPartStateChanged);
    connect(m_sendMail, &PDFAppSendMail::stateChanged, this, &PDFAppDocumentFileCommandHandler::onPartStateChanged);

    if (PDFAppDocument* document = tab ? tab->getDocument() : nullptr)
    {
        // Save is enabled by the changes of the document
        PDFDeferredDeletion::connect(document, &PDFAppDocument::modifiedChanged, this, &PDFAppDocumentFileCommandHandler::onPartStateChanged);
        PDFDeferredDeletion::connect(document, &PDFAppDocument::lockChanged, this, &PDFAppDocumentFileCommandHandler::onPartStateChanged);
        PDFDeferredDeletion::connect(document, &PDFAppDocument::stateChanged, this, &PDFAppDocumentFileCommandHandler::onPartStateChanged);
    }
}

PDFAppDocumentFileCommandHandler::~PDFAppDocumentFileCommandHandler()
{
    // The parts are children; they are deleted first, so they report nothing
    for (QObject* part : { static_cast<QObject*>(m_saver.data()), static_cast<QObject*>(m_autoRefresh.data()),
                           static_cast<QObject*>(m_printController.data()), static_cast<QObject*>(m_sendMail.data()) })
    {
        if (part)
        {
            part->disconnect(this);
            delete part;
        }
    }
}

PDFAppDocumentFileCommandHandler* PDFAppDocumentFileCommandHandler::find(const PDFAppDocumentTab* tab)
{
    return tab ? qobject_cast<PDFAppDocumentFileCommandHandler*>(tab->findHandler(PDFAppCommands::save())) : nullptr;
}

PDFAppPage* PDFAppDocumentFileCommandHandler::getShownPage() const
{
    const PDFAppDocumentTab* tab = getTab();
    return tab ? tab->getPage() : nullptr;
}

void PDFAppDocumentFileCommandHandler::execute(const QString& commandId)
{
    if (commandId == PDFAppCommands::save() || commandId == PDFAppCommands::saveAs())
    {
        // The shown page asks first (an open tool with work, which is not in the document yet; zadani.md KE.3,
        // zadani_gui.md 4.21): its question is open - the answer saves by save / saveAs below, which never ask, or
        // saves nothing. The show of the question runs code of the application: nothing of the handler is used
        // after it.
        PDFAppPage* page = getShownPage();
        if (page && page->requestSaveQuestion(commandId))
        {
            return;
        }
    }

    if (commandId == PDFAppCommands::save())
    {
        save();
    }
    else if (commandId == PDFAppCommands::saveAs())
    {
        saveAs();
    }
    else if (commandId == PDFAppCommands::print())
    {
        if (m_printController)
        {
            m_printController->showPrintDialog();
        }
    }
    else if (commandId == PDFAppCommands::sendMail())
    {
        if (m_sendMail)
        {
            m_sendMail->send();
        }
    }
    else if (commandId == PDFAppCommands::autoRefresh())
    {
        if (m_autoRefresh)
        {
            m_autoRefresh->setEnabled(!m_autoRefresh->isEnabled());
        }
    }
}

bool PDFAppDocumentFileCommandHandler::isEnabled(const QString& commandId) const
{
    const PDFAppDocument* document = getDocument();
    if (!document || !document->isReady())
    {
        return false;
    }

    if (commandId == PDFAppCommands::save())
    {
        if (m_saver && m_saver->canSave())
        {
            return true;
        }

        // A document without changes of its own, over which an open tool holds work (zadani.md KE.3): Save asks the
        // question of the tool, which offers to apply the work first - only when Save could save the document once
        // it is changed (not locked, no save running, no file or a writable one; R3-4: the question
        // of an unchanged document is not asked for a read-only file, Save As asks it). The shell of the tool refreshes the actions, when the answer of
        // the page changes (PDFDocumentToolShell::hasSaveQuestion).
        const PDFAppPage* page = getShownPage();
        return m_saver && m_saver->canSaveWhenModified() && page && page->hasSaveQuestion();
    }
    if (commandId == PDFAppCommands::saveAs())
    {
        return m_saver && m_saver->canSaveAs();
    }
    if (commandId == PDFAppCommands::print())
    {
        return m_printController && m_printController->canPrint();
    }
    if (commandId == PDFAppCommands::sendMail())
    {
        return m_sendMail && m_sendMail->canSend();
    }
    if (commandId == PDFAppCommands::autoRefresh())
    {
        return !document->getFilePath().isEmpty();
    }
    return false;
}

PDFAppCommandAvailability PDFAppDocumentFileCommandHandler::getRefusal(const QString& commandId) const
{
    const PDFAppDocument* document = getDocument();
    const PDFAppCommandAvailability running = PDFAppCommandAvailability::unavailable(PDFAppCommandReasons::operationRunning());
    if (commandId == PDFAppCommands::save())
    {
        if (document->isLocked() || document->isPagedXFA())
        {
            return PDFAppCommandAvailability::unavailable(PDFAppCommandReasons::documentLocked());
        }
        return m_saver && m_saver->isRunning() ? running : PDFAppCommandAvailability::unavailable(tr("No changes to save"));
    }
    if (commandId == PDFAppCommands::print())
    {
        if (document->getPageCount() == 0)
        {
            return PDFAppCommandAvailability::unavailable(PDFAppCommandReasons::noPages());
        }
        const bool isPermitted = PDFAppDocumentPermissions::isAvailable(document->getDocument().data(), PDFAppPermissionRequest::create(PDFAppPermissionAction::Print));
        return isPermitted ? running : PDFAppCommandAvailability::unavailable(PDFAppCommandReasons::noPermission());
    }
    if (commandId == PDFAppCommands::sendMail())
    {
        // No e-mail application of the system
        return m_sendMail && m_sendMail->isAvailable() ? running : PDFAppCommandAvailability::neverHere();
    }
    if (commandId == PDFAppCommands::autoRefresh())
    {
        return PDFAppCommandAvailability::unavailable(PDFAppCommandReasons::saveDocumentFirst());
    }
    return running;
}

bool PDFAppDocumentFileCommandHandler::isChecked(const QString& commandId) const
{
    if (commandId == PDFAppCommands::autoRefresh())
    {
        return m_autoRefresh && m_autoRefresh->isEnabled();
    }
    return false;
}

PDFAppDocumentSaver* PDFAppDocumentFileCommandHandler::getSaver() const
{
    return m_saver.data();
}

PDFAppAutoRefresh* PDFAppDocumentFileCommandHandler::getAutoRefresh() const
{
    return m_autoRefresh.data();
}

PDFAppPrintController* PDFAppDocumentFileCommandHandler::getPrintController() const
{
    return m_printController.data();
}

PDFAppSendMail* PDFAppDocumentFileCommandHandler::getSendMail() const
{
    return m_sendMail.data();
}

bool PDFAppDocumentFileCommandHandler::save()
{
    return m_saver && m_saver->save();
}

bool PDFAppDocumentFileCommandHandler::saveAs()
{
    return m_saver && m_saver->saveAs();
}

void PDFAppDocumentFileCommandHandler::onPartStateChanged()
{
    Q_EMIT stateChanged();
}

void PDFAppDocumentFileCommandHandler::onSaverFinished(bool isSaved)
{
    Q_EMIT saveFinished(isSaved);
}

}   // namespace pdf

#include "moc_pdfappdocumentsave.cpp"
