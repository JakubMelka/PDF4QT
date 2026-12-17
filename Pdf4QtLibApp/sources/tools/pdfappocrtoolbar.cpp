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

#include "pdfappocrtoolbar.h"
#include "pdfappdocumenttoolbar.h"
#include "pdfappocrlanguagesmenu.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolpanelbuilder.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolgui.h"

#include <QHBoxLayout>
#include <QToolButton>

namespace pdf
{

PDFAppOcrToolbarPart::PDFAppOcrToolbarPart(PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace, QWidget* parent) :
    BaseClass(parent),
    m_workspace(workspace)
{
    setObjectName(QStringLiteral("ocrActions"));

    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(PDFAppToolPanelBuilder::ACTION_GAP);

    bool hasShownButton = false;
    for (const PDFAppOcrFeature feature : getButtonFeatures())
    {
        const bool isShown = PDFAppOcrFeatures::isBuilt(feature);

        // Dividers between 5|6, 6|7, 7|8 of the frame: "Project" and "Export" share a group
        if (feature != PDFAppOcrFeature::LanguagesMenu && feature != PDFAppOcrFeature::ExportMenu)
        {
            PDFAppToolbarDivider* divider = new PDFAppToolbarDivider(Qt::Vertical, 20, 6, PDFThemeColors::BorderSeparator, this);
            divider->setVisible(isShown && hasShownButton);
            layout->addWidget(divider);
            m_dividers[feature] = divider;
        }

        const QString text = getButtonText(feature);
        QToolButton* button = PDFAppDocumentToolbar::createToolbarMenuButton(QStringLiteral("ocrAction-") + QString::fromLatin1(PDFAppOcrFeatures::getName(feature)),
                                                                             getButtonIconName(feature), this);
        button->setText(text);
        button->setToolTip(text);
        button->setAccessibleName(text);
        button->setProperty(PDFAppToolToolbar::NARROW_FIRST_PROPERTY, true);
        layout->addWidget(button);
        m_buttons[feature] = button;

        // The rule of the hidden controls
        PDFAppOcrFeatures::apply(button, feature);
        hasShownButton = hasShownButton || isShown;

        // The stage of the button gives it its panel and its states
        for (const std::shared_ptr<const PDFAppOcrToolbarContribution>& contribution : PDFAppOcrContributions::getToolbar(feature))
        {
            contribution->attach(button, gui, workspace);
        }
    }

    // The menus of the contribution points: plain buttons, the menu is opened under them
    if (QToolButton* project = getButton(PDFAppOcrFeature::ProjectMenu))
    {
        project->setCheckable(false);
        connect(project, &QToolButton::clicked, this, &PDFAppOcrToolbarPart::onProjectClicked);
    }
    if (QToolButton* exportButton = getButton(PDFAppOcrFeature::ExportMenu))
    {
        exportButton->setCheckable(false);
        connect(exportButton, &QToolButton::clicked, this, &PDFAppOcrToolbarPart::onExportClicked);
    }
}

PDFAppOcrToolbarPart::~PDFAppOcrToolbarPart()
{

}

void PDFAppOcrToolbarPart::registerPart()
{
    // Stage O2: the languages button with its panel (View is the canvas part's; Regions, Project and
    // Export belong to stage O4)
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::LanguagesMenu, true);
    PDFAppOcrContributions::addToolbar(std::make_shared<PDFAppOcrLanguagesContribution>());
}

const std::vector<PDFAppOcrFeature>& PDFAppOcrToolbarPart::getButtonFeatures()
{
    static const std::vector<PDFAppOcrFeature> features =
    {
        PDFAppOcrFeature::LanguagesMenu,
        PDFAppOcrFeature::RegionsMenu,
        PDFAppOcrFeature::ViewMenu,
        PDFAppOcrFeature::ProjectMenu,
        PDFAppOcrFeature::ExportMenu
    };
    return features;
}

bool PDFAppOcrToolbarPart::hasBuiltButton()
{
    for (const PDFAppOcrFeature feature : getButtonFeatures())
    {
        if (PDFAppOcrFeatures::isBuilt(feature))
        {
            return true;
        }
    }
    return false;
}

QString PDFAppOcrToolbarPart::getButtonText(PDFAppOcrFeature feature)
{
    switch (feature)
    {
        case PDFAppOcrFeature::RegionsMenu:
            return tr("Regions");

        case PDFAppOcrFeature::ViewMenu:
            return tr("View");

        case PDFAppOcrFeature::ProjectMenu:
            return tr("Project");

        case PDFAppOcrFeature::ExportMenu:
            return tr("Export");

        default:
            break;
    }
    return QString();
}

QString PDFAppOcrToolbarPart::getButtonIconName(PDFAppOcrFeature feature)
{
    switch (feature)
    {
        case PDFAppOcrFeature::LanguagesMenu:
            return QStringLiteral("languages");

        case PDFAppOcrFeature::RegionsMenu:
            return QStringLiteral("regions");

        case PDFAppOcrFeature::ViewMenu:
            return QStringLiteral("view-split");

        case PDFAppOcrFeature::ProjectMenu:
            return QStringLiteral("ocr-project");

        case PDFAppOcrFeature::ExportMenu:
            return QStringLiteral("export");

        default:
            break;
    }
    return QString();
}

QToolButton* PDFAppOcrToolbarPart::getButton(PDFAppOcrFeature feature) const
{
    auto it = m_buttons.find(feature);
    return it != m_buttons.cend() ? it->second.data() : nullptr;
}

QWidget* PDFAppOcrToolbarPart::getDivider(PDFAppOcrFeature feature) const
{
    auto it = m_dividers.find(feature);
    return it != m_dividers.cend() ? it->second.data() : nullptr;
}

void PDFAppOcrToolbarPart::onProjectClicked()
{
    openButtonMenu(PDFAppOcrMenuPoint::Project, PDFAppOcrFeature::ProjectMenu);
}

void PDFAppOcrToolbarPart::onExportClicked()
{
    openButtonMenu(PDFAppOcrMenuPoint::Export, PDFAppOcrFeature::ExportMenu);
}

void PDFAppOcrToolbarPart::openButtonMenu(PDFAppOcrMenuPoint point, PDFAppOcrFeature feature)
{
    QToolButton* button = getButton(feature);
    if (!button || !m_workspace || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Under the button, at its leading edge; nothing waits for the menu
    PDFAppOcrMenuTarget target;
    target.pageIndex = m_workspace->getCurrentPage();
    const QPoint corner = button->layoutDirection() == Qt::RightToLeft ? button->rect().bottomRight() : button->rect().bottomLeft();
    m_workspace->openMenu(point, target, button->mapToGlobal(corner), button);
}

}   // namespace pdf

#include "moc_pdfappocrtoolbar.cpp"
