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

// Edit Content, stage E6, package P62c: the lifetime scenario of the accessibility pass (the contract 9 of
// pdfappeditcontentaccessibility.h, "Lifetime"): contentaccessibility - an announcement queued by a change of the
// selection and of the mode (the victims of the sweep are deleted while it waits in the event loop), typing with the
// input method asked for the rectangle of the caret, then Cancel (the tool closed while typing), a card rebuilt by a
// change of the selection while the focus is in one of its fields, F6 and Shift+F6 while the right panel is hidden in
// the same event, a notice, which appears and is announced. A step, whose part is gone, ends without a failure.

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
#include "pdfapptoolpanelparts.h"
#include "pdfdocumenttoolshell.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_content.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QDir>
#include <QPointer>
#include <QtTest>

/// The steps of the scenario contentaccessibility
class ContentAccessibilityLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentAccessibilityLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;

    static pdf::PDFAppEditContentView* view(const ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        return current ? current->getView() : nullptr;
    }

    /// The document: three pages [0 0 200 200], each with a red rectangle and the text "AB"
    /// of the Type 3 font of the test documents (no system font is asked for)
    static pdf::PDFAppDocumentTab* openDocument(pdftest::AppToolShellFixture& fixture)
    {
        if (!enableTool(fixture))
        {
            return nullptr;
        }

        using D = pdftest::ContentTestDocuments;
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObject font = D::addType3FontObject(&builder, D::Type3Variant::Plain);
        for (int i = 0; i < 3; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = D::addStreamObject(&builder, D::DictionaryEntries(), QByteArrayLiteral("1 0 0 rg 10 10 50 50 re f BT /T3 20 Tf 20 120 Td (AB) Tj ET\n"));
            builder.mergeTo(page, D::createDictionaryObject({ { "Resources", D::createDictionaryObject({ { "Font", D::createDictionaryObject({ { "T3", font } }) } }) },
                                                              { "Contents", contents } }));
        }
        pdf::PDFDocument document = builder.build();
        static int s_documentCounter = 0;
        const QString path = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("ContentAccessibility-%1.pdf").arg(++s_documentCounter));
        if (!pdftest::AppDocumentSamples::write(document, path))
        {
            return nullptr;
        }
        return fixture.open(path);
    }

    /// The first object of the kind on the shown page (not valid = none)
    static pdf::PDFContentNodeReference find(const ToolPagesLifetimeRun& run, pdf::PDFContentNodeKind kind)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const std::vector<pdf::PDFContentNodeReference> nodes = current ? pdftest::ContentTestDocuments::findNodeReferences(current->getContainer(), kind) : std::vector<pdf::PDFContentNodeReference>();
        return nodes.empty() ? pdf::PDFContentNodeReference() : nodes.front();
    }

    /// A change of the selection and of the tool in one event: the announcement waits in the event loop
    static bool queueAnnouncement(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFContentNodeReference rectangle = find(run, pdf::PDFContentNodeKind::Path);
        if (pdf::PDFAppEditContentContext* current = context(run); current && rectangle.isValid())
        {
            current->getSelection()->setNode(rectangle);
        }
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::TEXT));
        }
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateSelectTool();
        }
        Steps::settle();
        return true;
    }

    /// Typing in the text, the rectangle of the caret asked (the input method), a move of the caret
    static bool typeAndAskCaret(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFContentNodeReference text = find(run, pdf::PDFContentNodeKind::TextObject);
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current || !text.isValid())
        {
            return true;
        }
        current->getSelection()->setNode(text);
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->setFocus();
        }
        current = context(run);
        if (current)
        {
            current->getToolController()->activateEditorTool(text);
        }
        Steps::settle();
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->inputMethodQuery(Qt::ImCursorRectangle);
            Steps::key(canvas, Qt::Key_Right);
        }
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->inputMethodQuery(Qt::ImEnabled);
        }
        Steps::settle();
        return true;
    }

    /// The focus in a field of a card, then another selection rebuilds the cards from the event loop
    static bool rebuildCardWithFocus(ToolPagesLifetimeRun& run)
    {
        const pdf::PDFContentNodeReference rectangle = find(run, pdf::PDFContentNodeKind::Path);
        const pdf::PDFContentNodeReference text = find(run, pdf::PDFContentNodeKind::TextObject);
        if (pdf::PDFAppEditContentContext* current = context(run); current && rectangle.isValid())
        {
            current->getSelection()->setNode(rectangle);
        }
        Steps::settle();
        pdf::PDFAppToolGUIContent* tool = gui(run);
        QWidget* stack = tool ? tool->getCardStack() : nullptr;
        const QList<QAbstractSpinBox*> fields = stack ? stack->findChildren<QAbstractSpinBox*>() : QList<QAbstractSpinBox*>();
        for (QAbstractSpinBox* field : fields)
        {
            if (field->isVisible() && field->isEnabled())
            {
                field->setFocus(Qt::TabFocusReason);
                break;
            }
        }
        if (pdf::PDFAppEditContentContext* current = context(run); current && text.isValid())
        {
            current->getSelection()->setNode(text);
        }
        if (QWidget* focus = QApplication::focusWidget())
        {
            Steps::key(focus, Qt::Key_Tab);
        }
        Steps::settle();
        return true;
    }

    /// F6 and Shift+F6 while the right panel is hidden in the same event, then shown again
    static bool regionsWhileHiding(ToolPagesLifetimeRun& run)
    {
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        QPointer<pdf::PDFAppToolSidePanel> panel = shell ? shell->getRightPanel() : nullptr;
        if (pdf::PDFAppEditContentView* canvas = view(run))
        {
            canvas->setFocus();
        }
        if (panel)
        {
            panel->hide();
        }
        if (QWidget* focus = QApplication::focusWidget())
        {
            Steps::key(focus, Qt::Key_F6);
        }
        if (QWidget* focus = QApplication::focusWidget())
        {
            Steps::key(focus, Qt::Key_F6, Qt::ShiftModifier);
        }
        if (panel)
        {
            panel->show();
        }
        Steps::settle();
        return true;
    }

    /// A notice, which appears (announced through the view), then Preview on and off (the announced mode)
    static bool noticeAndPreview(ToolPagesLifetimeRun& run)
    {
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            pdf::PDFAppEditContentNoticeRequest request;
            request.id = QStringLiteral("lifetime-notice");
            request.kind = pdf::PDFAppEditContentNoticeRequest::Kind::Event;
            request.title = QStringLiteral("Title");
            request.text = QStringLiteral("Text");
            current->showNotice(request);
        }
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->setPreviewActive(true);
        }
        Steps::settle();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->setPreviewActive(false);
        }
        Steps::settle();
        return true;
    }
};

/// The scenario contentaccessibility
class ContentAccessibilityLifetimeScenarios
{
public:
    ContentAccessibilityLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentAccessibilityLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario accessibility;
        accessibility.name = QStringLiteral("contentaccessibility");
        accessibility.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        accessibility.openDocument = &H::openDocument;
        accessibility.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::queueAnnouncement);
            steps->push_back(&H::typeAndAskCaret);
            // The tool closed while typing (the input method was asked)
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::rebuildCardWithFocus);
            steps->push_back(&H::regionsWhileHiding);
            steps->push_back(&H::noticeAndPreview);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
        };
        scenarios->push_back(accessibility);
    }
};

void ToolPagesLifetimePackages::registerContentAccessibilityScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentAccessibilityLifetimeScenarios::add(scenarios);
}
