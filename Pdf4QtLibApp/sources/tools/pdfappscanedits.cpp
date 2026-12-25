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

#include "pdfappscanedits.h"
#include "pdfappcommandavailability.h"

#include <QGuiApplication>

#include <algorithm>
#include <utility>

namespace pdf
{

PDFAppScanEdits::PDFAppScanEdits(PDFAppScanWorkspace* workspace, QObject* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{

}

PDFAppScanEdits::~PDFAppScanEdits() = default;

QString PDFAppScanEdits::getRefusalReason(Command command) const
{
    if (!m_workspace || m_workspace->isShutDown())
    {
        return PDFAppCommandReasons::notAvailableNow();
    }
    if (m_workspace->getPages().empty())
    {
        return tr("Scan a page first");
    }
    if (command == Command::SelectAll)
    {
        // The selection changes no page
        return QString();
    }
    if (m_workspace->isScanning())
    {
        return tr("The scanner is working");
    }
    if (!m_workspace->isEditable())
    {
        return PDFAppCommandReasons::operationRunning();
    }

    switch (command)
    {
        case Command::Replace:
            return m_workspace->canScan() ? QString() : tr("The scanner is not ready");
        case Command::RemoveBlankPages:
            return getBlankPageCount() > 0 ? QString() : tr("No page is blank");
        case Command::MoveBackward:
            return getMovedPages(false) != m_workspace->getPages() ? QString() : tr("The selected pages are the first ones");
        case Command::MoveForward:
            return getMovedPages(true) != m_workspace->getPages() ? QString() : tr("The selected pages are the last ones");
        case Command::TurnLeft:
        case Command::TurnRight:
        case Command::Remove:
        case Command::SelectAll:
            break;
    }
    return QString();
}

bool PDFAppScanEdits::execute(Command command)
{
    if (!isEnabled(command))
    {
        return false;
    }

    const int selectedCount = int(m_workspace->getSelectedPageIds().size());
    switch (command)
    {
        case Command::TurnLeft:
            return turnPages(false);

        case Command::TurnRight:
            return turnPages(true);

        case Command::Replace:
            return m_workspace->startReplacement(m_workspace->getCurrentPageId());

        case Command::Remove:
            return removePages(m_workspace->getSelectedPageIds(), selectedCount == 1 ? tr("Remove Page") : tr("Remove %Ln Pages", nullptr, selectedCount));

        case Command::RemoveBlankPages:
        {
            std::set<quint64> pageIds;
            for (const PDFAppScanPageItem& item : m_workspace->getPages())
            {
                if (item.page.isBlank())
                {
                    pageIds.insert(item.id);
                }
            }
            return removePages(pageIds, tr("Remove Blank Pages"));
        }

        case Command::MoveBackward:
        case Command::MoveForward:
            return m_workspace->commitPages(getMovedPages(command == Command::MoveForward), selectedCount == 1 ? tr("Move Page") : tr("Move %Ln Pages", nullptr, selectedCount));

        case Command::SelectAll:
        {
            std::set<quint64> pageIds;
            for (const PDFAppScanPageItem& item : m_workspace->getPages())
            {
                pageIds.insert(item.id);
            }
            m_workspace->setSelection(m_workspace->getCurrentPageId(), std::move(pageIds));
            return true;
        }
    }
    return false;
}

bool PDFAppScanEdits::turnPages(bool isRight)
{
    const std::set<quint64>& selectedPageIds = m_workspace->getSelectedPageIds();
    const int count = int(selectedPageIds.size());
    std::vector<PDFAppScanPageItem> pages = m_workspace->getPages();
    for (PDFAppScanPageItem& item : pages)
    {
        if (selectedPageIds.contains(item.id))
        {
            item.turn = isRight ? getPageRotationRotatedRight(item.turn) : getPageRotationRotatedLeft(item.turn);
        }
    }

    QString stepText;
    if (count == 1)
    {
        stepText = isRight ? tr("Turn Page Right") : tr("Turn Page Left");
    }
    else
    {
        stepText = isRight ? tr("Turn %Ln Pages Right", nullptr, count) : tr("Turn %Ln Pages Left", nullptr, count);
    }
    return m_workspace->commitPages(std::move(pages), stepText);
}

bool PDFAppScanEdits::removePages(const std::set<quint64>& removedPageIds, const QString& stepText)
{
    // The next page becomes the current one, after the last page the one before it: the selection moves first, so the
    // canvas and the list never jump to the first page in between. A copy: the caller may give the selection itself.
    const std::set<quint64> pageIds = removedPageIds;
    quint64 newPageId = m_workspace->getCurrentPageId();
    std::set<quint64> selection;
    if (pageIds.contains(newPageId))
    {
        const int currentIndex = m_workspace->getPageIndex(newPageId);
        newPageId = 0;
        const std::vector<PDFAppScanPageItem>& pages = m_workspace->getPages();
        for (int i = 0; i < int(pages.size()); ++i)
        {
            const quint64 pageId = pages[size_t(i)].id;
            if (!pageIds.contains(pageId))
            {
                newPageId = pageId;
                if (i > currentIndex)
                {
                    break;
                }
            }
        }
    }
    for (const quint64 pageId : m_workspace->getSelectedPageIds())
    {
        if (!pageIds.contains(pageId))
        {
            selection.insert(pageId);
        }
    }

    QPointer<PDFAppScanEdits> self(this);
    if (newPageId != 0)
    {
        m_workspace->setSelection(newPageId, std::move(selection));
        if (!self || !m_workspace)
        {
            return false;
        }
    }

    std::vector<PDFAppScanPageItem> pages;
    for (const PDFAppScanPageItem& item : m_workspace->getPages())
    {
        if (!pageIds.contains(item.id))
        {
            pages.push_back(item);
        }
    }
    return m_workspace->commitPages(std::move(pages), stepText);
}

std::vector<PDFAppScanPageItem> PDFAppScanEdits::getMovedPages(bool isForward) const
{
    std::vector<PDFAppScanPageItem> pages = m_workspace->getPages();
    const std::set<quint64>& selectedPageIds = m_workspace->getSelectedPageIds();
    const int count = int(pages.size());
    for (int i = 1; i < count; ++i)
    {
        // From the edge, to which the pages go: a selected page changes its place with the page before it, unless
        // that one is selected (and could not move)
        const size_t index = size_t(isForward ? count - 1 - i : i);
        const size_t target = isForward ? index + 1 : index - 1;
        if (selectedPageIds.contains(pages[index].id) && !selectedPageIds.contains(pages[target].id))
        {
            std::swap(pages[index], pages[target]);
        }
    }
    return pages;
}

bool PDFAppScanEdits::movePages(const std::set<quint64>& pageIds, int targetIndex)
{
    if (!m_workspace || !m_workspace->isEditable())
    {
        return false;
    }

    const std::vector<PDFAppScanPageItem>& oldPages = m_workspace->getPages();
    std::vector<PDFAppScanPageItem> before;
    std::vector<PDFAppScanPageItem> moved;
    std::vector<PDFAppScanPageItem> after;
    for (int i = 0; i < int(oldPages.size()); ++i)
    {
        const PDFAppScanPageItem& item = oldPages[size_t(i)];
        std::vector<PDFAppScanPageItem>& part = pageIds.contains(item.id) ? moved : (i < targetIndex ? before : after);
        part.push_back(item);
    }

    const int movedCount = int(moved.size());
    std::vector<PDFAppScanPageItem> pages = std::move(before);
    pages.insert(pages.end(), moved.cbegin(), moved.cend());
    pages.insert(pages.end(), after.cbegin(), after.cend());
    return m_workspace->commitPages(std::move(pages), movedCount == 1 ? tr("Move Page") : tr("Move %Ln Pages", nullptr, movedCount));
}

int PDFAppScanEdits::getBlankPageCount() const
{
    int count = 0;
    if (m_workspace)
    {
        for (const PDFAppScanPageItem& item : m_workspace->getPages())
        {
            count += item.page.isBlank() ? 1 : 0;
        }
    }
    return count;
}

std::vector<PDFAppToolKeyGroup> PDFAppScanEdits::getKeyGroups() const
{
    constexpr int NAVIGATION = -1;
    PDFAppToolKeyGroup group(tr("On the scanned pages"), tr("Click a page on the left first"), PDFAppToolKeyGroup::Place::Part);
    group.add(NAVIGATION, tr("Select the next page in this direction"), PDFAppToolKey::getArrows());
    group.add(NAVIGATION, tr("Select the first or the last page"), { QKeySequence(Qt::Key_Home), QKeySequence(Qt::Key_End) });
    group.add(NAVIGATION, tr("Select a page a screen up or down"), { QKeySequence(Qt::Key_PageUp), QKeySequence(Qt::Key_PageDown) });
    group.add(NAVIGATION, tr("Select more pages"), PDFAppToolKey::getArrows(Qt::ShiftModifier));
    group.add(NAVIGATION, tr("Select to the start or end"), { QKeySequence(Qt::SHIFT | Qt::Key_Home), QKeySequence(Qt::SHIFT | Qt::Key_End) });
    group.add(NAVIGATION, tr("Move only the focus"), PDFAppToolKey::getArrows(Qt::ControlModifier));
    group.add(NAVIGATION, tr("Select the page with the focus or take it out"), { QKeySequence(Qt::CTRL | Qt::Key_Space) });
    if (!m_workspace || m_workspace->getPages().empty())
    {
        group.setUnavailable(tr("Scan a page first"));
    }

    // The order goes from the leading edge: right to left the left arrow goes on. The keys of the move are those of
    // Images to PDF and of the pages of Merge, the turn those of Manage Pages (Images to PDF has no key for it).
    const bool isRightToLeft = QGuiApplication::isRightToLeft();
    const QKeySequence altLeft(Qt::ALT | Qt::Key_Left);
    const QKeySequence altRight(Qt::ALT | Qt::Key_Right);
    group.add(int(Command::SelectAll), tr("Select all pages"), { QKeySequence(Qt::CTRL | Qt::Key_A) });
    group.add(int(Command::MoveBackward), tr("Move the pages one place back"), { isRightToLeft ? altRight : altLeft, QKeySequence(Qt::ALT | Qt::Key_Up) });
    group.add(int(Command::MoveForward), tr("Move the pages one place forward"), { isRightToLeft ? altLeft : altRight, QKeySequence(Qt::ALT | Qt::Key_Down) });
    group.add(int(Command::TurnLeft), tr("Turn the pages left"), { QKeySequence(Qt::SHIFT | Qt::Key_F4) });
    group.add(int(Command::TurnRight), tr("Turn the pages right"), { QKeySequence(Qt::Key_F4) });
    group.add(int(Command::Remove), tr("Remove the pages"), { QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace) });
    for (PDFAppToolKey& key : group.keys)
    {
        if (key.id != NAVIGATION)
        {
            const QString reason = getRefusalReason(Command(key.id));
            key.setAvailable(reason.isEmpty(), reason);
        }
    }
    return { std::move(group) };
}

}   // namespace pdf

#include "moc_pdfappscanedits.cpp"
