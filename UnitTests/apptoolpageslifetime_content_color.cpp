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

// The lifetime scenarios of Edit Content, stage E4 (the card Fill and stroke of every color space, the card Print
// production; zadani_overeni.md 8, zadani_gui.md 4.14). The names of the scenarios begin with "contentcolor" (unique
// among all scenarios, no '-'):
//  - contentcolor: a path of a profile selected, a component typed and not confirmed over a change of the language
//    (the card is built again, the GUI commits the value first), a spot color chosen from the menu of the space, a
//    conversion into DeviceRGB with its notice and Undo, the swatch row by the keyboard (an arrow, Space), the card Print
//    production expanded and its Overprint fill clicked, then Cancel (order (1)) and the tool again;
//  - contentcolormenu: the menu of the color space opened (by the key Down on the closed combo) and the tool closed with
//    it open (Cancel), then the tool again.
// The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends without a failure.

#include "appdocumentfixture.h"
#include "apptoolpageslifetime.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfapptoolgui_content.h"

#include "pdfcomponentbuttons.h"
#include "pdfcomponentsections.h"
#include "pdffluentwidgets.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QPointer>
#include <QtTest>

/// The steps of the scenarios contentcolor and contentcolormenu
class ContentColorLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentColorLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using D = pdftest::ContentTestDocuments;

    /// The bytes of an ICC profile with only the tag 'desc' (ICC.1, version 2)
    static QByteArray iccProfile()
    {
        QByteArray data(128, '\0');
        const QByteArray text("Test profile", 13);
        data += QByteArray("\x00\x00\x00\x01", 4);
        data += QByteArray("desc") + QByteArray("\x00\x00\x00\x90", 4) + QByteArray("\x00\x00\x00\x19", 4);
        data += QByteArray("desc") + QByteArray(4, '\0') + QByteArray("\x00\x00\x00\x0D", 4) + text;
        return data;
    }

    /// The document of the scenarios with the developer switch on: three pages [0 0 200 200], each with a path of the
    /// profile /ICB and a DeviceRGB path, the resources /ICB (ICCBased, /N 3) and /SP (a Separation of DeviceCMYK)
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject profile = D::addObject(&builder, D::createArrayObject({ pdf::PDFObject::createName("ICCBased"),
                                                                                     D::addStreamObject(&builder, { { "N", pdf::PDFObject::createInteger(3) } }, iccProfile()) }));
        const pdf::PDFObject separation = D::createArrayObject({ pdf::PDFObject::createName("Separation"), pdf::PDFObject::createName("Spot"), pdf::PDFObject::createName("DeviceCMYK"),
                                                                 D::createDictionaryObject({ { "FunctionType", pdf::PDFObject::createInteger(2) },
                                                                                            { "Domain", D::createIntegerArrayObject({ 0, 1 }) },
                                                                                            { "C0", D::createIntegerArrayObject({ 0, 0, 0, 0 }) },
                                                                                            { "C1", D::createIntegerArrayObject({ 0, 1, 1, 0 }) },
                                                                                            { "N", pdf::PDFObject::createInteger(1) } }) });
        for (int i = 0; i < 3; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("/ICB cs 0.25 0.5 0.75 scn 20 20 40 40 re f 0 0 1 rg 100 20 40 40 re f\n"));
            const pdf::PDFObject resources = D::createDictionaryObject({ { "ColorSpace", D::createDictionaryObject({ { "ICB", profile }, { "SP", separation } }) } });
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", resources }, { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentColor-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    static pdf::PDFAppEditContentCardStack* stack(const ToolPagesLifetimeRun& run)
    {
        return run.window ? run.window->findChild<pdf::PDFAppEditContentCardStack*>() : nullptr;
    }

    template<typename T>
    static T* find(const ToolPagesLifetimeRun& run, const char* objectName)
    {
        pdf::PDFAppEditContentCardStack* cards = stack(run);
        return cards ? cards->findChild<T*>(QLatin1String(objectName)) : nullptr;
    }

    /// The first path of the page (of the profile) selected
    static bool selectPath(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!container)
        {
            return true;
        }

        for (const pdf::PDFContentNodePointer& child : container->getRoot()->getChildren())
        {
            if (child->getKind() == pdf::PDFContentNodeKind::Path)
            {
                current->getSelection()->setNode(pdf::PDFContentNodeReference{ container->getKey(), child->getId() });
                break;
            }
        }
        Steps::settle();
        return true;
    }

    /// A component typed and not confirmed, then a change of the language (order (3)): the GUI commits the pending value,
    /// the shell builds the stack again
    static bool typeOverLanguage(ToolPagesLifetimeRun& run)
    {
        pdf::PDFDoubleSpinBox* field = find<pdf::PDFDoubleSpinBox>(run, "editContentFillValue1");
        if (field)
        {
            field->setFocus();
            QTest::keyClick(field, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClicks(field, QStringLiteral("60"));
        }

        switchLanguage();
        return run.window != nullptr;
    }

    /// An item of the combo box of the fill chosen as the user does (activated)
    static void chooseSpace(ToolPagesLifetimeRun& run, const QString& text)
    {
        QPointer<pdf::PDFComboBox> space = find<pdf::PDFComboBox>(run, "editContentFillSpace");
        const int index = space ? space->findText(text) : -1;
        if (index >= 0)
        {
            space->setCurrentIndex(index);
            if (space)
            {
                Q_EMIT space->activated(index);
            }
        }
        Steps::settle();
    }

    /// The spot color of the menu (SetColor of the tint 1.00)
    static bool chooseSpot(ToolPagesLifetimeRun& run)
    {
        chooseSpace(run, QStringLiteral("Spot"));
        return true;
    }

    /// DeviceRGB (ConvertColor with its notice), then Undo
    static bool convertAndUndo(ToolPagesLifetimeRun& run)
    {
        chooseSpace(run, QStringLiteral("DeviceRGB"));
        pdf::PDFAppEditContentContext* current = context(run);
        if (current && current->getSession())
        {
            current->getSession()->undo();
        }
        Steps::settle();
        return true;
    }

    /// The swatch row by the keyboard: the focus on the first swatch, an arrow (the focus only), Space (one command)
    static bool swatchesByKeyboard(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFColorSwatch> swatch = find<pdf::PDFColorSwatch>(run, "editContentFillSwatch0");
        if (swatch)
        {
            swatch->setFocus();
            QTest::keyClick(swatch, Qt::Key_Right);
        }
        QPointer<QWidget> focus = QApplication::focusWidget();
        if (focus && qobject_cast<pdf::PDFColorSwatch*>(focus.data()))
        {
            QTest::keyClick(focus, Qt::Key_Space);
        }
        Steps::settle();
        return true;
    }

    /// The card Print production expanded, its Overprint fill clicked (one SetProduction)
    static bool clickOverprint(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentCardStack* cards = stack(run);
        pdf::PDFAppEditContentCard* card = cards ? cards->getCard(QLatin1String(pdf::PDFAppEditContentCardIds::PRINT_PRODUCTION)) : nullptr;
        if (card && !card->getSections().empty() && card->getSections().front())
        {
            card->getSections().front()->setExpanded(true);
        }
        Steps::settle();
        Steps::click(find<QCheckBox>(run, "editContentOverprintFill"));
        Steps::settle();
        return true;
    }

    /// The popup of the combo box of the color space opened (the menu of the frame -menus-color-space) by the key Down on
    /// the closed combo (the filter of the card opens the list, R21-5)
    static bool openSpaceMenu(ToolPagesLifetimeRun& run)
    {
        QPointer<pdf::PDFComboBox> space = find<pdf::PDFComboBox>(run, "editContentFillSpace");
        if (space)
        {
            space->setFocus();
        }
        if (space)
        {
            QTest::keyClick(space, Qt::Key_Down);
        }
        QCoreApplication::processEvents();
        return true;
    }
};

/// The scenarios contentcolor and contentcolormenu
class ContentColorLifetimeScenarios
{
public:
    ContentColorLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentColorLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario color;
        color.name = QStringLiteral("contentcolor");
        color.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        color.openDocument = &H::openDocument;
        color.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::selectPath);
            steps->push_back(&H::typeOverLanguage);
            steps->push_back(&H::selectPath);
            steps->push_back(&H::chooseSpot);
            steps->push_back(&H::convertAndUndo);
            steps->push_back(&H::swatchesByKeyboard);
            steps->push_back(&H::clickOverprint);
            // Order (1): the commands of the steps ask the question of the tool
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(color);

        ToolPagesLifetimeScenario menu;
        menu.name = QStringLiteral("contentcolormenu");
        menu.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        menu.openDocument = &H::openDocument;
        menu.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::selectPath);
            steps->push_back(&H::openSpaceMenu);
            // The tool closed with the menu open (Cancel; no command was made)
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(menu);
    }
};

void ToolPagesLifetimePackages::registerContentColorScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentColorLifetimeScenarios::add(scenarios);
}
