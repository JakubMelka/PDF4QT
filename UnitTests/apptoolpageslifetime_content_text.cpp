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

// The lifetime scenario of Edit Content, stage E2, package P22 (text on the canvas: typing, the typing item, the cards
// Text and Glyph; zadani_overeni.md 8, zadani_gui.md 4.14, 4.17): contenttext - typing begins by the editor tool of the
// text (a double click of Select), a key, Undo and a switch of the page in one event, typing again over a change of the
// language (order (3): the parts are built again, typing stays), the menu inside of the text open over the change of
// the language, a size typed into the card Text while typing, a new text by the tool Text, then Cancel (order (1)) and
// the tool again. The victims of the sweep are deleted inside of any event of a step; a step, whose part is gone, ends
// without a failure.

#include "appdocumentfixture.h"
#include "apptoolpageslifetime.h"
#include "contenttestdocuments.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttextedit.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfapptoolgui_content.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"

#include "pdffluentwidgets.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QTimer>
#include <QTranslator>
#include <QtTest>

/// A translator, which is never empty: its installation and its removal send the change of the language
class ContentTextLifetimeTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }
};

/// The steps of the scenario contenttext
class ContentTextLifetimeHelper
{
public:
    ContentTextLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using GUI = pdf::PDFAppToolGUIContent;

    static GUI* gui(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        return shell ? qobject_cast<GUI*>(shell->getGUI()) : nullptr;
    }

    static pdf::PDFAppEditContentContext* context(const ToolPagesLifetimeRun& run)
    {
        GUI* current = gui(run);
        return current ? current->getEditContext() : nullptr;
    }

    static pdf::PDFAppEditContentView* view(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        return current ? current->getView() : nullptr;
    }

    static pdf::PDFAppEditContentTextEditor* editor(const ToolPagesLifetimeRun& run)
    {
        return pdf::PDFAppEditContentTextEditor::get(context(run));
    }

    /// The document of the scenario with the developer switch on: three pages [0 0 200 200], each with the text "AB" of
    /// 20 pt at 20 100 (the simple font of the test documents) and a red square
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (fixture.context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), true).isError() ||
            !pdftest::AppToolShellFixture::waitFor([]() { return pdf::PDFAppToolGUIContent::isContentToolRegistered(); }))
        {
            return nullptr;
        }

        using D = pdftest::ContentTestDocuments;
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = D::addSimpleFontObject(&builder);
        for (int i = 0; i < 3; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("BT /F1 20 Tf 20 100 Td (AB) Tj ET 1 0 0 rg 100 20 50 50 re f\n"));
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "F1", font } }) } }) },
                                                              { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentText-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    static bool waitForContainer(ToolPagesLifetimeRun& run)
    {
        Steps::wait(run, [&run]()
        {
            pdf::PDFAppEditContentContext* current = context(run);
            return !current || current->getContainer();
        });
        Steps::settle();
        return true;
    }

    /// The text object of the shown page (not valid = none)
    static pdf::PDFContentNodeReference findText(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (container)
        {
            for (const pdf::PDFContentNodePointer& child : container->getRoot()->getChildren())
            {
                if (child->getKind() == pdf::PDFContentNodeKind::TextObject)
                {
                    return pdf::PDFContentNodeReference{ container->getKey(), child->getId() };
                }
            }
        }
        return pdf::PDFContentNodeReference();
    }

    /// Typing begins as by a double click of Select: the text selected, its editor tool activated
    static bool beginTyping(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFContentNodeReference text = findText(run);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !text.isValid())
        {
            return true;
        }
        current->getSelection()->setNode(text);
        current = context(run);
        if (current)
        {
            current->getToolController()->activateEditorTool(text);
        }
        Steps::settle();
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->setFocus();
        }
        return true;
    }

    /// A key, Undo of the shell and a switch of the page in one event (zadani_overeni.md 8: "psaní")
    static bool typeUndoAndSwitchPage(ToolPagesLifetimeRun& run)
    {
        Steps::key(view(run), Qt::Key_D);
        Steps::key(view(run), Qt::Key_Z, Qt::ControlModifier);
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->requestPage(1);
        }
        Steps::settle();
        return waitForContainer(run);
    }

    /// Order (3) while typing: the parts are built again, typing and its typing item stay
    static bool changeLanguage(ToolPagesLifetimeRun& run)
    {
        Steps::key(view(run), Qt::Key_A);
        ContentTextLifetimeTranslator translator;
        QCoreApplication::installTranslator(&translator);
        Steps::settle();
        QCoreApplication::removeTranslator(&translator);
        Steps::settle();
        Steps::key(view(run), Qt::Key_B);
        Steps::settle();
        return run.window != nullptr;
    }

    /// The menu inside of the text (a right click on the text) open over a change of the language, then a row
    static bool menuOverLanguage(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentView* canvas = view(run);
        if (canvas)
        {
            QWidget* viewport = canvas->viewport();
            const QPoint position = canvas->mapFromScene(QPointF(25.0, 105.0));
            QContextMenuEvent event(QContextMenuEvent::Mouse, position, viewport->mapToGlobal(position));
            QApplication::sendEvent(viewport, &event);
        }
        Steps::settle();

        ContentTextLifetimeTranslator translator;
        QCoreApplication::installTranslator(&translator);
        Steps::settle();
        QCoreApplication::removeTranslator(&translator);
        Steps::settle();

        pdf::PDFAppEditContentTextEditor* current = editor(run);
        QMenu* menu = current ? current->getMenu() : nullptr;
        if (menu && !menu->actions().isEmpty())
        {
            menu->actions().back()->trigger();
        }
        Steps::settle();
        current = editor(run);
        menu = current ? current->getMenu() : nullptr;
        if (menu)
        {
            menu->close();
        }
        Steps::settle();
        return true;
    }

    /// A size typed into the card Text while typing and confirmed by Enter (the card acts on the selected characters)
    static bool enterSize(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentTextEditor* current = editor(run))
        {
            current->selectAll();
        }
        Steps::settle();
        pdf::PDFDoubleSpinBox* size = run.window ? run.window->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize")) : nullptr;
        if (size)
        {
            size->setFocus();
            QTest::keyClick(size, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClicks(size, QStringLiteral("24"));
            size = run.window ? run.window->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize")) : nullptr;
            if (size)
            {
                QTest::keyClick(size, Qt::Key_Return);
            }
        }
        Steps::settle();
        return true;
    }

    /// FX6 (R10-11, R10-3): a size typed into the card Text and not confirmed, then Esc in the field (the pending value is
    /// committed before typing ends); typing again, then the selection of objects changes (typing ends from the event loop)
    static bool escapeWithPendingSizeAndSelect(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentTextEditor* current = editor(run))
        {
            current->setCaret(0, false);
            current->setCaret(1, true);
        }
        Steps::settle();
        pdf::PDFDoubleSpinBox* size = run.window ? run.window->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize")) : nullptr;
        if (size)
        {
            size->setFocus();
            QTest::keyClick(size, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClicks(size, QStringLiteral("30"));
            size = run.window ? run.window->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentTextSize")) : nullptr;
            if (size)
            {
                QTest::keyClick(size, Qt::Key_Escape);
            }
        }
        Steps::settle();
        beginTyping(run);
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getSelection()->clear();
        }
        Steps::settle();
        return true;
    }

    /// A new text by the tool Text: a click, two characters, Esc
    static bool newText(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current)
        {
            return true;
        }
        current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT));
        Steps::settle();
        pdf::PDFAppEditContentView* canvas = view(run);
        if (canvas)
        {
            canvas->setFocus();
            const QPoint position = canvas->mapFromScene(QPointF(40.0, 160.0));
            QWidget* viewport = canvas->viewport();
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(position), viewport->mapToGlobal(QPointF(position)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(viewport, &press);
        }
        canvas = view(run);
        if (canvas)
        {
            const QPoint position = canvas->mapFromScene(QPointF(40.0, 160.0));
            QWidget* viewport = canvas->viewport();
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(position), viewport->mapToGlobal(QPointF(position)), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(viewport, &release);
        }
        Steps::settle();
        Steps::key(view(run), Qt::Key_A);
        Steps::key(view(run), Qt::Key_B);
        Steps::key(view(run), Qt::Key_Escape);
        Steps::settle();
        return true;
    }

    /// Order (1): Cancel - the shell ends the parts, then the GUI with its context (typing ends without a command); then the
    /// tool opens again
    static bool cancelAndReopen(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolToolbar* toolbar = Steps::toolbar(run);
        if (!toolbar)
        {
            return true;
        }

        QPointer<QTimer> answer = Steps::answerToolQuestionLater(run, QStringLiteral("toolCloseAction"));
        const bool isClicked = Steps::click(toolbar->getCancelButton());
        Steps::wait(run, [&run]() { return gui(run) == nullptr; });
        Steps::settle();
        delete answer.data();
        if (!isClicked || !run.tab || gui(run))
        {
            return true;
        }
        Steps::openTool(run);
        return true;
    }
};

/// The scenario contenttext
class ContentTextLifetimeScenarios
{
public:
    ContentTextLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentTextLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario text;
        text.name = QStringLiteral("contenttext");
        text.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        text.openDocument = &H::openDocument;
        text.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::beginTyping);
            steps->push_back(&H::typeUndoAndSwitchPage);
            steps->push_back(&H::beginTyping);
            steps->push_back(&H::changeLanguage);
            steps->push_back(&H::menuOverLanguage);
            steps->push_back(&H::enterSize);
            steps->push_back(&H::escapeWithPendingSizeAndSelect);
            steps->push_back(&H::newText);
            steps->push_back(&H::beginTyping);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(text);
    }
};

void ToolPagesLifetimePackages::registerContentTextScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentTextLifetimeScenarios::add(scenarios);
}
