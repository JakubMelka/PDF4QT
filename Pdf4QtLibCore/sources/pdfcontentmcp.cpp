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

// Edit Content: the rules of a script and of a listing for an assistant (the contracts are in the header).
//
// Everything here reads data of a document, which anybody could have written, or a script nobody trusts: every
// loop has its bound - the strings of one operation (the depth of an item is bounded by the reader of the script),
// the layers and the items of the order tree (the bounds of the layers model), the elements of a listed subtree
// (the window, the depth, one visited set), the resources of a page (MAXIMUM_RESOURCE_COUNT).

#include "pdfcontentmcp.h"

#include "pdfcatalog.h"
#include "pdfcolorspaces.h"
#include "pdfcontentcommands.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentjson.h"
#include "pdfcontentlayers.h"
#include "pdfcontentstructure.h"
#include "pdfcontenttext.h"
#include "pdfdocument.h"
#include "pdfdocumenttoolparameter.h"
#include "pdfexception.h"

#include <QCryptographicHash>

#include <algorithm>
#include <atomic>
#include <map>
#include <set>
#include <utility>

namespace pdf
{

/// Helpers of PDFContentMcp. Threads and ownership: static functions; the one state is an atomic counter of the
/// work (PDFContentMcp::getComposedPathCount).
class PDFContentMcpHelper
{
public:
    PDFContentMcpHelper() = delete;

    /// Most errors checkItemTexts gives for one operation (the reader of a script reports at most as many)
    static constexpr int MAXIMUM_ERROR_COUNT = 100;

    /// The paths checkItemTexts has composed in this process (one per error)
    static std::atomic<quint64> s_composedPathCount;

    /// The elements the listings of the structure have visited in this process
    static std::atomic<quint64> s_structureVisitedCount;

    /// The place of a layer in the order tree of the default configuration
    struct LayerPlace
    {
        PDFObjectReference layer;
        PDFObjectReference parent;      ///< Not valid: the top level, or a layer the order does not name
        PDFInteger index = -1;          ///< The place among the items of the array, which holds it; -1: not in the order
    };

    /// The layers of a model in the order of the listing: the order tree first (depth first, each layer once), then the
    /// layers the order does not name in the order of getLayers. The tree is bounded by the reader of the model
    /// (MAXIMUM_ORDER_DEPTH, MAXIMUM_ORDER_ITEMS); the walk has its own stack and one visited set.
    static std::vector<LayerPlace> getLayerPlaces(const PDFContentLayersModel& model)
    {
        std::vector<LayerPlace> places;
        std::set<PDFObjectReference> visited;

        struct Item
        {
            const std::vector<PDFContentLayerOrderItem>* items = nullptr;
            size_t next = 0;
            PDFObjectReference parent;
        };

        std::vector<Item> stack;
        stack.push_back(Item{ &model.getOrder(), 0, PDFObjectReference() });
        while (!stack.empty())
        {
            Item& top = stack.back();
            if (top.next >= top.items->size())
            {
                stack.pop_back();
                continue;
            }

            const size_t index = top.next++;
            const PDFContentLayerOrderItem& item = (*top.items)[index];
            const PDFObjectReference parent = top.parent;
            PDFObjectReference childParent = parent;
            if (item.kind == PDFContentLayerOrderItem::Kind::Layer)
            {
                if (item.isDuplicate || !model.getLayer(item.layer) || !visited.insert(item.layer).second)
                {
                    continue;
                }
                places.push_back(LayerPlace{ item.layer, parent, PDFInteger(index) });
                childParent = item.layer;
            }

            if (!item.children.empty() && stack.size() <= size_t(PDFContentLayersModel::MAXIMUM_ORDER_DEPTH))
            {
                // "top" is not used after this line
                stack.push_back(Item{ &item.children, 0, childParent });
            }
        }

        for (const PDFContentLayer& layer : model.getLayers())
        {
            if (visited.insert(layer.reference).second)
            {
                places.push_back(LayerPlace{ layer.reference, PDFObjectReference(), -1 });
            }
        }

        return places;
    }

    /// A field of a hash: the text, then a byte 0
    static void addField(QCryptographicHash& hash, const QByteArray& field)
    {
        hash.addData(field);
        hash.addData(QByteArrayView("\0", 1));
    }

    static void addField(QCryptographicHash& hash, qint64 number)
    {
        addField(hash, QByteArray::number(number));
    }

    /// The text of a usage state of a listing
    static QString getUsageText(PDFContentLayerUsageState state)
    {
        switch (state)
        {
            case PDFContentLayerUsageState::On:
                return QStringLiteral("on");
            case PDFContentLayerUsageState::Off:
                return QStringLiteral("off");
            case PDFContentLayerUsageState::Unset:
                break;
        }
        return QStringLiteral("unset");
    }

    /// A text of the document: { value (cut to \p maximumLength), origin: "document", truncated? }
    static QJsonObject createDocumentText(const QString& text, int maximumLength)
    {
        QJsonObject object;
        object.insert(QStringLiteral("value"), text.left(maximumLength));
        object.insert(QStringLiteral("origin"), QStringLiteral("document"));
        if (text.size() > maximumLength)
        {
            object.insert(QStringLiteral("truncated"), true);
        }
        return object;
    }

    /// The original entries of a category of the resources of the container of a page, ordered by their names
    static std::vector<PDFContentResources::Entry> getOriginalEntries(const PDFContentEditSession* session, PDFInteger pageIndex, PDFContentResourceCategory category)
    {
        if (!session)
        {
            return { };
        }

        const PDFContentContainerKey key = session->getPageKey(pageIndex);
        const PDFContentContainerPointer container = key.isValid() ? session->getContainer(key) : PDFContentContainerPointer();
        if (!container)
        {
            return { };
        }

        std::vector<PDFContentResources::Entry> entries;
        for (const PDFContentResources::Entry& entry : container->getResources().getEntries(category))
        {
            if (entry.isOriginal)
            {
                entries.push_back(entry);
            }
        }
        std::sort(entries.begin(), entries.end(), [](const PDFContentResources::Entry& left, const PDFContentResources::Entry& right) { return left.name < right.name; });
        return entries;
    }

    /// The name of an entry of a dictionary, which is a name; empty otherwise
    static QByteArray getName(const PDFDocument* document, const PDFDictionary* dictionary, const char* key)
    {
        const PDFObject& object = dictionary ? document->getObject(dictionary->get(key)) : PDFObject();
        return object.isName() ? object.getString() : QByteArray();
    }

    /// The font program of a font is in the document: its descriptor (of the descendant font of a Type0 font) has
    /// /FontFile, /FontFile2 or /FontFile3; a Type3 font draws its glyphs itself
    static bool isEmbedded(const PDFDocument* document, const PDFDictionary* font)
    {
        const QByteArray subtype = getName(document, font, "Subtype");
        if (subtype == "Type3")
        {
            return true;
        }

        const PDFDictionary* descriptorOwner = font;
        if (subtype == "Type0")
        {
            const PDFObject& descendants = document->getObject(font->get("DescendantFonts"));
            descriptorOwner = (descendants.isArray() && descendants.getArray()->getCount() > 0) ? document->getDictionaryFromObject(descendants.getArray()->getItem(0)) : nullptr;
        }

        const PDFDictionary* descriptor = descriptorOwner ? document->getDictionaryFromObject(descriptorOwner->get("FontDescriptor")) : nullptr;
        return descriptor && (descriptor->hasKey("FontFile") || descriptor->hasKey("FontFile2") || descriptor->hasKey("FontFile3"));
    }

    /// The listing of the structure: the subtree of an element down to a depth, a window of its elements in the order
    /// of the tree (an element before its children). A subtree, which lies whole before the window, is skipped by
    /// its count (counted only up to the offset left); the elements after the window are never visited - whether something is
    /// left is seen at the first element the window does not take (R33-12). The model reader gives every element one
    /// parent (pdfcontentstructure.cpp: one visited set, a second meeting is a foreign child), and the walk never goes
    /// deeper than the depth of the call.
    class StructureLister
    {
    public:
        explicit StructureLister(const PDFContentStructureModel* model, const PDFDocument* document, PDFInteger offset, int maximumElements, qint64 maximumTextLength) :
            m_model(model),
            m_document(document),
            m_skip(quint64(qMax(PDFInteger(0), offset))),
            m_emit(maximumElements),
            m_remainingText(maximumTextLength)
        {

        }

        /// Number of the elements below an element down to the depth (the element itself is not counted), counted only
        /// up to \p limit + 1: the caller asks only, whether the subtree lies whole before the window (R33-12 - the
        /// count stops as soon as it exceeds the offset left). Its own stack, never deeper than the depth.
        quint64 countBelow(PDFContentStructureElementId id, int remainingDepth, quint64 limit)
        {
            quint64 count = 0;
            std::vector<std::pair<PDFContentStructureElementId, int>> stack;
            stack.emplace_back(id, remainingDepth);
            while (!stack.empty() && count <= limit)
            {
                const std::pair<PDFContentStructureElementId, int> current = stack.back();
                stack.pop_back();
                if (current.second <= 0)
                {
                    continue;
                }

                for (const PDFContentStructureElementId child : getChildElements(current.first))
                {
                    ++m_visitedCount;
                    if (++count > limit)
                    {
                        break;
                    }
                    stack.emplace_back(child, current.second - 1);
                }
            }
            return count;
        }

        /// The elements below an element inside of the window
        QJsonArray list(PDFContentStructureElementId id, int remainingDepth)
        {
            QJsonArray items;
            if (remainingDepth <= 0)
            {
                return items;
            }

            for (const PDFContentStructureElementId child : getChildElements(id))
            {
                if (m_emit <= 0)
                {
                    // An element the window does not take: something is left for the next call
                    m_hasMore = true;
                    break;
                }
                ++m_visitedCount;

                QJsonObject item;
                if (m_skip > 0)
                {
                    const quint64 total = countBelow(child, remainingDepth - 1, m_skip) + 1;
                    if (m_skip >= total)
                    {
                        // The whole subtree is before the window
                        m_skip -= total;
                        continue;
                    }

                    // The element is before the window, an element below it is inside: listed as the place of its
                    // children only
                    --m_skip;
                    item.insert(QStringLiteral("id"), m_model->getElementText(child));
                    item.insert(QStringLiteral("partial"), true);
                }
                else
                {
                    qint64 textLength = 0;
                    item = describe(child, &textLength);
                    if (m_emitted > 0 && textLength > m_remainingText)
                    {
                        // The window ends before an element, whose texts do not fit (the first one is always listed)
                        m_emit = 0;
                        m_hasMore = true;
                        break;
                    }
                    m_remainingText -= qMin(textLength, m_remainingText);
                    --m_emit;
                    ++m_emitted;
                }

                if (remainingDepth > 1 && !getChildElements(child).empty())
                {
                    if (m_emit > 0)
                    {
                        const QJsonArray children = list(child, remainingDepth - 1);
                        if (!children.isEmpty())
                        {
                            item.insert(QStringLiteral("children"), children);
                        }
                    }
                    else
                    {
                        m_hasMore = true;
                    }
                }

                items.append(item);
            }

            return items;
        }

        quint64 getEmittedCount() const { return m_emitted; }

        /// An element of the subtree after the window exists (known only after list)
        bool hasMore() const { return m_hasMore; }

        /// The elements the listing visited (counted or listed); for the row of R33-12
        quint64 getVisitedCount() const { return m_visitedCount; }

    private:
        /// The child elements of an element, which exist and are not removed, in their order
        std::vector<PDFContentStructureElementId> getChildElements(PDFContentStructureElementId id) const
        {
            std::vector<PDFContentStructureElementId> children;
            const PDFContentStructureElement* element = m_model->getElement(id);
            if (!element)
            {
                return children;
            }

            for (const PDFContentStructureChild& child : element->children)
            {
                const PDFContentStructureElement* childElement = child.kind == PDFContentStructureChild::Kind::Element ? m_model->getElement(child.element) : nullptr;
                if (childElement && !childElement->isRemoved && child.element != 0)
                {
                    children.push_back(child.element);
                }
            }
            return children;
        }

        /// One element of the listing without its children
        QJsonObject describe(PDFContentStructureElementId id, qint64* textLength) const
        {
            const PDFContentStructureElement* element = m_model->getElement(id);
            QJsonObject item;
            item.insert(QStringLiteral("id"), m_model->getElementText(id));
            item.insert(QStringLiteral("type"), QString::fromLatin1(element->type.left(PDFContentMcp::MAXIMUM_NAME_LENGTH)));
            if (!element->standardType.isEmpty() && element->standardType != element->type)
            {
                item.insert(QStringLiteral("standardType"), QString::fromLatin1(element->standardType.left(PDFContentMcp::MAXIMUM_NAME_LENGTH)));
            }

            const std::pair<const char*, const std::optional<QString>*> texts[] = { { "title", &element->title },
                                                                                   { "alt", &element->alternateText },
                                                                                   { "actualText", &element->actualText },
                                                                                   { "expanded", &element->expandedText },
                                                                                   { "lang", &element->language } };
            for (const auto& text : texts)
            {
                if (text.second->has_value())
                {
                    const QJsonObject value = createDocumentText(**text.second, PDFContentMcp::MAXIMUM_ELEMENT_TEXT_LENGTH);
                    *textLength += qint64(value.value(QStringLiteral("value")).toString().size());
                    item.insert(QString::fromLatin1(text.first), value);
                }
            }

            if (element->page.isValid())
            {
                const size_t pageIndex = m_document->getCatalog()->getPageIndexFromPageReference(element->page);
                if (pageIndex < m_document->getCatalog()->getPageCount())
                {
                    item.insert(QStringLiteral("page"), qint64(pageIndex + 1));
                }
            }

            qint64 contentItems = 0;
            for (const PDFContentStructureChild& child : element->children)
            {
                contentItems += child.kind == PDFContentStructureChild::Kind::Element ? 0 : 1;
            }
            item.insert(QStringLiteral("contentItems"), contentItems);
            item.insert(QStringLiteral("childCount"), qint64(getChildElements(id).size()));
            item.insert(QStringLiteral("origin"), QStringLiteral("document"));
            return item;
        }

        const PDFContentStructureModel* m_model;
        const PDFDocument* m_document;
        quint64 m_skip;
        int m_emit;
        qint64 m_remainingText;
        quint64 m_emitted = 0;
        quint64 m_visitedCount = 0;
        bool m_hasMore = false;
    };
};

std::atomic<quint64> PDFContentMcpHelper::s_composedPathCount = 0;
std::atomic<quint64> PDFContentMcpHelper::s_structureVisitedCount = 0;

quint64 PDFContentMcp::getComposedPathCount()
{
    return PDFContentMcpHelper::s_composedPathCount.load(std::memory_order_relaxed);
}

quint64 PDFContentMcp::getStructureVisitedCount()
{
    return PDFContentMcpHelper::s_structureVisitedCount.load(std::memory_order_relaxed);
}

bool PDFContentMcp::isScriptOperation(const QString& type)
{
    // The fragment of the clipboard of the editor: bytes of a private form, which no listing gives and no user reads
    return type != QLatin1String(PDFContentCommandFactory::TYPE_PASTE);
}

QString PDFContentMcp::getScriptOperationError(const QString& type)
{
    if (type == QLatin1String(PDFContentCommandFactory::TYPE_PASTE))
    {
        return tr("The operation “%1” is not available in a script; use “%2” to duplicate objects.").arg(type, QString::fromLatin1(PDFContentCommandFactory::TYPE_COPY));
    }

    return tr("The operation “%1” is not available in a script.").arg(PDFDocumentToolParameterDefinition::sanitizeForMessage(type));
}

QStringList PDFContentMcp::checkItemTexts(const QJsonObject& item, const QString& path)
{
    using Helper = PDFContentMcpHelper;

    // Identifiers have their own syntax and their own reader (contract 2, check 5); so has the temporary name "as"
    // (PDFContentJson::readScript refuses a name with a space, a control or a format character)
    static const std::set<QString> identifierKeys = { QStringLiteral("ids"), QStringLiteral("id"), QStringLiteral("parent"),
                                                      QStringLiteral("tags"), QStringLiteral("tag"), QStringLiteral("layer") };
    const QString nameKey = QString::fromLatin1(PDFContentJson::KEY_AS);
    const QString textKey = QStringLiteral("text");

    // R33-1: the walk holds one frame per level (an object or an array with the index of its next value), never a
    // path: the path of a string is composed only for an error, from the frames. A key longer than MAXIMUM_KEY_LENGTH
    // is refused before its value is walked. So the work is bounded by the values and the memory by the depth (32
    // levels, bounded by the reader of the script), whatever the width of the item.
    struct Frame
    {
        QJsonObject object;
        QJsonArray array;
        bool isArray = false;
        qsizetype next = 0;         ///< The index of the next value
        qsizetype count = 0;        ///< The number of the values
        QString segment;            ///< How the parent names this value: ".key" or "[i]" (the key sanitized)
        QString key;                ///< The key of the object, which holds the value (of the array, which holds it)
    };

    const auto composePath = [&path](const std::vector<Frame>& frames, const QString& last)
    {
        Helper::s_composedPathCount.fetch_add(1, std::memory_order_relaxed);
        QString result = path;
        for (const Frame& frame : frames)
        {
            result += frame.segment;
        }
        return result + last;
    };

    QStringList errors;
    std::vector<Frame> frames;
    Frame root;
    root.object = item;
    root.count = item.size();
    frames.push_back(std::move(root));

    while (!frames.empty() && errors.size() < Helper::MAXIMUM_ERROR_COUNT)
    {
        Frame& frame = frames.back();
        if (frame.next >= frame.count)
        {
            frames.pop_back();
            continue;
        }

        const qsizetype index = frame.next++;
        QJsonValue value;
        QString key;
        QString segment;
        if (frame.isArray)
        {
            value = frame.array.at(index);
            key = frame.key;
            segment = QStringLiteral("[%1]").arg(index);
        }
        else
        {
            const auto it = frame.object.constBegin() + index;
            key = it.key();
            if (key.size() > MAXIMUM_KEY_LENGTH)
            {
                errors << QStringLiteral("%1: %2").arg(composePath(frames, QString()), tr("The key “%1” is longer than %2 characters.").arg(PDFContentJson::quoteForMessage(key)).arg(MAXIMUM_KEY_LENGTH));
                continue;
            }

            const bool isTopLevel = frames.size() == 1;
            if (identifierKeys.count(key) || (isTopLevel && (key == QLatin1String(PDFContentJson::KEY_TYPE) || key == nameKey)))
            {
                continue;
            }
            value = it.value();
            segment = QStringLiteral(".%1").arg(PDFDocumentToolParameterDefinition::sanitizeForMessage(key, MAXIMUM_KEY_LENGTH));
        }

        if (value.isObject() || value.isArray())
        {
            Frame child;
            child.isArray = value.isArray();
            if (child.isArray)
            {
                child.array = value.toArray();
                child.count = child.array.size();
            }
            else
            {
                child.object = value.toObject();
                child.count = child.object.size();
            }
            child.segment = segment;
            child.key = key;
            frames.push_back(std::move(child));     // The reference "frame" is not used after this
            continue;
        }

        if (!value.isString())
        {
            continue;
        }

        const QString text = value.toString();
        if (text.size() > PDFContentJson::MAXIMUM_TEXT_LENGTH)
        {
            errors << QStringLiteral("%1: %2").arg(composePath(frames, segment), tr("The text is longer than %1 characters.").arg(PDFContentJson::MAXIMUM_TEXT_LENGTH));
            continue;
        }

        // A typed text takes the line breaks as Enter; no other string has a line
        const bool isText = key == textKey;
        for (qsizetype i = 0; i < text.size(); ++i)
        {
            char32_t codePoint = text[i].unicode();
            if (text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate())
            {
                codePoint = QChar::surrogateToUcs4(text[i], text[i + 1]);
                ++i;
            }

            if (isText && (codePoint == 0x000A || codePoint == 0x000D || codePoint == 0x2028))
            {
                continue;
            }

            if (codePoint == 0x000A || codePoint == 0x000D || codePoint == 0x2028 || PDFContentTextModel::isRefusedCharacter(codePoint))
            {
                const QString hex = QString::number(quint32(codePoint), 16).toUpper().rightJustified(4, QLatin1Char('0'));
                errors << QStringLiteral("%1: %2").arg(composePath(frames, segment), tr("The text contains the character U+%1, which is not allowed.").arg(hex));
                break;
            }
        }
    }

    return errors;
}

QByteArray PDFContentMcp::getLayersRevision(const PDFContentLayersModel* model)
{
    using Helper = PDFContentMcpHelper;

    if (!model || (model->getLayers().empty() && model->getOrder().empty()))
    {
        return QByteArray();
    }

    // The places of the layers in the order tree (their parents and indices)
    std::map<PDFObjectReference, Helper::LayerPlace> places;
    for (const Helper::LayerPlace& place : Helper::getLayerPlaces(*model))
    {
        places[place.layer] = place;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayView("PDF4QT layers revision 1"));
    for (const PDFContentLayer& layer : model->getLayers())
    {
        const Helper::LayerPlace place = places.count(layer.reference) ? places.at(layer.reference) : Helper::LayerPlace();
        Helper::addField(hash, layer.reference.objectNumber);
        Helper::addField(hash, layer.reference.generation);
        Helper::addField(hash, layer.name.toUtf8());
        Helper::addField(hash, layer.isOn ? 1 : 0);
        Helper::addField(hash, qint64(layer.printState));
        Helper::addField(hash, qint64(layer.exportState));
        Helper::addField(hash, layer.isLocked ? 1 : 0);
        Helper::addField(hash, layer.isListed ? 1 : 0);
        Helper::addField(hash, place.parent.objectNumber);
        Helper::addField(hash, place.parent.generation);
        Helper::addField(hash, place.index);
    }

    // The order tree: every item with its depth, depth first (the tree is bounded by the reader of the model)
    hash.addData(QByteArrayView("order"));
    std::vector<std::pair<const PDFContentLayerOrderItem*, int>> stack;
    for (auto it = model->getOrder().crbegin(); it != model->getOrder().crend(); ++it)
    {
        stack.emplace_back(&*it, 0);
    }
    while (!stack.empty())
    {
        const std::pair<const PDFContentLayerOrderItem*, int> current = stack.back();
        stack.pop_back();

        Helper::addField(hash, qint64(current.second));
        Helper::addField(hash, qint64(current.first->kind));
        Helper::addField(hash, current.first->layer.objectNumber);
        Helper::addField(hash, current.first->layer.generation);
        Helper::addField(hash, current.first->label.toUtf8());

        if (current.second < PDFContentLayersModel::MAXIMUM_ORDER_DEPTH)
        {
            for (auto it = current.first->children.crbegin(); it != current.first->children.crend(); ++it)
            {
                stack.emplace_back(&*it, current.second + 1);
            }
        }
    }

    return hash.result();
}

QByteArray PDFContentMcp::getStructureRevision(const PDFContentStructureModel* model)
{
    return (model && !model->isEmpty()) ? model->getSourceFingerprint() : QByteArray();
}

QJsonObject PDFContentMcp::writeLayers(const PDFContentEditSession* session, PDFInteger offset, int maximumCount)
{
    using Helper = PDFContentMcpHelper;

    const PDFContentLayersModelPointer model = session ? session->getLayers() : PDFContentLayersModelPointer();
    QJsonObject result;
    QJsonArray items;
    if (!model)
    {
        result.insert(QStringLiteral("revision"), QString());
        result.insert(QStringLiteral("count"), 0);
        result.insert(QStringLiteral("items"), items);
        return result;
    }

    const std::vector<Helper::LayerPlace> places = Helper::getLayerPlaces(*model);
    const size_t first = size_t(qBound(PDFInteger(0), offset, PDFInteger(places.size())));
    const size_t count = size_t(qBound(1, maximumCount, PDFContentJson::MAXIMUM_LIST_OBJECT_COUNT));
    const size_t end = std::min(places.size(), first + count);
    for (size_t i = first; i < end; ++i)
    {
        const Helper::LayerPlace& place = places[i];
        const PDFContentLayer* layer = model->getLayer(place.layer);

        QJsonObject item;
        item.insert(QStringLiteral("id"), model->getLayerText(place.layer));
        item.insert(QStringLiteral("name"), Helper::createDocumentText(layer->name, MAXIMUM_NAME_LENGTH));
        item.insert(QStringLiteral("on"), layer->isOn);
        item.insert(QStringLiteral("print"), Helper::getUsageText(layer->printState));
        item.insert(QStringLiteral("export"), Helper::getUsageText(layer->exportState));
        item.insert(QStringLiteral("locked"), layer->isLocked);
        item.insert(QStringLiteral("parent"), model->getLayerText(place.parent));
        if (place.index >= 0)
        {
            item.insert(QStringLiteral("index"), qint64(place.index));
        }
        item.insert(QStringLiteral("listed"), layer->isListed);
        items.append(item);
    }

    result.insert(QStringLiteral("revision"), QString::fromLatin1(getLayersRevision(model.get()).toHex()));
    result.insert(QStringLiteral("count"), qint64(places.size()));
    result.insert(QStringLiteral("items"), items);
    if (end < places.size())
    {
        result.insert(QStringLiteral("nextOffset"), qint64(end));
    }
    return result;
}

QJsonObject PDFContentMcp::writeStructure(const PDFContentEditSession* session, const StructureOptions& options, QString* errorText)
{
    using Helper = PDFContentMcpHelper;

    const PDFContentStructureModelPointer model = session ? session->getStructure() : PDFContentStructureModelPointer();
    const QString parentText = options.parent.isEmpty() ? QStringLiteral("root") : options.parent;

    QJsonObject result;
    if (!model || model->isEmpty())
    {
        if (parentText != QLatin1String("root"))
        {
            *errorText = QStringLiteral("parent: %1").arg(tr("The tag “%1” does not exist.").arg(PDFDocumentToolParameterDefinition::sanitizeForMessage(parentText)));
            return QJsonObject();
        }

        result.insert(QStringLiteral("revision"), QString());
        result.insert(QStringLiteral("count"), 0);
        result.insert(QStringLiteral("parent"), parentText);
        result.insert(QStringLiteral("items"), QJsonArray());
        return result;
    }

    const PDFContentStructureElementId parent = parentText == QLatin1String("root") ? 0 : model->parseElementText(parentText);
    const PDFContentStructureElement* parentElement = parent >= 0 ? model->getElement(parent) : nullptr;
    if (!parentElement || parentElement->isRemoved)
    {
        *errorText = QStringLiteral("parent: %1").arg(tr("The tag “%1” does not exist.").arg(PDFDocumentToolParameterDefinition::sanitizeForMessage(parentText)));
        return QJsonObject();
    }

    qint64 count = 0;
    for (const PDFContentStructureElement& element : model->getElements())
    {
        count += (element.id != 0 && !element.isRemoved) ? 1 : 0;
    }

    const int depth = qBound(1, options.depth, PDFContentJson::MAXIMUM_LIST_DEPTH);
    const int maximumElements = qBound(1, options.maximumElements, PDFContentJson::MAXIMUM_LIST_OBJECT_COUNT);
    const PDFInteger offset = qMax(PDFInteger(0), options.offset);
    Helper::StructureLister lister(model.get(), session->getDocument(), offset, maximumElements, qBound(qint64(0), options.maximumTextLength, PDFContentJson::MAXIMUM_LIST_TEXT_LENGTH));
    const QJsonArray items = lister.list(parent, depth);
    Helper::s_structureVisitedCount.fetch_add(lister.getVisitedCount(), std::memory_order_relaxed);

    result.insert(QStringLiteral("revision"), QString::fromLatin1(getStructureRevision(model.get()).toHex()));
    result.insert(QStringLiteral("count"), count);
    result.insert(QStringLiteral("parent"), parent == 0 ? QStringLiteral("root") : model->getElementText(parent));
    result.insert(QStringLiteral("items"), items);

    const quint64 end = quint64(offset) + lister.getEmittedCount();
    if (lister.getEmittedCount() > 0 && lister.hasMore())
    {
        result.insert(QStringLiteral("nextOffset"), qint64(end));
    }
    return result;
}

QJsonArray PDFContentMcp::writeFonts(const PDFContentEditSession* session, PDFInteger pageIndex, bool* isTruncated)
{
    using Helper = PDFContentMcpHelper;

    *isTruncated = false;
    QJsonArray fonts;
    const PDFDocument* document = session ? session->getDocument() : nullptr;
    if (!document)
    {
        return fonts;
    }

    for (const PDFContentResources::Entry& entry : Helper::getOriginalEntries(session, pageIndex, PDFContentResourceCategory::Font))
    {
        if (fonts.size() >= MAXIMUM_RESOURCE_COUNT)
        {
            *isTruncated = true;
            break;
        }

        const PDFDictionary* font = document->getDictionaryFromObject(entry.object);
        QJsonObject item;
        item.insert(QStringLiteral("name"), QStringLiteral("/%1").arg(QString::fromLatin1(entry.name.left(MAXIMUM_NAME_LENGTH))));
        item.insert(QStringLiteral("baseFont"), QString::fromLatin1(Helper::getName(document, font, "BaseFont").left(MAXIMUM_NAME_LENGTH)));
        item.insert(QStringLiteral("type"), QString::fromLatin1(Helper::getName(document, font, "Subtype").left(MAXIMUM_NAME_LENGTH)));
        item.insert(QStringLiteral("embedded"), font && Helper::isEmbedded(document, font));
        item.insert(QStringLiteral("origin"), QStringLiteral("document"));
        fonts.append(item);
    }

    return fonts;
}

QJsonArray PDFContentMcp::writeColorSpaces(const PDFContentEditSession* session, PDFInteger pageIndex, bool* isTruncated)
{
    using Helper = PDFContentMcpHelper;

    *isTruncated = false;
    QJsonArray spaces;
    const PDFDocument* document = session ? session->getDocument() : nullptr;
    if (!document)
    {
        return spaces;
    }

    for (const PDFContentResources::Entry& entry : Helper::getOriginalEntries(session, pageIndex, PDFContentResourceCategory::ColorSpace))
    {
        if (spaces.size() >= MAXIMUM_RESOURCE_COUNT)
        {
            *isTruncated = true;
            break;
        }

        const PDFObject& object = document->getObject(entry.object);
        QByteArray family;
        if (object.isName())
        {
            family = object.getString();
        }
        else if (object.isArray() && object.getArray()->getCount() > 0 && document->getObject(object.getArray()->getItem(0)).isName())
        {
            family = document->getObject(object.getArray()->getItem(0)).getString();
        }

        QJsonObject item;
        item.insert(QStringLiteral("name"), QStringLiteral("/%1").arg(QString::fromLatin1(entry.name.left(MAXIMUM_NAME_LENGTH))));
        item.insert(QStringLiteral("family"), QString::fromLatin1(family.left(MAXIMUM_NAME_LENGTH)));

        // The number of the components, when the space can be read (a hostile space is no error of the listing)
        try
        {
            const PDFColorSpacePointer space = PDFAbstractColorSpace::createColorSpace(nullptr, document, nullptr, object);
            const size_t components = space ? space->getColorComponentCount() : 0;
            if (components >= 1 && components <= 32)
            {
                item.insert(QStringLiteral("components"), qint64(components));
            }
        }
        catch (const PDFException&)
        {
            // Left out: the space cannot be read
        }

        item.insert(QStringLiteral("origin"), QStringLiteral("document"));
        spaces.append(item);
    }

    return spaces;
}

}   // namespace pdf
