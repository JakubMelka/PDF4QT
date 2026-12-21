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

#include "pdfocrmodelview.h"

#include <QSet>

namespace pdf
{

/// The two filters of the language manager, each on its own
class PDFOCRModelViewHelper
{
public:
    static bool matchesProfile(const PDFOCRModelInfo& model, PDFOCRModelViewProfile profile);
    static bool matchesState(const PDFOCRModelInfo& model, PDFOCRModelViewState state);
};

bool PDFOCRModelViewHelper::matchesProfile(const PDFOCRModelInfo& model, PDFOCRModelViewProfile profile)
{
    switch (profile)
    {
        case PDFOCRModelViewProfile::All:
            return true;

        case PDFOCRModelViewProfile::Fast:
            return model.profile == PDFOCRModelProfile::Fast;

        case PDFOCRModelViewProfile::Standard:
            return model.profile == PDFOCRModelProfile::Standard;

        case PDFOCRModelViewProfile::Quality:
            return model.profile == PDFOCRModelProfile::Best;
    }

    return false;
}

bool PDFOCRModelViewHelper::matchesState(const PDFOCRModelInfo& model, PDFOCRModelViewState state)
{
    switch (state)
    {
        case PDFOCRModelViewState::All:
            return true;

        case PDFOCRModelViewState::InstalledAndBuiltIn:
            return model.isUsable();

        case PDFOCRModelViewState::BuiltIn:
            return model.state == PDFOCRModelState::BuiltIn;

        case PDFOCRModelViewState::Installed:
            return model.state == PDFOCRModelState::Installed || model.state == PDFOCRModelState::UpdateAvailable;

        case PDFOCRModelViewState::Available:
            return model.state == PDFOCRModelState::Available;

        case PDFOCRModelViewState::UpdateAvailable:
            return model.state == PDFOCRModelState::UpdateAvailable;

        case PDFOCRModelViewState::Downloading:
            return model.state == PDFOCRModelState::Downloading || model.state == PDFOCRModelState::Verifying;

        case PDFOCRModelViewState::Error:
            return model.state == PDFOCRModelState::Error || model.state == PDFOCRModelState::Incompatible;
    }

    return false;
}

QString PDFOCRModelView::normalizeSearch(const QString& search)
{
    return search.trimmed().left(MAXIMUM_SEARCH_LENGTH).toCaseFolded();
}

bool PDFOCRModelView::matches(const PDFOCRModelInfo& model, const PDFOCRModelViewFilter& filter)
{
    if (!PDFOCRModelViewHelper::matchesProfile(model, filter.profile) || !PDFOCRModelViewHelper::matchesState(model, filter.state))
    {
        return false;
    }

    const QString search = normalizeSearch(filter.search);
    return search.isEmpty() || model.name.toCaseFolded().contains(search) || model.language.toCaseFolded().contains(search);
}

std::vector<PDFOCRModelInfo> PDFOCRModelView::filter(const std::vector<PDFOCRModelInfo>& models, const PDFOCRModelViewFilter& filter)
{
    // The search is folded once, not per model
    PDFOCRModelViewFilter normalizedFilter = filter;
    normalizedFilter.search = normalizeSearch(filter.search);

    std::vector<PDFOCRModelInfo> rows;
    for (const PDFOCRModelInfo& model : models)
    {
        if (rows.size() >= size_t(MAXIMUM_MODELS))
        {
            break;
        }

        if (matches(model, normalizedFilter))
        {
            rows.push_back(model);
        }
    }

    return rows;
}

bool PDFOCRModelView::canDownload(const PDFOCRModelInfo& model)
{
    return model.state == PDFOCRModelState::Available;
}

bool PDFOCRModelView::canUpdate(const PDFOCRModelInfo& model)
{
    return model.state == PDFOCRModelState::UpdateAvailable;
}

bool PDFOCRModelView::canCancelDownload(const PDFOCRModelInfo& model)
{
    return model.state == PDFOCRModelState::Downloading;
}

bool PDFOCRModelView::canRetry(const PDFOCRModelInfo& model)
{
    return model.state == PDFOCRModelState::Error && model.origin != PDFOCRModelOrigin::Imported;
}

bool PDFOCRModelView::canRemove(const PDFOCRModelInfo& model)
{
    if (model.state == PDFOCRModelState::Downloading || model.state == PDFOCRModelState::Verifying)
    {
        return false;
    }

    return model.origin == PDFOCRModelOrigin::Downloaded || model.origin == PDFOCRModelOrigin::Imported;
}

PDFOCRModelViewActions PDFOCRModelView::getActions(const std::vector<PDFOCRModelInfo>& models, const QStringList& selectedIds)
{
    PDFOCRModelViewActions actions;
    if (selectedIds.isEmpty())
    {
        return actions;
    }

    const QSet<QString> selection(selectedIds.cbegin(), selectedIds.cend());
    for (const PDFOCRModelInfo& model : models)
    {
        if (!selection.contains(model.id))
        {
            continue;
        }

        ++actions.selectedModels;
        actions.selectedBytes += qMax(qint64(0), model.size);

        const bool isDownload = canDownload(model);
        const bool isUpdate = canUpdate(model);
        const bool isRetry = canRetry(model);
        if (isDownload)
        {
            actions.downloadIds << model.id;
        }
        if (isUpdate)
        {
            actions.updateIds << model.id;
        }
        if (isRetry)
        {
            actions.retryIds << model.id;
        }
        if (isDownload || isUpdate || isRetry)
        {
            actions.downloadBytes += qMax(qint64(0), model.size);
        }
        if (canCancelDownload(model))
        {
            actions.cancelIds << model.id;
        }
        if (canRemove(model))
        {
            actions.removeIds << model.id;
            actions.removeBytes += qMax(qint64(0), model.size);
        }
    }

    return actions;
}

}   // namespace pdf
