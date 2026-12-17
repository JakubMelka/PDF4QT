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

#include "pdfappocrpagemenu.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolgui.h"
#include "pdfocrdocumentstate.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QMenu>
#include <QVariantList>

#include <algorithm>
#include <memory>

namespace pdf
{

// -------------------------------------------------------------------------
// PDFAppOcrPageCommands
// -------------------------------------------------------------------------

PDFAppOcrPageCommands::PDFAppOcrPageCommands(PDFAppOcrWorkspace* workspace) :
    BaseClass(workspace),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrPageCommands"));
}

PDFAppOcrPageCommands::~PDFAppOcrPageCommands()
{

}

PDFAppOcrPageCommands* PDFAppOcrPageCommands::get(PDFAppOcrWorkspace* workspace)
{
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(workspace))
    {
        return nullptr;
    }

    PDFAppOcrPageCommands* commands = workspace->findChild<PDFAppOcrPageCommands*>(QStringLiteral("ocrPageCommands"), Qt::FindDirectChildrenOnly);
    return commands ? commands : new PDFAppOcrPageCommands(workspace);
}

std::set<PDFInteger> PDFAppOcrPageCommands::getPages(const QAction* action)
{
    std::set<PDFInteger> pages;
    if (!action)
    {
        return pages;
    }

    // Bounded by MAXIMUM_PAGES
    const QVariantList list = action->property(PAGES_PROPERTY).toList();
    for (const QVariant& value : list.mid(0, MAXIMUM_PAGES))
    {
        bool isNumber = false;
        const qlonglong pageIndex = value.toLongLong(&isNumber);
        if (isNumber && pageIndex >= 0)
        {
            pages.insert(PDFInteger(pageIndex));
        }
    }
    return pages;
}

void PDFAppOcrPageCommands::setPages(QAction* action, const std::set<PDFInteger>& pages)
{
    QVariantList list;
    for (const PDFInteger pageIndex : pages)
    {
        if (list.size() >= MAXIMUM_PAGES)
        {
            break;
        }
        list.push_back(qlonglong(pageIndex));
    }
    action->setProperty(PAGES_PROPERTY, list);
}

void PDFAppOcrPageCommands::connectAction(QAction* action, Command command)
{
    // The action belongs to the menu, which is outside of the subtree of the commands: a foreign sender
    switch (command)
    {
        case Command::Check:
            PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrPageCommands::onCheckTriggered);
            break;

        case Command::Uncheck:
            PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrPageCommands::onUncheckTriggered);
            break;

        case Command::CheckOnly:
            PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrPageCommands::onCheckOnlyTriggered);
            break;

        case Command::Recognize:
            PDFDeferredDeletion::connect(action, &QAction::triggered, this, &PDFAppOcrPageCommands::onRecognizeTriggered);
            break;
    }
}

void PDFAppOcrPageCommands::run(Command command, const std::set<PDFInteger>& pages)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this) || pages.empty())
    {
        return;
    }

    PDFOCRDocumentState* state = workspace->getState();
    switch (command)
    {
        case Command::Check:
        case Command::Uncheck:
        case Command::CheckOnly:
        {
            if (!PDFAppOcrPageMenu::canCheck(workspace, pages))
            {
                return;
            }

            std::set<PDFInteger> checkedPages = command == Command::CheckOnly ? std::set<PDFInteger>() : state->getCheckedPages();
            for (const PDFInteger pageIndex : pages)
            {
                if (command == Command::Uncheck)
                {
                    checkedPages.erase(pageIndex);
                }
                else
                {
                    checkedPages.insert(pageIndex);
                }
            }

            // The last call: the page selection follows the checks (Range)
            state->setCheckedPages(std::move(checkedPages));
            break;
        }

        case Command::Recognize:
        {
            // The start runs slots of the parts: this and the workspace are checked after it
            QPointer<PDFAppOcrPageCommands> self(this);
            QPointer<PDFAppOcrWorkspace> guard(workspace);
            const PDFOCRPartOutcome outcome = recognizePages(pages);
            if (!self)
            {
                return;
            }
            m_lastOutcome = outcome;

            // A refusal is told as the confirm button tells it: a transient message of the host (the last call)
            PDFAppToolHost* host = guard && !guard->isShutDown() ? getHost(guard.data()) : nullptr;
            if (host && !outcome.isDone() && !outcome.reason.isEmpty())
            {
                host->showTransientMessage(outcome.reason);
            }
            break;
        }
    }
}

PDFAppToolHost* PDFAppOcrPageCommands::getHost(PDFAppOcrWorkspace* workspace)
{
    // The workspace is a child of the GUI of its tool (PDFAppOcrWorkspace); a workspace without a tool has no host
    const PDFDocumentToolGUI* gui = workspace ? qobject_cast<const PDFDocumentToolGUI*>(workspace->parent()) : nullptr;
    return gui ? gui->getHost() : nullptr;
}

PDFOCRPartOutcome PDFAppOcrPageCommands::recognizePages(const std::set<PDFInteger>& pages)
{
    PDFAppOcrWorkspace* workspace = m_workspace.data();
    if (!workspace || workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    }

    // The chosen pages are recognized, the checked pages stay as the user has them (the last call)
    return workspace->startRecognition(pages);
}

void PDFAppOcrPageCommands::onCheckTriggered()
{
    queue(Command::Check, qobject_cast<const QAction*>(sender()));
}

void PDFAppOcrPageCommands::onUncheckTriggered()
{
    queue(Command::Uncheck, qobject_cast<const QAction*>(sender()));
}

void PDFAppOcrPageCommands::onCheckOnlyTriggered()
{
    queue(Command::CheckOnly, qobject_cast<const QAction*>(sender()));
}

void PDFAppOcrPageCommands::onRecognizeTriggered()
{
    queue(Command::Recognize, qobject_cast<const QAction*>(sender()));
}

void PDFAppOcrPageCommands::queue(Command command, const QAction* action)
{
    if (!action || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Qt reads the menu after QAction::triggered: the work runs from the event loop
    Pending pending;
    pending.command = command;
    pending.pages = getPages(action);
    m_pending.push_back(std::move(pending));
    if (!m_isQueued)
    {
        m_isQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrPageCommands::onQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrPageCommands::onQueued()
{
    m_isQueued = false;
    std::vector<Pending> pending = std::move(m_pending);
    m_pending.clear();

    // Each command emits signals of the state: the commands are re-read after each one
    QPointer<PDFAppOcrPageCommands> self(this);
    for (const Pending& item : pending)
    {
        if (!self)
        {
            return;
        }
        run(item.command, item.pages);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrPageMenu
// -------------------------------------------------------------------------

void PDFAppOcrPageMenu::registerContributions()
{
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::PageRow, std::make_shared<PDFAppOcrPageCheckMenu>());
    PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint::PageRow, std::make_shared<PDFAppOcrPageRecognizeMenu>());
}

std::set<PDFInteger> PDFAppOcrPageMenu::getTargetPages(PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target)
{
    std::set<PDFInteger> pages;
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    if (!state || target.pageIndex < 0 || target.pageIndex >= state->getPageCount())
    {
        return pages;
    }

    // The selected rows of the list, when the row is one of them (bounded by the selection)
    const PDFAppOcrPageSelectionData* data = PDFAppOcrPageSelection::getData(workspace);
    const std::vector<PDFInteger> selection = data ? data->listSelection : std::vector<PDFInteger>();
    if (selection.size() > 1 && std::binary_search(selection.cbegin(), selection.cend(), target.pageIndex))
    {
        for (const PDFInteger pageIndex : selection)
        {
            if (pageIndex >= 0 && pageIndex < state->getPageCount())
            {
                pages.insert(pages.end(), pageIndex);
            }
        }
        return pages;
    }

    pages.insert(target.pageIndex);
    return pages;
}

bool PDFAppOcrPageMenu::canCheck(PDFAppOcrWorkspace* workspace, const std::set<PDFInteger>& pages)
{
    const PDFOCRDocumentState* state = workspace && !workspace->isShutDown() ? workspace->getState() : nullptr;
    if (!state || pages.empty() || state->getActivity() == PDFOCRActivity::Applying)
    {
        return false;
    }

    // Bounded by the pages of the entry
    for (const PDFInteger pageIndex : pages)
    {
        if (pageIndex < 0 || pageIndex >= state->getPageCount() || state->isPageInWork(pageIndex))
        {
            return false;
        }
    }
    return true;
}

bool PDFAppOcrPageMenu::canRecognize(PDFAppOcrWorkspace* workspace, const std::set<PDFInteger>& pages)
{
    return canCheck(workspace, pages) && workspace->isEngineAvailable() && workspace->getState()->getActivity() == PDFOCRActivity::None;
}

// -------------------------------------------------------------------------
// PDFAppOcrPageCheckMenu
// -------------------------------------------------------------------------

int PDFAppOcrPageCheckMenu::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    const std::set<PDFInteger> pages = PDFAppOcrPageMenu::getTargetPages(workspace, target);
    PDFAppOcrPageCommands* commands = pages.empty() ? nullptr : PDFAppOcrPageCommands::get(workspace);
    if (!menu || !commands)
    {
        return 0;
    }

    // Check while a page of the entry is unchecked, else Uncheck (bounded by the pages of the entry)
    const std::set<PDFInteger>& checkedPages = workspace->getState()->getCheckedPages();
    bool isAllChecked = true;
    for (const PDFInteger pageIndex : pages)
    {
        isAllChecked = isAllChecked && checkedPages.count(pageIndex) > 0;
    }

    const bool isOne = pages.size() == 1;
    const bool canCheck = PDFAppOcrPageMenu::canCheck(workspace, pages);

    QAction* toggle = menu->addAction(isAllChecked ? (isOne ? tr("Uncheck this page") : tr("Uncheck the selected pages"))
                                                   : (isOne ? tr("Check this page") : tr("Check the selected pages")));
    toggle->setObjectName(QStringLiteral("ocrPageToggleCheck"));
    toggle->setEnabled(canCheck);
    PDFAppOcrPageCommands::setPages(toggle, pages);
    commands->connectAction(toggle, isAllChecked ? PDFAppOcrPageCommands::Command::Uncheck : PDFAppOcrPageCommands::Command::Check);

    // Frame 11: "Check only this page" (page-current)
    QAction* only = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("page-current")), isOne ? tr("Check only this page") : tr("Check only the selected pages"));
    only->setObjectName(QStringLiteral("ocrPageCheckOnly"));
    only->setEnabled(canCheck);
    PDFAppOcrPageCommands::setPages(only, pages);
    commands->connectAction(only, PDFAppOcrPageCommands::Command::CheckOnly);
    return 2;
}

// -------------------------------------------------------------------------
// PDFAppOcrPageRecognizeMenu
// -------------------------------------------------------------------------

int PDFAppOcrPageRecognizeMenu::populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const
{
    // A start of a recognition belongs to the feature Recognition (hidden while it is not built)
    if (!PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::Recognition))
    {
        return 0;
    }

    const std::set<PDFInteger> pages = PDFAppOcrPageMenu::getTargetPages(workspace, target);
    PDFAppOcrPageCommands* commands = pages.empty() ? nullptr : PDFAppOcrPageCommands::get(workspace);
    if (!menu || !commands)
    {
        return 0;
    }

    QString text;
    if (pages.size() == 1)
    {
        // Frame 11: "Recognize this page again" for a page with a result
        text = workspace->getState()->getResultPages().count(*pages.cbegin()) > 0 ? tr("Recognize this page again") : tr("Recognize this page");
    }
    else
    {
        text = tr("Recognize the %Ln selected pages", nullptr, int(qMin<size_t>(pages.size(), size_t(PDFAppOcrPageCommands::MAXIMUM_PAGES))));
    }

    QAction* recognize = menu->addAction(PDFThemeIcons::getIcon(QStringLiteral("play")), text);
    recognize->setObjectName(QStringLiteral("ocrPageRecognize"));
    recognize->setEnabled(PDFAppOcrPageMenu::canRecognize(workspace, pages));
    PDFAppOcrPageCommands::setPages(recognize, pages);
    commands->connectAction(recognize, PDFAppOcrPageCommands::Command::Recognize);
    return 1;
}

}   // namespace pdf

#include "moc_pdfappocrpagemenu.cpp"
