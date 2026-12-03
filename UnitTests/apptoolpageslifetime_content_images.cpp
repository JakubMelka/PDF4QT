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

// The lifetime scenarios of Edit Content, stage E3, package P33 (the tool of the images, the placing, the crop, the
// drop of a file on the canvas, the cards Image and Placing, the picture of the clipboard; zadani_overeni.md 8,
// zadani_gui.md 4.14, 4.16, 4.22). contentimages: a picture of the clipboard pasted (the cards Image and Actions of the
// selected image), the mode of the crop and its Enter, an SVG of the clipboard checked and painted in the worker and
// placed (with its notice), the tool Image with a file of the dialog read in a worker and placed by a click, a change
// of the language while the tool Image holds its file, then Cancel (order (1)) and the tool again.
// contentimagesreading: the tool closes (Cancel, order (1)) while the file of the tool Image is read in a worker, and
// again while the SVG of the clipboard (5000 squares: its job runs some time) is checked and painted in the job of the
// service - the result of the job must never reach the retired service; the sweep closes the tab and ends the
// application after each step and inside of each signal, so also while that job runs. The victims of the sweep are
// deleted inside of any event of a step; a step, whose part is gone, ends without a failure.

#include "apptoolpageslifetime.h"

#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_image.h"
#include "pdfappfiledrop.h"

#include "pdfcontenteditsession.h"
#include "pdfdocumenttool_content.h"

#include <QBuffer>
#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImageWriter>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QtTest>

/// The steps of the scenarios contentimages and contentimagesreading
class ContentImagesLifetimeHelper : public ToolPagesLifetimeContentSteps
{
public:
    ContentImagesLifetimeHelper() = delete;

    using Steps = ToolPagesLifetimeSteps;
    using Service = pdf::PDFAppEditContentImageService;

    /// A PNG of 40 x 20 pixels in the folder of the temporary files of the run (the runner sets it into its work folder)
    static QString writePicture()
    {
        QImage image(40, 20, QImage::Format_RGB32);
        image.fill(qRgb(30, 120, 220));
        const QString path = QDir::temp().absoluteFilePath(QStringLiteral("p33_lifetime_picture.png"));
        QImageWriter(path, "png").write(image);
        return path;
    }

    /// The dialog of the images answers the picture (from the event loop, as the user of the dialog)
    static void answerDialogs()
    {
        const QString path = writePicture();
        pdf::PDFAppFileDialogs::setOpenFilesHandler([path](QWidget*, const QString&) { return QStringList({ path }); });
    }

    /// A picture of another application on the clipboard, Paste (AddImage at the center of the visible part)
    static bool pastePicture(ToolPagesLifetimeRun& run)
    {
        QImage image(40, 20, QImage::Format_RGB32);
        image.fill(Qt::red);
        QGuiApplication::clipboard()->setImage(image);
        Steps::settle();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE));
        }
        Steps::settle();
        return true;
    }

    /// The first image of the page selected (the cards Image and Actions are built from the event loop)
    static bool selectImage(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        const pdf::PDFContentContainerPointer container = current ? current->getContainer() : nullptr;
        if (!container)
        {
            return true;
        }
        for (const pdf::PDFContentNodePointer& child : container->getRoot()->getChildren())
        {
            if (child->getKind() == pdf::PDFContentNodeKind::Image)
            {
                current->getSelection()->setNodes({ pdf::PDFContentNodeReference{ container->getKey(), child->getId() } });
                break;
            }
        }
        Steps::settle();
        return true;
    }

    /// The mode of the crop of the selected image, a part, Enter (CropImage) - the mode ends, the cards follow
    static bool cropImage(ToolPagesLifetimeRun& run)
    {
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current)
        {
            return true;
        }
        current->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_CROP));
        Steps::settle();
        current = context(run);
        if (Service* service = current ? Service::get(current) : nullptr)
        {
            service->setCropPart(QRectF(0.0, 0.0, 0.5, 0.5));
        }
        Steps::settle();
        current = context(run);
        if (current)
        {
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            current->getToolController()->keyPress(&enter);
        }
        Steps::settle();
        return true;
    }

    /// The tool Image: the dialog, the file read in a worker (at most 30 s), then a click at the center of the page
    static bool placeFile(ToolPagesLifetimeRun& run)
    {
        answerDialogs();
        pdf::PDFAppEditContentContext* current = context(run);
        if (!current)
        {
            return true;
        }
        current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::IMAGE));

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 30000)
        {
            Steps::settle();
            current = context(run);
            const Service* service = current ? Service::get(current) : nullptr;
            if (!service || service->hasFile() || !service->isReading())
            {
                break;
            }
        }

        current = context(run);
        pdf::PDFAppEditContentTool* tool = current ? current->getToolController()->getActiveTool() : nullptr;
        if (tool && current->getToolController()->getActiveToolId() == QLatin1String(pdf::PDFAppEditContentToolIds::IMAGE))
        {
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(), QPointF(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            tool->mousePress(&press, QPointF(100.0, 100.0));
        }
        current = context(run);
        tool = current ? current->getToolController()->getActiveTool() : nullptr;
        if (tool && current->getToolController()->getActiveToolId() == QLatin1String(pdf::PDFAppEditContentToolIds::IMAGE))
        {
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(), QPointF(), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            tool->mouseRelease(&release, QPointF(100.0, 100.0));
        }
        Steps::settle();
        return true;
    }

    /// The tool Image holds its file over a change of the language (the cards Image and Placing are built again)
    static bool holdFileOverLanguage(ToolPagesLifetimeRun& run)
    {
        answerDialogs();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::IMAGE));
        }
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 30000)
        {
            Steps::settle();
            pdf::PDFAppEditContentContext* current = context(run);
            const Service* service = current ? Service::get(current) : nullptr;
            if (!service || !service->isReading())
            {
                break;
            }
        }
        switchLanguage();
        return run.window != nullptr;
    }

    /// The tool Image asks for its file; the answer of the dialog comes from the event loop (two rounds), the reading
    /// starts - the next step (Cancel) closes the tool while the worker may still read
    static bool requestFile(ToolPagesLifetimeRun& run)
    {
        answerDialogs();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->getToolController()->activateTool(QString::fromLatin1(pdf::PDFAppEditContentToolIds::IMAGE));
        }
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        return true;
    }

    /// An SVG of another application on the clipboard (image/svg+xml, with an image the check pass leaves out), Paste:
    /// its bytes are read in the worker of the service; \p isWaiting - until the reading ends (at most 30 s: the group
    /// of paths placed, the notice of the left out picture), else the next step comes while the worker reads. The SVG
    /// not waited for has 5000 more squares (the check pass and the render take some tens of milliseconds in a release
    /// build), so that the victims of the next step (the tool closed, the tab closed, the application ended) come while
    /// the job of the SVG still runs, not only after it
    static bool pasteSvg(ToolPagesLifetimeRun& run, bool isWaiting)
    {
        QByteArray squares;
        for (int i = 0; !isWaiting && i < 5000; ++i)
        {
            squares += "<rect x=\"" + QByteArray::number(i % 40) + "\" y=\"" + QByteArray::number((i / 40) % 20) + "\" width=\"1\" height=\"1\"/>";
        }
        QMimeData* mimeData = new QMimeData();
        mimeData->setData(QStringLiteral("image/svg+xml"), QByteArray("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\"><rect width=\"20\" height=\"20\" fill=\"#ff0000\"/>"
                                                                       "<g opacity=\"0.5\"><rect x=\"20\" width=\"10\" height=\"10\"/><rect x=\"30\" width=\"10\" height=\"10\"/></g>") + squares +
                                                            QByteArray("<image href=\"data:,x\" width=\"5\" height=\"5\"/></svg>"));
        QGuiApplication::clipboard()->setMimeData(mimeData);
        Steps::settle();
        if (pdf::PDFAppEditContentContext* current = context(run))
        {
            current->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE));
        }

        QElapsedTimer timer;
        timer.start();
        while (isWaiting && timer.elapsed() < 30000)
        {
            Steps::settle();
            pdf::PDFAppEditContentContext* current = context(run);
            const Service* service = current ? Service::get(current) : nullptr;
            if (!service || !service->isReading())
            {
                break;
            }
        }
        return true;
    }

    static bool pasteSvgAndWait(ToolPagesLifetimeRun& run) { return pasteSvg(run, true); }
    static bool requestSvgPaste(ToolPagesLifetimeRun& run) { return pasteSvg(run, false); }

    /// The handler of the dialog and the clipboard of the scenario are reset
    static bool resetDialogs(ToolPagesLifetimeRun& run)
    {
        Q_UNUSED(run);
        pdf::PDFAppFileDialogs::setOpenFilesHandler(pdf::PDFAppFileDialogs::OpenFilesHandler());
        QGuiApplication::clipboard()->clear();
        Steps::settle();
        return true;
    }
};

/// The scenarios contentimages and contentimagesreading
class ContentImagesLifetimeScenarios
{
public:
    ContentImagesLifetimeScenarios() = delete;

    static void add(std::vector<ToolPagesLifetimeScenario>* scenarios)
    {
        using H = ContentImagesLifetimeHelper;
        using Steps = ToolPagesLifetimeSteps;

        ToolPagesLifetimeScenario images;
        images.name = QStringLiteral("contentimages");
        images.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        images.openDocument = &H::openDocument;
        images.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::pastePicture);
            steps->push_back(&H::selectImage);
            steps->push_back(&H::cropImage);
            steps->push_back(&H::pasteSvgAndWait);
            steps->push_back(&H::placeFile);
            steps->push_back(&H::holdFileOverLanguage);
            // Order (1): the commands of the steps ask the question of the tool
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::resetDialogs);
        };
        scenarios->push_back(images);

        ToolPagesLifetimeScenario reading;
        reading.name = QStringLiteral("contentimagesreading");
        reading.toolId = QString::fromLatin1(pdf::PDFDocumentToolContent::TOOL_ID);
        reading.openDocument = &H::openDocument;
        reading.addSteps = [](std::vector<ToolPagesLifetimeStep>* steps)
        {
            steps->push_back(&Steps::openTool);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::requestFile);
            // Order (1) while the file is read
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
            // Order (1) while the SVG of the clipboard is checked and painted in the worker
            steps->push_back(&H::requestSvgPaste);
            steps->push_back(&H::cancelAndReopen);
            steps->push_back(&H::waitForContainer);
            steps->push_back(&H::resetDialogs);
        };
        scenarios->push_back(reading);
    }
};

void ToolPagesLifetimePackages::registerContentImagesScenarios(std::vector<ToolPagesLifetimeScenario>* scenarios)
{
    ContentImagesLifetimeScenarios::add(scenarios);
}
