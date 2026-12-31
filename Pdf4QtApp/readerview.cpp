// readerview.cpp | Pdf4QtApp/readerview.cpp | rev 1.7.2
#include "readerview.h"
#include "readerfeatures.h"

#include "pdfaction.h"
#include "pdfcms.h"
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
#include <QPointer>
#include <QVBoxLayout>

#include <limits>
#include <utility>

namespace pdf
{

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
