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

#include "pdfcontentappender.h"
#include "pdfcontentcommandengine.h"
#include "pdfcontentcommands_images.h"
#include "pdfcontentcommands_layers.h"
#include "pdfcontentcommands_structure.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentlayers.h"
#include "pdfcontentnode.h"
#include "pdfcontenttext.h"
#include "pdfdocumentbuilder.h"
#include "pdfexception.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"

#include <algorithm>
#include <cmath>

namespace pdf
{

// The bodies of contract 7 (pdfcontentappender.h). The appender adds no write rule: every object is added and placed
// by a command of the editor, executed by a scratch session of the batch, and written by PDFContentDocumentWriter.

/// Contract 7, "The graphics state the old content leaves" (R33-7): the old content of a page, over which the
/// appender draws, is wrapped into ONE q ... Q (ISO 32000-2, 8.4.2: Q restores the state q saved - the clipping path,
/// the alphas, the blend mode, the soft mask, the overprint the old content leaves at its end do not reach the new
/// content; 8.4.1 Table 51). The children of the root before PDFContentContainer::getAppendIndex move into a new
/// group at the index 0 as they are (inside of the group they see the same state: q changes none); the children
/// behind the index (a rest the builder could not split) stay behind it. An unclosed node of the old content (more q
/// than Q, an open marked content) gets its closing operators from the editor, as something is written behind it.
/// Not registered (no JSON type): only the appender makes it.
class PDFContentAppenderWrapCommand : public PDFContentModelCommand
{
public:
    explicit PDFContentAppenderWrapCommand(const PDFContentContainerKey& key) :
        m_key(key)
    {
        setPlace(nullptr, m_key);
    }

    virtual QString getText() const override { return PDFContentAppender::tr("Isolate the content of the page"); }
    virtual QByteArray getType() const override { return QByteArray("appender_wrap"); }
    virtual QJsonObject toJson() const override { return QJsonObject(); }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        Work::Container* container = work.getContainer(m_key, errorText);
        if (!container || !container->source || !container->source->getRoot())
        {
            return false;
        }

        const PDFContentContainerPointer& source = container->source;
        const PDFContentNodePointer& root = source->getRoot();
        const PDFInteger appendIndex = source->getAppendIndex(root->getId());
        std::vector<PDFContentNodeId> children;
        QRectF boundingBox;
        for (PDFInteger i = 0; i < appendIndex && size_t(i) < root->getChildren().size(); ++i)
        {
            const PDFContentNodePointer& child = root->getChildren()[size_t(i)];
            children.push_back(child->getId());
            boundingBox = boundingBox.united(child->getBoundingBox());
        }
        if (children.empty())
        {
            *errorText = PDFContentAppender::tr("The page has no content to isolate.");
            return false;
        }

        const PDFContentContainer::Data& data = source->getData();
        PDFContentNodeId groupId;
        if (!work.insertGroup(container, root->getId(), 0, State{ data.initialState, data.initialSymbolicState }, boundingBox, &groupId, errorText))
        {
            return false;
        }

        for (size_t i = 0; i < children.size(); ++i)
        {
            if (!work.moveNode(container, children[i], groupId, PDFInteger(i), errorText))
            {
                return false;
            }
        }
        return true;
    }

private:
    PDFContentContainerKey m_key;
};

PDFContentAppender::PDFContentAppender(PDFDocumentPointer document, PDFCMSPointer cms) :
    m_document(std::move(document)),
    m_cms(std::move(cms))
{
    // A null document: every call fails (the header); there is nothing to write into
    m_isFailed = !m_document;
}

PDFContentAppender::~PDFContentAppender() = default;

void PDFContentAppender::setBatchPageCount(int count)
{
    m_batchPageCount = std::clamp(count, 1, MAXIMUM_BATCH_PAGE_COUNT);
}

bool PDFContentAppender::checkUsable(QString* errorText) const
{
    if (m_isFinished)
    {
        *errorText = tr("The content was added already; the adding has ended.");
        return false;
    }

    if (m_isFailed)
    {
        *errorText = m_isCanceled ? QString() : tr("The content cannot be added; an earlier step has failed.");
        return false;
    }

    return true;
}

void PDFContentAppender::setFailed(bool isCanceled)
{
    m_isFailed = true;
    m_isCanceled = m_isCanceled || isCanceled;
    releaseSession();
}

void PDFContentAppender::releaseSession()
{
    // The session is a QObject without a parent, owned here: destroyed directly in the thread of the appender (never
    // deleteLater - there may be no event loop)
    m_session.reset();
    m_loadedPages.clear();
    m_wrappedPages.clear();
}

bool PDFContentAppender::ensurePage(PDFInteger pageIndex, QString* errorText)
{
    if (pageIndex < 0)
    {
        *errorText = tr("The page does not exist.");
        return false;
    }

    if (pageIndex >= PDFInteger(m_document->getCatalog()->getPageCount()))
    {
        *errorText = tr("The page %1 does not exist.").arg(pageIndex + 1);
        return false;
    }

    if (!m_loadedPages.count(pageIndex))
    {
        // The control is asked before each page load: a canceled run fails without a text
        if (PDFOperationControl::isOperationCanceled(m_control))
        {
            errorText->clear();
            setFailed(true);
            return false;
        }

        // A full batch is written first: at most m_sessionBatchPageCount page containers live at a time
        if (m_session && m_loadedPages.size() >= size_t(m_sessionBatchPageCount))
        {
            if (!flush(errorText))
            {
                return false;
            }
        }

        if (!m_session)
        {
            m_session.reset(new PDFContentEditSession(m_document, m_cms, nullptr));
            m_sessionBatchPageCount = m_batchPageCount;
        }

        // The page only: content appended at the root of a page needs no form and no pattern cell
        const PDFContentContainerKey key = m_session->getPageKey(pageIndex);
        if (!m_session->loadContainer(key, m_control, errorText))
        {
            if (PDFOperationControl::isOperationCanceled(m_control))
            {
                errorText->clear();
                setFailed(true);
            }
            return false;
        }

        m_loadedPages.insert(pageIndex);
        m_maximumLoadedPageCount = std::max(m_maximumLoadedPageCount, m_session->getContainerKeys().size());
    }

    const PDFContentContainerPointer container = m_session->getContainer(m_session->getPageKey(pageIndex));
    if (!container || !container->getRoot() || container->isReadOnly())
    {
        *errorText = tr("The content of the page %1 cannot be changed.").arg(pageIndex + 1);
        return false;
    }

    return true;
}

bool PDFContentAppender::addObject(PDFInteger pageIndex, const PDFContentAppenderPlacement& placement, const CommandFactory& createCommand, QString* errorText)
{
    return addObject(pageIndex, placement, createCommand, AdjustFactory(), errorText);
}

bool PDFContentAppender::addObject(PDFInteger pageIndex, const PDFContentAppenderPlacement& placement, const CommandFactory& createCommand, const AdjustFactory& adjust, QString* errorText)
{
    QString localText;
    QString* text = errorText ? errorText : &localText;
    text->clear();

    if (!checkUsable(text) || !ensurePage(pageIndex, text))
    {
        return false;
    }

    // The layer is checked BEFORE the object is added: a reference, which is no layer of the current document, adds
    // nothing. The model is read by the session of the batch from the current document (never kept across batches).
    if (placement.layer.isValid())
    {
        if (!m_session->loadLayers(m_control))
        {
            text->clear();
            setFailed(true);
            return false;
        }

        const PDFContentLayersModelPointer layers = m_session->getLayers();
        if (!layers || !layers->getLayer(placement.layer))
        {
            *text = tr("The layer does not exist.");
            return false;
        }
    }

    // The add and its placement are one unit: a refused placement command takes back what this call has done
    const PDFContentContainerKey key = m_session->getPageKey(pageIndex);
    int executedCommands = 0;
    bool isWrappedHere = false;
    auto undoCall = [this, &executedCommands, &isWrappedHere, pageIndex]()
    {
        for (; executedCommands > 0; --executedCommands)
        {
            m_session->undo();
        }
        if (isWrappedHere)
        {
            m_wrappedPages.erase(pageIndex);
        }
    };

    // R33-7: content drawn over the old content of a page is isolated from the state the old content leaves - the old
    // content is wrapped into q ... Q once per page of a batch, before the first object over it
    if (!placement.isBelowContent && !m_wrappedPages.count(pageIndex))
    {
        const PDFContentContainerPointer container = m_session->getContainer(key);
        if (container->getAppendIndex(container->getRoot()->getId()) > 0)
        {
            if (!m_session->execute(std::make_shared<PDFContentAppenderWrapCommand>(key), text))
            {
                return false;
            }
            ++executedCommands;
            isWrappedHere = true;
        }
        m_wrappedPages.insert(pageIndex);
    }

    // The current version of the container (a command before gave it a new one)
    const PDFContentContainerPointer container = m_session->getContainer(key);
    const PDFContentNodeId rootId = container->getRoot()->getId();
    const PDFInteger index = placement.isBelowContent ? 0 : container->getAppendIndex(rootId);

    const PDFContentCommandPointer command = createCommand(PDFContentNodeReference{ key, rootId }, index);
    if (!m_session->execute(command, text))
    {
        undoCall();
        return false;
    }
    ++executedCommands;

    // The new object is the first added node of the change (PDFContentCommandWork::setAddedNodeAsObject)
    const std::vector<PDFContentNodeReference>& addedNodes = command->getChange().addedNodes;
    if (addedNodes.empty())
    {
        undoCall();
        *text = tr("The object was not added to the page %1.").arg(pageIndex + 1);
        return false;
    }
    const PDFContentNodeReference node = addedNodes.front();

    // The adjustment of the new object (the transform of a line): a part of the same unit
    if (adjust)
    {
        PDFContentCommandPointer adjustCommand;
        if (!adjust(node, &adjustCommand, text))
        {
            undoCall();
            return false;
        }

        if (adjustCommand)
        {
            if (!m_session->execute(adjustCommand, text))
            {
                undoCall();
                return false;
            }
            ++executedCommands;
        }
    }

    // The layer first, the tagging second: the layer wrapper stays inside of the tagged sequence (8.11.3.2)
    if (placement.layer.isValid())
    {
        if (!m_session->execute(PDFContentLayerCommands::createAssignLayer({ node }, placement.layer), text))
        {
            undoCall();
            return false;
        }
        ++executedCommands;
    }

    PDFContentCommandPointer taggingCommand;
    switch (placement.tagging)
    {
        case PDFContentAppenderPlacement::Tagging::None:
            break;

        case PDFContentAppenderPlacement::Tagging::Artifact:
            taggingCommand = PDFContentStructureCommands::createMarkArtifact({ node }, placement.artifactType, placement.artifactSubtype);
            break;

        case PDFContentAppenderPlacement::Tagging::Element:
            taggingCommand = PDFContentStructureCommands::createTagContent({ node }, placement.elementType);
            break;
    }

    if (taggingCommand)
    {
        if (!m_session->execute(taggingCommand, text))
        {
            undoCall();
            return false;
        }
        ++executedCommands;
    }

    text->clear();
    ++m_objectsAdded;
    return true;
}

PDFObjectReference PDFContentAppender::addLayer(const QString& name, QString* errorText)
{
    QString localText;
    QString* text = errorText ? errorText : &localText;
    text->clear();

    if (!checkUsable(text) || !flush(text))
    {
        return PDFObjectReference();
    }

    // A session of its own, which loads no page: only the layers model
    PDFContentEditSession session(m_document, m_cms, nullptr);
    if (!session.loadLayers(m_control) || !session.getLayers())
    {
        text->clear();
        setFailed(true);
        return PDFObjectReference();
    }

    std::set<PDFObjectReference> layersBefore;
    for (const PDFContentLayer& layer : session.getLayers()->getLayers())
    {
        layersBefore.insert(layer.reference);
    }

    // A name the model refuses (empty, only spaces, too long): its text; the appender goes on
    if (!session.execute(PDFContentLayerCommands::createAddLayer(name), text))
    {
        return PDFObjectReference();
    }

    const PDFContentEditSnapshotPointer snapshot = session.createSnapshot();
    if (!snapshot || !write(*snapshot, nullptr, text))
    {
        return PDFObjectReference();
    }

    // The reference of the new group: the one group the new document has and the old one had not
    const PDFContentLayersModelPointer layersAfter = PDFContentLayersModel::read(m_document.data(), m_control);
    if (!layersAfter)
    {
        text->clear();
        setFailed(true);
        return PDFObjectReference();
    }

    std::vector<PDFObjectReference> newLayers;
    for (const PDFContentLayer& layer : layersAfter->getLayers())
    {
        if (!layersBefore.count(layer.reference))
        {
            newLayers.push_back(layer.reference);
        }
    }

    if (newLayers.size() != 1)
    {
        *text = tr("The layer was not created.");
        setFailed(false);
        return PDFObjectReference();
    }

    return newLayers.front();
}

bool PDFContentAppender::addText(PDFInteger pageIndex,
                                 const QPointF& origin,
                                 const QString& text,
                                 const PDFContentNewTextOptions& options,
                                 const PDFContentAppenderPlacement& placement,
                                 QString* errorText)
{
    return addObject(pageIndex, placement, [&](const PDFContentNodeReference& parent, PDFInteger index)
    {
        return PDFContentTextCommands::createAddText(parent, index, origin, text, options);
    }, errorText);
}

bool PDFContentAppender::isLineRotation(int rotation)
{
    return rotation == 0 || rotation == 90 || rotation == 180 || rotation == 270;
}

PDFReal PDFContentAppender::getCapHeight(const PDFFont* font)
{
    // ISO 32000-2, 9.8.1, Table 120: the values of a font descriptor are in the glyph space of 1000 units per em
    constexpr PDFReal GLYPH_UNIT = 0.001;
    if (font)
    {
        const FontDescriptor* descriptor = font->getFontDescriptor();
        if (descriptor && isCapHeight(descriptor->capHeight * GLYPH_UNIT))
        {
            return descriptor->capHeight * GLYPH_UNIT;
        }
        if (descriptor && isCapHeight(descriptor->ascent * GLYPH_UNIT))
        {
            return descriptor->ascent * GLYPH_UNIT;
        }
    }
    return DEFAULT_CAP_HEIGHT;
}

bool PDFContentAppender::isCapHeight(PDFReal capHeight)
{
    return std::isfinite(capHeight) && capHeight > 0.0 && capHeight <= MAXIMUM_CAP_HEIGHT;
}

QTransform PDFContentAppender::getLineMatrix(const QPointF& anchor, const QPointF& lineAnchor, int rotation)
{
    // ISO 32000-2, 8.3.3: a rotation counterclockwise by the angle q is [cos q, sin q, -sin q, cos q, 0, 0]; the entries
    // of the four right angles are written exactly (no cos(90) of 6.1e-17 in the content)
    QTransform rotate;
    switch (rotation)
    {
        case 90:
            rotate = QTransform(0.0, 1.0, -1.0, 0.0, 0.0, 0.0);
            break;
        case 180:
            rotate = QTransform(-1.0, 0.0, 0.0, -1.0, 0.0, 0.0);
            break;
        case 270:
            rotate = QTransform(0.0, -1.0, 1.0, 0.0, 0.0, 0.0);
            break;
        default:
            break;
    }

    return QTransform::fromTranslate(-lineAnchor.x(), -lineAnchor.y()) * rotate * QTransform::fromTranslate(anchor.x(), anchor.y());
}

bool PDFContentAppender::createLineTransform(const PDFContentNodeReference& node,
                                             const QPointF& anchor,
                                             const PDFContentAppenderLinePlacement& line,
                                             PDFContentCommandPointer* command,
                                             QString* errorText) const
{
    // Step 2 of the contract: the line as the model of the new text has it (the widths the font writes, 9.4.4)
    const PDFContentTextModel model = PDFContentTextCommands::getModel(m_session.get(), node);
    if (!model.isValid() || model.getItems().empty() || model.getLines().size() != 1 || model.getRuns().empty())
    {
        *errorText = tr("The line of text cannot be placed.");
        return false;
    }

    const PDFContentTextModelItem& first = model.getItems().front();
    const PDFContentTextModelItem& last = model.getItems().back();
    const QTransform& objectToPage = model.getMatrix();
    const QPointF start = objectToPage.map(first.textMatrix.map(QPointF(0.0, 0.0)));
    const QPointF end = objectToPage.map(last.textMatrix.map(QPointF(last.advance, 0.0)));

    QPointF lineAnchor = start;
    switch (line.horizontalAnchor)
    {
        case PDFContentAppenderLinePlacement::HorizontalAnchor::Left:
            break;
        case PDFContentAppenderLinePlacement::HorizontalAnchor::Center:
            lineAnchor = (start + end) * 0.5;
            break;
        case PDFContentAppenderLinePlacement::HorizontalAnchor::Right:
            lineAnchor = end;
            break;
    }

    if (line.verticalAnchor == PDFContentAppenderLinePlacement::VerticalAnchor::Middle)
    {
        // Half of the cap height along the y axis of the text space of the first item (the font size is not in Tm): the
        // one of the caller, else the one of the font
        const PDFContentTextRun& run = model.getRuns()[first.run < model.getRuns().size() ? first.run : 0];
        const PDFReal capHeight = isCapHeight(line.capHeight) ? line.capHeight : getCapHeight(run.textState.font.data());
        const PDFReal middle = 0.5 * capHeight * run.textState.fontSize;
        lineAnchor += objectToPage.map(first.textMatrix.map(QPointF(0.0, middle))) - start;
    }

    for (const PDFReal value : { lineAnchor.x(), lineAnchor.y() })
    {
        if (!std::isfinite(value))
        {
            *errorText = tr("The line of text cannot be placed.");
            return false;
        }
    }

    // Step 3: no transform for the identity (Left, BaseLine, the rotation 0 - the origin is the anchor already)
    const QTransform matrix = getLineMatrix(anchor, lineAnchor, line.rotation);
    constexpr PDFReal TOLERANCE = 1e-9;
    if (matrix.type() <= QTransform::TxTranslate && std::abs(matrix.dx()) < TOLERANCE && std::abs(matrix.dy()) < TOLERANCE)
    {
        command->reset();
        return true;
    }

    *command = PDFContentCommandFactory::createTransform({ node }, matrix);
    return true;
}

bool PDFContentAppender::addText(PDFInteger pageIndex,
                                 const QPointF& anchor,
                                 const QString& text,
                                 const PDFContentNewTextOptions& options,
                                 const PDFContentAppenderLinePlacement& line,
                                 const PDFContentAppenderPlacement& placement,
                                 QString* errorText)
{
    QString localText;
    QString* resultText = errorText ? errorText : &localText;

    // The checks of a line come before anything is loaded (the appender refuses a finished or failed call first)
    if (!checkUsable(resultText))
    {
        return false;
    }

    // AddText takes U+000D and U+2028 as a line break too (pdfcontentcommands_text.h)
    if (text.contains(QChar(u'\n')) || text.contains(QChar(u'\r')) || text.contains(QChar(0x2028)))
    {
        *resultText = tr("A line of text cannot contain a line break.");
        return false;
    }

    if (!isLineRotation(line.rotation))
    {
        *resultText = tr("A line of text can be turned by 0, 90, 180 or 270 degrees only.");
        return false;
    }

    // One line is never wrapped
    PDFContentNewTextOptions lineOptions = options;
    lineOptions.wrap = PDFContentTextWrapOptions();

    return addObject(pageIndex, placement, [&](const PDFContentNodeReference& parent, PDFInteger index)
    {
        return PDFContentTextCommands::createAddText(parent, index, anchor, text, lineOptions);
    }, [&](const PDFContentNodeReference& node, PDFContentCommandPointer* command, QString* adjustText)
    {
        return createLineTransform(node, anchor, line, command, adjustText);
    }, errorText);
}

bool PDFContentAppender::addPath(PDFInteger pageIndex,
                                 const PDFContentPath& path,
                                 const PDFContentShapeAppearance& appearance,
                                 const PDFContentAppenderPlacement& placement,
                                 QString* errorText)
{
    return addObject(pageIndex, placement, [&](const PDFContentNodeReference& parent, PDFInteger index)
    {
        return PDFContentShapeCommands::createAddPath(parent, index, path, appearance);
    }, errorText);
}

bool PDFContentAppender::addImage(PDFInteger pageIndex,
                                  const PDFContentImageSourcePointer& image,
                                  const QTransform& matrix,
                                  bool isInterpolated,
                                  const PDFContentAppenderPlacement& placement,
                                  QString* errorText)
{
    if (!image)
    {
        QString localText;
        QString* text = errorText ? errorText : &localText;
        if (checkUsable(text))
        {
            *text = tr("There is no image to add.");
        }
        return false;
    }

    return addObject(pageIndex, placement, [&](const PDFContentNodeReference& parent, PDFInteger index)
    {
        return PDFContentImageCommands::createAddImage(parent, index, image, matrix, isInterpolated);
    }, errorText);
}

bool PDFContentAppender::write(const PDFContentEditSnapshot& snapshot, std::vector<PDFInteger>* pagesChanged, QString* errorText)
{
    PDFDocumentBuilder builder(m_document.data());
    const PDFContentWriteResult result = PDFContentDocumentWriter::write(m_document.data(), snapshot, &builder, PDFContentDocumentWriter::Options(), m_control, nullptr);

    switch (result.status)
    {
        case PDFContentWriteResult::Status::Success:
            break;

        case PDFContentWriteResult::Status::Canceled:
            errorText->clear();
            setFailed(true);
            return false;

        case PDFContentWriteResult::Status::PageErrors:
        {
            // Nothing of the batch is written: the errors by page, the first one as the text
            for (const auto& item : result.errors)
            {
                QStringList& texts = m_pageErrors[item.first];
                for (const PDFContentWriteError& error : item.second)
                {
                    texts.append(error.text);
                }
            }

            *errorText = tr("The content cannot be written.");
            for (const auto& item : m_pageErrors)
            {
                if (!item.second.isEmpty())
                {
                    *errorText = item.first >= 0 ? tr("The page %1 cannot be written: %2").arg(item.first + 1).arg(item.second.front()) : item.second.front();
                    break;
                }
            }
            setFailed(false);
            return false;
        }

        case PDFContentWriteResult::Status::DocumentChanged:
            // The session of the batch is made of the current document: a changed fingerprint is a defect, never ignored
            *errorText = tr("The content cannot be written: the document is not the one the content was added to.");
            setFailed(false);
            return false;
    }

    try
    {
        m_document = PDFDocumentPointer(new PDFDocument(builder.build()));
    }
    catch (const PDFException& exception)
    {
        *errorText = exception.getMessage();
        setFailed(false);
        return false;
    }

    if (pagesChanged)
    {
        *pagesChanged = result.pagesChanged;
    }
    return true;
}

bool PDFContentAppender::flush(QString* errorText)
{
    QString localText;
    QString* text = errorText ? errorText : &localText;
    text->clear();

    if (m_isFailed)
    {
        checkUsable(text);
        releaseSession();
        return false;
    }

    if (!m_session)
    {
        m_loadedPages.clear();
        return true;
    }

    // A batch without a change only releases its session
    const PDFContentEditSnapshotPointer snapshot = m_session->createSnapshot();
    if (!snapshot || snapshot->isEmpty())
    {
        releaseSession();
        return true;
    }

    std::vector<PDFInteger> pagesChanged;
    if (!write(*snapshot, &pagesChanged, text))
    {
        return false;
    }

    m_pagesChanged.insert(pagesChanged.cbegin(), pagesChanged.cend());
    ++m_flushCount;
    releaseSession();
    return true;
}

PDFDocumentPointer PDFContentAppender::finish(QString* errorText)
{
    const bool isFlushed = flush(errorText);
    m_isFinished = true;
    return isFlushed ? m_document : PDFDocumentPointer();
}

size_t PDFContentAppender::getLoadedPageCount() const
{
    return m_loadedPages.size();
}

}   // namespace pdf
