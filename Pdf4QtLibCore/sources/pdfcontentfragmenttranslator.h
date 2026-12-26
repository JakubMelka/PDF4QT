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

#ifndef PDFCONTENTFRAGMENTTRANSLATOR_H
#define PDFCONTENTFRAGMENTTRANSLATOR_H

#include "pdfcontentnode.h"
#include "pdfcontentresources.h"
#include "pdfcontentstate.h"
#include "pdfobject.h"

#include <QByteArray>

#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace pdf
{

class PDFDocument;

/// Internal header of Edit Content (CLF, FX12 A.7 form half; moved from pdfcontentfragment.cpp).
///
/// FX9 (R11-7, R11-13): the container of the document of a fragment names its objects by their local numbers (the
/// object i is (i, 0) there: a table of the size of the fragment, no clash with a provisional number); this gives the
/// container the final references every reference of it has in the target session - in the data of its nodes (the
/// properties of marked content, the layer, the XObject), in the symbolic states and the overrides (the objects of the
/// fonts, color spaces, patterns, values of an ExtGState) and in its resources. The resolved states hold loaded fonts
/// and color spaces, no reference. The walk over the tree is the nesting of the tree (at most MAXIMUM_DEPTH + 2 levels);
/// a symbolic state shared by more nodes is translated once.
///
/// The second use (CLF): the container of a form, which is a new object of the session, is built from a reading
/// document - the document with the new objects at fresh numbers (the object (firstNumber + i, generation), is the
/// provisional reference i of the table) - and gets the provisional references back; every other reference (of the
/// document) stays.
///
/// CLF2 (RC3-3 a), the rule, which keeps a reference of the document from being taken for a fresh one: the fresh objects
/// have a generation of their own (PDFContentEditSessionReadingHelper::READING_GENERATION = 65534, never generation 0),
/// and only a reference of that generation within the table is taken back. A reference of the document has another
/// generation, or it names an object in use (its number is within the table of the document, below firstNumber); the one
/// reference, which could still be taken, is a dangling one, which names a number past the table of the document with
/// generation 65534 - a document cannot make it name any of its objects (ISO 32000-2, 7.3.10: it is the null object).
///
/// Threads and ownership: a value of one thread, used during one call; it keeps a reference to the table of the caller.
class PDFContentFragmentTranslator
{
public:
    /// The fragment: the object (i + 1, 0) is \p references [i]; in a value, a reference outside of the table, or of an
    /// entry, which is not valid, becomes null (the number alone decides there, as the document of a fragment has no
    /// other objects the values may name)
    explicit PDFContentFragmentTranslator(const std::vector<PDFObjectReference>& references) :
        m_references(references),
        m_firstNumber(1),
        m_generation(0),
        m_isOtherKept(false)
    {

    }

    /// A reading document: the object (firstNumber + i, \p generation) is \p references [i]; every other reference stays
    explicit PDFContentFragmentTranslator(const std::vector<PDFObjectReference>& references, PDFInteger firstNumber, PDFInteger generation) :
        m_references(references),
        m_firstNumber(firstNumber),
        m_generation(generation),
        m_isOtherKept(true)
    {

    }

    PDFObject translate(const PDFObject& value) const
    {
        switch (value.getType())
        {
            case PDFObject::Type::Array:
            {
                const PDFArray* array = value.getArray();
                PDFArrayBuilder builder;
                builder.reserve(array->getCount());
                for (size_t i = 0; i < array->getCount(); ++i)
                {
                    builder.appendItem(translate(array->getItem(i)));
                }
                return PDFObject::createArray(std::move(builder));
            }

            case PDFObject::Type::Dictionary:
                return PDFObject::createDictionary(translateDictionary(value.getDictionary()));

            case PDFObject::Type::Stream:
            {
                const PDFStream* stream = value.getStream();
                return PDFObject::createStream(PDFStream(translateDictionary(stream->getDictionary()), QByteArray(*stream->getContent())));
            }

            case PDFObject::Type::Reference:
            {
                if (m_isOtherKept)
                {
                    return PDFObject::createReference(translate(value.getReference()));
                }
                const PDFInteger number = value.getReference().objectNumber;
                const PDFObjectReference reference = isInTable(number) ? m_references[size_t(number - m_firstNumber)] : PDFObjectReference();
                return reference.isValid() ? PDFObject::createReference(reference) : PDFObject();
            }

            default:
                return value;
        }
    }

    PDFObjectReference translate(PDFObjectReference reference) const
    {
        const bool isLocal = reference.generation == m_generation && isInTable(reference.objectNumber);
        return isLocal ? m_references[size_t(reference.objectNumber - m_firstNumber)] : reference;
    }

    PDFContentContainerKey translate(const PDFContentContainerKey& key) const
    {
        return PDFContentContainerKey{ key.kind, key.pageIndex, translate(key.reference) };
    }

    PDFContentSymbolicStatePointer translate(const PDFContentSymbolicStatePointer& state)
    {
        if (!state)
        {
            return state;
        }
        auto it = m_states.find(state.get());
        if (it != m_states.end())
        {
            return it->second;
        }

        PDFContentSymbolicState result = *state;
        for (int i = 0; i < int(PDFContentStateProperty::Count); ++i)
        {
            const PDFContentStateProperty property = PDFContentStateProperty(i);
            const PDFContentPropertySource& source = state->getSource(property);
            if (source.origin == PDFContentPropertySource::Origin::Inherited || (source.object.isNull() && source.patternObject.isNull()))
            {
                continue;
            }
            PDFContentPropertySource translated = source;
            translated.object = translate(source.object);
            translated.patternObject = translate(source.patternObject);
            result = result.withSource(property, std::move(translated));
        }

        PDFContentSymbolicStatePointer pointer = std::make_shared<const PDFContentSymbolicState>(std::move(result));
        m_states.emplace(state.get(), pointer);
        return pointer;
    }

    PDFContentStateValue translate(PDFContentStateValue value) const
    {
        value.object = translate(value.object);
        value.color.colorSpaceObject = translate(value.color.colorSpaceObject);
        value.color.patternObject = translate(value.color.patternObject);
        return value;
    }

    PDFContentNodePointer translate(const PDFContentNodePointer& node, int depth)
    {
        std::vector<PDFContentNodePointer> children;
        if (depth < PDFContentContainer::MAXIMUM_DEPTH + 2)
        {
            children.reserve(node->getChildren().size());
            for (const PDFContentNodePointer& child : node->getChildren())
            {
                children.push_back(translate(child, depth + 1));
            }
        }

        PDFContentNode::Data data = node->getData();
        data.symbolicState = translate(data.symbolicState);
        data.leak.endSymbolicState = translate(data.leak.endSymbolicState);
        data.properties = translate(data.properties);
        data.optionalContent = translate(data.optionalContent);
        data.xobject = translate(data.xobject);
        if (data.override)
        {
            for (auto& item : data.override->properties)
            {
                item.second = translate(item.second);
            }
        }
        return std::make_shared<const PDFContentNode>(std::move(data), std::move(children));
    }

    PDFContentContainerPointer translate(const PDFContentContainer& container, const PDFDocument* document)
    {
        PDFContentContainer::Data data = container.getData();
        data.root = translate(data.root, 0);
        data.initialSymbolicState = translate(data.initialSymbolicState);
        data.inheritedResources = translate(data.inheritedResources);

        // The resources with the final references (a direct dictionary of direct category dictionaries: read keeps the
        // values as they are), the reserved names of the build kept
        PDFDictionaryBuilder resources;
        for (const PDFContentResourceCategory category : PDFContentResources::getCategories())
        {
            PDFDictionaryBuilder entries;
            for (const PDFContentResources::Entry& entry : container.getResources().getEntries(category))
            {
                entries.addEntry(PDFInplaceOrMemoryString(entry.name), translate(entry.object));
            }
            resources.addEntry(PDFInplaceOrMemoryString(PDFContentResources::getCategoryKey(category)), PDFObject::createDictionary(std::move(entries)));
        }
        data.resources = PDFContentResources::read(document, PDFObject::createDictionary(std::move(resources)), data.operations);
        for (const PDFContentResourceCategory category : PDFContentResources::getCategories())
        {
            data.resources.setReservedNames(category, container.getResources().getReservedNames(category));
        }
        return std::make_shared<const PDFContentContainer>(std::move(data));
    }

private:
    PDFDictionaryBuilder translateDictionary(const PDFDictionary* dictionary) const
    {
        PDFDictionaryBuilder builder;
        builder.reserve(dictionary->getCount());
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            builder.addEntry(dictionary->getKey(i), translate(dictionary->getValue(i)));
        }
        return builder;
    }

    bool isInTable(PDFInteger number) const { return number >= m_firstNumber && number - m_firstNumber < PDFInteger(m_references.size()); }

    const std::vector<PDFObjectReference>& m_references;
    PDFInteger m_firstNumber;
    PDFInteger m_generation;    ///< The generation of the objects of the table (0 for a fragment)
    bool m_isOtherKept;
    std::map<const PDFContentSymbolicState*, PDFContentSymbolicStatePointer> m_states;
};

}   // namespace pdf

#endif // PDFCONTENTFRAGMENTTRANSLATOR_H
