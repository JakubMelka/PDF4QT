// readerfeatures.cpp | Pdf4QtApp/readerfeatures.cpp | rev 1.8.0
#include "readerfeatures.h"

#include "pdfannotation.h"
#include "pdfcatalog.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfpainter.h"
#include "pdfrenderer.h"
#include "pdfsecurityhandler.h"

#include <QFileInfo>
#include <QFutureWatcher>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QProgressDialog>
#include <QPromise>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

namespace pdf
{

class ReaderOperation final : public PDFOperationControl
{
public:
    bool isOperationCanceled() const override { return canceled.load(); }
    std::atomic_bool canceled = false;
};

namespace
{

int currentPage(PDFWidget* widget)
{
    const auto pages = widget->getDrawWidget()->getCurrentPages();
    return pages.empty() ? 0 : int(pages.front());
}

struct SearchResult
{
    std::shared_ptr<const PDFDocumentTextIndex> index;
    PDFDocumentTextSearchResult matches;
};

} // namespace

ReaderFeatures::ReaderFeatures(PDFWidget* widget) :
    QObject(widget),
    m_widget(widget),
    m_proxy(widget->getDrawWidgetProxy())
{
    m_proxy->registerDrawInterface(this);
}

ReaderFeatures::~ReaderFeatures()
{
    if (m_proxy)
        m_proxy->unregisterDrawInterface(this);
    if (m_search)
        m_search->canceled = true;
    if (m_print)
        m_print->canceled = true;

    // Workers own the document snapshot. Finish before Qt tears down the print and font engines.
    for (auto* watcher : findChildren<QFutureWatcherBase*>(Qt::FindDirectChildrenOnly))
        watcher->waitForFinished();
}

void ReaderFeatures::setDocument(const PDFDocumentPointer& document, const QString& filePath)
{
    if (m_print)
        m_print->canceled = true;
    m_document = document;
    m_filePath = filePath;
    m_index.reset();
    find(QString());
}

void ReaderFeatures::find(const QString& text, bool backward)
{
    const QString query = text.trimmed();
    if (!query.isEmpty() && query == m_query && (m_search || !m_matches.results.empty()))
    {
        if (!m_search)
            showMatch(backward);
        return;
    }

    if (m_search)
        m_search->canceled = true;
    m_search.reset();
    m_current = -1;
    m_matches = {};
    m_query = query;
    m_widget->getDrawWidget()->getWidget()->update();
    if (!m_document || query.isEmpty())
    {
        Q_EMIT message(QString());
        return;
    }
    if (query.size() > PDFDocumentTextSearch::MAXIMUM_QUERY_LENGTH)
    {
        Q_EMIT message(tr("Search text is limited to %1 characters.").arg(PDFDocumentTextSearch::MAXIMUM_QUERY_LENGTH));
        return;
    }

    auto* watcher = new QFutureWatcher<SearchResult>(this);
    m_search = std::make_shared<ReaderOperation>();
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, task = m_search, backward]()
    {
        watcher->deleteLater();
        if (task != m_search)
            return;
        m_search.reset();
        auto result = watcher->future().takeResult();
        m_index = std::move(result.index);
        m_matches = std::move(result.matches);
        if (!m_matches.error.isEmpty())
            Q_EMIT message(m_matches.error);
        else if (m_matches.results.empty())
            Q_EMIT message(tr("No matches found."));
        else
            showMatch(backward);
    });

    // The core builds an immutable index with its own caches, independent of the drawing widget.
    watcher->setFuture(QtConcurrent::run([document = m_document, index = m_index, query, task = m_search]()
    {
        SearchResult result;
        try
        {
            result.index = index ? index : PDFDocumentTextIndex::build(document.data(), nullptr, task.get(), nullptr);
            if (result.index && !task->isOperationCanceled())
                result.matches = PDFDocumentTextSearch::find(*result.index, query, {}, PDFDocumentTextSearch::DEFAULT_MAXIMUM_RESULTS, task.get());
        }
        catch (...)
        {
            result.matches.error = ReaderFeatures::tr("Could not search this document.");
        }
        return result;
    }));
    Q_EMIT message(tr("Searching…"));
}

void ReaderFeatures::showMatch(bool backward)
{
    const auto& matches = m_matches.results;
    const int count = int(matches.size());
    if (m_current < 0)
    {
        const int page = currentPage(m_widget);
        const auto start = std::find_if(matches.begin(), matches.end(), [=](const auto& match)
        {
            return backward ? match.pageIndex > page : match.pageIndex >= page;
        });
        m_current = (int(start - matches.begin()) + count - int(backward)) % count;
    }
    else
    {
        m_current = (m_current + count + (backward ? -1 : 1)) % count;
    }
    const auto& match = matches[size_t(m_current)];
    const QString status = (m_matches.isTruncated ? tr("%1 of %2+ matches, page %3") : tr("%1 of %2 matches, page %3"))
                               .arg(m_current + 1).arg(count).arg(match.pageIndex + 1);
    m_widget->getDrawWidget()->getWidget()->update();
    QPointer<ReaderFeatures> guard(this);
    m_proxy->goToPageAndEnsureVisible(match.pageIndex, match.boundingRect);
    if (guard)
        Q_EMIT message(status);
}

void ReaderFeatures::drawPage(QPainter* painter, PDFInteger pageIndex, const PDFPrecompiledPage*,
                              PDFTextLayoutGetter&, const QTransform& matrix, const PDFColorConvertor&,
                              QList<PDFRenderError>&) const
{
    if (m_current < 0 || m_matches.results[size_t(m_current)].pageIndex != pageIndex)
        return;
    const auto& points = m_matches.results[size_t(m_current)].quadrilaterals;
    painter->save();
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 181, 0, 120));
    for (qsizetype i = 0; i + 3 < points.size(); i += 4)
    {
        // PDF quadrilaterals list both horizontal edges from left to right.
        const QPointF polygon[] = { matrix.map(points[i]), matrix.map(points[i + 1]),
                                    matrix.map(points[i + 3]), matrix.map(points[i + 2]) };
        painter->drawPolygon(polygon, 4);
    }
    painter->restore();
}

namespace
{

QString printPages(QPrinter& printer, const PDFDocumentPointer& document, const PDFCMSSettings& settings,
                   int current, const ReaderOperation& task, QPromise<QString>& progress)
{
    const int count = int(document->getCatalog()->getPageCount());
    QPageRanges ranges;
    if (printer.printRange() == QPrinter::CurrentPage)
        ranges.addPage(current + 1);
    else if (printer.printRange() == QPrinter::PageRange)
        ranges = printer.pageRanges();
    else if (printer.printRange() == QPrinter::AllPages)
        ranges.addRange(1, count);
    if (ranges.isEmpty() || ranges.firstPage() < 1 || ranges.lastPage() > count)
        return ReaderFeatures::tr("Select a valid page range.");

    // Print with independent caches and the annotations marked for printing. Search overlays
    // and the screen color mode never enter the print job.
    PDFOptionalContentActivity activity(document.data(), OCUsage::Print, nullptr);
    PDFModifiedDocument modified(document, &activity);
    PDFFontCache fonts(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache profiles;
    PDFCMSManager manager(nullptr);
    fonts.setDocument(modified);
    profiles.setDocument(document.data());
    manager.setDocument(document.data());
    manager.setSettings(settings);
    const PDFCMSPointer cms = manager.getCurrentCMS();
    PDFRenderer::Features features = PDFRenderer::getDefaultFeatures() | PDFRenderer::SmoothImages;
    if (printer.colorMode() == QPrinter::GrayScale)
        features.setFlag(PDFRenderer::ColorAdjust_Grayscale);
    PDFAnnotationManager annotations(&fonts, &profiles, &manager, &activity, PDFMeshQualitySettings(),
                                     features, PDFAnnotationManager::Target::Print, nullptr);
    annotations.setDocument(modified);
    PDFRenderer renderer(document.data(), &fonts, &profiles, cms.data(), &activity, features, PDFMeshQualitySettings());
    renderer.setOperationControl(&task);
    PDFColorConvertor convertor = cms->getColorConvertor();
    PDFRenderer::applyFeaturesToColorConvertor(features, convertor);
    const bool highResolution = PDFSecurityHandler::isAllowedByRevision(document->getStorage().getSecurityHandler(),
                                                                        PDFSecurityHandler::Permission::PrintHighResolution);

    int total = 0;
    for (const auto range : ranges.toRangeList())
        total += range.to - range.from + 1;
    progress.setProgressRange(0, total);
    QPainter painter;
    if (task.isOperationCanceled())
        return ReaderFeatures::tr("Printing canceled.");
    if (!painter.begin(&printer))
        return ReaderFeatures::tr("Could not start the printer.");

    const bool reverse = printer.pageOrder() == QPrinter::LastPageFirst;
    const int first = reverse ? ranges.lastPage() : ranges.firstPage();
    const int last = reverse ? ranges.firstPage() : ranges.lastPage();
    bool incomplete = false;
    auto checkErrors = [&incomplete](const QList<PDFRenderError>& errors)
    {
        incomplete = incomplete || std::any_of(errors.cbegin(), errors.cend(), [](const PDFRenderError& error)
        {
            return error.type == RenderErrorType::Error;
        });
    };
    int printed = 0;
    for (int pageNumber = first; ; pageNumber += reverse ? -1 : 1)
    {
        if (task.isOperationCanceled())
        {
            printer.abort();
            return ReaderFeatures::tr("Printing canceled.");
        }
        if (!ranges.contains(pageNumber))
            continue;
        const int index = pageNumber - 1;
        const PDFPage* page = document->getCatalog()->getPage(index);
        const QSizeF size = page->getRotatedMediaBox().size();
        if (size.isEmpty() || !std::isfinite(size.width()) || !std::isfinite(size.height()))
        {
            printer.abort();
            return ReaderFeatures::tr("Invalid size for page %1.").arg(pageNumber);
        }
        PDFPrecompiledPage compiled;
        renderer.compile(&compiled, index);
        checkErrors(compiled.getErrors());
        if (task.isOperationCanceled())
        {
            printer.abort();
            return ReaderFeatures::tr("Printing canceled.");
        }
        if (printed && !printer.newPage())
        {
            printer.abort();
            return ReaderFeatures::tr("The printer did not accept page %1.").arg(pageNumber);
        }

        const QRectF area(painter.viewport());
        QRectF target(QPointF(), size.scaled(area.size(), Qt::KeepAspectRatio));
        target.moveCenter(area.center());
        if (highResolution)
        {
            const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, target);
            painter.save();
            compiled.draw(&painter, page->getCropBox(), matrix, features, 1.0);
            PDFTextLayoutGetter layout(nullptr, index);
            QList<PDFRenderError> errors;
            annotations.drawPage(&painter, index, &compiled, layout, matrix, convertor, errors);
            checkErrors(errors);
            painter.restore();
        }
        else
        {
            // A low-resolution print must stay rasterized even on a vector printer or PDF output.
            const qreal scale = std::min({ 150.0 / 72.0, 4096.0 / size.width(), 4096.0 / size.height() });
            const QSize pixels = (size * scale).toSize().expandedTo(QSize(1, 1));
            PDFRasterizer rasterizer(nullptr);
            rasterizer.reset(RendererEngine::QPainter);
            const QImage image = rasterizer.render(index, page, &compiled, pixels, features, &annotations, cms.data(), PageRotation::None);
            if (image.isNull())
            {
                printer.abort();
                return ReaderFeatures::tr("Could not render page %1.").arg(pageNumber);
            }
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
            painter.drawImage(target, image);
        }
        if (task.isOperationCanceled())
        {
            printer.abort();
            return ReaderFeatures::tr("Printing canceled.");
        }
        progress.setProgressValue(++printed);
        if (pageNumber == last)
            break;
    }
    if (!painter.end() || printer.printerState() == QPrinter::Error || printer.printerState() == QPrinter::Aborted)
        return ReaderFeatures::tr("Could not finish the print job.");
    return incomplete ? ReaderFeatures::tr("Print job sent. Some page content failed to render.")
                      : ReaderFeatures::tr("Print job sent.");
}

} // namespace

void ReaderFeatures::print()
{
    if (!m_document || m_print)
        return;
    const auto count = m_document->getCatalog()->getPageCount();
    if (count == 0 || count > size_t(std::numeric_limits<int>::max()))
        return;
    if (!PDFSecurityHandler::isAllowedByRevision(m_document->getStorage().getSecurityHandler(),
                                                 PDFSecurityHandler::Permission::PrintLowResolution))
    {
        Q_EMIT message(tr("This document does not allow printing."));
        return;
    }

    auto printer = std::make_shared<QPrinter>(QPrinter::HighResolution);
    QPointer<ReaderFeatures> guard(this);
    const auto document = m_document;
    const int page = currentPage(m_widget);
    QPointer<QPrintDialog> dialog = new QPrintDialog(printer.get(), m_widget);
    dialog->setMinMax(1, int(count));
    dialog->setOption(QAbstractPrintDialog::PrintPageRange);
    dialog->setOption(QAbstractPrintDialog::PrintCurrentPage);
    dialog->setOption(QAbstractPrintDialog::PrintSelection, false);
    const int result = dialog->exec();
    delete dialog.data();
    if (!guard || document != m_document || result != QDialog::Accepted)
        return;
    if (!m_filePath.isEmpty() && !printer->outputFileName().isEmpty() &&
        QFileInfo(m_filePath) == QFileInfo(printer->outputFileName()))
    {
        Q_EMIT message(tr("Choose an output file different from the open document."));
        return;
    }

    m_print = std::make_shared<ReaderOperation>();
    auto* watcher = new QFutureWatcher<QString>(this);
    auto* progress = new QProgressDialog(tr("Printing…"), tr("Cancel"), 0, 0, m_widget);
    progress->setWindowTitle(tr("Print"));
    progress->setMinimumDuration(0);
    connect(progress, &QProgressDialog::canceled, this, [task = m_print]() { task->canceled = true; });
    connect(watcher, &QFutureWatcherBase::progressRangeChanged, progress, &QProgressDialog::setRange);
    connect(watcher, &QFutureWatcherBase::progressValueChanged, progress, &QProgressDialog::setValue);
    connect(watcher, &QFutureWatcherBase::finished, progress, &QObject::deleteLater);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, printer]()
    {
        Q_UNUSED(printer); // Keep the printer alive on the GUI thread until the worker stops.
        watcher->deleteLater();
        m_print.reset();
        Q_EMIT message(watcher->result());
    });
    const PDFCMSSettings settings = m_widget->getCMSManager()->getSettings();
    watcher->setFuture(QtConcurrent::run([printer, document, settings, page, task = m_print](QPromise<QString>& promise)
    {
        try
        {
            promise.addResult(printPages(*printer, document, settings, page, *task, promise));
        }
        catch (...)
        {
            printer->abort();
            promise.addResult(ReaderFeatures::tr("The print job failed."));
        }
    }));
    progress->show();
}

} // namespace pdf
