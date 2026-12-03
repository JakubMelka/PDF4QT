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

// Edit Content, stage E3, package P33, the GUI (zadani_gui.md 4.16, 4.22, 4.27): the tool Image with its dialog, the
// reading of the file and the placement, the mode of the crop, the actions of an image, the drop of a file and of a
// picture onto the canvas, the paste of a picture of the clipboard (pdfappeditcontenttools_image.*,
// pdfappeditcontentcards_image.*, pdfappeditcontentclipboard.cpp). The rows test the values of the tools
// (getSelectionInfo, the status, the cards of the modes) and the commands they execute; the expected contents are
// worked out by hand from the size of the picture (72 dpi without a resolution) and the point of the placement.

#include "appdocumentfixture.h"
#include "contenttestdocuments.h"
#include "contenttestfonts.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcards_image.h"
#include "pdfappeditcontentclipboard.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontenttools_image.h"
#include "pdfappfiledrop.h"
#include "pdfapplog.h"

#include "pdfcontentcommands_images.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentstreamwriter.h"
#include "pdfdocumentbuilder.h"
#include "pdffluentwidgets.h"

#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QHash>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QtTest>
#include <QUrl>

#include <memory>

using Context = pdf::PDFAppEditContentContext;
using Registry = pdf::PDFAppEditContentRegistry;
using Service = pdf::PDFAppEditContentImageService;
using Documents = pdftest::ContentTestDocuments;
using Ids = pdf::PDFAppEditContentToolIds;

/// Helpers of the rows
class AppToolContentImagesHelper
{
public:
    AppToolContentImagesHelper() = delete;

    static int timeout(int milliseconds) { return milliseconds * pdftest::AppDocumentFixture::getTimeoutFactor(); }

    /// Select, the parts of the images and the clipboard (its Paste)
    static std::unique_ptr<Registry> createRegistry()
    {
        std::unique_ptr<Registry> registry = std::make_unique<Registry>();
        pdf::PDFAppEditContentTools::registerParts(registry.get());
        pdf::PDFAppEditContentImageTools::registerParts(registry.get());
        pdf::PDFAppEditContentImageCards::registerParts(registry.get());
        pdf::PDFAppEditContentClipboard::registerParts(registry.get());
        return registry;
    }

    /// One page [0 0 200 200] of the content; \p withImage: /Im1 is a 4 x 4 gray image
    static pdf::PDFDocumentPointer createDocument(const QByteArray& content, bool withImage)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
        const pdf::PDFObject contents = Documents::addStreamObject(&builder, Documents::DictionaryEntries(), content);
        Documents::DictionaryEntries resources;
        if (withImage)
        {
            const pdf::PDFObject image = Documents::addStreamObject(&builder, { { "Type", pdf::PDFObject::createName("XObject") }, { "Subtype", pdf::PDFObject::createName("Image") },
                                                                               { "Width", pdf::PDFObject::createInteger(4) }, { "Height", pdf::PDFObject::createInteger(4) },
                                                                               { "BitsPerComponent", pdf::PDFObject::createInteger(8) }, { "ColorSpace", pdf::PDFObject::createName("DeviceGray") } },
                                                                    QByteArray(16, char(0x40)));
            resources.push_back({ "XObject", Documents::createDictionaryObject({ { "Im1", image } }) });
        }
        builder.mergeTo(page, Documents::createDictionaryObject({ { "Resources", Documents::createDictionaryObject(resources) }, { "Contents", contents } }));
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// Two empty pages [0 0 200 200]
    static pdf::PDFDocumentPointer createTwoPageDocument()
    {
        pdf::PDFDocumentBuilder builder;
        for (int i = 0; i < 2; ++i)
        {
            const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));
            const pdf::PDFObject contents = Documents::addStreamObject(&builder, Documents::DictionaryEntries(), QByteArray());
            builder.mergeTo(page, Documents::createDictionaryObject({ { "Resources", Documents::createDictionaryObject(Documents::DictionaryEntries()) }, { "Contents", contents } }));
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// The titles of the notices of the image service a spy got
    static QStringList noticeTitles(const QSignalSpy& notices)
    {
        QStringList titles;
        for (const QList<QVariant>& arguments : notices)
        {
            titles << arguments.front().value<pdf::PDFAppEditContentNoticeRequest>().title;
        }
        return titles;
    }

    /// A PNG of 40 x 20 opaque pixels without a resolution (no pHYs: 72 dpi, 40 x 20 points - above the smallest side of
    /// 3 points, which a smaller picture is scaled to)
    static QByteArray createPng()
    {
        QImage image(40, 20, QImage::Format_RGB32);
        image.fill(qRgb(10, 200, 30));
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QBuffer::WriteOnly);
        QImageWriter(&buffer, "png").write(image);
        const qsizetype position = png.indexOf("pHYs");
        if (position >= 4)
        {
            png.remove(position - 4, 21);
        }
        return png;
    }

    static QString writeFile(const QTemporaryDir& directory, const QString& name, const QByteArray& data)
    {
        const QString path = directory.filePath(name);
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
        {
            file.write(data);
        }
        return path;
    }

    static void settle()
    {
        for (int i = 0; i < 10; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    static bool showPage(Context* context)
    {
        QSignalSpy loaded(context, &Context::containerChanged);
        context->setPage(0);
        if (!context->getContainer() && !loaded.wait(timeout(30000)))
        {
            return false;
        }
        settle();
        return context->getContainer() != nullptr;
    }

    /// The written content of the shown page as tokens
    static QByteArray written(const Context* context)
    {
        const pdf::PDFContentStreamWriteResult result = pdf::PDFContentStreamWriter::write(*context->getContainer());
        return result.isSuccess() ? Documents::tokens(result.content) : QByteArray("<error>");
    }

    /// The Image nodes of the shown page in the order of the content
    static std::vector<pdf::PDFContentNodeReference> images(const Context* context)
    {
        return Documents::findNodeReferences(context->getContainer(), pdf::PDFContentNodeKind::Image);
    }

    static Service* service(const Context* context) { return Service::get(context); }

    /// Waits until the service has read its file (or failed: it is not reading any more)
    static bool waitForReading(const Context* context)
    {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeout(30000))
        {
            settle();
            const Service* images = service(context);
            if (!images || !images->isReading())
            {
                settle();
                return true;
            }
        }
        return false;
    }

    /// A click of the left button at a point of the page, given to the active tool (its press and its release)
    static void click(Context* context, const QPointF& point)
    {
        pdf::PDFAppEditContentTool* tool = context->getToolController()->getActiveTool();
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(), QPointF(), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(), QPointF(), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        tool->mousePress(&press, point);
        tool = context->getToolController()->getActiveTool();
        if (tool)
        {
            tool->mouseRelease(&release, point);
        }
        settle();
    }

    static void finish(QPointer<Context>& context)
    {
        pdf::PDFAppFileDialogs::setOpenFilesHandler(pdf::PDFAppFileDialogs::OpenFilesHandler());
        if (context)
        {
            pdf::PDFDeferredDeletion::retire(context.data());
        }
        pdf::PDFDeferredDeletion::flush();
        QGuiApplication::clipboard()->clear();
        settle();
    }

    /// The drop entry of the registry of an identifier, nullptr = none
    static const pdf::PDFAppEditContentDropEntry* findDrop(const Registry* registry, const QString& id)
    {
        for (const pdf::PDFAppEditContentDropEntry* entry : registry->getDrops())
        {
            if (entry->getId() == id)
            {
                return entry;
            }
        }
        return nullptr;
    }

    /// An SVG of 40 x 20 with a red square of 20 x 20 (a path of the check pass, "1 0 0 rg ... f") and an image, which
    /// names a file - the picture PNG of createPng in the test's own temporary folder; the check pass leaves it out
    /// (a notice), the SVG plugin of Qt would draw it
    static QByteArray createSvgNamingAPicture(const QString& picturePath)
    {
        return "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\"><rect width=\"20\" height=\"20\" fill=\"#ff0000\"/>"
               "<image x=\"20\" width=\"20\" height=\"20\" href=\"" + picturePath.toUtf8() + "\"/></svg>";
    }
};

/// Mime data as a platform gives them (QInternalMimeData, qinternalmimedata.cpp, retrieveData): the bytes of each of
/// its formats as they are; application/x-qt-image asked for a QImage is decoded from the bytes of that format or,
/// when it has none, of its first format image/... by QImage::fromData WITHOUT a format (Qt's plugin chosen by the
/// content); asked for bytes, the same bytes undecoded. Counts the decodes by the content.
class AppToolContentImagesPlatformMimeData : public QMimeData
{
public:
    void addFormat(const QString& format, const QByteArray& bytes)
    {
        m_formats.append(format);
        m_bytes.insert(format, bytes);
    }

    int getDecodesByContent() const { return m_decodesByContent; }

    virtual QStringList formats() const override { return m_formats; }
    virtual bool hasFormat(const QString& format) const override { return m_formats.contains(format); }

protected:
    virtual QVariant retrieveData(const QString& format, QMetaType type) const override
    {
        QByteArray bytes = m_bytes.value(format);
        if (format == QLatin1String("application/x-qt-image"))
        {
            for (const QString& imageFormat : m_formats)
            {
                if (bytes.isEmpty() && imageFormat.startsWith(QLatin1String("image/")))
                {
                    bytes = m_bytes.value(imageFormat);
                }
            }
            if (type.id() == QMetaType::QImage)
            {
                ++m_decodesByContent;
                return QImage::fromData(bytes);
            }
        }
        return bytes.isEmpty() ? QVariant() : QVariant(bytes);
    }

private:
    QStringList m_formats;
    QHash<QString, QByteArray> m_bytes;
    mutable int m_decodesByContent = 0;
};

/// Every thread of the global pool of QtConcurrent::run waits until release (or the end of the object): a job of the
/// service started meanwhile is queued - its result cannot come before release, whatever the speed of the machine
class AppToolContentImagesPoolBlocker
{
public:
    AppToolContentImagesPoolBlocker()
    {
        QThreadPool* pool = QThreadPool::globalInstance();
        m_count = pool->maxThreadCount();
        for (int i = 0; i < m_count; ++i)
        {
            pool->start([this]() { m_started.release(); m_released.acquire(); });
        }
    }

    ~AppToolContentImagesPoolBlocker()
    {
        release();
        QThreadPool::globalInstance()->waitForDone();
    }

    /// All threads wait now
    bool waitBlocked() { return m_started.tryAcquire(m_count, AppToolContentImagesHelper::timeout(30000)); }

    void release()
    {
        if (!m_isReleased)
        {
            m_isReleased = true;
            m_released.release(m_count);
        }
    }

private:
    QSemaphore m_started;
    QSemaphore m_released;
    int m_count = 0;
    bool m_isReleased = false;
};

class AppToolContentImagesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeByClick();
    void dialogCanceledReturnsToSelect();
    void unreadableFileIsANotice();
    void cropMode();
    void cardIdsOfTheModes();
    void dropOfAFileAndAPicture();
    void dropPlacedWhereDropped();
    void secondReadingRefused();
    void pasteOfAPicture();
    void pasteTextWinsOverPicture();
    void pasteOfAnSvg();
    void pictureBytesNeverDecodedByContent_data();
    void pictureBytesNeverDecodedByContent();
    void dropOfSvgUnderAnImageName();
    void svgReadInTheServiceJob();
    void svgReadLogLimited();
    void svgTextStrokeNotice();
    void imageToolWhileADropIsRead();
    void cropCardShowsTakenPart();
    void saveImageWritesItsFormat();
    void saveImageNeverOverwritesAnUnshownName();
    void replaceAction();
};

void AppToolContentImagesTest::placeByClick()
{
    // The tool Image (frame -image-place): the dialog gives a PNG of 40 x 20 pixels without a resolution - 40 x 20
    // points; the card Selection says "New image" / "picture.png · 40 × 20 px" with the note of the frame. A click at
    // (100, 100) places it at its size with its top left corner there: the unit square into (100, 80) - (140, 100), "q 40
    // 0 0 20 100 80 cm /Im1 Do Q". Then the tool returns to Select (Multiple is off) and forgets the file.
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = H::writeFile(directory, QStringLiteral("picture.png"), H::createPng());
    pdf::PDFAppFileDialogs::setOpenFilesHandler([path](QWidget*, const QString&) { return QStringList({ path }); });

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    QVERIFY(context->getToolController()->activateTool(QString::fromLatin1(Ids::IMAGE)));
    QVERIFY(H::waitForReading(context));
    QVERIFY(H::service(context)->hasFile());
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::IMAGE));

    const pdf::PDFAppEditContentToolSelectionInfo info = context->getToolController()->getActiveTool()->getSelectionInfo();
    QCOMPARE(info.badge, QStringLiteral("New"));
    QCOMPARE(info.title, QStringLiteral("New image"));
    QCOMPARE(info.subtitle, QStringLiteral("picture.png · 40 × 20 px"));
    QCOMPARE(info.note, QStringLiteral("The file was chosen in the dialog of the Image tool. Click the page to place it, or drag a frame to set its size. Choose Image again to pick another file."));
    QCOMPARE(context->getToolController()->getStatusText(),
             QStringLiteral("Image: click to place the image at its size · drag to set another size, the proportions are kept · Esc cancels"));

    H::click(context, QPointF(100, 100));
    QCOMPARE(H::written(context), QByteArray("q 40 0 0 20 100 80 cm /Im1 Do Q"));
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::SELECT));
    QVERIFY(!H::service(context)->hasFile());

    H::finish(context);
}

void AppToolContentImagesTest::dialogCanceledReturnsToSelect()
{
    // The dialog canceled (an empty answer): nothing to place, the tool returns to Select
    using H = AppToolContentImagesHelper;
    pdf::PDFAppFileDialogs::setOpenFilesHandler([](QWidget*, const QString&) { return QStringList(); });
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    QVERIFY(context->getToolController()->activateTool(QString::fromLatin1(Ids::IMAGE)));
    QTRY_COMPARE_WITH_TIMEOUT(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::SELECT), H::timeout(10000));
    QVERIFY(!H::service(context)->hasFile());
    QVERIFY(!context->getSession()->getUndoStack()->canUndo());
    H::finish(context);
}

void AppToolContentImagesTest::unreadableFileIsANotice()
{
    // zadani_gui.md 4.27: a file, which cannot be read, is a notice at once, nothing is placed, back to Select
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = H::writeFile(directory, QStringLiteral("notes.png"), QByteArray("this is no picture"));
    pdf::PDFAppFileDialogs::setOpenFilesHandler([path](QWidget*, const QString&) { return QStringList({ path }); });

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QVERIFY(context->getToolController()->activateTool(QString::fromLatin1(Ids::IMAGE)));
    QTRY_VERIFY_WITH_TIMEOUT(notices.count() > 0, H::timeout(30000));
    H::settle();
    const pdf::PDFAppEditContentNoticeRequest request = notices.front().front().value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(request.title, QStringLiteral("The image file cannot be placed"));
    QVERIFY(!request.text.isEmpty());
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::SELECT));
    QVERIFY(!context->getSession()->getUndoStack()->canUndo());
    H::finish(context);
}

void AppToolContentImagesTest::cropMode()
{
    // The mode of the crop (frame -image-crop): the action Crop of the selected image (a 4 x 4 image drawn in
    // [200 0 0 100 50 60]); the card Selection says "Image · cropping" / "4 × 4 px · crop 4 × 4 px" / Page 1 › Image, the
    // mode label "Cropping the image". The part (0, 0) - (0.5, 0.5) keeps 2 x 2 samples; Enter applies CropImage (the
    // clipping rectangle 0 0 0.5 0.5 of the unit square) and returns to Select.
    using H = AppToolContentImagesHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"), true), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    const std::vector<pdf::PDFContentNodeReference> images = H::images(context);
    QCOMPARE(images.size(), size_t(1));
    context->getSelection()->setNodes(images);
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_CROP)));
    H::settle();
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::IMAGE_CROP));
    QCOMPARE(context->getToolController()->getModeLabel(), QStringLiteral("Cropping the image"));
    QCOMPARE(context->getToolController()->getModeIconName(), QStringLiteral("image-crop"));

    pdf::PDFAppEditContentToolSelectionInfo info = context->getToolController()->getActiveTool()->getSelectionInfo();
    QCOMPARE(info.badge, QStringLiteral("Image"));
    QCOMPARE(info.title, QStringLiteral("Image · cropping"));
    QCOMPARE(info.subtitle, QStringLiteral("4 × 4 px · crop 4 × 4 px"));
    QCOMPARE(info.path, QStringList({ QStringLiteral("Page 1"), QStringLiteral("Image") }));

    H::service(context)->setCropPart(QRectF(0, 0, 0.5, 0.5));
    info = context->getToolController()->getActiveTool()->getSelectionInfo();
    QCOMPARE(info.subtitle, QStringLiteral("4 × 4 px · crop 2 × 2 px"));

    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QVERIFY(context->getToolController()->keyPress(&enter));
    H::settle();
    QCOMPARE(H::written(context), QByteArray("q 200 0 0 100 50 60 cm q 0 0 0.5 0.5 re W n /Im1 Do Q Q"));
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::SELECT));
    H::finish(context);
}

void AppToolContentImagesTest::cardIdsOfTheModes()
{
    // "A mode shows the cards of its frame": placing (-image-place) = Selection, Image, Placing, Transparency, Arrange;
    // cropping (-image-crop) = Selection, Crop
    using H = AppToolContentImagesHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    const pdf::PDFAppEditContentToolEntry* image = registry->findTool(QString::fromLatin1(Ids::IMAGE));
    const pdf::PDFAppEditContentToolEntry* crop = registry->findTool(QString::fromLatin1(Ids::IMAGE_CROP));
    QVERIFY(image && crop);
    QCOMPARE(image->getCardIds(context), QStringList({ QStringLiteral("selection"), QStringLiteral("image"), QStringLiteral("placing"), QStringLiteral("transparency"), QStringLiteral("arrange") }));
    QCOMPARE(crop->getCardIds(context), QStringList({ QStringLiteral("selection"), QStringLiteral("crop") }));
    QCOMPARE(image->getKey(), QKeySequence(Qt::Key_I));
    QCOMPARE(image->getPlace(), pdf::PDFAppEditContentToolEntry::Place::Toolbar);
    QCOMPARE(crop->getPlace(), pdf::PDFAppEditContentToolEntry::Place::Mode);
    H::finish(context);
}

void AppToolContentImagesTest::dropOfAFileAndAPicture()
{
    // zadani_gui.md 4.16: a file of an image dropped onto the canvas is placed centered at the point (40 x 20 points at
    // (50, 50): (30, 40) - (70, 60), "q 40 0 0 20 30 40 cm /Im1 Do Q"); a dropped picture of 40 x 20 pixels the same way at
    // (150, 150): "q 40 0 0 20 130 140 cm /Im2 Do Q". canDrop touches no file: a local file of an image suffix only - no
    // address, no PDF.
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = H::writeFile(directory, QStringLiteral("drop.png"), H::createPng());

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));

    const pdf::PDFAppEditContentDropEntry* fileEntry = nullptr;
    const pdf::PDFAppEditContentDropEntry* pictureEntry = nullptr;
    for (const pdf::PDFAppEditContentDropEntry* entry : registry->getDrops())
    {
        fileEntry = entry->getId() == QStringLiteral("image-file") ? entry : fileEntry;
        pictureEntry = entry->getId() == QStringLiteral("image-picture") ? entry : pictureEntry;
    }
    QVERIFY(fileEntry && pictureEntry);

    QMimeData web;
    web.setUrls({ QUrl(QStringLiteral("http://example.invalid/x.png")) });
    QVERIFY(!fileEntry->canDrop(&web));
    QMimeData pdfFile;
    pdfFile.setUrls({ QUrl::fromLocalFile(directory.filePath(QStringLiteral("x.pdf"))) });
    QVERIFY(!fileEntry->canDrop(&pdfFile));

    QMimeData file;
    file.setUrls({ QUrl::fromLocalFile(path) });
    QVERIFY(fileEntry->canDrop(&file));
    QVERIFY(fileEntry->drop(context, &file, QPointF(50, 50)));
    QVERIFY(H::waitForReading(context));
    QCOMPARE(H::written(context), QByteArray("q 40 0 0 20 30 40 cm /Im1 Do Q"));

    QMimeData picture;
    QImage image(40, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    picture.setImageData(image);
    QVERIFY(pictureEntry->canDrop(&picture));
    QVERIFY(pictureEntry->drop(context, &picture, QPointF(150, 150)));
    H::settle();
    QCOMPARE(H::written(context), QByteArray("q 40 0 0 20 30 40 cm /Im1 Do Q q 40 0 0 20 130 140 cm /Im2 Do Q"));
    H::finish(context);
}

void AppToolContentImagesTest::dropPlacedWhereDropped()
{
    // A late result is placed only where it was asked for (brief item 10, zadani_gui.md 4.16 "AddImage at the point
    // of the drop"): the file is dropped at (50, 50) of the page 1 and the page 2 is shown before its reading ends. The
    // file is NOT placed at the old coordinates on the page 2: it becomes the file of the tool Image (its ghost), the
    // pages stay empty; a click at (100, 100) of the page 2 then places it there - "q 40 0 0 20 100 80 cm /Im1 Do Q".
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = H::writeFile(directory, QStringLiteral("drop.png"), H::createPng());

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createTwoPageDocument(), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    const pdf::PDFAppEditContentDropEntry* fileEntry = nullptr;
    for (const pdf::PDFAppEditContentDropEntry* entry : registry->getDrops())
    {
        fileEntry = entry->getId() == QStringLiteral("image-file") ? entry : fileEntry;
    }
    QVERIFY(fileEntry);

    QMimeData file;
    file.setUrls({ QUrl::fromLocalFile(path) });
    QVERIFY(fileEntry->drop(context, &file, QPointF(50, 50)));
    QVERIFY(H::service(context)->isReading());
    context->setPage(1);
    QVERIFY(H::waitForReading(context));
    QTRY_VERIFY_WITH_TIMEOUT(context->getContainer() && context->getContainerKey().pageIndex == 1, H::timeout(30000));
    H::settle();

    QCOMPARE(H::written(context), QByteArray());
    QVERIFY(!context->getSession()->getUndoStack()->canUndo());
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::IMAGE));
    QVERIFY(H::service(context)->hasFile());

    H::click(context, QPointF(100, 100));
    QCOMPARE(H::written(context), QByteArray("q 40 0 0 20 100 80 cm /Im1 Do Q"));
    H::finish(context);
}

void AppToolContentImagesTest::secondReadingRefused()
{
    // One reading at a time, nothing lost silently (R16-14): a second drop while the first file is being read is
    // refused with a notice "The image was not read"; the first file is placed at its own point, (50, 50):
    // "q 40 0 0 20 30 40 cm /Im1 Do Q" - not at the point of the second drop
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString first = H::writeFile(directory, QStringLiteral("first.png"), H::createPng());
    const QString second = H::writeFile(directory, QStringLiteral("second.png"), H::createPng());

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    const pdf::PDFAppEditContentDropEntry* fileEntry = nullptr;
    for (const pdf::PDFAppEditContentDropEntry* entry : registry->getDrops())
    {
        fileEntry = entry->getId() == QStringLiteral("image-file") ? entry : fileEntry;
    }
    QVERIFY(fileEntry);

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QMimeData firstDrop;
    firstDrop.setUrls({ QUrl::fromLocalFile(first) });
    QMimeData secondDrop;
    secondDrop.setUrls({ QUrl::fromLocalFile(second) });
    QVERIFY(fileEntry->drop(context, &firstDrop, QPointF(50, 50)));
    fileEntry->drop(context, &secondDrop, QPointF(150, 150));
    QCOMPARE(H::noticeTitles(notices), QStringList({ QStringLiteral("The image was not read") }));

    QVERIFY(H::waitForReading(context));
    QCOMPARE(H::written(context), QByteArray("q 40 0 0 20 30 40 cm /Im1 Do Q"));
    H::finish(context);
}

void AppToolContentImagesTest::pasteOfAPicture()
{
    // zadani_gui.md 4.22: a picture of another application is pasted as an image at the center of the visible part -
    // without a view the center of the page (100, 100): 40 x 20 points, "q 40 0 0 20 80 90 cm /Im1 Do Q"
    using H = AppToolContentImagesHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));

    QImage image(40, 20, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QGuiApplication::clipboard()->setImage(image);
    H::settle();
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    H::settle();
    QCOMPARE(H::written(context), QByteArray("q 40 0 0 20 80 90 cm /Im1 Do Q"));
    H::finish(context);
}

void AppToolContentImagesTest::pasteTextWinsOverPicture()
{
    // R16-7 (coordinator 2026-12-02): a spreadsheet or an office application puts its text and a picture of it on the
    // clipboard; the plain text wins - no image; a new text, when the platform has a font with a file (else the text
    // is refused with its notice: run with QT_QPA_FONTDIR=C:/Windows/Fonts to see it written)
    using H = AppToolContentImagesHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));

    QMimeData* mimeData = new QMimeData();
    mimeData->setText(QStringLiteral("Cells"));
    QImage image(40, 20, QImage::Format_RGB32);
    image.fill(Qt::blue);
    mimeData->setImageData(image);
    QGuiApplication::clipboard()->setMimeData(mimeData);
    H::settle();
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    H::settle();
    const QByteArray written = H::written(context);
    QVERIFY2(!written.contains("Do") && H::images(context).empty(), written.constData());
    if (pdftest::ContentTestFonts::hasFontWithFile())
    {
        QVERIFY2(written.contains("BT") && written.contains("ET"), written.constData());
    }
    H::finish(context);
}

void AppToolContentImagesTest::pasteOfAnSvg()
{
    // R16-1: the SVG of the clipboard (image/svg+xml; a platform may offer the decoded picture beside it) is never
    // decoded by QImage - the SVG plugin of Qt would read the file its image names - but goes as its bytes through the
    // check pass: the rectangle is placed as a path of a vector group (no image XObject), the image of the SVG is left
    // out with a notice
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = H::writeFile(directory, QStringLiteral("x.png"), H::createPng());
    const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\"><rect width=\"20\" height=\"20\" fill=\"#ff0000\"/>"
                           "<image x=\"20\" width=\"20\" height=\"20\" href=\"" + picturePath.toUtf8() + "\"/></svg>";

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));

    QMimeData* mimeData = new QMimeData();
    mimeData->setData(QStringLiteral("image/svg+xml"), svg);
    QImage image(40, 20, QImage::Format_RGB32);
    image.fill(Qt::blue);
    mimeData->setImageData(image);
    QGuiApplication::clipboard()->setMimeData(mimeData);
    H::settle();

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    QVERIFY(H::waitForReading(context));
    const QByteArray written = H::written(context);
    QVERIFY2(written.contains("1 0 0 rg") && written.contains(" f") && !written.contains("Do"), written.constData());
    QCOMPARE(H::noticeTitles(notices), QStringList({ QStringLiteral("Parts of the SVG were left out") }));
    H::finish(context);
}

void AppToolContentImagesTest::pictureBytesNeverDecodedByContent_data()
{
    QTest::addColumn<QString>("format");
    QTest::addColumn<bool>("isSvg");

    // A platform object (QInternalMimeData) with bytes under image/png lists application/x-qt-image beside it
    // (QInternalMimeData::formats); a format registered under the name application/x-qt-image itself (Windows:
    // QLastResortMimes; xcb, Wayland: a target of that name) gives its bytes with no image/... format listed
    QTest::newRow("svg under image/png") << QStringLiteral("image/png") << true;
    QTest::newRow("svg under application/x-qt-image") << QStringLiteral("application/x-qt-image") << true;
    QTest::newRow("png under image/png") << QStringLiteral("image/png") << false;
}

void AppToolContentImagesTest::pictureBytesNeverDecodedByContent()
{
    // R17-4: no bytes of a mime object reach a decoder of Qt, which chooses its plugin by the content. The clipboard
    // holds mime data as a platform gives them; their bytes are an SVG with a red square and an image naming a PNG
    // of this temporary folder. Paste: the bytes go through the check pass in the worker - the square is a path
    // ("1 0 0 rg ... f"), no image is placed (no Do), the image of the SVG is left out with its notice, and the
    // object is never asked to decode its bytes by the content (QImage::fromData without a format: the SVG plugin of
    // Qt would draw the named PNG into the picture). Real PNG bytes under image/png are still placed as an image -
    // 40 x 20 points centered at (100, 100): "q 40 0 0 20 80 90 cm /Im1 Do Q" - read in the worker, also never
    // decoded by the content.
    using H = AppToolContentImagesHelper;
    QFETCH(QString, format);
    QFETCH(bool, isSvg);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = H::writeFile(directory, QStringLiteral("x.png"), H::createPng());
    const QByteArray bytes = isSvg ? H::createSvgNamingAPicture(picturePath) : H::createPng();

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));

    AppToolContentImagesPlatformMimeData* mimeData = new AppToolContentImagesPlatformMimeData();
    mimeData->addFormat(format, bytes);
    if (format != QLatin1String("application/x-qt-image"))
    {
        mimeData->addFormat(QStringLiteral("application/x-qt-image"), QByteArray());
    }
    QGuiApplication::clipboard()->setMimeData(mimeData);
    H::settle();

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    QVERIFY(H::waitForReading(context));
    const QByteArray written = H::written(context);
    if (isSvg)
    {
        QVERIFY2(written.contains("1 0 0 rg") && written.contains(" f") && !written.contains("Do"), written.constData());
        QVERIFY(H::images(context).empty());
        QCOMPARE(H::noticeTitles(notices), QStringList({ QStringLiteral("Parts of the SVG were left out") }));
    }
    else
    {
        QCOMPARE(written, QByteArray("q 40 0 0 20 80 90 cm /Im1 Do Q"));
        QVERIFY(notices.isEmpty());
    }
    QCOMPARE(mimeData->getDecodesByContent(), 0);
    H::finish(context);
}

void AppToolContentImagesTest::dropOfSvgUnderAnImageName()
{
    // R17-4, the picture drop entry: the same SVG under image/png dropped at (150, 150) - the check pass in the worker,
    // the square as a path, no image, the notice of the left out image, never decoded by the content
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = H::writeFile(directory, QStringLiteral("x.png"), H::createPng());

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    const pdf::PDFAppEditContentDropEntry* pictureEntry = H::findDrop(registry.get(), QStringLiteral("image-picture"));
    QVERIFY(pictureEntry);

    AppToolContentImagesPlatformMimeData mimeData;
    mimeData.addFormat(QStringLiteral("image/png"), H::createSvgNamingAPicture(picturePath));
    mimeData.addFormat(QStringLiteral("application/x-qt-image"), QByteArray());
    QVERIFY(pictureEntry->canDrop(&mimeData));

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QVERIFY(pictureEntry->drop(context, &mimeData, QPointF(150, 150)));
    QVERIFY(H::waitForReading(context));
    const QByteArray written = H::written(context);
    QVERIFY2(written.contains("1 0 0 rg") && written.contains(" f") && !written.contains("Do"), written.constData());
    QVERIFY(H::images(context).empty());
    QCOMPARE(H::noticeTitles(notices), QStringList({ QStringLiteral("Parts of the SVG were left out") }));
    QCOMPARE(mimeData.getDecodesByContent(), 0);
    H::finish(context);
}

void AppToolContentImagesTest::svgReadInTheServiceJob()
{
    // The SVG of a paste is checked and painted in the job of the service, not in the GUI thread: while every thread
    // of the pool waits, the paste returns with the service reading and nothing written; when the pool runs, the
    // square is placed as a path. Then the tool session ends (the context retired) while the job of a second paste
    // waits in the pool: its late result never reaches the service or the session - no command, no notice - and the
    // context goes without a crash (run under ASan).
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = H::writeFile(directory, QStringLiteral("x.png"), H::createPng());

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    QMimeData* mimeData = new QMimeData();
    mimeData->setData(QStringLiteral("image/svg+xml"), H::createSvgNamingAPicture(picturePath));
    QGuiApplication::clipboard()->setMimeData(mimeData);
    H::settle();

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    {
        AppToolContentImagesPoolBlocker blocker;
        QVERIFY(blocker.waitBlocked());
        QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
        H::settle();
        QVERIFY(H::service(context)->isReading());
        QCOMPARE(H::written(context), QByteArray());
        QVERIFY(notices.isEmpty());
    }
    QVERIFY(H::waitForReading(context));
    const QByteArray written = H::written(context);
    QVERIFY2(written.contains("1 0 0 rg") && written.contains(" f") && !written.contains("Do"), written.constData());
    QCOMPARE(H::noticeTitles(notices), QStringList({ QStringLiteral("Parts of the SVG were left out") }));

    // The second paste: its job waits in the pool, the context is retired, then the job runs and ends
    pdf::PDFContentEditSession* session = context->getSession();
    const size_t commands = session->getUndoStack()->getCount();
    QSignalSpy changes(H::service(context), &Service::stateChanged);
    {
        AppToolContentImagesPoolBlocker blocker;
        QVERIFY(blocker.waitBlocked());
        QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
        H::settle();
        QVERIFY(H::service(context)->isReading());
        pdf::PDFDeferredDeletion::retire(context.data());
        changes.clear();
        notices.clear();
    }
    H::settle();
    QVERIFY(context);
    QCOMPARE(session->getUndoStack()->getCount(), commands);
    QVERIFY(changes.isEmpty());
    QVERIFY(notices.isEmpty());
    H::finish(context);
    QVERIFY(!context);
}

void AppToolContentImagesTest::svgReadLogLimited()
{
    // The job of the service, which reads a file, holds a PDFAppLogMessageLimit of 100 messages: an SVG with a square
    // and 300 uses naming nothing makes Qt write 300 warnings into the log of the application ("link #none is
    // undefined!", one for each use, qsvghandler.cpp resolveNodes) - the log of the day gets the first 100 of them and
    // one line, which says that 200 were left out. The square is placed.
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"40\" height=\"20\"><rect width=\"20\" height=\"20\" fill=\"#ff0000\"/>";
    for (int i = 0; i < 300; ++i)
    {
        svg += "<use xlink:href=\"#none\"/>";
    }
    svg += "</svg>";

    pdf::PDFAppLogOptions options;
    options.directory = directory.filePath(QStringLiteral("logs"));
    QVERIFY(pdf::PDFAppLog::install(options));
    const QString logFile = pdf::PDFAppLog::getCurrentLogFile();
    const auto uninstall = qScopeGuard([]() { pdf::PDFAppLog::uninstall(); });

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    QMimeData* mimeData = new QMimeData();
    mimeData->setData(QStringLiteral("image/svg+xml"), svg);
    QGuiApplication::clipboard()->setMimeData(mimeData);
    H::settle();
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    QVERIFY(H::waitForReading(context));
    const QByteArray written = H::written(context);
    QVERIFY2(written.contains("1 0 0 rg") && written.contains(" f"), written.constData());
    H::finish(context);
    pdf::PDFAppLog::flush();

    QFile file(logFile);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString content = QString::fromUtf8(file.readAll());
    QCOMPARE(content.count(QStringLiteral("link #none is undefined!")), 100);
    QCOMPARE(content.count(QStringLiteral("200 messages of this thread were left out of the log (more than 100 messages of one operation).")), 1);
}

void AppToolContentImagesTest::svgTextStrokeNotice()
{
    // Contract 4, item 6: the stroke of a text is left out by the check pass and counted; the notice of the tool
    // names it beside the pictures and the effects: "0 picture(s), 0 effect(s) and the outlines of 1 text(s) of the
    // SVG were left out; the rest is placed as paths." (the forms of %Ln without a translation). The fill is placed.
    using H = AppToolContentImagesHelper;
    const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" height=\"40\"><text x=\"5\" y=\"30\" font-size=\"20\" fill=\"#ff0000\" "
                           "stroke=\"#0000ff\">Ab</text></svg>";
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    QMimeData* mimeData = new QMimeData();
    mimeData->setData(QStringLiteral("image/svg+xml"), svg);
    QGuiApplication::clipboard()->setMimeData(mimeData);
    H::settle();

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::PASTE)));
    QVERIFY(H::waitForReading(context));
    const QByteArray written = H::written(context);
    QVERIFY2(written.contains("1 0 0 rg") && !written.contains("0 0 1 RG"), written.constData());
    QCOMPARE(notices.size(), 1);
    const pdf::PDFAppEditContentNoticeRequest notice = notices.front().front().value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(notice.title, QStringLiteral("Parts of the SVG were left out"));
    QCOMPARE(notice.text, QStringLiteral("0 picture(s), 0 effect(s) and the outlines of 1 text(s) of the SVG were left out; the rest is placed as paths."));
    H::finish(context);
}

void AppToolContentImagesTest::imageToolWhileADropIsRead()
{
    // R17-8: a dropped file is being read (every thread of the pool waits) and the user chooses the tool Image. That
    // reading is not the file of the tool: the tool asks for its file (the dialog is requested once); until the answer
    // its status is "Image: choose an image or an SVG file in the dialog", the card Selection is empty and the card
    // Image is not shown - nothing says "reading the file" for the drop. The dialog answers a file while the drop is
    // still read: one reading at a time - the notice "The image was not read", and the tool, which has no file, returns
    // to Select. The drop is placed at its own point (50, 50) when the pool runs: "q 40 0 0 20 30 40 cm /Im1 Do Q".
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString dropped = H::writeFile(directory, QStringLiteral("drop.png"), H::createPng());
    const QString chosen = H::writeFile(directory, QStringLiteral("chosen.png"), H::createPng());
    int requests = 0;
    pdf::PDFAppFileDialogs::setOpenFilesHandler([chosen, &requests](QWidget*, const QString&) { ++requests; return QStringList({ chosen }); });

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray(), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    const pdf::PDFAppEditContentDropEntry* fileEntry = H::findDrop(registry.get(), QStringLiteral("image-file"));
    const pdf::PDFAppEditContentCardEntry* imageCard = registry->findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::IMAGE));
    QVERIFY(fileEntry && imageCard);

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    {
        AppToolContentImagesPoolBlocker blocker;
        QVERIFY(blocker.waitBlocked());
        QMimeData file;
        file.setUrls({ QUrl::fromLocalFile(dropped) });
        QVERIFY(fileEntry->drop(context, &file, QPointF(50, 50)));
        QVERIFY(H::service(context)->isReading());
        QVERIFY(!H::service(context)->isReadingFile());

        QVERIFY(context->getToolController()->activateTool(QString::fromLatin1(Ids::IMAGE)));
        QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::IMAGE));
        QCOMPARE(context->getToolController()->getStatusText(), QStringLiteral("Image: choose an image or an SVG file in the dialog"));
        const pdf::PDFAppEditContentToolSelectionInfo info = context->getToolController()->getActiveTool()->getSelectionInfo();
        QVERIFY(info.title.isEmpty() && info.subtitle.isEmpty());
        QVERIFY(!imageCard->isShown(context));
        QVERIFY(notices.isEmpty());

        // The answer of the dialog comes from the event loop, while the drop still waits in the pool
        H::settle();
        QCOMPARE(requests, 1);
        QCOMPARE(H::noticeTitles(notices), QStringList({ QStringLiteral("The image was not read") }));
        QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::SELECT));
        QVERIFY(H::service(context)->isReading());
    }
    QVERIFY(H::waitForReading(context));
    QCOMPARE(H::written(context), QByteArray("q 40 0 0 20 30 40 cm /Im1 Do Q"));
    QCOMPARE(requests, 1);
    QVERIFY(!H::service(context)->hasFile());
    H::finish(context);
}

void AppToolContentImagesTest::cropCardShowsTakenPart()
{
    // R16-15: the card Crop shows what the service took. The image of 200 x 100 points (its frame [200 0 0 100 50 60]);
    // W 0 typed and entered is narrower than the smallest part (1 %): refused, the field shows W 200 again (not 0)
    using H = AppToolContentImagesHelper;
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"), true), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    context->getSelection()->setNodes(H::images(context));
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_CROP)));
    H::settle();
    QCOMPARE(context->getToolController()->getActiveToolId(), QString::fromLatin1(Ids::IMAGE_CROP));

    const pdf::PDFAppEditContentCardEntry* entry = registry->findCard(QString::fromLatin1(pdf::PDFAppEditContentCardIds::CROP));
    QVERIFY(entry);
    QWidget host;
    QPointer<pdf::PDFAppEditContentCard> card = entry->createCard(context, &host);
    QVERIFY(card);
    card->updateCard();
    pdf::PDFDoubleSpinBox* width = card->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("editContentCropW"));
    QVERIFY(width);
    QVERIFY2(std::abs(width->value() - 200.0) < 1e-9, qPrintable(QString::number(width->value())));

    width->selectAll();
    QTest::keyClicks(width, QStringLiteral("0"));
    QTest::keyClick(width, Qt::Key_Return);
    H::settle();
    QCOMPARE(H::service(context)->getCropPart(), QRectF(0, 0, 1, 1));
    QVERIFY2(std::abs(width->value() - 200.0) < 1e-9, qPrintable(QString::number(width->value())));

    pdf::PDFDeferredDeletion::retire(card.data());
    pdf::PDFDeferredDeletion::flush();
    H::finish(context);
}

void AppToolContentImagesTest::saveImageWritesItsFormat()
{
    // R16-16: Save Image... codes the image in a worker and the file has the format of its name: "x.jpg" is a JPEG,
    // "y" without a suffix gets ".png" (a new file) and is a PNG; an inline image cannot be saved (its own text). The
    // job is seen in the worker: while every thread of the pool waits, the dialog has answered, the service is saving
    // and no file exists; the file is read only after the end of the job (isSaving false), never while it is written.
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"), true), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    context->getSelection()->setNodes(H::images(context));

    const QString jpeg = directory.filePath(QStringLiteral("x.jpg"));
    const QString plain = directory.filePath(QStringLiteral("y"));
    for (const QString& path : { jpeg, plain })
    {
        pdf::PDFAppFileDialogs::setSaveFileHandler([path](QWidget*, const QString&) { return path; });
        const QString written = path == plain ? plain + QStringLiteral(".png") : path;
        {
            AppToolContentImagesPoolBlocker blocker;
            QVERIFY(blocker.waitBlocked());
            QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_SAVE)));
            H::settle();
            QVERIFY(H::service(context)->isSaving());
            QVERIFY(!QFile::exists(written));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!H::service(context)->isSaving(), H::timeout(30000));
        QCOMPARE(QImageReader::imageFormat(written), QByteArray(path == plain ? "png" : "jpeg"));
        QCOMPARE(QImageReader(written).size(), QSize(4, 4));
    }
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    H::finish(context);

    QPointer<Context> inlineContext = new Context(H::createDocument(QByteArray("q 20 0 0 20 10 10 cm\nBI /W 1 /H 1 /CS /G /BPC 8 ID x\nEI\nQ"), false), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(inlineContext));
    inlineContext->getSelection()->setNodes(H::images(inlineContext));
    QSignalSpy notices(inlineContext.data(), &Context::noticeRequested);
    pdf::PDFAppFileDialogs::setSaveFileHandler([&directory](QWidget*, const QString&) { return directory.filePath(QStringLiteral("z.png")); });
    QVERIFY(inlineContext->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_SAVE)));
    QTRY_VERIFY_WITH_TIMEOUT(notices.count() > 0, H::timeout(10000));
    QCOMPARE(notices.front().front().value<pdf::PDFAppEditContentNoticeRequest>().text, QStringLiteral("An inline image cannot be saved."));
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("z.png"))));
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    H::finish(inlineContext);
}

void AppToolContentImagesTest::saveImageNeverOverwritesAnUnshownName()
{
    // R17-9: the dialog answers "photo.gif" - a suffix the save does not write, so the file would be "photo.gif.png",
    // a name the dialog never showed and never asked about. That file exists with bytes of the user: it is not
    // overwritten - the notice "The image was not saved" says why and what to do, the bytes stay. A name the dialog
    // showed ("photo.png", existing too: the dialog has asked) is written.
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray userBytes("bytes of the user");
    const QString existing = H::writeFile(directory, QStringLiteral("photo.gif.png"), userBytes);
    const QString shown = H::writeFile(directory, QStringLiteral("photo.png"), userBytes);
    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"), true), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    context->getSelection()->setNodes(H::images(context));

    QSignalSpy notices(context.data(), &Context::noticeRequested);
    const QString answer = directory.filePath(QStringLiteral("photo.gif"));
    pdf::PDFAppFileDialogs::setSaveFileHandler([answer](QWidget*, const QString&) { return answer; });
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_SAVE)));
    QTRY_VERIFY_WITH_TIMEOUT(notices.count() > 0, H::timeout(30000));
    QTRY_VERIFY_WITH_TIMEOUT(!H::service(context)->isSaving(), H::timeout(30000));
    QCOMPARE(notices.count(), 1);
    const pdf::PDFAppEditContentNoticeRequest request = notices.front().front().value<pdf::PDFAppEditContentNoticeRequest>();
    QCOMPARE(request.title, QStringLiteral("The image was not saved"));
    QCOMPARE(request.text, QStringLiteral("The file photo.gif.png exists already. Choose a name with the suffix of an image format (png, jpg, bmp, tif, webp)."));
    QFile file(existing);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), userBytes);
    file.close();
    QVERIFY(!QFile::exists(answer));

    pdf::PDFAppFileDialogs::setSaveFileHandler([shown](QWidget*, const QString&) { return shown; });
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_SAVE)));
    QTRY_VERIFY_WITH_TIMEOUT(QImageReader::imageFormat(shown) == QByteArray("png"), H::timeout(30000));
    QTRY_VERIFY_WITH_TIMEOUT(!H::service(context)->isSaving(), H::timeout(30000));
    QCOMPARE(QImageReader(shown).size(), QSize(4, 4));
    QCOMPARE(notices.count(), 1);
    pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    H::finish(context);
}

void AppToolContentImagesTest::replaceAction()
{
    // Replace... of the selected image: the dialog, the file read, ReplaceImage - the frame of the old image (its cm)
    // kept, the new image under the next name /Im2
    using H = AppToolContentImagesHelper;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = H::writeFile(directory, QStringLiteral("new.png"), H::createPng());
    pdf::PDFAppFileDialogs::setOpenFilesHandler([path](QWidget*, const QString&) { return QStringList({ path }); });

    const std::unique_ptr<Registry> registry = H::createRegistry();
    QPointer<Context> context = new Context(H::createDocument(QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"), true), pdf::PDFCMSPointer(), registry.get(), nullptr);
    QVERIFY(H::showPage(context));
    context->getSelection()->setNodes(H::images(context));
    QVERIFY(context->triggerAction(QString::fromLatin1(pdf::PDFAppEditContentActionIds::IMAGE_REPLACE)));
    QTRY_VERIFY_WITH_TIMEOUT(context->getSession()->getUndoStack()->canUndo(), H::timeout(30000));
    QCOMPARE(H::written(context), QByteArray("q 200 0 0 100 50 60 cm /Im2 Do Q"));
    H::finish(context);
}

QTEST_MAIN(AppToolContentImagesTest)

#include "tst_apptoolcontentimagestest.moc"
