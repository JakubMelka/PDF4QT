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

#include "pdfocrlanguages.h"
#include "pdfocrengine.h"
#include "pdfocrmodelmanager.h"

#include <QSet>

#include <algorithm>
#include <map>

namespace pdf
{

/// Helpers of the language list
class PDFOCRLanguageListHelper
{
public:
    PDFOCRLanguageListHelper() = delete;

    /// The others are sorted by their name, then by their code (no locale: the list is data)
    static bool isBefore(const PDFOCRLanguageEntry& left, const PDFOCRLanguageEntry& right)
    {
        const int byName = QString::compare(left.name, right.name, Qt::CaseInsensitive);
        if (byName != 0)
        {
            return byName < 0;
        }
        return left.modelId < right.modelId;
    }
};

PDFOCRLanguageListData PDFOCRLanguageList::create(const PDFOCRModelManager* modelManager, const PDFOCRConfiguration& configuration)
{
    PDFOCRLanguageListData data;
    data.outcome = PDFOCRPartOutcome::done();
    data.engineId = configuration.engineId;

    // An engine, which is not registered or determines its languages itself, has no list (and no
    // manager of the models)
    std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(configuration.engineId);
    if (!factory || !factory->usesManagedModels() || !modelManager)
    {
        return data;
    }
    data.hasManagedModels = true;

    const QSet<QString> selected(configuration.languages.cbegin(), configuration.languages.cend());

    // One entry per language code of the engine and the profile; a usable model makes the entry
    // installed. Bounded by the models of the list (a copy taken once).
    std::map<QString, PDFOCRLanguageEntry> entries;
    for (const PDFOCRModelInfo& model : modelManager->getModels())
    {
        if (model.engineId != configuration.engineId || model.profile != configuration.profile || model.isOrientationData() || model.language.isEmpty())
        {
            continue;
        }

        if (model.isHidden && !selected.contains(model.language))
        {
            continue;
        }

        PDFOCRLanguageEntry& entry = entries[model.language];
        entry.modelId = model.language;
        if (entry.name.isEmpty())
        {
            entry.name = model.name;
        }

        if (model.isUsable())
        {
            // The installed model decides the size, the first one is kept
            if (!entry.isInstalled)
            {
                entry.size = model.size;
            }
            entry.isInstalled = true;
        }
        else if (!entry.isInstalled && entry.size == 0)
        {
            entry.size = model.size;
        }

        if (model.origin == PDFOCRModelOrigin::BuiltIn && model.isUsable())
        {
            entry.isBuiltIn = true;
        }
    }

    // The checked languages first, in the order of the configuration (also those the list does
    // not know: they are not installed)
    QSet<QString> listed;
    for (const QString& language : configuration.languages)
    {
        if (listed.contains(language))
        {
            continue;
        }
        listed.insert(language);

        PDFOCRLanguageEntry entry;
        auto it = entries.find(language);
        if (it != entries.end())
        {
            entry = it->second;
            entries.erase(it);
        }
        else
        {
            entry.modelId = language;
        }

        if (entry.name.isEmpty())
        {
            entry.name = language;
        }
        entry.isSelected = true;
        data.languages.push_back(std::move(entry));
    }

    // Then the others by their name
    std::vector<PDFOCRLanguageEntry> others;
    others.reserve(entries.size());
    for (auto& item : entries)
    {
        PDFOCRLanguageEntry& entry = item.second;
        if (entry.name.isEmpty())
        {
            entry.name = entry.modelId;
        }
        others.push_back(std::move(entry));
    }
    std::sort(others.begin(), others.end(), &PDFOCRLanguageListHelper::isBefore);
    data.languages.insert(data.languages.end(), std::make_move_iterator(others.begin()), std::make_move_iterator(others.end()));

    // The models of the checked languages, which are not installed (with their dependencies):
    // the callout of the missing models; never downloaded here
    data.missingModels = modelManager->getMissingModels(configuration.engineId, configuration.languages, configuration.profile);
    return data;
}

}   // namespace pdf
