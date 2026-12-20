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

#include "pdfappocrexport.h"
#include "pdfappocrworkspace.h"
#include "pdfapptab.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpathrules.h"
#include "pdfappleaveflow.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolgui.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrreviewedits.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QToolButton>

namespace pdf
{

PDFAppOcrExportCommands::ExternalOpener PDFAppOcrExportCommands::s_externalOpener;

// -------------------------------------------------------------------------
// PDFAppOcrExportCommands
// -------------------------------------------------------------------------

PDFAppOcrExportCommands::PDFAppOcrExportCommands(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QLatin1String(OBJECT_NAME));
}

PDFAppOcrExportCommands::~PDFAppOcrExportCommands()
{

}

PDFAppOcrExportCommands* PDFAppOcrExportCommands::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrExportCommands* commands = workspace->findChild<PDFAppOcrExportCommands*>(QLatin1String(OBJECT_NAME), Qt::FindDirectChildrenOnly);
    return commands ? commands : new PDFAppOcrExportCommands(workspace);
}

QString PDFAppOcrExportCommands::getRefusal(const PDFAppOcrWorkspace* workspace)
{
    PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!state || !state->getEnvironment())
    {
        return PDFAppOcrExportTexts::getNoResultToolTip();
    }

    // THE GATE (frame 103): the one rule of the core; then a result to export (frame 9)
    if (!PDFOCRReviewEdits(state).getCopyTextGuard().isDone())
    {
        return PDFAppOcrExportTexts::getNotPermittedToolTip();
    }
    if (!state->hasResults())
    {
        return PDFAppOcrExportTexts::getNoResultToolTip();
    }
    return QString();
}

PDFAppOcrExportDialog* PDFAppOcrExportCommands::openDialog(PDFOCRExportOptions::Format format, QWidget* parent)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return nullptr;
    }
    if (m_dialog)
    {
        return m_dialog.data();
    }
    if (!getRefusal(workspace).isEmpty())
    {
        return nullptr;
    }

    // Parented to the window, the dialog belongs to the commands: the end of the tool closes it (and its export)
    PDFAppOcrExportDialog* dialog = new PDFAppOcrExportDialog(workspace, format, parent ? parent->window() : nullptr);
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;

    // The dialog is a retirable (its job): its answer retires it (onDialogAnswered), never a deleteLater of the answer
    // (WIRE, found by the lifetime scenario ocroutputs)
    PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrExportCommands::onDialogAnswered);
    return dialog;
}

void PDFAppOcrExportCommands::connectAction(QAction* action)
{
    // The action belongs to the menu, which is outside of the subtree of the commands: a foreign sender
    if (action)
    {
        PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrExportCommands::onActionTriggered);
    }
}

void PDFAppOcrExportCommands::onActionTriggered()
{
    const QAction* action = qobject_cast<const QAction*>(sender());
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Qt reads the menu after QAction::triggered: the dialog opens from the event loop, over the window of the menu
    bool isNumber = false;
    const int format = action->property(FORMAT_PROPERTY).toInt(&isNumber);
    if (!isNumber || format < int(PDFOCRExportOptions::Format::Text) || format > int(PDFOCRExportOptions::Format::Tsv))
    {
        return;
    }

    const QWidget* menu = qobject_cast<const QWidget*>(action->parent());
    m_pendingParent = menu && menu->parentWidget() ? menu->parentWidget()->window() : nullptr;
    m_pendingFormat = format;
    if (!m_isQueued)
    {
        m_isQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrExportCommands::onQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrExportCommands::onQueued()
{
    m_isQueued = false;
    const int format = m_pendingFormat;
    m_pendingFormat = -1;
    if (format < 0 || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call
    openDialog(PDFOCRExportOptions::Format(format), m_pendingParent.data());
}

void PDFAppOcrExportCommands::onDialogAnswered(int code)
{
    // The dialog is retired after its answer (it is still alive here; the answer runs inside of its finished: from the
    // event loop)
    PDFAppOcrExportDialog* dialog = m_dialog.data();
    m_dialog = nullptr;
    QWidget* dialogParent = dialog ? dialog->parentWidget() : nullptr;
    if (dialog && code == QDialog::Accepted)
    {
        m_doneReport = dialog->getReport();
    }
    if (dialog)
    {
        PDFDeferredDeletion::retireLater(dialog);
    }
    if (code != QDialog::Accepted || !dialog || PDFDeferredDeletion::isRetired(this) || m_doneDialog)
    {
        return;
    }

    // Frame 102 over the window of the export dialog
    PDFAppOcrExportDoneDialog* doneDialog = new PDFAppOcrExportDoneDialog(m_doneReport, dialogParent);
    PDFDeferredDeletion::setOwner(doneDialog, this);
    m_doneDialog = doneDialog;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(doneDialog, this, &PDFAppOcrExportCommands::onDoneAnswered))
    {
        answer->setDeleteDialog(true);
    }
}

void PDFAppOcrExportCommands::onDoneAnswered(int code)
{
    m_doneDialog = nullptr;
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call: code of the application (the navigator of the tab, the system)
    switch (code)
    {
        case PDFAppOcrExportDoneDialog::SHOW_IN_FOLDER:
            showInFolder(m_doneReport);
            break;

        case PDFAppOcrExportDoneDialog::OPEN_FILE:
        {
            // R12b-14, R12c-12: a file that is not opened is said with its true reason (the last call)
            QString reason;
            if (!openFile(m_doneReport, &reason) && !reason.isEmpty())
            {
                if (PDFAppToolHost* host = getHost())
                {
                    host->showTransientMessage(reason);
                }
            }
            break;
        }

        default:
            break;
    }
}

PDFAppToolHost* PDFAppOcrExportCommands::getHost() const
{
    // The workspace is a child of the GUI of its tool; a workspace without a tool has no host
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFDocumentToolGUI* gui = workspace ? qobject_cast<const PDFDocumentToolGUI*>(workspace->parent()) : nullptr;
    return gui ? gui->getHost() : nullptr;
}

bool PDFAppOcrExportCommands::showInFolder(const PDFOCRExportReport& report)
{
    if (report.files.isEmpty() || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    // The folder of the files the export has just written; a path of another computer is never touched
    const QFileInfo fileInfo(report.files.front());
    const QString folder = fileInfo.absolutePath();
    if (!fileInfo.isAbsolute() || PDFAppToolPathRules::isDeviceOrNetworkPath(folder))
    {
        return false;
    }

    const QUrl url = QUrl::fromLocalFile(folder);
    if (s_externalOpener)
    {
        return s_externalOpener(url);
    }

    // The navigator of the tab checks the address (an existing local folder only): the pattern of Show in Folder
    PDFAppToolHost* host = getHost();
    PDFAppTab* tab = host ? host->getTab() : nullptr;
    if (!tab)
    {
        return false;
    }
    Q_EMIT tab->externalUrlRequested(url);
    return true;
}

bool PDFAppOcrExportCommands::openFile(const PDFOCRExportReport& report, QString* reason)
{
    // R12c-12: every refusal has its true reason (\p reason; none when the export wrote not exactly one file - the
    // button is disabled with its reason then)
    QString refusal;
    const bool isOpened = openFileOf(report, &refusal);
    if (reason)
    {
        *reason = refusal;
    }
    return isOpened;
}

bool PDFAppOcrExportCommands::openFileOf(const PDFOCRExportReport& report, QString* reason)
{
    // Only the one file the export has just written, when it is a local file that exists
    if (report.files.size() != 1 || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    const QString filePath = report.files.front();
    const QFileInfo fileInfo(filePath);
    if (!fileInfo.isAbsolute() || PDFAppToolPathRules::isDeviceOrNetworkPath(filePath))
    {
        *reason = getNotLocalText(filePath);
        return false;
    }
    if (!fileInfo.isFile())
    {
        *reason = getFileGoneText(filePath);
        return false;
    }

    // R12b-14: only a file with the suffix of its format - the program of the system for a recognized text, never
    // a script under a name the user typed
    const QString suffix = PDFOCRExportJob::getFileSuffix(report.format);
    if (fileInfo.suffix().compare(suffix, Qt::CaseInsensitive) != 0)
    {
        *reason = getOtherFormatText(filePath, suffix);
        return false;
    }

    const QUrl url = QUrl::fromLocalFile(fileInfo.absoluteFilePath());

    // The program of the system for the type of the file (the pattern of the report of Report: the file just written)
    const bool isOpened = s_externalOpener ? s_externalOpener(url) : QDesktopServices::openUrl(url);
    if (!isOpened)
    {
        *reason = getNoProgramText(suffix, fileInfo.absolutePath());
    }
    return isOpened;
}

QString PDFAppOcrExportCommands::getNoProgramText(const QString& suffix, const QString& folder)
{
    return tr("No program opens .%1 files. The file is in the folder %2.").arg(suffix, QDir::toNativeSeparators(folder));
}

QString PDFAppOcrExportCommands::getFileGoneText(const QString& fileName)
{
    return tr("The exported file %1 is no longer there.").arg(QDir::toNativeSeparators(fileName));
}

QString PDFAppOcrExportCommands::getOtherFormatText(const QString& fileName, const QString& suffix)
{
    return tr("The file %1 is not a .%2 file of this export, so it is not opened.").arg(QDir::toNativeSeparators(fileName), suffix);
}

QString PDFAppOcrExportCommands::getNotLocalText(const QString& fileName)
{
    return tr("The exported file %1 is not on this computer, so it is not opened.").arg(QDir::toNativeSeparators(fileName));
}

void PDFAppOcrExportCommands::setExternalOpener(ExternalOpener opener)
{
    s_externalOpener = std::move(opener);
}

// -------------------------------------------------------------------------
// PDFAppOcrExportMenu
// -------------------------------------------------------------------------

int PDFAppOcrExportMenu::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    Q_UNUSED(target);

    PDFAppOcrExportCommands* commands = PDFAppOcrExportCommands::get(workspace);
    if (!menu || !commands)
    {
        return 0;
    }

    // Frame 95: the title is the text of the item, the second line its tooltip and status tip
    menu->setToolTipsVisible(true);
    const QString refusal = PDFAppOcrExportCommands::getRefusal(workspace);
    int count = 0;
    for (const PDFOCRExportOptions::Format format : PDFAppOcrExportTexts::getFormats())
    {
        QAction* action = menu->addAction(PDFThemeIcons::getIcon(PDFAppOcrExportTexts::getIconName(format)), PDFAppOcrExportTexts::getMenuTitle(format));
        action->setObjectName(QStringLiteral("ocrExport-") + PDFAppOcrExportTexts::getIconName(format));
        action->setProperty(PDFAppOcrExportCommands::FORMAT_PROPERTY, int(format));
        const QString description = refusal.isEmpty() ? PDFAppOcrExportTexts::getMenuDescription(format) : refusal;
        action->setToolTip(description);
        action->setStatusTip(description);
        action->setEnabled(refusal.isEmpty());
        commands->connectAction(action);
        ++count;
    }
    return count;
}

// -------------------------------------------------------------------------
// PDFAppOcrExportButtonState
// -------------------------------------------------------------------------

PDFAppOcrExportButtonState::PDFAppOcrExportButtonState(PDFAppOcrWorkspace* workspace, QToolButton* button) :
    BaseClass(button),
    m_workspace(workspace),
    m_button(button),
    m_text(button ? button->text() : QString())
{
    setObjectName(QStringLiteral("ocrExportButtonState"));

    // The workspace and its state are outside of the subtree of the button. The gate changes with a revision (the
    // permissions of the tab), the results with the phase (Setup / Result) and with many pages at once.
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrExportButtonState::onChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrExportButtonState::onChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrExportButtonState::onChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrExportButtonState::onChanged);
        }
    }
    update();
}

PDFAppOcrExportButtonState::~PDFAppOcrExportButtonState()
{

}

void PDFAppOcrExportButtonState::update()
{
    if (!m_button)
    {
        return;
    }

    // Constant: the gate and hasResults
    const QString refusal = PDFAppOcrExportCommands::getRefusal(m_workspace.data());
    m_button->setEnabled(refusal.isEmpty());
    m_button->setToolTip(refusal.isEmpty() ? m_text : refusal);
    m_button->setAccessibleDescription(refusal);
}

void PDFAppOcrExportButtonState::onChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        update();
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrExportToolbar, PDFAppOcrExportPart
// -------------------------------------------------------------------------

void PDFAppOcrExportToolbar::attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const
{
    Q_UNUSED(gui);

    // A child of the button (a part of the toolbar: closed with it)
    if (button)
    {
        new PDFAppOcrExportButtonState(workspace, button);
    }
}

void PDFAppOcrExportPart::registerPart()
{
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::Export, std::make_shared<PDFAppOcrExportMenu>());
    PDFAppOcrContributions::addToolbar(std::make_shared<PDFAppOcrExportToolbar>());
}

}   // namespace pdf

#include "moc_pdfappocrexport.cpp"
