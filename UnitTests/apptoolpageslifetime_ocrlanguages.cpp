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

// The lifetime scenario of the language manager (joint stage O5 + O6 + O8, package LANG): over Recognize Text the
// manager of the window is opened, a model of the catalog is downloaded through the network of the test (a body that
// never ends until it is canceled), Close asks the question of frame 121 and "Continue Downloading" keeps the dialog,
// Close with "Cancel Downloads and Close" ends the downloads and the dialog; then the manager is opened and downloads
// again and the tool is closed under the open dialog: the dialog goes with the tool that asked for it, the download of
// the runtime goes on (ocrlanguages). The network of the test is a child of the runtime (it dies after the model
// manager, which aborts its replies); the model folders are folders of the fixture. Nothing is recognized, nothing
// reaches the network.

#include "apptoolpageslifetime.h"
#include "ocrlanguagestestnetwork.h"
#include "testocrengine.h"

#include "pdfappcontext.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappmainwindow.h"
#include "pdfappocrlanguagemanager.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptooltoolbar.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttoolshell.h"
#include "pdfsettingdefinitions.h"

#include "pdfocrengine.h"
#include "pdfocrruntime.h"

#include <QtTest>
#include <QPushButton>

/// Helpers of the scenario of the language manager
class OcrLanguagesLifetimeHelper
{
public:
    OcrLanguagesLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using Dialog = pdf::PDFAppOcrLanguageManagerDialog;

    static pdf::PDFOCRRuntime* runtime(const ToolPagesLifetimeRun& run)
    {
        return run.fixture && run.fixture->context ? run.fixture->context->getOcrRuntime() : nullptr;
    }

    /// The dialog of the window of the run, nullptr = none
    static Dialog* dialog(const ToolPagesLifetimeRun& run)
    {
        return run.window ? run.window->findChild<Dialog*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
    }

    /// The first model of the catalog that is not installed (the bundled catalog of the application)
    static QString findModel(const pdf::PDFOCRRuntime* current)
    {
        for (const pdf::PDFOCRModelInfo& model : current->getModelManager()->getModels())
        {
            if (model.state == pdf::PDFOCRModelState::Available && !model.isOrientationData())
            {
                return model.id;
            }
        }
        return QString();
    }

    /// The model folders of the fixture, the network of the test, the test engine, then the tool
    static bool openTool(ToolPagesLifetimeRun& run)
    {
        pdf::PDFOCRRuntime* current = runtime(run);
        if (!current || current->setModelDirectories(run.fixture->path(QStringLiteral("ocr-models-user")), run.fixture->path(QStringLiteral("ocr-models-built-in"))) != pdf::PDFOCRRuntimeRefusal::None ||
            !Steps::wait(run, [current]() { return current->isModelListReady() && !current->isModelRefreshRunning(); }))
        {
            return false;
        }

        // Every model of the catalog answers a body that never ends (no address reaches the network)
        // (the network of the test has no Q_OBJECT: found as a QNetworkAccessManager by its name)
        pdftest::OcrTestNetwork* network = static_cast<pdftest::OcrTestNetwork*>(current->findChild<QNetworkAccessManager*>(QStringLiteral("ocrLanguagesTestNetwork"), Qt::FindDirectChildrenOnly));
        if (!network)
        {
            network = new pdftest::OcrTestNetwork(current);
            network->setObjectName(QStringLiteral("ocrLanguagesTestNetwork"));
            current->setNetworkAccessManager(network);
        }
        pdftest::OcrTestResponse response;
        response.kind = pdftest::OcrTestResponse::Kind::Endless;
        response.body = QByteArray(100, 'x');
        for (const pdf::PDFOCRCatalogEntry& entry : current->getModelManager()->getCatalog().entries)
        {
            network->setResponse(QUrl(entry.url), response);
        }

        static const std::shared_ptr<pdftest::TestOcrEngineFactory> engine = std::make_shared<pdftest::TestOcrEngineFactory>();
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);

        const bool isOpen = Steps::openTool(run);
        Steps::settle();
        return isOpen && current->hasLanguageManager();
    }

    /// The manager of the window, opened for the tool
    static bool openManager(ToolPagesLifetimeRun& run)
    {
        pdf::PDFOCRRuntime* current = runtime(run);
        pdf::PDFDocumentToolShell* shell = Steps::shell(run);
        if (!current || !shell)
        {
            return false;
        }

        pdf::PDFOCRLanguageManagerRequest request;
        request.engineId = QStringLiteral("tesseract");
        request.modelIds = QStringList({ findModel(current) });
        request.requester = shell;
        const bool isOpen = current->openLanguageManager(request);
        Steps::settle();
        return isOpen && dialog(run);
    }

    /// Download of the selected model: the question of frame 120 and its Download button
    static bool download(ToolPagesLifetimeRun& run)
    {
        QPointer<Dialog> current = dialog(run);
        if (!current || !Steps::click(current->getDownloadButton()))
        {
            return false;
        }
        Steps::settle();
        QPointer<pdf::PDFAppDocumentChoiceDialog> question = current ? current->getQuestion() : nullptr;
        if (!question || !Steps::click(question->getChoiceButton(pdf::PDFAppDocumentChoice::Save)))
        {
            return false;
        }
        pdf::PDFOCRRuntime* currentRuntime = runtime(run);
        const bool isDownloading = Steps::wait(run, [currentRuntime]() { return !currentRuntime || currentRuntime->isDownloading(); });
        Steps::settle();
        return isDownloading;
    }

    /// Close while it downloads: the question of frame 121, "Continue Downloading"
    static bool closeAndContinue(ToolPagesLifetimeRun& run)
    {
        QPointer<Dialog> current = dialog(run);
        if (!current || !Steps::click(current->getCloseButton()))
        {
            return false;
        }
        Steps::settle();
        QPointer<pdf::PDFAppDocumentChoiceDialog> question = current ? current->getQuestion() : nullptr;
        const bool isAnswered = question && Steps::click(question->getChoiceButton(pdf::PDFAppDocumentChoice::Keep));
        Steps::settle();
        return isAnswered && current;
    }

    /// The tool is closed (its Cancel) under the open dialog: the dialog goes with it, the download goes on
    static bool closeTool(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppToolToolbar* toolbar = Steps::toolbar(run);
        const bool isClicked = toolbar && Steps::click(toolbar->getCancelButton());
        Steps::wait(run, [&run]() { return !Steps::shell(run); });
        Steps::settle();
        pdf::PDFOCRRuntime* currentRuntime = runtime(run);
        return isClicked && !dialog(run) && (!currentRuntime || currentRuntime->isDownloading());
    }

    /// Close with "Cancel Downloads and Close": the downloads end, the dialog is retired
    static bool closeAndCancel(ToolPagesLifetimeRun& run)
    {
        QPointer<Dialog> current = dialog(run);
        if (!current || !Steps::click(current->getCloseButton()))
        {
            return false;
        }
        Steps::settle();
        QPointer<pdf::PDFAppDocumentChoiceDialog> question = current ? current->getQuestion() : nullptr;
        const bool isAnswered = question && Steps::click(question->getChoiceButton(pdf::PDFAppDocumentChoice::Stop));
        Steps::settle();
        pdf::PDFOCRRuntime* currentRuntime = runtime(run);
        return isAnswered && !current && (!currentRuntime || !currentRuntime->isDownloading());
    }
};

void ToolPagesLifetimePackages::registerOcrLanguagesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    using H = OcrLanguagesLifetimeHelper;

    ToolPagesLifetimeScenario languages;
    languages.name = QStringLiteral("ocrlanguages");
    languages.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    languages.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
    {
        steps->push_back(&H::openTool);
        steps->push_back(&H::openManager);
        steps->push_back(&H::download);
        steps->push_back(&H::closeAndContinue);
        steps->push_back(&H::closeAndCancel);
        steps->push_back(&H::openManager);
        steps->push_back(&H::download);
        steps->push_back(&H::closeTool);
    };
    scenarios->push_back(languages);
}
