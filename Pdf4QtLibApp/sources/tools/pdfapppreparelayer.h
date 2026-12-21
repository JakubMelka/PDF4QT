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

#ifndef PDFAPPPREPARELAYER_H
#define PDFAPPPREPARELAYER_H

#include "pdfappglobal.h"
#include "pdfapppreparefacts.h"
#include "pdfglobal.h"
#include "pdfocrdocumentstate.h"
#include "pdfscanpreparation.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <optional>
#include <vector>

class QWidget;

namespace pdf
{

class PDFAppDocumentChoiceAnswer;
class PDFAppDocumentChoiceDialog;
class PDFScanPreparationSession;
enum class PDFAppDocumentChoice;

/// THE QUESTION ABOUT THE CHANGED PAGES WITH A TEXT LAYER FROM PDF4QT (frame
/// convert-prepare-scans-ocr-layer, r1.7; w 620, amber): the title "3 changed pages have a text layer
/// from PDF4QT", the pages (PDFAppLocale::formatPageNumbers - at most PAGE_LIST_PARTS parts, then "…"),
/// the sentences of the frame chosen by the facts (the annotations of the straightened pages, the text
/// outside of the crop - PDFAppPrepareNotes; a signed document) and the three answers: "Cancel" (leading),
/// "Remove the Text Layer and Continue" (Secondary, trash) = PDFScanPreparation::LayerAction::RemoveLayer,
/// "Skip These Pages" (Primary, the default button, skip) = PDFScanPreparation::LayerAction::Skip. Esc is
/// Cancel.
///
/// ONE ENTRY, ask: the question is a child of \p parent (the page of the tool) and its dialog belongs to
/// it (PDFDeferredDeletion::setOwner): retiring the parent closes both and answers nothing. The answer
/// comes by the signal answered exactly once and never inside ask (the caller connects after ask
/// returns):
///   - no changed page with a text layer (getChangedPagesWithTextLayer is empty): Skip from the event
///     loop, no dialog (nothing is skipped - the answer only says "go on");
///   - no session: Cancel from the event loop;
///   - the dialog: the button of the user (Esc = Cancel), delivered in the emission of the end of the
///     dialog (PDFAppDocumentChoiceDialog::ask);
///   - a new revision of the session (revisionChanged) or the session retired / deleted while the
///     question is open: the dialog is closed and the answer is Cancel (from the event loop) - nothing
///     planned on the old revision goes on.
/// After its answer the question retires itself (retireLater) and its dialog goes with the answer.
/// Emit last. No nested event loop. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareLayerQuestion : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    virtual ~PDFAppPrepareLayerQuestion() override;

    enum class Answer
    {
        Cancel,         ///< Nothing is prepared
        RemoveLayer,    ///< "Remove the Text Layer and Continue"
        Skip            ///< "Skip These Pages"
    };
    Q_ENUM(Answer)

    static constexpr int DIALOG_WIDTH = 620;
    static constexpr int PAGE_LIST_PARTS = 6;   ///< Parts of the list of the pages ("3, 7, 12"), then "…"

    /// Asks (see the class). \p facts are the facts of the document of the tab (its signatures);
    /// \p parent is the parent of the question and of its dialog. \returns the question (never nullptr).
    static PDFAppPrepareLayerQuestion* ask(PDFScanPreparationSession* session, const PDFOCRDocumentFacts& facts, QWidget* parent);

    /// The layer action of an answer; none for Cancel
    static std::optional<PDFScanPreparation::LayerAction> toLayerAction(Answer answer);

    /// "3 changed pages have a text layer from PDF4QT"
    static QString getTitle(int pageCount);

    /// The text of the dialog for the changed pages with a layer (indices from 0, ascending)
    static QString getText(const std::vector<PDFInteger>& pages, const PDFAppPrepareNotes& notes, bool isSigned);

    /// The open dialog (nullptr without one or after the answer)
    PDFAppDocumentChoiceDialog* getDialog() const;

    /// The answer has been delivered or is on its way
    bool isAnswered() const { return m_isAnswered; }

    /// The object names of the dialog and of its buttons (tests, accessibility)
    static constexpr const char* DIALOG_NAME = "prepareLayerQuestion";
    static constexpr const char* CANCEL_NAME = "prepareLayerCancel";
    static constexpr const char* REMOVE_NAME = "prepareLayerRemove";
    static constexpr const char* SKIP_NAME = "prepareLayerSkip";

Q_SIGNALS:
    /// The answer of the user (see the class); exactly once, the last call of its delivery
    void answered(pdf::PDFAppPrepareLayerQuestion::Answer answer);

private:
    explicit PDFAppPrepareLayerQuestion(PDFScanPreparationSession* session, QObject* parent);

    void start(const PDFOCRDocumentFacts& facts, QWidget* dialogParent);
    void onChosen(PDFAppDocumentChoice choice);
    void onRevisionChanged();
    void onSessionGone();
    void onQueuedAnswer();

    /// Closes the open dialog (its answer Cancel comes from the event loop)
    void closeDialog();

    /// Delivers the answer once (the last call)
    void finish(Answer answer);

    QPointer<PDFScanPreparationSession> m_session;
    QPointer<PDFAppDocumentChoiceDialog> m_dialog;
    QPointer<PDFAppDocumentChoiceAnswer> m_answer;
    Answer m_queuedAnswer = Answer::Cancel;
    bool m_isAnswered = false;
};

}   // namespace pdf

#endif // PDFAPPPREPARELAYER_H
