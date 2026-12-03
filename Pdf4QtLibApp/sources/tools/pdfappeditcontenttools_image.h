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

#ifndef PDFAPPEDITCONTENTTOOLS_IMAGE_H
#define PDFAPPEDITCONTENTTOOLS_IMAGE_H

#include "pdfappglobal.h"
#include "pdfdeferreddeletion.h"

#include "pdfcontentcommands.h"
#include "pdfcontentimages.h"
#include "pdfcontentpaintdevice.h"
#include "pdfdocument.h"

#include <QFutureWatcher>
#include <QImage>
#include <QMimeData>
#include <QObject>
#include <QPointer>
#include <QRectF>

#include <optional>

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;

// Edit Content, stage E3, package P33 (images and SVG). Plan: zadani_gui.md 4.16 (the rows Image and "crop of an
// image", "a drop from outside onto the canvas"), 4.22 (a picture of the clipboard), 4.27 ("the file of an image
// cannot be read"); the frames -image-place, -image-selected, -image-crop; the core: pdfcontentimages.h (the source:
// the file is read ONCE, at the placement), pdfcontentpaintdevice.h (an SVG as paths), pdfcontentcommands_images.h.
// This file registers
//  - the tool Image (I): the file dialog (PDFAppFileDialogs::requestOpenImageFileName, never a nested loop), the
//    file read in the worker of the service (a failure: a notice, back to Select), then the ghost of the image - a
//    click places it at its size, a drag sets its frame (the proportions kept; PDFAppEditContentTool::snapRectangle).
//    The tool asks for its file also while a drop or Replace... is being read (that reading is not its file); an
//    answer of the dialog while the other reading runs is refused with its notice and the tool returns to Select;
//  - the mode IMAGE_CROP: the editor of an Image node (isEditorOf: a double click, Enter) and the target of the
//    action IMAGE_CROP; its cards by getCardIds: Selection, Crop;
//  - the drop entries of an image file and of a picture (PDFAppEditContentDropEntry: canDrop touches no file nor
//    data). drop takes inside of the call what the mime data hold (they are gone after it): the path of a local
//    file, or the bytes of a picture (placePicture) - both read in the worker of the service and placed at the point
//    of the drop while it is current (the service below) - or a picture decoded by the platform, whose AddImage is
//    requested from the event loop;
//  - the actions IMAGE_REPLACE, IMAGE_CROP, IMAGE_SAVE of the buttons of the card Image;
//  - the service PDFAppEditContentImageService (below), which holds what the tools, the cards and the actions share.
// The paste of a picture of the clipboard (zadani_gui.md 4.22: "an image -> AddImage") is in
// pdfappeditcontentclipboard.cpp, which this package owns in this stage for that one case; it calls placePicture of
// this file (the bytes of the picture as a drop at the center of the visible part). The classes of the tools and the
// entries are private to the .cpp.

/// The entries of this file for the registry (see above)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentImageTools
{
public:
    PDFAppEditContentImageTools() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The command AddImage of a decoded picture (a picture of the clipboard or a dropped one; zadani_gui.md 4.22)
    /// centered at a point of the page, at 72 dpi (one pixel one point, the size bounded as a page side), into the
    /// edited root. nullptr, when the picture is refused: the notice of the tool says why (shown here).
    static PDFContentCommandPointer createPictureCommand(PDFAppEditContentContext* context, const QImage& picture, const QPointF& pageCenter);

    /// The mime data hold a picture: a decoded image (QMimeData::hasImage) or a format image/...; asks the formats
    /// only, no data
    static bool hasPicture(const QMimeData* mimeData);

    /// The picture of the clipboard or of a drop placed centered at a point. No bytes of the mime data ever reach a
    /// decoder of Qt, which chooses its plugin by the content (QImage::fromData without a format: the SVG plugin of Qt
    /// takes an SVG under any name and reads the files and the addresses it names):
    ///  1. The bytes decide, never the name of a format. The candidates in this order: the formats image/svg..., the
    ///     other formats image/... of QMimeData::formats, then application/x-qt-image (when hasImage). The first, whose
    ///     QMimeData::data is not empty, is read by the service in its worker (PDFAppEditContentImageService::
    ///     readDroppedData -> readData): SVG bytes (PDFContentImageFactory::isSvg) through the check pass of
    ///     pdfcontentpaintdevice.h, any other bytes by PDFContentImageFactory::read (a reader with its format named);
    ///     the result is placed as a drop at \p pageCenter. QMimeData::data asks for a QByteArray, which Qt never
    ///     decodes (qinternalmimedata.cpp, QInternalMimeData::retrieveData: QImage::fromData only for a QImage asked).
    ///     application/x-qt-image is a candidate, because a platform may give raw bytes under it: QInternalMimeData::
    ///     retrieveData takes the bytes of retrieveData_sys("application/x-qt-image") or, when there are none, of the
    ///     first of imageReadMimeFormats() (all image/...) the source has, and decodes them by QImage::fromData without
    ///     a format when a QImage is asked (Windows: QLastResortMimes, searched before QWindowsMimeImage, gives the
    ///     bytes of a clipboard format registered under the name application/x-qt-image; xcb, Wayland: the bytes of
    ///     the target of that name). Its QMimeData::data runs the same search, so its bytes are exactly what
    ///     imageData would decode by content.
    ///  2. Only when no candidate has bytes, QMimeData::imageData (hasImage): then retrieveData_sys has given a QImage
    ///     the platform decoded itself by a decoder with its format named - Windows QWindowsMimeImage::convertToMime:
    ///     CF_PNG by QImage::loadFromData(data, "PNG"), CF_DIBV5 / CF_DIB by its own readDib; macOS public.tiff by
    ///     CGImageSource - or a QImage of this application (QMimeData::setImageData); no image/... format had bytes,
    ///     so the search of QInternalMimeData finds none to decode. AddImage by createPictureCommand, executed now
    ///     or, when \p isRequested, from the event loop (PDFAppEditContentContext::requestExecute: inside of a drop
    ///     event). The Windows picture is decoded twice (by QMimeData::data, which drops it, and by imageData).
    /// Not closed: a local process, which changes the clipboard between the two calls (a local process is no
    /// boundary).
    /// \returns false, when nothing is placed or read (no picture, a refused one: its notice is shown)
    static bool placePicture(PDFAppEditContentContext* context, const QMimeData* mimeData, const QPointF& pageCenter, bool isRequested);
};

/// The state of the images of one tool session: the file chosen for the tool Image (read once, in a worker), the crop
/// of the mode IMAGE_CROP, the requests of the file dialogs of Replace... and Save Image... A service
/// (PDFAppEditContentServiceEntry, SERVICE_ID): the parts of the tool (the cards, the tools, the actions) are built
/// again and keep no state; what they share lives here, as long as the tool.
///
/// - The file of a placement or a replacement is read once: PDFContentImageFactory::readFileData and read, an SVG by
///   PDFContentPaintDevice::readSvg (its check pass and the render), all in ONE worker job (QtConcurrent::run, the one
///   asynchronous job of a request; pdfcontentpaintdevice.h, "Thread", says why QSvgRenderer may run there). One
///   reading at a time: a request while a file is being read (the tool Image, a drop, Replace...) is refused with a
///   notice, nothing is lost silently. The result comes back to the member slot of the watcher (a child of this
///   object); a retired service gets nothing (retire disconnects the watcher, the slot asks the sender and the
///   retirement; the job ends in the pool and its result is dropped). A failure is a notice (zadani_gui.md 4.27); the
///   parts of an SVG left out are a notice too.
/// - A drop (a file, or the bytes of a picture of the clipboard or of a drop - placePicture) is placed at its point
///   only when the page, the edited container, the edited root and the session are still the ones of the drop and
///   the page may be changed; a result, which comes while the shown page is being loaded, waits for the page. A late
///   result of another place becomes the file of the tool Image (its ghost: the user places it); when the page cannot
///   be changed (Preview), a notice; when the session is gone (retired), nothing.
/// - Save Image... decodes the image and codes the file in a worker job too (up to the limits of
///   convert.extract-images: 64 megapixels); the format is the one of the suffix of the name (PNG, JPEG, BMP, TIFF,
///   WebP when the installation writes it). A name without such a suffix gets ".png" - a name the dialog never showed,
///   so its question about an existing file was not asked for it: that file is written only when it does not exist
///   yet (QIODevice::NewOnly, created by the open itself), else a notice and nothing is written. isSaving: a job runs.
/// - The tool Image asks for a file when it is activated without one, also while a drop or Replace... is being read
///   (isReadingFile is only the file of the tool; an answer of the dialog while the other reading runs is refused with
///   the notice of the one reading at a time, and the tool returns to Select); when the file is read, the service
///   activates the tool again (activeToolChanged: the cards Image and Placing are built for the file) and keeps the
///   file over that re-activation (isReactivating).
/// - The crop of the mode IMAGE_CROP: the target and the kept part in the unit square of the image (the card Crop
///   reads and sets it, the tool draws and drags it); apply executes CropImage.
///
/// Threads and ownership: a QObject of the GUI thread, a child of the context (its service entry); a part keeps it by
/// QPointer. Signals are emitted last; a slot may close the tool.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentImageService : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// The identifier of the service entry of this package
    static constexpr const char* SERVICE_ID = "image";

    /// What a requested file is for
    enum class Purpose
    {
        Place,      ///< The tool Image places it
        Replace,    ///< ReplaceImage of the target
        Drop        ///< AddImage at the point of a drop
    };

    /// What the worker gives back: a source of an image, or the vector picture of an SVG, or a text
    class ReadResult
    {
    public:
        PDFContentImageSourcePointer image;
        PDFContentVectorPicturePointer picture;
        QString fileName;
        QString errorText;
    };

    /// What the worker of Save Image... gives back: the path written, or a text
    class SaveResult
    {
    public:
        QString filePath;
        QString errorText;
    };

    explicit PDFAppEditContentImageService(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentImageService() override;

    /// The service of the context, nullptr = not registered or gone
    static PDFAppEditContentImageService* get(const PDFAppEditContentContext* context);

    /// The file of the tool Image: a source of an image or a vector picture (one of them), its name; nothing while it is
    /// being read or none was chosen
    bool hasFile() const { return m_source || m_picture; }
    bool isReading() const { return m_isReading; }
    const PDFContentImageSourcePointer& getSource() const { return m_source; }
    const PDFContentVectorPicturePointer& getPicture() const { return m_picture; }
    const QString& getFileName() const { return m_fileName; }

    /// The size of the file to place in points (its resolution, 72 dpi without one) and its pixels (empty for an SVG)
    QSizeF getFileSize() const;
    QSize getFilePixels() const;

    /// The tool Image is being activated again by the service with a new file: deactivate keeps the file
    bool isReactivating() const { return m_isReactivating; }

    /// Asks for the file of a placement (the dialog of images) / forgets the file and any reading of it
    void requestPlaceFile();
    void clearFile();

    /// Replace... of an Image node: the dialog, the file read, then ReplaceImage (the smoothing of the old image kept)
    void requestReplace(const PDFContentNodeReference& image);

    /// A file dropped onto the canvas: read, then AddImage centered at the point of the page
    void readDroppedFile(const QString& filePath, const QPointF& pagePoint);

    /// The bytes of a picture or of an SVG, which another application offers under an image format (the clipboard,
    /// a drop; PDFAppEditContentImageTools::placePicture): read as a dropped file of these bytes - what they are is
    /// decided by the bytes (readData), never by the name of the format, and never by QImage of bytes without a
    /// named format. \returns false, when the reading is refused (another one runs: its notice is shown)
    bool readDroppedData(const QByteArray& data, const QPointF& pagePoint);

    /// The file of the tool Image is being read (isReading: any file - of the tool, of a drop, of Replace...). The tool
    /// Image, its status and its cards ask this one: a drop or Replace... being read is not the file of the tool (the
    /// tool asks for its file then; the answer is refused with the notice of the other reading while it runs)
    bool isReadingFile() const { return m_isReading && m_readingPurpose == Purpose::Place; }

    /// An image is being saved (Save Image...)
    bool isSaving() const { return !m_saveWatcher.isNull(); }

    /// Save Image... of an Image node: the dialog, then the image decoded (the core of convert.extract-images) and written
    void requestSave(const PDFContentNodeReference& image);

    // ---- the crop of the mode IMAGE_CROP ----

    /// Starts a crop of the image: the kept part is its current crop (PDFContentImageCommands::getCropRectangle)
    void beginCrop(const PDFContentNodeReference& image);
    void endCrop();
    const PDFContentNodeReference& getCropTarget() const { return m_cropTarget; }

    /// The kept part in the unit square of the image (normalized, within the square); setting it emits stateChanged
    const QRectF& getCropPart() const { return m_cropPart; }
    void setCropPart(const QRectF& part);

    /// Discard the cropped pixels (the check box of the card Crop)
    bool isCropDiscard() const { return m_isCropDiscard; }
    void setCropDiscard(bool isDiscard);

    /// Executes CropImage of the part and returns to Select / returns to Select without a command
    void applyCrop();
    void cancelCrop();

    /// The matrix of the unit square of an image to the default space of the shown page (its override, its CTM and the
    /// isolation path); no value for a node, which is no Image or not loaded
    static std::optional<QTransform> getImageToPageMatrix(const PDFAppEditContentContext* context, const PDFContentNodeReference& image);

    /// The file is read in a worker (the function of QtConcurrent::run; any thread)
    static ReadResult readFile(const QString& filePath);

    /// The bytes of a file or of the clipboard read in a worker: an SVG (PDFContentImageFactory::isSvg) by readSvg,
    /// else by PDFContentImageFactory::read (any thread)
    static ReadResult readData(const QByteArray& data, const QString& fileName);

    /// The image of the document decoded and written to the file in a worker (any thread; the document is immutable
    /// and kept alive by the pointer)
    static SaveResult saveImage(PDFDocumentPointer document, PDFObjectReference image, const QString& filePath, const QByteArray& format);

    /// As above; with \p isNewFileOnly the file is written only when it does not exist yet (created by the open
    /// itself: QIODevice::NewOnly) - for a name the dialog did not show, so its question about an existing file was
    /// never asked for it
    static SaveResult saveImage(PDFDocumentPointer document, PDFObjectReference image, const QString& filePath, const QByteArray& format, bool isNewFileOnly);

    /// The format and the path of Save Image...: the format of a known suffix of the name, else PNG with ".png" added
    static QByteArray getSaveFormat(QString* filePath);

Q_SIGNALS:
    /// The file, the reading or the crop changed (emitted last)
    void stateChanged();

protected:
    /// The hook of PDFDeferredDeletion::retire: the reading is dropped (its result never comes), nothing is emitted
    virtual void retire() override;

private:
    /// Starts the worker job of a reading (false: refused with a notice - a reading runs already)
    bool startReading(QFuture<ReadResult> future, Purpose purpose);
    bool canStartReading();
    void rememberDropPlace(const QPointF& pagePoint);
    bool isDropPlaceCurrent() const;
    void onPlaceFileChosen(const QString& filePath);
    void onReplaceFileChosen(const QString& filePath);
    void onSaveFileChosen(const QString& filePath);
    void onReadingFinished();
    void onSavingFinished();
    void onSessionReplaced();
    void onContainerChanged();
    void deliverPendingDrop();

    /// The result of a reading for its purpose
    void deliver(const ReadResult& result, Purpose purpose);

    /// The file becomes the file of the tool Image, which is activated (or activated again) with it
    void chooseFile(const ReadResult& result);

    /// A notice of the tool (an event)
    void showNotice(const QString& title, const QString& text);

    void notifyChanged();

    QPointer<PDFAppEditContentContext> m_context;
    PDFContentImageSourcePointer m_source;
    PDFContentVectorPicturePointer m_picture;
    QString m_fileName;
    QPointer<QFutureWatcher<ReadResult>> m_watcher;
    QPointer<QFutureWatcher<SaveResult>> m_saveWatcher;
    Purpose m_readingPurpose = Purpose::Place;
    PDFContentNodeReference m_replaceTarget;
    PDFContentNodeReference m_saveTarget;
    QPointF m_dropPoint;
    PDFInteger m_dropPageIndex = -1;
    PDFContentContainerKey m_dropContainer;
    PDFContentNodeReference m_dropRoot;
    quint64 m_dropSessionGeneration = 0;
    quint64 m_sessionGeneration = 0;
    std::optional<ReadResult> m_pendingDrop;    ///< A dropped file read while the shown page was being loaded
    PDFContentNodeReference m_cropTarget;
    QRectF m_cropPart = QRectF(0.0, 0.0, 1.0, 1.0);
    bool m_isCropDiscard = false;
    bool m_isReading = false;
    bool m_isReactivating = false;
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTTOOLS_IMAGE_H
