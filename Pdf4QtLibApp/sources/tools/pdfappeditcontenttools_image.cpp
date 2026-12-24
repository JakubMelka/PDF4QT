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

// Edit Content, stage E3: the tool Image, the crop mode, the drops and the actions of an image, the service of the
// images. The contract is the head of pdfappeditcontenttools_image.h.

#include "pdfappeditcontenttools_image.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentkeyboard.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentscene.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontenttools.h"
#include "pdfappeditcontentview.h"
#include "pdfappfiledrop.h"
#include "pdfapplocale.h"
#include "pdfapplog.h"

#include "pdfcontentcommands_images.h"
#include "pdfcontenteditsession.h"
#include "pdfdocument.h"
#include "pdfdocumentimagelist.h"
#include "pdfdocumenttool_extractimages.h"
#include "pdfpainterutils.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QCursor>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <cmath>

namespace pdf
{

/// Helpers of the tools, actions and drops of the images
class PDFAppEditContentImageToolsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageToolsHelper)

public:
    PDFAppEditContentImageToolsHelper() = delete;

    /// The distance of a handle of the crop frame, which a press takes, in pixels of the screen
    static constexpr qreal HANDLE_TOLERANCE = 6.0;

    /// The side of a handle (the frames: 7 x 7 px) and the smallest kept part of a crop (of the unit square)
    static constexpr qreal HANDLE_SIZE = 7.0;
    static constexpr qreal MINIMUM_CROP_PART = 0.01;

    /// The label of the canvas (the frames: Inter Medium 10 on bg/accent, radius 4, padding 2 / 5, 4 px from the frame)
    static constexpr qreal LABEL_RADIUS = 4.0;
    static constexpr qreal LABEL_PADDING_X = 5.0;
    static constexpr qreal LABEL_PADDING_Y = 2.0;
    static constexpr qreal LABEL_GAP = 4.0;

    /// The messages of Qt of one read of a file, which go to the log of the application (PDFAppLogMessageLimit)
    static constexpr int MAXIMUM_LOG_MESSAGES = 100;

    static QColor getColor(PDFThemeColors::Color color) { return PDFThemeManager::getInstance()->getColor(color); }

    static QPen getAccentPen(qreal width)
    {
        QPen pen(getColor(PDFThemeColors::BgAccent));
        pen.setCosmetic(true);
        pen.setWidthF(width);
        return pen;
    }

    static QFont getLabelFont() { return PDFThemeFonts::getFont(QFont::Medium, 10); }

    /// A number of points with one decimal ("164.0") in the locale of the user interface
    static QString formatPoints(double value) { return PDFAppLocale::getUiLocale().toString(value, 'f', 1); }

    /// "164.0 × 76.5 pt"
    static QString formatSize(const QSizeF& size)
    {
        return tr("%1 × %2 pt").arg(formatPoints(size.width()), formatPoints(size.height()));
    }

    /// "1,280 × 598"
    static QString formatPixels(const QSize& pixels)
    {
        return tr("%1 × %2").arg(PDFAppLocale::formatNumber(pixels.width()), PDFAppLocale::formatNumber(pixels.height()));
    }

    /// The resolution of pixels shown in a size of points (the larger of the two axes), in pixels per inch
    static int getResolution(const QSize& pixels, const QSizeF& size)
    {
        if (pixels.isEmpty() || size.width() <= 0.0 || size.height() <= 0.0)
        {
            return 0;
        }
        return int(std::lround(qMax(pixels.width() * 72.0 / size.width(), pixels.height() * 72.0 / size.height())));
    }

    /// The matrix of the default space of the edited container to the default space of the page (the identity without
    /// a path)
    static QTransform getContainerToPage(const PDFAppEditContentContext* context)
    {
        const std::optional<QTransform> matrix = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), context->getContainerKey(), context->getIsolationPath());
        return (matrix && matrix->isInvertible()) ? *matrix : QTransform();
    }

    /// A matrix of the default space of the page as a matrix of the default space of the edited container (the unit
    /// square -> the page -> the container)
    static QTransform toContainerMatrix(const PDFAppEditContentContext* context, const QTransform& pageMatrix)
    {
        return pageMatrix * getContainerToPage(context).inverted();
    }

    /// The command AddImage of a source or of a vector picture into a rectangle of the page (the edited root, at its end)
    static PDFContentCommandPointer createPlaceCommand(const PDFAppEditContentContext* context,
                                                       const PDFContentImageSourcePointer& source,
                                                       const PDFContentVectorPicturePointer& picture,
                                                       const QRectF& pageRectangle,
                                                       bool isInterpolated)
    {
        if (source)
        {
            // The unit square into the rectangle, the orientation of a JPEG written unchanged first (pdfcontentimages.h,
            // item 5)
            const QTransform placement(pageRectangle.width(), 0.0, 0.0, pageRectangle.height(), pageRectangle.left(), pageRectangle.top());
            return PDFContentImageCommands::createAddImage(context->getEditedRoot(), -1, source, toContainerMatrix(context, source->getOrientationMatrix() * placement), isInterpolated);
        }
        if (picture && !picture->size.isEmpty())
        {
            const QTransform placement(pageRectangle.width() / picture->size.width(), 0.0, 0.0, pageRectangle.height() / picture->size.height(), pageRectangle.left(), pageRectangle.top());
            return PDFContentImageCommands::createAddVectorPicture(context->getEditedRoot(), -1, picture, toContainerMatrix(context, placement));
        }
        return nullptr;
    }

    /// The one selected Image node (of the selection, locked or not); not valid otherwise
    static PDFContentNodeReference getSelectedImage(const PDFAppEditContentContext* context)
    {
        const PDFContentContainerPointer container = context ? context->getContainer() : PDFContentContainerPointer();
        const std::vector<PDFContentNodeReference>& nodes = context ? context->getSelection()->getNodes() : std::vector<PDFContentNodeReference>();
        if (!container || nodes.size() != 1 || nodes.front().container != container->getKey())
        {
            return PDFContentNodeReference();
        }
        const PDFContentNodePointer node = container->getNode(nodes.front().node);
        return (node && node->getKind() == PDFContentNodeKind::Image) ? nodes.front() : PDFContentNodeReference();
    }

    /// The one selected Image node, which the user may change; not valid otherwise
    static PDFContentNodeReference getChangeableImage(const PDFAppEditContentContext* context)
    {
        const PDFContentNodeReference image = getSelectedImage(context);
        return (image.isValid() && context->isNodeChangeable(image)) ? image : PDFContentNodeReference();
    }

    /// The text of the size label of the frames: "164.0 × 76.5 pt · 562 ppi" (the resolution of an image only)
    static QString getPlacementLabel(const QSizeF& size, const QSize& pixels)
    {
        const int resolution = getResolution(pixels, size);
        return resolution > 0 ? tr("%1 · %2 ppi").arg(formatSize(size), PDFAppLocale::formatNumber(resolution)) : formatSize(size);
    }

    /// A label of the canvas on bg/accent in the coordinates of the device: its top left corner at \p topLeft
    static void drawLabel(QPainter* painter, const QPointF& topLeft, const QString& text)
    {
        const QFontMetricsF metrics(getLabelFont());
        const QRectF rectangle(topLeft, QSizeF(metrics.horizontalAdvance(text) + 2.0 * LABEL_PADDING_X, metrics.height() + 2.0 * LABEL_PADDING_Y));
        painter->setPen(Qt::NoPen);
        painter->setBrush(getColor(PDFThemeColors::BgAccent));
        painter->drawRoundedRect(rectangle, LABEL_RADIUS, LABEL_RADIUS);
        painter->setFont(getLabelFont());
        painter->setPen(getColor(PDFThemeColors::IconOnAccent));
        painter->drawText(rectangle, Qt::AlignCenter, text);
    }

    /// The height of a label in pixels of the screen
    static qreal getLabelHeight()
    {
        return QFontMetricsF(getLabelFont()).height() + 2.0 * LABEL_PADDING_Y;
    }

    /// The breadcrumb of an image: "Page 3" › "Image"
    static QStringList getImagePath(const PDFAppEditContentContext* context)
    {
        return { tr("Page %1").arg(PDFAppLocale::formatNumber(context->getPageIndex() + 1)), tr("Image") };
    }

    /// The pixels of the image XObject of an Image node as the session sees it (/Width, /Height); empty when unknown
    static QSize getImagePixels(const PDFAppEditContentContext* context, const PDFContentNodeReference& image)
    {
        const PDFContentContainerPointer container = context->getSession()->getContainer(image.container);
        const PDFContentNodePointer node = container ? container->getNode(image.node) : PDFContentNodePointer();
        if (!node || node->getKind() != PDFContentNodeKind::Image || node->getData().isInlineImage)
        {
            return QSize();
        }
        const PDFObject object = node->getData().xobject.isValid() ? context->getSession()->getObjectByReference(node->getData().xobject)
                                                                    : context->getSession()->getObject(container->getResources().getObject(PDFContentResourceCategory::XObject, node->getData().resourceName));
        if (!object.isStream())
        {
            return QSize();
        }
        const PDFObject width = context->getSession()->getObject(object.getStream()->getDictionary()->get("Width"));
        const PDFObject height = context->getSession()->getObject(object.getStream()->getDictionary()->get("Height"));
        if (!width.isInt() || !height.isInt() || width.getInteger() < 1 || height.getInteger() < 1 ||
            width.getInteger() > std::numeric_limits<int>::max() || height.getInteger() > std::numeric_limits<int>::max())
        {
            return QSize();
        }
        return QSize(int(width.getInteger()), int(height.getInteger()));
    }

    /// The image formats of mime data ("image/..."), the formats image/svg... first; the formats only, no data
    static QStringList getImageFormats(const QMimeData* mimeData)
    {
        QStringList formats;
        for (const QString& format : mimeData->formats())
        {
            if (format.startsWith(QLatin1String("image/svg"), Qt::CaseInsensitive))
            {
                formats.prepend(format);
            }
            else if (format.startsWith(QLatin1String("image/"), Qt::CaseInsensitive))
            {
                formats.append(format);
            }
        }
        return formats;
    }

    /// The suffix of a local file is of an image of QImageReader or of an SVG (no access to the file system)
    static bool isImageFileName(const QString& fileName)
    {
        const QByteArray suffix = QFileInfo(fileName).suffix().toLower().toLatin1();
        if (suffix.isEmpty() || suffix == "pdf")
        {
            return false;
        }
        return suffix == "svg" || suffix == "svgz" || QImageReader::supportedImageFormats().contains(suffix);
    }
};

// ---------------------------------------------------------------- PDFAppEditContentImageService

PDFAppEditContentImageService::PDFAppEditContentImageService(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_context(context)
{
    // A drop is placed only into the session it was made in (the context is a foreign sender: the service is its
    // child, but the context is not of its subtree)
    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentImageService::onSessionReplaced);
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::containerChanged, this, &PDFAppEditContentImageService::onContainerChanged);
    }
}

PDFAppEditContentImageService::~PDFAppEditContentImageService() = default;

PDFAppEditContentImageService* PDFAppEditContentImageService::get(const PDFAppEditContentContext* context)
{
    return context ? qobject_cast<PDFAppEditContentImageService*>(context->getService(QString::fromLatin1(SERVICE_ID))) : nullptr;
}

QSizeF PDFAppEditContentImageService::getFileSize() const
{
    if (m_source)
    {
        return m_source->getSize();
    }
    return m_picture ? m_picture->size : QSizeF();
}

QSize PDFAppEditContentImageService::getFilePixels() const
{
    return m_source ? m_source->getPixels() : QSize();
}

void PDFAppEditContentImageService::requestPlaceFile()
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    PDFAppFileDialogs::requestOpenImageFileName(context->getDialogParent(), QString(), this, &PDFAppEditContentImageService::onPlaceFileChosen);
}

void PDFAppEditContentImageService::clearFile()
{
    const bool isChanged = hasFile() || m_isReading;
    m_source.reset();
    m_picture.reset();
    m_fileName.clear();
    if (m_isReading && m_readingPurpose == Purpose::Place)
    {
        // The reading of the placement is dropped (its watcher goes, the job ends in the pool)
        if (QFutureWatcher<ReadResult>* watcher = m_watcher.data())
        {
            m_watcher = nullptr;
            watcher->deleteLater();
        }
        m_isReading = false;
    }
    if (isChanged)
    {
        notifyChanged();
    }
}

void PDFAppEditContentImageService::requestReplace(const PDFContentNodeReference& image)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this) || !image.isValid() || !canStartReading())
    {
        return;
    }
    m_replaceTarget = image;
    PDFAppFileDialogs::requestOpenImageFileName(context->getDialogParent(), QString(), this, &PDFAppEditContentImageService::onReplaceFileChosen);
}

void PDFAppEditContentImageService::readDroppedFile(const QString& filePath, const QPointF& pagePoint)
{
    if (canStartReading())
    {
        rememberDropPlace(pagePoint);
        startReading(QtConcurrent::run(&PDFAppEditContentImageService::readFile, filePath), Purpose::Drop);
    }
}

bool PDFAppEditContentImageService::readDroppedData(const QByteArray& data, const QPointF& pagePoint)
{
    if (!canStartReading())
    {
        return false;
    }
    rememberDropPlace(pagePoint);
    return startReading(QtConcurrent::run(&PDFAppEditContentImageService::readData, data, QString()), Purpose::Drop);
}

void PDFAppEditContentImageService::requestSave(const PDFContentNodeReference& image)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this) || !image.isValid())
    {
        return;
    }
    m_saveTarget = image;
    PDFAppFileDialogs::requestSaveImageFileName(context->getDialogParent(), QStringLiteral("image.png"), this, &PDFAppEditContentImageService::onSaveFileChosen);
}

void PDFAppEditContentImageService::beginCrop(const PDFContentNodeReference& image)
{
    m_cropTarget = image;
    m_cropPart = QRectF(0.0, 0.0, 1.0, 1.0);
    m_isCropDiscard = false;
    const PDFAppEditContentContext* context = m_context.data();
    const PDFContentContainerPointer container = context && image.isValid() ? context->getSession()->getContainer(image.container) : PDFContentContainerPointer();
    if (container)
    {
        m_cropPart = PDFContentImageCommands::getCropRectangle(*container, image.node).value_or(QRectF(0.0, 0.0, 1.0, 1.0));
    }
    notifyChanged();
}

void PDFAppEditContentImageService::endCrop()
{
    if (!m_cropTarget.isValid())
    {
        return;
    }
    m_cropTarget = PDFContentNodeReference();
    notifyChanged();
}

void PDFAppEditContentImageService::setCropPart(const QRectF& part)
{
    const QRectF normalized = part.normalized().intersected(QRectF(0.0, 0.0, 1.0, 1.0));
    if (normalized.width() < PDFAppEditContentImageToolsHelper::MINIMUM_CROP_PART || normalized.height() < PDFAppEditContentImageToolsHelper::MINIMUM_CROP_PART ||
        normalized == m_cropPart)
    {
        return;
    }
    m_cropPart = normalized;
    notifyChanged();
}

void PDFAppEditContentImageService::setCropDiscard(bool isDiscard)
{
    if (m_isCropDiscard != isDiscard)
    {
        m_isCropDiscard = isDiscard;
        notifyChanged();
    }
}

void PDFAppEditContentImageService::applyCrop()
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this) || !m_cropTarget.isValid())
    {
        return;
    }

    const PDFContentNodeReference target = m_cropTarget;
    const QRectF part = m_cropPart;
    const bool isDiscard = m_isCropDiscard;
    QPointer<PDFAppEditContentImageService> guard(this);
    if (context->isNodeChangeable(target))
    {
        context->execute(PDFContentImageCommands::createCropImage(target, part, isDiscard));
    }
    if (guard && m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->getToolController()->activateSelectTool();
    }
}

void PDFAppEditContentImageService::cancelCrop()
{
    if (m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->getToolController()->activateSelectTool();
    }
}

std::optional<QTransform> PDFAppEditContentImageService::getImageToPageMatrix(const PDFAppEditContentContext* context, const PDFContentNodeReference& image)
{
    const PDFContentContainerPointer container = context && image.isValid() ? context->getSession()->getContainer(image.container) : PDFContentContainerPointer();
    const PDFContentNodePointer node = container ? container->getNode(image.node) : PDFContentNodePointer();
    if (!node || node->getKind() != PDFContentNodeKind::Image || !node->getState())
    {
        return std::nullopt;
    }

    // The image is drawn in its unit square at T x CTM (T: the effective override - its own and those of its ancestors)
    const std::optional<PDFContentStateOverride> override = container->getEffectiveOverride(image.node);
    const QTransform transform = override ? override->transform : QTransform();
    const std::optional<QTransform> toPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), image.container, context->getIsolationPath());
    if (!toPage)
    {
        return std::nullopt;
    }
    return transform * node->getState()->getCurrentTransformationMatrix() * *toPage;
}

PDFAppEditContentImageService::ReadResult PDFAppEditContentImageService::readFile(const QString& filePath)
{
    // A worker: the bytes once (the limit of the size first), then what they are
    const QString fileName = QFileInfo(filePath).fileName();
    QString errorText;
    const QByteArray data = PDFContentImageFactory::readFileData(filePath, PDFContentImageFactory::MAXIMUM_FILE_SIZE, &errorText);
    if (data.isNull())
    {
        ReadResult result;
        result.fileName = fileName;
        result.errorText = errorText;
        return result;
    }
    return readData(data, fileName);
}

PDFAppEditContentImageService::ReadResult PDFAppEditContentImageService::readData(const QByteArray& data, const QString& fileName)
{
    // A worker: an SVG through its check pass and the render (pdfcontentpaintdevice.h: any thread), any other data
    // by the factory, which refuses everything the SVG plugin of Qt would render (PDFContentImageFactory::isSvg).
    // The messages of Qt of one read go to the log only up to a number: a file can make Qt warn for every element,
    // and the log of the day is bounded (the rest is dropped, one line says how many)
    const PDFAppLogMessageLimit messageLimit(PDFAppEditContentImageToolsHelper::MAXIMUM_LOG_MESSAGES);
    ReadResult result;
    result.fileName = fileName;
    if (PDFContentImageFactory::isSvg(data))
    {
        result.picture = PDFContentPaintDevice::readSvg(data, fileName, &result.errorText);
        return result;
    }
    result.image = PDFContentImageFactory::read(data, fileName, &result.errorText);
    return result;
}

void PDFAppEditContentImageService::retire()
{
    // The result of a reading or of a saving never comes (the watchers are children: they go with the service)
    if (QFutureWatcher<ReadResult>* watcher = m_watcher.data())
    {
        m_watcher = nullptr;
        watcher->disconnect(this);
    }
    if (QFutureWatcher<SaveResult>* watcher = m_saveWatcher.data())
    {
        m_saveWatcher = nullptr;
        watcher->disconnect(this);
    }
    m_isReading = false;
    m_pendingDrop.reset();
}

bool PDFAppEditContentImageService::canStartReading()
{
    if (!m_context || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }
    if (m_isReading || m_pendingDrop)
    {
        // One reading at a time: the reading of the tool Image, of a drop or of Replace... is never lost silently
        showNotice(PDFAppEditContentImageToolsHelper::tr("The image was not read"),
                   PDFAppEditContentImageToolsHelper::tr("Another image file is still being read. Wait until it is read, then try again."));
        return false;
    }
    return true;
}

bool PDFAppEditContentImageService::startReading(QFuture<ReadResult> future, Purpose purpose)
{
    if (!m_context || PDFDeferredDeletion::isRetired(this) || m_isReading)
    {
        // The callers ask canStartReading first: the job of a refused request ends in the pool, its result unread
        return false;
    }

    m_readingPurpose = purpose;
    m_isReading = true;
    QFutureWatcher<ReadResult>* watcher = new QFutureWatcher<ReadResult>(this);
    m_watcher = watcher;
    connect(watcher, &QFutureWatcher<ReadResult>::finished, this, &PDFAppEditContentImageService::onReadingFinished);
    watcher->setFuture(std::move(future));
    notifyChanged();
    return true;
}

void PDFAppEditContentImageService::rememberDropPlace(const QPointF& pagePoint)
{
    // Where the drop was made: the result is placed there only while all of it is still current (isDropPlaceCurrent)
    m_dropPoint = pagePoint;
    m_dropPageIndex = m_context ? m_context->getPageIndex() : -1;
    m_dropContainer = m_context ? m_context->getContainerKey() : PDFContentContainerKey();
    m_dropRoot = m_context ? m_context->getEditedRoot() : PDFContentNodeReference();
    m_dropSessionGeneration = m_sessionGeneration;
}

bool PDFAppEditContentImageService::isDropPlaceCurrent() const
{
    const PDFAppEditContentContext* context = m_context.data();
    return context && m_dropSessionGeneration == m_sessionGeneration && context->getPageIndex() == m_dropPageIndex &&
           context->getContainerKey() == m_dropContainer && context->getEditedRoot() == m_dropRoot && context->isEditingAllowed();
}

void PDFAppEditContentImageService::onSessionReplaced()
{
    ++m_sessionGeneration;
}

void PDFAppEditContentImageService::onContainerChanged()
{
    // A drop read while the page was being loaded is decided when the page is there - from the event loop (the other
    // slots of the signal run first; the decision may activate a tool)
    if (m_pendingDrop && m_context && m_context->getContainer() && !PDFDeferredDeletion::isRetired(this))
    {
        QMetaObject::invokeMethod(this, &PDFAppEditContentImageService::deliverPendingDrop, Qt::QueuedConnection);
    }
}

void PDFAppEditContentImageService::deliverPendingDrop()
{
    if (!m_pendingDrop || !m_context || !m_context->getContainer() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    const ReadResult result = *m_pendingDrop;
    m_pendingDrop.reset();
    deliver(result, Purpose::Drop);
}

void PDFAppEditContentImageService::onPlaceFileChosen(const QString& filePath)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    if (filePath.isEmpty())
    {
        // Canceled: the tool Image has nothing to place - back to Select
        if (context->getToolController()->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::IMAGE) && !hasFile())
        {
            context->getToolController()->activateSelectTool();
        }
        return;
    }
    QPointer<PDFAppEditContentImageService> guard(this);
    if (canStartReading())
    {
        startReading(QtConcurrent::run(&PDFAppEditContentImageService::readFile, filePath), Purpose::Place);
    }
    else if (guard && m_context && !hasFile() && m_context->getToolController()->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::IMAGE))
    {
        // Another file (of a drop, of Replace...) is still being read - the notice says so. The tool has no file and no
        // dialog now: back to Select, as after a canceled dialog
        m_context->getToolController()->activateSelectTool();
    }
}

void PDFAppEditContentImageService::onReplaceFileChosen(const QString& filePath)
{
    if (!filePath.isEmpty() && m_replaceTarget.isValid() && canStartReading())
    {
        startReading(QtConcurrent::run(&PDFAppEditContentImageService::readFile, filePath), Purpose::Replace);
    }
}

QByteArray PDFAppEditContentImageService::getSaveFormat(QString* filePath)
{
    // The format of the suffix of the name, when the installation writes it; else PNG and the suffix of PNG
    const QByteArray suffix = QFileInfo(*filePath).suffix().toLower().toLatin1();
    const QList<QByteArray> formats = QImageWriter::supportedImageFormats();
    for (const char* format : { "png", "jpg", "jpeg", "bmp", "tif", "tiff", "webp" })
    {
        if (suffix == format && formats.contains(suffix))
        {
            return suffix;
        }
    }
    *filePath += QStringLiteral(".png");
    return QByteArray("png");
}

PDFAppEditContentImageService::SaveResult PDFAppEditContentImageService::saveImage(PDFDocumentPointer document, PDFObjectReference image, const QString& filePath, const QByteArray& format)
{
    return saveImage(std::move(document), image, filePath, format, false);
}

PDFAppEditContentImageService::SaveResult PDFAppEditContentImageService::saveImage(PDFDocumentPointer document, PDFObjectReference image, const QString& filePath, const QByteArray& format, bool isNewFileOnly)
{
    // A worker: the core of convert.extract-images decodes the image of the document (its masks as the alpha; its
    // limits bound the pixels), QImageWriter codes it in the format of the name
    SaveResult result;
    PDFDocumentImageList::Item item;
    item.key.reference = image;
    item.kind = PDFDocumentImageList::Kind::XObject;
    const PDFObject& object = document->getObjectByReference(image);
    if (object.isStream())
    {
        const PDFObject& softMask = object.getStream()->getDictionary()->get("SMask");
        const PDFObject& mask = object.getStream()->getDictionary()->get("Mask");
        item.softMaskReference = softMask.isReference() ? softMask.getReference() : PDFObjectReference();
        item.maskReference = mask.isReference() ? mask.getReference() : PDFObjectReference();
    }

    const QImage decoded = PDFDocumentToolExtractImages::readImage(document.data(), item, PDFCMSPointer(), nullptr, &result.errorText);
    if (decoded.isNull())
    {
        return result;
    }
    // A name the dialog showed: the user has answered its question about an existing file. Another name (the suffix
    // of the format was added to it): only a new file - the open creates it, or fails when it exists
    QFile file(filePath);
    if (!file.open(isNewFileOnly ? (QIODevice::WriteOnly | QIODevice::NewOnly) : (QIODevice::WriteOnly | QIODevice::Truncate)))
    {
        result.errorText = (isNewFileOnly && file.exists()) ? PDFAppEditContentImageToolsHelper::tr("The file %1 exists already. Choose a name with the suffix of an image format (png, jpg, bmp, tif, webp).").arg(QFileInfo(filePath).fileName())
                                                           : file.errorString();
        return result;
    }
    QImageWriter writer(&file, format);
    if (!writer.write(decoded))
    {
        result.errorText = writer.errorString();
        return result;
    }
    result.filePath = filePath;
    return result;
}

void PDFAppEditContentImageService::onSaveFileChosen(const QString& filePath)
{
    PDFAppEditContentContext* context = m_context.data();
    const PDFContentNodeReference target = m_saveTarget;
    m_saveTarget = PDFContentNodeReference();
    if (!context || PDFDeferredDeletion::isRetired(this) || filePath.isEmpty() || !target.isValid())
    {
        return;
    }

    // An image object of the document: an image made in this session is no object of the document yet; an inline
    // image has no object at all
    const PDFContentContainerPointer container = context->getSession()->getContainer(target.container);
    const PDFContentNodePointer node = container ? container->getNode(target.node) : PDFContentNodePointer();
    const PDFDocumentPointer document = context->getSession()->getDocumentWithReplacedObjects();
    if (!node || !document)
    {
        return;
    }
    if (node->getData().isInlineImage)
    {
        showNotice(PDFAppEditContentImageToolsHelper::tr("The image was not saved"), PDFAppEditContentImageToolsHelper::tr("An inline image cannot be saved."));
        return;
    }
    if (!node->getData().xobject.isValid() || node->getData().xobject.generation == PDFContentEditSession::NEW_OBJECT_GENERATION)
    {
        showNotice(PDFAppEditContentImageToolsHelper::tr("The image was not saved"), PDFAppEditContentImageToolsHelper::tr("The image is new. Apply the changes first."));
        return;
    }

    // The decoding and the coding in a worker (up to 64 megapixels: seconds); a saving at a time
    if (m_saveWatcher)
    {
        showNotice(PDFAppEditContentImageToolsHelper::tr("The image was not saved"),
                   PDFAppEditContentImageToolsHelper::tr("Another image is still being saved. Wait until it is saved, then try again."));
        return;
    }
    // The name written is the name the dialog showed, or - with the suffix of the format added - a file, which does
    // not exist yet (the dialog asked about the shown name only)
    QString path = filePath;
    const QByteArray format = getSaveFormat(&path);
    const bool isNewFileOnly = path != filePath;
    QFutureWatcher<SaveResult>* watcher = new QFutureWatcher<SaveResult>(this);
    m_saveWatcher = watcher;
    connect(watcher, &QFutureWatcher<SaveResult>::finished, this, &PDFAppEditContentImageService::onSavingFinished);
    SaveResult (*save)(PDFDocumentPointer, PDFObjectReference, const QString&, const QByteArray&, bool) = &PDFAppEditContentImageService::saveImage;
    watcher->setFuture(QtConcurrent::run(save, document, node->getData().xobject, path, format, isNewFileOnly));
}

void PDFAppEditContentImageService::onSavingFinished()
{
    QFutureWatcher<SaveResult>* watcher = m_saveWatcher.data();
    if (!watcher || sender() != watcher || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const SaveResult result = watcher->future().result();
    m_saveWatcher = nullptr;
    watcher->deleteLater();
    if (result.filePath.isEmpty())
    {
        showNotice(PDFAppEditContentImageToolsHelper::tr("The image was not saved"), result.errorText);
    }
}

void PDFAppEditContentImageService::onReadingFinished()
{
    QFutureWatcher<ReadResult>* watcher = m_watcher.data();
    if (!watcher || sender() != watcher || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const ReadResult result = watcher->future().result();
    m_watcher = nullptr;
    watcher->deleteLater();
    m_isReading = false;
    deliver(result, m_readingPurpose);
}

void PDFAppEditContentImageService::deliver(const ReadResult& result, Purpose purpose)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context)
    {
        return;
    }

    const PDFContentImageSourcePointer source = result.image;
    const PDFContentVectorPicturePointer picture = result.picture;
    const QString errorText = result.errorText;

    QPointer<PDFAppEditContentImageService> guard(this);
    if (!source && !picture)
    {
        // zadani_gui.md 4.27: a notice at once, nothing is placed; the tool Image returns to Select
        showNotice(PDFAppEditContentImageToolsHelper::tr("The image file cannot be placed"), errorText);
        if (guard && purpose == Purpose::Place && m_context && m_context->getToolController()->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::IMAGE))
        {
            m_context->getToolController()->activateSelectTool();
        }
        if (guard)
        {
            notifyChanged();
        }
        return;
    }

    // The parts of an SVG left out by its check pass (pdfcontentpaintdevice.h, item 2): a notice, the rest is placed
    if (picture && (picture->droppedPictures > 0 || picture->droppedEffects > 0 || picture->droppedTextStrokes > 0))
    {
        const QString pictures = PDFAppEditContentImageToolsHelper::tr("%Ln picture(s)", nullptr, picture->droppedPictures);
        const QString effects = PDFAppEditContentImageToolsHelper::tr("%Ln effect(s)", nullptr, picture->droppedEffects);
        // The outline (stroke) of a text is never drawn: only the fill of a text is placed (pdfcontentpaintdevice.h,
        // item 6)
        const QString text = picture->droppedTextStrokes > 0
                                 ? PDFAppEditContentImageToolsHelper::tr("%1, %2 and %3 of the SVG were left out; the rest is placed as paths.")
                                       .arg(pictures, effects, PDFAppEditContentImageToolsHelper::tr("the outlines of %Ln text(s)", nullptr, picture->droppedTextStrokes))
                                 : PDFAppEditContentImageToolsHelper::tr("%1 and %2 of the SVG were left out; the rest is placed as paths.").arg(pictures, effects);
        showNotice(PDFAppEditContentImageToolsHelper::tr("Parts of the SVG were left out"), text);
        if (!guard || !m_context)
        {
            return;
        }
    }

    switch (purpose)
    {
        case Purpose::Place:
        {
            m_source = source;
            m_picture = picture;
            m_fileName = result.fileName;

            // The tool again: the cards of the file are built (activeToolChanged); the file stays over it
            if (context->getToolController()->getActiveToolId() == QLatin1String(PDFAppEditContentToolIds::IMAGE))
            {
                m_isReactivating = true;
                context->getToolController()->activateTool(QString::fromLatin1(PDFAppEditContentToolIds::IMAGE));
                if (guard)
                {
                    m_isReactivating = false;
                }
            }
            if (guard)
            {
                notifyChanged();
            }
            return;
        }

        case Purpose::Replace:
        {
            const PDFContentNodeReference target = m_replaceTarget;
            m_replaceTarget = PDFContentNodeReference();
            if (picture)
            {
                showNotice(PDFAppEditContentImageToolsHelper::tr("The image was not replaced"), PDFContentImageCommands::tr("An SVG file replaces no image: place it and delete the image."));
                return;
            }
            if (!context->isNodeChangeable(target))
            {
                return;
            }

            // The smoothing of the old image is kept
            const PDFContentContainerPointer container = context->getSession()->getContainer(target.container);
            const PDFContentNodePointer node = container ? container->getNode(target.node) : PDFContentNodePointer();
            bool isInterpolated = false;
            if (node && node->getData().xobject.isValid())
            {
                const PDFObject image = context->getSession()->getObjectByReference(node->getData().xobject);
                const PDFObject interpolate = image.isStream() ? context->getSession()->getObject(image.getStream()->getDictionary()->get("Interpolate")) : PDFObject();
                isInterpolated = interpolate.isBool() && interpolate.getBool();
            }
            context->execute(PDFContentImageCommands::createReplaceImage(target, source, isInterpolated));
            return;
        }

        case Purpose::Drop:
        {
            // Placed only where it was dropped: the page, the edited container and the session of the drop (the read
            // takes a while); otherwise the file becomes the file of the tool Image - its ghost, the user places it.
            // The shown page is being loaded: decided when it is there (onContainerChanged).
            if (!context->getContainer())
            {
                m_pendingDrop = result;
                return;
            }
            if (!isDropPlaceCurrent())
            {
                if (context->isEditingAllowed())
                {
                    chooseFile(result);
                }
                else
                {
                    showNotice(PDFAppEditContentImageToolsHelper::tr("The image was not placed"),
                               PDFAppEditContentImageToolsHelper::tr("The page cannot be changed now. Switch off Preview and drop the image again."));
                }
                return;
            }

            const QSizeF size = source ? source->getSize() : picture->size;
            const QRectF rectangle(m_dropPoint.x() - size.width() / 2.0, m_dropPoint.y() - size.height() / 2.0, size.width(), size.height());
            const bool isInterpolated = context->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::IMAGE_SMOOTH));
            context->execute(PDFAppEditContentImageToolsHelper::createPlaceCommand(context, source, picture, rectangle, isInterpolated));
            return;
        }
    }
}

void PDFAppEditContentImageService::chooseFile(const ReadResult& result)
{
    PDFAppEditContentContext* context = m_context.data();
    if (!context || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    m_source = result.image;
    m_picture = result.picture;
    m_fileName = result.fileName;

    // The tool Image with the file (activated again, when it is active: its cards are built for the file); the file
    // stays over the activation
    QPointer<PDFAppEditContentImageService> guard(this);
    m_isReactivating = true;
    context->getToolController()->activateTool(QString::fromLatin1(PDFAppEditContentToolIds::IMAGE));
    if (!guard)
    {
        return;
    }
    m_isReactivating = false;
    notifyChanged();
}

void PDFAppEditContentImageService::showNotice(const QString& title, const QString& text)
{
    if (!m_context || text.isEmpty())
    {
        return;
    }
    PDFAppEditContentNoticeRequest request;
    request.id = QStringLiteral("image");
    request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
    request.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
    request.title = title;
    request.text = text;
    m_context->showNotice(request);
}

void PDFAppEditContentImageService::notifyChanged()
{
    if (m_context && !PDFDeferredDeletion::isRetired(this))
    {
        m_context->getToolController()->requestStateUpdate();
        Q_EMIT stateChanged();
    }
}

// ---------------------------------------------------------------- the tool Image

/// The tool Image (frame -image-place): the file of the service, then its ghost; a click places it at its size, a drag
/// sets its frame (the proportions kept, Shift frees them)
class PDFAppEditContentImageTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageTool)

public:
    using Helper = PDFAppEditContentImageToolsHelper;

    explicit PDFAppEditContentImageTool(PDFAppEditContentContext* context) :
        PDFAppEditContentTool(context)
    {
    }

    PDFAppEditContentImageService* getService() const { return PDFAppEditContentImageService::get(getContext()); }

    virtual void activate(const PDFAppEditContentToolRequest& request) override
    {
        Q_UNUSED(request);
        m_isPressed = false;
        PDFAppEditContentImageService* service = getService();
        if (service && !service->hasFile() && !service->isReadingFile())
        {
            service->requestPlaceFile();
        }
        if (isAlive())
        {
            update();
        }
    }

    virtual void deactivate() override
    {
        m_isPressed = false;
        m_hoverPoint.reset();
        m_rectangle = QRectF();
        endSnap();
        PDFAppEditContentImageService* service = getService();
        if (service && !service->isReactivating())
        {
            service->clearFile();
        }
    }

    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override
    {
        PDFAppEditContentImageService* service = getService();
        if (event->button() != Qt::LeftButton || !service || !service->hasFile())
        {
            return;
        }
        m_isPressed = true;
        m_pressPoint = scenePoint;
        m_currentPoint = scenePoint;
        m_hoverPoint = scenePoint;
        m_modifiers = event->modifiers();
        updateRectangle();
        update();
    }

    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override
    {
        m_hoverPoint = scenePoint;
        m_modifiers = event->modifiers();
        if (m_isPressed)
        {
            m_currentPoint = scenePoint;
        }
        updateRectangle();
        update();
    }

    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton || !m_isPressed)
        {
            return;
        }
        m_currentPoint = scenePoint;
        m_modifiers = event->modifiers();
        updateRectangle();
        place(m_rectangle);
    }

    virtual void modifiersChanged(Qt::KeyboardModifiers modifiers) override
    {
        m_modifiers = modifiers;
        updateRectangle();
        update();
    }

    virtual bool cancel() override
    {
        if (m_isPressed)
        {
            m_isPressed = false;
            updateRectangle();
            update();
            return true;
        }
        if (PDFAppEditContentImageService* service = getService())
        {
            service->clearFile();
        }
        return false;
    }

    virtual bool isDragActive() const override { return m_isPressed; }

    virtual QString getStatusText() const override
    {
        const PDFAppEditContentImageService* service = getService();
        if (service && service->isReadingFile())
        {
            return tr("Image: reading the file…");
        }
        if (service && service->hasFile())
        {
            // The tool first, the snap after it (the frame -pen: "Pen: snapped to …"): the form of the snap text inside
            // of a sentence
            const QString snap = getEmbeddedSnapText();
            if (snap.isEmpty())
            {
                return tr("Image: click to place the image at its size · drag to set another size, the proportions are kept · Esc cancels");
            }
            return tr("Image: %1 · click to place the image at its size · drag to set another size, the proportions are kept · Esc cancels").arg(snap);
        }
        return tr("Image: choose an image or an SVG file in the dialog");
    }

    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override
    {
        PDFAppEditContentToolSelectionInfo info;
        const PDFAppEditContentImageService* service = getService();
        if (!service || (!service->hasFile() && !service->isReadingFile()))
        {
            return info;
        }

        // The frame -image-place: "New image" / "Site photo.jpg · 1,280 × 598 px" / the note
        info.badge = tr("New");
        info.title = tr("New image");
        if (service->isReadingFile())
        {
            info.subtitle = tr("Reading the file…");
            return info;
        }
        const QSize pixels = service->getFilePixels();
        info.subtitle = pixels.isEmpty() ? tr("%1 · SVG, placed as paths").arg(service->getFileName())
                                         : tr("%1 · %2 px").arg(service->getFileName(), Helper::formatPixels(pixels));
        info.note = tr("The file was chosen in the dialog of the Image tool. Click the page to place it, or drag a frame to set its size. Choose Image again to pick another file.");
        return info;
    }

    virtual QCursor getCursor(const QPointF& scenePoint) const override
    {
        Q_UNUSED(scenePoint);
        const PDFAppEditContentImageService* service = getService();
        return QCursor((service && service->hasFile()) ? Qt::CrossCursor : Qt::ArrowCursor);
    }

    virtual QRectF getPreviewRectangle(qreal pixelSize) const override
    {
        const QRectF rectangle = getPlacementRectangle();
        if (rectangle.isNull())
        {
            return QRectF();
        }
        // The label above the frame: its height and a width of 300 px at most (the label is drawn in the device)
        const qreal margin = (Helper::getLabelHeight() + Helper::LABEL_GAP + 4.0) * pixelSize;
        return rectangle.adjusted(-4.0 * pixelSize, -margin, qMax(4.0 * pixelSize, 300.0 * pixelSize - rectangle.width()), margin);
    }

    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override
    {
        Q_UNUSED(paintContext);
        const QRectF rectangle = getPlacementRectangle();
        const PDFAppEditContentImageService* service = getService();
        if (rectangle.isNull() || !service)
        {
            return;
        }

        // The ghost (a light placeholder of the image) and its frame: 1 px bg/accent, no handles
        painter->setPen(Helper::getAccentPen(1.0));
        QColor ghost = Helper::getColor(PDFThemeColors::BgSurface);
        ghost.setAlphaF(0.6f);
        painter->setBrush(ghost);
        painter->drawRect(rectangle);

        // The label above the frame, left-aligned with it, 4 px between (in the device: the view flips the scene)
        const QRectF device = painter->worldTransform().mapRect(rectangle);
        const QString text = Helper::getPlacementLabel(rectangle.size(), service->getFilePixels());
        PDFPainterStateGuard guard(painter);
        painter->resetTransform();
        painter->setRenderHint(QPainter::Antialiasing, true);
        Helper::drawLabel(painter, QPointF(device.left(), device.top() - Helper::LABEL_GAP - Helper::getLabelHeight()), text);
    }

    /// The rectangle of the page the image is placed into now (updateRectangle)
    QRectF getPlacementRectangle() const { return m_rectangle; }

private:
    /// The rectangle of the page the image is placed into now: at its size with its top left corner at the pointer, or
    /// the dragged frame (the proportions kept unless Shift), snapped (a query of a mouse event, never of a paint);
    /// empty without a file or a pointer
    void updateRectangle()
    {
        m_rectangle = QRectF();
        const PDFAppEditContentImageService* service = getService();
        const QSizeF size = service ? service->getFileSize() : QSizeF();
        if (size.isEmpty() || (!m_isPressed && !m_hoverPoint))
        {
            endSnap();
            return;
        }

        const QPointF anchor = m_isPressed ? m_pressPoint : *m_hoverPoint;
        QRectF rectangle(anchor.x(), anchor.y() - size.height(), size.width(), size.height());
        const PDFAppEditContentScene* scene = getContext()->getScene();
        const qreal pixelSize = scene ? scene->getPixelSize() : 1.0;
        const QPointF drag = m_currentPoint - m_pressPoint;
        if (m_isPressed && (std::abs(drag.x()) >= QApplication::startDragDistance() * pixelSize || std::abs(drag.y()) >= QApplication::startDragDistance() * pixelSize))
        {
            // The frame of the drag; the proportions of the file kept (the larger of the two scales), Shift frees them
            double width = std::abs(drag.x());
            double height = std::abs(drag.y());
            if (!m_modifiers.testFlag(Qt::ShiftModifier))
            {
                const double scale = qMax(width / size.width(), height / size.height());
                width = size.width() * scale;
                height = size.height() * scale;
            }
            const double left = drag.x() >= 0.0 ? m_pressPoint.x() : m_pressPoint.x() - width;
            const double bottom = drag.y() >= 0.0 ? m_pressPoint.y() : m_pressPoint.y() - height;
            rectangle = QRectF(left, bottom, qMax(width, 1.0), qMax(height, 1.0));
        }

        m_rectangle = rectangle.translated(snapRectangle(rectangle, m_modifiers));
    }

    void place(QRectF rectangle)
    {
        m_isPressed = false;
        m_rectangle = QRectF();
        PDFAppEditContentImageService* service = getService();
        PDFAppEditContentContext* context = getContext();
        endSnap();
        if (!service || !service->hasFile() || rectangle.isNull())
        {
            update();
            return;
        }

        const bool isInterpolated = context->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::IMAGE_SMOOTH));
        const PDFContentCommandPointer command = Helper::createPlaceCommand(context, service->getSource(), service->getPicture(), rectangle, isInterpolated);
        if (!context->execute(command) || !isAlive())
        {
            return;
        }

        // Multiple keeps the tool with its file; otherwise Select (deactivate forgets the file)
        getController()->finishGesture();
        if (isAlive())
        {
            update();
        }
    }

    bool m_isPressed = false;
    QPointF m_pressPoint;
    QPointF m_currentPoint;
    std::optional<QPointF> m_hoverPoint;
    Qt::KeyboardModifiers m_modifiers = Qt::NoModifier;
    QRectF m_rectangle;
};

// ---------------------------------------------------------------- the crop of an image

/// The mode IMAGE_CROP (frame -image-crop): the crop frame of the target image with its handles; Enter applies, Esc
/// cancels. The part lives in the service (the card Crop sets it too).
class PDFAppEditContentImageCropTool : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageCropTool)

public:
    using Helper = PDFAppEditContentImageToolsHelper;

    /// A handle of the crop frame: the sides it moves (a corner moves two)
    enum Side
    {
        None = 0x0,
        Left = 0x1,
        Right = 0x2,
        Bottom = 0x4,
        Top = 0x8
    };

    explicit PDFAppEditContentImageCropTool(PDFAppEditContentContext* context) :
        PDFAppEditContentTool(context)
    {
    }

    PDFAppEditContentImageService* getService() const { return PDFAppEditContentImageService::get(getContext()); }

    virtual void activate(const PDFAppEditContentToolRequest& request) override
    {
        m_dragSides = None;
        if (PDFAppEditContentImageService* service = getService())
        {
            service->beginCrop(request.target);
        }
        if (isAlive())
        {
            update();
        }
    }

    virtual void deactivate() override
    {
        m_dragSides = None;
        if (PDFAppEditContentImageService* service = getService())
        {
            service->endCrop();
        }
    }

    virtual void mousePress(QMouseEvent* event, const QPointF& scenePoint) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        m_dragSides = getSidesAt(scenePoint);
        update();
    }

    virtual void mouseMove(QMouseEvent* event, const QPointF& scenePoint) override
    {
        Q_UNUSED(event);
        PDFAppEditContentImageService* service = getService();
        const std::optional<QTransform> matrix = getImageToPage();
        if (m_dragSides == None || !service || !matrix || !matrix->isInvertible())
        {
            return;
        }

        // The point in the unit square of the image; the dragged sides follow it within the square
        const QPointF point = matrix->inverted().map(scenePoint);
        const double x = qBound(0.0, point.x(), 1.0);
        const double y = qBound(0.0, point.y(), 1.0);
        QRectF part = service->getCropPart();
        double left = part.left();
        double right = part.right();
        double bottom = part.top();
        double top = part.bottom();
        const double minimum = Helper::MINIMUM_CROP_PART;
        if (m_dragSides & Left)
        {
            left = qMin(x, right - minimum);
        }
        if (m_dragSides & Right)
        {
            right = qMax(x, left + minimum);
        }
        if (m_dragSides & Bottom)
        {
            bottom = qMin(y, top - minimum);
        }
        if (m_dragSides & Top)
        {
            top = qMax(y, bottom + minimum);
        }
        service->setCropPart(QRectF(QPointF(left, bottom), QPointF(right, top)));
        if (isAlive())
        {
            update();
        }
    }

    virtual void mouseRelease(QMouseEvent* event, const QPointF& scenePoint) override
    {
        Q_UNUSED(event);
        Q_UNUSED(scenePoint);
        m_dragSides = None;
        update();
    }

    virtual bool keyPress(QKeyEvent* event) override
    {
        PDFAppEditContentImageService* service = getService();
        if (service && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter))
        {
            service->applyCrop();
            return true;
        }
        return false;
    }

    virtual std::vector<PDFAppToolKey> getPageKeys() const override
    {
        PDFAppToolKeyGroup group;
        group.add(-1, PDFAppEditContentKeyboard::tr("Apply the crop"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) });
        return group.keys;
    }

    virtual bool cancel() override
    {
        if (m_dragSides != None)
        {
            m_dragSides = None;
            update();
            return true;
        }
        return false;
    }

    virtual bool isDragActive() const override { return m_dragSides != None; }

    virtual QString getStatusText() const override { return tr("Crop: drag the corners or the edges · Enter applies · Esc cancels"); }

    virtual QString getModeLabel() const override { return tr("Cropping the image"); }

    /// The pill of the mode with its icon (frame -image-crop: icon/image-crop)
    virtual QString getModeIconName() const override { return QStringLiteral("image-crop"); }

    virtual PDFAppEditContentToolSelectionInfo getSelectionInfo() const override
    {
        PDFAppEditContentToolSelectionInfo info;
        const PDFAppEditContentImageService* service = getService();
        if (!service || !service->getCropTarget().isValid())
        {
            return info;
        }

        // The frame -image-crop: "Image · cropping" / "1,280 × 598 px · crop 820 × 426 px" / "Page 3" › "Image"
        info.badge = tr("Image");
        info.title = tr("Image · cropping");
        const QSize pixels = Helper::getImagePixels(getContext(), service->getCropTarget());
        if (!pixels.isEmpty())
        {
            const QRectF part = service->getCropPart();
            const QSize kept(int(std::lround(part.width() * pixels.width())), int(std::lround(part.height() * pixels.height())));
            info.subtitle = tr("%1 px · crop %2 px").arg(Helper::formatPixels(pixels), Helper::formatPixels(kept));
        }
        info.path = Helper::getImagePath(getContext());
        return info;
    }

    virtual QCursor getCursor(const QPointF& scenePoint) const override
    {
        const int sides = m_dragSides != None ? m_dragSides : getSidesAt(scenePoint);
        if (sides == (Left | Top) || sides == (Right | Bottom))
        {
            return QCursor(Qt::SizeFDiagCursor);
        }
        if (sides == (Right | Top) || sides == (Left | Bottom))
        {
            return QCursor(Qt::SizeBDiagCursor);
        }
        if (sides == Left || sides == Right)
        {
            return QCursor(Qt::SizeHorCursor);
        }
        if (sides == Top || sides == Bottom)
        {
            return QCursor(Qt::SizeVerCursor);
        }
        return QCursor(Qt::ArrowCursor);
    }

    virtual QRectF getPreviewRectangle(qreal pixelSize) const override
    {
        const std::optional<QTransform> matrix = getImageToPage();
        if (!matrix)
        {
            return QRectF();
        }
        const qreal margin = (Helper::getLabelHeight() + Helper::HANDLE_SIZE + 2.0 * Helper::LABEL_GAP) * pixelSize;
        const QRectF box = matrix->mapRect(QRectF(0.0, 0.0, 1.0, 1.0));
        return box.adjusted(-margin, -margin, qMax(margin, 200.0 * pixelSize), margin);
    }

    virtual void paint(QPainter* painter, const PDFAppEditContentToolPaintContext& paintContext) const override
    {
        Q_UNUSED(paintContext);
        const PDFAppEditContentImageService* service = getService();
        const std::optional<QTransform> matrix = getImageToPage();
        if (!service || !matrix)
        {
            return;
        }

        // The dimmed parts outside of the crop (bg/surface at 65 %), the crop frame (1.5 px bg/accent), the handles
        const QPolygonF whole = matrix->map(QPolygonF(QRectF(0.0, 0.0, 1.0, 1.0)));
        const QPolygonF kept = matrix->map(QPolygonF(service->getCropPart()));
        QPainterPath dimmed;
        dimmed.addPolygon(whole);
        QPainterPath keptPath;
        keptPath.addPolygon(kept);
        QColor dim = Helper::getColor(PDFThemeColors::BgSurface);
        dim.setAlphaF(0.65f);
        painter->setPen(Qt::NoPen);
        painter->setBrush(dim);
        painter->drawPath(dimmed.subtracted(keptPath));

        painter->setPen(Helper::getAccentPen(1.5));
        painter->setBrush(Qt::NoBrush);
        painter->drawPolygon(kept);

        const QTransform world = painter->worldTransform();
        PDFPainterStateGuard guard(painter);
        painter->resetTransform();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setPen(Helper::getAccentPen(1.5));
        painter->setBrush(Helper::getColor(PDFThemeColors::BgSurface));
        for (const QPointF& point : getHandlePoints(service->getCropPart()))
        {
            const QPointF device = world.map(matrix->map(point));
            painter->drawRect(QRectF(device.x() - Helper::HANDLE_SIZE / 2.0, device.y() - Helper::HANDLE_SIZE / 2.0, Helper::HANDLE_SIZE, Helper::HANDLE_SIZE));
        }

        // The size label below the crop frame, left-aligned with it: "105.0 × 54.6 pt" - the W and H of the card Crop
        // (the lengths of the sides of the kept part on the page, also of a rotated image)
        const QRectF device = world.map(kept).boundingRect();
        Helper::drawLabel(painter, QPointF(device.left(), device.bottom() + Helper::LABEL_GAP + Helper::HANDLE_SIZE / 2.0), Helper::formatSize(getKeptSize(*matrix, service->getCropPart())));
    }

public:
    /// The size of the kept part on the page: the lengths of the two sides of the unit square under the matrix times
    /// the part (the W and H of the card Crop, pdfappeditcontentcards_image.cpp)
    static QSizeF getKeptSize(const QTransform& imageToPage, const QRectF& part)
    {
        const QPointF origin = imageToPage.map(QPointF(0.0, 0.0));
        const double width = QLineF(origin, imageToPage.map(QPointF(1.0, 0.0))).length();
        const double height = QLineF(origin, imageToPage.map(QPointF(0.0, 1.0))).length();
        return QSizeF(part.width() * width, part.height() * height);
    }

private:
    /// The image of the target in the default space of the page
    std::optional<QTransform> getImageToPage() const
    {
        const PDFAppEditContentImageService* service = getService();
        return service ? PDFAppEditContentImageService::getImageToPageMatrix(getContext(), service->getCropTarget()) : std::nullopt;
    }

    /// The eight handles of a part (the corners and the middles of the sides) in the unit square
    static std::vector<QPointF> getHandlePoints(const QRectF& part)
    {
        const QPointF center = part.center();
        return { part.topLeft(), QPointF(center.x(), part.top()), part.topRight(), QPointF(part.right(), center.y()),
                 part.bottomRight(), QPointF(center.x(), part.bottom()), part.bottomLeft(), QPointF(part.left(), center.y()) };
    }

    /// The sides of the handle under the point (the unit square has y up: the top of QRectF is the bottom side)
    int getSidesAt(const QPointF& scenePoint) const
    {
        const PDFAppEditContentImageService* service = getService();
        const std::optional<QTransform> matrix = getImageToPage();
        const PDFAppEditContentScene* scene = getContext()->getScene();
        if (!service || !matrix)
        {
            return None;
        }
        const qreal tolerance = Helper::HANDLE_TOLERANCE * (scene ? scene->getPixelSize() : 1.0);
        const QRectF part = service->getCropPart();
        const std::vector<QPointF> points = getHandlePoints(part);
        const int sides[8] = { Left | Bottom, Bottom, Right | Bottom, Right, Right | Top, Top, Left | Top, Left };
        for (size_t i = 0; i < points.size(); ++i)
        {
            const QPointF delta = matrix->map(points[i]) - scenePoint;
            if (std::abs(delta.x()) <= tolerance && std::abs(delta.y()) <= tolerance)
            {
                return sides[i];
            }
        }
        return None;
    }

    int m_dragSides = None;
};

// ---------------------------------------------------------------- entries

/// The tool Image of the toolbar (I)
class PDFAppEditContentImageToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageToolEntry)

public:
    PDFAppEditContentImageToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::IMAGE, .place = Place::Toolbar, .order = 300,
                                              .translate = &PDFAppEditContentImageToolEntry::tr,
                                              .title = QT_TR_NOOP("Image"),
                                              .description = QT_TR_NOOP("Choose a file, then place it on the page"),
                                              .iconName = "image", .key = QKeySequence(Qt::Key_I) })
    {
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentImageTool>(context); }

    /// The frame -image-place: Selection, Image, Placing, Transparency, Arrange
    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return { QLatin1String(PDFAppEditContentCardIds::SELECTION), QLatin1String(PDFAppEditContentCardIds::IMAGE), QLatin1String(PDFAppEditContentCardIds::PLACING),
                 QLatin1String(PDFAppEditContentCardIds::TRANSPARENCY), QLatin1String(PDFAppEditContentCardIds::ARRANGE) };
    }
};

/// The crop of an image (a mode): the editor of an Image node
class PDFAppEditContentImageCropToolEntry : public PDFAppEditContentDescribedToolEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageCropToolEntry)

public:
    PDFAppEditContentImageCropToolEntry() :
        PDFAppEditContentDescribedToolEntry({ .id = PDFAppEditContentToolIds::IMAGE_CROP, .place = Place::Mode, .order = 300,
                                              .translate = &PDFAppEditContentImageCropToolEntry::tr,
                                              .title = QT_TR_NOOP("Crop") })
    {
    }

    virtual bool isEditorOf(const PDFContentNode& node, const PDFContentContainer& container) const override
    {
        Q_UNUSED(container);
        return node.getKind() == PDFContentNodeKind::Image;
    }

    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const override { return std::make_unique<PDFAppEditContentImageCropTool>(context); }

    /// The frame -image-crop: Selection, Crop
    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        return { QLatin1String(PDFAppEditContentCardIds::SELECTION), QLatin1String(PDFAppEditContentCardIds::CROP) };
    }
};

/// The actions of the card Image: Replace..., Crop, Save Image...
class PDFAppEditContentImageActionEntry : public PDFAppEditContentDescribedActionEntry
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentImageActionEntry)

public:
    using D = PDFAppEditContentActionDescriptor;

    enum class Kind
    {
        Replace,
        Crop,
        Save
    };

    explicit PDFAppEditContentImageActionEntry(Kind kind, D descriptor) :
        PDFAppEditContentDescribedActionEntry(std::move(descriptor)),
        m_kind(kind)
    {
    }

    static void registerAll(PDFAppEditContentRegistry* registry)
    {
        using Entry = PDFAppEditContentImageActionEntry;
        registry->addAction(std::make_unique<Entry>(Kind::Replace, D{ .id = PDFAppEditContentActionIds::IMAGE_REPLACE, .translate = &Entry::tr,
                                                                      .title = QT_TR_NOOP("Replace…"), .iconName = "image-replace" }));
        registry->addAction(std::make_unique<Entry>(Kind::Crop, D{ .id = PDFAppEditContentActionIds::IMAGE_CROP, .translate = &Entry::tr,
                                                                   .title = QT_TR_NOOP("Crop"), .iconName = "image-crop" }));
        registry->addAction(std::make_unique<Entry>(Kind::Save, D{ .id = PDFAppEditContentActionIds::IMAGE_SAVE, .translate = &Entry::tr,
                                                                   .title = QT_TR_NOOP("Save Image…"), .iconName = "image-save" }));
    }

    virtual bool isVisible(const PDFAppEditContentContext* context) const override
    {
        return PDFAppEditContentImageToolsHelper::getSelectedImage(context).isValid();
    }

    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        if (m_kind == Kind::Save)
        {
            // Saving changes nothing: also in Preview, not during a run
            return !context->isRunning() && PDFAppEditContentImageToolsHelper::getSelectedImage(context).isValid();
        }
        return context->isEditingAllowed() && PDFAppEditContentImageToolsHelper::getChangeableImage(context).isValid();
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        switch (m_kind)
        {
            case Kind::Replace:
                if (service)
                {
                    service->requestReplace(PDFAppEditContentImageToolsHelper::getChangeableImage(context));
                }
                break;

            case Kind::Crop:
            {
                PDFAppEditContentToolRequest request;
                request.target = PDFAppEditContentImageToolsHelper::getChangeableImage(context);
                if (request.target.isValid())
                {
                    context->getToolController()->activateTool(QString::fromLatin1(PDFAppEditContentToolIds::IMAGE_CROP), request);
                }
                break;
            }

            case Kind::Save:
                if (service)
                {
                    service->requestSave(PDFAppEditContentImageToolsHelper::getSelectedImage(context));
                }
                break;
        }
    }

private:
    Kind m_kind;
};

/// The service of the images
class PDFAppEditContentImageServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentImageService::SERVICE_ID); }

    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentImageService(context, parent);
    }
};

/// A file of an image or of an SVG dropped onto the canvas (zadani_gui.md 4.16): AddImage centered at the point. The
/// first file of the drop, a local one (a network path is never read)
class PDFAppEditContentImageFileDropEntry : public PDFAppEditContentDropEntry
{
public:
    static constexpr const char* ID = "image-file";

    virtual QString getId() const override { return QString::fromLatin1(ID); }

    /// The first URL is a local file of an image suffix; no access to the file system
    virtual bool canDrop(const QMimeData* mimeData) const override
    {
        if (!mimeData || !mimeData->hasUrls() || mimeData->urls().isEmpty())
        {
            return false;
        }
        const QUrl url = mimeData->urls().front();
        return url.isLocalFile() && PDFAppEditContentImageToolsHelper::isImageFileName(url.toLocalFile());
    }

    virtual bool drop(PDFAppEditContentContext* context, const QMimeData* mimeData, const QPointF& pagePoint) const override
    {
        PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
        if (!service || !context->isEditingAllowed() || !canDrop(mimeData))
        {
            return false;
        }
        const QString filePath = mimeData->urls().front().toLocalFile();
        if (PDFAppFileDrop::isNetworkPath(filePath))
        {
            return false;
        }
        service->readDroppedFile(filePath, pagePoint);
        return true;
    }
};

/// A picture dropped onto the canvas (another application drags its image): AddImage centered at the point
class PDFAppEditContentImagePictureDropEntry : public PDFAppEditContentDropEntry
{
public:
    static constexpr const char* ID = "image-picture";

    virtual QString getId() const override { return QString::fromLatin1(ID); }

    /// A decoded picture or an SVG, no files (no access to the data)
    virtual bool canDrop(const QMimeData* mimeData) const override
    {
        return PDFAppEditContentImageTools::hasPicture(mimeData) && !mimeData->hasUrls();
    }

    virtual bool drop(PDFAppEditContentContext* context, const QMimeData* mimeData, const QPointF& pagePoint) const override
    {
        if (!context || !context->isEditingAllowed() || !canDrop(mimeData))
        {
            return false;
        }

        // The picture is taken now (the data are gone after the call): its bytes are read in the worker of the service
        // (an SVG through its check pass), a picture the platform decoded itself by a command from the event loop
        return PDFAppEditContentImageTools::placePicture(context, mimeData, pagePoint, true);
    }
};

// ---------------------------------------------------------------- PDFAppEditContentImageTools

void PDFAppEditContentImageTools::registerParts(PDFAppEditContentRegistry* registry)
{
    registry->addService(std::make_unique<PDFAppEditContentImageServiceEntry>());
    registry->addTool(std::make_unique<PDFAppEditContentImageToolEntry>());
    registry->addTool(std::make_unique<PDFAppEditContentImageCropToolEntry>());
    PDFAppEditContentImageActionEntry::registerAll(registry);
    registry->addDrop(std::make_unique<PDFAppEditContentImageFileDropEntry>());
    registry->addDrop(std::make_unique<PDFAppEditContentImagePictureDropEntry>());
}

PDFContentCommandPointer PDFAppEditContentImageTools::createPictureCommand(PDFAppEditContentContext* context, const QImage& picture, const QPointF& pageCenter)
{
    if (!context)
    {
        return nullptr;
    }

    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(picture, &errorText);
    if (!source)
    {
        PDFAppEditContentNoticeRequest request;
        request.id = QStringLiteral("image");
        request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        request.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
        request.title = PDFAppEditContentImageToolsHelper::tr("The picture cannot be placed");
        request.text = errorText;
        context->showNotice(request);
        return nullptr;
    }

    const QSizeF size = source->getSize();
    const QRectF rectangle(pageCenter.x() - size.width() / 2.0, pageCenter.y() - size.height() / 2.0, size.width(), size.height());
    const bool isInterpolated = context->getOptions()->getBool(QString::fromLatin1(PDFAppEditContentOptions::IMAGE_SMOOTH));
    return PDFAppEditContentImageToolsHelper::createPlaceCommand(context, source, nullptr, rectangle, isInterpolated);
}

bool PDFAppEditContentImageTools::hasPicture(const QMimeData* mimeData)
{
    // The formats only, no data
    return mimeData && (mimeData->hasImage() || !PDFAppEditContentImageToolsHelper::getImageFormats(mimeData).isEmpty());
}

bool PDFAppEditContentImageTools::placePicture(PDFAppEditContentContext* context, const QMimeData* mimeData, const QPointF& pageCenter, bool isRequested)
{
    if (!context || !mimeData)
    {
        return false;
    }

    // 1. The bytes decide, never the name of a format (the head of the header says why each candidate): the first
    //    candidate with bytes is read in the worker of the service - an SVG through its check pass, a picture by a
    //    reader with its format named. QMimeData::data asks for a QByteArray: Qt decodes nothing for it.
    QStringList candidates = PDFAppEditContentImageToolsHelper::getImageFormats(mimeData);
    if (mimeData->hasImage())
    {
        candidates.append(QStringLiteral("application/x-qt-image"));
    }
    for (const QString& format : candidates)
    {
        const QByteArray data = mimeData->data(format);
        if (!data.isEmpty())
        {
            PDFAppEditContentImageService* service = PDFAppEditContentImageService::get(context);
            return service && service->readDroppedData(data, pageCenter);
        }
    }

    // 2. No candidate has bytes: the picture the platform decoded itself by a named decoder, or a QImage of this
    //    application - the search of QInternalMimeData::retrieveData finds no bytes to decode by content
    if (!mimeData->hasImage())
    {
        return false;
    }
    const QImage picture = qvariant_cast<QImage>(mimeData->imageData());
    const PDFContentCommandPointer command = createPictureCommand(context, picture, pageCenter);
    if (!command)
    {
        return false;
    }
    if (isRequested)
    {
        context->requestExecute(command);
    }
    else
    {
        context->execute(command);
    }
    return true;
}

}   // namespace pdf

#include "moc_pdfappeditcontenttools_image.cpp"
