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

#ifndef PDFAPPOCRREMOVELAYER_H
#define PDFAPPOCRREMOVELAYER_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QDialog>
#include <QPointer>
#include <QPushButton>
#include <QWidget>

#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// THE REMOVAL OF THE TEXT LAYER FROM PDF4QT (feature ApplyToPdf, stage O2; frames
/// convert-ocr-remove-layer 112 and -remove-layer-done 113): a block of the section Output with the
/// button "Remove Text Layer from PDF4QT…" and the line of what it removes. The button is enabled
/// when the forecast of a removal of the checked pages has a page (PDFOCRApplyPlanner::forecast with
/// the kind RemoveLayer) and nothing runs. A press asks the question of frame 112
/// (PDFAppDocumentChoiceDialog, shown without a nested event loop, owned by the block): "Remove
/// Layer" asks the workspace for the removal (PDFAppOcrWorkspace::requestRemoval - the GUI runs the
/// shell with the plan of the removal, the shared result dialog of frame 113 follows), Cancel or a
/// question closed unanswered does nothing.
///
/// A part: a child of its section, closed with the panel; the workspace is held by QPointer and
/// connected by PDFDeferredDeletion::connect. Emits nothing of its own. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRemoveLayerBlock : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppOcrRemoveLayerBlock(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrRemoveLayerBlock() override;

    QPushButton* getButton() const { return m_button.data(); }
    QDialog* getQuestion() const { return m_question.data(); }

    /// The pages whose layer the removal of now would remove (the forecast; bounded by the checked pages)
    std::vector<PDFInteger> getPages() const;

    /// Opens the question of frame 112 (nothing while the button is disabled); \returns the question
    QDialog* askRemoval();

    /// The texts of the question of the pages (frame 112)
    static QString getQuestionTitle(const std::vector<PDFInteger>& pages);
    static QString getQuestionText(const std::vector<PDFInteger>& pages);

private:
    void onButtonClicked();
    void onAnswered(PDFAppDocumentChoice choice);
    void onWorkspaceChanged();
    void onPagesChanged();
    void updateState();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<QPushButton> m_button;
    QPointer<PDFLabel> m_text;
    QPointer<PDFAppDocumentChoiceDialog> m_question;  ///< Parented to the window, owned by the block (setOwner)
    bool m_hasPages = false;                        ///< getPages is not empty (computed by onPagesChanged, see the class)
};

/// The block of the removal in the section Output, after the block of the panel package
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRemoveLayerSection : public PDFAppOcrSectionContribution
{
public:
    static constexpr int ORDER = 200;

    /// Registers the block (PDFAppToolGUIOcr::registerPart)
    static void registerContribution();

    virtual int getOrder() const override { return ORDER; }
    virtual QWidget* createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRREMOVELAYER_H
