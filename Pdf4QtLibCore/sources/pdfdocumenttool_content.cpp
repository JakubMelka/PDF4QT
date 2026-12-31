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

// Edit Content, stage E0, package P05 (document writer, tool, JSON): the tool edit.content of the
// core. The tool is not registered in stage E0: only a direct call runs it.
//
// A run of the mode apply works with a snapshot: the one of the panels (the parameter session),
// or the one of a session of its own, which lives only inside of the run, loads the pages named
// by the revisions of the script in this thread and replays the operations. The snapshot is
// written by PDFContentDocumentWriter - the tool never reads a session, when it writes.

#include "pdfdocumenttool_content.h"

#include "pdfcatalog.h"
#include "pdfcontentcommands.h"
#include "pdfcontentcommands_groups.h"
#include "pdfcontentcommands_layers.h"
#include "pdfcontentcommands_structure.h"
#include "pdfcontentcommands_text.h"
#include "pdfcontentdocumentwriter.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentjson.h"
#include "pdfcontentlayers.h"
#include "pdfcontentmcp.h"
#include "pdfcontentnode.h"
#include "pdfcontentstructuretypes.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentpageoperations.h"
#include "pdfencoding.h"
#include "pdfexception.h"
#include "pdfform.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfpage.h"
#include "pdfprogress.h"
#include "pdfresourcewalk.h"

#include <algorithm>
#include <limits>

#include <QFileInfo>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonObject>

#include <map>
#include <set>
#include <utility>

namespace pdf
{

/// Helpers of Edit Content.
///
/// Threads and ownership: static functions only; a session of a run is a local object of the
/// function, which created it, and of its thread.
class PDFDocumentToolContentHelper
{
public:
    PDFDocumentToolContentHelper() = delete;

    using Tool = PDFDocumentToolContent;

    /// Most containers of forms loaded for one page of a run (the forms of a page and the forms
    /// they use, each once): the forms above it are not loaded - they are listed without their
    /// objects and an operation cannot name an object inside of them
    static constexpr int MAXIMUM_FORM_COUNT = 1000;

    static bool isList(const QVariantMap& parameters)
    {
        return parameters.value(QString::fromLatin1(Tool::PARAMETER_MODE)).toString() == QLatin1String(Tool::MODE_LIST);
    }

    /// The snapshot of the parameter session, nullptr = none
    static PDFContentEditSnapshotPointer getSnapshot(const QVariantMap& parameters)
    {
        const QVariant value = parameters.value(QString::fromLatin1(Tool::PARAMETER_SESSION));
        return value.canConvert<PDFContentEditSnapshotPointer>() ? value.value<PDFContentEditSnapshotPointer>() : PDFContentEditSnapshotPointer();
    }

    static QString getOperations(const QVariantMap& parameters)
    {
        return parameters.value(QString::fromLatin1(Tool::PARAMETER_OPERATIONS)).toString();
    }

    /// The section of the mode list (stage E6); SECTION_PAGES by default
    static QString getSection(const QVariantMap& parameters)
    {
        return parameters.value(QString::fromLatin1(Tool::PARAMETER_SECTION), QString::fromLatin1(Tool::SECTION_PAGES)).toString();
    }

    /// The mode apply has exactly one of the snapshot and the operations (KE.8); the reason otherwise
    static QString checkSource(bool hasSnapshot, bool hasOperations)
    {
        if (hasSnapshot && hasOperations)
        {
            return Tool::tr("Give either the operations or the changes of the editor, not both.");
        }
        if (!hasSnapshot && !hasOperations)
        {
            return Tool::tr("Give the operations.");
        }
        return QString();
    }

    /// The pages of the mode list: at most PDFContentJson::MAXIMUM_LIST_PAGE_COUNT of them
    static std::optional<std::vector<PDFInteger>> getListPages(const PDFDocument* document, const QVariantMap& parameters, QString* errorText)
    {
        const QVariant value = parameters.value(QString::fromLatin1(Tool::PARAMETER_PAGES));
        const std::optional<PDFDocumentToolPageSelection> selection = PDFDocumentToolPageSelection::fromVariant(value.isValid() ? value : PDFDocumentToolPageSelection().toVariant(), errorText);
        if (!selection)
        {
            return std::nullopt;
        }

        std::vector<PDFInteger> pages = selection->getPageIndices(document, errorText);
        if (pages.empty())
        {
            return std::nullopt;
        }

        if (pages.size() > size_t(PDFContentJson::MAXIMUM_LIST_PAGE_COUNT))
        {
            *errorText = Tool::tr("One call lists at most %1 pages; give the pages to list.").arg(PDFContentJson::MAXIMUM_LIST_PAGE_COUNT);
            return std::nullopt;
        }

        return pages;
    }

    /// The pages left out of the writing (the parameter skipPages); no value with the reason
    static std::optional<std::set<PDFInteger>> getSkippedPages(const PDFDocument* document, const QVariantMap& parameters, QString* errorText)
    {
        const QVariant value = parameters.value(QString::fromLatin1(Tool::PARAMETER_SKIP_PAGES));
        if (!value.isValid())
        {
            return std::set<PDFInteger>();
        }

        const std::optional<PDFDocumentToolPageSelection> selection = PDFDocumentToolPageSelection::fromVariant(value, errorText);
        if (!selection)
        {
            return std::nullopt;
        }

        if (selection->isNone)
        {
            return std::set<PDFInteger>();
        }

        const std::vector<PDFInteger> pages = selection->getPageIndices(document, errorText);
        if (pages.empty())
        {
            return std::nullopt;
        }

        return std::set<PDFInteger>(pages.cbegin(), pages.cend());
    }

    /// Loads the container of a page into a session and the containers of the forms it uses (each
    /// once, also a form using itself; not deeper than the session nests them, at most
    /// MAXIMUM_FORM_COUNT of them). A form, which cannot be loaded, is left out.
    /// \returns false with \p errorText, when the page cannot be loaded or the run was canceled
    static bool loadPage(PDFContentEditSession* session, PDFInteger pageIndex, const PDFOperationControl* control, QString* errorText)
    {
        const PDFContentContainerKey pageKey = session->getPageKey(pageIndex);
        if (!pageKey.isValid())
        {
            *errorText = Tool::tr("The page %1 does not exist.").arg(pageIndex + 1);
            return false;
        }

        if (!session->loadContainer(pageKey, control, errorText))
        {
            return false;
        }

        // One visited set for the whole walk over the forms; the queue holds a key once
        std::set<PDFContentContainerKey> visited;
        std::vector<std::pair<PDFContentContainerKey, int>> queue;
        queue.emplace_back(pageKey, 0);
        visited.insert(pageKey);

        std::vector<const PDFContentNode*> stack;
        for (size_t i = 0; i < queue.size(); ++i)
        {
            if (PDFOperationControl::isOperationCanceled(control))
            {
                errorText->clear();
                return false;
            }

            // Copies: the queue grows
            const PDFContentContainerKey key = queue[i].first;
            const int nesting = queue[i].second;

            const PDFContentContainerPointer container = session->getContainer(key);
            if (!container || !container->getRoot() || nesting >= PDFContentEditSession::MAXIMUM_CONTAINER_NESTING)
            {
                continue;
            }

            // The tree is walked with a stack of its own (its depth is given by the document)
            stack.clear();
            stack.push_back(container->getRoot().get());
            while (!stack.empty())
            {
                const PDFContentNode* node = stack.back();
                stack.pop_back();

                if (node->getKind() == PDFContentNodeKind::FormUse && node->getData().xobject.isValid())
                {
                    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(node->getData().xobject);
                    if (int(visited.size()) <= MAXIMUM_FORM_COUNT && visited.insert(formKey).second)
                    {
                        QString formError;
                        if (session->loadContainer(formKey, control, &formError))
                        {
                            queue.emplace_back(formKey, nesting + 1);
                        }
                    }
                }

                for (const PDFContentNodePointer& child : node->getChildren())
                {
                    if (child)
                    {
                        stack.push_back(child.get());
                    }
                }
            }
        }

        if (PDFOperationControl::isOperationCanceled(control))
        {
            errorText->clear();
            return false;
        }

        return true;
    }

    /// Stage E6 (pdfcontentmcp.h, contract 1): loads the cells of the tiling patterns, which fill or stroke the paths
    /// and texts of a loaded page, of the loaded forms it draws and of the cells loaded so (a cell in a cell), so that
    /// the listing names their nodes and a script reaches them. Called after loadPage: no form is loaded here (the
    /// forms of a page, and so its revision, stay what loadPage made them). One visited set for the whole walk over
    /// the containers, the nesting of the session, at most PDFContentMcp::MAXIMUM_PATTERN_CELL_COUNT cells; a cell,
    /// which cannot be loaded, is left out.
    /// \returns false, when the run was canceled
    static bool loadPatternCells(PDFContentEditSession* session, PDFInteger pageIndex, const PDFOperationControl* control)
    {
        const PDFContentContainerKey pageKey = session->getPageKey(pageIndex);
        if (!pageKey.isValid() || !session->getContainer(pageKey))
        {
            return true;
        }

        std::set<PDFContentContainerKey> visited;
        std::vector<std::pair<PDFContentContainerKey, int>> queue;
        std::map<PDFObjectReference, bool> isTiling;
        queue.emplace_back(pageKey, 0);
        visited.insert(pageKey);
        int cellCount = 0;

        std::vector<const PDFContentNode*> stack;
        for (size_t i = 0; i < queue.size(); ++i)
        {
            if (PDFOperationControl::isOperationCanceled(control))
            {
                return false;
            }

            // Copies: the queue grows
            const PDFContentContainerKey key = queue[i].first;
            const int nesting = queue[i].second;
            const PDFContentContainerPointer container = session->getContainer(key);
            if (!container || !container->getRoot() || nesting >= PDFContentEditSession::MAXIMUM_CONTAINER_NESTING)
            {
                continue;
            }

            stack.clear();
            stack.push_back(container->getRoot().get());
            while (!stack.empty())
            {
                const PDFContentNode* node = stack.back();
                stack.pop_back();

                if (node->getKind() == PDFContentNodeKind::FormUse && node->getData().xobject.isValid())
                {
                    // A form loadPage has loaded: its paths can use patterns too
                    const PDFContentContainerKey formKey = PDFContentContainerKey::createForm(node->getData().xobject);
                    if (session->getContainer(formKey) && visited.insert(formKey).second)
                    {
                        queue.emplace_back(formKey, nesting + 1);
                    }
                }
                else if (node->getKind() == PDFContentNodeKind::Path || node->getKind() == PDFContentNodeKind::TextObject)
                {
                    for (const bool isStroking : { false, true })
                    {
                        const PDFObject pattern = PDFContentPatterns::getPatternOfNode(session, key, node->getId(), isStroking);
                        if (!pattern.isReference() || cellCount >= PDFContentMcp::MAXIMUM_PATTERN_CELL_COUNT)
                        {
                            continue;
                        }

                        auto it = isTiling.find(pattern.getReference());
                        if (it == isTiling.cend())
                        {
                            const std::optional<PDFContentPatternInfo> info = PDFContentPatterns::describe(session, pattern);
                            it = isTiling.emplace(pattern.getReference(), info && info->kind != PDFContentPatternInfo::Kind::Shading).first;
                        }

                        const PDFContentContainerKey cellKey = PDFContentContainerKey::createPatternCell(pattern.getReference());
                        if (it->second && visited.insert(cellKey).second)
                        {
                            QString cellError;
                            if (session->getContainer(cellKey) || session->loadContainer(cellKey, control, &cellError))
                            {
                                ++cellCount;
                                queue.emplace_back(cellKey, nesting + 1);
                            }
                        }
                    }
                }

                for (const PDFContentNodePointer& child : node->getChildren())
                {
                    if (child)
                    {
                        stack.push_back(child.get());
                    }
                }
            }
        }

        return !PDFOperationControl::isOperationCanceled(control);
    }

    /// Number of the objects of a listing, which were listed whole
    static int countListedObjects(const QJsonArray& objects)
    {
        int count = 0;
        std::vector<QJsonArray> stack;
        stack.push_back(objects);
        while (!stack.empty())
        {
            const QJsonArray current = std::move(stack.back());
            stack.pop_back();

            for (const QJsonValueConstRef value : current)
            {
                const QJsonObject object = value.toObject();
                if (!object.value(QStringLiteral("partial")).toBool())
                {
                    ++count;
                }

                const QJsonValue children = object.value(QStringLiteral("children"));
                if (children.isArray())
                {
                    stack.push_back(children.toArray());
                }
            }
        }
        return count;
    }

    /// The node of a container of a page, which draws a form; not valid, when there is none
    static PDFContentNodeId findFormUse(const PDFContentContainer& container, PDFObjectReference form)
    {
        std::vector<const PDFContentNode*> stack;
        if (container.getRoot())
        {
            stack.push_back(container.getRoot().get());
        }

        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back();
            stack.pop_back();

            if (node->getKind() == PDFContentNodeKind::FormUse && node->getData().xobject == form)
            {
                return node->getId();
            }

            for (const PDFContentNodePointer& child : node->getChildren())
            {
                if (child)
                {
                    stack.push_back(child.get());
                }
            }
        }

        return PDFContentNodeId();
    }

    /// The errors of the pages of a failed write as the data of the result:
    /// [ { page, errors: [ { id, text } ] } ]; the page 0 holds the errors, which belong to no page
    static QJsonArray createPageErrors(const PDFContentWriteResult& writeResult, const PDFContentEditSnapshot& snapshot)
    {
        QJsonArray pages;
        for (const auto& pageErrors : writeResult.errors)
        {
            const PDFInteger pageIndex = pageErrors.first;

            QJsonArray errors;
            for (const PDFContentWriteError& error : pageErrors.second)
            {
                QJsonObject errorObject;
                if (error.nodeId.isValid() && pageIndex >= 0)
                {
                    if (error.container.kind == PDFContentContainerKey::Kind::Page)
                    {
                        errorObject.insert(QStringLiteral("id"), PDFContentJson::writeNodeId(pageIndex, { error.nodeId }));
                    }
                    else
                    {
                        // A node of a form: named through the node of the page, which draws the form
                        for (const auto& item : snapshot.containers)
                        {
                            if (item.first.kind == PDFContentContainerKey::Kind::Page && item.first.pageIndex == pageIndex && item.second)
                            {
                                const PDFContentNodeId use = findFormUse(*item.second, error.container.reference);
                                if (use.isValid())
                                {
                                    errorObject.insert(QStringLiteral("id"), PDFContentJson::writeNodeId(pageIndex, { use, error.nodeId }));
                                }
                            }
                        }
                    }
                }

                if (error.container.kind != PDFContentContainerKey::Kind::Page && error.container.reference.isValid())
                {
                    errorObject.insert(QStringLiteral("form"), qint64(error.container.reference.objectNumber));
                }
                errorObject.insert(QStringLiteral("text"), error.text);
                errors.append(errorObject);
            }

            QJsonObject page;
            page.insert(QStringLiteral("page"), qint64(pageIndex + 1));
            page.insert(QStringLiteral("errors"), errors);
            pages.append(page);
        }
        return pages;
    }

    /// The node is content of the structure or an artifact by itself (a marked content sequence
    /// with an identifier or of an artifact, ISO 32000-2, 14.7.5 and 14.8.2.2.2)
    static bool isTagged(const PDFContentNode& node)
    {
        return node.getKind() == PDFContentNodeKind::MarkedContent && (node.getData().mcid.has_value() || node.getData().isArtifact);
    }

    /// Number of the objects of a container, which are neither inside of a marked content sequence
    /// of the structure or of an artifact, nor hold one (a text object with its sequences inside)
    static PDFInteger countNotTagged(const PDFContentContainer& container)
    {
        PDFInteger count = 0;
        std::vector<const PDFContentNode*> stack;
        std::vector<const PDFContentNode*> textStack;
        if (container.getRoot())
        {
            stack.push_back(container.getRoot().get());
        }

        while (!stack.empty())
        {
            const PDFContentNode* node = stack.back();
            stack.pop_back();

            if (isTagged(*node))
            {
                // Everything inside is tagged
                continue;
            }

            switch (node->getKind())
            {
                case PDFContentNodeKind::Path:
                case PDFContentNodeKind::Image:
                case PDFContentNodeKind::FormUse:
                case PDFContentNodeKind::Shading:
                    ++count;
                    continue;

                case PDFContentNodeKind::TextObject:
                {
                    bool hasTag = false;
                    textStack.clear();
                    textStack.push_back(node);
                    while (!textStack.empty() && !hasTag)
                    {
                        const PDFContentNode* part = textStack.back();
                        textStack.pop_back();
                        hasTag = isTagged(*part);
                        for (const PDFContentNodePointer& child : part->getChildren())
                        {
                            if (child)
                            {
                                textStack.push_back(child.get());
                            }
                        }
                    }

                    if (!hasTag)
                    {
                        ++count;
                    }
                    continue;
                }

                default:
                    break;
            }

            for (const PDFContentNodePointer& child : node->getChildren())
            {
                if (child)
                {
                    stack.push_back(child.get());
                }
            }
        }

        return count;
    }

    /// The document has a structure tree (it is a tagged document)
    static bool isTaggedDocument(const PDFDocument* document)
    {
        const PDFDictionary* trailer = document->getTrailerDictionary();
        const PDFDictionary* catalog = trailer ? document->getDictionaryFromObject(trailer->get("Root")) : nullptr;
        return catalog && document->getDictionaryFromObject(catalog->get("StructTreeRoot")) != nullptr;
    }

    /// The result of a run, which a script has stopped: the errors with their paths, one a line
    static PDFDocumentToolResult createScriptFailure(const std::vector<QString>& errors, const QString& fallback)
    {
        QStringList lines;
        for (const QString& error : errors)
        {
            lines << error;
        }
        return PDFDocumentToolResult::createFailed(lines.isEmpty() ? fallback : lines.join(QLatin1Char('\n')));
    }

    /// Number of the characters of the texts of the document in the objects of a listing
    static qint64 countListedText(const QJsonArray& objects)
    {
        qint64 count = 0;
        std::vector<QJsonArray> stack;
        stack.push_back(objects);
        while (!stack.empty())
        {
            const QJsonArray current = std::move(stack.back());
            stack.pop_back();

            for (const QJsonValueConstRef value : current)
            {
                const QJsonObject object = value.toObject();
                count += qint64(object.value(QStringLiteral("text")).toObject().value(QStringLiteral("value")).toString().size());
                count += qint64(object.value(QStringLiteral("tag")).toObject().value(QStringLiteral("actualText")).toString().size());

                const QJsonValue children = object.value(QStringLiteral("children"));
                if (children.isArray())
                {
                    stack.push_back(children.toArray());
                }

                // Stage E6: the nodes of the cells of the patterns carry texts of the document too
                for (const char* key : { "fillPattern", "strokePattern" })
                {
                    const QJsonValue cellChildren = object.value(QString::fromLatin1(key)).toObject().value(QStringLiteral("children"));
                    if (cellChildren.isArray())
                    {
                        stack.push_back(cellChildren.toArray());
                    }
                }
            }
        }
        return count;
    }

    /// The changed forms and patterns, which were left as they are because of a skipped page, as
    /// the data of the result: [ { object, kind, skippedPages } ]
    static QJsonArray createFormsNotWritten(const PDFContentWriteResult& writeResult)
    {
        QJsonArray forms;
        for (const auto& item : writeResult.skippedContainers)
        {
            QJsonArray pages;
            for (const PDFInteger pageIndex : item.second)
            {
                pages.append(qint64(pageIndex + 1));
            }

            QJsonObject form;
            form.insert(QStringLiteral("object"), qint64(item.first.reference.objectNumber));
            form.insert(QStringLiteral("kind"), item.first.kind == PDFContentContainerKey::Kind::PatternCell ? QStringLiteral("pattern") : QStringLiteral("form"));
            form.insert(QStringLiteral("skippedPages"), pages);
            forms.append(form);
        }
        return forms;
    }

    /// The result of a run of the mode apply, which has nothing to write. It still says, what
    /// was left as it is: the operations of the script, which changed nothing, and the forms a
    /// skipped page keeps from being written.
    /// \param operationsWithoutEffect The operations of the script, which changed nothing
    /// \param writeResult The result of the write, nullptr when nothing was given to the writer
    static PDFDocumentToolResult createNothingToDo(const QJsonArray& operationsWithoutEffect, const PDFContentWriteResult* writeResult)
    {
        PDFDocumentToolResult result = PDFDocumentToolResult::createNothingToDo(Tool::tr("There is no change of the content to apply."));
        if (!operationsWithoutEffect.isEmpty())
        {
            result.data.insert(QString::fromLatin1(Tool::DATA_OPERATIONS_WITHOUT_EFFECT), operationsWithoutEffect);
        }
        if (writeResult && !writeResult->skippedContainers.empty())
        {
            result.data.insert(QString::fromLatin1(Tool::DATA_FORMS_NOT_WRITTEN), createFormsNotWritten(*writeResult));
        }
        return result;
    }

    /// The result of a page of a script, which loadPage has not loaded: Stopped, when the run was
    /// canceled, otherwise Failed with the reason under the path of the page in the script
    static PDFDocumentToolResult createLoadFailure(const PDFOperationControl* control, const QString& path, const QString& errorText)
    {
        if (PDFOperationControl::isOperationCanceled(control))
        {
            return PDFDocumentToolResult::createStopped();
        }
        return PDFDocumentToolResult::createFailed(QStringLiteral("%1: %2").arg(path, errorText));
    }

    // ---- stage E4: the layers (pdfcontentcommands_layers.h, contract 6; pdfcontentlayers.h, contract 4) ----

    /// The groups an owner of resources uses: the values of /Properties and /OC of its XObjects
    static std::set<PDFObjectReference> getUsedGroups(const PDFDocument* document, const PDFObject& resources, const std::set<PDFObjectReference>& goneLayers)
    {
        return PDFContentLayers::getUsedLayers(document, resources, goneLayers);
    }

    /// The layers an owner of a resource walk of the written document uses: by its resources there and by its
    /// resources in the document of the run (fix wave E4, R23-2: the main write cleaned the deleted groups out of the
    /// membership dictionaries, the document of the run still has them - PDFContentLayers::getContentOfLayer)
    static std::set<PDFObjectReference> getUsedGroupsOfOwner(const PDFDocument* input,
                                                             const PDFDocument* written,
                                                             const PDFResourceWalkNode& node,
                                                             const std::set<PDFObjectReference>& goneLayers)
    {
        std::set<PDFObjectReference> result = getUsedGroups(written, node.resources, goneLayers);

        PDFObject originalResources;
        if (node.kind == PDFResourceOwnerKind::Page)
        {
            const PDFCatalog* catalog = input->getCatalog();
            const PDFPage* page = (node.pageIndex >= 0 && size_t(node.pageIndex) < catalog->getPageCount()) ? catalog->getPage(size_t(node.pageIndex)) : nullptr;
            originalResources = page ? page->getResources() : PDFObject();
        }
        else if (node.reference.isValid())
        {
            // A stream (a form, a cell, an appearance stream, the group of a soft mask) or a dictionary (a Type 3 font)
            const PDFObject owner = input->getObjectByReference(node.reference);
            const PDFDictionary* dictionary = owner.isStream() ? owner.getStream()->getDictionary() : (owner.isDictionary() ? owner.getDictionary() : nullptr);
            originalResources = dictionary ? dictionary->get("Resources") : PDFObject();
        }

        const std::set<PDFObjectReference> original = getUsedGroups(input, originalResources, goneLayers);
        result.insert(original.cbegin(), original.cend());

        // R35-4: an annotation is drawn only when the layer of its own /OC is on (ISO 32000-2, 8.11.3.3, 12.5.2); the
        // value is judged by the rule of a property list (PDFContentLayers::getUsedLayers), in both documents
        if (node.kind == PDFResourceOwnerKind::AppearanceStream && node.annotation.isValid())
        {
            for (const PDFDocument* document : { written, input })
            {
                const PDFDictionary* annotation = document->getDictionaryFromObject(document->getObjectByReference(node.annotation));
                const PDFObject& optionalContent = annotation ? annotation->get("OC") : PDFObject();
                if (!optionalContent.isNull())
                {
                    PDFDictionaryBuilder properties;
                    properties.addEntry(PDFInplaceOrMemoryString("OC"), optionalContent);
                    PDFDictionaryBuilder resources;
                    resources.addEntry(PDFInplaceOrMemoryString("Properties"), PDFObject::createDictionary(std::move(properties)));
                    const std::set<PDFObjectReference> groups = getUsedGroups(document, PDFObject::createDictionary(std::move(resources)), goneLayers);
                    result.insert(groups.cbegin(), groups.cend());
                }
            }
        }
        return result;
    }

    /// The name of a group in a document (its /Name), else "Layer <object number>"
    static QString getGroupName(const PDFDocument* document, PDFObjectReference group)
    {
        PDFContentLayer layer;
        layer.reference = group;
        const PDFObject& object = document->getObjectByReference(group);
        if (object.isDictionary())
        {
            const PDFObject& name = document->getObject(object.getDictionary()->get("Name"));
            if (name.isString())
            {
                layer.name = PDFEncoding::convertTextString(name.getString());
            }
        }
        return PDFContentLayers::getDisplayName(layer);
    }

    /// What the removal of the content of the deleted layers did
    struct LayerContentResult
    {
        PDFDocumentPointer document;                    ///< The document after the batches (the written one, when nothing was removed)
        std::map<PDFInteger, QStringList> errors;       ///< Page index -> the texts of its errors
        std::set<PDFInteger> pagesChanged;
        PDFInteger objectsRemoved = 0;
        bool isCanceled = false;
    };

    /// Contract 6: the content of the layers deleted with their content is removed from the pages, which still name
    /// them (the pages the editor did not load), after the main write, in batches of
    /// PDFContentLayerCommands::DELETE_BATCH_PAGES pages: a scratch session of the document of the previous batch, the
    /// pages of the batch with their forms loaded, one Delete per container, the snapshot written. One batch is in
    /// memory at a time; the cancellation is asked between the pages.
    /// \param input The document of the run (the names of the groups)
    /// \param written The document of the main write
    static LayerContentResult removeLayerContent(const PDFDocument* input,
                                                 const PDFDocumentPointer& written,
                                                 const PDFContentEditSnapshot& snapshot,
                                                 const std::set<PDFInteger>& skippedPages,
                                                 const PDFCMSPointer& cms,
                                                 const PDFOperationControl* control,
                                                 PDFProgressSink* progress)
    {
        LayerContentResult result;
        result.document = written;

        // The layers deleted with their content, and every deleted layer (R25-4: a membership dictionary is judged with
        // all of them gone, as DeleteLayer judges it in a loaded container)
        std::set<PDFObjectReference> layers;
        std::set<PDFObjectReference> goneLayers;
        if (snapshot.layers)
        {
            for (const auto& item : snapshot.layers->getDeletedLayers())
            {
                goneLayers.insert(item.first);
                if (item.second == PDFContentLayerContentMode::DeleteContent)
                {
                    layers.insert(item.first);
                }
            }
        }
        if (layers.empty())
        {
            return result;
        }

        // The pages, whose content (their own, of a form or a pattern they reach) names such a layer
        std::vector<PDFInteger> allPages;
        const PDFInteger pageCount = PDFInteger(written->getCatalog()->getPageCount());
        for (PDFInteger i = 0; i < pageCount; ++i)
        {
            allPages.push_back(i);
        }

        PDFResourceWalk::Options walkOptions;
        walkOptions.includeAnnotations = false;
        const PDFResourceWalkResult walk = PDFResourceWalk::walk(written.data(), allPages, walkOptions, control);
        if (walk.isCanceled || PDFOperationControl::isOperationCanceled(control))
        {
            result.isCanceled = true;
            return result;
        }

        std::set<PDFInteger> pageSet;
        for (size_t i = 0; i < walk.nodes.size(); ++i)
        {
            const PDFResourceWalkNode& node = walk.nodes[i];
            if (node.kind != PDFResourceOwnerKind::Page && node.kind != PDFResourceOwnerKind::Form && node.kind != PDFResourceOwnerKind::Pattern)
            {
                continue;
            }

            const std::set<PDFObjectReference> groups = getUsedGroupsOfOwner(input, written.data(), node, goneLayers);
            if (std::any_of(groups.cbegin(), groups.cend(), [&layers](const PDFObjectReference& group) { return layers.count(group) > 0; }))
            {
                for (const PDFInteger page : walk.getPageIndices(i))
                {
                    if (!skippedPages.count(page))
                    {
                        pageSet.insert(page);
                    }
                }
            }
        }

        if (pageSet.empty())
        {
            return result;
        }

        const std::vector<PDFInteger> pages(pageSet.cbegin(), pageSet.cend());
        if (progress)
        {
            progress->start(pages.size());
        }

        PDFDocumentPointer current = written;
        const size_t batchSize = size_t(PDFContentLayerCommands::DELETE_BATCH_PAGES);
        for (size_t first = 0; first < pages.size(); first += batchSize)
        {
            const size_t last = std::min(pages.size(), first + batchSize);

            // A scratch session of the document of the previous batch; it lives for one batch
            PDFContentEditSession session(current, cms, nullptr);
            std::map<PDFInteger, QString> failedPages;
            for (size_t i = first; i < last; ++i)
            {
                if (PDFOperationControl::isOperationCanceled(control))
                {
                    result.isCanceled = true;
                    return result;
                }

                QString errorText;
                if (!loadPage(&session, pages[i], control, &errorText))
                {
                    if (PDFOperationControl::isOperationCanceled(control))
                    {
                        result.isCanceled = true;
                        return result;
                    }
                    failedPages[pages[i]] = errorText;
                }
            }

            // The owners the pages of the batch reach in the document of the batch (one PDFResourceWalk: its own visited
            // set and depth limit), and the pages of the batch, which reach each of them (R22-7: a form shared by more
            // pages fails for every one of them)
            const std::vector<PDFInteger> batchPages(pages.cbegin() + std::ptrdiff_t(first), pages.cbegin() + std::ptrdiff_t(last));
            const PDFResourceWalkResult batchWalk = PDFResourceWalk::walk(current.data(), batchPages, walkOptions, control);
            if (batchWalk.isCanceled || PDFOperationControl::isOperationCanceled(control))
            {
                result.isCanceled = true;
                return result;
            }

            std::map<PDFContentContainerKey, std::vector<PDFInteger>> pagesOfContainers;
            std::vector<std::pair<PDFContentContainerKey, bool>> nestedOwners;   // A form or a pattern cell; true: its resources name a deleted layer
            for (size_t i = 0; i < batchWalk.nodes.size(); ++i)
            {
                const PDFResourceWalkNode& node = batchWalk.nodes[i];
                PDFContentContainerKey key;
                switch (node.kind)
                {
                    case PDFResourceOwnerKind::Page:
                        key = session.getPageKey(node.pageIndex);
                        break;
                    case PDFResourceOwnerKind::Form:
                        key = PDFContentContainerKey::createForm(node.reference);
                        break;
                    case PDFResourceOwnerKind::Pattern:
                        key = PDFContentContainerKey::createPatternCell(node.reference);
                        break;
                    default:
                        break;
                }
                if (!key.isValid())
                {
                    continue;
                }

                std::vector<PDFInteger>& keyPages = pagesOfContainers[key];
                for (const PDFInteger page : batchWalk.getPageIndices(i))
                {
                    if (std::find(keyPages.cbegin(), keyPages.cend(), page) == keyPages.cend())
                    {
                        keyPages.push_back(page);
                    }
                }

                if (key.kind != PDFContentContainerKey::Kind::Page)
                {
                    const std::set<PDFObjectReference> groups = getUsedGroupsOfOwner(input, current.data(), node, goneLayers);
                    nestedOwners.emplace_back(key, std::any_of(groups.cbegin(), groups.cend(), [&layers](const PDFObjectReference& group) { return layers.count(group) > 0; }));
                }
            }

            // Contract 6: the cells of the tiling patterns (and the forms drawn only by them) the pages reach are loaded
            // too; a cell is built after the content, which uses it, so the owners are loaded in rounds (at most
            // MAXIMUM_CONTAINER_NESTING, the depth the session builds)
            for (int round = 0; round < PDFContentEditSession::MAXIMUM_CONTAINER_NESTING; ++round)
            {
                bool isLoaded = false;
                for (const auto& owner : nestedOwners)
                {
                    QString loadError;
                    if (!session.getContainer(owner.first) && session.loadContainer(owner.first, control, &loadError))
                    {
                        isLoaded = true;
                    }
                    if (PDFOperationControl::isOperationCanceled(control))
                    {
                        result.isCanceled = true;
                        return result;
                    }
                }
                if (!isLoaded)
                {
                    break;
                }
            }

            // The pages of the batch, which reach a container (the batch pages only, ascending)
            auto getPagesOf = [&pagesOfContainers, &batchPages](const PDFContentContainerKey& key)
            {
                std::vector<PDFInteger> result;
                auto it = pagesOfContainers.find(key);
                if (it != pagesOfContainers.cend())
                {
                    for (const PDFInteger page : it->second)
                    {
                        if (std::find(batchPages.cbegin(), batchPages.cend(), page) != batchPages.cend())
                        {
                            result.push_back(page);
                        }
                    }
                }
                if (result.empty() && key.kind == PDFContentContainerKey::Kind::Page)
                {
                    result.push_back(key.pageIndex);
                }
                std::sort(result.begin(), result.end());
                return result;
            };

            // A form or a cell, which names a deleted layer and could not be loaded, keeps its content: an error of
            // every page reaching it
            for (const auto& owner : nestedOwners)
            {
                if (owner.second && !session.getContainer(owner.first))
                {
                    for (const PDFInteger page : getPagesOf(owner.first))
                    {
                        failedPages.emplace(page, QString());
                    }
                }
            }

            // One command per container removes the content of the deleted layers as DeleteLayer does in a loaded
            // container (PDFContentLayerCommands::createRemoveLayerContent: every ancestor wrapper, the shows inside of
            // texts); a container, which cannot be changed, is an error of every page of the batch reaching it
            const std::vector<PDFObjectReference> layerList(layers.cbegin(), layers.cend());
            for (const PDFContentContainerKey& key : session.getContainerKeys())
            {
                const PDFContentContainerPointer container = session.getContainer(key);
                QString errorText;
                if (container && !container->isReadOnly())
                {
                    // A container without content of the layers is refused as unchanged: nothing to do there
                    const PDFContentCommandPointer command = PDFContentLayerCommands::createRemoveLayerContent(key, layerList, goneLayers, input);
                    if (session.execute(command, &errorText) || command->isRefusedAsUnchanged())
                    {
                        continue;
                    }
                }
                else if (!PDFContentLayerCommands::hasLayerContent(&session, key, layerList, goneLayers, input))
                {
                    continue;
                }

                for (const PDFInteger page : getPagesOf(key))
                {
                    failedPages[page] = errorText;
                }
            }

            const PDFContentEditSnapshotPointer batchSnapshot = session.createSnapshot();
            if (batchSnapshot && !batchSnapshot->isEmpty())
            {
                // A page the user skipped stays as the main write made it, also in a form it shares with a page of
                // the batch (the rule of the document writer); a page with an error of this batch is skipped too
                PDFContentDocumentWriter::Options options;
                options.skippedPages = skippedPages;
                for (const auto& item : failedPages)
                {
                    options.skippedPages.insert(item.first);
                }

                PDFDocumentBuilder builder(current.data());
                const PDFContentWriteResult writeResult = PDFContentDocumentWriter::write(current.data(), *batchSnapshot, &builder, options, control, nullptr);
                if (writeResult.status == PDFContentWriteResult::Status::Canceled)
                {
                    result.isCanceled = true;
                    return result;
                }

                if (writeResult.status == PDFContentWriteResult::Status::Success)
                {
                    try
                    {
                        current = PDFDocumentPointer(new PDFDocument(builder.build()));
                    }
                    catch (const PDFException& exception)
                    {
                        for (size_t i = first; i < last; ++i)
                        {
                            failedPages[pages[i]] = exception.getMessage();
                        }
                    }
                    result.pagesChanged.insert(writeResult.pagesChanged.cbegin(), writeResult.pagesChanged.cend());
                    result.objectsRemoved += writeResult.objectsRemoved;

                    // R22-7: a changed form or cell, which a skipped page uses too, is left out by the writer: every
                    // other page of the batch reaching it keeps the content of the layer - an error of that page
                    for (const auto& item : writeResult.skippedContainers)
                    {
                        for (const PDFInteger page : getPagesOf(item.first))
                        {
                            failedPages.emplace(page, QString());
                        }
                    }
                }
                else
                {
                    // Nothing of the batch is written: every page of it, which has an error, says so
                    for (const auto& item : writeResult.errors)
                    {
                        failedPages[item.first >= 0 ? item.first : pages[first]] = item.second.empty() ? QString() : item.second.front().text;
                    }
                    if (writeResult.errors.empty())
                    {
                        for (size_t i = first; i < last; ++i)
                        {
                            failedPages[pages[i]] = QString();
                        }
                    }
                }
            }

            for (const auto& item : failedPages)
            {
                for (const PDFObjectReference& layer : layers)
                {
                    result.errors[item.first].append(Tool::tr("The content of the deleted layer \"%1\" could not be removed from page %2; it stays there and is always visible.")
                                                         .arg(getGroupName(input, layer))
                                                         .arg(item.first + 1));
                }
            }

            if (progress)
            {
                for (size_t i = first; i < last; ++i)
                {
                    progress->step();
                }
            }
        }

        if (progress)
        {
            progress->finish();
        }

        result.document = current;
        return result;
    }

    /// The fact Layers: the layers added, changed and deleted by the model of the snapshot against the document
    static PDFInteger countChangedLayers(const PDFDocument* document, const PDFContentEditSnapshot& snapshot, PDFInteger* added, PDFInteger* changed, PDFInteger* deleted)
    {
        *added = 0;
        *changed = 0;
        *deleted = 0;
        if (!snapshot.layers)
        {
            return 0;
        }

        const PDFContentLayersModelPointer original = PDFContentLayersModel::read(document, nullptr);
        for (const PDFContentLayer& layer : snapshot.layers->getLayers())
        {
            const PDFContentLayer* old = original ? original->getLayer(layer.reference) : nullptr;
            if (!old)
            {
                ++*added;
            }
            else if (!(*old == layer))
            {
                ++*changed;
            }
        }
        for (const auto& item : snapshot.layers->getDeletedLayers())
        {
            if (original && original->getLayer(item.first))
            {
                ++*deleted;
            }
        }
        return *added + *changed + *deleted;
    }

    /// Stage E6 (pdfcontentmcp.h, contract 2): what the operations of a script did, for the data of the result
    struct ScriptFacts
    {
        QJsonObject operationCounts;        ///< DATA_OPERATION_COUNTS
        QJsonArray textsWritten;            ///< DATA_TEXTS_WRITTEN
        qint64 textsWrittenCount = 0;       ///< DATA_TEXTS_WRITTEN_COUNT
        qint64 textsInvisibleCount = 0;     ///< DATA_TEXTS_INVISIBLE_COUNT
        QJsonArray fontsNotInstalled;       ///< DATA_FONTS_NOT_INSTALLED
        QJsonArray objectsInHiddenLayers;   ///< DATA_OBJECTS_IN_HIDDEN_LAYERS
        PDFContentLayersModelPointer layersBefore;                          ///< The layers model of the document, before the first operation
        std::map<PDFObjectReference, OCState> drawnLayerStates;             ///< The states on screen the image of a page draws after the script (getDrawnLayerStates; R35-3)
        std::vector<PDFObjectReference> namedLayers;                        ///< The layers the executed layer operations named, each once, in the order of its first operation
        std::set<PDFObjectReference> reorderedLayers;                       ///< The layers an executed reorder_layer named
        std::map<PDFObjectReference, std::set<PDFInteger>> newLayerPages;   ///< A layer the script added: the pages of the session, whose content uses it
    };

    /// A string an operation of a script wrote (pdfcontentmcp.h, contract 2, "textsWritten")
    struct WrittenText
    {
        const char* kind = Tool::TEXT_KIND_TEXT;
        PDFContentNodeReference node;       ///< Kind text: the text object; glyph_unicode: the node of the glyph; else not valid
        QString text;
    };

    /// The types of the operations, which write a typed text (pdfcontentcommands_text.h)
    static bool isTextOperation(const QString& type)
    {
        return type == QLatin1String(PDFContentCommandFactory::TYPE_ADD_TEXT) || type == QLatin1String(PDFContentCommandFactory::TYPE_SET_TEXT) ||
               type == QLatin1String(PDFContentCommandFactory::TYPE_REPLACE_TEXT) || type == QLatin1String("replace_text_parts");
    }

    /// The types of the operations of the layers model (pdfcontentcommands_layers.h)
    static bool isLayerOperation(const QString& type)
    {
        return type == QLatin1String(PDFContentCommandFactory::TYPE_ADD_LAYER) || type == QLatin1String(PDFContentCommandFactory::TYPE_RENAME_LAYER) ||
               type == QLatin1String(PDFContentCommandFactory::TYPE_SET_LAYER_PROPERTIES) || type == QLatin1String(PDFContentCommandFactory::TYPE_REORDER_LAYER) ||
               type == QLatin1String(PDFContentCommandFactory::TYPE_DELETE_LAYER);
    }

    /// The strings of an operation, which are no typed text of a page (contract 2, the kinds of "textsWritten"
    /// but "text"): the names of layers, the texts of tags, free names of types, Unicode values of glyphs. An empty
    /// value is left out (it removes a text).
    static void addOperationStrings(const QString& type, const QJsonObject& item, const PDFContentNodeReference& node, std::vector<WrittenText>* texts)
    {
        const auto add = [texts, &item](const char* key, const char* kind, const PDFContentNodeReference& textNode)
        {
            const QString value = item.value(QString::fromLatin1(key)).toString();
            if (!value.isEmpty())
            {
                texts->push_back(WrittenText{ kind, textNode, value });
            }
        };
        const auto addFreeType = [texts, &item](const char* key)
        {
            const QString value = item.value(QString::fromLatin1(key)).toString();
            if (!value.isEmpty() && !PDFContentStructureTypes::isStandardType(value.toUtf8()))
            {
                texts->push_back(WrittenText{ Tool::TEXT_KIND_TAG_TYPE, PDFContentNodeReference(), value });
            }
        };

        if (type == QLatin1String(PDFContentCommandFactory::TYPE_ADD_LAYER) || type == QLatin1String(PDFContentCommandFactory::TYPE_RENAME_LAYER) ||
            type == QLatin1String(PDFContentCommandFactory::TYPE_SET_LAYER_PROPERTIES))
        {
            add(PDFContentLayerCommands::KEY_NAME, Tool::TEXT_KIND_LAYER_NAME, PDFContentNodeReference());
        }
        else if (type == QLatin1String(PDFContentCommandFactory::TYPE_SET_TAG_PROPERTIES))
        {
            addFreeType(PDFContentStructureCommands::KEY_TAG_TYPE);
            add(PDFContentStructureCommands::KEY_TITLE, Tool::TEXT_KIND_TAG_TITLE, PDFContentNodeReference());
            add(PDFContentStructureCommands::KEY_ALTERNATE_TEXT, Tool::TEXT_KIND_TAG_ALT, PDFContentNodeReference());
            add(PDFContentStructureCommands::KEY_ACTUAL_TEXT, Tool::TEXT_KIND_TAG_ACTUAL_TEXT, PDFContentNodeReference());
            add(PDFContentStructureCommands::KEY_EXPANDED_TEXT, Tool::TEXT_KIND_TAG_EXPANDED, PDFContentNodeReference());
            add(PDFContentStructureCommands::KEY_LANGUAGE, Tool::TEXT_KIND_TAG_LANG, PDFContentNodeReference());
        }
        else if (type == QLatin1String(PDFContentCommandFactory::TYPE_ADD_TAG) || type == QLatin1String(PDFContentCommandFactory::TYPE_TAG))
        {
            addFreeType(PDFContentStructureCommands::KEY_TAG_TYPE);
        }
        else if (type == QLatin1String(PDFContentCommandFactory::TYPE_MARK_ARTIFACT))
        {
            // ISO 32000-2, 14.8.2.2.2, Table 363: the subtypes of Pagination; another one is a free name
            const QString subtype = item.value(QString::fromLatin1(PDFContentStructureCommands::KEY_SUBTYPE)).toString();
            const std::vector<QByteArray> subtypes = PDFContentStructureTypes::getArtifactSubtypes("Pagination");
            if (!subtype.isEmpty() && std::find(subtypes.cbegin(), subtypes.cend(), subtype.toUtf8()) == subtypes.cend())
            {
                texts->push_back(WrittenText{ Tool::TEXT_KIND_ARTIFACT_SUBTYPE, PDFContentNodeReference(), subtype });
            }
        }
        else if (type == QLatin1String(PDFContentCommandFactory::TYPE_SET_GLYPH_UNICODE))
        {
            add(PDFContentTextCommands::KEY_UNICODE, Tool::TEXT_KIND_GLYPH_UNICODE, node);
        }
    }

    /// The page of a container: a page itself, or the page, which draws a form; -1 when not known
    static PDFInteger getPageOfContainer(const PDFContentEditSession& session, const PDFContentContainerKey& key)
    {
        if (key.kind == PDFContentContainerKey::Kind::Page)
        {
            return key.pageIndex;
        }

        PDFInteger pageIndex = -1;
        std::vector<PDFContentNodeId> formPath;
        if (!key.isValid() || !session.getFormPath(key, &pageIndex, &formPath))
        {
            return -1;
        }
        return pageIndex;
    }

    /// The text object of a node after the run: the node itself, or the text object it is inside of; not valid,
    /// when the node does not exist any more or is in no text object. The walk up ends at the root of the container.
    static PDFContentNodeReference getTextObject(const PDFContentEditSession& session, const PDFContentNodeReference& reference)
    {
        const PDFContentContainerPointer container = reference.container.isValid() ? session.getContainer(reference.container) : PDFContentContainerPointer();
        PDFContentNodePointer node = container ? container->getNode(reference.node) : PDFContentNodePointer();
        while (node)
        {
            if (node->getKind() == PDFContentNodeKind::TextObject)
            {
                return PDFContentNodeReference{ reference.container, node->getId() };
            }
            node = container->getParent(node->getId());
        }
        return PDFContentNodeReference();
    }

    /// An item of "textsWritten": a hidden item carries its whole text (R35-1: the caller has refused one longer than
    /// MAXIMUM_HIDDEN_TEXT_LENGTH), a visible one its first WRITTEN_TEXT_LENGTH characters
    /// \param hiddenLayer The name of the layer, which hides a text on screen; empty, when no layer hides it
    static QJsonObject createWrittenText(const PDFContentEditSession& session,
                                         const char* kind,
                                         const PDFContentNodeReference& node,
                                         const QString& text,
                                         bool isInvisible,
                                         const QString& hiddenLayer)
    {
        const bool isHidden = qstrcmp(kind, Tool::TEXT_KIND_TEXT) != 0 || isInvisible || !hiddenLayer.isEmpty();

        QJsonObject item;
        item.insert(QString::fromLatin1(Tool::TEXT_KEY_KIND), QString::fromLatin1(kind));
        const PDFInteger pageIndex = getPageOfContainer(session, node.container);
        if (pageIndex >= 0)
        {
            item.insert(QString::fromLatin1(Tool::TEXT_KEY_PAGE), qint64(pageIndex + 1));
        }
        item.insert(QString::fromLatin1(Tool::TEXT_KEY_TEXT), isHidden ? text : text.left(PDFContentMcp::WRITTEN_TEXT_LENGTH));
        item.insert(QString::fromLatin1(Tool::TEXT_KEY_LENGTH), qint64(text.size()));
        if (isInvisible)
        {
            item.insert(QString::fromLatin1(Tool::TEXT_KEY_INVISIBLE), true);
        }
        if (!hiddenLayer.isEmpty())
        {
            item.insert(QString::fromLatin1(Tool::TEXT_KEY_LAYER), hiddenLayer.left(PDFContentMcp::WRITTEN_TEXT_LENGTH));
        }
        return item;
    }

    /// The states on screen after a script, which the image of a page draws (R35-3; the rule of
    /// PDFDocumentToolContent::getDrawnLayerStates). The states of the document of the run are those of the renderer
    /// (PDFOptionalContentActivity, OCUsage::View). The states after the script come from the layers model of the
    /// session as the document writer writes them (every layer the script set has its explicit /ON or /OFF), except
    /// - a layer, whose initial state the script did not change, keeps its state of the document (also "unknown" of a
    ///   /BaseState /Unchanged, which the renderer shows), and
    /// - a layer, which /AS of the event View of the default configuration names, is set by its /ViewState, which the
    ///   renderer applies last (ISO 32000-2, 8.11.4.4; PDFOptionalContentActivity::applyConfiguration): no command
    ///   changes /AS of the event View or /ViewState, so its state after is its state before. A /ViewState, which no
    ///   /AS names, has no effect on the screen (the renderer of PDF4QT reads it only through /AS).
    /// A new layer is not in the document: its state is its state in the model (no /Usage, no /AS).
    static std::map<PDFObjectReference, OCState> getDrawnLayerStatesOfSession(const PDFDocument* input,
                                                                              const PDFContentLayersModel* before,
                                                                              const PDFContentLayersModel* after,
                                                                              const std::optional<std::map<PDFObjectReference, OCState>>& tabStates)
    {
        if (!input || !after)
        {
            return std::map<PDFObjectReference, OCState>();
        }

        const PDFOptionalContentActivity activity(input, OCUsage::View, nullptr);
        const std::map<PDFObjectReference, OCState> statesBefore = activity.getStates();

        std::set<PDFObjectReference> viewGroups;
        const PDFOptionalContentProperties* properties = input->getCatalog()->getOptionalContentProperties();
        if (properties && properties->isValid())
        {
            for (const PDFOptionalContentConfiguration::UsageApplication& application : properties->getDefaultConfiguration().getUsageApplications())
            {
                if (PDFOptionalContentConfiguration::getUsageFromName(application.event) == OCUsage::View)
                {
                    viewGroups.insert(application.optionalContentGroups.cbegin(), application.optionalContentGroups.cend());
                }
            }
        }

        std::map<PDFObjectReference, OCState> statesAfter;
        for (const PDFContentLayer& layer : after->getLayers())
        {
            const PDFContentLayer* old = before ? before->getLayer(layer.reference) : nullptr;
            const bool isStateKept = old && old->isOn == layer.isOn && old->isInitialStateExplicit == layer.isInitialStateExplicit;
            auto it = statesBefore.find(layer.reference);
            if (it != statesBefore.cend() && (isStateKept || viewGroups.count(layer.reference)))
            {
                statesAfter[layer.reference] = it->second;
            }
            else if (it != statesBefore.cend() || !old)
            {
                statesAfter[layer.reference] = layer.isOn ? OCState::ON : OCState::OFF;
            }
            // else: a group, which only /D names (not in /OCGs) - the renderer does not know it and shows its content
        }

        return Tool::getDrawnLayerStates(statesBefore, statesAfter, tabStates ? *tabStates : std::map<PDFObjectReference, OCState>());
    }

    /// The layer, which hides a node of the session from the image of a page (R35-2, R35-3: ONE decision for the texts
    /// of "textsWritten" and for "objectsInHiddenLayers"): a layer drawn OFF (\p drawnStates), which is the /OC of the
    /// XObject of an image or of a use of a form, or of a marked content around the node - every one up to the root of
    /// the container (ISO 32000-2, 8.11.2.1: nested optional content is visible only when every group is on), the
    /// nearest first -, or, for a text object, of a marked content inside of it, which holds each of its shows (14.6.1).
    /// A membership dictionary is not judged (contract 2). The walks are bounded by the nodes of the container.
    /// \returns the group; not valid, when no layer hides the node
    static PDFObjectReference getHidingLayer(const PDFContentEditSession& session, const PDFContentNodeReference& reference, const std::map<PDFObjectReference, OCState>& drawnStates)
    {
        const auto isHidden = [&drawnStates](PDFObjectReference group)
        {
            auto it = group.isValid() ? drawnStates.find(group) : drawnStates.cend();
            return it != drawnStates.cend() && it->second == OCState::OFF;
        };

        const PDFContentContainerPointer container = reference.container.isValid() ? session.getContainer(reference.container) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(reference.node) : PDFContentNodePointer();
        if (!node || drawnStates.empty())
        {
            return PDFObjectReference();
        }

        const PDFContentLayers::NodeLayer nodeLayer = PDFContentLayers::getLayerOfNode(&session, reference.container, reference.node);
        if (nodeLayer.isOfXObject && isHidden(nodeLayer.reference))
        {
            return nodeLayer.reference;
        }

        PDFContentNodePointer current = node;
        for (int depth = 0; current && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            if (current->getKind() == PDFContentNodeKind::MarkedContent && isHidden(current->getData().optionalContent))
            {
                return current->getData().optionalContent;
            }
            current = container->getParent(current->getId());
        }

        // A text object, whose every show is inside of a hidden marked content within BT ... ET
        if (node->getKind() == PDFContentNodeKind::TextObject)
        {
            PDFObjectReference firstLayer;
            bool hasShow = false;
            std::vector<std::pair<const PDFContentNode*, PDFObjectReference>> stack;
            stack.emplace_back(node.get(), PDFObjectReference());
            while (!stack.empty())
            {
                const auto [inner, outerLayer] = stack.back();
                stack.pop_back();

                PDFObjectReference currentLayer = outerLayer;
                if (!currentLayer.isValid() && inner->getKind() == PDFContentNodeKind::MarkedContent && isHidden(inner->getData().optionalContent))
                {
                    currentLayer = inner->getData().optionalContent;
                }
                if (inner->getKind() == PDFContentNodeKind::TextShow)
                {
                    hasShow = true;
                    if (!currentLayer.isValid())
                    {
                        return PDFObjectReference();
                    }
                    if (!firstLayer.isValid())
                    {
                        firstLayer = currentLayer;
                    }
                }
                for (const PDFContentNodePointer& child : inner->getChildren())
                {
                    if (child)
                    {
                        stack.emplace_back(child.get(), currentLayer);
                    }
                }
            }
            return hasShow ? firstLayer : PDFObjectReference();
        }

        return PDFObjectReference();
    }

    /// The name of a layer of the model after the script (the name a fact shows)
    static QString getLayerName(const PDFContentEditSession& session, PDFObjectReference group)
    {
        const PDFContentLayersModelPointer layers = session.getLayers();
        const PDFContentLayer* layer = layers ? layers->getLayer(group) : nullptr;
        if (layer)
        {
            return PDFContentLayers::getDisplayName(*layer);
        }
        PDFContentLayer unnamed;
        unnamed.reference = group;
        return PDFContentLayers::getDisplayName(unnamed);
    }

    /// Contract 2, check 9: an operation, which names an existing layer or an existing tag, needs the revision of the
    /// layers / of the structure in the script (a stale name would hit another layer or tag). A new layer or tag of
    /// the script ("layer:new1", "tag:new1") and "none" need none; "root" needs it only with an index other than -1 in
    /// a document with a structure tree (R33-15: the place in the reading order goes stale), appending needs none.
    /// \param hasStructureTree The document has a structure tree (its structure revision is not empty)
    /// \returns the error with the path of the key; empty, when the operation may run
    static QString getModelRevisionError(const QJsonObject& item, const QString& path, const PDFContentScript& script, bool hasStructureTree)
    {
        const auto namesExisting = [](const QJsonValue& value, const QString& prefix)
        {
            const QJsonArray values = value.isArray() ? value.toArray() : QJsonArray({ value });
            for (const QJsonValueConstRef item : values)
            {
                const QString text = item.toString();
                if (text.startsWith(prefix) && !text.startsWith(prefix + QStringLiteral("new")))
                {
                    return true;
                }
            }
            return false;
        };

        if (!script.layersRevision)
        {
            for (const char* key : { "layer", "parent" })
            {
                if (namesExisting(item.value(QString::fromLatin1(key)), QStringLiteral("layer:")))
                {
                    return QStringLiteral("%1.%2: %3").arg(path, QString::fromLatin1(key), PDFContentMcp::tr("The script has to give the revision of the layers (the section layers of the mode list)."));
                }
            }
        }

        if (!script.structureRevision)
        {
            const QJsonValue index = item.value(QString::fromLatin1(PDFContentStructureCommands::KEY_INDEX));
            const bool isPlaced = !index.isUndefined() && !(index.isDouble() && index.toDouble() == -1.0);
            for (const char* key : { "tag", "tags", "parent", "headers" })
            {
                const QJsonValue value = item.value(QString::fromLatin1(key));
                const bool isRootPlace = hasStructureTree && isPlaced && value.toString() == QLatin1String("root");
                if (namesExisting(value, QStringLiteral("tag:")) || isRootPlace)
                {
                    return QStringLiteral("%1.%2: %3").arg(path, QString::fromLatin1(key), PDFContentMcp::tr("The script has to give the revision of the tags (the section structure of the mode list)."));
                }
            }
        }

        return QString();
    }

    /// A text object shows a run in the text rendering mode 3 (neither fill nor stroke) or 7 (clip only): its text is
    /// in the document and not seen on the page (ISO 32000-2, 9.3.6, Table 104). The walk is bounded by the nodes of
    /// the container.
    static bool isInvisibleText(const PDFContentEditSession& session, const PDFContentNodeReference& reference)
    {
        const PDFContentContainerPointer container = reference.container.isValid() ? session.getContainer(reference.container) : PDFContentContainerPointer();
        const PDFContentNodePointer node = container ? container->getNode(reference.node) : PDFContentNodePointer();
        std::vector<const PDFContentNode*> stack;
        if (node)
        {
            stack.push_back(node.get());
        }

        while (!stack.empty())
        {
            const PDFContentNode* current = stack.back();
            stack.pop_back();

            if (current->getKind() == PDFContentNodeKind::TextShow && current->getState())
            {
                const TextRenderingMode mode = current->getState()->getState().getTextRenderingMode();
                if (mode == TextRenderingMode::Invisible || mode == TextRenderingMode::Clip)
                {
                    return true;
                }
            }

            for (const PDFContentNodePointer& child : current->getChildren())
            {
                if (child)
                {
                    stack.push_back(child.get());
                }
            }
        }

        return false;
    }

    /// The failure of a hidden item longer than MAXIMUM_HIDDEN_TEXT_LENGTH (R35-1: a hidden item is shown whole or
    /// the script fails); no value, when it is not longer
    static std::optional<PDFDocumentToolResult> checkHiddenLength(const char* kind, qint64 length, bool isTruncated)
    {
        if (!isTruncated && length <= PDFContentMcp::MAXIMUM_HIDDEN_TEXT_LENGTH)
        {
            return std::nullopt;
        }
        return PDFDocumentToolResult::createFailed(Tool::tr("The operations write a text of the kind %1 with %Ln character(s), which the pages do not show; such a text has at most %2 characters – shorten the text.", "", int(qMin<qint64>(length, std::numeric_limits<int>::max())))
                                                       .arg(QString::fromLatin1(kind))
                                                       .arg(PDFContentMcp::MAXIMUM_HIDDEN_TEXT_LENGTH));
    }

    /// The facts of the texts a script wrote, AFTER the whole script (pdfcontentmcp.h, contract 2, "What the image of a
    /// page cannot show"): "invisible" for the script as a whole, a text in a layer the image does not draw, the
    /// hidden items first and whole.
    /// \param touchedNodes The nodes the executed operations added or changed (PDFContentChange), each once
    /// \returns the failure of a script, which writes more hidden items than one call may or a hidden item longer than
    ///          MAXIMUM_HIDDEN_TEXT_LENGTH; no value otherwise
    static std::optional<PDFDocumentToolResult> addWrittenTexts(const PDFContentEditSession& session,
                                                                const std::vector<WrittenText>& texts,
                                                                const std::vector<PDFContentNodeReference>& touchedNodes,
                                                                ScriptFacts* facts)
    {
        // The text objects the script added or changed, each once, in the order the operations touched them, and the
        // hidden ones among them: invisible by their mode (a walk of each subtree), or in a layer the image of the
        // page does not draw (a walk up and of the subtree); together bounded by the nodes of the changed containers
        std::vector<PDFContentNodeReference> textObjects;
        std::set<PDFContentNodeReference> seenTextObjects;
        std::set<PDFContentNodeReference> invisibleTextObjects;
        std::map<PDFContentNodeReference, PDFObjectReference> layerHiddenTextObjects;
        for (const PDFContentNodeReference& reference : touchedNodes)
        {
            const PDFContentNodeReference textObject = getTextObject(session, reference);
            if (textObject.isValid() && seenTextObjects.insert(textObject).second)
            {
                textObjects.push_back(textObject);
                if (isInvisibleText(session, textObject))
                {
                    invisibleTextObjects.insert(textObject);
                }
                const PDFObjectReference layer = getHidingLayer(session, textObject, facts->drawnLayerStates);
                if (layer.isValid())
                {
                    layerHiddenTextObjects[textObject] = layer;
                }
            }
        }
        facts->textsInvisibleCount = qint64(invisibleTextObjects.size());

        const auto isHiddenObject = [&](const PDFContentNodeReference& textObject)
        {
            return textObject.isValid() && (invisibleTextObjects.count(textObject) || layerHiddenTextObjects.count(textObject));
        };
        const auto getLayerOfObject = [&](const PDFContentNodeReference& textObject)
        {
            auto it = textObject.isValid() ? layerHiddenTextObjects.find(textObject) : layerHiddenTextObjects.cend();
            return it != layerHiddenTextObjects.cend() ? getLayerName(session, it->second) : QString();
        };

        // First the counts and the lengths: nothing is built for a script, which is refused (a copy of many invisible
        // objects would otherwise make their texts first)
        std::vector<PDFContentNodeReference> itemTextObjects(texts.size());
        std::set<PDFContentNodeReference> listedTextObjects;
        qint64 hiddenCount = 0;
        qint64 visibleCount = 0;
        for (size_t i = 0; i < texts.size(); ++i)
        {
            const WrittenText& written = texts[i];
            const bool isText = qstrcmp(written.kind, Tool::TEXT_KIND_TEXT) == 0;
            itemTextObjects[i] = isText ? getTextObject(session, written.node) : PDFContentNodeReference();
            if (itemTextObjects[i].isValid())
            {
                listedTextObjects.insert(itemTextObjects[i]);
            }
            if (!isText || isHiddenObject(itemTextObjects[i]))
            {
                ++hiddenCount;
            }
            else
            {
                ++visibleCount;
            }
        }
        for (const PDFContentNodeReference& textObject : textObjects)
        {
            if (isHiddenObject(textObject) && !listedTextObjects.count(textObject))
            {
                ++hiddenCount;
            }
        }

        if (hiddenCount > PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT)
        {
            return PDFDocumentToolResult::createFailed(Tool::tr("The operations write %Ln text(s), which the pages do not show; one call writes at most %1 of them – split the script.", "", int(hiddenCount))
                                                           .arg(PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT));
        }

        // The texts of the hidden objects of no listed item (at most MAXIMUM_WRITTEN_TEXT_COUNT of them), and the
        // lengths of every hidden item
        std::vector<std::pair<PDFContentNodeReference, QString>> objectTexts;
        for (const PDFContentNodeReference& textObject : textObjects)
        {
            if (isHiddenObject(textObject) && !listedTextObjects.count(textObject))
            {
                const PDFContentContainerPointer container = session.getContainer(textObject.container);
                const PDFContentNodePointer node = container ? container->getNode(textObject.node) : PDFContentNodePointer();
                bool isTruncated = false;
                QString text = node ? PDFContentJson::getNodeText(*node, &isTruncated) : QString();
                if (std::optional<PDFDocumentToolResult> failure = checkHiddenLength(Tool::TEXT_KIND_TEXT, text.size(), isTruncated))
                {
                    return failure;
                }
                objectTexts.emplace_back(textObject, std::move(text));
            }
        }
        for (size_t i = 0; i < texts.size(); ++i)
        {
            const WrittenText& written = texts[i];
            const bool isText = qstrcmp(written.kind, Tool::TEXT_KIND_TEXT) == 0;
            if (!isText || isHiddenObject(itemTextObjects[i]))
            {
                if (std::optional<PDFDocumentToolResult> failure = checkHiddenLength(written.kind, written.text.size(), false))
                {
                    return failure;
                }
            }
        }

        // The hidden items in the order of the operations, then the hidden objects of no listed item, then the
        // visible items up to the bound
        QJsonArray visible;
        for (size_t i = 0; i < texts.size(); ++i)
        {
            const WrittenText& written = texts[i];
            const bool isText = qstrcmp(written.kind, Tool::TEXT_KIND_TEXT) == 0;
            const PDFContentNodeReference& textObject = itemTextObjects[i];
            if (!isText || isHiddenObject(textObject))
            {
                const bool isInvisible = textObject.isValid() && invisibleTextObjects.count(textObject) > 0;
                facts->textsWritten.append(createWrittenText(session, written.kind, written.node, written.text, isInvisible, getLayerOfObject(textObject)));
            }
            else if (visible.size() < PDFContentMcp::MAXIMUM_WRITTEN_TEXT_COUNT)
            {
                visible.append(createWrittenText(session, written.kind, written.node, written.text, false, QString()));
            }
        }
        for (const auto& [textObject, text] : objectTexts)
        {
            facts->textsWritten.append(createWrittenText(session, Tool::TEXT_KIND_TEXT, textObject, text, invisibleTextObjects.count(textObject) > 0, getLayerOfObject(textObject)));
        }
        for (const QJsonValueConstRef item : visible)
        {
            facts->textsWritten.append(item);
        }
        facts->textsWrittenCount = hiddenCount + visibleCount;
        return std::nullopt;
    }

    /// The text of a print or an export state, as the section layers of a listing writes it
    static QString getUsageStateText(PDFContentLayerUsageState state)
    {
        switch (state)
        {
            case PDFContentLayerUsageState::On:
                return QString::fromLatin1(Tool::USAGE_STATE_ON);
            case PDFContentLayerUsageState::Off:
                return QString::fromLatin1(Tool::USAGE_STATE_OFF);
            case PDFContentLayerUsageState::Unset:
                break;
        }
        return QString::fromLatin1(Tool::USAGE_STATE_UNSET);
    }

    /// The layers an executed layer operation named (contract 2, "layersChanged"): the layer of "layer", or the layer
    /// add_layer added (the one of the model after, which the model before has not)
    static void addNamedLayers(const QString& type,
                               const QJsonObject& item,
                               const PDFContentLayersModelPointer& before,
                               const PDFContentLayersModelPointer& after,
                               ScriptFacts* facts)
    {
        std::vector<PDFObjectReference> layers;
        if (type == QLatin1String(PDFContentCommandFactory::TYPE_ADD_LAYER))
        {
            for (const PDFContentLayer& layer : after ? after->getLayers() : std::vector<PDFContentLayer>())
            {
                if (!before || !before->getLayer(layer.reference))
                {
                    layers.push_back(layer.reference);
                }
            }
        }
        else if (before)
        {
            const std::optional<PDFObjectReference> layer = before->parseLayerText(item.value(QString::fromLatin1(PDFContentLayerCommands::KEY_LAYER)).toString());
            if (layer)
            {
                layers.push_back(*layer);
                if (type == QLatin1String(PDFContentCommandFactory::TYPE_REORDER_LAYER))
                {
                    facts->reorderedLayers.insert(*layer);
                }
            }
        }

        for (const PDFObjectReference& layer : layers)
        {
            if (std::find(facts->namedLayers.cbegin(), facts->namedLayers.cend(), layer) == facts->namedLayers.cend())
            {
                facts->namedLayers.push_back(layer);
            }
        }
    }

    /// The facts of the layers of a script after the run, which need the session (contract 2): the objects put into a
    /// layer off for the screen, and the pages of the session, whose content uses a layer the script added
    /// \param candidates The nodes the operations added and the nodes assign_layer moved
    static void addLayerFacts(const PDFContentEditSession& session, const std::vector<PDFContentNodeReference>& candidates, ScriptFacts* facts)
    {
        const PDFContentLayersModelPointer layers = session.getLayers();
        if (!layers)
        {
            return;
        }

        // A counted object is no wrapper, no state and no run of a text, and no counted object is above it (a copied
        // group counts once)
        const auto isObject = [](const PDFContentNode& node)
        {
            switch (node.getKind())
            {
                case PDFContentNodeKind::Group:
                case PDFContentNodeKind::TextObject:
                case PDFContentNodeKind::Path:
                case PDFContentNodeKind::Image:
                case PDFContentNodeKind::FormUse:
                case PDFContentNodeKind::Shading:
                    return true;
                default:
                    return false;
            }
        };

        const std::set<PDFContentNodeReference> candidateSet(candidates.cbegin(), candidates.cend());
        std::map<PDFObjectReference, PDFInteger> counts;
        for (const PDFContentNodeReference& reference : candidateSet)
        {
            const PDFContentContainerPointer container = session.getContainer(reference.container);
            const PDFContentNodePointer node = container ? container->getNode(reference.node) : PDFContentNodePointer();
            if (!node || !isObject(*node))
            {
                continue;
            }

            bool hasCountedAncestor = false;
            for (PDFContentNodePointer parent = container->getParent(reference.node); parent && !hasCountedAncestor; parent = container->getParent(parent->getId()))
            {
                hasCountedAncestor = isObject(*parent) && candidateSet.count(PDFContentNodeReference{ reference.container, parent->getId() }) > 0;
            }
            if (hasCountedAncestor)
            {
                continue;
            }

            // R35-3: the one decision of the texts too, by the states the preview draws
            const PDFObjectReference hidingLayer = getHidingLayer(session, reference, facts->drawnLayerStates);
            if (hidingLayer.isValid())
            {
                ++counts[hidingLayer];
            }
        }

        for (const PDFContentLayer& layer : layers->getLayers())
        {
            auto it = counts.find(layer.reference);
            if (it != counts.cend())
            {
                QJsonObject item;
                item.insert(QString::fromLatin1(Tool::HIDDEN_KEY_LAYER), PDFContentLayers::getDisplayName(layer).left(PDFContentMcp::WRITTEN_TEXT_LENGTH));
                item.insert(QString::fromLatin1(Tool::HIDDEN_KEY_COUNT), qint64(it->second));
                facts->objectsInHiddenLayers.append(item);
            }
        }

        // The pages of a new layer: its content can only be in the containers of the session (one count per container)
        std::set<PDFObjectReference> newLayers;
        for (const PDFObjectReference& reference : facts->namedLayers)
        {
            const PDFContentLayer* layer = layers->getLayer(reference);
            if (layer && (!facts->layersBefore || !facts->layersBefore->getLayer(reference)))
            {
                newLayers.insert(reference);
            }
        }
        if (newLayers.empty())
        {
            return;
        }
        for (const PDFContentContainerKey& key : session.getContainerKeys())
        {
            const std::map<PDFObjectReference, PDFInteger> containerCounts = PDFContentLayers::countObjects(&session, key);
            const PDFInteger pageIndex = getPageOfContainer(session, key);
            for (const PDFObjectReference& reference : newLayers)
            {
                auto it = containerCounts.find(reference);
                if (pageIndex >= 0 && it != containerCounts.cend() && it->second > 0)
                {
                    facts->newLayerPages[reference].insert(pageIndex);
                }
            }
        }
    }

    /// What the script did to the layers of the document (contract 2, "layersChanged", "pagesChanged")
    struct LayerChanges
    {
        QJsonArray items;                   ///< DATA_LAYERS_CHANGED
        std::set<PDFInteger> pages;         ///< The pages, whose content uses a layer, whose state the script changed or which it deleted
        QString refusedLayer;               ///< The first such layer, whose change alone reaches more than MAXIMUM_CHANGED_PAGE_COUNT pages
        PDFInteger refusedLayerPageCount = 0;
        bool isIncomplete = false;          ///< The walk reached its limit
        bool isCanceled = false;
    };

    /// The layers a script changed against the document (contract 2): one PDFResourceWalk over the pages of the result
    /// (one visited set, its depth limit and budget), the layers of each owner in the document of the run and in the
    /// result
    static LayerChanges getLayerChanges(const PDFDocument* input, const PDFDocument* output, const PDFContentEditSnapshot& snapshot, const ScriptFacts& facts, const PDFOperationControl* control)
    {
        LayerChanges result;
        const PDFContentLayersModelPointer& after = snapshot.layers;
        const PDFContentLayersModelPointer& before = facts.layersBefore;
        if (facts.namedLayers.empty() || !after || !before)
        {
            return result;
        }

        struct Entry
        {
            PDFObjectReference reference;
            const PDFContentLayer* old = nullptr;
            const PDFContentLayer* now = nullptr;
            QString displayName;
            bool hasEffect = false;         ///< The state on / print / export changed, or the layer was deleted
        };

        std::vector<Entry> entries;
        std::set<PDFObjectReference> existingLayers;
        for (const PDFObjectReference& reference : facts.namedLayers)
        {
            Entry entry;
            entry.reference = reference;
            entry.old = before->getLayer(reference);
            entry.now = after->isDeleted(reference) ? nullptr : after->getLayer(reference);
            if (!entry.old && !entry.now)
            {
                continue;       // Added and deleted by the same script: nothing is written
            }
            if (entry.old && entry.now && *entry.old == *entry.now && !facts.reorderedLayers.count(reference))
            {
                continue;       // As it was before
            }

            entry.hasEffect = entry.old && (!entry.now || entry.old->isOn != entry.now->isOn || entry.old->printState != entry.now->printState ||
                                            entry.old->exportState != entry.now->exportState);
            if (entry.old)
            {
                existingLayers.insert(reference);
            }
            entry.displayName = PDFContentLayers::getDisplayName(entry.now ? *entry.now : *entry.old);
            entries.push_back(std::move(entry));
        }

        // The pages, whose content uses an existing layer: in the document of the run or in the result (a deleted
        // group is a neutral membership dictionary in the result, an assigned object is only in the result)
        std::map<PDFObjectReference, std::set<PDFInteger>> pagesOfLayers;
        if (!existingLayers.empty())
        {
            std::set<PDFObjectReference> goneLayers;
            for (const auto& item : after->getDeletedLayers())
            {
                goneLayers.insert(item.first);
            }

            std::vector<PDFInteger> allPages;
            const PDFInteger pageCount = PDFInteger(output->getCatalog()->getPageCount());
            for (PDFInteger i = 0; i < pageCount; ++i)
            {
                allPages.push_back(i);
            }

            // R35-4: everything the image of a page draws through a layer - the content, the forms and the cells it
            // reaches, the annotations (their /OC and the layers inside of their appearance streams), the glyph
            // procedures of Type 3 fonts and the groups of soft masks: every owner of the one walk
            PDFResourceWalk::Options walkOptions;
            walkOptions.includeAnnotations = true;
            const PDFResourceWalkResult walk = PDFResourceWalk::walk(output, allPages, walkOptions, control);
            if (walk.isCanceled || PDFOperationControl::isOperationCanceled(control))
            {
                result.isCanceled = true;
                return result;
            }
            result.isIncomplete = walk.isLimitReached;

            for (size_t i = 0; i < walk.nodes.size(); ++i)
            {
                const PDFResourceWalkNode& node = walk.nodes[i];
                std::vector<PDFObjectReference> used;
                for (const PDFObjectReference& group : getUsedGroupsOfOwner(input, output, node, goneLayers))
                {
                    if (existingLayers.count(group))
                    {
                        used.push_back(group);
                    }
                }
                if (used.empty())
                {
                    continue;
                }

                // A page is its own page; any other owner (a form, a cell, an appearance stream, a Type 3 font, the group
                // of a soft mask) is asked for its pages only when it uses such a layer
                const std::vector<PDFInteger> pages = (node.kind == PDFResourceOwnerKind::Page) ? std::vector<PDFInteger>({ node.pageIndex }) : walk.getPageIndices(i);
                for (const PDFObjectReference& group : used)
                {
                    pagesOfLayers[group].insert(pages.cbegin(), pages.cend());
                }
            }
        }

        // Keep both branches as references. A temporary empty set in the
        // conditional would copy the entire page set for every changed layer.
        const std::set<PDFInteger> noPages;
        for (const Entry& entry : entries)
        {
            const auto& pageMap = entry.old ? pagesOfLayers : facts.newLayerPages;
            const auto it = pageMap.find(entry.reference);
            const auto& pages = it != pageMap.end() ? it->second : noPages;

            QJsonObject item;
            item.insert(QString::fromLatin1(Tool::LAYER_KEY_NAME), entry.displayName.left(PDFContentLayersModel::MAXIMUM_NAME_LENGTH));
            item.insert(QString::fromLatin1(Tool::LAYER_KEY_CHANGE), QString::fromLatin1(!entry.old ? Tool::LAYER_CHANGE_ADDED : (!entry.now ? Tool::LAYER_CHANGE_DELETED : Tool::LAYER_CHANGE_CHANGED)));
            if (entry.now)
            {
                const auto addState = [&item, &entry](const char* key, const QJsonValue& from, const QJsonValue& to)
                {
                    if (!entry.old || from != to)
                    {
                        QJsonObject state;
                        if (entry.old)
                        {
                            state.insert(QString::fromLatin1(Tool::STATE_KEY_FROM), from);
                        }
                        state.insert(QString::fromLatin1(Tool::STATE_KEY_TO), to);
                        item.insert(QString::fromLatin1(key), state);
                    }
                };
                const PDFContentLayer& old = entry.old ? *entry.old : *entry.now;
                addState(Tool::LAYER_KEY_ON, old.isOn, entry.now->isOn);
                addState(Tool::LAYER_KEY_PRINT, getUsageStateText(old.printState), getUsageStateText(entry.now->printState));
                addState(Tool::LAYER_KEY_EXPORT, getUsageStateText(old.exportState), getUsageStateText(entry.now->exportState));
            }
            item.insert(QString::fromLatin1(Tool::LAYER_KEY_PAGES), qint64(pages.size()));
            result.items.append(item);

            if (entry.hasEffect)
            {
                result.pages.insert(pages.cbegin(), pages.cend());
                if (result.refusedLayer.isEmpty() && pages.size() > size_t(PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT))
                {
                    result.refusedLayer = entry.displayName;
                    result.refusedLayerPageCount = PDFInteger(pages.size());
                }
            }
        }

        return result;
    }

    /// Replays a script in a session of its own (a local object of this function and of this
    /// thread; only its synchronous functions are used) and gives the snapshot of its work.
    /// \param withoutEffect Gets the operations, which changed nothing: [ { index, type } ]
    /// \param facts Gets what the operations did (stage E6)
    /// \returns the result of a run, which cannot go on (Failed, Stopped); no value on success
    static std::optional<PDFDocumentToolResult> replayScript(const PDFDocumentToolContext& context,
                                                              const QString& operations,
                                                              const PDFOperationControl* control,
                                                              PDFContentEditSnapshotPointer* snapshot,
                                                              QJsonArray* withoutEffect,
                                                              ScriptFacts* facts)
    {
        const PDFDocumentToolInputDocument& input = context.documents.front();
        const PDFInteger pageCount = PDFInteger(input.document->getCatalog()->getPageCount());

        std::vector<QString> errors;
        const std::optional<PDFContentScript> script = PDFContentJson::readScript(operations, &errors);
        if (!script)
        {
            return createScriptFailure(errors, Tool::tr("The operations cannot be read."));
        }

        PDFContentEditSession session(input.document, context.cms, nullptr);

        // Stage E6 (pdfcontentmcp.h, contract 3): the files of the run, named by their index ("image": i)
        std::vector<QByteArray> files;
        files.reserve(context.images.size());
        for (const PDFDocumentToolInputImage& image : context.images)
        {
            files.push_back(image.data);
        }
        session.setScriptFiles(std::move(files));

        // Stage E4: the layers model (only /OCProperties is read), so an operation can name a layer
        if (!session.loadLayers(control))
        {
            return PDFDocumentToolResult::createStopped();
        }

        // Stage E5: the structure model, when the script has a structure command - its JSON form names the tags of
        // the document ("tag:<number>"), which only the model can resolve (pdfcontentcommands_structure.h, contract 11);
        // stage E6: also when the script gives the revision of the structure
        for (const QJsonObject& item : script->items)
        {
            if (script->structureRevision || PDFContentStructureCommands::isStructureCommandType(item.value(QString::fromLatin1(PDFContentJson::KEY_TYPE)).toString()))
            {
                if (!session.loadStructure(control))
                {
                    return PDFDocumentToolResult::createStopped();
                }
                break;
            }
        }

        // The pages the script names by their revisions are the pages it can touch: each one is
        // loaded with its forms, as the mode list loads it, and its revision is compared (RE-15).
        // The revision covers the page and every form an identifier of the page can name: a form
        // rewritten since the listing makes the identifiers of its nodes name other nodes, though
        // nothing of the page itself has changed. An identifier of a node of any other page finds
        // no container and the operation is refused.
        //
        // The revision is computed over the containers of a session, which holds the page alone,
        // exactly as the mode list computes it (a session of one page): which forms the walk of
        // loadPage loads depends on what the session holds already. The limits, which cut that
        // walk, are MAXIMUM_FORM_COUNT forms of the page (the first ones in the order of the walk)
        // and the nesting of the session (a session remembers the first content, which names a
        // form, and its nesting decides, whether the form can be loaded). A page loaded after
        // another one would see the forms the other page has loaded beyond these limits, or miss
        // a form the other page reached too deep - its revision would differ from the listed one
        // on an unchanged document. When the walk is cut, the revision covers the page and the
        // forms the walk has loaded, on both sides the same. Each page is loaded into the
        // session of the script and compared there - the same revision unless such a limit cut
        // the walk (the first page always: the session holds nothing yet). Only a page, whose
        // revision differs there, is loaded once more in a session of its own, which is released
        // after the comparison: equal hashes mean the same containers with the same content, so
        // the session of the script never accepts a page the session of the page alone refuses.
        bool isSessionEmpty = true;
        for (const auto& revision : script->revisions)
        {
            const QString path = QStringLiteral("operations.%1.%2").arg(QString::fromLatin1(PDFContentJson::KEY_REVISIONS)).arg(revision.first);
            if (revision.first < 1 || revision.first > pageCount)
            {
                return PDFDocumentToolResult::createFailed(QStringLiteral("%1: %2").arg(path, Tool::tr("The page %1 does not exist.").arg(revision.first)));
            }

            const bool isComparedInEmptySession = isSessionEmpty;
            isSessionEmpty = false;

            QString errorText;
            if (!loadPage(&session, revision.first - 1, control, &errorText))
            {
                return createLoadFailure(control, path, errorText);
            }

            // Stage E6: the cells of the patterns, so that an operation can name their nodes; the revision hashes the
            // pattern streams of the document and walks the loaded cells for the cells inside of them (R33-11)
            if (!loadPatternCells(&session, revision.first - 1, control))
            {
                return PDFDocumentToolResult::createStopped();
            }
            QByteArray currentRevision = PDFContentJson::getPageRevision(&session, revision.first - 1);

            if (!isComparedInEmptySession && currentRevision != revision.second)
            {
                PDFContentEditSession pageSession(input.document, context.cms, nullptr);
                if (!loadPage(&pageSession, revision.first - 1, control, &errorText))
                {
                    return createLoadFailure(control, path, errorText);
                }

                // R33-11: the revision walks the loaded cells too - loaded as the listing loads them
                if (!loadPatternCells(&pageSession, revision.first - 1, control))
                {
                    return PDFDocumentToolResult::createStopped();
                }
                currentRevision = PDFContentJson::getPageRevision(&pageSession, revision.first - 1);
            }

            if (currentRevision.isEmpty() || currentRevision != revision.second)
            {
                PDFDocumentToolResult result = PDFDocumentToolResult::createFailed(Tool::tr("The document changed in the meantime."));
                result.data.insert(QStringLiteral("changedPage"), qint64(revision.first));
                return result;
            }
        }

        // Stage E6 (pdfcontentmcp.h, contract 2, check 8): the revisions of the layers and of the structure
        if (script->layersRevision && *script->layersRevision != PDFContentMcp::getLayersRevision(session.getLayers().get()))
        {
            PDFDocumentToolResult result = PDFDocumentToolResult::createFailed(Tool::tr("The layers of the document changed in the meantime."));
            result.data.insert(QString::fromLatin1(Tool::DATA_CHANGED_SECTION), QString::fromLatin1(Tool::SECTION_LAYERS));
            return result;
        }
        if (script->structureRevision && *script->structureRevision != PDFContentMcp::getStructureRevision(session.getStructure().get()))
        {
            PDFDocumentToolResult result = PDFDocumentToolResult::createFailed(Tool::tr("The tags of the document changed in the meantime."));
            result.data.insert(QString::fromLatin1(Tool::DATA_CHANGED_SECTION), QString::fromLatin1(Tool::SECTION_STRUCTURE));
            return result;
        }

        std::vector<WrittenText> writtenTexts;
        std::map<QString, qint64> operationCounts;
        std::vector<PDFContentNodeReference> touchedNodes;          // Added or changed by an executed operation, each once
        std::set<PDFContentNodeReference> touchedNodeSet;
        std::vector<PDFContentNodeReference> layerCandidates;       // Added, or moved by assign_layer
        facts->layersBefore = session.getLayers();
        const bool hasStructureTree = !PDFContentMcp::getStructureRevision(session.getStructure().get()).isEmpty();
        session.clearScriptNames();
        for (size_t i = 0; i < script->items.size(); ++i)
        {
            if (PDFOperationControl::isOperationCanceled(control))
            {
                return PDFDocumentToolResult::createStopped();
            }

            const QJsonObject& item = script->items[i];
            const QString path = QStringLiteral("operations.%1[%2]").arg(QString::fromLatin1(PDFContentJson::KEY_ITEMS)).arg(i);
            const QString type = item.value(QString::fromLatin1(PDFContentJson::KEY_TYPE)).toString();

            errors.clear();
            const PDFContentCommandPointer command = PDFContentCommandFactory::fromJson(item, &session, path, &errors);
            if (!command)
            {
                return createScriptFailure(errors, QStringLiteral("%1: %2").arg(path, Tool::tr("The operation cannot be read.")));
            }

            // Stage E6 (contract 2, check 9): an existing layer or tag is named only with the revision of its section
            const QString revisionError = getModelRevisionError(item, path, *script, hasStructureTree);
            if (!revisionError.isEmpty())
            {
                return PDFDocumentToolResult::createFailed(revisionError);
            }

            // Stage E6 (contract 3): a font family the system does not have is substituted and reported
            const QString fontFamily = item.value(QStringLiteral("fontFamily")).toString();
            if (!fontFamily.isEmpty() && !QFontDatabase::hasFamily(fontFamily))
            {
                QJsonObject font;
                font.insert(QStringLiteral("index"), qint64(i));
                font.insert(QStringLiteral("family"), fontFamily.left(PDFContentMcp::MAXIMUM_FAMILY_LENGTH));
                facts->fontsNotInstalled.append(font);
            }

            // The node a text operation (or set_glyph_unicode) writes into, named before the operation runs
            const bool isText = isTextOperation(type);
            const bool isGlyphUnicode = type == QLatin1String(PDFContentCommandFactory::TYPE_SET_GLYPH_UNICODE);
            const PDFContentNodeReference textNode = ((isText || isGlyphUnicode) && item.contains(QString::fromLatin1(PDFContentJson::KEY_ID)))
                                                         ? PDFContentJson::readNodeId(item.value(QString::fromLatin1(PDFContentJson::KEY_ID)).toString(), &session, nullptr)
                                                         : PDFContentNodeReference();
            const PDFContentLayersModelPointer layersBeforeOperation = session.getLayers();

            QString errorText;
            if (!session.execute(command, &errorText))
            {
                if (!command->isRefusedAsUnchanged())
                {
                    return PDFDocumentToolResult::createFailed(QStringLiteral("%1: %2").arg(path, errorText));
                }

                // The model is what the operation asks for already (owner 2026-11-26): a success
                // without an effect. Nothing was changed and nothing was added, so a name of
                // "as" names nothing; the script goes on and the result lists the operation.
                QJsonObject operation;
                operation.insert(QStringLiteral("index"), qint64(i));
                operation.insert(QString::fromLatin1(PDFContentJson::KEY_TYPE), item.value(QString::fromLatin1(PDFContentJson::KEY_TYPE)).toString());
                withoutEffect->append(operation);
                continue;
            }

            const QJsonValue name = item.value(QString::fromLatin1(PDFContentJson::KEY_AS));
            if (name.isString())
            {
                const std::vector<PDFContentNodeReference>& addedNodes = command->getChange().addedNodes;
                if (addedNodes.empty())
                {
                    return PDFDocumentToolResult::createFailed(QStringLiteral("%1.%2: %3").arg(path, QString::fromLatin1(PDFContentJson::KEY_AS), Tool::tr("The operation adds no object, which could get a name.")));
                }
                session.setScriptName(name.toString(), addedNodes.front());
            }

            // Stage E6 (contract 2): the operations, which ran, by their type; the strings they wrote; the nodes they
            // added or changed
            ++operationCounts[type];
            const PDFContentChange& change = command->getChange();
            for (const std::vector<PDFContentNodeReference>* nodes : { &change.addedNodes, &change.changedNodes })
            {
                for (const PDFContentNodeReference& reference : *nodes)
                {
                    if (touchedNodeSet.insert(reference).second)
                    {
                        touchedNodes.push_back(reference);
                    }
                }
            }
            layerCandidates.insert(layerCandidates.end(), change.addedNodes.cbegin(), change.addedNodes.cend());
            if (type == QLatin1String(PDFContentCommandFactory::TYPE_ASSIGN_LAYER))
            {
                layerCandidates.insert(layerCandidates.end(), change.changedNodes.cbegin(), change.changedNodes.cend());
            }
            if (isLayerOperation(type))
            {
                addNamedLayers(type, item, layersBeforeOperation, session.getLayers(), facts);
            }

            if (isText)
            {
                // The text object: the one the operation names, else the first text object it added
                PDFContentNodeReference node = getTextObject(session, textNode);
                for (auto it = change.addedNodes.cbegin(); !node.isValid() && it != change.addedNodes.cend(); ++it)
                {
                    const PDFContentContainerPointer container = session.getContainer(it->container);
                    const PDFContentNodePointer added = container ? container->getNode(it->node) : PDFContentNodePointer();
                    if (added && added->getKind() == PDFContentNodeKind::TextObject)
                    {
                        node = *it;
                    }
                }

                const QJsonValue parts = item.value(QStringLiteral("parts"));
                const bool isReplacement = type == QLatin1String(PDFContentCommandFactory::TYPE_REPLACE_TEXT) || parts.isArray();
                if (isReplacement)
                {
                    // R34-12: a replacement lists the whole text of its text object after the operation, once; an
                    // operation, which only removes text, writes no item
                    bool isInserting = !item.value(QStringLiteral("text")).toString().isEmpty();
                    for (const QJsonValueConstRef part : parts.toArray())
                    {
                        isInserting = isInserting || !part.toObject().value(QStringLiteral("text")).toString().isEmpty();
                    }

                    const PDFContentContainerPointer container = node.isValid() ? session.getContainer(node.container) : PDFContentContainerPointer();
                    const PDFContentNodePointer textObject = container ? container->getNode(node.node) : PDFContentNodePointer();
                    if (isInserting && textObject)
                    {
                        bool isTruncated = false;
                        writtenTexts.push_back(WrittenText{ Tool::TEXT_KIND_TEXT, node, PDFContentJson::getNodeText(*textObject, &isTruncated) });
                    }
                }
                else
                {
                    writtenTexts.push_back(WrittenText{ Tool::TEXT_KIND_TEXT, node, item.value(QStringLiteral("text")).toString() });
                }
            }
            else
            {
                addOperationStrings(type, item, textNode, &writtenTexts);
            }
        }

        for (const auto& count : operationCounts)
        {
            facts->operationCounts.insert(count.first, count.second);
        }

        // R35-3: what the image of a page draws is judged by the states the preview draws (the tab, given as plain
        // values; without a tab the default configuration after the run)
        facts->drawnLayerStates = getDrawnLayerStatesOfSession(input.document.data(), facts->layersBefore.get(), session.getLayers().get(), context.rendering.layerStates);

        std::optional<PDFDocumentToolResult> textFailure = addWrittenTexts(session, writtenTexts, touchedNodes, facts);
        if (textFailure)
        {
            return textFailure;
        }
        addLayerFacts(session, layerCandidates, facts);

        *snapshot = session.createSnapshot();
        session.clearScriptNames();
        return std::nullopt;
    }
};

QString PDFDocumentToolContent::getId() const
{
    return QString::fromLatin1(TOOL_ID);
}

PDFDocumentToolParameterDefinitions PDFDocumentToolContent::getParameters() const
{
    using Definition = PDFDocumentToolParameterDefinition;

    PDFDocumentToolParameterDefinitions definitions;

    std::vector<PDFDocumentToolParameterOption> modes;
    modes.push_back({ QString::fromLatin1(MODE_APPLY), QT_TR_NOOP("Apply"), QT_TR_NOOP("The operations change the content of the pages") });
    modes.push_back({ QString::fromLatin1(MODE_LIST), QT_TR_NOOP("List"), QT_TR_NOOP("The objects of the content of the pages as data; nothing is changed") });
    definitions.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_MODE), QT_TR_NOOP("Mode"), QT_TR_NOOP("What is done with the content of the pages"), std::move(modes), QString::fromLatin1(MODE_APPLY)));

    // The work of the panels: a value, never stored and never in the schema of MCP
    definitions.push_back(Definition::createValue(tr, QString::fromLatin1(PARAMETER_SESSION), QT_TR_NOOP("Changes"), QT_TR_NOOP("The changes made in the editor"),
                                                  QVariant::fromValue(PDFContentEditSnapshotPointer())));

    // The script of an assistant (KE.8; pdfcontentmcp.h, contract 2): every rule of a script holds for every caller
    definitions.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_OPERATIONS), QT_TR_NOOP("Operations"),
                                                   QT_TR_NOOP("The script of the mode apply: a JSON object {\"revisions\": {...}, \"items\": [...]} written as text. The reference of the tool lists every operation."),
                                                   QString()).setStructuredData(true).setMaximumLength(MAXIMUM_OPERATIONS_LENGTH).setStored(false));

    // The tool has no parameter for the files of the images: their bytes come in PDFDocumentToolContext::images
    // (pdfcontentmcp.h, contract 3)

    definitions.push_back(Definition::createPageSelection(tr, QString::fromLatin1(PARAMETER_PAGES), QT_TR_NOOP("Pages"), QT_TR_NOOP("Pages, whose content is listed; at most 20 pages a call")).setStored(false));
    definitions.push_back(Definition::createInteger(tr, QString::fromLatin1(PARAMETER_DEPTH), QT_TR_NOOP("Depth"), QT_TR_NOOP("How deep the objects inside of groups, texts and forms are listed"),
                                                    PDFContentJson::DEFAULT_LIST_DEPTH, 1, PDFContentJson::MAXIMUM_LIST_DEPTH).setStored(false));
    definitions.push_back(Definition::createInteger(tr, QString::fromLatin1(PARAMETER_OFFSET), QT_TR_NOOP("Offset"), QT_TR_NOOP("Number of the objects of the first listed page to skip: the value nextOffset of the previous call"),
                                                    0, 0, Definition::MAXIMUM_SAFE_INTEGER).setStored(false));
    definitions.push_back(Definition::createInteger(tr, QString::fromLatin1(PARAMETER_MAXIMUM_OBJECTS), QT_TR_NOOP("Maximum objects"), QT_TR_NOOP("Most objects listed by the call"),
                                                    PDFContentJson::DEFAULT_LIST_OBJECT_COUNT, 1, PDFContentJson::MAXIMUM_LIST_OBJECT_COUNT).setStored(false));

    // Stage E6 (pdfcontentmcp.h, contract 1): the section of the mode list and the element of the section structure
    std::vector<PDFDocumentToolParameterOption> sections;
    sections.push_back({ QString::fromLatin1(SECTION_PAGES), QT_TR_NOOP("Pages"), QT_TR_NOOP("The objects of the pages") });
    sections.push_back({ QString::fromLatin1(SECTION_LAYERS), QT_TR_NOOP("Layers"), QT_TR_NOOP("The layers of the document") });
    sections.push_back({ QString::fromLatin1(SECTION_STRUCTURE), QT_TR_NOOP("Structure"), QT_TR_NOOP("The tags of the document") });
    definitions.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_SECTION), QT_TR_NOOP("Section"),
                                                 QT_TR_NOOP("What the mode list lists: pages (the objects of the pages), layers (the layers of the document) or structure (the tags of the document)."),
                                                 std::move(sections), QString::fromLatin1(SECTION_PAGES)).setStored(false));
    definitions.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_PARENT), QT_TR_NOOP("Parent tag"),
                                                   QT_TR_NOOP("The tag whose children the section structure lists: root or the identifier of a tag (tag:12)."),
                                                   QString()).setMaximumLength(MAXIMUM_PARENT_LENGTH).setStored(false));

    // The pages left out after an error of writing: no page by default
    PDFDocumentToolPageSelection noPage;
    noPage.isNone = true;
    definitions.push_back(Definition::createPageSelection(tr, QString::fromLatin1(PARAMETER_SKIP_PAGES), QT_TR_NOOP("Skipped pages"), QT_TR_NOOP("Pages, which are not written"), noPage).setPanelOnly(true).setStored(false));

    // The options of the display of the editor (the menu View, the cards
    // Grid and units and Preview, the left panel): the last values of the tool, given only by
    // the panels and never in MCP; apply and list do not read them
    PDFDocumentToolParameterDefinitions options;
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SHOW_RULERS), QT_TR_NOOP("Rulers"), QT_TR_NOOP("The rulers along the canvas are shown"), false));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SHOW_GRID), QT_TR_NOOP("Grid"), QT_TR_NOOP("The grid is shown on the canvas"), false));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SHOW_GUIDES), QT_TR_NOOP("Guides"), QT_TR_NOOP("The guides are shown on the canvas"), true));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SHOW_CLIPPING_PATHS), QT_TR_NOOP("Clipping paths"), QT_TR_NOOP("The outlines of the clipping paths are shown on the canvas"), false));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SHOW_INVISIBLE_TEXT), QT_TR_NOOP("Invisible text"), QT_TR_NOOP("The baselines of invisible text are shown on the canvas"), false));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SHOW_ANNOTATIONS), QT_TR_NOOP("Annotations and fields"), QT_TR_NOOP("The annotations and form fields are shown dimmed under the canvas"), true));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SHOW_READING_ORDER), QT_TR_NOOP("Reading order"), QT_TR_NOOP("The reading order of the tagged content is shown on the canvas"), false));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SNAP_TO_OBJECTS), QT_TR_NOOP("Snap to objects"), QT_TR_NOOP("A moved object snaps to the edges and centers of other objects"), true));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SNAP_TO_GRID), QT_TR_NOOP("Snap to the grid"), QT_TR_NOOP("A moved object snaps to the grid"), true));

    std::vector<PDFDocumentToolParameterOption> units;
    units.push_back({ QString::fromLatin1(UNITS_POINTS), QT_TR_NOOP("Points") });
    units.push_back({ QString::fromLatin1(UNITS_MILLIMETERS), QT_TR_NOOP("Millimeters") });
    units.push_back({ QString::fromLatin1(UNITS_INCHES), QT_TR_NOOP("Inches") });
    options.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_UNITS), QT_TR_NOOP("Units"), QT_TR_NOOP("The units of the rulers and of the fields of the cards"), std::move(units), QString::fromLatin1(UNITS_POINTS)));
    options.push_back(Definition::createReal(tr, QString::fromLatin1(PARAMETER_GRID_SPACING), QT_TR_NOOP("Grid spacing"), QT_TR_NOOP("The distance of the lines of the grid in points"), 36.0, MINIMUM_GRID_SPACING, MAXIMUM_GRID_SPACING));

    std::vector<PDFDocumentToolParameterOption> origins;
    origins.push_back({ QString::fromLatin1(GRID_ORIGIN_BOTTOM_LEFT), QT_TR_NOOP("Bottom left") });
    origins.push_back({ QString::fromLatin1(GRID_ORIGIN_TOP_LEFT), QT_TR_NOOP("Top left") });
    options.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_GRID_ORIGIN), QT_TR_NOOP("Origin"), QT_TR_NOOP("The corner of the page, from which the rulers and the grid are measured"), std::move(origins), QString::fromLatin1(GRID_ORIGIN_BOTTOM_LEFT)));

    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_PREVIEW_OVERPRINT), QT_TR_NOOP("Simulate overprint"), QT_TR_NOOP("The preview simulates overprint"), true));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_PREVIEW_ANNOTATIONS), QT_TR_NOOP("Show annotations and fields"), QT_TR_NOOP("The preview shows the annotations and form fields"), true));
    options.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_PREVIEW_PAPER_COLOR), QT_TR_NOOP("Paper color"), QT_TR_NOOP("The color of the paper of the preview as #rrggbb"), QStringLiteral("#ffffff")).setPanelOnly(true).setMaximumLength(9));
    options.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_LEFT_TAB), QT_TR_NOOP("Left panel tab"), QT_TR_NOOP("The tab of the left panel shown when the tool opens"), QStringLiteral("objects")).setPanelOnly(true).setMaximumLength(64));

    // Stage E3: the snapping to the guides and the appearance of the next shape (the frames
    // -grid-rulers, -menus-shape); the panels write and read the colors and the dash as texts
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_SNAP_TO_GUIDES), QT_TR_NOOP("Snap to guides"), QT_TR_NOOP("A moved object snaps to the guides"), true));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_FILL), QT_TR_NOOP("Fill of the next shape"), QT_TR_NOOP("A new shape is filled"), false));
    options.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_FILL_COLOR), QT_TR_NOOP("Fill color of the next shape"), QT_TR_NOOP("The fill color of a new shape"),
                                               QString::fromLatin1(NEXT_SHAPE_DEFAULT_FILL_COLOR)).setMaximumLength(MAXIMUM_NEXT_SHAPE_TEXT_LENGTH));
    options.push_back(Definition::createBool(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_STROKE), QT_TR_NOOP("Stroke of the next shape"), QT_TR_NOOP("A new shape is stroked"), true));
    options.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_STROKE_COLOR), QT_TR_NOOP("Stroke color of the next shape"), QT_TR_NOOP("The stroke color of a new shape"),
                                               QString::fromLatin1(NEXT_SHAPE_DEFAULT_STROKE_COLOR)).setMaximumLength(MAXIMUM_NEXT_SHAPE_TEXT_LENGTH));
    options.push_back(Definition::createReal(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_LINE_WIDTH), QT_TR_NOOP("Line width of the next shape"), QT_TR_NOOP("The line width of a new shape in points"), 1.0, 0.0, MAXIMUM_NEXT_SHAPE_LINE_WIDTH));
    options.push_back(Definition::createString(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_DASH), QT_TR_NOOP("Dash of the next shape"), QT_TR_NOOP("The lengths of the dashes and gaps of a new shape in points; empty for a solid line"),
                                               QString()).setMaximumLength(MAXIMUM_NEXT_SHAPE_TEXT_LENGTH));
    options.push_back(Definition::createInteger(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_LINE_CAP), QT_TR_NOOP("Line cap of the next shape"), QT_TR_NOOP("The line cap of a new shape: 0 butt, 1 round, 2 square"), 0, 0, 2));
    options.push_back(Definition::createInteger(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_LINE_JOIN), QT_TR_NOOP("Line join of the next shape"), QT_TR_NOOP("The line join of a new shape: 0 miter, 1 round, 2 bevel"), 0, 0, 2));
    options.push_back(Definition::createReal(tr, QString::fromLatin1(PARAMETER_NEXT_SHAPE_MITER_LIMIT), QT_TR_NOOP("Miter limit of the next shape"), QT_TR_NOOP("The miter limit of a new shape"), 10.0, 1.0, MAXIMUM_NEXT_SHAPE_MITER_LIMIT));

    for (Definition& option : options)
    {
        definitions.push_back(std::move(option.setStored(true).setPanelOnly(true).setMcpExcluded(true)));
    }

    return definitions;
}

std::map<PDFObjectReference, OCState> PDFDocumentToolContent::getDrawnLayerStates(const std::map<PDFObjectReference, OCState>& before,
                                                                                  const std::map<PDFObjectReference, OCState>& after,
                                                                                  const std::map<PDFObjectReference, OCState>& tabStates)
{
    std::map<PDFObjectReference, OCState> states;
    for (const auto& [group, state] : after)
    {
        auto beforeIt = before.find(group);
        auto tabIt = tabStates.find(group);
        const OCState stateBefore = beforeIt != before.cend() ? beforeIt->second : OCState::Unknown;
        states[group] = (tabIt != tabStates.cend() && beforeIt != before.cend() && stateBefore == state) ? tabIt->second : state;
    }
    return states;
}

std::map<PDFObjectReference, OCState> PDFDocumentToolContent::getDrawnLayerStates(const PDFDocument* input, const PDFDocument* output, const std::map<PDFObjectReference, OCState>& tabStates)
{
    if (!input || !output)
    {
        return std::map<PDFObjectReference, OCState>();
    }

    const PDFOptionalContentActivity before(input, OCUsage::View, nullptr);
    const PDFOptionalContentActivity after(output, OCUsage::View, nullptr);
    return getDrawnLayerStates(before.getStates(), after.getStates(), tabStates);
}

PDFDocumentToolResultKind PDFDocumentToolContent::getResultKind(const QVariantMap& parameters) const
{
    // list only reads; apply changes the document
    return PDFDocumentToolContentHelper::isList(parameters) ? PDFDocumentToolResultKind::Analysis : PDFDocumentToolResultKind::ChangeDocument;
}

PDFDocumentToolPreselectedResult PDFDocumentToolContent::getPreselectedResult(const QVariantMap& parameters) const
{
    // list is an analysis (no document); apply keeps the value of the row of the catalog (Keep)
    return PDFDocumentToolExtendedData::getDefaultPreselectedResult(getResultKind(parameters));
}

PDFDocumentToolSignatureImpact PDFDocumentToolContent::getSignatureImpact(const QVariantMap& parameters) const
{
    // list writes nothing; apply is an incremental update of a signed file (QE.3, the row of the catalog)
    return PDFDocumentToolExtendedData::getDefaultSignatureImpact(getResultKind(parameters));
}

bool PDFDocumentToolContent::isPageChange(const QVariantMap& parameters) const
{
    return !PDFDocumentToolContentHelper::isList(parameters) && PDFDocumentTool::isPageChange(parameters);
}

std::vector<PDFSecurityHandler::Permission> PDFDocumentToolContent::getRequiredPermissions(const QVariantMap& parameters) const
{
    if (PDFDocumentToolContentHelper::isList(parameters))
    {
        // The listing gives the text of the pages: ISO 32000-2, Table 22, bit 5 "copy or otherwise
        // extract text and graphics from the document" (as Extract Text does)
        return { PDFSecurityHandler::Permission::CopyContent };
    }

    // Bit 4 "modify the contents of the document": the row of the catalog
    return PDFDocumentTool::getRequiredPermissions(parameters);
}

std::vector<PDFDocumentToolParameterError> PDFDocumentToolContent::checkGivenParameters(const QVariantMap& given) const
{
    using Helper = PDFDocumentToolContentHelper;

    std::vector<PDFDocumentToolParameterError> errors = PDFDocumentTool::checkGivenParameters(given);

    const QString sessionParameter = QString::fromLatin1(PARAMETER_SESSION);
    const QString operationsParameter = QString::fromLatin1(PARAMETER_OPERATIONS);
    const bool hasSnapshot = Helper::getSnapshot(given) != nullptr;
    const bool hasOperations = !Helper::getOperations(given).isEmpty();

    if (Helper::isList(given))
    {
        // A value of the other mode would be silently ignored
        QStringList ignored;
        if (hasSnapshot)
        {
            ignored << sessionParameter;
        }
        if (hasOperations)
        {
            ignored << operationsParameter;
        }
        if (given.contains(QString::fromLatin1(PARAMETER_SKIP_PAGES)))
        {
            ignored << QString::fromLatin1(PARAMETER_SKIP_PAGES);
        }
        for (const QString& parameter : std::as_const(ignored))
        {
            errors.push_back({ parameter, tr("The parameter “%1” is used only by the mode apply.").arg(parameter) });
        }

        // Stage E6 (pdfcontentmcp.h, contract 1): a parameter of another section would be silently ignored too.
        // offset and maximumObjects are the window of every section.
        const QString section = given.value(QString::fromLatin1(PARAMETER_SECTION), QString::fromLatin1(SECTION_PAGES)).toString();
        const bool isPages = section == QLatin1String(SECTION_PAGES);
        const bool isStructure = section == QLatin1String(SECTION_STRUCTURE);
        const std::pair<const char*, std::pair<bool, QString>> sectionParameters[] = {
            { PARAMETER_PAGES, { isPages, QString::fromLatin1(SECTION_PAGES) } },
            { PARAMETER_DEPTH, { isPages || isStructure, tr("%1 and %2").arg(QString::fromLatin1(SECTION_PAGES), QString::fromLatin1(SECTION_STRUCTURE)) } },
            { PARAMETER_PARENT, { isStructure, QString::fromLatin1(SECTION_STRUCTURE) } }
        };
        for (const auto& item : sectionParameters)
        {
            const QString parameter = QString::fromLatin1(item.first);
            if (!item.second.first && given.contains(parameter))
            {
                errors.push_back({ parameter, tr("The parameter “%1” is used only by the section %2.").arg(parameter, item.second.second) });
            }
        }
        return errors;
    }

    for (const char* name : { PARAMETER_PAGES, PARAMETER_DEPTH, PARAMETER_OFFSET, PARAMETER_MAXIMUM_OBJECTS, PARAMETER_SECTION, PARAMETER_PARENT })
    {
        const QString parameter = QString::fromLatin1(name);
        if (given.contains(parameter))
        {
            errors.push_back({ parameter, tr("The parameter “%1” is used only by the mode list.").arg(parameter) });
        }
    }

    const QString sourceError = Helper::checkSource(hasSnapshot, hasOperations);
    if (!sourceError.isEmpty())
    {
        errors.push_back({ operationsParameter, sourceError });
    }
    else if (hasOperations)
    {
        std::vector<QString> scriptErrors;
        if (!PDFContentJson::readScript(Helper::getOperations(given), &scriptErrors))
        {
            for (const QString& scriptError : scriptErrors)
            {
                errors.push_back({ operationsParameter, scriptError });
            }
        }
    }

    return errors;
}

std::vector<PDFDocumentToolParameterError> PDFDocumentToolContent::validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const
{
    using Helper = PDFDocumentToolContentHelper;

    std::vector<PDFDocumentToolParameterError> errors = PDFDocumentTool::validate(context, parameters);
    const PDFDocument* document = context.getDocument();
    if (!errors.empty() || !document)
    {
        return errors;
    }

    QString errorText;
    if (Helper::isList(parameters))
    {
        // The pages are a parameter of the section pages only
        if (Helper::getSection(parameters) == QLatin1String(SECTION_PAGES) && !Helper::getListPages(document, parameters, &errorText))
        {
            errors.push_back({ QString::fromLatin1(PARAMETER_PAGES), errorText });
        }
        return errors;
    }

    const QString operationsParameter = QString::fromLatin1(PARAMETER_OPERATIONS);
    const QString operations = Helper::getOperations(parameters);
    const QString sourceError = Helper::checkSource(Helper::getSnapshot(parameters) != nullptr, !operations.isEmpty());
    if (!sourceError.isEmpty())
    {
        errors.push_back({ operationsParameter, sourceError });
        return errors;
    }

    if (!operations.isEmpty())
    {
        std::vector<QString> scriptErrors;
        const std::optional<PDFContentScript> script = PDFContentJson::readScript(operations, &scriptErrors);
        for (const QString& scriptError : scriptErrors)
        {
            errors.push_back({ operationsParameter, scriptError });
        }

        const PDFInteger pageCount = PDFInteger(document->getCatalog()->getPageCount());
        if (script && !script->revisions.empty() && script->revisions.rbegin()->first > pageCount)
        {
            errors.push_back({ operationsParameter, QStringLiteral("operations.%1.%2: %3").arg(QString::fromLatin1(PDFContentJson::KEY_REVISIONS)).arg(script->revisions.rbegin()->first)
                                                        .arg(tr("The page %1 does not exist.").arg(script->revisions.rbegin()->first)) });
        }
    }

    if (!Helper::getSkippedPages(document, parameters, &errorText))
    {
        errors.push_back({ QString::fromLatin1(PARAMETER_SKIP_PAGES), errorText });
    }

    return errors;
}

PDFDocumentToolResult PDFDocumentToolContent::execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    using Helper = PDFDocumentToolContentHelper;

    if (context.documents.empty() || !context.documents.front().document)
    {
        return PDFDocumentToolResult::createFailed(tr("There is no document."));
    }

    const PDFDocumentToolInputDocument& input = context.documents.front();
    const PDFDocument* document = input.document.data();
    QString errorText;

    if (Helper::isList(parameters))
    {
        // Stage E6 (pdfcontentmcp.h, contract 3): the files of a run are for the operations of a script
        if (!context.images.empty())
        {
            return PDFDocumentToolResult::createFailed(tr("The mode list takes no image files."));
        }

        const PDFInteger listOffset = qMax(qint64(0), parameters.value(QString::fromLatin1(PARAMETER_OFFSET), 0).toLongLong());
        const int listMaximum = qBound(1, parameters.value(QString::fromLatin1(PARAMETER_MAXIMUM_OBJECTS), PDFContentJson::DEFAULT_LIST_OBJECT_COUNT).toInt(), PDFContentJson::MAXIMUM_LIST_OBJECT_COUNT);
        const QString section = Helper::getSection(parameters);
        if (section == QLatin1String(SECTION_LAYERS))
        {
            // ---- list, section layers (contract 1): a session reads /OCProperties only ----
            PDFContentEditSession session(input.document, context.cms, nullptr);
            if (!session.loadLayers(control))
            {
                return PDFDocumentToolResult::createStopped();
            }

            PDFDocumentToolResult result;
            result.data.insert(QString::fromLatin1(DATA_LAYERS), PDFContentMcp::writeLayers(&session, listOffset, listMaximum));
            return result;
        }

        if (section == QLatin1String(SECTION_STRUCTURE))
        {
            // ---- list, section structure (contract 1): a subtree of the structure model, a window of it ----
            PDFContentEditSession session(input.document, context.cms, nullptr);
            if (!session.loadStructure(control))
            {
                return PDFDocumentToolResult::createStopped();
            }

            PDFContentMcp::StructureOptions options;
            options.parent = parameters.value(QString::fromLatin1(PARAMETER_PARENT)).toString();
            options.depth = qBound(1, parameters.value(QString::fromLatin1(PARAMETER_DEPTH), PDFContentJson::DEFAULT_LIST_DEPTH).toInt(), PDFContentJson::MAXIMUM_LIST_DEPTH);
            options.offset = listOffset;
            options.maximumElements = listMaximum;
            options.maximumTextLength = PDFContentJson::MAXIMUM_LIST_TEXT_LENGTH;

            QString structureError;
            const QJsonObject structure = PDFContentMcp::writeStructure(&session, options, &structureError);
            if (!structureError.isEmpty())
            {
                return PDFDocumentToolResult::createFailed(structureError);
            }

            PDFDocumentToolResult result;
            result.data.insert(QString::fromLatin1(DATA_STRUCTURE), structure);
            return result;
        }

        // ---- list: the objects of the pages as data; nothing is changed ----
        const std::optional<std::vector<PDFInteger>> pages = Helper::getListPages(document, parameters, &errorText);
        if (!pages)
        {
            return PDFDocumentToolResult::createFailed(errorText);
        }

        PDFContentJson::ListOptions options;
        options.depth = qBound(1, parameters.value(QString::fromLatin1(PARAMETER_DEPTH), PDFContentJson::DEFAULT_LIST_DEPTH).toInt(), PDFContentJson::MAXIMUM_LIST_DEPTH);
        options.offset = qMax(qint64(0), parameters.value(QString::fromLatin1(PARAMETER_OFFSET), 0).toLongLong());

        // The limit of the objects is the limit of the call: the pages share it. A page, which
        // it does not reach, is not listed and the result names it.
        int remainingObjects = qBound(1, parameters.value(QString::fromLatin1(PARAMETER_MAXIMUM_OBJECTS), PDFContentJson::DEFAULT_LIST_OBJECT_COUNT).toInt(), PDFContentJson::MAXIMUM_LIST_OBJECT_COUNT);

        // The same for the texts of the document: the call returns at most
        // MAXIMUM_LIST_TEXT_LENGTH characters of them. A page is started only when the longest
        // texts of one object still fit (so its first object is never cut off by the limit).
        qint64 remainingText = PDFContentJson::MAXIMUM_LIST_TEXT_LENGTH;
        const qint64 longestObjectText = 2 * qint64(PDFContentJson::MAXIMUM_TEXT_LENGTH);

        QJsonArray listedPages;
        QJsonArray notListedPages;
        for (const PDFInteger pageIndex : *pages)
        {
            if (PDFOperationControl::isOperationCanceled(control))
            {
                return PDFDocumentToolResult::createStopped();
            }

            if (remainingObjects <= 0 || remainingText < longestObjectText)
            {
                notListedPages.append(qint64(pageIndex + 1));
                continue;
            }

            // A session of one page: the containers of a page are released before the next one
            PDFContentEditSession session(input.document, context.cms, nullptr);
            if (!Helper::loadPage(&session, pageIndex, control, &errorText))
            {
                if (PDFOperationControl::isOperationCanceled(control))
                {
                    return PDFDocumentToolResult::createStopped();
                }
                return PDFDocumentToolResult::createFailed(tr("Page %1: %2").arg(pageIndex + 1).arg(errorText));
            }

            // Stage E5: with the structure model, the listing names the tag of each object and the reading order of
            // the page (pdfcontentcommands_structure.h, contract 11); stage E6: the layer of each object and the
            // nodes of the cells of the patterns (pdfcontentmcp.h, contract 1)
            if (!session.loadStructure(control) || !session.loadLayers(control) || !Helper::loadPatternCells(&session, pageIndex, control))
            {
                return PDFDocumentToolResult::createStopped();
            }

            options.maximumObjects = remainingObjects;
            options.maximumTextLength = remainingText;
            const QJsonObject page = PDFContentJson::writePage(&session, pageIndex, options);
            const QJsonArray objects = page.value(QStringLiteral("objects")).toArray();
            remainingObjects -= Helper::countListedObjects(objects);
            remainingText -= qMin(remainingText, Helper::countListedText(objects));
            if (page.contains(QStringLiteral("nextOffset")))
            {
                // The page is not listed whole: the call ends here
                remainingObjects = 0;
            }
            listedPages.append(page);

            // The offset belongs to the first page only
            options.offset = 0;
        }

        PDFDocumentToolResult result;
        result.data.insert(QString::fromLatin1(DATA_PAGES), listedPages);
        if (!notListedPages.isEmpty())
        {
            result.data.insert(QString::fromLatin1(DATA_PAGES_NOT_LISTED), notListedPages);
        }
        return result;
    }

    // ---- apply: the snapshot of the panels, or the snapshot of a replayed script ----
    PDFContentEditSnapshotPointer snapshot = Helper::getSnapshot(parameters);
    const QString operations = Helper::getOperations(parameters);
    const QString sourceError = Helper::checkSource(snapshot != nullptr, !operations.isEmpty());
    if (!sourceError.isEmpty())
    {
        return PDFDocumentToolResult::createFailed(sourceError);
    }

    const bool isScript = !operations.isEmpty();
    QJsonArray operationsWithoutEffect;
    Helper::ScriptFacts scriptFacts;
    if (isScript)
    {
        std::optional<PDFDocumentToolResult> failure = Helper::replayScript(context, operations, control, &snapshot, &operationsWithoutEffect, &scriptFacts);
        if (failure)
        {
            return std::move(*failure);
        }
    }

    if (!snapshot || snapshot->isEmpty())
    {
        // Also a script, whose operations all changed nothing: the result lists them
        return Helper::createNothingToDo(operationsWithoutEffect, nullptr);
    }

    const std::optional<std::set<PDFInteger>> skippedPages = Helper::getSkippedPages(document, parameters, &errorText);
    if (!skippedPages)
    {
        return PDFDocumentToolResult::createFailed(errorText);
    }

    PDFContentDocumentWriter::Options options;
    options.skippedPages = *skippedPages;

    PDFDocumentBuilder builder(document);
    const PDFContentWriteResult writeResult = PDFContentDocumentWriter::write(document, *snapshot, &builder, options, control, progress);
    switch (writeResult.status)
    {
        case PDFContentWriteResult::Status::Success:
            break;

        case PDFContentWriteResult::Status::Canceled:
            return PDFDocumentToolResult::createStopped();

        case PDFContentWriteResult::Status::DocumentChanged:
            // RE-15: the document is not the one the changes were made over
            return PDFDocumentToolResult::createFailed(tr("The document changed in the meantime."));

        case PDFContentWriteResult::Status::PageErrors:
        {
            // The errors of the pages go to the caller as data: the editor shows them and offers
            // to skip the page (a new run with skipPages)
            PDFDocumentToolResult result = PDFDocumentToolResult::createFailed(tr("%Ln page(s) cannot be written.", "", int(writeResult.errors.size())));
            result.data.insert(QString::fromLatin1(DATA_PAGE_ERRORS), Helper::createPageErrors(writeResult, *snapshot));
            return result;
        }
    }

    // Stage E4: a replaced object of the document (a font, an object of the layers) and a changed layers model are
    // changes too, also without a changed page
    const bool hasLayerContent = snapshot->layers && !snapshot->layers->getDeletedLayers().empty();
    if (writeResult.pagesChanged.empty() && !writeResult.isStructureChanged && snapshot->replacedObjects.empty() && !hasLayerContent)
    {
        // Nothing was written - also when every change belongs to a skipped page or to a form,
        // which a skipped page uses: the result says, what was left as it is
        return Helper::createNothingToDo(operationsWithoutEffect, &writeResult);
    }

    PDFDocument output;
    ConformanceRemoval conformance;
    try
    {
        output = builder.build();

        // QE.2 (a): the content is not checked against a standard the document declares
        PDFObjectStorage storage = output.getStorage();
        conformance = removeConformanceDeclaration(&storage, &output);
        if (!conformance.kept.isEmpty())
        {
            return createConformanceFailure(conformance.kept);
        }
        if (!conformance.removed.isEmpty())
        {
            output = PDFDocument(std::move(storage), document->getInfo()->version, QByteArray());
        }
    }
    catch (const PDFException& exception)
    {
        return PDFDocumentToolResult::createFailed(exception.getMessage());
    }

    // Stage E4 (pdfcontentcommands_layers.h, contract 6): the content of a layer deleted with its content is removed
    // from the pages, which still name the layer, after the main write; a page, from which it cannot be removed, is an
    // error of the write of that page ("Skip Page N" keeps the page as the main write made it)
    std::vector<PDFInteger> changedPages = writeResult.pagesChanged;
    PDFInteger objectsRemoved = writeResult.objectsRemoved;
    if (hasLayerContent)
    {
        const PDFDocumentPointer written(new PDFDocument(std::move(output)));
        const Helper::LayerContentResult layerContent = Helper::removeLayerContent(document, written, *snapshot, *skippedPages, context.cms, control, progress);
        if (layerContent.isCanceled || PDFOperationControl::isOperationCanceled(control))
        {
            return PDFDocumentToolResult::createStopped();
        }

        if (!layerContent.errors.empty())
        {
            QJsonArray pages;
            for (const auto& item : layerContent.errors)
            {
                QJsonArray errors;
                for (const QString& text : item.second)
                {
                    QJsonObject error;
                    error.insert(QStringLiteral("text"), text);
                    errors.append(error);
                }
                QJsonObject page;
                page.insert(QStringLiteral("page"), qint64(item.first + 1));
                page.insert(QStringLiteral("errors"), errors);
                pages.append(page);
            }

            PDFDocumentToolResult result = PDFDocumentToolResult::createFailed(tr("%Ln page(s) cannot be written.", "", int(layerContent.errors.size())));
            result.data.insert(QString::fromLatin1(DATA_PAGE_ERRORS), pages);
            return result;
        }

        output = *layerContent.document;
        std::set<PDFInteger> allChangedPages(changedPages.cbegin(), changedPages.cend());
        allChangedPages.insert(layerContent.pagesChanged.cbegin(), layerContent.pagesChanged.cend());
        changedPages.assign(allChangedPages.cbegin(), allChangedPages.cend());
        objectsRemoved += layerContent.objectsRemoved;
    }

    // Fix wave of stage E6 (pdfcontentmcp.h, contract 2, "pagesChanged"): a page, whose content uses a layer, whose
    // state the script changed or which it deleted, shows (or prints) otherwise without a written content stream
    Helper::LayerChanges layerChanges;
    std::vector<PDFInteger> pagesChangedByLayers;
    if (isScript)
    {
        layerChanges = Helper::getLayerChanges(document, &output, *snapshot, scriptFacts, control);
        if (layerChanges.isCanceled)
        {
            return PDFDocumentToolResult::createStopped();
        }

        std::set<PDFInteger> allChangedPages(changedPages.cbegin(), changedPages.cend());
        for (const PDFInteger pageIndex : layerChanges.pages)
        {
            if (!skippedPages->count(pageIndex) && allChangedPages.insert(pageIndex).second)
            {
                pagesChangedByLayers.push_back(pageIndex);
            }
        }
        changedPages.assign(allChangedPages.cbegin(), allChangedPages.cend());
    }
    const bool isPagesChangedIncomplete = writeResult.isPagesChangedIncomplete || layerChanges.isIncomplete;

    // Stage E6 (pdfcontentmcp.h, contract 2, check 10): the user confirms a script over its changed pages, so they are
    // counted on the FINAL list (the pages, from which the content of a deleted layer was removed, and the pages of a
    // changed layer too), and a script, whose changed pages cannot all be found, is refused. Nothing is returned but
    // the failure.
    if (isScript && !layerChanges.refusedLayer.isEmpty())
    {
        return PDFDocumentToolResult::createFailed(tr("The change of the layer “%1” changes %Ln page(s); one call changes at most %2.", "", int(layerChanges.refusedLayerPageCount))
                                                       .arg(PDFDocumentToolParameterDefinition::sanitizeForMessage(layerChanges.refusedLayer))
                                                       .arg(PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT));
    }
    if (isScript && changedPages.size() > size_t(PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT))
    {
        // The user confirms a call of an assistant over the changed pages
        return PDFDocumentToolResult::createFailed(tr("The operations change %Ln page(s); one call changes at most %1.", "", int(changedPages.size())).arg(PDFContentJson::MAXIMUM_CHANGED_PAGE_COUNT));
    }
    if (isScript && isPagesChangedIncomplete)
    {
        // Each cause has its text (T3 of the triage): the write did not find every page of a changed form or pattern,
        // or the walk of the pages of a changed layer reached its limit - such a script may change no form at all
        if (writeResult.isPagesChangedIncomplete)
        {
            return PDFDocumentToolResult::createFailed(tr("The operations change a form or a pattern, whose pages cannot all be found; one call must name every page it changes."));
        }
        return PDFDocumentToolResult::createFailed(tr("The operations change a layer, whose pages cannot all be found; the user must be shown every page a call changes."));
    }

    // ISO 32000-2, 12.8.2.2, Table 257: no level of a certification allows a change of the content
    // of a page - the certification is removed and the result is only a copy (QE.3)
    const PDFDocumentToolOutputTraits traits = getOutputTraits(parameters);
    const bool isCertificationRemoved = PDFDocMDPPermissions::isCertificationRemovedBy(document, traits);
    PDFInteger certificationSignaturesRemoved = 0;
    if (isCertificationRemoved)
    {
        output = PDFDocMDPPermissions::removeCertification(output, &certificationSignaturesRemoved);
    }

    PDFDocumentToolResult result;
    PDFDocumentToolOutputDocument outputDocument;
    outputDocument.kind = PDFDocumentToolOutputDocument::Kind::Changed;
    outputDocument.inputIndex = 0;
    outputDocument.document = PDFDocumentPointer(new PDFDocument(std::move(output)));
    outputDocument.flags = PDFModifiedDocument::ModificationFlags(PDFModifiedDocument::Reset);   // KE.9
    const QString baseName = QFileInfo(input.fileName).completeBaseName();
    outputDocument.suggestedFileName = (baseName.isEmpty() ? QStringLiteral("document") : baseName) + QStringLiteral("_edited.pdf");
    result.documents.push_back(std::move(outputDocument));

    // ---- The facts of the result and the data of MCP ----
    QJsonArray pagesChanged;
    for (const PDFInteger pageIndex : changedPages)
    {
        pagesChanged.append(qint64(pageIndex + 1));
    }
    PDFInteger layersAdded = 0;
    PDFInteger layersChanged = 0;
    PDFInteger layersDeleted = 0;
    const PDFInteger layerCount = Helper::countChangedLayers(document, *snapshot, &layersAdded, &layersChanged, &layersDeleted);
    result.data.insert(QString::fromLatin1(DATA_PAGES_CHANGED), pagesChanged);
    result.data.insert(QString::fromLatin1(DATA_OBJECTS_ADDED), qint64(writeResult.objectsAdded));
    result.data.insert(QString::fromLatin1(DATA_OBJECTS_EDITED), qint64(writeResult.objectsEdited));
    result.data.insert(QString::fromLatin1(DATA_OBJECTS_REMOVED), qint64(objectsRemoved));
    result.data.insert(QString::fromLatin1(DATA_LAYERS), qint64(layerCount));
    result.data.insert(QString::fromLatin1(DATA_OBJECTS_MOVED_TO_LAYERS), qint64(snapshot->objectsMovedToLayers));
    result.data.insert(QString::fromLatin1(DATA_STRUCTURE), writeResult.isStructureChanged);
    result.data.insert(QString::fromLatin1(DATA_FONTS), qint64(writeResult.fontsAdded));

    if (isPagesChangedIncomplete)
    {
        result.data.insert(QString::fromLatin1(DATA_PAGES_CHANGED_INCOMPLETE), true);
    }

    if (!changedPages.empty())
    {
        const QString pages = tr("%Ln page(s): %1", "", int(changedPages.size())).arg(PDFDocumentPageOperations::formatPageNumbers(changedPages));
        result.facts.push_back({ QString::fromLatin1(FACT_PAGES_CHANGED), tr("Pages changed"),
                                 isPagesChangedIncomplete ? tr("%1 and possibly other pages, which use a changed form").arg(pages) : pages });
    }

    const QStringList objects = { tr("%Ln added", "objects", int(writeResult.objectsAdded)),
                                  tr("%Ln edited", "objects", int(writeResult.objectsEdited)),
                                  tr("%Ln removed", "objects", int(objectsRemoved)) };
    result.facts.push_back({ QString::fromLatin1(FACT_OBJECTS), tr("Objects"), objects.join(QStringLiteral(", ")) });

    const PDFInteger objectsMoved = snapshot->objectsMovedToLayers;
    if (objectsMoved > 0 || layerCount > 0)
    {
        // The frame -done: "Layers  1 object moved"; the objects moved first, then the layers (the parts, which are not 0)
        QStringList layers;
        if (objectsMoved > 0)
        {
            layers.append(objectsMoved == 1 ? tr("1 object moved") : tr("%Ln objects moved", "", int(objectsMoved)));
        }
        if (layersAdded > 0)
        {
            layers.append(tr("%Ln added", "layers", int(layersAdded)));
        }
        if (layersChanged > 0)
        {
            layers.append(tr("%Ln changed", "layers", int(layersChanged)));
        }
        if (layersDeleted > 0)
        {
            layers.append(tr("%Ln deleted", "layers", int(layersDeleted)));
        }
        result.facts.push_back({ QString::fromLatin1(FACT_LAYERS), tr("Layers"), layers.join(QStringLiteral(", ")) });
    }

    // Marking as an artifact changes the content alone, when the objects were not tagged: the structure is not
    // written then, and the fact is told all the same
    if (writeResult.isStructureChanged || snapshot->objectsMarkedAsArtifacts > 0)
    {
        // Stage E5: what the structure commands of the session did (pdfdocumenttool_content.h, DATA_TAGS_ADDED ...).
        // The parts, whose number is not 0, in this order; none of them - the consistency rules alone changed the
        // tags with the content, or content went into an existing tag: the text of stage E0.
        const std::pair<PDFInteger, PDFInteger> addedAndRemoved = (writeResult.isStructureChanged && snapshot->structure) ? snapshot->structure->getAddedAndRemovedElementCounts() : std::pair<PDFInteger, PDFInteger>(0, 0);
        result.data.insert(QString::fromLatin1(DATA_TAGS_ADDED), qint64(addedAndRemoved.first));
        result.data.insert(QString::fromLatin1(DATA_TAGS_REMOVED), qint64(addedAndRemoved.second));
        result.data.insert(QString::fromLatin1(DATA_TAGS_MOVED), qint64(snapshot->tagsMoved));
        result.data.insert(QString::fromLatin1(DATA_TAGS_CHANGED), qint64(snapshot->tagsChanged));
        result.data.insert(QString::fromLatin1(DATA_OBJECTS_MARKED_AS_ARTIFACTS), qint64(snapshot->objectsMarkedAsArtifacts));

        QStringList structure;
        if (addedAndRemoved.first > 0)
        {
            structure.append(tr("%Ln tag(s) added", "", int(addedAndRemoved.first)));
        }
        if (addedAndRemoved.second > 0)
        {
            structure.append(tr("%Ln tag(s) removed", "", int(addedAndRemoved.second)));
        }
        if (snapshot->tagsMoved > 0)
        {
            structure.append(tr("%Ln tag(s) moved", "", int(snapshot->tagsMoved)));
        }
        if (snapshot->tagsChanged > 0)
        {
            structure.append(tr("%Ln tag(s) changed", "", int(snapshot->tagsChanged)));
        }
        if (snapshot->objectsMarkedAsArtifacts > 0)
        {
            structure.append(tr("%Ln object(s) marked as artifacts", "", int(snapshot->objectsMarkedAsArtifacts)));
        }

        result.facts.push_back({ QString::fromLatin1(FACT_STRUCTURE), tr("Structure"),
                                 structure.isEmpty() ? tr("The tags of the changed content were updated") : structure.join(QStringLiteral(", ")) });
    }

    if (writeResult.fontsAdded > 0)
    {
        result.facts.push_back({ QString::fromLatin1(FACT_FONTS), tr("Fonts"), tr("%Ln font(s) added", "", int(writeResult.fontsAdded)) });
    }

    // A skipped page stays as it is (owner 2026-11-26): a changed form, which it shares with a
    // written page, was not written. Not an error - the rest was written - but the user must
    // know, that a change of a written page is missing.
    if (!writeResult.skippedContainers.empty())
    {
        result.data.insert(QString::fromLatin1(DATA_FORMS_NOT_WRITTEN), Helper::createFormsNotWritten(writeResult));
        result.facts.push_back({ QString::fromLatin1(FACT_FORMS_NOT_WRITTEN), tr("Shared content"),
                                 tr("%Ln changed form(s) were left as they are, because a skipped page uses them too", "", int(writeResult.skippedContainers.size())) });
    }

    if (!operationsWithoutEffect.isEmpty())
    {
        result.data.insert(QString::fromLatin1(DATA_OPERATIONS_WITHOUT_EFFECT), operationsWithoutEffect);
    }

    // Stage E6 (pdfcontentmcp.h, contracts 2 and 3): what the operations of a script did, which a preview of the pages
    // does not show
    if (isScript)
    {
        result.data.insert(QString::fromLatin1(DATA_OPERATION_COUNTS), scriptFacts.operationCounts);
        result.data.insert(QString::fromLatin1(DATA_TEXTS_WRITTEN), scriptFacts.textsWritten);
        result.data.insert(QString::fromLatin1(DATA_TEXTS_WRITTEN_COUNT), scriptFacts.textsWrittenCount);
        result.data.insert(QString::fromLatin1(DATA_TEXTS_INVISIBLE_COUNT), scriptFacts.textsInvisibleCount);
        if (!scriptFacts.fontsNotInstalled.isEmpty())
        {
            result.data.insert(QString::fromLatin1(DATA_FONTS_NOT_INSTALLED), scriptFacts.fontsNotInstalled);
        }

        // Fix wave of stage E6 (contract 2): what a change of the layers does, which the image of a page cannot show
        if (!layerChanges.items.isEmpty())
        {
            result.data.insert(QString::fromLatin1(DATA_LAYERS_CHANGED), layerChanges.items);
        }
        QJsonArray pagesByLayers;
        for (const PDFInteger pageIndex : pagesChangedByLayers)
        {
            pagesByLayers.append(qint64(pageIndex + 1));
        }
        result.data.insert(QString::fromLatin1(DATA_PAGES_CHANGED_BY_LAYERS), pagesByLayers);
        if (!scriptFacts.objectsInHiddenLayers.isEmpty())
        {
            result.data.insert(QString::fromLatin1(DATA_OBJECTS_IN_HIDDEN_LAYERS), scriptFacts.objectsInHiddenLayers);
        }
    }

    addConformanceFact(&result, conformance.removed);

    // QE.2: a tagged document says, how many objects of its written pages have no tag
    if (Helper::isTaggedDocument(document))
    {
        PDFInteger notTagged = 0;
        for (const auto& item : snapshot->containers)
        {
            const bool isWrittenPage = item.first.kind == PDFContentContainerKey::Kind::Page && item.second && !item.second->isReadOnly() &&
                                       !item.second->isUnchanged() && !skippedPages->count(item.first.pageIndex);
            if (isWrittenPage)
            {
                notTagged += Helper::countNotTagged(*item.second);
            }
        }

        result.data.insert(QString::fromLatin1(FACT_NOT_TAGGED), qint64(notTagged));
        if (notTagged > 0)
        {
            result.facts.push_back({ QString::fromLatin1(FACT_NOT_TAGGED), tr("Not tagged"), tr("%Ln object(s) of the changed pages have no tag", "", int(notTagged)) });
        }
    }

    result.data.insert(QStringLiteral("signatureCount"), PDFForm::getSignatureCount(document));
    result.data.insert(QStringLiteral("signatureImpact"), QStringLiteral("incremental-save"));
    result.data.insert(QStringLiteral("certified"), isCertificationRemoved);
    if (isCertificationRemoved)
    {
        PDFDocMDPPermissions::addCertificationRemoved(&result, certificationSignaturesRemoved);
    }

    return result;
}

}   // namespace pdf
