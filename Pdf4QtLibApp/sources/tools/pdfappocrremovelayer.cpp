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

#include "pdfappocrremovelayer.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrworkspace.h"
#include "pdfapppagelayout.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptoolpanelparts.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepass.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QMenu>
#include <QStringList>
#include <QVBoxLayout>

#include <limits>

namespace pdf
{

/// Helpers of the removal of the text layer
class PDFAppOcrRemoveLayerBlockHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrRemoveLayerBlock)

public:
    PDFAppOcrRemoveLayerBlockHelper() = delete;

    /// "page 6", "pages 3, 8 and 10", "12 pages" (more than MAXIMUM_LISTED_PAGES)
    static constexpr size_t MAXIMUM_LISTED_PAGES = 5;

    static QString formatPages(const std::vector<PDFInteger>& pages)
    {
        if (pages.size() == 1)
        {
            return tr("page %1").arg(PDFAppLocale::formatNumber(pages.front() + 1));
        }
        if (pages.empty() || pages.size() > MAXIMUM_LISTED_PAGES)
        {
            return tr("%Ln pages", nullptr, int(qMin<size_t>(pages.size(), size_t(std::numeric_limits<int>::max()))));
        }

        QStringList numbers;
        for (size_t i = 0; i + 1 < pages.size(); ++i)
        {
            numbers << PDFAppLocale::formatNumber(pages[i] + 1);
        }
        return tr("pages %1 and %2").arg(numbers.join(QStringLiteral(", ")), PDFAppLocale::formatNumber(pages.back() + 1));
    }
};

PDFAppOcrRemoveLayerBlock::PDFAppOcrRemoveLayerBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrRemoveLayerBlock"));

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::SECTION_GAP);

    // Frame convert-ocr-menus-project (the item of O4's Project menu): the same words in the Output segment
    layout->addWidget(new PDFAppToolSectionHeader(tr("Text layer from PDF4QT"), QString(), this));
    PDFAppToolCard* card = new PDFAppToolCard(this);
    card->setObjectName(QStringLiteral("ocrRemoveLayerCard"));
    card->setFieldSpacing();
    layout->addWidget(card);

    m_text = new PDFLabel(tr("On the checked pages; the text of other tools stays."), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, card);
    m_text->setWordWrap(true);
    card->getBodyLayout()->addWidget(m_text);

    m_button = PDFAppPageWidgets::createButton(tr("Remove Text Layer from PDF4QT…"), QStringLiteral("trash"), false, card);
    m_button->setObjectName(QStringLiteral("ocrRemoveLayerButton"));
    m_button->setAccessibleName(m_button->text());
    card->getBodyLayout()->addWidget(m_button);

    // The button is a child: a plain connection; the workspace, its state and its page pass are outside of the
    // subtree. The pages of a removal are a forecast linear in the checked pages: computed again only by a change
    // of the checks, of the revision, of many pages, of the phase and at the end of the page pass - never per batch
    // of the pass (the workspace changes once per batch)
    connect(m_button.data(), &QPushButton::clicked, this, &PDFAppOcrRemoveLayerBlock::onButtonClicked);
    if (workspace)
    {
        PDFDeferredDeletion::connect(workspace, &PDFAppOcrWorkspace::changed, this, &PDFAppOcrRemoveLayerBlock::onWorkspaceChanged);
        if (PDFOCRDocumentState* state = workspace->getState())
        {
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::revisionChanged, this, &PDFAppOcrRemoveLayerBlock::onPagesChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::pagesChanged, this, &PDFAppOcrRemoveLayerBlock::onPagesChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::checkedPagesChanged, this, &PDFAppOcrRemoveLayerBlock::onPagesChanged);
            PDFDeferredDeletion::connect(state, &PDFOCRDocumentState::phaseChanged, this, &PDFAppOcrRemoveLayerBlock::onPagesChanged);
        }
        if (PDFOCRPagePass* pagePass = workspace->getPagePass())
        {
            PDFDeferredDeletion::connect(pagePass, &PDFOCRPagePass::finished, this, &PDFAppOcrRemoveLayerBlock::onPagesChanged);
        }
    }

    PDFAppOcrFeatures::apply(this, PDFAppOcrFeature::ApplyToPdf);
    m_hasPages = !getPages().empty();
    updateState();
}

PDFAppOcrRemoveLayerBlock::~PDFAppOcrRemoveLayerBlock()
{

}

std::vector<PDFInteger> PDFAppOcrRemoveLayerBlock::getPages() const
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!state || !state->getEnvironment())
    {
        return std::vector<PDFInteger>();
    }

    PDFOCRApplyRequest request;
    request.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(state, request);
    return forecast.outcome.isDone() ? forecast.pagesToWrite : std::vector<PDFInteger>();
}

QString PDFAppOcrRemoveLayerBlock::getQuestionTitle(const std::vector<PDFInteger>& pages)
{
    // Frame 112: "Remove the text layer from PDF4QT on page 6?"
    return tr("Remove the text layer from PDF4QT on %1?").arg(PDFAppOcrRemoveLayerBlockHelper::formatPages(pages));
}

QString PDFAppOcrRemoveLayerBlock::getQuestionText(const std::vector<PDFInteger>& pages)
{
    // Frame 112, both of its texts
    return tr("The text layer written by PDF4QT is removed from the checked pages that have one (%1), including its private data. The original content and the text of other tools are not removed.")
                   .arg(PDFAppOcrRemoveLayerBlockHelper::formatPages(pages)) +
           QChar(' ') + tr("An incremental save can keep the previous revision in the file – to remove sensitive content safely, use Redact Content and a full save.");
}

QDialog* PDFAppOcrRemoveLayerBlock::askRemoval()
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (m_question)
    {
        return m_question.data();
    }
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || !m_button || !m_button->isEnabled())
    {
        return nullptr;
    }

    const std::vector<PDFInteger> pages = getPages();
    if (pages.empty())
    {
        return nullptr;
    }

    // Frame 112: amber, "Remove Layer" Secondary with trash, "Cancel" Primary
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, getQuestionTitle(pages), getQuestionText(pages), 560, window());
    dialog->setObjectName(QStringLiteral("ocrRemoveLayerQuestion"));
    QPushButton* removeButton = dialog->addChoice(tr("Remove Layer"), PDFAppDocumentChoice::Discard, false, false, QStringLiteral("ocrRemoveLayerConfirm"));
    removeButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, true, false, QStringLiteral("ocrRemoveLayerCancel"));

    // Parented to the window, the question belongs to the block: its end closes the question unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_question = dialog;
    PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppOcrRemoveLayerBlock::onAnswered);
    return dialog;
}

void PDFAppOcrRemoveLayerBlock::onButtonClicked()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        askRemoval();
    }
}

void PDFAppOcrRemoveLayerBlock::onAnswered(PDFAppDocumentChoice choice)
{
    m_question = nullptr;
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (choice != PDFAppDocumentChoice::Discard || !workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call: the GUI runs the shell from the event loop
    workspace->requestRemoval();
}

void PDFAppOcrRemoveLayerBlock::onWorkspaceChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateState();
    }
}

void PDFAppOcrRemoveLayerBlock::onPagesChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        m_hasPages = !getPages().empty();
        updateState();
    }
}

void PDFAppOcrRemoveLayerBlock::updateState()
{
    const PDFAppOcrWorkspace* workspace = m_workspace.data();
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!m_button)
    {
        return;
    }

    // Nothing runs, and a checked page has a layer to remove (constant: the pages are kept)
    const bool isIdle = state && state->getActivity() == PDFOCRActivity::None && !workspace->isApplyPrepared() && !workspace->isRemovalRequested();
    m_button->setEnabled(isIdle && m_hasPages);
}

// -------------------------------------------------------------------------
// PDFAppOcrRemoveLayerCommand
// -------------------------------------------------------------------------

PDFAppOcrRemoveLayerCommand::PDFAppOcrRemoveLayerCommand(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QLatin1String(OBJECT_NAME));
}

PDFAppOcrRemoveLayerCommand::~PDFAppOcrRemoveLayerCommand()
{

}

PDFAppOcrRemoveLayerCommand* PDFAppOcrRemoveLayerCommand::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrRemoveLayerCommand* command = workspace->findChild<PDFAppOcrRemoveLayerCommand*>(QLatin1String(OBJECT_NAME), Qt::FindDirectChildrenOnly);
    return command ? command : new PDFAppOcrRemoveLayerCommand(workspace);
}

void PDFAppOcrRemoveLayerCommand::registerPart()
{
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::Project, std::make_shared<PDFAppOcrRemoveLayerMenuItem>());
}

QString PDFAppOcrRemoveLayerCommand::getItemText()
{
    return tr("Remove the text layer from PDF4QT…");
}

QString PDFAppOcrRemoveLayerCommand::getItemDescription()
{
    return tr("On the checked pages; the text of other tools stays");
}

QString PDFAppOcrRemoveLayerCommand::getCertifiedDescription()
{
    return tr("Not available: the certification does not permit changes");
}

QString PDFAppOcrRemoveLayerCommand::getCertifiedStatusText()
{
    return tr("The document is certified – the text layer from PDF4QT cannot be removed");
}

QString PDFAppOcrRemoveLayerCommand::getRefusal(const PDFAppOcrWorkspace* workspace)
{
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!state || !state->getEnvironment())
    {
        return PDFOCRApplyPlanner::getNoDocumentText();
    }

    // Nothing may run (the block's rule): a recognition, a write, a removal already asked
    if (state->getActivity() != PDFOCRActivity::None || workspace->isApplyPrepared() || workspace->isRemovalRequested())
    {
        return tr("Not available while the tool is working");
    }

    // The forecast of a removal of the checked pages (linear in the checked pages; only when the menu is built). A
    // certified document says frame 105; any other gate its own reason.
    PDFOCRApplyRequest request;
    request.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(state, request);
    if (forecast.gates.contains(PDFOCRApplyPlanner::getCertifiedRemovalText()))
    {
        return getCertifiedDescription();
    }
    if (!forecast.outcome.isDone())
    {
        return forecast.outcome.reason;
    }
    return forecast.pagesToWrite.empty() ? PDFOCRApplyPlanner::getNoLayerToRemoveText() : QString();
}

void PDFAppOcrRemoveLayerCommand::onTriggered()
{
    // Qt reads the menu after QAction::triggered: the question from the event loop; the window of the menu parents it
    if (const QAction* action = qobject_cast<const QAction*>(sender()))
    {
        if (const QMenu* menu = qobject_cast<const QMenu*>(action->parent()))
        {
            m_dialogParent = menu->parentWidget();
        }
    }
    if (!m_isQueued)
    {
        m_isQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrRemoveLayerCommand::onTriggeredQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrRemoveLayerCommand::onTriggeredQueued()
{
    m_isQueued = false;
    askRemoval();
}

QDialog* PDFAppOcrRemoveLayerCommand::askRemoval()
{
    if (m_question)
    {
        m_question->raise();
        return m_question.data();
    }
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || !getRefusal(workspace).isEmpty())
    {
        return nullptr;
    }

    PDFOCRApplyRequest request;
    request.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    const std::vector<PDFInteger> pages = PDFOCRApplyPlanner::forecast(workspace->getState(), request).pagesToWrite;

    // Frame 112, as the block asks it: amber, "Remove Layer" Secondary with trash, "Cancel" Primary
    QWidget* parent = m_dialogParent ? m_dialogParent->window() : nullptr;
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, PDFAppOcrRemoveLayerBlock::getQuestionTitle(pages),
                                                                        PDFAppOcrRemoveLayerBlock::getQuestionText(pages), 560, parent);
    dialog->setObjectName(QStringLiteral("ocrRemoveLayerQuestion"));
    QPushButton* removeButton = dialog->addChoice(tr("Remove Layer"), PDFAppDocumentChoice::Discard, false, false, QStringLiteral("ocrRemoveLayerConfirm"));
    removeButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, true, false, QStringLiteral("ocrRemoveLayerCancel"));

    // Parented to the window, the question belongs to this object: the end of the workspace closes it unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_question = dialog;
    PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppOcrRemoveLayerCommand::onAnswered);
    return dialog;
}

void PDFAppOcrRemoveLayerCommand::onAnswered(PDFAppDocumentChoice choice)
{
    m_question = nullptr;
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (choice != PDFAppDocumentChoice::Discard || !workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The last call: the GUI runs the shell from the event loop
    workspace->requestRemoval();
}

int PDFAppOcrRemoveLayerMenuItem::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    Q_UNUSED(target);
    PDFAppOcrRemoveLayerCommand* command = PDFAppOcrRemoveLayerCommand::get(workspace);
    if (!menu || !command)
    {
        return 0;
    }

    // Frames 104 / 105: the second line is the tooltip and the status tip (the menu shows its tooltips); a refusal is
    // the second line, a certified document says frame 105
    const QString refusal = PDFAppOcrRemoveLayerCommand::getRefusal(workspace);
    menu->setToolTipsVisible(true);
    QAction* action = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("trash")), PDFAppOcrRemoveLayerCommand::getItemText());
    action->setObjectName(QStringLiteral("ocrRemoveLayerAction"));
    action->setEnabled(refusal.isEmpty());
    action->setToolTip(refusal.isEmpty() ? PDFAppOcrRemoveLayerCommand::getItemDescription() : refusal);
    action->setStatusTip(refusal == PDFAppOcrRemoveLayerCommand::getCertifiedDescription() ? PDFAppOcrRemoveLayerCommand::getCertifiedStatusText() : action->toolTip());

    // The action belongs to the menu, outside of the subtree of the command: a foreign sender
    PDFDeferredDeletion::connect(action, &QAction::triggered, command, &PDFAppOcrRemoveLayerCommand::onTriggered);
    return 1;
}

// -------------------------------------------------------------------------
// PDFAppOcrRemoveLayerSection
// -------------------------------------------------------------------------

void PDFAppOcrRemoveLayerSection::registerContribution()
{
    PDFAppOcrContributions::addSection(PDFAppOcrSectionSlot::Output, std::make_shared<PDFAppOcrRemoveLayerSection>());
}

QWidget* PDFAppOcrRemoveLayerSection::createBlock(PDFAppOcrWorkspace* workspace, QWidget* parent) const
{
    return new PDFAppOcrRemoveLayerBlock(workspace, parent);
}

}   // namespace pdf

#include "moc_pdfappocrremovelayer.cpp"
