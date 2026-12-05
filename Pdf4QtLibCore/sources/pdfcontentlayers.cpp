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

#include "pdfcontentlayers.h"

#include "pdfcontenteditsession.h"
#include "pdfdocument.h"

namespace pdf
{

// Edit Content, stage E4, package P42. The contract is the head of pdfcontentlayers.h. Complete here: the lookup of
// a layer. The reading of /OCProperties, the changes of the model, the counts and the layer of a node are the work of
// the package: until then a document is read as a document without layers (an empty model), a change is refused
// with the text below, and a node has no layer.

/// The text of a function, which the package has not written yet
class PDFContentLayersHelper
{
public:
    PDFContentLayersHelper() = delete;

    static void setNotAvailable(QString* errorText)
    {
        if (errorText)
        {
            *errorText = PDFContentLayersModel::tr("The layers of the document cannot be changed yet.");
        }
    }
};

PDFContentLayersModelPointer PDFContentLayersModel::read(const PDFDocument* document, const PDFOperationControl* control)
{
    Q_UNUSED(control);

    if (!document)
    {
        return nullptr;
    }

    return std::make_shared<const PDFContentLayersModel>();
}

const PDFContentLayer* PDFContentLayersModel::getLayer(PDFObjectReference reference) const
{
    for (const PDFContentLayer& layer : m_layers)
    {
        if (layer.reference == reference)
        {
            return &layer;
        }
    }

    return nullptr;
}

QString PDFContentLayersModel::getLayerText(PDFObjectReference reference) const
{
    Q_UNUSED(reference);
    return QStringLiteral("none");
}

std::optional<PDFObjectReference> PDFContentLayersModel::parseLayerText(const QString& text) const
{
    Q_UNUSED(text);
    return std::nullopt;
}

PDFContentLayersModelPointer PDFContentLayersModel::withNewLayer(const QString& name, PDFObjectReference reference, QString* errorText) const
{
    Q_UNUSED(name);
    Q_UNUSED(reference);
    PDFContentLayersHelper::setNotAvailable(errorText);
    return nullptr;
}

PDFContentLayersModelPointer PDFContentLayersModel::withProperties(PDFObjectReference layer, const PDFContentLayerProperties& properties, QString* errorText) const
{
    Q_UNUSED(layer);
    Q_UNUSED(properties);
    PDFContentLayersHelper::setNotAvailable(errorText);
    return nullptr;
}

PDFContentLayersModelPointer PDFContentLayersModel::withMovedLayer(PDFObjectReference layer, PDFObjectReference parent, PDFInteger index, QString* errorText) const
{
    Q_UNUSED(layer);
    Q_UNUSED(parent);
    Q_UNUSED(index);
    PDFContentLayersHelper::setNotAvailable(errorText);
    return nullptr;
}

PDFContentLayersModelPointer PDFContentLayersModel::withDeletedLayer(PDFObjectReference layer, PDFContentLayerContentMode mode, QString* errorText) const
{
    Q_UNUSED(layer);
    Q_UNUSED(mode);
    PDFContentLayersHelper::setNotAvailable(errorText);
    return nullptr;
}

PDFContentLayerCountsPointer PDFContentLayerCounter::count(const PDFDocument* document, const PDFOperationControl* control)
{
    Q_UNUSED(control);

    if (!document)
    {
        return nullptr;
    }

    return std::make_shared<const PDFContentLayerCounts>();
}

PDFContentLayerUsagePointer PDFContentLayerCounter::collectUsage(const PDFDocument* document, quint64 replacedObjectsRevision, const PDFOperationControl* control)
{
    Q_UNUSED(control);

    if (!document)
    {
        return nullptr;
    }

    // Not complete: a command, which gets this usage, refuses to delete a layer
    std::shared_ptr<PDFContentLayerUsage> usage = std::make_shared<PDFContentLayerUsage>();
    usage->replacedObjectsRevision = replacedObjectsRevision;
    usage->isComplete = false;
    return usage;
}

PDFContentLayers::NodeLayer PDFContentLayers::getLayerOfNode(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(node);
    return NodeLayer();
}

std::map<PDFObjectReference, PDFInteger> PDFContentLayers::countObjects(const PDFContentEditSession* session, const PDFContentContainerKey& container)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    return std::map<PDFObjectReference, PDFInteger>();
}

std::vector<PDFContentNodeId> PDFContentLayers::getObjects(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFObjectReference layer)
{
    Q_UNUSED(session);
    Q_UNUSED(container);
    Q_UNUSED(layer);
    return std::vector<PDFContentNodeId>();
}

QString PDFContentLayers::getDisplayName(const PDFContentLayer& layer)
{
    return !layer.name.isEmpty() ? layer.name : tr("Layer %1").arg(layer.reference.objectNumber);
}

}   // namespace pdf
