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

#include "pdfdocumenttool_scan.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentmerger.h"
#include "pdfdocumenttool_merge.h"
#include "pdfform.h"
#include "pdfoperationcontrol.h"

#include <QFileInfo>
#include <QLocale>

namespace pdf
{

PDFDocumentToolScan::PDFDocumentToolScan(std::vector<Page> pages) :
    m_pages(std::move(pages))
{

}

bool PDFDocumentToolScan::isAddedToDocument(const QVariantMap& parameters)
{
    return parameters.value(QString::fromLatin1(PARAMETER_DESTINATION)).toString() == QLatin1String(DESTINATION_ADD_TO_DOCUMENT);
}

QString PDFDocumentToolScan::getId() const
{
    return QString::fromLatin1(TOOL_ID);
}

PDFDocumentToolParameterDefinitions PDFDocumentToolScan::getParameters() const
{
    using Definition = PDFDocumentToolParameterDefinition;

    // The source and the paper are texts, not lists: what a scanner offers is known only when it is connected, and the
    // default paper depends on the region of the computer (empty = not chosen yet, the page of the tool decides)
    PDFDocumentToolParameterDefinitions definitions;
    definitions.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_DESTINATION), QT_TR_NOOP("Destination"), QT_TR_NOOP("Where the scanned pages go"),
                                                 {
                                                     { QString::fromLatin1(DESTINATION_NEW_DOCUMENT), QT_TR_NOOP("New document"), QT_TR_NOOP("The scanned pages become a new PDF") },
                                                     { QString::fromLatin1(DESTINATION_ADD_TO_DOCUMENT), QT_TR_NOOP("Add to the document"), QT_TR_NOOP("The pages are added after the last page") },
                                                 },
                                                 QString::fromLatin1(DESTINATION_NEW_DOCUMENT)).setStored(false));
    definitions.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_DEVICE), QT_TR_NOOP("Scanner"), QT_TR_NOOP("Identifier of the scanner"),
                                                   QString(), MAXIMUM_DEVICE_LENGTH).setPanelOnly(true));
    definitions.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_SOURCE), QT_TR_NOOP("Source"), QT_TR_NOOP("Where the scanner takes the paper from"),
                                                   QString(), 64).setPanelOnly(true));
    definitions.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_MODE), QT_TR_NOOP("Mode"), QT_TR_NOOP("Color, grayscale or black and white"),
                                                   QString(), 64).setPanelOnly(true));
    definitions.push_back(Definition::createInteger(tr, QString::fromLatin1(PARAMETER_RESOLUTION), QT_TR_NOOP("Resolution"), QT_TR_NOOP("Resolution of the scan in dpi"),
                                                    DEFAULT_RESOLUTION, MINIMUM_RESOLUTION, MAXIMUM_RESOLUTION).setPanelOnly(true));
    definitions.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_PAPER), QT_TR_NOOP("Paper"), QT_TR_NOOP("Size of the paper"),
                                                   QString(), 64).setPanelOnly(true));
    definitions.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_QUALITY), QT_TR_NOOP("Quality"), QT_TR_NOOP("How color and gray pages are stored"),
                                                 {
                                                     { PDFScannedPageCoder::getQualityId(PDFScannedPageCoder::Quality::Standard), QT_TR_NOOP("Standard"), QT_TR_NOOP("Small files, good for text and pictures") },
                                                     { PDFScannedPageCoder::getQualityId(PDFScannedPageCoder::Quality::High), QT_TR_NOOP("High quality"), QT_TR_NOOP("Larger files, finer pictures") },
                                                     { PDFScannedPageCoder::getQualityId(PDFScannedPageCoder::Quality::Lossless), QT_TR_NOOP("Lossless"), QT_TR_NOOP("Very large files, every pixel is kept") },
                                                 },
                                                 PDFScannedPageCoder::getQualityId(PDFScannedPageCoder::Quality::Standard)));
    return definitions;
}

PDFDocumentToolResultKind PDFDocumentToolScan::getResultKind(const QVariantMap& parameters) const
{
    return isAddedToDocument(parameters) ? PDFDocumentToolResultKind::ChangeDocument : PDFDocumentToolResultKind::NewDocument;
}

PDFDocumentToolPreselectedResult PDFDocumentToolScan::getPreselectedResult(const QVariantMap& parameters) const
{
    return PDFDocumentToolExtendedData::getDefaultPreselectedResult(getResultKind(parameters));
}

PDFDocumentToolSignatureImpact PDFDocumentToolScan::getSignatureImpact(const QVariantMap& parameters) const
{
    return PDFDocumentToolExtendedData::getDefaultSignatureImpact(getResultKind(parameters));
}

bool PDFDocumentToolScan::isPageChange(const QVariantMap& parameters) const
{
    return isAddedToDocument(parameters);
}

std::vector<PDFSecurityHandler::Permission> PDFDocumentToolScan::getRequiredPermissions(const QVariantMap& parameters) const
{
    std::vector<PDFSecurityHandler::Permission> permissions;
    if (isAddedToDocument(parameters))
    {
        permissions.push_back(PDFSecurityHandler::Permission::Assemble);
    }
    return permissions;
}

std::vector<PDFDocumentToolParameterError> PDFDocumentToolScan::validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const
{
    std::vector<PDFDocumentToolParameterError> errors = PDFDocumentTool::validate(context, parameters);
    if (!errors.empty())
    {
        return errors;
    }
    if (m_pages.empty())
    {
        errors.push_back({ QString(), tr("Scan a page first.") });
    }
    if (isAddedToDocument(parameters) && context.documents.empty())
    {
        errors.push_back({ QString::fromLatin1(PARAMETER_DESTINATION), tr("There is no open document to add the pages to.") });
    }
    return errors;
}

std::optional<PDFDocument> PDFDocumentToolScan::createPagesDocument(const PDFOperationControl* control, PDFProgressSink* progress, QString* errorMessage) const
{
    PDFDocumentBuilder builder;
    builder.createDocument();

    std::vector<PDFObjectReference> references;
    references.reserve(m_pages.size());
    if (progress)
    {
        progress->start(m_pages.size(), ProgressStartupInfo());
    }
    for (size_t i = 0; i < m_pages.size(); ++i)
    {
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return std::nullopt;
        }

        QString reason;
        const std::optional<PDFImagePageFactory::Frame> frame = m_pages[i].page.createFrame(&reason);
        if (!frame)
        {
            *errorMessage = tr("Page %1: %2").arg(i + 1).arg(reason);
            return std::nullopt;
        }

        // The page is the whole picture in the size of the paper; the turn of the user turns the page (/Rotate)
        const PDFObjectReference reference = PDFImagePageFactory::createPage(&builder, *frame, m_pages[i].page.getPageSize(), QRectF());
        if (m_pages[i].turn != PageRotation::None)
        {
            builder.setPageRotation(reference, m_pages[i].turn);
        }
        references.push_back(reference);
        if (progress)
        {
            progress->step();
        }
    }
    if (progress)
    {
        progress->finish();
    }
    builder.setPages(references);
    return builder.build();
}

QString PDFDocumentToolScan::getScannedAtText() const
{
    QString text;
    for (const Page& page : m_pages)
    {
        QString color;
        switch (page.page.getColor())
        {
            case PDFScannedPage::Color::Color:
                color = tr("color");
                break;
            case PDFScannedPage::Color::Grayscale:
                color = tr("grayscale");
                break;
            case PDFScannedPage::Color::BlackAndWhite:
                color = tr("black and white");
                break;
        }
        const int resolutionX = qRound(page.page.getResolutionX());
        const int resolutionY = qRound(page.page.getResolutionY());
        const QString pageText = resolutionX == resolutionY ? tr("%1 dpi, %2").arg(resolutionX).arg(color)
                                                            : tr("%1 × %2 dpi, %3").arg(resolutionX).arg(resolutionY).arg(color);
        if (!text.isEmpty() && text != pageText)
        {
            return tr("Different settings");
        }
        text = pageText;
    }
    return text;
}

PDFDocumentToolResult PDFDocumentToolScan::execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    const bool isAdded = isAddedToDocument(parameters);
    PDFProgressPhases phases(progress);
    const int pagesPhase = phases.addPhase(60, tr("Creating the pages"), true);
    const int documentPhase = phases.addPhase(40, isAdded ? tr("Adding the pages") : tr("Creating the document"), false);
    phases.start();

    phases.beginPhase(pagesPhase);
    QString error;
    std::optional<PDFDocument> pagesDocument = createPagesDocument(control, phases.getPhase(pagesPhase), &error);
    if (!pagesDocument)
    {
        return error.isEmpty() ? PDFDocumentToolResult::createStopped() : PDFDocumentToolResult::createFailed(error);
    }

    // Both ways go through the merger: the new document gets its identity (/ID, dates) there, the added pages keep the
    // object numbers of the target (a signed document is saved by an incremental update)
    const PDFDocumentPointer pagesPointer(new PDFDocument(std::move(*pagesDocument)));
    std::vector<PDFDocumentMerger::Item> items;
    for (size_t i = 0; i < m_pages.size(); ++i)
    {
        PDFDocumentMerger::Item item;
        item.pageIndex = PDFInteger(i);
        items.push_back(std::move(item));
    }
    const std::vector<PDFDocumentMerger::Source> sources = { PDFDocumentMerger::Source::createDocument(pagesPointer, tr("Scan")) };
    PDFDocumentMerger::Settings settings;
    settings.outline = PDFDocumentMerger::OutlineMode::NoOutline;
    settings.isNewFile = !isAdded;

    phases.beginPhase(documentPhase);
    const PDFDocument* target = isAdded ? context.documents.front().document.data() : nullptr;
    PDFDocumentMerger::Result merged = target ? PDFDocumentMerger::insert(*target, PDFInteger(target->getCatalog()->getPageCount()), {}, sources, items, settings, control, phases.getPhase(documentPhase))
                                              : PDFDocumentMerger::merge(sources, items, settings, control, phases.getPhase(documentPhase));
    if (merged.isCanceled || PDFOperationControl::isOperationCanceled(control))
    {
        return PDFDocumentToolResult::createStopped();
    }
    if (!merged.isSuccess)
    {
        return PDFDocumentToolResult::createFailed(merged.errorMessage);
    }

    PDFDocumentToolResult result;
    const qint64 scannedPageCount = qint64(m_pages.size());
    result.facts.push_back({ QStringLiteral("pages"), tr("Pages"), QLocale().toString(scannedPageCount) });
    result.data.insert(QStringLiteral("scannedPageCount"), scannedPageCount);

    PDFDocument output = std::move(merged.document);
    if (!isAdded)
    {
        QByteArray writtenData = PDFDocumentToolNewDocument::write(&output, &error);
        if (writtenData.isEmpty())
        {
            return PDFDocumentToolResult::createFailed(error);
        }
        phases.finish();
        result.facts.push_back({ QStringLiteral("size"), tr("Size"), PDFDocumentToolFormat::formatSize(writtenData.size()) });
        result.facts.push_back({ QStringLiteral("scannedAt"), tr("Scanned at"), getScannedAtText() });
        result.data.insert(QStringLiteral("pageCount"), scannedPageCount);
        result.data.insert(QStringLiteral("sizeAfter"), qint64(writtenData.size()));
        PDFDocumentToolNewDocument::addToResult(&result, std::move(output), std::move(writtenData), tr("Scan") + QStringLiteral(".pdf"));
        return result;
    }

    // The rule of Insert Pages: a certified document allows no change of its pages, the result is a copy without the
    // certification
    PDFInteger certificationSignaturesRemoved = 0;
    const bool isCertified = PDFDocMDPPermissions::isCertificationRemovedBy(target, getOutputTraits(parameters));
    if (isCertified)
    {
        output = PDFDocMDPPermissions::removeCertification(output, &certificationSignaturesRemoved);
    }
    phases.finish();

    const qint64 pageCountBefore = qint64(target->getCatalog()->getPageCount());
    const qint64 pageCount = qint64(output.getCatalog()->getPageCount());
    result.facts.push_back({ QStringLiteral("document"), tr("Document"), tr("%1 (was %2)").arg(PDFDocumentToolFormat::formatPageCount(pageCount)).arg(pageCountBefore) });
    result.facts.push_back({ QStringLiteral("scannedAt"), tr("Scanned at"), getScannedAtText() });
    if (merged.statistics.insertedPagesUntagged)
    {
        result.facts.push_back({ QStringLiteral("tags"), tr("Tags"), tr("Scanned pages are not tagged") });
    }
    const QStringList declarations = getConformanceDeclarations(target);
    if (!declarations.isEmpty())
    {
        result.facts.push_back({ QStringLiteral("conformance"), tr("Conformance"), tr("Scanned pages were not checked for %1").arg(declarations.join(QStringLiteral(", "))) });
    }
    if (isCertified)
    {
        result.facts.push_back({ QStringLiteral("certification"), tr("Certification"), tr("Removed: a certified document allows no change of its pages, save the result as a copy") });
    }
    result.data.insert(QStringLiteral("pageCount"), pageCount);
    result.data.insert(QStringLiteral("pageCountBefore"), pageCountBefore);
    result.data.insert(QStringLiteral("signatureCount"), PDFForm::getSignatureCount(target));
    result.data.insert(QStringLiteral("signatureImpact"), QStringLiteral("incremental-save"));

    const QString baseName = QFileInfo(context.documents.front().fileName).completeBaseName();
    PDFDocumentToolOutputDocument document;
    document.kind = PDFDocumentToolOutputDocument::Kind::Changed;
    document.document = PDFDocumentPointer(new PDFDocument(std::move(output)));
    document.flags = PDFModifiedDocument::Reset;
    document.suggestedFileName = (baseName.isEmpty() ? QStringLiteral("document") : baseName) + QStringLiteral("_scanned.pdf");
    result.documents.push_back(std::move(document));
    if (isCertified)
    {
        PDFDocMDPPermissions::addCertificationRemoved(&result, certificationSignaturesRemoved);
    }
    return result;
}

}   // namespace pdf
