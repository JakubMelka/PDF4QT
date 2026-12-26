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

#ifndef PDFAPPSCANSTAGE_H
#define PDFAPPSCANSTAGE_H

#include "pdfappglobal.h"
#include "pdfapptooldragsource.h"
#include "pdfapptoolkeys.h"
#include "pdffluentwidgets.h"
#include "pdfpage.h"
#include "pdfscannedpage.h"

#include <QFutureWatcher>
#include <QImage>
#include <QPointer>
#include <QRectF>
#include <QSizeF>
#include <QTimer>
#include <QWidget>

namespace pdf
{

/// The picture of one scanned page for the canvas: PDFScannedPage::createImage reads and decodes a file, so it runs in a
/// worker (one job at a time, QtConcurrent::run over a copy of the page). The newest request wins: while a job runs, the
/// next one waits, and an answer, which is not the wanted one any more, is dropped. Only the last picture is kept.
///
/// A child of the stage. The end does not wait for the job: it holds its own copy of the page and nothing else.
/// GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanPictureLoader : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppScanPictureLoader(QObject* parent);
    virtual ~PDFAppScanPictureLoader() override;

    /// Asks for the picture of the page in the size [pixels]; the picture of the same page stays shown until then
    void request(const PDFScannedPage& page, const QSize& size);

    /// No picture is wanted: the kept one is released, a running job is forgotten
    void clear();

    /// The picture of the wanted page (maybe in another size), null = not decoded yet or an error
    const QImage& getPicture() const { return m_picture; }

    /// Why the wanted page cannot be shown (its file is lost), empty = no error
    const QString& getErrorText() const { return m_errorText; }

    /// A job runs or waits
    bool isLoading() const { return m_isRunning; }

    /// Jobs started since the creation (tests)
    int getJobCount() const { return m_jobCount; }

Q_SIGNALS:
    /// The picture or the error of the wanted page has come
    void pictureChanged();

private:
    struct Answer
    {
        QImage picture;
        QString errorText;
    };

    /// In the worker
    static Answer load(PDFScannedPage page, QSize size);

    void start();
    void onFinished();
    bool isWanted(const PDFScannedPage& page, const QSize& size) const { return m_page.isSame(page) && m_size == size; }

    PDFScannedPage m_page;              ///< The wanted one, invalid = none
    QSize m_size;
    PDFScannedPage m_runningPage;       ///< Of the running job
    QSize m_runningSize;
    bool m_isRunning = false;
    QImage m_picture;
    QString m_errorText;
    int m_jobCount = 0;
    QPointer<QFutureWatcher<Answer>> m_watcher;     ///< A child
};

/// ONE SCANNED PAGE (or the preview of the glass) on the canvas: Fit = the whole page in the stage, else 100 % (a
/// millimeter of the paper at 96 dpi; the stage is in a scroll area then). The turn of the user is drawn here, the picture
/// stays as it was scanned. Until the picture is decoded the thumbnail of the page stands in its place in the same size,
/// so nothing jumps. A text below the page (the caption, or why the page cannot be read).
///
/// geometryChanged comes from the event loop, never inside of a resize; a slot may delete the stage. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanStage : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Logical pixels of a millimeter at 100 %
    static constexpr double PIXELS_PER_MILLIMETER = 96.0 / 25.4;

    /// Room around the page: for its shadow and the handles of the area
    static constexpr int MARGIN_SIDE = 47;
    static constexpr int MARGIN_TOP = 12;
    static constexpr int MARGIN_BOTTOM = 20;
    static constexpr int CAPTION_GAP = 12;

    /// Rest after a change of the size before the picture is decoded again (ms)
    static constexpr int DECODE_DELAY = 80;

    /// Largest decoded picture
    static constexpr double MAXIMUM_PIXELS = 16.0 * 1024.0 * 1024.0;

    explicit PDFAppScanStage(QWidget* parent);
    virtual ~PDFAppScanStage() override;

    /// Shows the page
    /// \param page The page
    /// \param size Its size in millimeters as it was scanned (without the turn)
    /// \param turn The turn of the user
    void setPage(const PDFScannedPage& page, const QSizeF& size, PageRotation turn);

    /// Shows nothing and releases the picture
    void clear();

    void setFit(bool isFit);
    bool isFit() const { return m_isFit; }

    /// The text below the page
    void setCaption(const QString& caption);

    const PDFScannedPage& getPage() const { return m_page; }
    PageRotation getTurn() const { return m_turn; }

    /// The size of the page in millimeters as it is shown (turned)
    QSizeF getShownSize() const;

    /// The page in the stage, empty = none
    QRectF getPageRect() const;

    /// Logical pixels per millimeter, 0 = no page
    double getScale() const;

    PDFAppScanPictureLoader* getLoader() const { return m_loader; }
    PDFLabel* getCaptionLabel() const { return m_captionLabel.data(); }

    /// The size in pixels, in which the picture is asked for (tests)
    QSize getWantedPictureSize() const;

    virtual QSize sizeHint() const override;
    virtual QSize minimumSizeHint() const override;

Q_SIGNALS:
    /// The page has another place or size in the stage
    void geometryChanged();

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual bool event(QEvent* event) override;

private:
    int getCaptionHeight() const;
    void updateGeometryOfPage();
    void requestPicture();
    void onPictureChanged();
    void emitGeometryChanged();

    PDFScannedPage m_page;
    QSizeF m_size;                                  ///< Millimeters without the turn
    PageRotation m_turn = PageRotation::None;
    bool m_isFit = true;
    QString m_caption;
    QPointer<PDFLabel> m_captionLabel;
    PDFAppScanPictureLoader* m_loader = nullptr;    ///< A child
    QTimer* m_decodeTimer = nullptr;                ///< A child
    QRectF m_lastPageRect;
    bool m_isGeometryChangedQueued = false;
};

/// THE FRAME OF THE AREA over the preview (convert-scan-preview; after PDFAppCropOverlay): the part of the glass, which
/// is scanned, in millimeters from its top left corner. A drag of the frame moves it, its eight handles change its
/// size; without a frame (the scanner finds the size of the paper) a drag draws a new one. The keys: the arrows move it
/// by a millimeter, with Shift change its size, with Ctrl by ten.
///
/// While it is dragged nothing is written: areaChanging is only for the text of the size, areaChosen comes once at the
/// end. A DRAG ENDS WITHOUT A CHANGE (the old frame comes back) by Esc (the shell, IPDFAppToolDragSource), the loss of the
/// mouse, another window, a hidden frame (the retire of the tool hides it), a new area or new bounds given from outside
/// and a frame which is not editable any more.
///
/// A child of its stage, which covers it whole. Signals last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanAreaFrame : public QWidget, public IPDFAppToolDragSource
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int HANDLE_SIZE = 10;
    static constexpr qreal BORDER_WIDTH = 2.0;

    /// The pointer hits a handle also this far around it
    static constexpr int HIT_TOLERANCE = 3;

    /// Smallest side in millimeters, when the scanner allows less
    static constexpr double MINIMUM_SIDE = 5.0;

    /// Steps of the keys in millimeters
    static constexpr double KEY_STEP = 1.0;
    static constexpr double KEY_LARGE_STEP = 10.0;

    /// The sides, which a drag moves
    enum Side
    {
        NoSide = 0x0,
        LeftSide = 0x1,
        TopSide = 0x2,
        RightSide = 0x4,
        BottomSide = 0x8,
        AllSides = LeftSide | TopSide | RightSide | BottomSide      ///< The whole frame
    };
    Q_DECLARE_FLAGS(Sides, Side)

    explicit PDFAppScanAreaFrame(PDFAppScanStage* stage);
    virtual ~PDFAppScanAreaFrame() override;

    static PDFAppToolKeyGroup getKeyGroup();

    /// The size of the glass and the smallest area in millimeters
    void setBounds(const QSizeF& size, const QSizeF& minimumSize);

    /// The area (no signal), empty = no frame
    void setArea(const QRectF& area);
    const QRectF& getArea() const { return m_area; }

    void setEditable(bool isEditable);
    bool isEditable() const { return m_isEditable; }

    bool isDragging() const { return m_isDragging; }

    /// Ends the drag, the old frame comes back. \returns a drag was in progress
    bool cancelDrag();

    virtual bool isToolDragActive() const override { return m_isDragging; }
    virtual void cancelToolDrag() override { cancelDrag(); }

    /// The frame and its handles in the coordinates of the widget
    QRectF getFrameRect() const;
    QRectF getHandleRect(Sides sides) const;

    /// What a press at the position would drag
    Sides getSidesAt(const QPointF& position) const;

    /// The area after a move of the sides from \p start by \p delta [mm], bounded
    QRectF getMovedArea(const QRectF& start, Sides sides, const QPointF& delta) const;

Q_SIGNALS:
    /// The frame is dragged, or the drag was canceled (getArea)
    void areaChanging();

    /// The user has finished a change
    void areaChosen(const QRectF& area);

protected:
    virtual bool event(QEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void hideEvent(QHideEvent* event) override;
    virtual void focusInEvent(QFocusEvent* event) override;
    virtual void focusOutEvent(QFocusEvent* event) override;

private:
    /// Ids of the keys of getKeyGroup
    enum Key
    {
        KeyMove,
        KeyMoveMore,
        KeyResize,
        KeyResizeMore
    };

    /// The handles in the order of the drawing
    static constexpr int HANDLE_COUNT = 8;
    static Sides getHandle(int index);

    /// A position of the widget in millimeters of the glass
    QPointF mapToGlass(const QPointF& position) const;

    void endDrag();
    void updateCursor(Sides sides);

    QPointer<PDFAppScanStage> m_stage;
    QSizeF m_boundsSize;
    QSizeF m_minimumSize;
    QRectF m_area;
    bool m_isEditable = true;

    bool m_isDragging = false;
    Sides m_dragSides = NoSide;                     ///< NoSide while dragging = a new frame is drawn
    QPointF m_dragStart;
    QRectF m_dragStartArea;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(PDFAppScanAreaFrame::Sides)

}   // namespace pdf

#endif // PDFAPPSCANSTAGE_H
