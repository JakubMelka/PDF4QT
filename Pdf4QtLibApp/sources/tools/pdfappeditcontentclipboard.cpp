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

#include "pdfappeditcontentclipboard.h"

#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumentpermissions.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentselection.h"
#include "pdfappeditcontentview.h"
#include "pdfdocumenttoolgui.h"

#include "pdfcontentcommands_text.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentfragment.h"
#include "pdfcontenttext.h"
#include "pdfdeferreddeletion.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QRandomGenerator>
#include <QStringDecoder>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace pdf
{

// ---------------------------------------------------------------- the binary form of the own format

/// The writer of the binary form (big-endian)
class PDFAppEditContentClipboardWriter
{
public:
    void appendU8(quint8 value) { m_data.append(char(value)); }

    void appendU32(quint32 value)
    {
        char bytes[4];
        qToBigEndian(value, bytes);
        m_data.append(bytes, 4);
    }

    void appendU64(quint64 value)
    {
        char bytes[8];
        qToBigEndian(value, bytes);
        m_data.append(bytes, 8);
    }

    void appendI64(qint64 value) { appendU64(quint64(value)); }

    void appendDouble(double value)
    {
        quint64 bits = 0;
        static_assert(sizeof(bits) == sizeof(value));
        std::memcpy(&bits, &value, sizeof(bits));
        appendU64(bits);
    }

    void appendBytes(const QByteArray& bytes)
    {
        appendU32(quint32(bytes.size()));
        m_data.append(bytes);
    }

    void appendRecord(quint32 tag, const QByteArray& payload)
    {
        appendU32(tag);
        appendU64(quint64(payload.size()));
        m_data.append(payload);
    }

    const QByteArray& getData() const { return m_data; }

private:
    QByteArray m_data;
};

/// The reader of the binary form: every read checks the bytes left first (hostile input)
class PDFAppEditContentClipboardReader
{
public:
    explicit PDFAppEditContentClipboardReader(const char* data, qsizetype size) : m_data(data), m_size(size) { }

    qsizetype getRemaining() const { return m_size - m_position; }
    bool isAtEnd() const { return m_position == m_size; }

    bool readU8(quint8* value)
    {
        if (getRemaining() < 1)
        {
            return false;
        }
        *value = quint8(m_data[m_position]);
        m_position += 1;
        return true;
    }

    bool readU32(quint32* value)
    {
        if (getRemaining() < 4)
        {
            return false;
        }
        *value = qFromBigEndian<quint32>(m_data + m_position);
        m_position += 4;
        return true;
    }

    bool readU64(quint64* value)
    {
        if (getRemaining() < 8)
        {
            return false;
        }
        *value = qFromBigEndian<quint64>(m_data + m_position);
        m_position += 8;
        return true;
    }

    bool readI64(qint64* value)
    {
        quint64 bits = 0;
        if (!readU64(&bits))
        {
            return false;
        }
        *value = qint64(bits);
        return true;
    }

    bool readDouble(double* value)
    {
        quint64 bits = 0;
        if (!readU64(&bits))
        {
            return false;
        }
        std::memcpy(value, &bits, sizeof(bits));
        return true;
    }

    /// A length and the bytes; the length is checked against the bytes left and \p maximumSize before the copy
    bool readBytes(QByteArray* bytes, qsizetype maximumSize)
    {
        quint32 length = 0;
        if (!readU32(&length) || qsizetype(length) > maximumSize || qsizetype(length) > getRemaining())
        {
            return false;
        }
        *bytes = QByteArray(m_data + m_position, qsizetype(length));
        m_position += qsizetype(length);
        return true;
    }

    /// A reader of the next \p length bytes (they are skipped here); false, when they are not there
    bool readPart(quint64 length, PDFAppEditContentClipboardReader* part)
    {
        if (length > quint64(getRemaining()))
        {
            return false;
        }
        *part = PDFAppEditContentClipboardReader(m_data + m_position, qsizetype(length));
        m_position += qsizetype(length);
        return true;
    }

    const char* getCurrent() const { return m_data + m_position; }

private:
    const char* m_data = nullptr;
    qsizetype m_size = 0;
    qsizetype m_position = 0;
};

/// The constants and the parts of the format and of the actions
class PDFAppEditContentClipboardHelper
{
public:
    PDFAppEditContentClipboardHelper() = delete;

    static constexpr const char MAGIC[] = "PDF4QTCB";
    static constexpr qsizetype MAGIC_SIZE = 8;

    static constexpr quint32 TAG_IDENTITY = 0x49444E54;     ///< 'IDNT'
    static constexpr quint32 TAG_PAGE = 0x50414745;         ///< 'PAGE'
    static constexpr quint32 TAG_NODES = 0x4E4F4445;        ///< 'NODE'
    static constexpr quint32 TAG_TEXT = 0x54455854;         ///< 'TEXT'
    static constexpr quint32 TAG_CONTENT = 0x434F4E54;      ///< 'CONT' (FX5: PDFContentFragment::write)

    /// The bytes of one node of the record NODE: the kind (1), the page (8), the object number and the generation (8 + 8), the identifier (8)
    static constexpr qsizetype NODE_SIZE = 33;

    /// The UTF-8 bytes of the longest text (a UTF-16 code unit is at most three bytes; a pair of two units four)
    static constexpr qsizetype MAXIMUM_TEXT_BYTES = 3 * PDFContentTextModel::MAXIMUM_TEXT_LENGTH;

    /// The identifier of the notices of the clipboard (one at a time)
    static constexpr const char* NOTICE_ID = "clipboard";

    /// The default size of a pasted or dropped text (points)
    static constexpr PDFReal TEXT_FONT_SIZE = 12.0;

    static QString getDamagedText()
    {
        return PDFAppEditContentClipboard::tr("The content on the clipboard is damaged or was written by a newer version of PDF4QT.");
    }

    static bool isFinite(double value) { return std::isfinite(value); }

    static bool readIdentity(PDFAppEditContentClipboardReader* reader, PDFAppEditContentClipboardData* data)
    {
        if (!reader->readBytes(&data->instanceId, PDFAppEditContentClipboard::INSTANCE_ID_SIZE) ||
            !reader->readBytes(&data->sessionId, PDFAppEditContentClipboard::INSTANCE_ID_SIZE))
        {
            return false;
        }
        return isValidIdentifier(data->instanceId) && isValidIdentifier(data->sessionId) && reader->isAtEnd();
    }

    static bool isValidIdentifier(const QByteArray& identifier)
    {
        return identifier.isEmpty() || identifier.size() == PDFAppEditContentClipboard::INSTANCE_ID_SIZE;
    }

    /// Sets the reason of a refused content (\p errorText may be nullptr) and returns no value
    static std::optional<PDFAppEditContentClipboardData> refuse(QString* errorText, const QString& text)
    {
        if (errorText)
        {
            *errorText = text;
        }
        return std::nullopt;
    }

    static bool readPage(PDFAppEditContentClipboardReader* reader, PDFAppEditContentClipboardData* data)
    {
        qint64 pageIndex = 0;
        double values[4] = { };
        if (!reader->readI64(&pageIndex))
        {
            return false;
        }
        for (double& value : values)
        {
            if (!reader->readDouble(&value) || !isFinite(value))
            {
                return false;
            }
        }
        // R11-12: the corners within PDFContentFragment::MAXIMUM_BOX_COORDINATE, as the reader of the fragment checks them
        const PDFReal limit = PDFContentFragment::MAXIMUM_BOX_COORDINATE;
        if (pageIndex < -1 || pageIndex > std::numeric_limits<int>::max() || values[2] < 0.0 || values[3] < 0.0 || !reader->isAtEnd() ||
            std::abs(values[0]) > limit || std::abs(values[1]) > limit || std::abs(values[0] + values[2]) > limit || std::abs(values[1] + values[3]) > limit)
        {
            return false;
        }
        data->pageIndex = pageIndex;
        data->selectionBox = QRectF(values[0], values[1], values[2], values[3]);
        return true;
    }

    /// The nodes: the count is checked against the length of the record and the limit before the vector is reserved;
    /// the loop runs the count times at most (MAXIMUM_NODES)
    static bool readNodes(PDFAppEditContentClipboardReader* reader, PDFAppEditContentClipboardData* data)
    {
        quint32 count = 0;
        if (!reader->readU32(&count) || count > PDFAppEditContentClipboard::MAXIMUM_NODES || qsizetype(count) * NODE_SIZE != reader->getRemaining())
        {
            return false;
        }

        std::vector<PDFContentNodeReference> nodes;
        nodes.reserve(count);
        std::set<PDFContentNodeId> distinct;
        for (quint32 i = 0; i < count; ++i)
        {
            quint8 kind = 0;
            qint64 pageIndex = 0;
            qint64 objectNumber = 0;
            qint64 generation = 0;
            quint64 nodeId = 0;
            if (!reader->readU8(&kind) || !reader->readI64(&pageIndex) || !reader->readI64(&objectNumber) || !reader->readI64(&generation) || !reader->readU64(&nodeId))
            {
                return false;
            }
            if (kind > quint8(PDFContentContainerKey::Kind::PatternCell) || objectNumber <= 0 || objectNumber > std::numeric_limits<int>::max() ||
                generation < 0 || generation > 65535 || nodeId == 0)
            {
                return false;
            }

            PDFContentNodeReference node;
            node.container.kind = PDFContentContainerKey::Kind(kind);
            node.container.pageIndex = pageIndex;
            node.container.reference = PDFObjectReference(objectNumber, generation);
            node.node = PDFContentNodeId{ nodeId };
            const bool isPage = node.container.kind == PDFContentContainerKey::Kind::Page;
            if ((isPage && (pageIndex < 0 || pageIndex > std::numeric_limits<int>::max())) || (!isPage && pageIndex != -1))
            {
                return false;
            }

            // One container, each node once
            if ((!nodes.empty() && nodes.front().container != node.container) || !distinct.insert(node.node).second)
            {
                return false;
            }
            nodes.push_back(node);
        }

        data->nodes = std::move(nodes);
        return true;
    }

    /// The text: at most MAXIMUM_TEXT_BYTES bytes of valid UTF-8, which normalizePlainText keeps as it is
    static bool readText(PDFAppEditContentClipboardReader* reader, PDFAppEditContentClipboardData* data)
    {
        const qsizetype size = reader->getRemaining();
        if (size > MAXIMUM_TEXT_BYTES)
        {
            return false;
        }

        QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
        const QString text = decoder.decode(QByteArrayView(reader->getCurrent(), size));
        if (decoder.hasError())
        {
            return false;
        }

        bool isTooLong = false;
        if (PDFAppEditContentClipboard::normalizePlainText(text, &isTooLong) != text || isTooLong)
        {
            return false;
        }
        data->plainText = text;
        return true;
    }

    // ---- the actions ----

    static PDFAppEditContentClipboardState* getState(const PDFAppEditContentContext* context)
    {
        return context ? qobject_cast<PDFAppEditContentClipboardState*>(context->getService(QString::fromLatin1(PDFAppEditContentServiceIds::CLIPBOARD))) : nullptr;
    }

    static void showNotice(PDFAppEditContentContext* context, const QString& title, const QString& text)
    {
        PDFAppEditContentNoticeRequest request;
        request.id = QString::fromLatin1(NOTICE_ID);
        request.kind = PDFAppEditContentNoticeRequest::Kind::Event;
        request.severity = PDFAppEditContentNoticeRequest::Severity::Warning;
        request.title = title;
        request.text = text;
        context->showNotice(request);
    }

    /// The path of the indices of a node from the root (its order in the content); the walk up is bounded by the depth
    /// of the tree (PDFContentContainer::MAXIMUM_DEPTH + 2 levels)
    static std::vector<PDFInteger> getOrderPath(const PDFContentContainer& container, PDFContentNodeId nodeId)
    {
        std::vector<PDFInteger> path;
        PDFContentNodeId current = nodeId;
        for (int level = 0; level < PDFContentContainer::MAXIMUM_DEPTH + 2; ++level)
        {
            const PDFContentNodePointer parent = container.getParent(current);
            if (!parent)
            {
                break;
            }
            path.push_back(container.getIndexInParent(current));
            current = parent->getId();
        }
        std::reverse(path.begin(), path.end());
        return path;
    }

    /// An ancestor of the node is in \p nodes (it is copied with that ancestor); bounded as getOrderPath
    static bool hasSelectedAncestor(const PDFContentContainer& container, PDFContentNodeId nodeId, const std::set<PDFContentNodeId>& nodes)
    {
        PDFContentNodeId current = nodeId;
        for (int level = 0; level < PDFContentContainer::MAXIMUM_DEPTH + 2; ++level)
        {
            const PDFContentNodePointer parent = container.getParent(current);
            if (!parent)
            {
                return false;
            }
            current = parent->getId();
            if (nodes.count(current))
            {
                return true;
            }
        }
        return false;
    }

    /// The nodes of a copy: the selected nodes of the edited container, which can be copied (not opaque, no state run),
    /// without a node inside of another selected one, in the order of the content. The loops run over the selection
    /// (at most MAXIMUM_NODES + 1 nodes are looked at: more refuse the copy) times the depth of the tree.
    static bool getCopiedNodes(const PDFAppEditContentContext* context, const std::vector<PDFContentNodeReference>& selection,
                               std::vector<PDFContentNodeReference>* nodes, QString* errorText)
    {
        const PDFContentContainerPointer container = context->getContainer();
        if (!container || selection.empty())
        {
            *errorText = PDFAppEditContentClipboard::tr("Select the objects to copy first.");
            return false;
        }
        if (selection.size() > PDFAppEditContentClipboard::MAXIMUM_NODES)
        {
            *errorText = PDFAppEditContentClipboard::tr("Too many objects are selected to copy them at once. Select fewer objects.");
            return false;
        }

        std::set<PDFContentNodeId> selected;
        for (const PDFContentNodeReference& node : selection)
        {
            if (node.container == container->getKey())
            {
                selected.insert(node.node);
            }
        }

        std::vector<std::pair<std::vector<PDFInteger>, PDFContentNodeReference>> ordered;
        for (const PDFContentNodeReference& node : selection)
        {
            const PDFContentNodePointer item = node.container == container->getKey() ? container->getNode(node.node) : PDFContentNodePointer();
            if (!item || item->getKind() == PDFContentNodeKind::Root || item->getKind() == PDFContentNodeKind::Opaque ||
                item->getKind() == PDFContentNodeKind::StateRun || hasSelectedAncestor(*container, node.node, selected))
            {
                continue;
            }
            ordered.emplace_back(getOrderPath(*container, node.node), node);
        }
        std::sort(ordered.begin(), ordered.end());

        nodes->clear();
        for (const auto& item : ordered)
        {
            nodes->push_back(item.second);
        }
        if (nodes->empty())
        {
            *errorText = PDFAppEditContentClipboard::tr("The selected content cannot be copied: unknown content is kept as it is.");
            return false;
        }
        return true;
    }

    /// The text of the text objects of the copied nodes in the order of the content, one line feed between two
    /// objects; cut at PDFContentTextModel::MAXIMUM_TEXT_LENGTH. The walk visits each node of the subtrees once (a
    /// tree), iteratively, not deeper than PDFContentContainer::MAXIMUM_DEPTH + 2 levels.
    static QString getText(const PDFAppEditContentContext* context, const std::vector<PDFContentNodeReference>& nodes)
    {
        const PDFContentContainerPointer container = context->getContainer();
        if (!container)
        {
            return QString();
        }

        QStringList texts;
        qsizetype length = 0;
        for (const PDFContentNodeReference& node : nodes)
        {
            std::vector<std::pair<PDFContentNodePointer, int>> stack;
            if (PDFContentNodePointer item = container->getNode(node.node))
            {
                stack.emplace_back(std::move(item), 0);
            }
            while (!stack.empty() && length <= PDFContentTextModel::MAXIMUM_TEXT_LENGTH)
            {
                const PDFContentNodePointer item = stack.back().first;
                const int depth = stack.back().second;
                stack.pop_back();

                if (item->getKind() == PDFContentNodeKind::TextObject)
                {
                    const QString text = PDFContentTextCommands::getModel(context->getSession(), PDFContentNodeReference{ node.container, item->getId() }).getText();
                    if (!text.isEmpty())
                    {
                        texts << text;
                        length += text.size() + 1;
                    }
                    continue;
                }

                if (depth < PDFContentContainer::MAXIMUM_DEPTH + 2)
                {
                    const std::vector<PDFContentNodePointer>& children = item->getChildren();
                    for (auto it = children.rbegin(); it != children.rend(); ++it)
                    {
                        stack.emplace_back(*it, depth + 1);
                    }
                }
            }
        }

        QString text = texts.join(QLatin1Char('\n'));
        if (text.size() > PDFContentTextModel::MAXIMUM_TEXT_LENGTH)
        {
            qsizetype size = PDFContentTextModel::MAXIMUM_TEXT_LENGTH;
            if (text.at(size - 1).isHighSurrogate())
            {
                --size;
            }
            text.truncate(size);
        }

        bool isTooLong = false;
        return PDFAppEditContentClipboard::normalizePlainText(text, &isTooLong);
    }

    /// The matrix of a move in the default space of the page as a move in the default space of the edited container
    static QTransform toContainerMatrix(const PDFAppEditContentContext* context, const QTransform& pageMatrix)
    {
        const std::optional<QTransform> toPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), context->getContainerKey(), context->getIsolationPath());
        if (!toPage || !toPage->isInvertible())
        {
            return pageMatrix;
        }
        return *toPage * pageMatrix * toPage->inverted();
    }

    /// A point of the default space of the page in the default space of the edited container
    static QPointF toContainerPoint(const PDFAppEditContentContext* context, const QPointF& pagePoint)
    {
        const std::optional<QTransform> toPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), context->getContainerKey(), context->getIsolationPath());
        if (!toPage || !toPage->isInvertible())
        {
            return pagePoint;
        }
        return toPage->inverted().map(pagePoint);
    }

    /// The point, to which Paste moves the content: the center of the visible part of the page, else the center of the page
    static QPointF getPasteCenter(const PDFAppEditContentContext* context)
    {
        if (const PDFAppEditContentView* view = context->getView())
        {
            return view->getVisibleCenter();
        }
        const PDFContentContainerPointer page = context->getSession()->getContainer(context->getPageKey());
        return page ? page->getBoundingBox().center() : QPointF();
    }

    /// A new text of \p text at the page point (the first base line starts there)
    static PDFContentCommandPointer createText(const PDFAppEditContentContext* context, const QString& text, const QPointF& pagePoint)
    {
        PDFContentNewTextOptions options;
        options.fontSize = TEXT_FONT_SIZE;
        return PDFContentTextCommands::createAddText(context->getEditedRoot(), -1, toContainerPoint(context, pagePoint), text, options);
    }

    /// The nodes of the data can be copied by this session: the clipboard is of this instance and of this session, and
    /// every node still exists in a loaded container (at most MAXIMUM_NODES lookups)
    static bool isFromThisSession(const PDFAppEditContentContext* context, const PDFAppEditContentClipboardData& data)
    {
        const PDFAppEditContentClipboardState* state = getState(context);
        if (!state || data.nodes.empty() || data.instanceId != PDFAppEditContentClipboard::getInstanceId() || data.sessionId != state->getSessionId())
        {
            return false;
        }

        const PDFContentContainerPointer container = context->getSession()->getContainer(data.nodes.front().container);
        if (!container)
        {
            return false;
        }
        for (const PDFContentNodeReference& node : data.nodes)
        {
            if (!container->getNode(node.node))
            {
                return false;
            }
        }
        return true;
    }

    /// R11-2: the copy is the extraction of bit 5 of ISO 32000-2, Table 22 (a document may allow Modify, bit 4, and
    /// forbid it): the shared check of the application - a forbidden copy offers the owner password dialog (no bypass,
    /// no silent refusal), as PDFAppDocumentView::copySelectedText. Without the document of the application (a context
    /// alone, the tests of the context) the permissions of the edited document decide, without a dialog. Foreign code
    /// (the dialog): the caller guards the context.
    static bool isCopyAllowed(PDFAppEditContentContext* context)
    {
        const PDFAppPermissionRequest request = PDFAppPermissionRequest::create(PDFAppPermissionAction::CopyContent);
        PDFDocumentToolGUI* gui = context->getGUI();
        if (PDFAppDocument* document = gui ? gui->getDocument() : nullptr)
        {
            QWidget* parent = context->getView() ? static_cast<QWidget*>(context->getView()) : context->getDialogParent();
            return PDFAppDocumentPermissions::request(document, request, parent);
        }
        return PDFAppDocumentPermissions::isAllowed(context->getSession()->getDocument(), request);
    }

    /// Copies the selection to the clipboard (Copy, Cut); \returns the nodes copied (empty, when nothing was copied: a
    /// notice says why, or the owner password is asked). \p isCut: a refused fragment copies nothing (the nodes are
    /// deleted afterwards, they cannot be pasted from this session then).
    static std::vector<PDFContentNodeReference> copy(PDFAppEditContentContext* context, const std::vector<PDFContentNodeReference>& selection, bool isCut)
    {
        std::vector<PDFContentNodeReference> nodes;
        QString errorText;
        if (!getCopiedNodes(context, selection, &nodes, &errorText))
        {
            showNotice(context, PDFAppEditContentClipboard::tr("Nothing was copied"), errorText);
            return { };
        }

        // R11-2: nothing is written to the clipboard without the permission
        QPointer<PDFAppEditContentContext> guard(context);
        const bool isAllowed = isCopyAllowed(context);
        if (!guard || !isAllowed || PDFDeferredDeletion::isRetired(context))
        {
            return { };
        }

        PDFAppEditContentClipboardData data;
        data.instanceId = PDFAppEditContentClipboard::getInstanceId();
        if (const PDFAppEditContentClipboardState* state = getState(context))
        {
            data.sessionId = state->getSessionId();
        }
        data.pageIndex = context->getPageIndex();
        for (const PDFContentNodeReference& node : nodes)
        {
            data.selectionBox |= PDFAppEditContentGeometryHelper::getPageBoundingBox(context, node);
        }
        data.nodes = nodes;
        data.plainText = getText(context, nodes);

        // The content itself (FX5, zadani_gui.md 4.22: the whole data at the copy), so the paste works after Cut, in
        // another document, after the tool was closed and in another instance. R11-3: in the default space of the page
        // as the box is (the matrix of the entered form). R11-11: the bytes are written once.
        const QTransform containerToPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), nodes.front().container, context->getIsolationPath()).value_or(QTransform());
        const std::optional<PDFContentFragment> fragment = PDFContentFragment::create(context->getSession(), nodes, data.selectionBox, containerToPage, &data.content, &errorText);
        if (!fragment && isCut)
        {
            // R11-3: a Cut, whose content cannot be carried, deletes nothing
            showNotice(context, PDFAppEditContentClipboard::tr("Nothing was copied"), errorText);
            return { };
        }

        // A Copy, whose content cannot be carried, keeps the nodes: a paste in this session copies them (R11-3)
        const QByteArray bytes = PDFAppEditContentClipboard::writeData(data);
        if (bytes.size() > PDFAppEditContentClipboard::MAXIMUM_DATA_SIZE)
        {
            showNotice(context, PDFAppEditContentClipboard::tr("Nothing was copied"), PDFAppEditContentClipboard::tr("The selected objects are too large to copy them at once. Select fewer objects."));
            return { };
        }

        // The clipboard owns the data; everything is in them now (no delayed rendering) - fillMimeData of the same bytes
        QMimeData* mimeData = new QMimeData();
        mimeData->setData(QString::fromLatin1(PDFAppEditContentClipboard::MIME_TYPE), bytes);
        if (!data.plainText.isEmpty())
        {
            mimeData->setText(data.plainText);
        }
        QGuiApplication::clipboard()->setMimeData(mimeData);
        return nodes;
    }

    /// Paste and Paste in Place: the clipboard is read here (never in a state query) as hostile input
    static void paste(PDFAppEditContentContext* context, bool isInPlace)
    {
        const QMimeData* mimeData = QGuiApplication::clipboard()->mimeData();
        QString errorText;
        const std::optional<PDFAppEditContentClipboardData> data = PDFAppEditContentClipboard::readMimeData(mimeData, &errorText);
        if (!data && !errorText.isEmpty())
        {
            showNotice(context, PDFAppEditContentClipboard::tr("Nothing was pasted"), errorText + QLatin1Char(' ') + PDFAppEditContentClipboard::tr("Copy the content again."));
            return;
        }

        // The copied content itself (FX5): one path for this session, after Cut, another document, a closed tool and
        // another instance - the fragment is hostile input (PDFContentFragment::read; the command checks it again)
        bool isNewerVersion = false;
        if (data && !data->content.isEmpty())
        {
            const std::optional<PDFContentFragment> fragment = PDFContentFragment::read(data->content, &errorText, &isNewerVersion);
            if (!fragment && !isNewerVersion)
            {
                showNotice(context, PDFAppEditContentClipboard::tr("Nothing was pasted"), errorText + QLatin1Char(' ') + PDFAppEditContentClipboard::tr("Copy the content again."));
                return;
            }

            if (fragment)
            {
                // R11-3: the content of the fragment is in the default space of the page - moved there, then into the
                // default space of the edited container
                const QRectF box = data->selectionBox.isValid() ? data->selectionBox : fragment->getData().box;
                QTransform pageMatrix;
                if (!isInPlace && box.isValid())
                {
                    const QPointF offset = getPasteCenter(context) - box.center();
                    pageMatrix.translate(offset.x(), offset.y());
                }
                context->execute(PDFContentCommandFactory::createPaste(*fragment, context->getEditedRoot(), -1, fromPageMatrix(context, pageMatrix)));
                return;
            }
            // R11-17: a fragment of a newer version is no damage - the nodes of this session or the text beside it
        }

        // Nodes without the content (the first version of the format): a copy of the nodes of this session (R-2, R-4, R-5;
        // new content without tags, the layer kept)
        if (data && isFromThisSession(context, *data))
        {
            QTransform pageMatrix;
            if (!isInPlace && data->selectionBox.isValid())
            {
                const QPointF offset = getPasteCenter(context) - data->selectionBox.center();
                pageMatrix.translate(offset.x(), offset.y());
            }
            context->execute(PDFContentCommandFactory::createCopy(data->nodes, context->getEditedRoot(), -1, toContainerMatrix(context, pageMatrix)));
            return;
        }

        // A text: of the own content, which cannot be copied here, or a plain text of another application
        QString text;
        if (data)
        {
            text = data->plainText;
        }
        else
        {
            const std::optional<QString> plainText = PDFAppEditContentClipboard::readPlainText(mimeData, &errorText);
            if (!plainText)
            {
                showNotice(context, PDFAppEditContentClipboard::tr("Nothing was pasted"),
                           errorText.isEmpty() ? PDFAppEditContentClipboard::tr("The clipboard holds no text and no objects, which can be pasted here.") : errorText);
                return;
            }
            text = *plainText;
        }

        if (text.isEmpty())
        {
            showNotice(context, PDFAppEditContentClipboard::tr("Nothing was pasted"),
                       isNewerVersion ? errorText + QLatin1Char(' ') + PDFAppEditContentClipboard::tr("Copy the content again in this version.")
                                      : PDFAppEditContentClipboard::tr("The clipboard holds no text and no objects, which can be pasted here."));
            return;
        }

        QPointF origin = getPasteCenter(context);
        if (isInPlace && data && data->selectionBox.isValid())
        {
            // The first base line one font size below the top of the copied box (the default space has y up)
            origin = QPointF(data->selectionBox.left(), data->selectionBox.bottom() - TEXT_FONT_SIZE);
        }
        if (isNewerVersion)
        {
            // R11-17: the objects of a newer version are not pasted, their text is
            showNotice(context, PDFAppEditContentClipboard::tr("Only the text was pasted"), errorText + QLatin1Char(' ') + PDFAppEditContentClipboard::tr("Its text was pasted as a new text."));
        }
        context->execute(createText(context, text, origin));
    }

    /// A move in the default space of the page applied to content of the default space of the page (a fragment),
    /// placed into the edited container: the move, then the page into the default space of the container (R11-3)
    static QTransform fromPageMatrix(const PDFAppEditContentContext* context, const QTransform& pageMatrix)
    {
        const std::optional<QTransform> toPage = PDFAppEditContentGeometryHelper::getContainerToPageMatrix(*context->getSession(), context->getContainerKey(), context->getIsolationPath());
        if (!toPage || !toPage->isInvertible())
        {
            return pageMatrix;
        }
        return pageMatrix * toPage->inverted();
    }
};

// ---------------------------------------------------------------- the entries of this file (registerParts)

/// Cut, Copy, Paste, Paste in Place of the context menu (edit-content-v2-objects-context-menu) and of the commands of the
/// application edit.cut, edit.copy, edit.paste, edit.pasteInPlace (zadani_gui.md 4.20, way 2; 4.22)
class PDFAppEditContentClipboardActionEntry : public PDFAppEditContentActionEntry
{
public:
    enum class Kind
    {
        Cut,
        Copy,
        Paste,
        PasteInPlace
    };

    explicit PDFAppEditContentClipboardActionEntry(Kind kind) : m_kind(kind) { }

    virtual QString getId() const override
    {
        switch (m_kind)
        {
            case Kind::Cut:
                return QString::fromLatin1(PDFAppEditContentActionIds::CUT);
            case Kind::Copy:
                return QString::fromLatin1(PDFAppEditContentActionIds::COPY);
            case Kind::Paste:
                return QString::fromLatin1(PDFAppEditContentActionIds::PASTE);
            case Kind::PasteInPlace:
                return QString::fromLatin1(PDFAppEditContentActionIds::PASTE_IN_PLACE);
        }
        return QString();
    }

    virtual QString getTitle(const PDFAppEditContentContext* context) const override
    {
        Q_UNUSED(context);
        switch (m_kind)
        {
            case Kind::Cut:
                return PDFAppEditContentClipboard::tr("Cut");
            case Kind::Copy:
                return PDFAppEditContentClipboard::tr("Copy");
            case Kind::Paste:
                return PDFAppEditContentClipboard::tr("Paste");
            case Kind::PasteInPlace:
                return PDFAppEditContentClipboard::tr("Paste in Place");
        }
        return QString();
    }

    virtual QString getIconName() const override
    {
        switch (m_kind)
        {
            case Kind::Cut:
                return QStringLiteral("scissors");
            case Kind::Copy:
                return QStringLiteral("copy");
            case Kind::Paste:
                return QStringLiteral("clipboard");
            case Kind::PasteInPlace:
                return QStringLiteral("paste-in-place");
        }
        return QString();
    }

    virtual std::vector<Placement> getPlacements() const override
    {
        Placement placement;
        placement.menuId = QString::fromLatin1(PDFAppEditContentMenuIds::CONTEXT);
        placement.group = PDFAppEditContentMenuIds::GROUP_CLIPBOARD;
        placement.order = 100 * (int(m_kind) + 1);
        return { placement };
    }

    virtual QStringList getApplicationCommandIds() const override
    {
        switch (m_kind)
        {
            case Kind::Cut:
                return { PDFAppCommands::cut() };
            case Kind::Copy:
                return { PDFAppCommands::copy() };
            case Kind::Paste:
                return { PDFAppCommands::paste() };
            case Kind::PasteInPlace:
                return { PDFAppCommands::pasteInPlace() };
        }
        return { };
    }

    /// Cheap (asked for every command of the application at a change of the shell): the selection and the cached state
    /// of the clipboard, never the clipboard itself
    virtual bool isEnabled(const PDFAppEditContentContext* context) const override
    {
        if (!context)
        {
            return false;
        }
        switch (m_kind)
        {
            case Kind::Copy:
                // Copying changes nothing: also in Preview and on a read-only page, not during a run
                return !context->isRunning() && context->getContainer() && !context->getSelection()->isEmpty();
            case Kind::Cut:
                return context->isEditingAllowed() && !context->getSelection()->isEmpty();
            case Kind::Paste:
            case Kind::PasteInPlace:
            {
                const PDFAppEditContentClipboardState* state = PDFAppEditContentClipboardHelper::getState(context);
                return context->isEditingAllowed() && state && state->canPaste();
            }
        }
        return false;
    }

    virtual void trigger(PDFAppEditContentContext* context) const override
    {
        using H = PDFAppEditContentClipboardHelper;
        switch (m_kind)
        {
            case Kind::Copy:
                H::copy(context, context->getSelection()->getNodes(), false);
                break;

            case Kind::Cut:
            {
                // What Cut removes is what the lock lets the user change (R7-4); the delete is the one of the action
                // Delete (its owner decides which nodes), queued behind the copy
                // The clipboard tells its change at once (the state service refreshes the commands of the window): the
                // context is asked again after it
                QPointer<PDFAppEditContentContext> guard(context);
                const std::vector<PDFContentNodeReference> nodes = H::copy(context, context->getChangeableSelection(), true);
                if (!nodes.empty() && guard && !PDFDeferredDeletion::isRetired(guard.data()))
                {
                    context->triggerAction(QString::fromLatin1(PDFAppEditContentActionIds::DELETE_SELECTION));
                }
                break;
            }

            case Kind::Paste:
                H::paste(context, false);
                break;

            case Kind::PasteInPlace:
                H::paste(context, true);
                break;
        }
    }

private:
    Kind m_kind;
};

/// A plain text dropped onto the canvas from outside (zadani_gui.md 4.16, 4.22): a new text at the point
class PDFAppEditContentClipboardDropEntry : public PDFAppEditContentDropEntry
{
public:
    static constexpr const char* ID = "plain-text";

    virtual QString getId() const override { return QString::fromLatin1(ID); }

    /// A text without files and images (those are the drop of the image, stage E3); no access to the data
    virtual bool canDrop(const QMimeData* mimeData) const override
    {
        return mimeData && mimeData->hasText() && !mimeData->hasUrls() && !mimeData->hasImage();
    }

    virtual bool drop(PDFAppEditContentContext* context, const QMimeData* mimeData, const QPointF& pagePoint) const override
    {
        if (!context || !context->isEditingAllowed() || !canDrop(mimeData))
        {
            return false;
        }

        QString errorText;
        const std::optional<QString> text = PDFAppEditContentClipboard::readPlainText(mimeData, &errorText);
        if (!text)
        {
            PDFAppEditContentClipboardHelper::showNotice(context, PDFAppEditContentClipboard::tr("Nothing was dropped"), errorText);
            return true;
        }

        // Inside of the drop event: the command goes from the event loop
        context->requestExecute(PDFAppEditContentClipboardHelper::createText(context, *text, pagePoint));
        return true;
    }
};

/// The state of the clipboard (PDFAppEditContentServiceIds::CLIPBOARD)
class PDFAppEditContentClipboardServiceEntry : public PDFAppEditContentServiceEntry
{
public:
    virtual QString getId() const override { return QString::fromLatin1(PDFAppEditContentServiceIds::CLIPBOARD); }

    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const override
    {
        return new PDFAppEditContentClipboardState(context, parent);
    }
};

// ---------------------------------------------------------------- PDFAppEditContentClipboard

void PDFAppEditContentClipboard::registerParts(PDFAppEditContentRegistry* registry)
{
    using Entry = PDFAppEditContentClipboardActionEntry;
    registry->addService(std::make_unique<PDFAppEditContentClipboardServiceEntry>());
    registry->addAction(std::make_unique<Entry>(Entry::Kind::Cut));
    registry->addAction(std::make_unique<Entry>(Entry::Kind::Copy));
    registry->addAction(std::make_unique<Entry>(Entry::Kind::Paste));
    registry->addAction(std::make_unique<Entry>(Entry::Kind::PasteInPlace));
    registry->addDrop(std::make_unique<PDFAppEditContentClipboardDropEntry>());
}

QByteArray PDFAppEditContentClipboard::writeData(const PDFAppEditContentClipboardData& data)
{
    using H = PDFAppEditContentClipboardHelper;

    PDFAppEditContentClipboardWriter identity;
    identity.appendBytes(data.instanceId);
    identity.appendBytes(data.sessionId);

    PDFAppEditContentClipboardWriter page;
    page.appendI64(data.pageIndex);
    page.appendDouble(data.selectionBox.left());
    page.appendDouble(data.selectionBox.top());
    page.appendDouble(data.selectionBox.width());
    page.appendDouble(data.selectionBox.height());

    PDFAppEditContentClipboardWriter nodes;
    nodes.appendU32(quint32(data.nodes.size()));
    for (const PDFContentNodeReference& node : data.nodes)
    {
        nodes.appendU8(quint8(node.container.kind));
        nodes.appendI64(node.container.pageIndex);
        nodes.appendI64(node.container.reference.objectNumber);
        nodes.appendI64(node.container.reference.generation);
        nodes.appendU64(node.node.value);
    }

    QByteArray result = QByteArray(H::MAGIC, H::MAGIC_SIZE);
    PDFAppEditContentClipboardWriter body;
    body.appendU32(FORMAT_VERSION);
    body.appendU32(data.content.isEmpty() ? 4 : 5);
    body.appendRecord(H::TAG_IDENTITY, identity.getData());
    body.appendRecord(H::TAG_PAGE, page.getData());
    body.appendRecord(H::TAG_NODES, nodes.getData());
    body.appendRecord(H::TAG_TEXT, data.plainText.toUtf8());
    if (!data.content.isEmpty())
    {
        // The self-contained content (FX5); a reader of the version 1 skips it
        body.appendRecord(H::TAG_CONTENT, data.content);
    }
    result.append(body.getData());
    return result;
}

std::optional<PDFAppEditContentClipboardData> PDFAppEditContentClipboard::readData(const QByteArray& bytes, QString* errorText)
{
    using H = PDFAppEditContentClipboardHelper;

    if (bytes.size() > MAXIMUM_DATA_SIZE)
    {
        return H::refuse(errorText, tr("The content on the clipboard is larger than the tool reads."));
    }
    if (bytes.size() < H::MAGIC_SIZE || std::memcmp(bytes.constData(), H::MAGIC, H::MAGIC_SIZE) != 0)
    {
        return H::refuse(errorText, H::getDamagedText());
    }

    PDFAppEditContentClipboardReader reader(bytes.constData() + H::MAGIC_SIZE, bytes.size() - H::MAGIC_SIZE);
    quint32 version = 0;
    quint32 recordCount = 0;
    if (!reader.readU32(&version) || version == 0 || version > FORMAT_VERSION || !reader.readU32(&recordCount) || recordCount > MAXIMUM_RECORDS)
    {
        return H::refuse(errorText, H::getDamagedText());
    }

    // At most MAXIMUM_RECORDS records, each checked against the bytes left before it is read
    PDFAppEditContentClipboardData data;
    std::set<quint32> tags;
    for (quint32 i = 0; i < recordCount; ++i)
    {
        quint32 tag = 0;
        quint64 length = 0;
        PDFAppEditContentClipboardReader part(nullptr, 0);
        if (!reader.readU32(&tag) || !reader.readU64(&length) || !reader.readPart(length, &part))
        {
            return H::refuse(errorText, H::getDamagedText());
        }

        bool isValid = true;
        switch (tag)
        {
            case H::TAG_IDENTITY:
                isValid = H::readIdentity(&part, &data);
                break;
            case H::TAG_PAGE:
                isValid = H::readPage(&part, &data);
                break;
            case H::TAG_NODES:
                isValid = H::readNodes(&part, &data);
                break;
            case H::TAG_TEXT:
                isValid = H::readText(&part, &data);
                break;
            case H::TAG_CONTENT:
                // The bytes as they are (bounded by MAXIMUM_DATA_SIZE above); PDFContentFragment::read checks them at the
                // paste, so the typing of a text, which takes the text only, never parses them
                data.content = QByteArray(part.getCurrent(), part.getRemaining());
                break;
            default:
                // A record of a later version (skipped)
                continue;
        }
        if (!isValid || !tags.insert(tag).second)
        {
            return H::refuse(errorText, H::getDamagedText());
        }
    }

    if (!reader.isAtEnd())
    {
        return H::refuse(errorText, H::getDamagedText());
    }

    if (errorText)
    {
        errorText->clear();
    }
    return data;
}

QString PDFAppEditContentClipboard::normalizePlainText(const QString& text, bool* isTooLong)
{
    if (isTooLong)
    {
        *isTooLong = false;
    }

    QString result;
    result.reserve(std::min(text.size(), qsizetype(PDFContentTextModel::MAXIMUM_TEXT_LENGTH)));

    // One pass over the code units of the text (its length bounds the work)
    const qsizetype size = text.size();
    for (qsizetype i = 0; i < size; ++i)
    {
        const QChar character = text.at(i);
        char32_t codePoint = character.unicode();
        qsizetype unitCount = 1;
        if (character.isHighSurrogate() && i + 1 < size && text.at(i + 1).isLowSurrogate())
        {
            codePoint = QChar::surrogateToUcs4(character, text.at(i + 1));
            unitCount = 2;
        }
        else if (character.isSurrogate())
        {
            // An unpaired surrogate is left out
            continue;
        }

        if (codePoint == U'\r')
        {
            if (i + 1 < size && text.at(i + 1) == QLatin1Char('\n'))
            {
                ++i;
            }
            result.append(QLatin1Char('\n'));
        }
        else if (codePoint == U'\n' || codePoint == 0x2028 || codePoint == 0x2029)
        {
            result.append(QLatin1Char('\n'));
        }
        else if (codePoint == U'\t')
        {
            result.append(QLatin1Char(' '));
        }
        else if (!PDFContentTextModel::isRefusedCharacter(codePoint))
        {
            result.append(text.mid(i, unitCount));
        }
        i += unitCount - 1;

        if (result.size() > PDFContentTextModel::MAXIMUM_TEXT_LENGTH)
        {
            if (isTooLong)
            {
                *isTooLong = true;
            }
            return QString();
        }
    }
    return result;
}

void PDFAppEditContentClipboard::fillMimeData(QMimeData* mimeData, const PDFAppEditContentClipboardData& data)
{
    mimeData->setData(QString::fromLatin1(MIME_TYPE), writeData(data));
    if (!data.plainText.isEmpty())
    {
        mimeData->setText(data.plainText);
    }
}

std::optional<PDFAppEditContentClipboardData> PDFAppEditContentClipboard::readMimeData(const QMimeData* mimeData, QString* errorText)
{
    if (errorText)
    {
        errorText->clear();
    }
    const QString mimeType = QString::fromLatin1(MIME_TYPE);
    if (!mimeData || !mimeData->hasFormat(mimeType))
    {
        return std::nullopt;
    }

    // Qt gives the data of the format as a whole (the platform clipboard is read by it); the size is checked before any
    // parsing (readData)
    return readData(mimeData->data(mimeType), errorText);
}

std::optional<QString> PDFAppEditContentClipboard::readPlainText(const QMimeData* mimeData, QString* errorText)
{
    if (errorText)
    {
        errorText->clear();
    }
    if (!mimeData || !mimeData->hasText())
    {
        return std::nullopt;
    }

    // A text far beyond the limit is refused before it is walked (each kept character is at least one code unit, a CR LF
    // two: a text of more than twice the limit cannot become short enough)
    const QString text = mimeData->text();
    bool isTooLong = text.size() > 2 * PDFContentTextModel::MAXIMUM_TEXT_LENGTH;
    const QString normalized = isTooLong ? QString() : normalizePlainText(text, &isTooLong);
    if (isTooLong)
    {
        if (errorText)
        {
            *errorText = tr("The text on the clipboard is too long to paste it at once. Copy a shorter part of it.");
        }
        return std::nullopt;
    }
    if (normalized.trimmed().isEmpty())
    {
        if (errorText)
        {
            *errorText = tr("The text on the clipboard has no characters, which can be written into the page.");
        }
        return std::nullopt;
    }
    return normalized;
}

QByteArray PDFAppEditContentClipboard::getInstanceId()
{
    // Initialized once, thread-safe (a function-local static)
    static const QByteArray instanceId = createIdentifier();
    return instanceId;
}

QByteArray PDFAppEditContentClipboard::createIdentifier()
{
    QByteArray identifier(INSTANCE_ID_SIZE, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(identifier.data()), INSTANCE_ID_SIZE / qsizetype(sizeof(quint32)));
    return identifier;
}

// ---------------------------------------------------------------- PDFAppEditContentClipboardState

PDFAppEditContentClipboardState::PDFAppEditContentClipboardState(PDFAppEditContentContext* context, QObject* parent) :
    BaseClass(parent),
    m_context(context),
    m_sessionId(PDFAppEditContentClipboard::createIdentifier())
{
    // The clipboard of the application and the context are foreign senders (the service is a child of the context, but
    // the context is not of its subtree)
    PDFDeferredDeletion::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &PDFAppEditContentClipboardState::onClipboardChanged);
    if (context)
    {
        PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::sessionReplaced, this, &PDFAppEditContentClipboardState::onSessionReplaced);
    }

    const QMimeData* mimeData = QGuiApplication::clipboard()->mimeData();
    m_hasOwnFormat = mimeData && mimeData->hasFormat(QString::fromLatin1(PDFAppEditContentClipboard::MIME_TYPE));
    m_hasText = mimeData && mimeData->hasText();
}

PDFAppEditContentClipboardState::~PDFAppEditContentClipboardState() = default;

void PDFAppEditContentClipboardState::refresh()
{
    // The formats only (QMimeData::formats asks the platform for the list, not for the data)
    const QMimeData* mimeData = QGuiApplication::clipboard()->mimeData();
    const bool hasOwnFormat = mimeData && mimeData->hasFormat(QString::fromLatin1(PDFAppEditContentClipboard::MIME_TYPE));
    const bool hasText = mimeData && mimeData->hasText();
    if (hasOwnFormat == m_hasOwnFormat && hasText == m_hasText)
    {
        return;
    }

    m_hasOwnFormat = hasOwnFormat;
    m_hasText = hasText;
    Q_EMIT changed();
}

void PDFAppEditContentClipboardState::onClipboardChanged()
{
    QPointer<PDFAppEditContentClipboardState> guard(this);
    refresh();

    // The state of Paste of the window follows (the last call: slots of the tab run)
    if (guard && m_context && !PDFDeferredDeletion::isRetired(m_context.data()))
    {
        if (PDFDocumentToolGUI* gui = m_context->getGUI())
        {
            gui->updateDocumentCommands();
        }
    }
}

void PDFAppEditContentClipboardState::onSessionReplaced()
{
    // The nodes of the old session do not exist in the new one: its copies are foreign content now
    m_sessionId = PDFAppEditContentClipboard::createIdentifier();
}

}   // namespace pdf

#include "moc_pdfappeditcontentclipboard.cpp"
