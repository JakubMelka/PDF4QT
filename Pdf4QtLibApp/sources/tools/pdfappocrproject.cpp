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

#include "pdfappocrproject.h"
#include "pdfappdocument.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappleaveflow.h"
#include "pdfapplocale.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrresultcard.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfcomponentpanels.h"
#include "pdfdeferreddeletion.h"
#include "pdffluentwidgets.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrproject.h"
#include "pdfocrprojectrules.h"
#include "pdfocrsession.h"
#include "pdfthemeiconengine.h"
#include "pdfwidgetstyleproperties.h"

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QMenu>
#include <QStringList>
#include <QVBoxLayout>

#include <utility>

namespace pdf
{

/// Helpers of the project part
class PDFAppOcrProjectHelper
{
public:
    PDFAppOcrProjectHelper() = delete;

    /// The property of a document with the project, which waits for the tool (requestFile)
    static constexpr const char* REQUESTED_FILE_PROPERTY = "pdfOcrRequestedProject";

    /// An item of frame 104: the two lines of the frame are its text and its tooltip; a disabled item has the
    /// reason as its tooltip and status tip, never grayed silently
    static QAction* addItem(QMenu* menu, const QString& iconName, const QString& text, const QString& description, const PDFOCRPartOutcome& guard, const QString& objectName)
    {
        QAction* action = menu->addAction(PDFThemeIcons::getIcon(iconName), text);
        action->setObjectName(objectName);
        action->setEnabled(guard.isDone());
        const QString tip = guard.isDone() ? description : guard.reason;
        action->setToolTip(tip);
        action->setStatusTip(tip);
        return action;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrProjectMismatchDialog
// -------------------------------------------------------------------------

PDFAppOcrProjectMismatchDialog::PDFAppOcrProjectMismatchDialog(const PDFOCRProjectMatch& match, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Warning, true, getTitle(), getSubtitle(match), WIDTH, parent)
{
    setObjectName(QStringLiteral("ocrProjectMismatchDialog"));

    // The facts: bg/subtle, radius 10, paddings 4 / 12, rows of PDFKeyValueList (as the other dialogs of facts)
    QFrame* facts = new QFrame(this);
    facts->setObjectName(QStringLiteral("ocrProjectMismatchFacts"));
    PDFWidgetStyleProperties::set(facts, PDFWidgetStyleProperties::NOTE);
    QVBoxLayout* factsLayout = new QVBoxLayout(facts);
    factsLayout->setContentsMargins(12, 4, 12, 4);
    factsLayout->setSpacing(0);
    m_facts = new PDFKeyValueList(facts);
    m_facts->setObjectName(QStringLiteral("ocrProjectMismatchFactsList"));
    for (const auto& [key, value] : getFactRows(match))
    {
        m_facts->addRow(key, value);
    }
    factsLayout->addWidget(m_facts);
    addContent(facts);

    PDFLabel* note = new PDFLabel(getNoteText(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, this);
    note->setObjectName(QStringLiteral("ocrProjectMismatchNote"));
    note->setWordWrap(true);
    addContent(note);

    // Frame 107: Cancel at the leading edge; "Load All for Review/Export" Secondary, "Load Matching Pages Only" Primary
    m_cancelButton = addActionButton(tr("Cancel"), false, true);
    m_cancelButton->setObjectName(QStringLiteral("ocrProjectMismatchCancel"));
    m_loadAllButton = addActionButton(tr("Load All for Review/Export"), false, false);
    m_loadAllButton->setObjectName(QStringLiteral("ocrProjectMismatchLoadAll"));
    m_loadAllButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("review")));
    m_loadMatchingButton = addActionButton(tr("Load Matching Pages Only"), true, false);
    m_loadMatchingButton->setObjectName(QStringLiteral("ocrProjectMismatchLoadMatching"));
    m_loadMatchingButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("check")));

    // No page matches: the choice is disabled with the reason, never grayed silently
    if (match.matchingPages.empty())
    {
        m_loadMatchingButton->setEnabled(false);
        m_loadMatchingButton->setToolTip(getNoMatchingPagesText());
        m_loadMatchingButton->setAccessibleDescription(getNoMatchingPagesText());
    }

    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrProjectMismatchDialog::reject);
    connect(m_loadAllButton.data(), &QPushButton::clicked, this, &PDFAppOcrProjectMismatchDialog::onLoadAllClicked);
    connect(m_loadMatchingButton.data(), &QPushButton::clicked, this, &PDFAppOcrProjectMismatchDialog::onLoadMatchingClicked);
}

PDFAppOcrProjectMismatchDialog::~PDFAppOcrProjectMismatchDialog()
{

}

QString PDFAppOcrProjectMismatchDialog::getTitle()
{
    return tr("The project does not fully match the opened document");
}

QString PDFAppOcrProjectMismatchDialog::getSubtitle(const PDFOCRProjectMatch& match)
{
    // The name of the opened file only (never a path of the file)
    const QString fileName = QFileInfo(match.fileName).fileName();
    if (!match.savedTime.isValid())
    {
        return fileName;
    }
    return tr("%1 · saved %2").arg(fileName, PDFAppLocale::formatDateTime(match.savedTime.toLocalTime()));
}

QString PDFAppOcrProjectMismatchDialog::getNoteText()
{
    return tr("Pages with different content can be loaded for review and export only; they cannot be written into this PDF.");
}

std::vector<std::pair<QString, QString>> PDFAppOcrProjectMismatchDialog::getFactRows(const PDFOCRProjectMatch& match)
{
    // The page lists by the formatter of the tool (at most PDFAppOcrCardTexts::PAGE_LIST_PARTS parts)
    std::vector<std::pair<QString, QString>> rows;
    rows.emplace_back(tr("Matching pages"), PDFAppLocale::formatNumber(qint64(match.matchingPages.size())));
    if (!match.changedPages.empty())
    {
        rows.emplace_back(tr("Different content"), PDFAppOcrCardTexts::formatPages(match.changedPages));
    }
    if (!match.missingPages.empty())
    {
        rows.emplace_back(tr("Not in the document"), PDFAppOcrCardTexts::formatPages(match.missingPages));
    }

    // R12c-8 (no frame): the results of removed pages by the labels their pages had (never an index of the file),
    // at most PDFOCRProjectMatch::MaximumParkedPageLabels of them, the rest counted
    if (!match.parkedPages.empty())
    {
        QStringList labels;
        for (const QString& label : match.parkedPageLabels)
        {
            labels << (label.isEmpty() ? tr("a page without a label") : label);
        }
        const int rest = int(match.parkedPages.size()) - int(labels.size());
        if (rest > 0)
        {
            labels << tr("%Ln more", nullptr, rest);
        }
        rows.emplace_back(tr("Results of removed pages: %Ln", nullptr, int(match.parkedPages.size())), labels.join(QStringLiteral(", ")));
    }
    return rows;
}

QString PDFAppOcrProjectMismatchDialog::getNoMatchingPagesText()
{
    return tr("No page of the project matches the opened document");
}

void PDFAppOcrProjectMismatchDialog::onLoadAllClicked()
{
    done(LoadAll);
}

void PDFAppOcrProjectMismatchDialog::onLoadMatchingClicked()
{
    done(LoadMatching);
}

// -------------------------------------------------------------------------
// PDFAppOcrProjectPart
// -------------------------------------------------------------------------

PDFAppOcrProjectPart::PDFAppOcrProjectPart(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QLatin1String(OBJECT_NAME));

    // The job is a child (a plain connection); the state is outside of the subtree. The job connects to the
    // new revision before the part: a running request ends first, then an open question closes.
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    m_job = new PDFOCRProjectJob(state, this);
    connect(m_job, &PDFOCRProjectJob::saved, this, &PDFAppOcrProjectPart::onJobSaved);
    connect(m_job, &PDFOCRProjectJob::opened, this, &PDFAppOcrProjectPart::onJobOpened);
    if (state)
    {
        PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrProjectPart::onRevisionChanged);
    }
}

PDFAppOcrProjectPart::~PDFAppOcrProjectPart()
{
    // Nothing of the workspace is touched: the state may be gone already
}

PDFAppOcrProjectPart* PDFAppOcrProjectPart::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrProjectPart* part = workspace->findChild<PDFAppOcrProjectPart*>(QLatin1String(OBJECT_NAME), Qt::FindDirectChildrenOnly);
    return part ? part : new PDFAppOcrProjectPart(workspace);
}

void PDFAppOcrProjectPart::registerPart()
{
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::Project, std::make_shared<PDFAppOcrProjectMenuItems>());
    PDFAppOcrContributions::addTool(std::make_shared<PDFAppOcrProjectTool>());
}

void PDFAppOcrProjectPart::setDialogParent(QWidget* widget)
{
    m_dialogParent = widget;
}

PDFOCRDocumentState* PDFAppOcrProjectPart::getState() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    return workspace && !workspace->isShutDown() && !PDFDeferredDeletion::isRetired(this) ? workspace->getState() : nullptr;
}

QWidget* PDFAppOcrProjectPart::getDialogParent() const
{
    if (m_dialogParent)
    {
        return m_dialogParent->window();
    }
    return m_menuWindow.data();
}

PDFOCRPartOutcome PDFAppOcrProjectPart::getSaveGuard() const
{
    PDFOCRDocumentState* state = getState();
    PDFOCRPartOutcome guard = PDFOCRProjectRules::getSaveGuard(state);
    if (guard.isDone() && (isBusy() || m_job->isRunning() || m_workspace->isApplyPrepared() || m_workspace->isRemovalRequested()))
    {
        // J-2: a save of the part that runs (its question, its file dialog, its write) is named as the reason
        const bool isSaving = m_step == Step::AskEncrypted || m_step == Step::ChooseSaveFile || m_step == Step::Saving;
        guard = PDFOCRPartOutcome::refused(isSaving ? getSavingBusyText() : PDFOCRProjectRules::getBusyText());
    }
    return guard;
}

QString PDFAppOcrProjectPart::getSavingBusyText()
{
    return tr("Not available while the OCR project is being saved");
}

PDFOCRPartOutcome PDFAppOcrProjectPart::getOpenGuard() const
{
    PDFOCRDocumentState* state = getState();
    PDFOCRPartOutcome guard = PDFOCRProjectRules::getOpenGuard(state);
    if (guard.isDone() && (isBusy() || m_job->isRunning() || m_workspace->isApplyPrepared() || m_workspace->isRemovalRequested()))
    {
        guard = PDFOCRPartOutcome::refused(PDFOCRProjectRules::getBusyText());
    }
    return guard;
}

PDFOCRPartOutcome PDFAppOcrProjectPart::getLeaveSaveGuard(PDFAppOcrWorkspace* workspace)
{
    PDFAppOcrProjectPart* part = get(workspace);
    return part ? part->getSaveGuard() : PDFOCRProjectRules::getSaveGuard(nullptr);
}

PDFOCRPartOutcome PDFAppOcrProjectPart::askSave()
{
    const PDFOCRPartOutcome guard = getSaveGuard();
    if (!guard.isDone())
    {
        showRefusal(guard);
        return guard;
    }

    beginSave(SavePurpose::Plain);
    return PDFOCRPartOutcome::done();
}

PDFOCRPartOutcome PDFAppOcrProjectPart::askOpen()
{
    return startOpen(QString());
}

void PDFAppOcrProjectPart::openFile(const QString& fileName)
{
    if (!PDFDeferredDeletion::isRetired(this) && !fileName.isEmpty())
    {
        m_queuedFileName = fileName;
        QMetaObject::invokeMethod(this, &PDFAppOcrProjectPart::onOpenFileQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrProjectPart::requestFile(PDFAppDocument* document, const QWidget* tab, const QString& fileName)
{
    PDFAppOcrProjectPart* part = tab ? tab->findChild<PDFAppOcrProjectPart*>(QString::fromLatin1(OBJECT_NAME)) : nullptr;
    if (part && part->getState() && !PDFDeferredDeletion::isRetired(part))
    {
        part->openFile(fileName);
    }
    else if (document)
    {
        document->setProperty(PDFAppOcrProjectHelper::REQUESTED_FILE_PROPERTY, fileName);
    }
}

QString PDFAppOcrProjectPart::takeRequestedFile(PDFAppDocument* document)
{
    const QString fileName = document ? document->property(PDFAppOcrProjectHelper::REQUESTED_FILE_PROPERTY).toString() : QString();
    if (!fileName.isEmpty())
    {
        document->setProperty(PDFAppOcrProjectHelper::REQUESTED_FILE_PROPERTY, QVariant());
    }
    return fileName;
}

PDFOCRPartOutcome PDFAppOcrProjectPart::startOpen(const QString& fileName)
{
    const PDFOCRPartOutcome guard = getOpenGuard();
    if (!guard.isDone())
    {
        showRefusal(guard);
        return guard;
    }

    m_requestedFileName = fileName;

    // Frame 106: the work, which the project would replace, is asked about first (the one rule)
    PDFOCRDocumentState* state = getState();
    if (!state->hasUnsavedWork())
    {
        chooseOpenFile();
        return PDFOCRPartOutcome::done();
    }

    askUnsaved(Step::AskUnsaved, &PDFAppOcrProjectPart::onUnsavedAnswered);
    return PDFOCRPartOutcome::done();
}

void PDFAppOcrProjectPart::askUnsaved(Step step, void (PDFAppOcrProjectPart::*slot)(PDFAppDocumentChoice))
{
    PDFOCRDocumentState* state = getState();
    m_step = step;
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, getUnsavedTitle(), getUnsavedText(), 540, getDialogParent());
    dialog->setObjectName(QStringLiteral("ocrProjectUnsavedQuestion"));
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, false, true, QStringLiteral("ocrProjectUnsavedCancel"));
    QPushButton* discard = dialog->addChoice(tr("Discard and Open"), PDFAppDocumentChoice::Discard, false, false, QStringLiteral("ocrProjectUnsavedDiscard"));
    discard->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    QPushButton* save = dialog->addChoice(tr("Save Project…"), PDFAppDocumentChoice::Save, true, false, QStringLiteral("ocrProjectUnsavedSave"));
    save->setIcon(PDFThemeIcons::getIcon(QStringLiteral("save")));

    // A save the gate refuses (the permission) is disabled with its reason, never grayed silently
    const PDFOCRPartOutcome saveGuard = PDFOCRProjectRules::getSaveGuard(state);
    if (!saveGuard.isDone())
    {
        save->setEnabled(false);
        save->setToolTip(saveGuard.reason);
        save->setAccessibleDescription(saveGuard.reason);
    }
    askChoice(dialog, slot);
}

PDFOCRPartOutcome PDFAppOcrProjectPart::startLeaveSave(QWidget* dialogParent)
{
    const PDFOCRPartOutcome guard = getSaveGuard();
    if (!guard.isDone())
    {
        return guard;
    }
    if (dialogParent)
    {
        m_dialogParent = dialogParent;
    }

    // The "saving" dialog is shown at once (the shell waits for it: askIncompleteClose); the save runs on top of it
    // from the event loop. Its Cancel and Esc cancel the save.
    PDFAppCardDialog* dialog = new PDFAppCardDialog(PDFThemeIcons::Badge::Information, true, getSavingTitle(), getSavingChooseText(), 520, getDialogParent());
    dialog->setObjectName(QStringLiteral("ocrProjectSavingDialog"));
    QPushButton* cancel = dialog->addActionButton(tr("Cancel"), true, false);
    cancel->setObjectName(QStringLiteral("ocrProjectSavingCancel"));
    connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    PDFDeferredDeletion::setOwner(dialog, this);
    m_leaveDialog = dialog;
    m_savePurpose = SavePurpose::Leave;
    m_step = Step::ChooseSaveFile;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrProjectPart::onLeaveDialogAnswered))
    {
        answer->setDeleteDialog(true);
    }
    QMetaObject::invokeMethod(this, &PDFAppOcrProjectPart::onLeaveStartQueued, Qt::QueuedConnection);
    return PDFOCRPartOutcome::done();
}

void PDFAppOcrProjectPart::onLeaveStartQueued()
{
    if (!PDFDeferredDeletion::isRetired(this) && m_savePurpose == SavePurpose::Leave && m_leaveDialog && m_step == Step::ChooseSaveFile)
    {
        beginSave(SavePurpose::Leave);
    }
}

void PDFAppOcrProjectPart::beginSave(SavePurpose purpose)
{
    m_savePurpose = purpose;
    PDFOCRDocumentState* state = getState();
    if (!state)
    {
        finishSave(LeaveSaveResult::Canceled, QString());
        return;
    }

    // Frame 109: the project keeps the recognized text unencrypted - asked before the file dialog
    if (!state->getFacts().isEncrypted)
    {
        chooseSaveFile(getProposedFileName(m_job->getProjectFileName(), state->getFacts().fileName));
        return;
    }

    m_step = Step::AskEncrypted;
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, getEncryptedTitle(), getEncryptedText(), 520, getDialogParent());
    dialog->setObjectName(QStringLiteral("ocrProjectEncryptedQuestion"));
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, false, true, QStringLiteral("ocrProjectEncryptedCancel"));
    QPushButton* save = dialog->addChoice(tr("Save Project…"), PDFAppDocumentChoice::Save, true, false, QStringLiteral("ocrProjectEncryptedSave"));
    save->setIcon(PDFThemeIcons::getIcon(QStringLiteral("save")));
    askChoice(dialog, &PDFAppOcrProjectPart::onEncryptedAnswered);
}

void PDFAppOcrProjectPart::chooseSaveFile(const QString& proposedFileName)
{
    m_step = Step::ChooseSaveFile;
    if (!PDFAppPanelFileDialogs::requestSaveFileName(getDialogParent(), tr("Save OCR Project"), proposedFileName, PDFOCRProjectJob::getSaveFileFilter(), this, &PDFAppOcrProjectPart::onSaveFileChosen))
    {
        finishSave(LeaveSaveResult::Canceled, QString());
    }
}

void PDFAppOcrProjectPart::chooseOpenFile()
{
    PDFOCRDocumentState* state = getState();
    const QString projectFileName = m_job->getProjectFileName();
    const QString folder = QFileInfo(projectFileName.isEmpty() && state ? state->getFacts().fileName : projectFileName).path();
    m_step = Step::ChooseOpenFile;

    // R12a-2: the work as it is now was asked about (or needed no question); a change of it before the load
    // asks again
    m_openChangeCount = state ? state->getRecordChangeCount() : 0;
    if (!m_requestedFileName.isEmpty())
    {
        // The file is known already (the last call)
        onOpenFileChosen(std::exchange(m_requestedFileName, QString()));
        return;
    }
    if (!PDFAppPanelFileDialogs::requestOpenFileName(getDialogParent(), tr("Open OCR Project"), folder, PDFOCRProjectJob::getOpenFileFilter(), this, &PDFAppOcrProjectPart::onOpenFileChosen))
    {
        endFlow();
    }
}

void PDFAppOcrProjectPart::onSaveFileChosen(const QString& fileName)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (m_step != Step::ChooseSaveFile)
    {
        // R12b-9: the answer of a file dialog a new revision left waiting
        if (m_droppedFileStep == Step::ChooseSaveFile)
        {
            m_droppedFileStep = Step::None;
            if (!fileName.isEmpty())
            {
                showRefusal(PDFOCRPartOutcome::refused(getFileNotUsedText()));
            }
        }
        return;
    }
    m_droppedFileStep = Step::None;
    if (fileName.isEmpty() || !getState())
    {
        finishSave(LeaveSaveResult::Canceled, QString());
        return;
    }

    // A name without the extension gets it; only the file dialog replaces an existing file, so a file of the
    // extended name is asked by the dialog again
    const QString target = PDFOCRProjectJob::getFileNameWithExtension(fileName);
    if (target != fileName && QFileInfo::exists(target))
    {
        chooseSaveFile(target);
        return;
    }

    const PDFOCRPartOutcome outcome = m_job->save(target);
    if (!outcome.isDone())
    {
        finishSave(LeaveSaveResult::Failed, outcome.reason);
        return;
    }

    m_step = Step::Saving;
    if (m_leaveDialog)
    {
        m_leaveDialog->setText(getSavingWriteText(target));
    }

    // R12b-15: the status while the job writes (the last call)
    setStatusText(getSavingStatus());
}

void PDFAppOcrProjectPart::onOpenFileChosen(const QString& fileName)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (m_step != Step::ChooseOpenFile)
    {
        // R12b-9: the answer of a file dialog a new revision left waiting
        if (m_droppedFileStep == Step::ChooseOpenFile)
        {
            m_droppedFileStep = Step::None;
            if (!fileName.isEmpty())
            {
                showRefusal(PDFOCRPartOutcome::refused(getFileNotUsedText()));
            }
        }
        return;
    }
    m_droppedFileStep = Step::None;
    if (fileName.isEmpty() || !getState())
    {
        endFlow();
        return;
    }

    const PDFOCRPartOutcome outcome = m_job->open(fileName);
    if (!outcome.isDone())
    {
        endFlow();
        showRefusal(outcome);
        return;
    }
    m_step = Step::Opening;

    // R12b-15: the status while the job reads (the last call)
    setStatusText(getOpeningStatus());
}

void PDFAppOcrProjectPart::onJobSaved(const PDFOCRPartOutcome& outcome)
{
    if (m_step != Step::Saving || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // R12b-15: the status of the write is replaced by the end (frame 104, the failure) or cleared (a cancel)
    switch (outcome.status)
    {
        case PDFOCRPartStatus::Done:
        {
            QPointer<PDFAppOcrProjectPart> guard(this);
            setStatusText(getSavedStatus(m_job->getSaveReport()));
            if (guard)
            {
                finishSave(LeaveSaveResult::Saved, QString());
            }
            break;
        }

        case PDFOCRPartStatus::Canceled:
        {
            QPointer<PDFAppOcrProjectPart> guard(this);
            clearBusyStatus();
            if (guard)
            {
                finishSave(LeaveSaveResult::Canceled, QString());
            }
            break;
        }

        default:
            finishSave(LeaveSaveResult::Failed, outcome.reason);
            break;
    }
}

void PDFAppOcrProjectPart::finishSave(LeaveSaveResult result, const QString& failureReason)
{
    const SavePurpose purpose = m_savePurpose;
    endFlow();

    // "Save Project…" of frame 106: the open goes on after a written project only
    if (purpose == SavePurpose::BeforeOpen && result == LeaveSaveResult::Saved && getOpenGuard().isDone())
    {
        chooseOpenFile();
        return;
    }

    // "Save Project…" of frame 106 asked again before the load (R12a-2): the load goes on after a written project;
    // otherwise the opened project is dropped and the work stays
    if (purpose == SavePurpose::BeforeLoad)
    {
        // R12c-6: saved INTO the file that is being opened - the file now holds the work as it is, so the parse of the
        // file before the save is not loaded over it (the save has marked the work saved); one sentence tells it
        if (result == LeaveSaveResult::Saved && m_job->hasMatch() && QFileInfo(m_job->getSaveReport().fileName) == QFileInfo(m_job->getMatch().fileName))
        {
            m_job->cancel();
            setStatusText(QStringLiteral("%1 · %2").arg(getSavedStatus(m_job->getSaveReport()), getSavedIntoOpenedFileText()));
            return;
        }
        if (result == LeaveSaveResult::Saved && getOpenGuard().isDone() && m_job->hasMatch())
        {
            if (PDFOCRDocumentState* state = getState())
            {
                m_openChangeCount = state->getRecordChangeCount();
            }
            load(m_pendingLoadChoice);
            return;
        }
        m_job->cancel();
    }

    // The "saving" dialog of the leave closes first (accepted = the tool may close), then the failure is shown
    QPointer<PDFAppOcrProjectPart> guard(this);
    if (purpose == SavePurpose::Leave)
    {
        if (PDFAppCardDialog* dialog = m_leaveDialog.data())
        {
            m_leaveDialog = nullptr;
            m_isClosingLeaveDialog = true;
            dialog->done(result == LeaveSaveResult::Saved ? QDialog::Accepted : QDialog::Rejected);
            if (!guard)
            {
                return;
            }
            m_isClosingLeaveDialog = false;
        }
    }
    if (result == LeaveSaveResult::Failed)
    {
        showFailure(getSaveFailedTitle(), failureReason);
        if (!guard)
        {
            return;
        }
    }
    if (purpose == SavePurpose::Leave)
    {
        Q_EMIT leaveSaveFinished(result);
    }
}

void PDFAppOcrProjectPart::onLeaveDialogAnswered(int code)
{
    Q_UNUSED(code);
    if (m_isClosingLeaveDialog || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The user closed the "saving" dialog (Cancel, Esc): the save is canceled. A running write is canceled by the
    // job (its report comes back as Canceled).
    m_leaveDialog = nullptr;
    if (m_savePurpose != SavePurpose::Leave)
    {
        return;
    }
    if (m_step == Step::Saving)
    {
        m_job->cancel();
        return;
    }
    finishSave(LeaveSaveResult::Canceled, QString());
}

void PDFAppOcrProjectPart::onJobOpened()
{
    if (m_step != Step::Opening || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // R12b-15: the status of the read is replaced by the end (frame 108, the failure) or cleared. After the end of the
    // workspace no question goes on.
    const PDFOCRProjectMatch match = m_job->getMatch();
    if (!getState() || match.outcome.status == PDFOCRPartStatus::Canceled || (match.outcome.isDone() && !m_job->hasMatch()))
    {
        // R12c-7: an open a new revision has ended is told (the job cancels it by its revision rule)
        PDFOCRDocumentState* state = getState();
        const bool isEndedByRevision = state && match.outcome.status == PDFOCRPartStatus::Canceled && !state->isCurrentRevision(match.revision);
        endFlow();
        QPointer<PDFAppOcrProjectPart> guard(this);
        clearBusyStatus();
        if (guard && isEndedByRevision)
        {
            showRefusal(PDFOCRPartOutcome::refused(getClosedByRevisionText()));
        }
        return;
    }
    if (!match.outcome.isDone())
    {
        endFlow();
        showFailure(getOpenFailedTitle(), match.outcome.reason);
        return;
    }
    if (!match.isMismatch())
    {
        load(PDFOCRProjectLoadChoice::MatchingPagesOnly);
        return;
    }

    // Frame 107: what the project does not fit, the user chooses
    QPointer<PDFAppOcrProjectPart> busyGuard(this);
    clearBusyStatus();
    if (!busyGuard)
    {
        return;
    }
    m_step = Step::AskMismatch;
    PDFAppOcrProjectMismatchDialog* dialog = new PDFAppOcrProjectMismatchDialog(match, getDialogParent());
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrProjectPart::onMismatchAnswered))
    {
        answer->setDeleteDialog(true);
    }
}

void PDFAppOcrProjectPart::onMismatchAnswered(int code)
{
    if (m_step != Step::AskMismatch || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_dialog = nullptr;

    // After the end of the workspace no answer goes on
    if (!getState())
    {
        code = PDFAppOcrProjectMismatchDialog::Cancel;
    }

    switch (code)
    {
        case PDFAppOcrProjectMismatchDialog::LoadAll:
            load(PDFOCRProjectLoadChoice::AllPagesForReview);
            break;

        case PDFAppOcrProjectMismatchDialog::LoadMatching:
            load(PDFOCRProjectLoadChoice::MatchingPagesOnly);
            break;

        default:
            // Cancel: the match is dropped, nothing is loaded
            m_job->cancel();
            endFlow();
            break;
    }
}

void PDFAppOcrProjectPart::load(PDFOCRProjectLoadChoice choice)
{
    // R12a-2: the load replaces the work as it is NOW - work made while the file was read (the tool stays
    // usable) is asked about again by frame 106
    PDFOCRDocumentState* state = getState();
    if (state && state->getRecordChangeCount() != m_openChangeCount && state->hasUnsavedWork())
    {
        QPointer<PDFAppOcrProjectPart> guard(this);
        clearBusyStatus();
        if (!guard)
        {
            return;
        }
        m_pendingLoadChoice = choice;
        askUnsaved(Step::AskUnsavedBeforeLoad, &PDFAppOcrProjectPart::onUnsavedBeforeLoadAnswered);
        return;
    }
    loadNow(choice);
}

void PDFAppOcrProjectPart::onUnsavedBeforeLoadAnswered(PDFAppDocumentChoice choice)
{
    if (m_step != Step::AskUnsavedBeforeLoad || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_dialog = nullptr;

    // After the end of the workspace no answer goes on
    if (!getState() || !m_job->hasMatch())
    {
        choice = PDFAppDocumentChoice::Cancel;
    }

    switch (choice)
    {
        case PDFAppDocumentChoice::Discard:
            loadNow(m_pendingLoadChoice);
            break;

        case PDFAppDocumentChoice::Save:
            beginSave(SavePurpose::BeforeLoad);
            break;

        default:
            // Cancel: the opened project is dropped, the work stays as it is
            m_job->cancel();
            endFlow();
            break;
    }
}

void PDFAppOcrProjectPart::loadNow(PDFOCRProjectLoadChoice choice)
{
    const PDFOCRProjectMatch match = m_job->getMatch();
    endFlow();

    QPointer<PDFAppOcrProjectPart> guard(this);
    const PDFOCRPartOutcome outcome = m_job->load(choice);
    PDFOCRDocumentState* state = guard ? getState() : nullptr;
    if (!state)
    {
        return;
    }
    if (!outcome.isDone())
    {
        clearBusyStatus();
        if (guard)
        {
            showRefusal(outcome);
        }
        return;
    }

    // Frame 108 and the texts without a frame: the dropped values, a replaced engine
    QStringList texts;
    texts << getLoadedStatus(int(state->getResultPages().size()), choice == PDFOCRProjectLoadChoice::AllPagesForReview ? match.changedPages : std::vector<PDFInteger>());
    const QString dropped = getDroppedText(match.droppedRegions, match.droppedPageSettings);
    if (!dropped.isEmpty())
    {
        texts << dropped;
    }
    if (match.droppedRedactionMarks > 0)
    {
        texts << getDroppedRedactionMarksText(match.droppedRedactionMarks);
    }
    if (match.isEngineReplaced)
    {
        texts << getEngineReplacedText(match.projectEngineId, state->getSession()->getConfiguration().engineId);
    }
    setStatusText(texts.join(QStringLiteral(" · ")));
}

void PDFAppOcrProjectPart::onUnsavedAnswered(PDFAppDocumentChoice choice)
{
    if (m_step != Step::AskUnsaved || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_dialog = nullptr;

    // After the end of the workspace no answer goes on
    if (!getState())
    {
        choice = PDFAppDocumentChoice::Cancel;
    }

    switch (choice)
    {
        case PDFAppDocumentChoice::Discard:
            chooseOpenFile();
            break;

        case PDFAppDocumentChoice::Save:
            beginSave(SavePurpose::BeforeOpen);
            break;

        default:
            endFlow();
            break;
    }
}

void PDFAppOcrProjectPart::onEncryptedAnswered(PDFAppDocumentChoice choice)
{
    if (m_step != Step::AskEncrypted || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_dialog = nullptr;

    PDFOCRDocumentState* state = getState();
    if (choice != PDFAppDocumentChoice::Save || !state)
    {
        finishSave(LeaveSaveResult::Canceled, QString());
        return;
    }
    chooseSaveFile(getProposedFileName(m_job->getProjectFileName(), state->getFacts().fileName));
}

void PDFAppOcrProjectPart::onFailureAnswered(PDFAppDocumentChoice choice)
{
    Q_UNUSED(choice);

    // R12b-8: only the answer of the tracked failure dialog clears it (a retired dialog answers late, from the
    // event loop, after a new one was shown)
    if (!sender() || sender() != m_answer.data())
    {
        return;
    }
    m_dialog = nullptr;
    m_answer = nullptr;
}

void PDFAppOcrProjectPart::onRevisionChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // A question about the old revision closes unanswered: nothing is loaded or saved by it (a request of the job
    // has ended before by the job itself). The answer of a closed question or file dialog finds another step.
    const Step step = m_step;
    const bool isQuestionClosed = step == Step::AskUnsaved || step == Step::AskUnsavedBeforeLoad || step == Step::AskEncrypted || step == Step::AskMismatch;
    if (isQuestionClosed)
    {
        if (QDialog* dialog = m_dialog.data())
        {
            m_dialog = nullptr;
            PDFDeferredDeletion::retire(dialog);
        }
    }

    // F-3 (O4): the own state ends first (the flow, the job, the save of a leave); the refusal - foreign code of the
    // host, which may retire this part - is the last call
    QPointer<PDFAppOcrProjectPart> guard(this);
    if (step != Step::None && step != Step::Saving && step != Step::Opening)
    {
        // R12b-9: the file dialog stays open (a request cannot be withdrawn); the file chosen in it is refused with
        // the reason
        if (step == Step::ChooseSaveFile || step == Step::ChooseOpenFile)
        {
            m_droppedFileStep = step;
        }
        if (m_savePurpose == SavePurpose::Leave || step == Step::AskEncrypted || step == Step::ChooseSaveFile)
        {
            finishSave(LeaveSaveResult::Canceled, QString());
        }
        else
        {
            m_job->cancel();
            endFlow();
        }
    }

    if (isQuestionClosed && guard && !PDFDeferredDeletion::isRetired(this))
    {
        // R12c-7: the closed question is told (one text for 106, 106 again, 107 and 109); the last call
        showRefusal(PDFOCRPartOutcome::refused(getClosedByRevisionText()));
    }
}

void PDFAppOcrProjectPart::endFlow()
{
    m_step = Step::None;
    m_savePurpose = SavePurpose::Plain;
}

void PDFAppOcrProjectPart::askChoice(PDFAppDocumentChoiceDialog* dialog, void (PDFAppOcrProjectPart::*slot)(PDFAppDocumentChoice))
{
    // Parented to the window, the question belongs to the part: its end closes the question unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;
    m_answer = PDFAppDocumentChoiceDialog::ask(dialog, this, slot);
}

void PDFAppOcrProjectPart::showFailure(const QString& title, const QString& reason)
{
    QPointer<PDFAppOcrProjectPart> guard(this);
    setStatusText(reason.isEmpty() ? title : tr("%1: %2").arg(title, reason));
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // No frame: the reason with the file, red; Close
    if (QDialog* old = m_dialog.data())
    {
        m_dialog = nullptr;
        PDFDeferredDeletion::retire(old);
    }
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Critical, title, reason, 520, getDialogParent());
    dialog->setObjectName(QStringLiteral("ocrProjectFailure"));
    dialog->addChoice(tr("Close"), PDFAppDocumentChoice::Cancel, true, false, QStringLiteral("ocrProjectFailureClose"));
    askChoice(dialog, &PDFAppOcrProjectPart::onFailureAnswered);
}

void PDFAppOcrProjectPart::showRefusal(const PDFOCRPartOutcome& outcome)
{
    // As the other parts of the tool: a refusal is a transient message of the host (the last call)
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    PDFAppToolHost* host = workspace && !workspace->isShutDown() ? PDFAppOcrPageCommands::getHost(workspace) : nullptr;
    if (host && !outcome.isDone() && !outcome.reason.isEmpty())
    {
        host->showTransientMessage(outcome.reason);
    }
}

void PDFAppOcrProjectPart::clearBusyStatus()
{
    if (m_statusText == getOpeningStatus() || m_statusText == getSavingStatus())
    {
        setStatusText(QString());
    }
}

QString PDFAppOcrProjectPart::getOpeningStatus()
{
    return tr("Opening the OCR project…");
}

QString PDFAppOcrProjectPart::getSavingStatus()
{
    return tr("Saving the OCR project…");
}

QString PDFAppOcrProjectPart::getFileNotUsedText()
{
    return tr("The document has changed, so the chosen project file was not used.");
}

QString PDFAppOcrProjectPart::getClosedByRevisionText()
{
    return tr("The document has changed, so the OCR project was neither opened nor saved.");
}

QString PDFAppOcrProjectPart::getSavedIntoOpenedFileText()
{
    return tr("The project was saved into the file that was being opened, so the file holds the current work and was not opened again.");
}

void PDFAppOcrProjectPart::setStatusText(const QString& text)
{
    if (m_statusText != text)
    {
        m_statusText = text;
        Q_EMIT statusTextChanged();
    }
}

void PDFAppOcrProjectPart::onOpenTriggered()
{
    // Qt reads the menu after QAction::triggered: the flow starts from the event loop; the window of the menu
    // parents its dialogs when the tool has given none
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (const QAction* action = qobject_cast<const QAction*>(sender()))
    {
        if (const QMenu* menu = qobject_cast<const QMenu*>(action->parent()))
        {
            m_menuWindow = menu->parentWidget();
        }
    }
    if (!m_isOpenQueued)
    {
        m_isOpenQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrProjectPart::onOpenQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrProjectPart::onSaveTriggered()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (const QAction* action = qobject_cast<const QAction*>(sender()))
    {
        if (const QMenu* menu = qobject_cast<const QMenu*>(action->parent()))
        {
            m_menuWindow = menu->parentWidget();
        }
    }
    if (!m_isSaveQueued)
    {
        m_isSaveQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrProjectPart::onSaveQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrProjectPart::onOpenQueued()
{
    m_isOpenQueued = false;
    if (!PDFDeferredDeletion::isRetired(this))
    {
        askOpen();
    }
}

void PDFAppOcrProjectPart::onOpenFileQueued()
{
    const QString fileName = std::exchange(m_queuedFileName, QString());
    if (!fileName.isEmpty() && !PDFDeferredDeletion::isRetired(this))
    {
        startOpen(fileName);
    }
}

void PDFAppOcrProjectPart::onSaveQueued()
{
    m_isSaveQueued = false;
    if (!PDFDeferredDeletion::isRetired(this))
    {
        askSave();
    }
}

// ------------------------------------------------------------------ the texts

QString PDFAppOcrProjectPart::getOpenText()
{
    return tr("Open project…");
}

QString PDFAppOcrProjectPart::getOpenDescription()
{
    return tr("Settings, results and corrections saved earlier");
}

QString PDFAppOcrProjectPart::getSaveText()
{
    return tr("Save project…");
}

QString PDFAppOcrProjectPart::getSaveDescription()
{
    return tr("Keeps the settings, results and corrections");
}

QString PDFAppOcrProjectPart::getUnsavedTitle()
{
    return tr("The current results and corrections are not saved");
}

QString PDFAppOcrProjectPart::getUnsavedText()
{
    return tr("They will be replaced by the project. Save them into a project first, or discard them and open the project.");
}

QString PDFAppOcrProjectPart::getEncryptedTitle()
{
    return tr("The document is encrypted");
}

QString PDFAppOcrProjectPart::getEncryptedText()
{
    return tr("The OCR project stores the recognized text in a readable, unencrypted form. Save it only where the text may be read.");
}

QString PDFAppOcrProjectPart::getSavedStatus(const PDFOCRProjectSaveReport& report)
{
    return tr("Project saved: %1 · %2, %3").arg(QFileInfo(report.fileName).fileName(), tr("%Ln pages", nullptr, report.pages), tr("%Ln with corrections", nullptr, report.correctedPages));
}

QString PDFAppOcrProjectPart::getLoadedStatus(int pages, const std::vector<PDFInteger>& changedPages)
{
    const QString loaded = tr("Project loaded: %Ln pages", nullptr, pages);
    if (changedPages.empty())
    {
        return loaded;
    }

    // The page list by the formatter of the tool (bounded)
    const QString list = PDFAppOcrCardTexts::formatPages(changedPages);
    const QString changed = changedPages.size() == 1 ? tr("page %1 has different content and is for review and export only").arg(list)
                                                     : tr("pages %1 have different content and are for review and export only").arg(list);
    return tr("%1 · %2").arg(loaded, changed);
}

QString PDFAppOcrProjectPart::getDroppedText(int regions, int pageSettings)
{
    QStringList parts;
    if (regions > 0)
    {
        parts << tr("%Ln regions", nullptr, regions);
    }
    if (pageSettings > 0)
    {
        parts << tr("%Ln page settings", nullptr, pageSettings);
    }
    if (parts.isEmpty())
    {
        return QString();
    }
    return tr("Left out as they do not fit this document: %1").arg(parts.join(QStringLiteral(", ")));
}

QString PDFAppOcrProjectPart::getDroppedRedactionMarksText(int pages)
{
    return tr("%Ln pages of the project have too many words and redactions to check: the marks of their words under the redactions were left out", nullptr, pages);
}

QString PDFAppOcrProjectPart::getEngineReplacedText(const QString& projectEngineId, const QString& engineId)
{
    return tr("The engine %1 of the project is not installed, %2 is used").arg(projectEngineId, engineId);
}

QString PDFAppOcrProjectPart::getSaveFailedTitle()
{
    return tr("The OCR project could not be saved");
}

QString PDFAppOcrProjectPart::getOpenFailedTitle()
{
    return tr("The OCR project could not be opened");
}

QString PDFAppOcrProjectPart::getSavingTitle()
{
    return tr("Saving the OCR project");
}

QString PDFAppOcrProjectPart::getSavingChooseText()
{
    return tr("Choose where to save the project. The tool closes when the project is saved.");
}

QString PDFAppOcrProjectPart::getSavingWriteText(const QString& fileName)
{
    return tr("Writing %1… The tool closes when the project is saved.").arg(QFileInfo(fileName).fileName());
}

QString PDFAppOcrProjectPart::getProposedFileName(const QString& projectFileName, const QString& documentFileName)
{
    const QString suffix = QStringLiteral(".") + QLatin1String(PDFOCRProject::TOOL_FILE_EXTENSION);
    if (!projectFileName.isEmpty())
    {
        // The project of the session; a project of the old Editor is saved with the extension of the tool
        if (projectFileName.endsWith(suffix, Qt::CaseInsensitive))
        {
            return projectFileName;
        }
        const QFileInfo info(projectFileName);
        return QDir(info.path()).filePath(info.completeBaseName() + suffix);
    }
    if (!documentFileName.isEmpty())
    {
        const QFileInfo info(documentFileName);
        return QDir(info.path()).filePath(info.completeBaseName() + suffix);
    }
    return QStringLiteral("document") + suffix;
}

// -------------------------------------------------------------------------
// PDFAppOcrProjectMenuItems
// -------------------------------------------------------------------------

int PDFAppOcrProjectMenuItems::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    Q_UNUSED(target);
    PDFAppOcrProjectPart* part = PDFAppOcrProjectPart::get(workspace);
    if (!menu || !part)
    {
        return 0;
    }

    menu->setToolTipsVisible(true);
    QAction* open = PDFAppOcrProjectHelper::addItem(menu, QStringLiteral("folder-open"), PDFAppOcrProjectPart::getOpenText(), PDFAppOcrProjectPart::getOpenDescription(),
                                                    part->getOpenGuard(), QStringLiteral("ocrProjectOpenAction"));
    QAction* save = PDFAppOcrProjectHelper::addItem(menu, QStringLiteral("save"), PDFAppOcrProjectPart::getSaveText(), PDFAppOcrProjectPart::getSaveDescription(),
                                                    part->getSaveGuard(), QStringLiteral("ocrProjectSaveAction"));

    // The actions belong to the menu, outside of the subtree of the part: foreign senders
    PDFDeferredDeletion::connect(open, &QAction::triggered, part, &PDFAppOcrProjectPart::onOpenTriggered);
    PDFDeferredDeletion::connect(save, &QAction::triggered, part, &PDFAppOcrProjectPart::onSaveTriggered);
    return 2;
}

// -------------------------------------------------------------------------
// PDFAppOcrProjectTool
// -------------------------------------------------------------------------

void PDFAppOcrProjectTool::attach(const PDFAppOcrToolParts& parts) const
{
    if (PDFAppOcrProjectPart* part = PDFAppOcrProjectPart::get(parts.workspace))
    {
        part->setDialogParent(parts.canvas ? parts.canvas : parts.reviewPage);
    }
}

}   // namespace pdf

#include "moc_pdfappocrproject.cpp"
