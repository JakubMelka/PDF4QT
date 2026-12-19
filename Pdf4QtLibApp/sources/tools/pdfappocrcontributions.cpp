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

#include "pdfappocrcontributions.h"

#include <QBoxLayout>
#include <QChildEvent>
#include <QCoreApplication>
#include <QMenu>
#include <QWidget>

#include <algorithm>
#include <map>

namespace pdf
{

/// The registered contributions
class PDFAppOcrContributionsHelper
{
public:
    PDFAppOcrContributionsHelper() = delete;

    using Menus = std::map<PDFAppOcrMenuPoint, std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>>>;
    using Sections = std::map<PDFAppOcrSectionSlot, std::vector<std::shared_ptr<const PDFAppOcrSectionContribution>>>;
    using Toolbars = std::vector<std::shared_ptr<const PDFAppOcrToolbarContribution>>;
    using Tools = std::vector<std::shared_ptr<const PDFAppOcrToolContribution>>;

    static Tools& getTools()
    {
        static Tools tools;
        return tools;
    }

    static quint64& getGeneration()
    {
        static quint64 generation = 1;
        return generation;
    }

    static Menus& getMenus()
    {
        static Menus menus;
        return menus;
    }

    static Sections& getSections()
    {
        static Sections sections;
        return sections;
    }

    static Toolbars& getToolbars()
    {
        static Toolbars toolbars;
        return toolbars;
    }

    using MoreItems = std::map<PDFAppOcrMoreGroup, std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>>>;

    static MoreItems& getMoreItems()
    {
        static MoreItems items;
        return items;
    }

    /// The groups of "More" under their captions; \returns the number of the actions added
    static int populateMoreGroups(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target)
    {
        // Bounded by the registered items (the items of the frame)
        int total = 0;
        for (const PDFAppOcrMoreGroup group : { PDFAppOcrMoreGroup::Word, PDFAppOcrMoreGroup::Line, PDFAppOcrMoreGroup::Copy, PDFAppOcrMoreGroup::Page })
        {
            QAction* caption = menu->addSection(PDFAppOcrContributions::getMoreGroupText(group, target));
            int added = 0;
            for (const std::shared_ptr<const PDFAppOcrMenuContribution>& item : PDFAppOcrContributions::getMoreItems(group))
            {
                added += item->populate(menu, workspace, target);
            }

            if (added > 0)
            {
                total += added;
            }
            else
            {
                // A group without an item for the target has no caption
                menu->removeAction(caption);
                delete caption;
            }
        }
        return total;
    }

    static bool isMenuBefore(const std::shared_ptr<const PDFAppOcrMenuContribution>& left, const std::shared_ptr<const PDFAppOcrMenuContribution>& right)
    {
        return left->getOrder() < right->getOrder();
    }

    static bool isSectionBefore(const std::shared_ptr<const PDFAppOcrSectionContribution>& left, const std::shared_ptr<const PDFAppOcrSectionContribution>& right)
    {
        return left->getOrder() < right->getOrder();
    }
};

/// The slot of the review page (PDFAppOcrContributions::getReviewSlot): shown while it has a card
/// (a child widget), so an empty slot takes no room of the page
class PDFAppOcrContributionsReviewSlot : public QWidget
{
public:
    explicit PDFAppOcrContributionsReviewSlot(QWidget* parent) :
        QWidget(parent)
    {
        setObjectName(QLatin1String(PDFAppOcrContributions::REVIEW_SLOT_NAME));
        QVBoxLayout* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        setVisible(false);
    }

protected:
    virtual void childEvent(QChildEvent* event) override
    {
        QWidget::childEvent(event);

        // A card came or went (the layout is no widget: only the widgets are counted)
        if (event->added() || event->removed())
        {
            setVisible(!findChildren<QWidget*>(Qt::FindDirectChildrenOnly).isEmpty());
        }
    }
};

PDFAppOcrMenuContribution::~PDFAppOcrMenuContribution() = default;

PDFAppOcrSectionContribution::~PDFAppOcrSectionContribution() = default;

PDFAppOcrToolbarContribution::~PDFAppOcrToolbarContribution() = default;

PDFAppOcrToolContribution::~PDFAppOcrToolContribution() = default;

void PDFAppOcrToolContribution::attachPanel(const PDFAppOcrToolParts& parts) const
{
    Q_UNUSED(parts);
}

void PDFAppOcrContributions::addTool(std::shared_ptr<const PDFAppOcrToolContribution> contribution)
{
    if (contribution)
    {
        PDFAppOcrContributionsHelper::getTools().push_back(std::move(contribution));
    }
}

std::vector<std::shared_ptr<const PDFAppOcrToolContribution>> PDFAppOcrContributions::getTools()
{
    return PDFAppOcrContributionsHelper::getTools();
}

void PDFAppOcrContributions::attachTool(const PDFAppOcrToolParts& parts)
{
    // A copy: a contribution cannot change the registry under the loop
    for (const std::shared_ptr<const PDFAppOcrToolContribution>& contribution : getTools())
    {
        contribution->attach(parts);
    }
}

void PDFAppOcrContributions::attachPanel(const PDFAppOcrToolParts& parts)
{
    for (const std::shared_ptr<const PDFAppOcrToolContribution>& contribution : getTools())
    {
        contribution->attachPanel(parts);
    }
}

quint64 PDFAppOcrContributions::getGeneration()
{
    return PDFAppOcrContributionsHelper::getGeneration();
}

void PDFAppOcrContributions::addMenu(PDFAppOcrMenuPoint point, std::shared_ptr<const PDFAppOcrMenuContribution> contribution)
{
    if (contribution)
    {
        PDFAppOcrContributionsHelper::getMenus()[point].push_back(std::move(contribution));
    }
}

void PDFAppOcrContributions::addMoreItem(PDFAppOcrMoreGroup group, std::shared_ptr<const PDFAppOcrMenuContribution> contribution)
{
    if (contribution)
    {
        PDFAppOcrContributionsHelper::getMoreItems()[group].push_back(std::move(contribution));
    }
}

std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>> PDFAppOcrContributions::getMoreItems(PDFAppOcrMoreGroup group)
{
    std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>> result = PDFAppOcrContributionsHelper::getMoreItems()[group];
    std::stable_sort(result.begin(), result.end(), &PDFAppOcrContributionsHelper::isMenuBefore);
    return result;
}

QString PDFAppOcrContributions::getMoreGroupText(PDFAppOcrMoreGroup group, const PDFAppOcrMenuTarget& target)
{
    switch (group)
    {
        case PDFAppOcrMoreGroup::Word:
            return QCoreApplication::translate("pdf::PDFAppOcrContributions", "WORD");

        case PDFAppOcrMoreGroup::Line:
            return QCoreApplication::translate("pdf::PDFAppOcrContributions", "LINE");

        case PDFAppOcrMoreGroup::Copy:
            return QCoreApplication::translate("pdf::PDFAppOcrContributions", "COPY");

        case PDFAppOcrMoreGroup::Page:
            // Frame convert-ocr-review-more (a word) and -review-context (a line)
            return target.wordId > 0 ? QCoreApplication::translate("pdf::PDFAppOcrContributions", "DICTIONARY AND PAGE")
                                     : QCoreApplication::translate("pdf::PDFAppOcrContributions", "PAGE");
    }

    return QString();
}

QWidget* PDFAppOcrContributions::getReviewSlot(QWidget* reviewPage)
{
    if (!reviewPage)
    {
        return nullptr;
    }

    if (QWidget* slot = reviewPage->findChild<QWidget*>(QLatin1String(REVIEW_SLOT_NAME), Qt::FindDirectChildrenOnly))
    {
        return slot;
    }

    // The first item of the page, whoever asks first
    QWidget* slot = new PDFAppOcrContributionsReviewSlot(reviewPage);
    if (QBoxLayout* layout = qobject_cast<QBoxLayout*>(reviewPage->layout()))
    {
        layout->insertWidget(0, slot);
    }
    return slot;
}

void PDFAppOcrContributions::addSection(PDFAppOcrSectionSlot slot, std::shared_ptr<const PDFAppOcrSectionContribution> contribution)
{
    if (contribution)
    {
        PDFAppOcrContributionsHelper::getSections()[slot].push_back(std::move(contribution));
    }
}

void PDFAppOcrContributions::addToolbar(std::shared_ptr<const PDFAppOcrToolbarContribution> contribution)
{
    if (contribution)
    {
        PDFAppOcrContributionsHelper::getToolbars().push_back(std::move(contribution));
    }
}

std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>> PDFAppOcrContributions::getMenu(PDFAppOcrMenuPoint point)
{
    std::vector<std::shared_ptr<const PDFAppOcrMenuContribution>> result = PDFAppOcrContributionsHelper::getMenus()[point];
    std::stable_sort(result.begin(), result.end(), &PDFAppOcrContributionsHelper::isMenuBefore);
    return result;
}

std::vector<std::shared_ptr<const PDFAppOcrSectionContribution>> PDFAppOcrContributions::getSection(PDFAppOcrSectionSlot slot)
{
    std::vector<std::shared_ptr<const PDFAppOcrSectionContribution>> result = PDFAppOcrContributionsHelper::getSections()[slot];
    std::stable_sort(result.begin(), result.end(), &PDFAppOcrContributionsHelper::isSectionBefore);
    return result;
}

std::vector<std::shared_ptr<const PDFAppOcrToolbarContribution>> PDFAppOcrContributions::getToolbar(PDFAppOcrFeature feature)
{
    std::vector<std::shared_ptr<const PDFAppOcrToolbarContribution>> result;
    for (const std::shared_ptr<const PDFAppOcrToolbarContribution>& contribution : PDFAppOcrContributionsHelper::getToolbars())
    {
        if (contribution->getFeature() == feature)
        {
            result.push_back(contribution);
        }
    }
    return result;
}

int PDFAppOcrContributions::populate(QMenu* menu, PDFAppOcrMenuPoint point, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target)
{
    if (!menu)
    {
        return 0;
    }

    // Bounded by the registered contributions (a few per point)
    int total = 0;
    QAction* pendingSeparator = nullptr;
    for (const std::shared_ptr<const PDFAppOcrMenuContribution>& contribution : getMenu(point))
    {
        if (total > 0 && !pendingSeparator)
        {
            pendingSeparator = menu->addSeparator();
        }

        const int added = contribution->populate(menu, workspace, target);
        if (added > 0)
        {
            total += added;
            pendingSeparator = nullptr;
        }
    }

    // A separator after the last group that added something has nothing to divide
    if (pendingSeparator)
    {
        menu->removeAction(pendingSeparator);
        delete pendingSeparator;
    }

    // "More" has its captioned groups of single items (addMoreItem) after the plain groups
    if (point == PDFAppOcrMenuPoint::More)
    {
        total += PDFAppOcrContributionsHelper::populateMoreGroups(menu, workspace, target);
    }
    return total;
}

void PDFAppOcrContributions::clear()
{
    PDFAppOcrContributionsHelper::getMenus().clear();
    PDFAppOcrContributionsHelper::getMoreItems().clear();
    PDFAppOcrContributionsHelper::getSections().clear();
    PDFAppOcrContributionsHelper::getToolbars().clear();
    PDFAppOcrContributionsHelper::getTools().clear();
    ++PDFAppOcrContributionsHelper::getGeneration();
}

}   // namespace pdf
