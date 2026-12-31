// readerview.cpp | Pdf4QtApp/readerview.cpp | rev 1.9.0
#include "readerview.h"
#include "readerfeatures.h"

#include "pdfaction.h"
#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentreader.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfexception.h"
#include "pdfoptionalcontent.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetformmanager.h"
#include "pdfwidgettool.h"

#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace pdf
{

namespace
{

// Scan inward on opaque white paper. Scanlines include Qt's row padding.
// An empty result means there is no evidence for changing the page bounds.
QRect contentBounds(const QImage& paper)
{
    if (paper.isNull())
        return {};

    const auto hasInk = [](QRgb pixel)
    {
        constexpr int white = 250;
        return qRed(pixel) < white || qGreen(pixel) < white || qBlue(pixel) < white;
    };
    const auto rowHasInk = [&](int y)
    {
        const auto* row = reinterpret_cast<const QRgb*>(paper.constScanLine(y));
        return std::any_of(row, row + paper.width(), hasInk);
    };

    int top = 0;
    int bottom = paper.height() - 1;
    while (top <= bottom && !rowHasInk(top))
        ++top;
    if (top > bottom)
        return {};
    while (bottom > top && !rowHasInk(bottom))
        --bottom;

    const auto columnHasInk = [&](int x)
    {
        for (int y = top; y <= bottom; ++y)
        {
            if (hasInk(reinterpret_cast<const QRgb*>(paper.constScanLine(y))[x]))
                return true;
        }
        return false;
    };
    int left = 0;
    int right = paper.width() - 1;
    while (left < right && !columnHasInk(left))
        ++left;
    while (right > left && !columnHasInk(right))
        --right;
    return QRect(QPoint(left, top), QPoint(right, bottom));
}

QRectF detectPageBounds(const PDFPrecompiledPage& page, const QRectF& box, const QRectF& annotations)
{
    // Analyze the original page without either rotation. The result stays in
    // PDF coordinates through subsequent changes to rotation, DPI and zoom.
    const qreal longestSide = qMax(box.width(), box.height());
    if (!box.isValid() || !std::isfinite(longestSide) || !std::isfinite(box.x()) || !std::isfinite(box.y()))
        return {};

    constexpr int maxSide = 2048;
    const qreal scale = qMin(2.0, maxSide / longestSide);
    QImage paper(qMax(1, qCeil(box.width() * scale)), qMax(1, qCeil(box.height() * scale)), QImage::Format_RGB32);
    if (paper.isNull())
        return {};

    paper.fill(Qt::white);
    const auto transform = PDFRenderer::createMediaBoxToDevicePointMatrix(box, paper.rect(), PageRotation::None);
    bool invertible = false;
    const auto inverse = transform.inverted(&invertible);
    if (!invertible)
        return {};
    {
        QPainter painter(&paper);
        page.draw(&painter, box, transform, PDFRenderer::getDefaultFeatures(), 1.0);
    }

    const QRect bounds = contentBounds(paper);
    if (bounds.isEmpty())
        return {};
    const QRectF content = inverse.mapRect(QRectF(bounds)).united(annotations).intersected(box);
    return content.isValid() ? content : QRectF();
}

} // namespace

ReaderView::ReaderView(QWidget* parent) :
    QWidget(parent),
    m_cms(new PDFCMSManager(this)),
    m_widget(new PDFWidget(m_cms, RendererEngine::QPainter, this)),
    m_annotations(new PDFWidgetAnnotationManager(m_widget->getDrawWidgetProxy(), this)),
    m_forms(new PDFWidgetFormManager(m_widget->getDrawWidgetProxy(), this)),
    m_tools(new PDFToolManager(m_widget->getDrawWidgetProxy(), this)),
    m_features(new ReaderFeatures(m_widget))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_widget);
    setFocusProxy(m_widget);

    m_widget->setAnnotationManager(m_annotations);
    m_widget->setFormManager(m_forms);
    m_widget->setToolManager(m_tools);
    m_annotations->setFormManager(m_forms);
    m_forms->setAnnotationManager(m_annotations);
    m_annotations->setReadOnly(true);
    m_forms->setAppearanceFlags(PDFFormManager::ReadOnlyForm);

    m_cropTimer.setSingleShot(true);
    connect(&m_cropTimer, &QTimer::timeout, this, &ReaderView::analyzeVisiblePage);
    connect(&m_cropWatcher, &QFutureWatcher<QRectF>::finished, this, [this]()
    {
        const auto index = std::exchange(m_pendingCrop, -1);
        if (PDFDeferredDeletion::isRetired(this))
            return;

        const QRectF bounds = m_cropWatcher.result();
        m_cropBoxes.insert(index, bounds);
        if (m_autoCropPages && bounds.isValid() && bounds != m_document->getCatalog()->getPage(index)->getMediaBox())
            m_widget->getDrawWidgetProxy()->setPageViewBoxes(m_cropBoxes);
        scheduleCrop();
    });

    connect(m_features, &ReaderFeatures::message, this, &ReaderView::message);
    connect(m_tools, &PDFToolManager::activeToolChanged, this, &ReaderView::viewChanged);
    connect(m_annotations, &PDFWidgetAnnotationManager::actionTriggered, this, &ReaderView::followLink);
    connect(m_tools, &PDFToolManager::messageDisplayRequest, this, &ReaderView::message);
}

ReaderView::~ReaderView()
{
    // Stop the canvas workers while the document, layers and color manager still exist.
    // The tools and annotations unregister their drawing interfaces from the live proxy.
    blockSignals(true);
    m_autoCropPages = false;
    m_cropTimer.stop();
    m_cropWatcher.disconnect(this);
    delete m_features;
    m_tools->setDocument(PDFModifiedDocument());
    m_forms->setDocument(PDFModifiedDocument());
    m_annotations->setDocument(PDFModifiedDocument());
    m_widget->setDocument(PDFModifiedDocument(), {});
    m_widget->setToolManager(nullptr);
    m_widget->setFormManager(nullptr);
    m_widget->setAnnotationManager(nullptr);

    delete m_tools;
    delete m_forms;
    delete m_annotations;
    delete m_widget;
}

bool ReaderView::load(const QString& fileName, QString* error)
{
    const auto fail = [error](const QString& reason)
    {
        if (error)
        {
            *error = reason;
        }
        return false;
    };

    if (error)
    {
        error->clear();
    }
    if (m_document)
    {
        return fail(tr("This tab already has a document."));
    }

    const QFileInfo file(fileName);
    if (!file.isFile())
    {
        return fail(tr("The selected file does not exist or is not a regular file."));
    }
    // Use the same size limit as PDF4QT's document loader.
    constexpr qint64 maximumFileSize = qint64(2047) * 1024 * 1024;
    if (file.size() > maximumFileSize)
    {
        return fail(tr("The file is too large."));
    }

    try
    {
        const QPointer<ReaderView> guard(this);
        auto password = [guard, retry = false](bool* ok) mutable
        {
            if (!guard || PDFDeferredDeletion::isRetired(guard))
            {
                *ok = false;
                return QString();
            }
            const QString prompt = retry ? tr("Incorrect password. Try again.") : tr("Enter the document password.");
            retry = true;
            return QInputDialog::getText(guard, tr("Open PDF"), prompt, QLineEdit::Password, QString(), ok);
        };

        PDFDocumentReader reader(nullptr, password, true, false);
        reader.setOpenWithoutAttachments(true);
        PDFDocument document = reader.readFromFile(file.absoluteFilePath());
        if (!guard || PDFDeferredDeletion::isRetired(guard) || reader.getReadingResult() == PDFDocumentReader::Result::Canceled)
        {
            return false;
        }
        if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
        {
            return fail(reader.getErrorMessage().isEmpty() ? tr("The file is not a valid PDF document.") : reader.getErrorMessage());
        }

        const size_t pages = document.getCatalog()->getPageCount();
        if (pages == 0 || pages > size_t(std::numeric_limits<int>::max()))
        {
            return fail(tr("The document has an invalid page count."));
        }

        m_fileName = file.absoluteFilePath();
        m_document = PDFDocumentPointer::create(std::move(document));
        auto* layers = new PDFOptionalContentActivity(m_document.data(), OCUsage::View, this);
        const PDFModifiedDocument modified(m_document, layers);
        m_cms->setDocument(m_document.data());
        m_widget->setDocument(modified, {});
        m_annotations->setDocument(modified);
        m_forms->setDocument(modified);
        m_tools->setDocument(modified);
        m_features->setDocument(m_document, m_fileName);

        PDFDrawWidgetProxy* proxy = m_widget->getDrawWidgetProxy();
        proxy->setPageLayout(PageLayout::OneColumn);
        proxy->performOperation(PDFDrawWidgetProxy::ZoomFitWidth);
        proxy->goToPage(0);
        connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, this, &ReaderView::viewChanged);
        connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, this, &ReaderView::scheduleCrop);
        connect(proxy, &PDFDrawWidgetProxy::pageImageChanged, this, &ReaderView::scheduleCrop);
        connect(proxy, &PDFDrawWidgetProxy::pageLayoutChanged, this, &ReaderView::viewChanged);
        connect(m_tools->getSelectTextTool(), &PDFSelectTextTool::selectionChanged, this, &ReaderView::viewChanged);
    }
    catch (const PDFException& exception)
    {
        return fail(exception.getMessage());
    }

    Q_EMIT viewChanged();
    return true;
}

void ReaderView::setAutoCropPages(bool enabled)
{
    if (!m_document || enabled == m_autoCropPages)
        return;

    m_autoCropPages = enabled;
    m_cropTimer.stop();
    auto* proxy = m_widget->getDrawWidgetProxy();
    if (enabled)
    {
        if (!m_cropBoxes.isEmpty())
            proxy->setPageViewBoxes(m_cropBoxes);
        scheduleCrop();
    }
    else
    {
        proxy->setPageViewBoxes({});
    }
    Q_EMIT viewChanged();
}

void ReaderView::scheduleCrop()
{
    if (m_autoCropPages && m_pendingCrop < 0 && !m_cropTimer.isActive())
        m_cropTimer.start(0);
}

void ReaderView::analyzeVisiblePage()
{
    if (!m_autoCropPages || m_pendingCrop >= 0 || PDFDeferredDeletion::isRetired(this))
        return;

    // Wait for the regular viewport compiler. Never crop from a blank placeholder
    // or a partial preview, and keep only one in-flight page copy per document.
    auto* compiler = m_widget->getDrawWidgetProxy()->getCompiler();
    for (PDFInteger index : m_widget->getDrawWidget()->getCurrentPages())
    {
        if (m_cropBoxes.contains(index))
            continue;
        const auto* compiled = compiler->getCompiledPage(index, PDFAsynchronousPageCompiler::CompileMode::Viewport);
        if (!compiled)
            continue;
        if (!compiled->isValid())
        {
            m_cropBoxes.insert(index, {});
            continue;
        }

        const PDFPage* page = m_document->getCatalog()->getPage(index);
        const QRectF box = page->getEffectiveCropBox();
        QRectF annotations;
        if (!page->getAnnotations().empty())
        {
            for (const auto& item : m_annotations->getPageAnnotations(index).annotations)
            {
                const auto& annotation = item.annotation;
                if (annotation && !(annotation->getEffectiveFlags() & (PDFAnnotation::Hidden | PDFAnnotation::NoView)))
                    annotations = annotations.united(annotation->getRectangle().normalized().intersected(box));
            }
        }

        // The compiler cache can evict the page immediately after this call.
        // The worker owns the drawing instructions and never touches a widget.
        m_pendingCrop = index;
        m_cropWatcher.setFuture(QtConcurrent::run([copy = *compiled, box, annotations]()
        {
            try
            {
                return detectPageBounds(copy, box, annotations);
            }
            catch (const PDFException&)
            {
                return QRectF();
            }
            catch (const std::bad_alloc&)
            {
                return QRectF();
            }
        }));
        break;
    }
}

int ReaderView::currentPage() const
{
    const auto pages = m_widget->getDrawWidget()->getCurrentPages();
    return pages.empty() ? (m_document ? 0 : -1) : int(pages.front());
}

int ReaderView::pageCount() const
{
    return m_document ? int(m_document->getCatalog()->getPageCount()) : 0;
}

bool ReaderView::isSelectingText() const
{
    return m_tools->getActiveTool() == m_tools->getSelectTextTool();
}

void ReaderView::setSelectText(bool enabled)
{
    m_tools->setActiveTool(enabled ? PDFToolManager::SelectTextTool : PDFToolManager::ToolEnd);
}

void ReaderView::copySelection()
{
    m_tools->getSelectTextTool()->copyText();
}

void ReaderView::followLink(const PDFAction* action)
{
    if (!m_document || !action)
    {
        return;
    }

    // A click may navigate in this document only. Never run chained actions.
    if (action->getType() != ActionType::GoTo)
    {
        Q_EMIT message(tr("Only links within this document are supported."));
        return;
    }

    PDFDestination destination = static_cast<const PDFActionGoTo*>(action)->getDestination();
    if (destination.getDestinationType() == DestinationType::Named)
    {
        if (const PDFDestination* target = m_document->getCatalog()->getNamedDestination(destination.getName()))
        {
            destination = *target;
        }
    }
    if (!destination.isValid() || destination.getDestinationType() == DestinationType::Named)
    {
        Q_EMIT message(tr("The link destination was not found in this document."));
        return;
    }
    m_widget->getDrawWidgetProxy()->goToDestination(destination);
}

} // namespace pdf
