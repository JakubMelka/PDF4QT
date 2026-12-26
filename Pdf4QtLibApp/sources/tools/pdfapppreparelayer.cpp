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

#include "pdfapppreparelayer.h"
#include "pdfappdocumentdialogs.h"
#include "pdfapplocale.h"
#include "pdfdeferreddeletion.h"
#include "pdfscanpreparationsession.h"
#include "pdfthemeiconengine.h"

#include <QPushButton>
#include <QStringList>
#include <QWidget>

#include <algorithm>
#include <limits>
#include <set>

namespace pdf
{

PDFAppPrepareLayerQuestion::PDFAppPrepareLayerQuestion(PDFScanPreparationSession* session, QObject* parent) :
    BaseClass(parent),
    m_session(session)
{

}

PDFAppPrepareLayerQuestion::~PDFAppPrepareLayerQuestion() = default;

PDFAppPrepareLayerQuestion* PDFAppPrepareLayerQuestion::ask(PDFScanPreparationSession* session, const PDFOCRDocumentFacts& facts, QWidget* parent)
{
    PDFAppPrepareLayerQuestion* question = new PDFAppPrepareLayerQuestion(session, parent);
    question->start(facts, parent);
    return question;
}

std::optional<PDFScanPreparation::LayerAction> PDFAppPrepareLayerQuestion::toLayerAction(Answer answer)
{
    switch (answer)
    {
        case Answer::RemoveLayer:
            return PDFScanPreparation::LayerAction::RemoveLayer;

        case Answer::Skip:
            return PDFScanPreparation::LayerAction::Skip;

        case Answer::Cancel:
            break;
    }
    return std::nullopt;
}

QString PDFAppPrepareLayerQuestion::getTitle(int pageCount)
{
    // r1.7: "3 changed pages have a text layer from PDF4QT"
    return pageCount == 1 ? tr("%Ln changed page has a text layer from PDF4QT", nullptr, pageCount) : tr("%Ln changed pages have a text layer from PDF4QT", nullptr, pageCount);
}

QString PDFAppPrepareLayerQuestion::getText(const std::vector<PDFInteger>& pages, const PDFAppPrepareNotes& notes, bool isSigned)
{
    // r1.7: "Pages 3, 7 and 12. The layer would not fit the changed page (text outside of the visible area, a duplicated
    // layer of the split pages). Skip these pages, or remove their text layer from PDF4QT and recognize them again after
    // the preparation. Corrections saved in an OCR project are not loaded for the changed pages. Annotations of the
    // straightened pages are not rotated; text outside the cropped area stays in the file. The document is signed; the
    // change invalidates the signatures." - the list of the pages is that of the page lists of the application
    // ("3, 7, 12", bounded by PAGE_LIST_PARTS)
    const QString pageList = PDFAppLocale::formatPageNumbers(pages, PAGE_LIST_PARTS);
    QStringList sentences;
    sentences << (pages.size() == 1 ? tr("Page %1.").arg(pageList) : tr("Pages %1.").arg(pageList));
    sentences << tr("The layer would not fit the changed page (text outside of the visible area, a duplicated layer of the split pages).");
    sentences << tr("Skip these pages, or remove their text layer from PDF4QT and recognize them again after the preparation.");
    sentences << tr("Corrections saved in an OCR project are not loaded for the changed pages.");

    const QString notesText = PDFAppPrepareFacts::getNotesText(notes, false);
    if (!notesText.isEmpty())
    {
        sentences << notesText;
    }
    if (isSigned)
    {
        sentences << tr("The document is signed; the change invalidates the signatures.");
    }
    return sentences.join(QLatin1Char(' '));
}

PDFAppDocumentChoiceDialog* PDFAppPrepareLayerQuestion::getDialog() const
{
    return m_dialog.data();
}

void PDFAppPrepareLayerQuestion::start(const PDFOCRDocumentFacts& facts, QWidget* dialogParent)
{
    // A question of a closed parent (the page of the tool) asks nothing and answers nothing
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    PDFScanPreparationSession* session = m_session.data();
    if (!session || PDFDeferredDeletion::isRetired(session))
    {
        m_queuedAnswer = Answer::Cancel;
        QMetaObject::invokeMethod(this, &PDFAppPrepareLayerQuestion::onQueuedAnswer, Qt::QueuedConnection);
        return;
    }

    // The changed pages with a text layer from PDF4QT (bound: the pages of the revision; ascending by the contract,
    // sorted again here - the list of the pages relies on it)
    std::vector<PDFInteger> pages = session->getChangedPagesWithTextLayer();
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    if (pages.empty())
    {
        // Nothing to ask: the run goes on (Skip changes nothing then) - never inside ask
        m_queuedAnswer = Answer::Skip;
        QMetaObject::invokeMethod(this, &PDFAppPrepareLayerQuestion::onQueuedAnswer, Qt::QueuedConnection);
        return;
    }

    // The notes of the pages the run changes in any case (the pages with the layer may be skipped)
    const std::set<PDFInteger> layerPages(pages.begin(), pages.end());
    const PDFAppPrepareNotes notes = PDFAppPrepareNotes::collect(session, layerPages);
    const int pageCount = int(std::min(pages.size(), size_t(std::numeric_limits<int>::max())));

    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, getTitle(pageCount), getText(pages, notes, facts.hasSignatures), DIALOG_WIDTH, dialogParent);
    dialog->setObjectName(QLatin1String(DIALOG_NAME));

    // r1.7: Cancel at the leading edge; "Remove the Text Layer and Continue" (Secondary, trash), "Skip These Pages"
    // (Primary, skip - the default button). The choices of the dialog name its buttons: Discard is the removal of the
    // layer, Keep keeps the pages as they are.
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, false, true, QLatin1String(CANCEL_NAME));
    QPushButton* remove = dialog->addChoice(tr("Remove the Text Layer and Continue"), PDFAppDocumentChoice::Discard, false, false, QLatin1String(REMOVE_NAME));
    remove->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    QPushButton* skip = dialog->addChoice(tr("Skip These Pages"), PDFAppDocumentChoice::Keep, true, false, QLatin1String(SKIP_NAME));
    skip->setIcon(PDFThemeIcons::getIcon(QStringLiteral("skip")));

    // The dialog belongs to the question: retiring the question (or its parent) closes it unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialog = dialog;

    // A new revision or the end of the session closes the question with Cancel
    PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPrepareLayerQuestion::onRevisionChanged);
    if (PDFLifetimeNotifier* notifier = PDFDeferredDeletion::getNotifier(session))
    {
        PDFDeferredDeletion::connect(notifier, &PDFLifetimeNotifier::aboutToBeDeleted, this, &PDFAppPrepareLayerQuestion::onSessionGone);
    }

    // The parent may have closed while the dialog was made (its signals and those of the session are foreign code):
    // a retired question shows nothing (its dialog is retired with it)
    if (PDFDeferredDeletion::isRetired(this) || PDFDeferredDeletion::isRetired(dialog))
    {
        m_dialog = nullptr;
        return;
    }
    m_answer = PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppPrepareLayerQuestion::onChosen);
}

void PDFAppPrepareLayerQuestion::onChosen(PDFAppDocumentChoice choice)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    switch (choice)
    {
        case PDFAppDocumentChoice::Discard:
            finish(Answer::RemoveLayer);
            return;

        case PDFAppDocumentChoice::Keep:
            finish(Answer::Skip);
            return;

        default:
            finish(Answer::Cancel);
            return;
    }
}

void PDFAppPrepareLayerQuestion::onRevisionChanged()
{
    // Nothing planned on the old revision goes on: the dialog closes, its answer Cancel comes from the event loop
    closeDialog();
}

void PDFAppPrepareLayerQuestion::onSessionGone()
{
    // A listener of the end of the session only ends what waits for it
    closeDialog();
}

void PDFAppPrepareLayerQuestion::closeDialog()
{
    if (m_isAnswered || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (PDFAppDocumentChoiceDialog* dialog = m_dialog.data())
    {
        // The answer object delivers Cancel from the event loop for a retired dialog (PDFAppDialogAnswer)
        m_dialog = nullptr;
        PDFDeferredDeletion::retire(dialog);
        if (!m_answer)
        {
            m_queuedAnswer = Answer::Cancel;
            QMetaObject::invokeMethod(this, &PDFAppPrepareLayerQuestion::onQueuedAnswer, Qt::QueuedConnection);
        }
    }
}

void PDFAppPrepareLayerQuestion::onQueuedAnswer()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        finish(m_queuedAnswer);
    }
}

void PDFAppPrepareLayerQuestion::finish(Answer answer)
{
    if (m_isAnswered)
    {
        return;
    }

    m_isAnswered = true;
    m_dialog = nullptr;

    // The question goes after its answer (its dialog is deleted by the answer of the dialog); emit last
    PDFDeferredDeletion::retireLater(this);
    Q_EMIT answered(answer);
}

}   // namespace pdf

#include "moc_pdfapppreparelayer.cpp"
