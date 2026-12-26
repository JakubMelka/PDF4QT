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

// Edit Content, stage E5, package P51: the commands of the structure. The contracts (1 - 5, 11) are the head comment
// of pdfcontentcommands_structure.h. Every command is a model command of the engine (pdfcontentcommandengine.h): it
// gives the edits of the structure model to PDFContentCommandWork::addStructureEdit in the order they happen and
// changes the marked content of the loaded pages in the same step.

#include "pdfcontentcommands_structure.h"

#include "pdfcatalog.h"
#include "pdfcontentcommandengine.h"
#include "pdfcontentjson.h"
#include "pdfcontentstreamtext.h"
#include "pdfcontentstructuretypes.h"
#include "pdfdocument.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace pdf
{

/// The functions the commands of the structure share
class PDFContentStructureCommandsHelper
{
public:
    PDFContentStructureCommandsHelper() = delete;

    using Work = PDFContentCommandWork;
    using Kind = PDFContentNodeKind;
    using Json = PDFContentCommandJson;
    using Model = PDFContentStructureModel;
    using Change = PDFContentStructureChange;
    using ElementId = PDFContentStructureElementId;
    using Commands = PDFContentStructureCommands;
    using Scope = PDFContentTableAttributes::Scope;

    // ---- the texts more commands refuse with (the model refuses with the same ones) ----

    static QString getNotReadableText() { return PDFTranslationContext::tr("The tags of the document cannot be read."); }
    static QString getNoElementText() { return PDFTranslationContext::tr("The tag does not exist."); }
    static QString getUnchangedText() { return PDFTranslationContext::tr("There is nothing to change."); }
    static QString getTypeText() { return PDFTranslationContext::tr("The type of the tag is not a valid name."); }
    static QString getPlaceText() { return PDFTranslationContext::tr("The place among the children of the tag is not valid."); }

    /// The structure model of a command (read in this thread, when the session does not have it); nullptr with
    /// the text for a model, which cannot be read (contract 1)
    static PDFContentStructureModelPointer getModel(Work& work, QString* errorText)
    {
        PDFContentStructureModelPointer model = work.getStructure();
        if (!model || (model->isEmpty() && !model->isComplete()))
        {
            *errorText = getNotReadableText();
            return nullptr;
        }
        return model;
    }

    /// The element exists and is not removed
    static bool isElement(const Model& model, ElementId id)
    {
        const PDFContentStructureElement* element = model.getElement(id);
        return element && !element->isRemoved;
    }

    /// The elements a command is given: at least one, not more than the limit, each one once, each an element
    /// of the model
    static bool checkElements(const Model& model, const std::vector<ElementId>& elements, QString* errorText)
    {
        if (elements.empty())
        {
            *errorText = Commands::tr("Choose a tag.");
            return false;
        }

        if (elements.size() > PDFContentCommand::MAXIMUM_NODES_OF_COMMAND)
        {
            *errorText = PDFTranslationContext::tr("The change names more than %Ln tag(s).", nullptr, int(PDFContentCommand::MAXIMUM_NODES_OF_COMMAND));
            return false;
        }

        std::set<ElementId> distinct;
        for (const ElementId id : elements)
        {
            if (!isElement(model, id))
            {
                *errorText = getNoElementText();
                return false;
            }

            if (!distinct.insert(id).second)
            {
                *errorText = Commands::tr("The change names a tag twice.");
                return false;
            }
        }

        return true;
    }

    /// An element above \p id is in the set (the climb is bounded: a damaged model ends it)
    static bool hasAncestorIn(const Model& model, ElementId id, const std::set<ElementId>& elements)
    {
        int depth = 0;
        const PDFContentStructureElement* element = model.getElement(id);
        while (element && element->parent >= 0 && depth++ <= Model::MAXIMUM_DEPTH + 2)
        {
            if (elements.count(element->parent))
            {
                return true;
            }
            element = model.getElement(element->parent);
        }
        return false;
    }

    /// The elements of a list without those, which have an ancestor in the list
    static std::vector<ElementId> getTopElements(const Model& model, const std::vector<ElementId>& elements)
    {
        const std::set<ElementId> listed(elements.cbegin(), elements.cend());
        std::vector<ElementId> result;
        for (const ElementId id : elements)
        {
            if (!hasAncestorIn(model, id, listed))
            {
                result.push_back(id);
            }
        }
        return result;
    }

    /// Some elements in the order of the tree (depth first; an element is entered once, the depth is bounded by
    /// the stack of the elements entered)
    static std::vector<ElementId> getTreeOrder(const Model& model, const std::vector<ElementId>& elements)
    {
        const std::set<ElementId> listed(elements.cbegin(), elements.cend());
        std::vector<ElementId> result;
        if (model.isEmpty())
        {
            return result;
        }

        const std::vector<PDFContentStructureElement>& all = model.getElements();
        std::vector<bool> entered(all.size(), false);
        std::vector<std::pair<ElementId, size_t>> stack;
        stack.emplace_back(ElementId(0), size_t(0));
        entered[0] = true;

        while (!stack.empty() && result.size() < listed.size())
        {
            const PDFContentStructureElement& element = all[size_t(stack.back().first)];
            const size_t index = stack.back().second;
            if (index >= element.children.size())
            {
                stack.pop_back();
                continue;
            }

            ++stack.back().second;
            const PDFContentStructureChild& child = element.children[index];
            if (child.kind == PDFContentStructureChild::Kind::Element && child.element >= 0 && size_t(child.element) < all.size() && !entered[size_t(child.element)])
            {
                entered[size_t(child.element)] = true;
                if (listed.count(child.element))
                {
                    result.push_back(child.element);
                }
                stack.emplace_back(child.element, size_t(0));
            }
        }

        // An element the walk did not reach (a damaged model) keeps its place behind the others
        if (result.size() < listed.size())
        {
            const std::set<ElementId> found(result.cbegin(), result.cend());
            for (const ElementId id : elements)
            {
                if (!found.count(id))
                {
                    result.push_back(id);
                }
            }
        }

        return result;
    }

    /// The index of a page of the document; -1 for an object, which is no page
    static PDFInteger getPageIndex(const PDFContentEditSession* session, PDFObjectReference page)
    {
        const PDFDocument* document = session->getDocument();
        if (!document || !page.isValid())
        {
            return -1;
        }

        const size_t index = document->getCatalog()->getPageIndexFromPageReference(page);
        return index < document->getCatalog()->getPageCount() ? PDFInteger(index) : PDFInteger(-1);
    }

    /// The key of a page in the parent tree: of its content, else the one the model knows (a key the session has
    /// assigned); -1 for none
    static PDFInteger getPageKey(const PDFContentContainer& container, const Model& model)
    {
        const PDFInteger key = container.getStructuralParentKey();
        return key >= 0 ? key : model.getStructuralParentKey(container.getKey().reference);
    }

    // ---- the marked content of a page ----

    /// The node is content, which a marked content is made for: not a state run and not a clipping path (BDC ...
    /// EMC scope neither the graphics state nor the clipping path)
    static bool isContentNode(const Work::Container* container, PDFContentNodeId id)
    {
        const PDFContentNode::Data* data = container->editor->getNodeData(id);
        if (!data || data->kind == Kind::StateRun || (data->kind == Kind::Path && data->paint.isClippingPath()))
        {
            return false;
        }
        return Work::hasContent(container, id);
    }

    /// The same of a node of the tree before the command
    static bool isContentNode(const PDFContentNode& node)
    {
        if (node.getKind() == Kind::StateRun || (node.getKind() == Kind::Path && node.getData().paint.isClippingPath()))
        {
            return false;
        }
        return PDFContentCommandHelper::hasContent(node);
    }

    /// The marked content decides about the tag of what it holds: an artifact, or a sequence with an MCID
    /// (pdfcontenttagging.h, contract 7)
    static bool isDeciding(const PDFContentNode::Data& data)
    {
        return data.kind == Kind::MarkedContent && (data.isArtifact || data.mcid.has_value());
    }

    static PDFContentCommandState getNodeState(const Work::Container* container, PDFContentNodeId id)
    {
        const PDFContentNode::Data* data = container->editor->getNodeData(id);
        return data ? PDFContentCommandState{ data->state, data->symbolicState } : PDFContentCommandState();
    }

    /// The opening operator of a marked content from its data: BMC without a property list; BDC with the name of
    /// /Properties the data keep, else with the property list written inline, when it holds direct values only
    /// (ISO 32000-2, 14.6.2), else with a new name of /Properties
    static bool setBeginOperation(Work& work, Work::Container* container, PDFContentNode::Data& data, QString* errorText)
    {
        QByteArray bytes = PDFContentStreamText::formatName(data.tag);
        std::vector<PDFContentResourceName> resourceNames;
        PDFContentOperator contentOperator = PDFContentOperator::MarkedContentBegin;

        if (data.properties.isNull() && data.propertiesName.isEmpty())
        {
            bytes.append(" BMC");
        }
        else
        {
            contentOperator = PDFContentOperator::MarkedContentBeginWithProperties;
            bytes.append(' ');

            QByteArray inlineText;
            if (data.propertiesName.isEmpty() && PDFContentCommandHelper::writeObject(data.properties, 0, &inlineText))
            {
                bytes.append(inlineText);
            }
            else
            {
                if (data.propertiesName.isEmpty())
                {
                    data.propertiesName = container->editor->getResources().addObject(PDFContentResourceCategory::Properties, "MC", data.properties);
                    if (data.propertiesName.isEmpty())
                    {
                        *errorText = PDFTranslationContext::tr("The property list of the tagged content cannot be written.");
                        return false;
                    }
                }
                bytes.append(PDFContentStreamText::formatName(data.propertiesName));
                resourceNames.push_back(PDFContentResourceName{ PDFContentResourceCategory::Properties, data.propertiesName });
            }
            bytes.append(" BDC");
        }

        data.prefix = PDFContentOperationSpan{ work.appendOperation(container, PDFContentCommandHelper::createOperation(contentOperator, bytes, std::move(resourceNames))), 1 };
        return true;
    }

    /// The property list of a marked content as a dictionary (a list behind a reference is read); null for none
    static PDFObject getPropertyList(const Work& work, const PDFContentNode::Data& data)
    {
        const PDFObject properties = work.getObject(data.properties);
        return properties.isDictionary() ? properties : PDFObject();
    }

    /// A name of a property list (/Type, /Subtype of an artifact); empty for none
    static QByteArray getPropertyName(const Work& work, const PDFObject& properties, const char* key)
    {
        if (!properties.isDictionary())
        {
            return QByteArray();
        }

        const PDFObject value = work.getObject(properties.getDictionary()->get(key));
        return value.isName() ? value.getString() : QByteArray();
    }

    /// The marked contents of a tree with an MCID, by the MCID, in the order of the content
    static std::map<PDFInteger, std::vector<PDFContentNodeId>> getSequences(const PDFContentContainer& container)
    {
        std::map<PDFInteger, std::vector<PDFContentNodeId>> result;
        if (!container.getRoot())
        {
            return result;
        }

        for (const PDFContentNodePointer& node : PDFContentCommandHelper::getSubtree(container.getRoot()))
        {
            if (node->getKind() == Kind::MarkedContent && node->getData().mcid)
            {
                result[*node->getData().mcid].push_back(node->getId());
            }
        }
        return result;
    }

    // ---- JSON ----

    /// An element of a script ("root", "tag:<number>", "tag:new<number>")
    static bool readElement(const QJsonValue& value, const PDFContentEditSession* session, const QString& path, const char* key, std::vector<QString>* errors, ElementId* element, QString* text)
    {
        if (!value.isString())
        {
            Json::addError(errors, path, key, Commands::tr("A tag (\"root\", \"tag:<number>\" or \"tag:new<number>\") is expected."));
            return false;
        }

        const PDFContentStructureModelPointer model = session ? session->getStructure() : nullptr;
        if (!model)
        {
            Json::addError(errors, path, key, Commands::tr("The tags of the document are not read."));
            return false;
        }

        *text = value.toString();
        *element = model->parseElementText(*text);

        // The root of a document without tags can be named: AddTag creates it
        if (*element < 0 && model->isEmpty() && *text == QLatin1String("root"))
        {
            *element = 0;
        }

        if (*element < 0)
        {
            Json::addError(errors, path, key, getNoElementText());
            return false;
        }
        return true;
    }

    /// The elements of the key "tags"
    static bool readElements(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors, std::vector<ElementId>* elements, QStringList* texts)
    {
        const QJsonValue value = object.value(QLatin1String(Commands::KEY_TAGS));
        if (!value.isArray() || value.toArray().isEmpty())
        {
            Json::addError(errors, path, Commands::KEY_TAGS, Commands::tr("A list of tags is expected."));
            return false;
        }

        const QJsonArray array = value.toArray();
        if (size_t(array.size()) > PDFContentCommand::MAXIMUM_NODES_OF_COMMAND)
        {
            Json::addError(errors, path, Commands::KEY_TAGS, PDFTranslationContext::tr("The operation names more than %Ln tag(s).", nullptr, int(PDFContentCommand::MAXIMUM_NODES_OF_COMMAND)));
            return false;
        }

        bool result = true;
        for (qsizetype i = 0; i < array.size(); ++i)
        {
            const QByteArray key = QByteArray(Commands::KEY_TAGS) + "[" + QByteArray::number(i) + "]";
            ElementId element = -1;
            QString text;
            if (readElement(array[i], session, path, key.constData(), errors, &element, &text))
            {
                elements->push_back(element);
                texts->push_back(text);
            }
            else
            {
                result = false;
            }
        }
        return result;
    }

    /// The optional key "index": -1 or a place among the children
    static bool readIndex(const QJsonObject& object, const QString& path, std::vector<QString>* errors, PDFInteger* index)
    {
        *index = -1;
        if (object.contains(QLatin1String(Commands::KEY_INDEX)) &&
            !Json::readInteger(object.value(QLatin1String(Commands::KEY_INDEX)), -1, std::numeric_limits<qint32>::max(), index))
        {
            Json::addError(errors, path, Commands::KEY_INDEX, PDFTranslationContext::tr("An index among the children, or -1 for the end, is expected."));
            return false;
        }
        return true;
    }

    /// A name of a script (a structure type, the type of an artifact): the bytes of its text; whether it is a valid
    /// name the command tells
    static bool readName(const QJsonObject& object, const char* key, const QString& path, std::vector<QString>* errors, QByteArray* name)
    {
        const QJsonValue value = object.value(QLatin1String(key));
        if (!value.isString())
        {
            Json::addError(errors, path, key, Commands::tr("A name is expected."));
            return false;
        }

        *name = value.toString().toUtf8();
        return true;
    }

    static QJsonArray writeTexts(const QStringList& texts)
    {
        QJsonArray result;
        for (const QString& text : texts)
        {
            result.append(text);
        }
        return result;
    }

    static QStringList getElementTexts(const Model& model, const std::vector<ElementId>& elements)
    {
        QStringList result;
        for (const ElementId id : elements)
        {
            result.push_back(model.getElementText(id));
        }
        return result;
    }
};

/// What the commands of the structure tell the session and the views (PDFContentStructureCommands::getAddedTag ...)
class PDFContentStructureCommand : public PDFContentModelCommand
{
public:
    using S = PDFContentStructureCommandsHelper;
    using Commands = PDFContentStructureCommands;
    using Model = PDFContentStructureModel;
    using Change = PDFContentStructureChange;
    using ElementId = PDFContentStructureElementId;

    // What an APPLIED command did: a command the model refused at the end (PDFContentCommandWork::finish) was
    // computed, and it has no change
    ElementId getAddedTag() const { return getChange().isStructureChanged ? m_addedTag : ElementId(-1); }
    std::vector<ElementId> getMovedTags() const { return getChange().isStructureChanged ? m_movedTags : std::vector<ElementId>(); }
    std::vector<ElementId> getChangedTags() const { return getChange().isStructureChanged ? m_changedTags : std::vector<ElementId>(); }
    std::vector<PDFContentNodeReference> getArtifactObjects() const { return !getChange().containers.empty() ? m_artifactObjects : std::vector<PDFContentNodeReference>(); }

protected:
    /// The refusal "nothing to change"
    bool refuseUnchanged(const QString& text, QString* errorText)
    {
        setRefusedAsUnchanged(true);
        *errorText = text;
        return false;
    }

    /// Gives the edits to the engine in their order
    static bool addEdits(Work& work, const std::vector<Change>& edits, QString* errorText)
    {
        for (const Change& edit : edits)
        {
            if (!work.addStructureEdit(edit, errorText))
            {
                return false;
            }
        }
        return true;
    }

    ElementId m_addedTag = -1;                              ///< Set by the computation of the first apply
    std::vector<ElementId> m_movedTags;
    std::vector<ElementId> m_changedTags;
    std::vector<PDFContentNodeReference> m_artifactObjects;
};

/// TagContent, Untag and MarkArtifact (contracts 2 and 3). The three share the runs of the selection and what a run
/// does to the marked content around it; they differ in what the run gets: a sequence of an element, nothing, an
/// artifact.
class PDFContentStructureContentCommand : public PDFContentStructureCommand
{
public:
    enum class Operation
    {
        TagNew,         ///< Into a new element of a type
        TagExisting,    ///< Into an element of the model
        Untag,
        MarkArtifact
    };

    explicit PDFContentStructureContentCommand(Operation operation, std::vector<PDFContentNodeReference> nodes) :
        m_operation(operation),
        m_nodes(std::move(nodes))
    {
        if (!m_nodes.empty())
        {
            setPlace(nullptr, m_nodes.front().container);
        }
    }

    static PDFContentCommandPointer createTagNew(std::vector<PDFContentNodeReference> nodes, QByteArray type)
    {
        std::shared_ptr<PDFContentStructureContentCommand> command = std::make_shared<PDFContentStructureContentCommand>(Operation::TagNew, std::move(nodes));
        command->m_type = std::move(type);
        return command;
    }

    static PDFContentCommandPointer createTagExisting(std::vector<PDFContentNodeReference> nodes, ElementId element, PDFInteger position)
    {
        std::shared_ptr<PDFContentStructureContentCommand> command = std::make_shared<PDFContentStructureContentCommand>(Operation::TagExisting, std::move(nodes));
        command->m_element = element;
        command->m_position = position;
        return command;
    }

    static PDFContentCommandPointer createArtifact(std::vector<PDFContentNodeReference> nodes, QByteArray type, QByteArray subtype)
    {
        std::shared_ptr<PDFContentStructureContentCommand> command = std::make_shared<PDFContentStructureContentCommand>(Operation::MarkArtifact, std::move(nodes));
        command->m_type = std::move(type);
        command->m_subtype = std::move(subtype);
        return command;
    }

    virtual QString getText() const override
    {
        switch (m_operation)
        {
            case Operation::Untag:
                return Commands::tr("Untag Content");

            case Operation::MarkArtifact:
                return Commands::tr("Mark as Artifact");

            default:
                break;
        }
        return Commands::tr("Tag Content");
    }

    virtual QByteArray getType() const override
    {
        switch (m_operation)
        {
            case Operation::Untag:
                return PDFContentCommandFactory::TYPE_UNTAG;

            case Operation::MarkArtifact:
                return PDFContentCommandFactory::TYPE_MARK_ARTIFACT;

            default:
                break;
        }
        return PDFContentCommandFactory::TYPE_TAG;
    }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(getType()));
        object.insert(QLatin1String(PDFContentCommandJson::KEY_IDS), writeIds(m_nodes));

        switch (m_operation)
        {
            case Operation::TagNew:
                object.insert(QLatin1String(Commands::KEY_TAG_TYPE), QString::fromUtf8(m_type));
                break;

            case Operation::TagExisting:
                object.insert(QLatin1String(Commands::KEY_TAG), m_elementText);
                if (m_position >= 0)
                {
                    object.insert(QLatin1String(Commands::KEY_INDEX), qint64(m_position));
                }
                break;

            case Operation::MarkArtifact:
                if (!m_type.isEmpty())
                {
                    object.insert(QLatin1String(Commands::KEY_ARTIFACT), QString::fromUtf8(m_type));
                }
                if (!m_subtype.isEmpty())
                {
                    object.insert(QLatin1String(Commands::KEY_SUBTYPE), QString::fromUtf8(m_subtype));
                }
                break;

            case Operation::Untag:
                break;
        }
        return object;
    }

    static PDFContentCommandPointer tagFromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentCommandJson::KEY_IDS, Commands::KEY_TAG, Commands::KEY_TAG_TYPE, Commands::KEY_INDEX }, path, errors);
        std::vector<PDFContentNodeReference> nodes;
        result = PDFContentCommandJson::readNodes(object, session, path, errors, &nodes) && result;

        const bool hasElement = object.contains(QLatin1String(Commands::KEY_TAG));
        const bool hasType = object.contains(QLatin1String(Commands::KEY_TAG_TYPE));
        if (hasElement == hasType)
        {
            PDFContentCommandJson::addError(errors, path, nullptr, Commands::tr("The operation needs exactly one of 'tag' and 'tagType'."));
            return nullptr;
        }

        if (hasType)
        {
            QByteArray type;
            result = S::readName(object, Commands::KEY_TAG_TYPE, path, errors, &type) && result;
            if (object.contains(QLatin1String(Commands::KEY_INDEX)))
            {
                PDFContentCommandJson::addError(errors, path, Commands::KEY_INDEX, Commands::tr("The index is a place in an existing tag; it cannot be given with 'tagType'."));
                result = false;
            }
            return result ? createTagNew(std::move(nodes), std::move(type)) : nullptr;
        }

        ElementId element = -1;
        QString text;
        PDFInteger index = -1;
        result = S::readElement(object.value(QLatin1String(Commands::KEY_TAG)), session, path, Commands::KEY_TAG, errors, &element, &text) && result;
        result = S::readIndex(object, path, errors, &index) && result;
        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentStructureContentCommand> command = std::make_shared<PDFContentStructureContentCommand>(Operation::TagExisting, std::move(nodes));
        command->m_element = element;
        command->m_position = index;
        command->m_elementText = text;
        return command;
    }

    static PDFContentCommandPointer untagFromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentCommandJson::KEY_IDS }, path, errors);
        std::vector<PDFContentNodeReference> nodes;
        result = PDFContentCommandJson::readNodes(object, session, path, errors, &nodes) && result;
        return result ? std::make_shared<PDFContentStructureContentCommand>(Operation::Untag, std::move(nodes)) : PDFContentCommandPointer();
    }

    static PDFContentCommandPointer artifactFromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { PDFContentJson::KEY_ID, PDFContentCommandJson::KEY_IDS, Commands::KEY_ARTIFACT, Commands::KEY_SUBTYPE }, path, errors);
        std::vector<PDFContentNodeReference> nodes;
        result = PDFContentCommandJson::readNodes(object, session, path, errors, &nodes) && result;

        QByteArray type;
        QByteArray subtype;
        if (object.contains(QLatin1String(Commands::KEY_ARTIFACT)))
        {
            result = S::readName(object, Commands::KEY_ARTIFACT, path, errors, &type) && result;
        }
        if (object.contains(QLatin1String(Commands::KEY_SUBTYPE)))
        {
            result = S::readName(object, Commands::KEY_SUBTYPE, path, errors, &subtype) && result;
        }
        return result ? createArtifact(std::move(nodes), std::move(type), std::move(subtype)) : nullptr;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        PDFContentEditSession* session = work.getSession();
        if (!checkNodes(m_nodes, isTag() ? Commands::tr("Choose the objects to tag.") : Commands::tr("Choose the objects."), errorText))
        {
            return false;
        }

        const PDFContentContainerKey key = m_nodes.front().container;
        for (const PDFContentNodeReference& reference : m_nodes)
        {
            if (reference.container != key)
            {
                *errorText = Commands::tr("The objects must be on one page.");
                return false;
            }
        }

        if (key.kind != PDFContentContainerKey::Kind::Page)
        {
            // ISO 32000-2, 14.7.5.2: a form painted more than once must not hold sequences
            *errorText = isTag() ? Commands::tr("Content inside of a form or a pattern cannot be tagged.")
                                 : Commands::tr("Content inside of a form or a pattern cannot be untagged or marked as an artifact.");
            return false;
        }

        Context context;
        context.work = &work;
        context.container = work.getContainer(key, errorText);
        if (!context.container)
        {
            return false;
        }
        setPlace(session, key);

        context.model = S::getModel(work, errorText);
        if (!context.model)
        {
            return false;
        }
        const Model& model = *context.model;
        context.pageKey = S::getPageKey(*context.container->source, model);

        if (!checkTarget(model, errorText))
        {
            return false;
        }

        std::set<PDFContentNodeId> named;
        std::set<PDFContentNodeId> wraps;
        if (!checkSelection(context, &named, &wraps, errorText))
        {
            return false;
        }

        // The order of the content, the sequences of the page
        readContent(context, named, wraps);

        std::vector<Run> runs = createRuns(context, named, wraps);
        if (isTag())
        {
            createPlace(context, runs);
        }

        bool isChanged = false;
        std::vector<PDFContentNodeReference> artifactObjects;
        for (const Run& run : runs)
        {
            bool isRunChanged = false;
            if (!processRun(context, run, &isRunChanged, errorText))
            {
                return false;
            }
            isChanged = isChanged || isRunChanged;

            if (isRunChanged && m_operation == Operation::MarkArtifact)
            {
                addNamedObjects(context, run, named, wraps, &artifactObjects);
            }
        }

        if (!isChanged)
        {
            return refuseUnchanged(m_operation == Operation::Untag ? Commands::tr("The objects are not tagged.") : S::getUnchangedText(), errorText);
        }

        if (m_operation == Operation::TagExisting)
        {
            m_elementText = model.getElementText(m_element);
        }
        m_addedTag = context.newElement;
        m_artifactObjects = std::move(artifactObjects);
        return true;
    }

private:
    /// One run of the selection: siblings, which follow each other; or one marked content named itself, which is a
    /// sequence or an artifact (the whole of it is the run)
    struct Run
    {
        std::vector<PDFContentNodeId> nodes;
        size_t order = 0;       ///< Of its first node in the content
        size_t lastOrder = 0;   ///< Of its last node
        bool isWrap = false;
    };

    /// What one computation knows
    struct Context
    {
        Work* work = nullptr;
        Work::Container* container = nullptr;
        PDFContentStructureModelPointer model;
        PDFInteger pageKey = -1;                                    ///< Of the page; -1, until the command gives it one
        std::map<PDFContentNodeId, size_t> order;                   ///< The place in the content (depth first) of the nodes the command asks about
        std::map<PDFInteger, std::vector<PDFContentNodeId>> sequences;  ///< The marked contents with an MCID before the command
        std::vector<std::pair<size_t, PDFContentNodeId>> sequenceOrder; ///< The same in the order of the content
        ElementId targetElement = -1;                               ///< The element the content goes to (the new one, once it is created)
        ElementId newElement = -1;
        ElementId newParent = -1;                                   ///< TagNew: where the new element goes
        PDFInteger newPosition = -1;
        PDFInteger attachPosition = -1;                             ///< The place of the next content item in the element; -1: behind its last child
        std::optional<PDFInteger> reservedMcid;                     ///< An MCID taken for the run before a split took the next one
        std::map<PDFInteger, ElementId> splitElements;              ///< The MCIDs this command gave the rests of its splits -> their element (the model of the context does not know them yet; a later run of the selection may stand in such a rest)
    };

    /// The element of a sequence of the page: of a rest this command split off, else of the model before the command
    static ElementId getElementOfSequence(const Context& context, PDFInteger mcid)
    {
        auto it = context.splitElements.find(mcid);
        return it != context.splitElements.end() ? it->second : context.model->getElementOfMarkedContent(context.pageKey, mcid);
    }

    bool isTag() const { return m_operation == Operation::TagNew || m_operation == Operation::TagExisting; }

    /// The refusal of a marked content the content does not close, in the words of the operation
    QString getUnclosedWrapText() const
    {
        return isTag() ? Commands::tr("The marked content around the object is not closed in the content, so the object cannot be tagged.")
                       : Commands::tr("The marked content around the object is not closed in the content, so the object cannot be untagged or marked as an artifact.");
    }

    bool checkTarget(const Model& model, QString* errorText) const
    {
        switch (m_operation)
        {
            case Operation::TagNew:
                if (!Model::isValidTypeName(m_type))
                {
                    *errorText = S::getTypeText();
                    return false;
                }
                break;

            case Operation::TagExisting:
            {
                if (!S::isElement(model, m_element))
                {
                    *errorText = S::getNoElementText();
                    return false;
                }

                if (m_element == 0)
                {
                    // ISO 32000-2, Table 354: /K of the root holds structure elements only
                    *errorText = PDFTranslationContext::tr("Content cannot be placed directly under the root of the tags.");
                    return false;
                }

                if (m_position < -1 || m_position > PDFInteger(model.getElement(m_element)->children.size()))
                {
                    *errorText = S::getPlaceText();
                    return false;
                }
                break;
            }

            case Operation::MarkArtifact:
            {
                // Table 363: a subtype belongs to the type Pagination
                const bool isTypeValid = m_type.isEmpty() || Model::isValidTypeName(m_type);
                const bool isSubtypeValid = m_subtype.isEmpty() || (Model::isValidTypeName(m_subtype) && m_type == "Pagination");
                if (!isTypeValid || !isSubtypeValid)
                {
                    *errorText = Commands::tr("The type of the artifact is not valid.");
                    return false;
                }
                break;
            }

            case Operation::Untag:
                break;
        }
        return true;
    }

    /// MarkArtifact: the type of the command is allowed for a node - no type, a type of Table 363 (Pagination,
    /// Layout, Page, Background), or the type the artifact of the node (the nearest deciding marked content at or
    /// above it in the tree before the command) has already (a type of the document, which the GUI shows)
    bool isArtifactTypeAllowed(const Context& context, const PDFContentNodePointer& node) const
    {
        const std::vector<QByteArray> types = PDFContentStructureTypes::getArtifactTypes();
        if (m_type.isEmpty() || std::find(types.cbegin(), types.cend(), m_type) != types.cend())
        {
            return true;
        }

        const PDFContentContainer& source = *context.container->source;
        PDFContentNodePointer current = node;
        for (int depth = 0; current && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            const PDFContentNode::Data& data = current->getData();
            if (S::isDeciding(data))
            {
                return data.isArtifact && S::getPropertyName(*context.work, S::getPropertyList(*context.work, data), "Type") == m_type;
            }
            current = source.getParent(current->getId());
        }
        return false;
    }

    /// Every object is checked in the tree before the command. \p named gets the nodes, \p wraps the named marked
    /// contents, which are a sequence or an artifact themselves.
    bool checkSelection(const Context& context, std::set<PDFContentNodeId>* named, std::set<PDFContentNodeId>* wraps, QString* errorText) const
    {
        const Work::Container* container = context.container;
        const PDFContentContainer& source = *container->source;

        for (const PDFContentNodeReference& reference : m_nodes)
        {
            const PDFContentNodePointer node = source.getNode(reference.node);
            if (!node || node->getKind() == Kind::Root)
            {
                *errorText = PDFTranslationContext::tr("The object does not exist.");
                return false;
            }

            const PDFContentNode::Data& data = node->getData();
            const bool isWrap = S::isDeciding(data);
            if (node->getKind() == Kind::TextShow || (!isWrap && Work::isInSourceTextObject(container, reference.node)))
            {
                *errorText = isTag() ? Commands::tr("Only a whole text object can be tagged.")
                                     : Commands::tr("Only a whole text object can be untagged or marked as an artifact.");
                return false;
            }

            if (node->getKind() == Kind::Opaque || node->getKind() == Kind::StateRun || (node->getKind() == Kind::Path && data.paint.isClippingPath()))
            {
                *errorText = isTag() ? Commands::tr("A clipping path, a change of the graphics state and content the editor does not understand cannot be tagged alone.")
                                     : Commands::tr("A clipping path, a change of the graphics state and content the editor does not understand cannot be untagged or marked as an artifact alone.");
                return false;
            }

            if (source.isUnclosed(reference.node) || Work::isPinned(container, reference.node))
            {
                *errorText = isTag() ? Commands::tr("The object is not closed in the content, so it cannot be tagged.")
                                     : Commands::tr("The object is not closed in the content, so it cannot be untagged or marked as an artifact.");
                return false;
            }

            // 14.7.5.1.1: structural sequences do not nest; and TagContent never puts an artifact inside of the new
            // sequence (14.8.2.2.1: an artifact is no real content) - a sequence named itself keeps what it holds
            const bool isSequence = isWrap && !data.isArtifact;
            for (const PDFContentNodePointer& item : PDFContentCommandHelper::getSubtree(node))
            {
                if (item != node && item->getKind() == Kind::MarkedContent && item->getData().mcid)
                {
                    *errorText = Commands::tr("The selection contains tagged content; select the tagged objects themselves.");
                    return false;
                }

                if (isTag() && !isSequence && item != node && item->getKind() == Kind::MarkedContent && item->getData().isArtifact)
                {
                    // The objects inside of a text object cannot be selected (only a whole text object is tagged): it
                    // can be tagged, when its artifact became real content; the objects of a group or of a marked
                    // content can be selected
                    *errorText = node->getKind() == Kind::TextObject ? Commands::tr("The text object contains an artifact; it can be tagged after the artifact is untagged.")
                                                                     : Commands::tr("The selection contains an artifact; select the artifact or the objects themselves.");
                    return false;
                }
            }

            // Table 363: the type of an artifact is one of four names - another one only, where the artifact has it
            if (m_operation == Operation::MarkArtifact && !isArtifactTypeAllowed(context, node))
            {
                *errorText = Commands::tr("The type of the artifact is not valid.");
                return false;
            }

            if (isTag() && (node->getKind() == Kind::FormUse || node->getKind() == Kind::Image) && data.xobject.isValid())
            {
                // One look into the dictionary of the XObject (Table 359: /StructParents of a form with its own
                // sequences, /StructParent of an object, which is a content item as a whole)
                const PDFObject xobject = context.work->getObject(PDFObject::createReference(data.xobject));
                const PDFDictionary* dictionary = xobject.isStream() ? xobject.getStream()->getDictionary() : nullptr;
                if (dictionary && (dictionary->hasKey("StructParents") || dictionary->hasKey("StructParent")))
                {
                    // /StructParents is the key of a form with sequences of its own; /StructParent the key of an
                    // XObject (a form or an image), which the tags of the document reference as a whole
                    *errorText = node->getKind() == Kind::FormUse && dictionary->hasKey("StructParents")
                                     ? Commands::tr("The form is tagged by its own content; it cannot be tagged as a whole.")
                                     : Commands::tr("The object is tagged already by a reference from the tags of the document; it cannot be tagged again.");
                    return false;
                }
            }

            (isWrap ? wraps : named)->insert(reference.node);
        }

        return true;
    }

    /// One walk of the tree before the command: the order of the named nodes and of the sequences
    void readContent(Context& context, const std::set<PDFContentNodeId>& named, const std::set<PDFContentNodeId>& wraps) const
    {
        const PDFContentContainer& source = *context.container->source;
        if (!source.getRoot())
        {
            return;
        }

        size_t counter = 0;
        for (const PDFContentNodePointer& node : PDFContentCommandHelper::getSubtree(source.getRoot()))
        {
            const size_t order = counter++;
            const PDFContentNodeId id = node->getId();
            if (node->getKind() == Kind::MarkedContent && node->getData().mcid)
            {
                context.sequences[*node->getData().mcid].push_back(id);
                context.sequenceOrder.emplace_back(order, id);
                context.order[id] = order;
            }
            else if (named.count(id) || wraps.count(id))
            {
                context.order[id] = order;
            }
        }
    }

    /// The sequence is a regular content item: one element lists it once, the parent tree names that element, and
    /// the content has the MCID once
    static bool isRegular(const Context& context, PDFInteger mcid)
    {
        // The rest of a split of this command: the split made it a content item of the element of the original
        if (context.splitElements.count(mcid))
        {
            return true;
        }

        auto it = context.sequences.find(mcid);
        const bool isOnce = it == context.sequences.end() || it->second.size() == 1;
        return context.pageKey >= 0 && isOnce && context.model->isContentRegular(context.pageKey, mcid);
    }

    /// The runs of the selection in the order of the content (contract 2, "More nodes at once")
    std::vector<Run> createRuns(const Context& context, std::set<PDFContentNodeId> named, const std::set<PDFContentNodeId>& wraps) const
    {
        const PDFContentContainer& source = *context.container->source;

        auto isCarried = [&](PDFContentNodeId id)
        {
            PDFContentNodePointer parent = source.getParent(id);
            for (int depth = 0; parent && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
            {
                if (named.count(parent->getId()) || wraps.count(parent->getId()))
                {
                    return true;
                }
                parent = source.getParent(parent->getId());
            }
            return false;
        };

        // A node, whose ancestor is named too, is carried by the ancestor
        std::map<PDFContentNodeId, std::set<PDFContentNodeId>> byParent;
        for (const PDFContentNodeId& id : named)
        {
            if (!isCarried(id))
            {
                byParent[source.getNode(id)->getParentId()].insert(id);
            }
        }

        // A marked content without an MCID, which is no artifact, and whose content is all selected, is taken
        // whole: the sequence goes outside of it (a layer wrapper, a Span with /ActualText). The climb goes on,
        // while the same holds; each step is one level up.
        std::map<PDFContentNodeId, size_t> climbedOrder;
        for (int depth = 0; depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            std::vector<PDFContentNodeId> climbed;
            for (const auto& item : byParent)
            {
                const PDFContentNodePointer parent = source.getNode(item.first);
                if (!parent || parent->getKind() != Kind::MarkedContent || S::isDeciding(parent->getData()) || source.isUnclosed(item.first))
                {
                    continue;
                }

                bool isAll = true;
                for (const PDFContentNodePointer& child : parent->getChildren())
                {
                    isAll = isAll && (item.second.count(child->getId()) || !S::isContentNode(*child));
                }

                if (isAll)
                {
                    climbed.push_back(item.first);
                }
            }

            if (climbed.empty())
            {
                break;
            }

            for (const PDFContentNodeId& id : climbed)
            {
                // The marked content stands where its first selected child stood
                size_t order = std::numeric_limits<size_t>::max();
                for (const PDFContentNodeId& child : byParent[id])
                {
                    order = qMin(order, getOrder(context, climbedOrder, child));
                }
                climbedOrder[id] = order;

                byParent.erase(id);
                byParent[source.getNode(id)->getParentId()].insert(id);
            }
        }

        // Per parent the maximal runs of selected siblings; a state run or a clipping path between two of them
        // belongs to the run
        std::vector<Run> runs;
        for (const auto& item : byParent)
        {
            const PDFContentNodePointer parent = source.getNode(item.first);
            if (!parent)
            {
                continue;
            }

            Run current;
            std::vector<PDFContentNodeId> between;
            for (const PDFContentNodePointer& child : parent->getChildren())
            {
                const PDFContentNodeId id = child->getId();
                if (item.second.count(id))
                {
                    const size_t order = getOrder(context, climbedOrder, id);
                    if (current.nodes.empty())
                    {
                        current.order = order;
                    }
                    else
                    {
                        current.nodes.insert(current.nodes.end(), between.cbegin(), between.cend());
                    }
                    between.clear();
                    current.nodes.push_back(id);
                    current.lastOrder = order;
                }
                else if (!current.nodes.empty())
                {
                    if (!S::isContentNode(*child))
                    {
                        between.push_back(id);
                    }
                    else
                    {
                        runs.push_back(std::move(current));
                        current = Run();
                        between.clear();
                    }
                }
            }

            if (!current.nodes.empty())
            {
                runs.push_back(std::move(current));
            }
        }

        // A named sequence or artifact is a run of its own
        for (const PDFContentNodeId& id : wraps)
        {
            if (!isCarried(id))
            {
                Run run;
                run.nodes.push_back(id);
                run.order = getOrder(context, climbedOrder, id);
                run.lastOrder = run.order;
                run.isWrap = true;
                runs.push_back(std::move(run));
            }
        }

        std::sort(runs.begin(), runs.end(), [](const Run& first, const Run& second) { return first.order < second.order; });
        return runs;
    }

    static size_t getOrder(const Context& context, const std::map<PDFContentNodeId, size_t>& climbedOrder, PDFContentNodeId id)
    {
        auto itClimbed = climbedOrder.find(id);
        if (itClimbed != climbedOrder.end())
        {
            return itClimbed->second;
        }

        auto it = context.order.find(id);
        return it != context.order.end() ? it->second : std::numeric_limits<size_t>::max();
    }

    // ---- where the content goes in the tree of the elements (contract 2) ----

    /// The element of a sequence of the page, when it is a regular one; -1 otherwise
    static ElementId getSequenceElement(const Context& context, PDFContentNodeId sequence)
    {
        const PDFContentNodePointer node = context.container->source->getNode(sequence);
        if (!node || !node->getData().mcid || node->getData().isArtifact || !isRegular(context, *node->getData().mcid))
        {
            return -1;
        }
        return context.model->getElementOfMarkedContent(context.pageKey, *node->getData().mcid);
    }

    /// The index of a child element among the children of its parent; -1, when the parent does not list it
    static PDFInteger getIndexInParent(const Model& model, ElementId id)
    {
        const PDFContentStructureElement* element = model.getElement(id);
        const PDFContentStructureElement* parent = element ? model.getElement(element->parent) : nullptr;
        if (!parent)
        {
            return -1;
        }

        for (size_t i = 0; i < parent->children.size(); ++i)
        {
            if (parent->children[i].kind == PDFContentStructureChild::Kind::Element && parent->children[i].element == id)
            {
                return PDFInteger(i);
            }
        }
        return -1;
    }

    /// The page of the first content of an element in the depth-first order; -1 for an element without content
    /// on a page of the document. \p visited is the one visited set of the whole search.
    static PDFInteger getFirstContentPage(const Context& context, ElementId id, std::vector<bool>& visited, std::map<PDFObjectReference, PDFInteger>& pageIndices)
    {
        const Model& model = *context.model;
        const std::vector<PDFContentStructureElement>& elements = model.getElements();

        auto getPageIndex = [&](PDFObjectReference page)
        {
            if (!page.isValid())
            {
                return PDFInteger(-1);
            }

            auto it = pageIndices.find(page);
            if (it == pageIndices.end())
            {
                it = pageIndices.emplace(page, S::getPageIndex(context.work->getSession(), page)).first;
            }
            return it->second;
        };

        if (id < 0 || size_t(id) >= elements.size() || visited[size_t(id)])
        {
            return -1;
        }

        std::vector<std::pair<ElementId, size_t>> stack;
        stack.emplace_back(id, size_t(0));
        visited[size_t(id)] = true;

        while (!stack.empty())
        {
            const PDFContentStructureElement& element = elements[size_t(stack.back().first)];
            const size_t index = stack.back().second;
            if (index >= element.children.size())
            {
                stack.pop_back();
                continue;
            }

            ++stack.back().second;
            const PDFContentStructureChild& child = element.children[index];
            if (child.kind == PDFContentStructureChild::Kind::Element)
            {
                if (child.element >= 0 && size_t(child.element) < elements.size() && !visited[size_t(child.element)] && stack.size() <= size_t(Model::MAXIMUM_DEPTH))
                {
                    visited[size_t(child.element)] = true;
                    stack.emplace_back(child.element, size_t(0));
                }
                continue;
            }

            const PDFInteger pageIndex = getPageIndex(child.page.isValid() ? child.page : element.page);
            if (pageIndex >= 0)
            {
                return pageIndex;
            }
        }

        return -1;
    }

    /// Rule (0) of the place of a new element: the run stands in the MIDDLE of a regular sequence S - the nearest
    /// deciding marked content above its first node, which has content before the run and after it. The new element
    /// goes inside the element E of S, right behind the content item of S (the split puts the rest behind it).
    /// \returns false, when the rule does not apply
    bool setPlaceInsideSequence(Context& context, const Run& run) const
    {
        const PDFContentContainer& source = *context.container->source;
        const Model& model = *context.model;

        // The nearest sequence above the first node - an artifact between them is left by the run first, it is passed
        // (the climb is bounded by the depth of the tree)
        auto isSequence = [](const PDFContentNodePointer& node) { return S::isDeciding(node->getData()) && !node->getData().isArtifact; };
        PDFContentNodePointer sequence = source.getParent(run.nodes.front());
        for (int depth = 0; sequence && !isSequence(sequence) && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            sequence = source.getParent(sequence->getId());
        }
        if (!sequence || !isSequence(sequence))
        {
            return false;
        }

        const ElementId element = getSequenceElement(context, sequence->getId());
        if (element <= 0)
        {
            return false;
        }

        // A node of S is a part of the run, when it or a node above it (below S) is a node of the run; a node above a
        // node of the run is neither before nor after it
        const std::set<PDFContentNodeId> runNodes(run.nodes.cbegin(), run.nodes.cend());
        std::set<PDFContentNodeId> ancestors;
        for (const PDFContentNodeId& id : run.nodes)
        {
            PDFContentNodePointer parent = source.getParent(id);
            for (int depth = 0; parent && parent != sequence && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
            {
                ancestors.insert(parent->getId());
                parent = source.getParent(parent->getId());
            }
        }

        auto isInRun = [&](const PDFContentNodePointer& node)
        {
            PDFContentNodePointer current = node;
            for (int depth = 0; current && current != sequence && depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
            {
                if (runNodes.count(current->getId()))
                {
                    return true;
                }
                current = source.getParent(current->getId());
            }
            return false;
        };

        // The content of S before and after the run in the order of the content (the walk of the subtree of S)
        bool isPassed = false;
        bool hasBefore = false;
        bool hasAfter = false;
        for (const PDFContentNodePointer& node : PDFContentCommandHelper::getSubtree(sequence))
        {
            if (node == sequence || ancestors.count(node->getId()))
            {
                continue;
            }

            if (isInRun(node))
            {
                isPassed = true;
                continue;
            }

            if (S::isContentNode(*node))
            {
                (isPassed ? hasAfter : hasBefore) = true;
            }
        }

        if (!hasBefore || !hasAfter)
        {
            return false;
        }

        // The content item of S in E (an integer of the page of E, or a reference to this page)
        const PDFContentStructureElement* data = model.getElement(element);
        const PDFObjectReference page = context.container->key.reference;
        const PDFInteger mcid = *sequence->getData().mcid;
        for (size_t i = 0; i < data->children.size(); ++i)
        {
            const PDFContentStructureChild& child = data->children[i];
            const bool isOfPage = (child.kind == PDFContentStructureChild::Kind::MarkedContent && data->page == page) ||
                                  (child.kind == PDFContentStructureChild::Kind::MarkedContentReference && child.page == page);
            if (isOfPage && child.mcid == mcid)
            {
                context.newParent = element;
                context.newPosition = PDFInteger(i) + 1;
                return true;
            }
        }

        return false;
    }

    /// The place of the new element (TagNew) and of the content in the element (TagExisting), from the tree and
    /// the model before the command
    void createPlace(Context& context, const std::vector<Run>& runs) const
    {
        if (runs.empty())
        {
            return;
        }

        const Model& model = *context.model;
        const PDFContentContainer& source = *context.container->source;
        const size_t firstOrder = runs.front().order;
        size_t lastOrder = 0;
        for (const Run& run : runs)
        {
            lastOrder = qMax(lastOrder, run.lastOrder);
        }

        if (m_operation == Operation::TagExisting)
        {
            context.targetElement = m_element;
            context.attachPosition = m_position;
            if (m_position >= 0 || context.pageKey < 0)
            {
                return;
            }

            // Right after its last content item of this page, which stands before the first run in the content;
            // else right before its first one, which stands after it; else behind its last child
            const PDFContentStructureElement* element = model.getElement(m_element);
            const PDFObjectReference page = context.container->key.reference;
            std::optional<std::pair<size_t, size_t>> before;    // The order in the content, the index of the child
            std::optional<std::pair<size_t, size_t>> after;
            for (size_t i = 0; i < element->children.size(); ++i)
            {
                const PDFContentStructureChild& child = element->children[i];
                const bool isOfPage = (child.kind == PDFContentStructureChild::Kind::MarkedContent && element->page == page) ||
                                      (child.kind == PDFContentStructureChild::Kind::MarkedContentReference && child.page == page);
                auto it = isOfPage ? context.sequences.find(child.mcid) : context.sequences.end();
                if (it == context.sequences.end())
                {
                    continue;
                }

                const size_t order = context.order.at(it->second.front());
                if (order < firstOrder && (!before || order > before->first))
                {
                    before = std::make_pair(order, i);
                }
                if (order > firstOrder && (!after || order < after->first))
                {
                    after = std::make_pair(order, i);
                }
            }

            if (before)
            {
                context.attachPosition = PDFInteger(before->second) + 1;
            }
            else if (after)
            {
                context.attachPosition = PDFInteger(after->second);
            }
            return;
        }

        // TagNew, a document without tags: the root, one Document element and the new element under it
        if (model.isEmpty())
        {
            return;
        }

        // (0) The first run in the MIDDLE of a regular sequence S of an element E (content of S before it and after
        // it): the new element goes INSIDE E, right behind the content item of S - the split puts the rest of S
        // behind the new element, so the depth-first order of E reads the page in its order (14.8.2.5.1)
        const Run& firstRun = runs.front();
        if (setPlaceInsideSequence(context, firstRun))
        {
            return;
        }

        // (1) Right after the element of the nearest regular sequence before the first run; a sequence, which is
        // the first run itself (it is retagged as a whole), counts: the new element stands behind the old one
        for (auto it = context.sequenceOrder.crbegin(); it != context.sequenceOrder.crend(); ++it)
        {
            const bool isOwnWrap = firstRun.isWrap && it->second == firstRun.nodes.front();
            if (it->first >= firstOrder && !isOwnWrap)
            {
                continue;
            }

            const ElementId element = getSequenceElement(context, it->second);
            const PDFInteger index = element > 0 ? getIndexInParent(model, element) : -1;
            if (index < 0)
            {
                continue;
            }

            // A sequence, at whose beginning the run stands and which keeps content behind the run, begins behind
            // the run afterwards: the new element goes in front of its element
            bool isBehind = false;
            const PDFContentNodePointer first = source.getNode(firstRun.nodes.front());
            if (!firstRun.isWrap && first && first->getParentId() == it->second)
            {
                const std::set<PDFContentNodeId> runNodes(firstRun.nodes.cbegin(), firstRun.nodes.cend());
                bool hasBefore = false;
                bool hasAfter = false;
                bool isPassed = false;
                for (const PDFContentNodePointer& child : source.getNode(it->second)->getChildren())
                {
                    if (runNodes.count(child->getId()))
                    {
                        isPassed = true;
                    }
                    else if (S::isContentNode(*child))
                    {
                        (isPassed ? hasAfter : hasBefore) = true;
                    }
                }
                isBehind = !hasBefore && hasAfter;
            }

            context.newParent = model.getElement(element)->parent;
            context.newPosition = isBehind ? index : index + 1;
            return;
        }

        // (2) Right before the element of the nearest regular sequence after the last run
        for (const auto& item : context.sequenceOrder)
        {
            if (item.first <= lastOrder)
            {
                continue;
            }

            const ElementId element = getSequenceElement(context, item.second);
            const PDFInteger index = element > 0 ? getIndexInParent(model, element) : -1;
            if (index >= 0)
            {
                context.newParent = model.getElement(element)->parent;
                context.newPosition = index;
                return;
            }
        }

        // (3) Among the children of the Document element (of the root, when there is none): before the first
        // child, whose first content is on a later page
        const PDFContentStructureElement* root = model.getElement(0);
        context.newParent = 0;
        for (const PDFContentStructureChild& child : root->children)
        {
            const PDFContentStructureElement* element = child.kind == PDFContentStructureChild::Kind::Element ? model.getElement(child.element) : nullptr;
            if (element && !element->isRemoved && element->standardType == "Document")
            {
                context.newParent = element->id;
                break;
            }
        }

        std::vector<bool> visited(model.getElements().size(), false);
        std::map<PDFObjectReference, PDFInteger> pageIndices;
        const PDFContentStructureElement* base = model.getElement(context.newParent);
        for (size_t i = 0; i < base->children.size(); ++i)
        {
            const PDFContentStructureChild& child = base->children[i];
            if (child.kind == PDFContentStructureChild::Kind::Element && getFirstContentPage(context, child.element, visited, pageIndices) > context.container->key.pageIndex)
            {
                context.newPosition = PDFInteger(i);
                return;
            }
        }
    }

    // ---- the edits of the model ----

    /// A new MCID of the page: above every MCID of the content, of the parent tree and of this command
    bool allocateMcid(Context& context, PDFInteger* mcid, QString* errorText) const
    {
        if (context.reservedMcid)
        {
            *mcid = *context.reservedMcid;
            context.reservedMcid.reset();
            return true;
        }

        *mcid = context.model->allocateMarkedContentId(context.pageKey, context.work->getLargestMarkedContentId(context.container));
        if (*mcid < 0)
        {
            *errorText = PDFTranslationContext::tr("The page has no free number for a marked content.");
            return false;
        }

        context.container->largestMarkedContentId = *mcid;
        return true;
    }

    /// The content (the page, \p mcid) becomes a content item of the element of the command. The first call
    /// creates what is missing: the root and the Document element of a document without tags, the new element, the
    /// key of the page.
    bool attach(Context& context, PDFInteger mcid, QString* errorText)
    {
        Work& work = *context.work;
        const Model& model = *context.model;
        const PDFObjectReference page = context.container->key.reference;

        if (context.targetElement < 0)
        {
            // TagNew
            ElementId parent = context.newParent;
            if (model.isEmpty())
            {
                Change root;
                root.action = Change::Action::CreateRoot;
                root.element = work.allocateStructureElementId();
                if (!work.addStructureEdit(root, errorText))
                {
                    return false;
                }

                // ISO 32000-2, 14.8.4.3: one Document element encloses the document
                Change document;
                document.action = Change::Action::AddElement;
                document.element = work.allocateStructureElementId();
                document.parent = root.element;
                document.type = QByteArray("Document");
                if (!work.addStructureEdit(document, errorText))
                {
                    return false;
                }
                parent = document.element;
            }

            Change add;
            add.action = Change::Action::AddElement;
            add.element = work.allocateStructureElementId();
            add.parent = parent;
            add.position = context.newPosition;
            add.type = m_type;
            add.page = page;
            if (!work.addStructureEdit(add, errorText))
            {
                return false;
            }

            context.newElement = add.element;
            context.targetElement = add.element;
        }

        if (context.pageKey < 0)
        {
            // Table 359: the page gets /StructParents, the next key of the parent tree - above every key the
            // document uses, also of a document without tags, whose pages kept their keys
            Change assign;
            assign.action = Change::Action::AssignKey;
            assign.page = page;
            assign.structuralParentKey = model.getNextParentTreeKey();
            if (!work.addStructureEdit(assign, errorText))
            {
                return false;
            }

            context.pageKey = assign.structuralParentKey;
            context.container->editor->getContainerData().structuralParentKey = assign.structuralParentKey;
            context.container->isTouched = true;
        }

        Change change;
        change.action = Change::Action::AttachContent;
        change.element = context.targetElement;
        change.page = page;
        change.structuralParentKey = context.pageKey;
        change.mcid = mcid;
        change.position = context.attachPosition;
        if (!work.addStructureEdit(change, errorText))
        {
            return false;
        }

        if (context.attachPosition >= 0)
        {
            ++context.attachPosition;
        }
        return true;
    }

    // ---- the marked content ----

    /// The data of a new sequence of the structure: "/<S> << /MCID n >> BDC ... EMC" (14.7.5.2)
    bool createSequenceData(Context& context, PDFInteger mcid, const PDFContentCommandState& state, PDFContentNode::Data* data, QString* errorText) const
    {
        PDFDictionaryBuilder properties;
        properties.setEntry(PDFInplaceOrMemoryString("MCID"), PDFObject::createInteger(mcid));

        data->kind = Kind::MarkedContent;
        data->id = context.work->getSession()->allocateNodeId();
        data->state = state.resolved;
        data->symbolicState = state.symbolic;
        data->tag = getSequenceTag(context);
        data->properties = PDFObject::createDictionary(std::move(properties));
        data->mcid = mcid;
        if (!S::setBeginOperation(*context.work, context.container, *data, errorText))
        {
            return false;
        }
        data->suffix = PDFContentOperationSpan{ context.work->appendOperation(context.container, PDFContentCommandHelper::createOperation(PDFContentOperator::MarkedContentEnd, "EMC")), 1 };
        return true;
    }

    /// The tag of a sequence of the element of the command: its /S as written, before /RoleMap (14.7.5.2)
    QByteArray getSequenceTag(const Context& context) const
    {
        if (m_operation == Operation::TagNew)
        {
            return m_type;
        }

        return context.model->getElement(m_element)->type;
    }

    /// The property list of an artifact of the command: \p base (may be null) with /Type and /Subtype of the
    /// command; null for a list without a key (the artifact is written by BMC)
    PDFObject createArtifactProperties(const PDFObject& base) const
    {
        // A key the list has keeps its place; a new one goes behind the others
        PDFDictionaryBuilder builder;
        bool hasType = false;
        bool hasSubtype = false;
        size_t count = 0;
        if (base.isDictionary())
        {
            const PDFDictionary* dictionary = base.getDictionary();
            for (size_t i = 0; i < dictionary->getCount(); ++i)
            {
                const bool isType = dictionary->getKey(i) == "Type";
                const bool isSubtype = dictionary->getKey(i) == "Subtype";
                if (isType && !m_type.isEmpty() && !hasType)
                {
                    builder.addEntry(dictionary->getKey(i), PDFObject::createName(m_type));
                    hasType = true;
                    ++count;
                }
                else if (isSubtype && !m_subtype.isEmpty() && !hasSubtype)
                {
                    builder.addEntry(dictionary->getKey(i), PDFObject::createName(m_subtype));
                    hasSubtype = true;
                    ++count;
                }
                else if (!isType && !isSubtype && !(dictionary->getKey(i) == "MCID"))
                {
                    builder.addEntry(dictionary->getKey(i), dictionary->getValue(i));
                    ++count;
                }
            }
        }

        if (!m_type.isEmpty() && !hasType)
        {
            builder.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName(m_type));
            ++count;
        }
        if (!m_subtype.isEmpty() && !hasSubtype)
        {
            builder.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName(m_subtype));
            ++count;
        }

        return count > 0 ? PDFObject::createDictionary(std::move(builder)) : PDFObject();
    }

    /// Makes an existing marked content the marked content of \p properties and \p tag (its children stay)
    static bool setWrap(Context& context, PDFContentNodeId id, const QByteArray& tag, const PDFObject& properties, const QByteArray& propertiesName, std::optional<PDFInteger> mcid, bool isArtifact, QString* errorText)
    {
        PDFContentNode::Data data = *context.container->editor->getNodeData(id);
        data.tag = tag;
        data.properties = properties;
        data.propertiesName = propertiesName;
        data.mcid = mcid;
        data.isArtifact = isArtifact;
        data.optionalContent = PDFObjectReference();

        const PDFObject list = S::getPropertyList(*context.work, data);
        if (!list.isDictionary() || !list.getDictionary()->hasKey("ActualText"))
        {
            data.actualText.reset();
        }

        if (!S::setBeginOperation(*context.work, context.container, data, errorText))
        {
            return false;
        }
        data.isModified = true;
        context.work->setNodeData(context.container, id, std::move(data));
        return true;
    }

    /// The property list of an artifact without /BBox, when it has one (Table 363: the box of the whole is true
    /// for no part of it); no value for a list without /BBox
    static std::optional<PDFObject> getPropertiesWithoutBox(const Context& context, const PDFContentNode::Data& data)
    {
        const PDFObject list = S::getPropertyList(*context.work, data);
        if (!list.isDictionary() || !list.getDictionary()->hasKey("BBox"))
        {
            return std::nullopt;
        }

        PDFDictionaryBuilder builder;
        size_t count = 0;
        const PDFDictionary* dictionary = list.getDictionary();
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            if (!(dictionary->getKey(i) == "BBox"))
            {
                builder.addEntry(dictionary->getKey(i), dictionary->getValue(i));
                ++count;
            }
        }

        return count > 0 ? PDFObject::createDictionary(std::move(builder)) : PDFObject();
    }

    /// An artifact, which lost a part of its content, loses its /BBox
    static bool dropBox(Context& context, PDFContentNodeId id, QString* errorText)
    {
        const PDFContentNode::Data data = *context.container->editor->getNodeData(id);
        const std::optional<PDFObject> properties = getPropertiesWithoutBox(context, data);
        return !properties || setWrap(context, id, data.tag, *properties, QByteArray(), data.mcid, true, errorText);
    }

    /// The state of a marked content is the state of its first child (after its beginning moved)
    static void refreshWrap(Context& context, PDFContentNodeId id)
    {
        const Work::Container* container = context.container;
        const PDFContentNode::Data* data = container->editor->getNodeData(id);
        if (data && container->editor->getChildCount(id) > 0)
        {
            const PDFContentCommandState state = S::getNodeState(container, container->editor->getChildId(id, 0));
            if (state.isValid() && (state.resolved != data->state || state.symbolic != data->symbolicState))
            {
                PDFContentNode::Data changed = *data;
                changed.state = state.resolved;
                changed.symbolicState = state.symbolic;
                context.work->setNodeData(context.container, id, std::move(changed));
            }
        }
        context.work->refreshLeaks(context.container, id);
    }

    /// Wraps a run of siblings, which follow each other, into a new marked content at its place
    static bool wrapNodes(Context& context, const std::vector<PDFContentNodeId>& nodes, PDFContentNode::Data data, QString* errorText)
    {
        Work& work = *context.work;
        Work::Container* container = context.container;
        const PDFContentNodeId wrapId = data.id;
        const PDFContentNodeId parentId = container->editor->getParentId(nodes.front());
        if (!work.insertNode(container, std::move(data), parentId, Work::getIndex(container, nodes.front()), errorText))
        {
            return false;
        }

        for (const PDFContentNodeId& id : nodes)
        {
            if (!work.moveNode(container, id, wrapId, -1, errorText))
            {
                return false;
            }
        }
        work.refreshLeaks(container, wrapId);
        return true;
    }

    /// The run gets what the command gives it, at its place: a sequence of the element, an artifact, nothing
    bool wrapRun(Context& context, const std::vector<PDFContentNodeId>& nodes, QString* errorText)
    {
        const PDFContentCommandState state = S::getNodeState(context.container, nodes.front());
        PDFContentNode::Data data;

        switch (m_operation)
        {
            case Operation::TagNew:
            case Operation::TagExisting:
            {
                PDFInteger mcid = -1;
                if (!allocateMcid(context, &mcid, errorText) || !createSequenceData(context, mcid, state, &data, errorText))
                {
                    return false;
                }
                return wrapNodes(context, nodes, std::move(data), errorText) && attach(context, mcid, errorText);
            }

            case Operation::MarkArtifact:
            {
                data.kind = Kind::MarkedContent;
                data.id = context.work->getSession()->allocateNodeId();
                data.state = state.resolved;
                data.symbolicState = state.symbolic;
                data.tag = QByteArray("Artifact");
                data.properties = createArtifactProperties(PDFObject());
                data.isArtifact = true;
                if (!S::setBeginOperation(*context.work, context.container, data, errorText))
                {
                    return false;
                }
                data.suffix = PDFContentOperationSpan{ context.work->appendOperation(context.container, PDFContentCommandHelper::createOperation(PDFContentOperator::MarkedContentEnd, "EMC")), 1 };
                return wrapNodes(context, nodes, std::move(data), errorText);
            }

            case Operation::Untag:
                break;
        }
        return true;
    }

    /// A part of a marked content of a layer gets a wrapper like it of its own, at the place of the run among the
    /// parts of the original one (as AssignLayer splits a wrapper); the run is that new wrapper afterwards
    static bool splitWrapper(Context& context, PDFContentNodeId wrapperId, std::vector<PDFContentNodeId>& nodes, QString* errorText)
    {
        Work& work = *context.work;
        Work::Container* container = context.container;

        const PDFInteger first = Work::getIndex(container, nodes.front());
        const PDFInteger last = Work::getIndex(container, nodes.back());
        const PDFInteger count = Work::getChildCount(container, wrapperId);
        const PDFContentNode::Data original = *container->editor->getNodeData(wrapperId);
        const PDFContentNodeId parentId = original.parentId;

        std::vector<PDFContentNodeId> leading;
        std::vector<PDFContentNodeId> trailing;
        bool hasBefore = false;
        bool hasAfter = false;
        for (PDFInteger i = 0; i < count; ++i)
        {
            const PDFContentNodeId id = container->editor->getChildId(wrapperId, i);
            if (i < first)
            {
                leading.push_back(id);
                hasBefore = hasBefore || S::isContentNode(container, id);
            }
            else if (i > last)
            {
                trailing.push_back(id);
                hasAfter = hasAfter || S::isContentNode(container, id);
            }
        }

        // The run is all the content of the wrapper: the wrapper is taken whole (a copy would leave it without content)
        if (!hasBefore && !hasAfter)
        {
            nodes = { wrapperId };
            return true;
        }

        // The content behind the run: a wrapper like the original one, behind it
        if (hasBefore && hasAfter)
        {
            PDFContentNodeId restId;
            if (!work.insertMarkedContentLike(container, original, std::nullopt, parentId, Work::getIndex(container, wrapperId) + 1, S::getNodeState(container, trailing.front()), &restId, errorText))
            {
                return false;
            }
            for (const PDFContentNodeId& id : trailing)
            {
                if (!work.moveNode(container, id, restId, -1, errorText))
                {
                    return false;
                }
            }
            work.refreshLeaks(container, restId);
            trailing.clear();
        }

        // The run with what stands between it and the edge it leaves by (state runs, clipping paths): the order
        // of the content does not change
        std::vector<PDFContentNodeId> moved;
        if (!hasBefore)
        {
            moved = leading;
        }
        moved.insert(moved.end(), nodes.cbegin(), nodes.cend());
        if (hasBefore && !hasAfter)
        {
            moved.insert(moved.end(), trailing.cbegin(), trailing.cend());
        }

        PDFContentNodeId newId;
        const PDFInteger place = hasBefore ? Work::getIndex(container, wrapperId) + 1 : Work::getIndex(container, wrapperId);
        if (!work.insertMarkedContentLike(container, original, std::nullopt, parentId, place, S::getNodeState(container, moved.front()), &newId, errorText))
        {
            return false;
        }
        for (const PDFContentNodeId& id : moved)
        {
            if (!work.moveNode(container, id, newId, -1, errorText))
            {
                return false;
            }
        }
        work.refreshLeaks(container, newId);
        refreshWrap(context, wrapperId);

        nodes = { newId };
        return true;
    }

    /// One run (contracts 2 and 3: "A run inside of a tagged sequence", "A run, which is only a part of such a
    /// marked content")
    bool processRun(Context& context, const Run& run, bool* isChanged, QString* errorText)
    {
        Work& work = *context.work;
        Work::Container* container = context.container;
        const PDFContentContainer& source = *container->source;
        std::vector<PDFContentNodeId> nodes = run.nodes;

        // A whole sequence or a whole artifact (the wrap): changed where it stands - unless it stands inside of
        // another deciding marked content; then it first leaves that one as a run of its content does (edge, middle,
        // all of it), so that no sequence is nested in a sequence and no artifact in tagged content (14.7.5.1.1,
        // 14.8.2.2.1). Untag does one step: out of the artifact (the content stays in the sequence around it).
        PDFContentNodeId wrap;
        if (run.isWrap)
        {
            if (m_operation == Operation::Untag || !hasDecidingAncestor(context, nodes.front()))
            {
                return processWhole(context, nodes.front(), isChanged, errorText);
            }
            wrap = nodes.front();
        }

        // Every step takes the run one level up, so the loop ends by the depth of the content
        for (int depth = 0; depth <= 2 * PDFContentContainer::MAXIMUM_DEPTH + 4; ++depth)
        {
            const PDFContentNodeId parentId = container->editor->getParentId(nodes.front());
            const PDFContentNode::Data* parent = container->editor->getNodeData(parentId);
            if (!parent)
            {
                *errorText = PDFTranslationContext::tr("The object does not exist.");
                return false;
            }

            // The marked content, which decides about the run: the nearest one above it
            PDFContentNodeId decider;
            {
                int climb = 0;
                PDFContentNodeId current = parentId;
                const PDFContentNode::Data* data = parent;
                while (data && climb++ <= PDFContentContainer::MAXIMUM_DEPTH + 2)
                {
                    if (S::isDeciding(*data))
                    {
                        decider = current;
                        break;
                    }
                    current = container->editor->getParentId(current);
                    data = container->editor->getNodeData(current);
                }
            }

            if (wrap.isValid() && !decider.isValid())
            {
                // The wrap stands outside of every deciding marked content now: it is changed where it stands
                return processWhole(context, wrap, isChanged, errorText);
            }

            if (!decider.isValid() && m_operation == Operation::Untag)
            {
                // Not tagged and no artifact: skipped
                return true;
            }

            if (decider != parentId)
            {
                // A whole artifact (a sequence of a damaged document), which cannot leave the sequence it stands in: a
                // group, a text object, or a marked content of no layer (a marked text), lies between it and the
                // sequence. MarkArtifact changes it where it stands (as before it could leave); TagContent into the
                // element of that sequence releases it where it stands (its content becomes content of the sequence -
                // what the user asked for, nothing is nested, as absorbWrap does without the obstacle); any other
                // TagContent would nest a sequence in the sequence (14.7.5.1.1), so it is refused with what the user
                // can do, naming the obstacle by its kind.
                const bool isMarkedText = parent->kind == Kind::MarkedContent && !parent->optionalContent.isValid();
                if (wrap.isValid() && decider.isValid() && (parent->kind != Kind::MarkedContent || isMarkedText))
                {
                    if (!isTag())
                    {
                        return processWhole(context, wrap, isChanged, errorText);
                    }

                    if (isUnchanged(context, *container->editor->getNodeData(decider)))
                    {
                        if (source.isUnclosed(wrap))
                        {
                            *errorText = getUnclosedWrapText();
                            return false;
                        }

                        *isChanged = true;
                        return releaseWrap(context, wrap, errorText);
                    }

                    const bool isArtifactWrap = container->editor->getNodeData(wrap)->isArtifact;
                    // A name of the content of the document in an error text: sanitized and bounded
                    const QString tag = PDFContentJson::quoteForMessage(QString::fromLatin1(parent->tag));
                    if (isMarkedText)
                    {
                        *errorText = isArtifactWrap ? Commands::tr("The artifact is inside of a marked text (%1), which is a part of tagged content; untag the artifact, then tag the whole marked text.").arg(tag)
                                                    : Commands::tr("The tagged content is inside of a marked text (%1), which is a part of other tagged content; untag it, then tag the whole marked text.").arg(tag);
                    }
                    else if (parent->kind == Kind::TextObject)
                    {
                        *errorText = isArtifactWrap ? Commands::tr("The artifact is inside of a text object, which is a part of tagged content; untag the artifact, then tag the whole text object.")
                                                    : Commands::tr("The tagged content is inside of a text object, which is a part of other tagged content; untag it, then tag the whole text object.");
                    }
                    else
                    {
                        *errorText = isArtifactWrap ? Commands::tr("The artifact is inside of a group, which is a part of tagged content; untag the artifact, then tag the whole group.")
                                                    : Commands::tr("The tagged content is inside of a group, which is a part of other tagged content; untag it, then tag the whole group.");
                    }
                    return false;
                }

                if (parent->kind == Kind::MarkedContent)
                {
                    // A part of a marked content without an MCID (the whole of one was taken by the climb)
                    if (source.isUnclosed(parentId))
                    {
                        *errorText = getUnclosedWrapText();
                        return false;
                    }

                    if (!parent->optionalContent.isValid())
                    {
                        const QString tag = PDFContentJson::quoteForMessage(QString::fromLatin1(parent->tag));
                        *errorText = isTag() ? Commands::tr("The object is a part of a marked text (%1); tag the whole marked text.").arg(tag)
                                             : Commands::tr("The object is a part of a marked text (%1); select the whole marked text.").arg(tag);
                        return false;
                    }

                    if (!splitWrapper(context, parentId, nodes, errorText))
                    {
                        return false;
                    }
                    continue;
                }

                if (decider.isValid())
                {
                    *errorText = isTag() ? Commands::tr("The object is inside of a group, which is a part of tagged content; tag the whole group.")
                                         : Commands::tr("The object is inside of a group, which is a part of tagged content; select the whole group.");
                    return false;
                }

                *isChanged = true;
                return wrapRun(context, nodes, errorText);
            }

            // The run is a part of a sequence or of an artifact, or all its content
            const PDFInteger first = Work::getIndex(container, nodes.front());
            const PDFInteger last = Work::getIndex(container, nodes.back());
            const PDFInteger count = Work::getChildCount(container, decider);
            std::vector<PDFContentNodeId> leading;
            std::vector<PDFContentNodeId> trailing;
            bool hasBefore = false;
            bool hasAfter = false;
            for (PDFInteger i = 0; i < count; ++i)
            {
                const PDFContentNodeId id = container->editor->getChildId(decider, i);
                if (i < first)
                {
                    leading.push_back(id);
                    hasBefore = hasBefore || S::isContentNode(container, id);
                }
                else if (i > last)
                {
                    trailing.push_back(id);
                    hasAfter = hasAfter || S::isContentNode(container, id);
                }
            }

            if (!hasBefore && !hasAfter)
            {
                if (!wrap.isValid() && m_operation != Operation::Untag && hasDecidingAncestor(context, decider))
                {
                    // All the content of an artifact (of a sequence), which stands inside of another deciding marked
                    // content: the whole of it is the run, and it leaves that one first
                    wrap = decider;
                    nodes = { decider };
                    continue;
                }

                if (wrap.isValid())
                {
                    return absorbWrap(context, decider, wrap, isChanged, errorText);
                }
                return processWhole(context, decider, isChanged, errorText);
            }

            const PDFContentNode::Data original = *container->editor->getNodeData(decider);
            const bool isArtifact = original.isArtifact;
            if (wrap.isValid() && isTag() && isUnchanged(context, original))
            {
                // An artifact inside of a sequence of the element the content goes to: its content is content of that
                // sequence then
                return absorbWrap(context, decider, wrap, isChanged, errorText);
            }

            if (isUnchanged(context, original))
            {
                return true;
            }

            if (source.isUnclosed(decider))
            {
                *errorText = getUnclosedWrapText();
                return false;
            }

            if (!isArtifact && !isRegular(context, *original.mcid))
            {
                *errorText = Commands::tr("The object is a part of tagged content, which the tags of the document do not list consistently; select the whole tagged content.");
                return false;
            }

            const PDFContentNodeId outerId = original.parentId;
            if (hasBefore && hasAfter)
            {
                // The middle: the rest behind the run gets a marked content of its own, behind the original one
                PDFContentNodeId restId;
                const PDFContentCommandState restState = S::getNodeState(container, trailing.front());
                if (isArtifact)
                {
                    const std::optional<PDFObject> properties = getPropertiesWithoutBox(context, original);
                    if (properties)
                    {
                        PDFContentNode::Data data;
                        data.kind = Kind::MarkedContent;
                        data.id = work.getSession()->allocateNodeId();
                        data.state = restState.resolved;
                        data.symbolicState = restState.symbolic;
                        data.tag = original.tag;
                        data.properties = *properties;
                        data.isArtifact = true;
                        if (!S::setBeginOperation(work, container, data, errorText))
                        {
                            return false;
                        }
                        data.suffix = PDFContentOperationSpan{ work.appendOperation(container, PDFContentCommandHelper::createOperation(PDFContentOperator::MarkedContentEnd, "EMC")), 1 };
                        restId = data.id;
                        if (!work.insertNode(container, std::move(data), outerId, Work::getIndex(container, decider) + 1, errorText) || !dropBox(context, decider, errorText))
                        {
                            return false;
                        }
                    }
                    else if (!work.insertMarkedContentLike(container, original, std::nullopt, outerId, Work::getIndex(container, decider) + 1, restState, &restId, errorText))
                    {
                        return false;
                    }
                }
                else
                {
                    // The run of TagContent takes its MCID first: the rest is behind it in the content
                    if (isTag() && !context.reservedMcid)
                    {
                        PDFInteger mcid = -1;
                        if (!allocateMcid(context, &mcid, errorText))
                        {
                            return false;
                        }
                        context.reservedMcid = mcid;
                    }

                    const PDFContentStructureChange change = context.model->getChangeForMoveOut(context.pageKey, *original.mcid, false, true, work.getLargestMarkedContentId(container));
                    if (!work.addStructureChange(container, change, errorText))
                    {
                        return false;
                    }

                    if (change.action != PDFContentStructureChange::Action::SplitSequence)
                    {
                        *errorText = PDFTranslationContext::tr("The structure of the document does not allow the change.");
                        return false;
                    }

                    // A later run of the selection may stand in the rest: it is a content item of the same element
                    context.splitElements[change.newMcid] = getElementOfSequence(context, *original.mcid);

                    if (!work.insertMarkedContentLike(container, original, change.newMcid, outerId, Work::getIndex(container, decider) + 1, restState, &restId, errorText))
                    {
                        return false;
                    }
                }

                for (const PDFContentNodeId& id : trailing)
                {
                    if (!work.moveNode(container, id, restId, -1, errorText))
                    {
                        return false;
                    }
                }
                work.refreshLeaks(container, restId);

                PDFInteger index = Work::getIndex(container, decider) + 1;
                for (const PDFContentNodeId& id : nodes)
                {
                    if (!work.moveNode(container, id, outerId, index++, errorText))
                    {
                        return false;
                    }
                }
            }
            else
            {
                // An edge: the run leaves the marked content with what stands between it and the edge (state runs,
                // clipping paths), so the order of the content does not change
                std::vector<PDFContentNodeId> moved;
                if (!hasBefore)
                {
                    moved = leading;
                }
                moved.insert(moved.end(), nodes.cbegin(), nodes.cend());
                if (hasBefore)
                {
                    moved.insert(moved.end(), trailing.cbegin(), trailing.cend());
                }

                PDFInteger index = hasBefore ? Work::getIndex(container, decider) + 1 : Work::getIndex(container, decider);
                for (const PDFContentNodeId& id : moved)
                {
                    if (!work.moveNode(container, id, outerId, index++, errorText))
                    {
                        return false;
                    }
                }

                if (isArtifact && !dropBox(context, decider, errorText))
                {
                    return false;
                }
            }

            refreshWrap(context, decider);
            *isChanged = true;

            if (m_operation == Operation::Untag)
            {
                return true;
            }

            // The run stands beside the marked content it left: it is looked at again there (an artifact inside
            // of a sequence is left, and the run is a part of the sequence then)
        }

        *errorText = PDFTranslationContext::tr("The object cannot be placed there: the content would be nested too deep.");
        return false;
    }

    /// The marked content has what the command gives already
    bool isUnchanged(const Context& context, const PDFContentNode::Data& data) const
    {
        switch (m_operation)
        {
            case Operation::TagExisting:
                return !data.isArtifact && data.mcid && isRegular(context, *data.mcid) && getElementOfSequence(context, *data.mcid) == m_element;

            case Operation::MarkArtifact:
            {
                const PDFObject list = S::getPropertyList(*context.work, data);
                return data.isArtifact && S::getPropertyName(*context.work, list, "Type") == m_type && S::getPropertyName(*context.work, list, "Subtype") == m_subtype;
            }

            default:
                break;
        }
        return false;
    }

    /// The nearest marked content above a node (in the tree as the command changes it), which decides the tag of what
    /// it holds, exists (a sequence or an artifact); the climb is bounded by the depth of the tree
    static bool hasDecidingAncestor(const Context& context, PDFContentNodeId id)
    {
        const Work::Container* container = context.container;
        PDFContentNodeId current = container->editor->getParentId(id);
        for (int depth = 0; depth <= PDFContentContainer::MAXIMUM_DEPTH + 2; ++depth)
        {
            const PDFContentNode::Data* data = container->editor->getNodeData(current);
            if (!data)
            {
                return false;
            }

            if (S::isDeciding(*data))
            {
                return true;
            }
            current = container->editor->getParentId(current);
        }
        return false;
    }

    /// The replacement texts of a property list (ISO 32000-2, Table 363, last paragraph; 14.9): a dictionary of its
    /// /ActualText, /Alt, /E, /Lang; null, when it has none of them
    static PDFObject getTextKeys(const PDFObject& list)
    {
        if (!list.isDictionary())
        {
            return PDFObject();
        }

        PDFDictionaryBuilder builder;
        size_t count = 0;
        const PDFDictionary* dictionary = list.getDictionary();
        for (const char* key : { "ActualText", "Alt", "E", "Lang" })
        {
            if (dictionary->hasKey(key))
            {
                builder.addEntry(PDFInplaceOrMemoryString(key), dictionary->get(key));
                ++count;
            }
        }
        return count > 0 ? PDFObject::createDictionary(std::move(builder)) : PDFObject();
    }

    /// \p base (may be null) with the keys of \p extra (may be null), which it does not have, behind its own
    static PDFObject addMissingKeys(const PDFObject& base, const PDFObject& extra)
    {
        if (!extra.isDictionary())
        {
            return base;
        }

        PDFDictionaryBuilder builder;
        if (base.isDictionary())
        {
            builder = PDFDictionaryBuilder(*base.getDictionary());
        }
        const PDFDictionary* dictionary = extra.getDictionary();
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            if (!base.isDictionary() || !base.getDictionary()->hasKey(dictionary->getKey(i).getString()))
            {
                builder.addEntry(dictionary->getKey(i), dictionary->getValue(i));
            }
        }
        return PDFObject::createDictionary(std::move(builder));
    }

    /// The content item of a marked content with an MCID leaves its element: the child goes, ParentTree[key][mcid]
    /// is null (a sequence the model lists in another way is cleaned the same). An MCID, which the content has more
    /// than once (a damaged document; 14.7.5.2: the identifier is unique in its content stream): while another marked
    /// content with the number stays in the content, the element keeps its content item - that other one is what it
    /// owns then. The last of them takes the item with it.
    bool detachSequence(Context& context, PDFContentNodeId id, const PDFContentNode::Data& original, QString* errorText) const
    {
        bool isLastOfIdentifier = true;
        if (original.mcid)
        {
            auto it = context.sequences.find(*original.mcid);
            if (it != context.sequences.end())
            {
                std::vector<PDFContentNodeId>& ids = it->second;
                ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
                isLastOfIdentifier = ids.empty();
            }
        }

        if (original.mcid && context.pageKey >= 0 && isLastOfIdentifier)
        {
            const PDFContentStructureChange change = context.model->getChangeForMoveOut(context.pageKey, *original.mcid, true, false, context.work->getLargestMarkedContentId(context.container));
            return context.work->addStructureChange(context.container, change, errorText);
        }
        return true;
    }

    /// A deciding marked content, whose content becomes content of the marked content around it: its content item
    /// leaves its element (a sequence), and its replacement texts stay with its content in a /Span of a property list
    /// (14.9.4; the Span is no deciding marked content) - a wrap without them is dissolved
    bool releaseWrap(Context& context, PDFContentNodeId id, QString* errorText) const
    {
        const PDFContentNode::Data original = *context.container->editor->getNodeData(id);
        if (!detachSequence(context, id, original, errorText))
        {
            return false;
        }

        const PDFObject texts = getTextKeys(S::getPropertyList(*context.work, original));
        if (!texts.isNull())
        {
            return setWrap(context, id, QByteArray("Span"), texts, QByteArray(), std::nullopt, false, errorText);
        }
        return context.work->dissolveMarkedContent(context.container, id, errorText);
    }

    /// A whole deciding marked content \p wrapId (an artifact; a sequence of a damaged document) inside of the
    /// sequence \p sequenceId, which it cannot leave by an edge, because it is all the content of it (or, for
    /// TagContent into the element of the sequence, it needs not):
    ///   TagContent    the sequence gets what the command gives (retagged as a whole; nothing for its own element),
    ///                 the wrap is released into it (releaseWrap);
    ///   MarkArtifact  the sequence is released (its content item leaves its element, its wrap is dissolved; its
    ///                 replacement texts go to the artifact, whose content is the same), the wrap becomes the artifact.
    bool absorbWrap(Context& context, PDFContentNodeId sequenceId, PDFContentNodeId wrapId, bool* isChanged, QString* errorText)
    {
        Work& work = *context.work;
        Work::Container* container = context.container;
        if (container->source->isUnclosed(sequenceId) || container->source->isUnclosed(wrapId))
        {
            *errorText = getUnclosedWrapText();
            return false;
        }

        *isChanged = true;
        if (isTag())
        {
            return processWhole(context, sequenceId, isChanged, errorText) && releaseWrap(context, wrapId, errorText);
        }

        const PDFContentNode::Data sequence = *container->editor->getNodeData(sequenceId);
        const PDFObject carried = getTextKeys(S::getPropertyList(work, sequence));
        return detachSequence(context, sequenceId, sequence, errorText) && work.dissolveMarkedContent(container, sequenceId, errorText) &&
               processWhole(context, wrapId, isChanged, errorText, carried);
    }

    /// A whole sequence or a whole artifact: its marked content is changed, where it stands. \p carried (may be null)
    /// are replacement texts of a marked content around it, which went away, for an artifact the command writes.
    bool processWhole(Context& context, PDFContentNodeId id, bool* isChanged, QString* errorText, const PDFObject& carried = PDFObject())
    {
        Work& work = *context.work;
        Work::Container* container = context.container;
        const PDFContentNode::Data original = *container->editor->getNodeData(id);
        if (isUnchanged(context, original) && carried.isNull())
        {
            return true;
        }

        if (container->source->isUnclosed(id))
        {
            *errorText = getUnclosedWrapText();
            return false;
        }

        const bool isSequence = !original.isArtifact && original.mcid.has_value();
        const bool isRegularSequence = isSequence && isRegular(context, *original.mcid);

        if (!detachSequence(context, id, original, errorText))
        {
            return false;
        }

        *isChanged = true;
        switch (m_operation)
        {
            case Operation::TagNew:
            case Operation::TagExisting:
            {
                // A regular sequence keeps its MCID; anything else gets a new one (the old number is not trusted)
                PDFInteger mcid = isRegularSequence ? *original.mcid : PDFInteger(-1);
                PDFObject properties = original.properties;
                QByteArray propertiesName = original.propertiesName;
                if (mcid < 0)
                {
                    if (!allocateMcid(context, &mcid, errorText))
                    {
                        return false;
                    }

                    // A sequence keeps its property list; an artifact, which becomes tagged, keeps its replacement
                    // texts (Table 363, last paragraph: the same keys as of a structure element)
                    PDFDictionaryBuilder builder;
                    const PDFObject list = isSequence ? S::getPropertyList(work, original) : (original.isArtifact ? getTextKeys(S::getPropertyList(work, original)) : PDFObject());
                    if (list.isDictionary())
                    {
                        builder = PDFDictionaryBuilder(*list.getDictionary());
                    }
                    builder.setEntry(PDFInplaceOrMemoryString("MCID"), PDFObject::createInteger(mcid));
                    properties = PDFObject::createDictionary(std::move(builder));
                    propertiesName = QByteArray();
                }

                return setWrap(context, id, getSequenceTag(context), properties, propertiesName, mcid, false, errorText) && attach(context, mcid, errorText);
            }

            case Operation::MarkArtifact:
            {
                // An artifact keeps the other keys of its property list (/BBox: the whole artifact is the run); a
                // sequence, which becomes an artifact, keeps its replacement texts (Table 363, last paragraph)
                const PDFObject list = S::getPropertyList(work, original);
                const PDFObject base = addMissingKeys(original.isArtifact ? list : getTextKeys(list), carried);
                return setWrap(context, id, QByteArray("Artifact"), createArtifactProperties(base), QByteArray(), std::nullopt, true, errorText);
            }

            case Operation::Untag:
                return work.dissolveMarkedContent(container, id, errorText);
        }
        return true;
    }

    /// The objects of a run the command named (PDFContentStructureCommands::getArtifactObjects)
    void addNamedObjects(const Context& context, const Run& run, const std::set<PDFContentNodeId>& named, const std::set<PDFContentNodeId>& wraps, std::vector<PDFContentNodeReference>* objects) const
    {
        const PDFContentContainer& source = *context.container->source;
        for (const PDFContentNodeId& id : run.nodes)
        {
            const PDFContentNodePointer node = source.getNode(id);
            if (!node || !S::isContentNode(*node))
            {
                continue;
            }

            if (named.count(id) || wraps.count(id))
            {
                objects->push_back(PDFContentNodeReference{ context.container->key, id });
                continue;
            }

            // A marked content the run climbed to: the named nodes inside of it
            for (const PDFContentNodePointer& item : PDFContentCommandHelper::getSubtree(node))
            {
                if (named.count(item->getId()))
                {
                    objects->push_back(PDFContentNodeReference{ context.container->key, item->getId() });
                }
            }
        }
    }

    static bool registerTypes()
    {
        bool result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_TAG, &PDFContentStructureContentCommand::tagFromJson);
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_UNTAG, &PDFContentStructureContentCommand::untagFromJson) && result;
        result = PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_MARK_ARTIFACT, &PDFContentStructureContentCommand::artifactFromJson) && result;
        return result;
    }

    static const bool s_isRegistered;

    Operation m_operation;
    std::vector<PDFContentNodeReference> m_nodes;
    QByteArray m_type;              ///< TagNew: the structure type; MarkArtifact: the type of the artifact
    QByteArray m_subtype;           ///< MarkArtifact
    ElementId m_element = -1;       ///< TagExisting
    PDFInteger m_position = -1;     ///< TagExisting
    QString m_elementText;          ///< TagExisting: the name of the element in a script
};

const bool PDFContentStructureContentCommand::s_isRegistered = PDFContentStructureContentCommand::registerTypes();

/// AddTag (contract 4)
class PDFContentStructureAddTagCommand : public PDFContentStructureCommand
{
public:
    explicit PDFContentStructureAddTagCommand(ElementId parent, PDFInteger position, QByteArray type) :
        m_parent(parent),
        m_position(position),
        m_type(std::move(type))
    {

    }

    virtual QString getText() const override { return Commands::tr("Add Tag"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_ADD_TAG; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_ADD_TAG));
        object.insert(QLatin1String(Commands::KEY_PARENT), m_parentText);
        object.insert(QLatin1String(Commands::KEY_TAG_TYPE), QString::fromUtf8(m_type));
        if (m_position >= 0)
        {
            object.insert(QLatin1String(Commands::KEY_INDEX), qint64(m_position));
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { Commands::KEY_PARENT, Commands::KEY_TAG_TYPE, Commands::KEY_INDEX }, path, errors);

        ElementId parent = -1;
        QString text;
        QByteArray type;
        PDFInteger index = -1;
        result = S::readElement(object.value(QLatin1String(Commands::KEY_PARENT)), session, path, Commands::KEY_PARENT, errors, &parent, &text) && result;
        result = S::readName(object, Commands::KEY_TAG_TYPE, path, errors, &type) && result;
        result = S::readIndex(object, path, errors, &index) && result;
        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentStructureAddTagCommand> command = std::make_shared<PDFContentStructureAddTagCommand>(parent, index, std::move(type));
        command->m_parentText = text;
        return command;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        const PDFContentStructureModelPointer model = S::getModel(work, errorText);
        if (!model)
        {
            return false;
        }

        if (!Model::isValidTypeName(m_type))
        {
            *errorText = S::getTypeText();
            return false;
        }

        if (model->isEmpty())
        {
            // The first tag of a document without tags: the root is created, the element goes under it
            if (m_parent != 0)
            {
                *errorText = S::getNoElementText();
                return false;
            }

            Change root;
            root.action = Change::Action::CreateRoot;
            root.element = work.allocateStructureElementId();
            if (!work.addStructureEdit(root, errorText))
            {
                return false;
            }
            m_parentText = QStringLiteral("root");
        }
        else
        {
            if (!S::isElement(*model, m_parent))
            {
                *errorText = S::getNoElementText();
                return false;
            }
            m_parentText = model->getElementText(m_parent);
        }

        Change add;
        add.action = Change::Action::AddElement;
        add.element = work.allocateStructureElementId();
        add.parent = m_parent;
        add.position = m_position;
        add.type = m_type;
        if (!work.addStructureEdit(add, errorText))
        {
            return false;
        }

        m_addedTag = add.element;
        return true;
    }

private:
    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_ADD_TAG, &PDFContentStructureAddTagCommand::fromJson);
    }

    static const bool s_isRegistered;

    ElementId m_parent;
    PDFInteger m_position;
    QByteArray m_type;
    QString m_parentText = QStringLiteral("root");
};

const bool PDFContentStructureAddTagCommand::s_isRegistered = PDFContentStructureAddTagCommand::registerTypes();

/// DeleteTag (contract 4)
class PDFContentStructureDeleteTagCommand : public PDFContentStructureCommand
{
public:
    using Removal = PDFContentStructureChange::Removal;

    explicit PDFContentStructureDeleteTagCommand(std::vector<ElementId> elements, Removal removal) :
        m_elements(std::move(elements)),
        m_removal(removal)
    {

    }

    virtual QString getText() const override { return Commands::tr("Remove Tag"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_DELETE_TAG; }

    static const char* getModeText(Removal removal)
    {
        switch (removal)
        {
            case Removal::MoveChildrenToParent:
                return "children";

            case Removal::RemoveSubtree:
                return "subtree";

            case Removal::DetachContent:
                break;
        }
        return "content";
    }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_DELETE_TAG));
        object.insert(QLatin1String(Commands::KEY_TAGS), S::writeTexts(m_texts));
        object.insert(QLatin1String(Commands::KEY_MODE), QString::fromLatin1(getModeText(m_removal)));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { Commands::KEY_TAGS, Commands::KEY_MODE }, path, errors);

        std::vector<ElementId> elements;
        QStringList texts;
        result = S::readElements(object, session, path, errors, &elements, &texts) && result;

        // "content" is the default (the button Remove Tag)
        Removal removal = Removal::DetachContent;
        if (object.contains(QLatin1String(Commands::KEY_MODE)))
        {
            const QJsonValue mode = object.value(QLatin1String(Commands::KEY_MODE));
            const QString text = mode.toString();
            if (mode.isString() && text == QLatin1String("children"))
            {
                removal = Removal::MoveChildrenToParent;
            }
            else if (mode.isString() && text == QLatin1String("subtree"))
            {
                removal = Removal::RemoveSubtree;
            }
            else if (!mode.isString() || text != QLatin1String("content"))
            {
                PDFContentCommandJson::addError(errors, path, Commands::KEY_MODE, Commands::tr("The mode \"content\", \"children\" or \"subtree\" is expected."));
                result = false;
            }
        }

        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentStructureDeleteTagCommand> command = std::make_shared<PDFContentStructureDeleteTagCommand>(std::move(elements), removal);
        command->m_texts = texts;
        return command;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        PDFContentEditSession* session = work.getSession();
        const PDFContentStructureModelPointer model = S::getModel(work, errorText);
        if (!model || !S::checkElements(*model, m_elements, errorText))
        {
            return false;
        }

        if (std::find(m_elements.cbegin(), m_elements.cend(), ElementId(0)) != m_elements.cend())
        {
            *errorText = PDFTranslationContext::tr("The root of the tags cannot be removed.");
            return false;
        }
        m_texts = S::getElementTexts(*model, m_elements);

        // "subtree": an element below another one of the list goes with it
        const std::vector<ElementId> elements = m_removal == Removal::RemoveSubtree ? S::getTopElements(*model, m_elements) : m_elements;

        std::vector<Change> edits;
        for (const ElementId id : elements)
        {
            Change change;
            change.action = Change::Action::RemoveElement;
            change.element = id;
            change.removal = m_removal;
            edits.push_back(std::move(change));
        }

        // What the model makes of the list, to know the content, which is not tagged any more
        QString text;
        const PDFContentStructureModelPointer after = model->applied(edits, nullptr, &text);
        if (!after)
        {
            *errorText = text;
            return false;
        }

        if (!addEdits(work, edits, errorText))
        {
            return false;
        }

        // On a loaded page the wrap of such a sequence is dissolved (as Untag does); a page, which is not loaded,
        // keeps its content as it is (14.7.5.4: a null of the parent tree gives the sequence no element)
        for (const PDFContentContainerKey& key : session->getContainerKeys())
        {
            const PDFContentContainerPointer source = key.kind == PDFContentContainerKey::Kind::Page ? session->getContainer(key) : nullptr;
            const PDFInteger pageKey = source ? S::getPageKey(*source, *model) : -1;
            auto itBefore = model->getParentTree().find(pageKey);
            auto itAfter = after->getParentTree().find(pageKey);
            if (pageKey < 0 || source->isReadOnly() || itBefore == model->getParentTree().end() || itAfter == after->getParentTree().end() ||
                itBefore->second.kind != PDFContentParentTreeItem::Kind::MarkedContentArray || itAfter->second.kind != PDFContentParentTreeItem::Kind::MarkedContentArray)
            {
                continue;
            }

            const std::vector<ElementId>& before = itBefore->second.elements;
            const std::vector<ElementId>& now = itAfter->second.elements;
            std::set<PDFInteger> detached;
            for (size_t i = 0; i < before.size(); ++i)
            {
                if (before[i] >= 0 && (i >= now.size() || now[i] < 0))
                {
                    detached.insert(PDFInteger(i));
                }
            }

            if (detached.empty())
            {
                continue;
            }

            std::vector<PDFContentNodeId> wraps;
            for (const auto& item : S::getSequences(*source))
            {
                if (detached.count(item.first))
                {
                    for (const PDFContentNodeId& id : item.second)
                    {
                        if (!source->isUnclosed(id) && !source->getNode(id)->getData().isArtifact)
                        {
                            wraps.push_back(id);
                        }
                    }
                }
            }

            if (wraps.empty())
            {
                continue;
            }

            Work::Container* container = work.getContainer(key, errorText);
            if (!container)
            {
                return false;
            }
            setPlace(session, key);

            for (const PDFContentNodeId& id : wraps)
            {
                if (!work.dissolveMarkedContent(container, id, errorText))
                {
                    return false;
                }
            }
        }

        return true;
    }

private:
    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_DELETE_TAG, &PDFContentStructureDeleteTagCommand::fromJson);
    }

    static const bool s_isRegistered;

    std::vector<ElementId> m_elements;
    Removal m_removal;
    QStringList m_texts;
};

const bool PDFContentStructureDeleteTagCommand::s_isRegistered = PDFContentStructureDeleteTagCommand::registerTypes();

/// MoveTag (contract 4)
class PDFContentStructureMoveTagCommand : public PDFContentStructureCommand
{
public:
    explicit PDFContentStructureMoveTagCommand(std::vector<ElementId> elements, ElementId parent, PDFInteger position) :
        m_elements(std::move(elements)),
        m_parent(parent),
        m_position(position)
    {

    }

    virtual QString getText() const override { return Commands::tr("Move Tag"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_MOVE_TAG; }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_MOVE_TAG));
        object.insert(QLatin1String(Commands::KEY_TAGS), S::writeTexts(m_texts));
        object.insert(QLatin1String(Commands::KEY_PARENT), m_parentText);
        object.insert(QLatin1String(Commands::KEY_INDEX), qint64(m_position));
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { Commands::KEY_TAGS, Commands::KEY_PARENT, Commands::KEY_INDEX }, path, errors);

        std::vector<ElementId> elements;
        QStringList texts;
        ElementId parent = -1;
        QString parentText;
        PDFInteger index = -1;
        result = S::readElements(object, session, path, errors, &elements, &texts) && result;
        result = S::readElement(object.value(QLatin1String(Commands::KEY_PARENT)), session, path, Commands::KEY_PARENT, errors, &parent, &parentText) && result;
        if (!object.contains(QLatin1String(Commands::KEY_INDEX)))
        {
            PDFContentCommandJson::addError(errors, path, Commands::KEY_INDEX, PDFTranslationContext::tr("An index among the children, or -1 for the end, is expected."));
            result = false;
        }
        result = S::readIndex(object, path, errors, &index) && result;
        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentStructureMoveTagCommand> command = std::make_shared<PDFContentStructureMoveTagCommand>(std::move(elements), parent, index);
        command->m_texts = texts;
        command->m_parentText = parentText;
        return command;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        const PDFContentStructureModelPointer model = S::getModel(work, errorText);
        if (!model || !S::checkElements(*model, m_elements, errorText))
        {
            return false;
        }

        if (!S::isElement(*model, m_parent))
        {
            *errorText = S::getNoElementText();
            return false;
        }

        if (std::find(m_elements.cbegin(), m_elements.cend(), ElementId(0)) != m_elements.cend())
        {
            *errorText = PDFTranslationContext::tr("The root of the tags cannot be moved.");
            return false;
        }

        m_texts = S::getElementTexts(*model, m_elements);
        m_parentText = model->getElementText(m_parent);

        // An element below another one of the list moves with it; the rest in the order of the tree
        const std::vector<ElementId> moved = S::getTreeOrder(*model, S::getTopElements(*model, m_elements));
        const std::set<ElementId> movedSet(moved.cbegin(), moved.cend());
        if (movedSet.count(m_parent) || S::hasAncestorIn(*model, m_parent, movedSet))
        {
            *errorText = PDFTranslationContext::tr("A tag cannot be moved into itself.");
            return false;
        }

        // The place counts the children of the parent WITHOUT the moved ones
        const std::vector<PDFContentStructureChild>& children = model->getElement(m_parent)->children;
        std::vector<size_t> kept;       // The indices of the children, which stay
        std::map<ElementId, size_t> movedChildren;
        for (size_t i = 0; i < children.size(); ++i)
        {
            if (children[i].kind == PDFContentStructureChild::Kind::Element && movedSet.count(children[i].element))
            {
                movedChildren[children[i].element] = i;
            }
            else
            {
                kept.push_back(i);
            }
        }

        if (m_position < -1 || m_position > PDFInteger(kept.size()))
        {
            *errorText = S::getPlaceText();
            return false;
        }

        const size_t place = m_position < 0 ? kept.size() : size_t(m_position);
        const size_t anchor = place < kept.size() ? kept[place] : children.size();     // The index of the child the elements go in front of

        // The same place: every element is a child of the parent already, and the children after the move - those,
        // which stay, with the moved ones at the place - stand as they stand now
        if (movedChildren.size() == moved.size())
        {
            std::vector<size_t> arranged(kept.cbegin(), kept.cbegin() + std::ptrdiff_t(place));
            for (const ElementId id : moved)
            {
                arranged.push_back(movedChildren.at(id));
            }
            arranged.insert(arranged.end(), kept.cbegin() + std::ptrdiff_t(place), kept.cend());

            bool isSamePlace = true;
            for (size_t i = 0; isSamePlace && i < arranged.size(); ++i)
            {
                isSamePlace = arranged[i] == i;
            }

            if (isSamePlace)
            {
                return refuseUnchanged(S::getUnchangedText(), errorText);
            }
        }

        // The last one first, each in front of the one moved before it: a child of the parent, which stands before
        // the place, leaves a gap there, when it is taken out
        std::vector<Change> edits;
        PDFInteger index = PDFInteger(anchor);
        for (auto it = moved.crbegin(); it != moved.crend(); ++it)
        {
            auto itChild = movedChildren.find(*it);
            if (itChild != movedChildren.end() && itChild->second < anchor)
            {
                --index;
            }

            Change change;
            change.action = Change::Action::MoveElement;
            change.element = *it;
            change.parent = m_parent;
            change.position = index;
            edits.push_back(std::move(change));
        }

        if (!addEdits(work, edits, errorText))
        {
            return false;
        }

        m_movedTags = moved;
        return true;
    }

private:
    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_MOVE_TAG, &PDFContentStructureMoveTagCommand::fromJson);
    }

    static const bool s_isRegistered;

    std::vector<ElementId> m_elements;
    ElementId m_parent;
    PDFInteger m_position;
    QStringList m_texts;
    QString m_parentText;
};

const bool PDFContentStructureMoveTagCommand::s_isRegistered = PDFContentStructureMoveTagCommand::registerTypes();

/// SetTagProperties (contracts 4 and 5)
class PDFContentStructureSetPropertiesCommand : public PDFContentStructureCommand
{
public:
    using Scope = PDFContentTableAttributes::Scope;

    explicit PDFContentStructureSetPropertiesCommand(std::vector<ElementId> elements, PDFContentStructureProperties properties) :
        m_elements(std::move(elements)),
        m_properties(std::move(properties))
    {

    }

    virtual QString getText() const override { return Commands::tr("Change Tag"); }
    virtual QByteArray getType() const override { return PDFContentCommandFactory::TYPE_SET_TAG_PROPERTIES; }

    static const char* getScopeText(Scope scope)
    {
        switch (scope)
        {
            case Scope::Row:
                return "row";

            case Scope::Column:
                return "column";

            case Scope::Both:
                return "both";

            case Scope::None:
                break;
        }
        return "none";
    }

    virtual QJsonObject toJson() const override
    {
        QJsonObject object;
        object.insert(QLatin1String(PDFContentJson::KEY_TYPE), QString::fromLatin1(PDFContentCommandFactory::TYPE_SET_TAG_PROPERTIES));
        object.insert(QLatin1String(Commands::KEY_TAGS), S::writeTexts(m_texts));

        if (m_properties.type)
        {
            object.insert(QLatin1String(Commands::KEY_TAG_TYPE), QString::fromUtf8(*m_properties.type));
        }

        const std::pair<const char*, const std::optional<QString>*> texts[] = { { Commands::KEY_TITLE, &m_properties.title },
                                                                               { Commands::KEY_ALTERNATE_TEXT, &m_properties.alternateText },
                                                                               { Commands::KEY_ACTUAL_TEXT, &m_properties.actualText },
                                                                               { Commands::KEY_EXPANDED_TEXT, &m_properties.expandedText },
                                                                               { Commands::KEY_LANGUAGE, &m_properties.language } };
        for (const auto& item : texts)
        {
            if (item.second->has_value())
            {
                object.insert(QLatin1String(item.first), **item.second);
            }
        }

        if (m_properties.scope)
        {
            object.insert(QLatin1String(Commands::KEY_SCOPE), QString::fromLatin1(getScopeText(*m_properties.scope)));
        }
        if (m_properties.rowSpan)
        {
            object.insert(QLatin1String(Commands::KEY_ROW_SPAN), qint64(*m_properties.rowSpan));
        }
        if (m_properties.columnSpan)
        {
            object.insert(QLatin1String(Commands::KEY_COLUMN_SPAN), qint64(*m_properties.columnSpan));
        }
        if (m_properties.headers)
        {
            object.insert(QLatin1String(Commands::KEY_HEADERS), S::writeTexts(m_headerTexts));
        }
        return object;
    }

    static PDFContentCommandPointer fromJson(const QJsonObject& object, const PDFContentEditSession* session, const QString& path, std::vector<QString>* errors)
    {
        bool result = PDFContentCommandJson::checkKeys(object, { Commands::KEY_TAGS, Commands::KEY_TAG_TYPE, Commands::KEY_TITLE, Commands::KEY_ALTERNATE_TEXT, Commands::KEY_ACTUAL_TEXT,
                                                                 Commands::KEY_EXPANDED_TEXT, Commands::KEY_LANGUAGE, Commands::KEY_SCOPE, Commands::KEY_ROW_SPAN, Commands::KEY_COLUMN_SPAN,
                                                                 Commands::KEY_HEADERS }, path, errors);

        std::vector<ElementId> elements;
        QStringList texts;
        result = S::readElements(object, session, path, errors, &elements, &texts) && result;

        PDFContentStructureProperties properties;
        if (object.contains(QLatin1String(Commands::KEY_TAG_TYPE)))
        {
            QByteArray type;
            result = S::readName(object, Commands::KEY_TAG_TYPE, path, errors, &type) && result;
            properties.type = type;
        }

        const std::pair<const char*, std::optional<QString>*> textKeys[] = { { Commands::KEY_TITLE, &properties.title },
                                                                            { Commands::KEY_ALTERNATE_TEXT, &properties.alternateText },
                                                                            { Commands::KEY_ACTUAL_TEXT, &properties.actualText },
                                                                            { Commands::KEY_EXPANDED_TEXT, &properties.expandedText },
                                                                            { Commands::KEY_LANGUAGE, &properties.language } };
        for (const auto& item : textKeys)
        {
            if (!object.contains(QLatin1String(item.first)))
            {
                continue;
            }

            const QJsonValue value = object.value(QLatin1String(item.first));
            if (!value.isString())
            {
                PDFContentCommandJson::addError(errors, path, item.first, Commands::tr("A text is expected."));
                result = false;
                continue;
            }
            *item.second = value.toString();
        }

        if (object.contains(QLatin1String(Commands::KEY_SCOPE)))
        {
            const QJsonValue value = object.value(QLatin1String(Commands::KEY_SCOPE));
            const QString text = value.toString();
            std::optional<Scope> scope;
            for (const Scope item : { Scope::None, Scope::Row, Scope::Column, Scope::Both })
            {
                if (value.isString() && text == QLatin1String(getScopeText(item)))
                {
                    scope = item;
                }
            }

            if (!scope)
            {
                PDFContentCommandJson::addError(errors, path, Commands::KEY_SCOPE, Commands::tr("The scope \"none\", \"row\", \"column\" or \"both\" is expected."));
                result = false;
            }
            properties.scope = scope;
        }

        const std::pair<const char*, std::optional<PDFInteger>*> spanKeys[] = { { Commands::KEY_ROW_SPAN, &properties.rowSpan }, { Commands::KEY_COLUMN_SPAN, &properties.columnSpan } };
        for (const auto& item : spanKeys)
        {
            if (!object.contains(QLatin1String(item.first)))
            {
                continue;
            }

            PDFInteger span = 0;
            if (!PDFContentCommandJson::readInteger(object.value(QLatin1String(item.first)), std::numeric_limits<qint32>::min(), std::numeric_limits<qint32>::max(), &span))
            {
                PDFContentCommandJson::addError(errors, path, item.first, Commands::tr("A whole number is expected."));
                result = false;
                continue;
            }
            *item.second = span;
        }

        QStringList headerTexts;
        if (object.contains(QLatin1String(Commands::KEY_HEADERS)))
        {
            const QJsonValue value = object.value(QLatin1String(Commands::KEY_HEADERS));
            if (!value.isArray() || size_t(value.toArray().size()) > Model::MAXIMUM_HEADERS)
            {
                PDFContentCommandJson::addError(errors, path, Commands::KEY_HEADERS, Commands::tr("A list of at most %1 header cells is expected.").arg(Model::MAXIMUM_HEADERS));
                result = false;
            }
            else
            {
                std::vector<PDFContentTableHeader> headers;
                const QJsonArray array = value.toArray();
                for (qsizetype i = 0; i < array.size(); ++i)
                {
                    const QByteArray key = QByteArray(Commands::KEY_HEADERS) + "[" + QByteArray::number(i) + "]";
                    ElementId element = -1;
                    QString text;
                    if (S::readElement(array[i], session, path, key.constData(), errors, &element, &text))
                    {
                        headers.push_back(PDFContentTableHeader{ element, QByteArray() });
                        headerTexts.push_back(text);
                    }
                    else
                    {
                        result = false;
                    }
                }
                properties.headers = std::move(headers);
            }
        }

        if (result && properties.isEmpty())
        {
            PDFContentCommandJson::addError(errors, path, nullptr, Commands::tr("The operation names no property of the tags to change."));
            result = false;
        }

        if (!result)
        {
            return nullptr;
        }

        std::shared_ptr<PDFContentStructureSetPropertiesCommand> command = std::make_shared<PDFContentStructureSetPropertiesCommand>(std::move(elements), std::move(properties));
        command->m_texts = texts;
        command->m_headerTexts = headerTexts;
        return command;
    }

protected:
    virtual bool compute(Work& work, QString* errorText) override
    {
        PDFContentEditSession* session = work.getSession();
        const PDFContentStructureModelPointer model = S::getModel(work, errorText);
        if (!model || !S::checkElements(*model, m_elements, errorText))
        {
            return false;
        }

        if (m_properties.isEmpty())
        {
            return refuseUnchanged(S::getUnchangedText(), errorText);
        }

        m_texts = S::getElementTexts(*model, m_elements);
        m_headerTexts.clear();
        if (m_properties.headers)
        {
            for (const PDFContentTableHeader& header : *m_properties.headers)
            {
                m_headerTexts.push_back(model->getElementText(header.element >= 0 ? header.element : model->getElementByIdentifier(header.identifier)));
            }
        }

        std::vector<Change> edits;
        for (const ElementId id : m_elements)
        {
            Change change;
            change.action = Change::Action::SetElementProperties;
            change.element = id;
            change.properties = m_properties;
            edits.push_back(std::move(change));
        }

        // What the model makes of the list: a list, which changes nothing, is the refusal "nothing to change"
        QString text;
        PDFContentStructureDifference difference;
        const PDFContentStructureModelPointer after = model->applied(edits, &difference, &text);
        if (!after)
        {
            *errorText = text;
            return false;
        }

        if (difference.isEmpty())
        {
            return refuseUnchanged(S::getUnchangedText(), errorText);
        }

        if (!addEdits(work, edits, errorText))
        {
            return false;
        }

        std::vector<ElementId> changed;
        std::vector<ElementId> retyped;
        for (const ElementId id : m_elements)
        {
            const PDFContentStructureElement* before = model->getElement(id);
            const PDFContentStructureElement* now = after->getElement(id);
            if (before->type != now->type)
            {
                retyped.push_back(id);
            }

            if (before->type != now->type || before->title != now->title || before->alternateText != now->alternateText || before->actualText != now->actualText ||
                before->expandedText != now->expandedText || before->language != now->language || !(before->otherEntries == now->otherEntries))
            {
                changed.push_back(id);
            }
        }

        // 14.7.5.2: the tag of a sequence "should be the same as the structure type" of its element - on the
        // loaded pages the BDC operators get the new /S; on the other pages they stay
        if (!retyped.empty() && !renameSequences(work, session, *model, retyped, errorText))
        {
            return false;
        }

        m_changedTags = std::move(changed);
        return true;
    }

private:
    bool renameSequences(Work& work, PDFContentEditSession* session, const Model& model, const std::vector<ElementId>& elements, QString* errorText)
    {
        // The content items of the elements by their page
        std::map<PDFObjectReference, std::map<PDFInteger, ElementId>> contents;
        for (const ElementId id : elements)
        {
            const PDFContentStructureElement* element = model.getElement(id);
            for (const PDFContentStructureChild& child : element->children)
            {
                const bool isInteger = child.kind == PDFContentStructureChild::Kind::MarkedContent;
                const bool isReference = child.kind == PDFContentStructureChild::Kind::MarkedContentReference && !child.stream.isValid();
                const PDFObjectReference page = isInteger ? element->page : child.page;
                if ((isInteger || isReference) && page.isValid())
                {
                    contents[page].emplace(child.mcid, id);
                }
            }
        }

        const QByteArray type = *m_properties.type;
        for (const auto& item : contents)
        {
            const PDFInteger pageIndex = S::getPageIndex(session, item.first);
            const PDFContentContainerKey key = pageIndex >= 0 ? session->getPageKey(pageIndex) : PDFContentContainerKey();
            const PDFContentContainerPointer source = key.isValid() ? session->getContainer(key) : nullptr;
            if (!source || source->isReadOnly())
            {
                continue;
            }

            const PDFInteger pageKey = S::getPageKey(*source, model);
            std::vector<PDFContentNodeId> wraps;
            for (const auto& sequence : S::getSequences(*source))
            {
                auto itContent = item.second.find(sequence.first);
                if (itContent == item.second.end() || sequence.second.size() != 1 || !model.isContentRegular(pageKey, sequence.first) ||
                    model.getElementOfMarkedContent(pageKey, sequence.first) != itContent->second)
                {
                    continue;
                }

                const PDFContentNodePointer node = source->getNode(sequence.second.front());
                if (!node->getData().isArtifact && node->getData().tag != type)
                {
                    wraps.push_back(node->getId());
                }
            }

            if (wraps.empty())
            {
                continue;
            }

            Work::Container* container = work.getContainer(key, errorText);
            if (!container)
            {
                return false;
            }
            setPlace(session, key);

            for (const PDFContentNodeId& id : wraps)
            {
                PDFContentNode::Data data = *container->editor->getNodeData(id);
                data.tag = type;
                if (!S::setBeginOperation(work, container, data, errorText))
                {
                    return false;
                }
                data.isModified = true;
                work.setNodeData(container, id, std::move(data));
            }
        }

        return true;
    }

    static bool registerTypes()
    {
        return PDFContentCommandFactory::registerType(PDFContentCommandFactory::TYPE_SET_TAG_PROPERTIES, &PDFContentStructureSetPropertiesCommand::fromJson);
    }

    static const bool s_isRegistered;

    std::vector<ElementId> m_elements;
    PDFContentStructureProperties m_properties;
    QStringList m_texts;
    QStringList m_headerTexts;
};

const bool PDFContentStructureSetPropertiesCommand::s_isRegistered = PDFContentStructureSetPropertiesCommand::registerTypes();

PDFContentCommandPointer PDFContentStructureCommands::createTagContent(std::vector<PDFContentNodeReference> nodes, QByteArray type)
{
    return !nodes.empty() ? PDFContentStructureContentCommand::createTagNew(std::move(nodes), std::move(type)) : nullptr;
}

PDFContentCommandPointer PDFContentStructureCommands::createTagContent(std::vector<PDFContentNodeReference> nodes, PDFContentStructureElementId element, PDFInteger position)
{
    return !nodes.empty() ? PDFContentStructureContentCommand::createTagExisting(std::move(nodes), element, position) : nullptr;
}

PDFContentCommandPointer PDFContentStructureCommands::createUntag(std::vector<PDFContentNodeReference> nodes)
{
    return std::make_shared<PDFContentStructureContentCommand>(PDFContentStructureContentCommand::Operation::Untag, std::move(nodes));
}

PDFContentCommandPointer PDFContentStructureCommands::createMarkArtifact(std::vector<PDFContentNodeReference> nodes, QByteArray type, QByteArray subtype)
{
    return PDFContentStructureContentCommand::createArtifact(std::move(nodes), std::move(type), std::move(subtype));
}

PDFContentCommandPointer PDFContentStructureCommands::createAddTag(PDFContentStructureElementId parent, PDFInteger position, QByteArray type)
{
    return std::make_shared<PDFContentStructureAddTagCommand>(parent, position, std::move(type));
}

PDFContentCommandPointer PDFContentStructureCommands::createDeleteTag(std::vector<PDFContentStructureElementId> elements, PDFContentStructureChange::Removal removal)
{
    return std::make_shared<PDFContentStructureDeleteTagCommand>(std::move(elements), removal);
}

PDFContentCommandPointer PDFContentStructureCommands::createMoveTag(std::vector<PDFContentStructureElementId> elements, PDFContentStructureElementId parent, PDFInteger position)
{
    return std::make_shared<PDFContentStructureMoveTagCommand>(std::move(elements), parent, position);
}

PDFContentCommandPointer PDFContentStructureCommands::createSetTagProperties(std::vector<PDFContentStructureElementId> elements, PDFContentStructureProperties properties)
{
    return std::make_shared<PDFContentStructureSetPropertiesCommand>(std::move(elements), std::move(properties));
}

PDFContentStructureElementId PDFContentStructureCommands::getAddedTag(const PDFContentCommandPointer& command)
{
    const PDFContentStructureCommand* structureCommand = dynamic_cast<const PDFContentStructureCommand*>(command.get());
    return structureCommand ? structureCommand->getAddedTag() : PDFContentStructureElementId(-1);
}

std::vector<PDFContentStructureElementId> PDFContentStructureCommands::getMovedTags(const PDFContentCommandPointer& command)
{
    const PDFContentStructureCommand* structureCommand = dynamic_cast<const PDFContentStructureCommand*>(command.get());
    return structureCommand ? structureCommand->getMovedTags() : std::vector<PDFContentStructureElementId>();
}

std::vector<PDFContentStructureElementId> PDFContentStructureCommands::getChangedTags(const PDFContentCommandPointer& command)
{
    const PDFContentStructureCommand* structureCommand = dynamic_cast<const PDFContentStructureCommand*>(command.get());
    return structureCommand ? structureCommand->getChangedTags() : std::vector<PDFContentStructureElementId>();
}

std::vector<PDFContentNodeReference> PDFContentStructureCommands::getArtifactObjects(const PDFContentCommandPointer& command)
{
    const PDFContentStructureCommand* structureCommand = dynamic_cast<const PDFContentStructureCommand*>(command.get());
    return structureCommand ? structureCommand->getArtifactObjects() : std::vector<PDFContentNodeReference>();
}

bool PDFContentStructureCommands::isStructureCommandType(const QString& type)
{
    for (const char* structureType : { PDFContentCommandFactory::TYPE_TAG, PDFContentCommandFactory::TYPE_UNTAG, PDFContentCommandFactory::TYPE_MARK_ARTIFACT,
                                       PDFContentCommandFactory::TYPE_ADD_TAG, PDFContentCommandFactory::TYPE_DELETE_TAG, PDFContentCommandFactory::TYPE_MOVE_TAG,
                                       PDFContentCommandFactory::TYPE_SET_TAG_PROPERTIES })
    {
        if (type == QLatin1String(structureType))
        {
            return true;
        }
    }

    return false;
}

}   // namespace pdf
