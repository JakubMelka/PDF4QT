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

#include "pdfappscansave.h"
#include "pdfappcontext.h"
#include "pdfappdocumentregistry.h"
#include "pdfappfiledrop.h"
#include "pdfapphomedialogs.h"
#include "pdfappleaveflow.h"
#include "pdfappplaintext.h"
#include "pdfapptoolpathrules.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolrunner.h"

#include <QDir>
#include <QFileInfo>
#include <QProgressBar>
#include <QPushButton>

#include <algorithm>

namespace pdf
{

/// Functions of this file
class PDFAppScanSaveHelper
{
public:
    PDFAppScanSaveHelper() = delete;

    static constexpr int DIALOG_WIDTH = 520;

    /// The bytes of the new document of the result, empty = none
    static QByteArray findDocumentData(const PDFDocumentToolResult& result);
};

QByteArray PDFAppScanSaveHelper::findDocumentData(const PDFDocumentToolResult& result)
{
    for (const PDFDocumentToolOutputDocument& document : result.documents)
    {
        if (document.kind == PDFDocumentToolOutputDocument::Kind::New)
        {
            return document.writtenData;
        }
    }
    return QByteArray();
}

PDFAppScanSave::PDFAppScanSave(PDFAppScanWorkspace* workspace, QObject* parent) :
    BaseClass(parent),
    m_workspace(workspace),
    m_writer(new PDFAppToolResultWriter(this))
{
    connect(m_writer, &PDFAppToolResultWriter::finished, this, &PDFAppScanSave::onWritten);
}

PDFAppScanSave::~PDFAppScanSave() = default;

QDialog* PDFAppScanSave::getDialog() const
{
    return m_dialog.data();
}

QString PDFAppScanSave::getProposedFilePath(const QString& folder)
{
    // The disk of another computer is not asked in the thread of the user interface; the file dialog asks before it
    // replaces a file anyway
    constexpr int MAXIMUM_NUMBER = 99;
    const QDir directory(folder);
    const QString firstPath = directory.filePath(tr("Scan") + QStringLiteral(".pdf"));
    if (PDFAppToolPathRules::isDeviceOrNetworkPath(folder) || !QFileInfo::exists(firstPath))
    {
        return firstPath;
    }
    for (int number = 2; number <= MAXIMUM_NUMBER; ++number)
    {
        const QString path = directory.filePath(tr("Scan %1").arg(number) + QStringLiteral(".pdf"));
        if (!QFileInfo::exists(path))
        {
            return path;
        }
    }
    return firstPath;
}

bool PDFAppScanSave::start(QWidget* dialogParent, const QString& folder)
{
    const bool isWriteEnding = m_step == Step::Writing && m_isCanceled && !m_dialog;
    if ((m_step != Step::Idle && !isWriteEnding) || !m_workspace || m_workspace->isShutDown() || m_workspace->getPages().empty() || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    m_folder = folder;
    if (isWriteEnding)
    {
        // The canceled write cannot be stopped (a slow disk): the new save goes on at its end, the user sees why
        m_isWaitingForWrite = true;
        openDialog(dialogParent);
        m_progressBar->setRange(0, 0);
        showTexts(tr("Finishing the last save…"), tr("The PDF of the canceled save is still being written. You choose the new file then."), true);
        return true;
    }

    m_step = Step::ChoosingFile;
    m_isCanceled = false;
    m_filePath.clear();
    m_pages.clear();
    m_writtenFilePath.clear();
    m_writtenPages.clear();
    openDialog(dialogParent);
    showTexts(tr("Save the scanned pages"), tr("Choose where the PDF is saved."), false);
    QMetaObject::invokeMethod(this, &PDFAppScanSave::onChooseFileQueued, Qt::QueuedConnection);
    return true;
}

void PDFAppScanSave::openDialog(QWidget* dialogParent)
{
    // Shown at once, the leave waits for it; the file dialog lies over it
    PDFAppCardDialog* dialog = new PDFAppCardDialog(PDFThemeIcons::Badge::Information, true, QString(), QString(), PDFAppScanSaveHelper::DIALOG_WIDTH, dialogParent ? dialogParent->window() : nullptr);
    dialog->setObjectName(QStringLiteral("scanSaveDialog"));
    dialog->setBadgeIconName(QStringLiteral("save-as"));
    m_dialog = dialog;
    m_progressBar = new QProgressBar(dialog);
    m_progressBar->setObjectName(QStringLiteral("scanSaveProgress"));
    m_progressBar->setRange(0, 100);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(4);
    dialog->addContent(m_progressBar);
    m_cancelButton = dialog->addActionButton(tr("Cancel"), false, true);
    m_cancelButton->setObjectName(QStringLiteral("scanSaveCancel"));
    connect(m_cancelButton.data(), &QPushButton::clicked, dialog, &QDialog::reject);
    m_anotherFileButton = dialog->addActionButton(tr("Choose Another File…"), true, false);
    m_anotherFileButton->setObjectName(QStringLiteral("scanSaveAnotherFile"));
    m_anotherFileButton->hide();
    PDFDeferredDeletion::connect(m_anotherFileButton.data(), &QPushButton::clicked, this, &PDFAppScanSave::onAnotherFileClicked);

    PDFDeferredDeletion::setOwner(dialog, this);
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppScanSave::onDialogAnswered))
    {
        answer->setDeleteDialog(true);
    }
}

void PDFAppScanSave::showTexts(const QString& title, const QString& text, bool isProgressShown)
{
    const bool isFailed = m_step == Step::Failed;
    m_dialog->setBadge(isFailed ? PDFThemeIcons::Badge::Critical : PDFThemeIcons::Badge::Information);
    m_dialog->setBadgeIconName(isFailed ? QString() : QStringLiteral("save-as"));
    m_dialog->setTitle(title);
    m_dialog->setText(text);
    m_progressBar->setVisible(isProgressShown);
    m_cancelButton->setText(isFailed ? tr("Keep Scanning") : tr("Cancel"));
    m_anotherFileButton->setVisible(isFailed);
}

void PDFAppScanSave::onChooseFileQueued()
{
    if (m_step == Step::ChoosingFile && !PDFDeferredDeletion::isRetired(this))
    {
        chooseFile();
    }
}

void PDFAppScanSave::chooseFile()
{
    const QString proposedPath = m_filePath.isEmpty() ? getProposedFilePath(m_folder) : m_filePath;
    if (!PDFAppFileDialogs::requestSaveFileName(m_dialog, proposedPath, this, &PDFAppScanSave::onFileChosen))
    {
        finish(Result::Canceled);
    }
}

void PDFAppScanSave::onFileChosen(const QString& filePath)
{
    if (m_step != Step::ChoosingFile || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (filePath.isEmpty() || !m_workspace || m_workspace->isShutDown())
    {
        finish(Result::Canceled);
        return;
    }

    // Only the file dialog lets a file be replaced: a name completed here, which is taken, is asked about by it again
    const bool hasExtension = filePath.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive);
    m_filePath = hasExtension ? filePath : filePath + QStringLiteral(".pdf");
    if (!hasExtension && QFileInfo::exists(m_filePath))
    {
        chooseFile();
        return;
    }
    if (isOpenInTab(m_filePath))
    {
        fail(tr("This file is open in a tab. Choose another name."));
        return;
    }

    // The tool is left with what is scanned now: the sheet in work is dropped as by Stop, nobody waits for the driver
    QPointer<PDFAppScanSave> guard(this);
    m_step = Step::Creating;
    m_workspace->stopScan();
    if (guard && !PDFDeferredDeletion::isRetired(this) && m_step == Step::Creating)
    {
        createDocument();
    }
}

bool PDFAppScanSave::isOpenInTab(const QString& filePath) const
{
    // The rule of the result dialog: the links are resolved only on this computer
    const PDFAppContext* context = m_workspace ? m_workspace->getContext() : nullptr;
    const PDFAppDocumentRegistry* registry = context ? context->getDocumentRegistry() : nullptr;
    if (!registry)
    {
        return false;
    }
    if (registry->findByCanonicalPath(filePath))
    {
        return true;
    }
    const QString canonicalPath = PDFAppToolPathRules::isDeviceOrNetworkPath(filePath) ? QString() : QFileInfo(filePath).canonicalFilePath();
    return registry->findByCanonicalPath(canonicalPath) != nullptr;
}

void PDFAppScanSave::createDocument()
{
    if (!m_workspace)
    {
        finish(Result::Canceled);
        return;
    }

    m_step = Step::Creating;
    m_pages = m_workspace->getPages();
    std::vector<PDFDocumentToolScan::Page> toolPages = m_workspace->createToolPages();
    m_progressBar->setValue(0);
    showTexts(tr("Saving the scanned pages…"), tr("The pages are written to %1. The tool closes then.").arg(PDFAppPlainText::isolate(QFileInfo(m_filePath).fileName())), true);

    // The tool of this run has its own copy of the pages, their files live as long as it does; no document is held
    closeRunner();
    m_runner = new PDFDocumentToolRunner(nullptr, std::make_shared<PDFDocumentToolScan>(std::move(toolPages)), this);
    PDFAppToolRunEnvironment environment;
    environment.temporaryFolder = m_workspace->getContext() ? m_workspace->getContext()->getToolTemporaryFolder() : QString();
    m_runner->setEnvironment(environment);
    connect(m_runner.data(), &PDFDocumentToolRunner::runProgress, this, &PDFAppScanSave::onRunProgress);
    connect(m_runner.data(), &PDFDocumentToolRunner::runFinished, this, &PDFAppScanSave::onRunFinished);
    const QVariantMap parameters = { { QString::fromLatin1(PDFDocumentToolScan::PARAMETER_DESTINATION), QString::fromLatin1(PDFDocumentToolScan::DESTINATION_NEW_DOCUMENT) } };
    m_runner->run(parameters);
}

void PDFAppScanSave::closeRunner()
{
    // Its own signal may be on the stack
    if (m_runner)
    {
        m_runner->disconnect(this);
        m_runner->shutDown();
        PDFDeferredDeletion::retireLater(m_runner);
        m_runner = nullptr;
    }
}

void PDFAppScanSave::onRunProgress(int percentage)
{
    if (m_progressBar)
    {
        m_progressBar->setValue(percentage);
    }
}

void PDFAppScanSave::onRunFinished(const PDFDocumentToolResult& result)
{
    if (m_step != Step::Creating)
    {
        return;
    }

    const QByteArray data = result.isSuccess() ? PDFAppScanSaveHelper::findDocumentData(result) : QByteArray();
    const QString error = result.message;
    closeRunner();
    if (data.isEmpty())
    {
        fail(error.isEmpty() ? tr("The PDF could not be created.") : error);
        return;
    }

    // The file dialog has asked before a file is replaced
    m_step = Step::Writing;
    m_writer->writeFile(data, m_filePath, QString(), true);
}

void PDFAppScanSave::onWritten(const PDFAppToolResultWriter::Result& result)
{
    if (m_step != Step::Writing)
    {
        return;
    }

    if (result.isWritten)
    {
        m_filePath = result.filePath;
        m_writtenFilePath = result.filePath;
        m_writtenPages = m_pages;
    }
    if (m_isWaitingForWrite && m_dialog)
    {
        // The new save begins; the file of the canceled one, when it is there, is the one offered
        m_isWaitingForWrite = false;
        m_isCanceled = false;
        m_step = Step::ChoosingFile;
        m_progressBar->setRange(0, 100);
        showTexts(tr("Save the scanned pages"), tr("Choose where the PDF is saved."), false);
        chooseFile();
        return;
    }
    if (!result.isWritten)
    {
        if (m_isCanceled)
        {
            finish(Result::Canceled);
            return;
        }
        fail(result.errorMessage);
        return;
    }

    // A sheet, which the scanner has finished after Stop, is a page of the tool: the file gets it too
    const bool isComplete = !m_workspace || m_workspace->getPages() == m_pages;
    if (!m_isCanceled && !isComplete)
    {
        createDocument();
        return;
    }
    finish(!m_isCanceled ? Result::Saved : (isComplete ? Result::WrittenAfterCancel : Result::PartlySaved));
}

void PDFAppScanSave::fail(const QString& reason)
{
    m_step = Step::Failed;
    if (!m_dialog)
    {
        finish(Result::Canceled);
        return;
    }
    const QString reasonText = reason.isEmpty() ? tr("The file cannot be written.") : reason;
    showTexts(tr("The pages were not saved"), tr("%1 The scanned pages are kept.").arg(reasonText), false);
}

void PDFAppScanSave::onAnotherFileClicked()
{
    if (m_step == Step::Failed)
    {
        m_step = Step::ChoosingFile;
        showTexts(tr("Save the scanned pages"), tr("Choose where the PDF is saved."), false);
        chooseFile();
    }
}

void PDFAppScanSave::onDialogAnswered(int code)
{
    // Only the user ends the dialog here (Cancel, Keep Scanning, Esc): finish closes it after the step is Idle
    Q_UNUSED(code);
    if (m_step == Step::Idle || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_dialog = nullptr;
    m_isWaitingForWrite = false;
    if (m_step == Step::Writing)
    {
        // The write is not interrupted, a half of a file is of no use: its end says whether the file is there
        m_isCanceled = true;
        return;
    }
    finish(Result::Canceled);
}

void PDFAppScanSave::finish(Result result)
{
    m_step = Step::Idle;
    closeRunner();
    if (result == Result::Canceled && !m_writtenPages.empty())
    {
        // Canceled or failed after an earlier write of this save: its file is there
        result = m_workspace && m_workspace->getPages() != m_writtenPages ? Result::PartlySaved : Result::WrittenAfterCancel;
    }

    // The end of the dialog runs the slots of its receivers (the leave only notes it, the answer is read later)
    QPointer<PDFAppScanSave> guard(this);
    if (PDFAppCardDialog* dialog = m_dialog.data())
    {
        m_dialog = nullptr;
        dialog->done(result == Result::Saved ? QDialog::Accepted : QDialog::Rejected);
    }
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT finished(result);
    }
}

}   // namespace pdf

#include "moc_pdfappscansave.cpp"
