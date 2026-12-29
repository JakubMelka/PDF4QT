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

#include "pdfoptimizer.h"
#include "pdfvisitor.h"
#include "pdfexecutionpolicy.h"
#include "pdfobjectutils.h"
#include "pdfutils.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfstreamfilters.h"
#include "pdfdocumentwriter.h"
#include "pdfprogress.h"

#include <set>
#include "pdfdbgheap.h"

namespace pdf
{

class PDFRemoveSimpleObjectsVisitor : public PDFUpdateObjectVisitor
{
public:
    explicit inline PDFRemoveSimpleObjectsVisitor(const PDFObjectStorage* storage, std::atomic<PDFInteger>* counter) :
        PDFUpdateObjectVisitor(storage),
        m_counter(counter)
    {

    }

    virtual void visitReference(const PDFObjectReference reference) override;

private:
    std::atomic<PDFInteger>* m_counter;
};

void PDFRemoveSimpleObjectsVisitor::visitReference(const PDFObjectReference reference)
{
    PDFObject object = m_storage->getObjectByReference(reference);

    switch (object.getType())
    {
        case PDFObject::Type::Null:
        case PDFObject::Type::Bool:
        case PDFObject::Type::Int:
        case PDFObject::Type::Real:
        case PDFObject::Type::String:
        case PDFObject::Type::Name:
            ++*m_counter;
            m_objectStack.push_back(qMove(object));
            break;

        default:
            m_objectStack.push_back(PDFObject::createReference(reference));
            break;
    }
}

class PDFRemoveNullDictionaryEntriesVisitor : public PDFUpdateObjectVisitor
{
public:
    explicit PDFRemoveNullDictionaryEntriesVisitor(const PDFObjectStorage* storage, std::atomic<PDFInteger>* counter) :
        PDFUpdateObjectVisitor(storage),
        m_counter(counter)
    {

    }

    virtual void visitDictionary(const PDFDictionary* dictionary) override;

private:
    std::atomic<PDFInteger>* m_counter;
};

void PDFRemoveNullDictionaryEntriesVisitor::visitDictionary(const PDFDictionary* dictionary)
{
    Q_ASSERT(dictionary);

    std::vector<PDFDictionary::DictionaryEntry> entries;
    entries.reserve(dictionary->getCount());

    for (size_t i = 0, count = dictionary->getCount(); i < count; ++i)
    {
        dictionary->getValue(i).accept(this);
        Q_ASSERT(!m_objectStack.empty());
        if (!m_objectStack.back().isNull())
        {
            entries.emplace_back(dictionary->getKey(i), m_objectStack.back());
        }
        else
        {
            ++*m_counter;
        }
        m_objectStack.pop_back();
    }

    m_objectStack.push_back(PDFObject::createDictionary(qMove(entries)));
}

PDFOptimizer::PDFOptimizer(OptimizationFlags flags, QObject* parent) :
    QObject(parent),
    m_flags(flags)
{

}

void PDFOptimizer::optimize()
{
    // Jakub Melka: We divide optimization into stages, each
    // stage can consist from multiple passes.
    constexpr OptimizationFlags stages[] = { OptimizationFlags(DereferenceSimpleObjects),
                                             OptimizationFlags(RemoveNullObjects),
                                             OptimizationFlags(RemoveUnusedObjects | MergeIdenticalObjects),
                                             OptimizationFlags(ShrinkObjectStorage),
                                             OptimizationFlags(RecompressFlateStreams) };

    int stage = 1;

    m_statistics = Statistics();

    size_t activeStageCount = 0;
    for (OptimizationFlags flags : stages)
    {
        activeStageCount += (flags & m_flags) ? 1 : 0;
    }
    if (m_progress && activeStageCount > 0)
    {
        m_progress->start(activeStageCount);
    }

    for (OptimizationFlags flags : stages)
    {
        if (isCanceled())
        {
            break;
        }

        reportProgress(tr("Stage %1").arg(stage++));
        OptimizationFlags currentSteps = flags & m_flags;

        int passIndex = 1;

        bool pass = true;
        while (pass && !isCanceled())
        {
            reportProgress(tr("Pass %1").arg(passIndex++));
            pass = false;

            if (currentSteps.testFlag(DereferenceSimpleObjects) && !isCanceled())
            {
                pass = performDereferenceSimpleObjects() || pass;
            }
            if (currentSteps.testFlag(RemoveNullObjects) && !isCanceled())
            {
                pass = performRemoveNullObjects() || pass;
            }
            if (currentSteps.testFlag(RemoveUnusedObjects) && !isCanceled())
            {
                pass = performRemoveUnusedObjects() || pass;
            }
            if (currentSteps.testFlag(MergeIdenticalObjects) && !isCanceled())
            {
                pass = performMergeIdenticalObjects() || pass;
            }
            if (currentSteps.testFlag(ShrinkObjectStorage) && !isCanceled())
            {
                pass = performShrinkObjectStorage() || pass;
            }
            if (currentSteps.testFlag(RecompressFlateStreams) && !isCanceled())
            {
                pass = performRecompressFlateStreams() || pass;
            }
        }

        if (m_progress && currentSteps)
        {
            m_progress->step();
        }
    }
    if (m_progress && activeStageCount > 0)
    {
        m_progress->finish();
    }
    Q_EMIT optimizationFinished();
}

void PDFOptimizer::reportProgress(const QString& text)
{
    // The thread of optimize: the progress of the caller (PdfTool prints the texts), then the
    // signal of the old dialogs (queued to their GUI thread)
    if (m_progress)
    {
        m_progress->addMessage(text);
    }
    Q_EMIT optimizationProgress(text);
}

bool PDFOptimizer::performDereferenceSimpleObjects()
{
    std::atomic<PDFInteger> counter = 0;

    PDFObjectStorage::PDFObjects objects =  m_storage.getObjects();
    auto processEntry = [this, &counter](PDFObjectStorage::Entry& entry)
    {
        if (isCanceled())
        {
            return;
        }

        PDFRemoveSimpleObjectsVisitor visitor(&m_storage, &counter);
        entry.object.accept(&visitor);
        entry.object = visitor.getObject();
    };

    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, objects.begin(), objects.end(), processEntry);
    m_storage.setObjects(qMove(objects));
    m_statistics.simpleObjectsDereferenced += counter.load();
    reportProgress(tr("Simple objects dereferenced and embedded: %1").arg(counter.load()));

    return false;
}

bool PDFOptimizer::performRemoveNullObjects()
{
    std::atomic<PDFInteger> counter = 0;

    PDFObjectStorage::PDFObjects objects =  m_storage.getObjects();
    auto processEntry = [this, &counter](PDFObjectStorage::Entry& entry)
    {
        if (isCanceled())
        {
            return;
        }

        PDFRemoveNullDictionaryEntriesVisitor visitor(&m_storage, &counter);
        entry.object.accept(&visitor);
        entry.object = visitor.getObject();
    };

    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, objects.begin(), objects.end(), processEntry);
    m_storage.setObjects(qMove(objects));
    m_statistics.nullEntriesRemoved += counter.load();
    reportProgress(tr("Null objects entries from dictionaries removed: %1").arg(counter.load()));

    return false;
}

bool PDFOptimizer::performRemoveUnusedObjects()
{
    std::atomic<PDFInteger> counter = 0;
    PDFObjectStorage::PDFObjects objects =  m_storage.getObjects();
    std::set<PDFObjectReference> references = PDFObjectUtils::getReferences({ m_storage.getTrailerDictionary() }, m_storage);

    PDFIntegerRange<size_t> range(0, objects.size());
    auto processEntry = [&counter, &objects, &references](size_t index)
    {
        PDFObjectStorage::Entry& entry = objects[index];
        PDFObjectReference reference(PDFInteger(index), entry.generation);
        if (!references.count(reference) && !entry.object.isNull())
        {
            entry.object = PDFObject();
            ++counter;
        }
    };

    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, range.begin(), range.end(), processEntry);
    m_storage.setObjects(qMove(objects));
    m_statistics.unusedObjectsRemoved += counter.load();
    reportProgress(tr("Unused objects removed: %1").arg(counter.load()));

    return counter > 0;
}

/// Helpers of the optimizer
class PDFOptimizerHelper
{
public:
    PDFOptimizerHelper() = delete;

    /// Limit of the nesting of the direct objects of one object (arrays and dictionaries inside of it)
    static constexpr int MAXIMUM_DEPTH = 64;

    /// Adds the references of an array or of one reference
    static void addReferences(const PDFObjectStorage& storage, const PDFObject& value, std::set<PDFObjectReference>& references)
    {
        if (value.isReference())
        {
            references.insert(value.getReference());
        }

        const PDFObject& resolved = storage.getObject(value);
        if (resolved.isArray())
        {
            const PDFArray* array = resolved.getArray();
            for (size_t i = 0, count = array->getCount(); i < count; ++i)
            {
                if (array->getItem(i).isReference())
                {
                    references.insert(array->getItem(i).getReference());
                }
            }
        }
    }

    /// Finds the objects used as annotations (/Annots of a page) and as layers (/OCGs of the
    /// optional content properties and of a membership dictionary) in an object, with its direct objects
    static void collectIdentityReferences(const PDFObjectStorage& storage, const PDFObject& object, std::set<PDFObjectReference>& references, int depth)
    {
        if (depth > MAXIMUM_DEPTH)
        {
            return;
        }

        const PDFDictionary* dictionary = nullptr;
        if (object.isDictionary())
        {
            dictionary = object.getDictionary();
        }
        else if (object.isStream())
        {
            dictionary = object.getStream()->getDictionary();
        }
        else if (object.isArray())
        {
            const PDFArray* array = object.getArray();
            for (size_t i = 0, count = array->getCount(); i < count; ++i)
            {
                collectIdentityReferences(storage, array->getItem(i), references, depth + 1);
            }
        }

        if (dictionary)
        {
            for (const char* key : { "Annots", "OCGs" })
            {
                if (dictionary->hasKey(key))
                {
                    addReferences(storage, dictionary->get(key), references);
                }
            }
            for (size_t i = 0, count = dictionary->getCount(); i < count; ++i)
            {
                collectIdentityReferences(storage, dictionary->getValue(i), references, depth + 1);
            }
        }
    }
};

bool PDFOptimizer::performMergeIdenticalObjects()
{
    std::atomic<PDFInteger> counter = 0;
    std::map<PDFObjectReference, PDFObjectReference> replacementMap;
    std::map<QByteArray, PDFObjectReference> serializedObjectToReference;
    PDFObjectStorage::PDFObjects objects =  m_storage.getObjects();
    std::vector<QByteArray> serializedObjects(objects.size());

    PDFIntegerRange<size_t> range(0, objects.size());
    auto serializeEntry = [this, &objects, &serializedObjects](size_t index)
    {
        const PDFObjectStorage::Entry& entry = objects[index];

        if (!entry.object.isNull() && !isCanceled())
        {
            serializedObjects[index] = PDFDocumentWriter::getSerializedObject(entry.object);
        }
    };
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, range.begin(), range.end(), serializeEntry);

    if (isCanceled())
    {
        // The objects were not all serialized, empty texts would be equal
        return false;
    }

    // An annotation or a layer has not to say its /Type: what uses it as one says it
    std::set<PDFObjectReference> identityReferences;
    for (const PDFObjectStorage::Entry& entry : objects)
    {
        PDFOptimizerHelper::collectIdentityReferences(m_storage, entry.object, identityReferences, 0);
    }

    // Find same object
    for (PDFInteger index : range)
    {
        const PDFObjectStorage::Entry& entry = objects[index];

        if (!entry.object.isNull())
        {
            // We do not merge objects, whose reference is their identity: pages, annotations,
            // layers (two layers of the same name can have different states)
            if (identityReferences.count(PDFObjectReference(index, entry.generation)))
            {
                continue;
            }

            if (const PDFDictionary* dictionary = m_storage.getDictionaryFromObject(entry.object))
            {
                PDFObject nameObject = m_storage.getObject(dictionary->get("Type"));
                if (nameObject.isName())
                {
                    if (nameObject.getString() == "Page" || nameObject.getString() == "Annot" || nameObject.getString() == "OCG")
                    {
                        continue;
                    }
                }
            }

            PDFObjectReference currentReference(PDFInteger(index), objects[index].generation);
            const QByteArray& serializedObject = serializedObjects[index];
            if (!serializedObjectToReference.count(serializedObject))
            {
                serializedObjectToReference[serializedObject] = currentReference;
            }
            else
            {
                PDFObjectReference oldReference = currentReference;
                PDFObjectReference newReference = serializedObjectToReference.at(serializedObject);
                replacementMap[oldReference] = newReference;
                ++counter;
            }
        }
    }

    // Replace objects
    if (!replacementMap.empty())
    {
        for (size_t i = 0; i < objects.size(); ++i)
        {
            objects[i].object = PDFObjectUtils::replaceReferences(objects[i].object, replacementMap);
        }

        // No reference leads to a merged duplicate any more: it is gone also without the step
        // RemoveUnusedObjects - kept, it would be merged again by the next pass, forever
        for (const auto& replacement : replacementMap)
        {
            objects[size_t(replacement.first.objectNumber)].object = PDFObject();
        }
        PDFObject trailerDictionary = PDFObjectUtils::replaceReferences(m_storage.getTrailerDictionary(), replacementMap);
        m_storage.setTrailerDictionary(trailerDictionary);
    }

    m_storage.setObjects(qMove(objects));
    m_statistics.identicalObjectsMerged += counter.load();
    reportProgress(tr("Identical objects merged: %1").arg(counter.load()));

    return counter > 0;
}

bool PDFOptimizer::performShrinkObjectStorage()
{
    std::map<PDFObjectReference, PDFObjectReference> replacementMap;
    PDFObjectStorage::PDFObjects objects =  m_storage.getObjects();

    auto isFree = [](const PDFObjectStorage::Entry& entry)
    {
        return entry.object.isNull() && entry.generation < PDF_MAX_OBJECT_GENERATION;
    };
    auto isOccupied = [](const PDFObjectStorage::Entry& entry)
    {
        return !entry.object.isNull();
    };

    // Make list of free usable indices
    std::vector<size_t> freeIndices;
    freeIndices.reserve(objects.size() / 8);

    const size_t objectCount = objects.size();
    for (size_t sourceIndex = 1; sourceIndex < objectCount; ++sourceIndex)
    {
        if (isFree(objects[sourceIndex]))
        {
            freeIndices.push_back(sourceIndex);
        }
    }
    std::reverse(freeIndices.begin(), freeIndices.end());

    // The objects, which belonged to the removed annotations, are known by their numbers
    std::set<PDFInteger> releasedObjects;
    for (const PDFInteger objectNumber : m_storage.getReleasedObjects())
    {
        if (objectNumber > 0 && size_t(objectNumber) < objectCount && isOccupied(objects[size_t(objectNumber)]))
        {
            releasedObjects.insert(objectNumber);
        }
    }

    // Move objects to free entries
    for (size_t sourceIndex = objectCount - 1; sourceIndex > 0; --sourceIndex)
    {
        if (freeIndices.empty())
        {
            // Jakub Melka: We have run out of free indices
            break;
        }

        PDFObjectStorage::Entry& sourceEntry = objects[sourceIndex];
        if (isOccupied(sourceEntry))
        {
            size_t targetIndex = freeIndices.back();
            freeIndices.pop_back();

            if (targetIndex >= sourceIndex)
            {
                break;
            }

            PDFObjectStorage::Entry& targetEntry = objects[targetIndex];
            Q_ASSERT(isFree(targetEntry));

            ++targetEntry.generation;
            targetEntry.object = qMove(sourceEntry.object);
            sourceEntry.object = PDFObject();

            replacementMap[PDFObjectReference(PDFInteger(sourceIndex), sourceEntry.generation)] = PDFObjectReference(PDFInteger(targetIndex), targetEntry.generation);
            if (releasedObjects.erase(PDFInteger(sourceIndex)) > 0)
            {
                releasedObjects.insert(PDFInteger(targetIndex));
            }
        }
    }

    // Shrink objects array
    for (size_t sourceIndex = objectCount - 1; sourceIndex > 0; --sourceIndex)
    {
        if (isOccupied(objects[sourceIndex]))
        {
            objects.resize(sourceIndex + 1);
            break;
        }
    }

    // Update objects
    if (!replacementMap.empty())
    {
        for (size_t i = 0; i < objects.size(); ++i)
        {
            objects[i].object = PDFObjectUtils::replaceReferences(objects[i].object, replacementMap);
        }
        PDFObject trailerDictionary = PDFObjectUtils::replaceReferences(m_storage.getTrailerDictionary(), replacementMap);

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Size");
        factory << PDFInteger(objects.size());
        factory.endDictionaryItem();
        factory.endDictionary();

        trailerDictionary = PDFObjectManipulator::merge(trailerDictionary, factory.takeObject(), PDFObjectManipulator::NoFlag);
        m_storage.setTrailerDictionary(trailerDictionary);
    }

    // The object list is shorter: a reference to an empty entry can lead behind it now
    const size_t newObjectCount = objects.size();
    m_storage.setObjects(qMove(objects));
    m_storage.setReleasedObjects(std::move(releasedObjects));
    PDFObjectUtils::reserveDanglingReferences(m_storage);
    m_statistics.objectEntriesShrunk += qint64(objectCount - newObjectCount);
    reportProgress(tr("Object list shrinked by: %1").arg(objectCount - newObjectCount));

    return false;
}

bool PDFOptimizer::performRecompressFlateStreams()
{
    std::atomic<PDFInteger> bytesSaved = 0;
    std::atomic<PDFInteger> streamsRecompressed = 0;

    PDFObjectStorage::PDFObjects objects =  m_storage.getObjects();
    auto processEntry = [this, &bytesSaved, &streamsRecompressed](PDFObjectStorage::Entry& entry)
    {
        if (entry.object.isStream() && !isCanceled())
        {
            const PDFStream* stream = entry.object.getStream();
            const PDFDictionary* dictionary = stream->getDictionary();

            if (dictionary->hasKey("F"))
            {
                // External file stream, we do not recompress it
                return;
            }

            PDFStreamFilterStorage::StreamFilters streamFilters = PDFStreamFilterStorage::getStreamFilters(stream, std::bind(QOverload<const PDFObject&>::of(&PDFObjectStorage::getObject), &m_storage, std::placeholders::_1));

            if (streamFilters.filterObjects.empty())
            {
                // No filters
                return;
            }

            // The first filter of the list decodes the stored data ([/ASCII85Decode /FlateDecode]
            // stores ASCII85 text, [/FlateDecode /DCTDecode] a deflated JPEG)
            const PDFStreamFilter* streamFilter = streamFilters.filterObjects.front();
            if (dynamic_cast<const PDFFlateDecodeFilter*>(streamFilter))
            {
                // Try to recompress. If we end with less data, then we use recompressed stream.
                // A damaged stream stays as it is: one stream never fails the whole file.
                QByteArray recompressedData;
                try
                {
                    recompressedData = PDFFlateDecodeFilter::recompress(*stream->getContent());
                }
                catch (const PDFException&)
                {
                    return;
                }

                const PDFInteger currentBytesSaved = stream->getContent()->size() - recompressedData.size();
                if (currentBytesSaved > 0)
                {
                    bytesSaved += currentBytesSaved;
                    ++streamsRecompressed;
                    PDFDictionaryBuilder updatedDictionary(*dictionary);
                    updatedDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(recompressedData.size()));
                    entry.object = PDFObject::createStream(PDFStream(qMove(updatedDictionary), qMove(recompressedData)));
                }
            }
        }
    };

    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, objects.begin(), objects.end(), processEntry);
    m_storage.setObjects(qMove(objects));
    m_statistics.streamsRecompressed += streamsRecompressed.load();
    m_statistics.recompressedBytesSaved += bytesSaved.load();
    reportProgress(tr("Bytes saved by recompressing stream: %1").arg(bytesSaved.load()));

    return false;
}

}   // namespace pdf

#include "moc_pdfoptimizer.cpp"
