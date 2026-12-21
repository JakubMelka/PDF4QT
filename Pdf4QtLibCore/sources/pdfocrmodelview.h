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

#ifndef PDFOCRMODELVIEW_H
#define PDFOCRMODELVIEW_H

#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrmodelmanager.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace pdf
{

/// The filter "Models" of the language manager (frame convert-ocr-languages-menus)
enum class PDFOCRModelViewProfile
{
    All,        ///< "All models"
    Fast,
    Standard,
    Quality     ///< PDFOCRModelProfile::Best
};

/// The filter "State" of the language manager (frame convert-ocr-languages-menus)
enum class PDFOCRModelViewState
{
    All,                    ///< "All states"
    InstalledAndBuiltIn,    ///< Every usable model
    BuiltIn,
    Installed,              ///< Downloaded or imported (also one with an update)
    Available,              ///< "Available for download"
    UpdateAvailable,
    Downloading,            ///< Downloading or being verified
    Error                   ///< Failed or incompatible
};

/// What the filter row of the language manager says
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRModelViewFilter
{
    QString search;         ///< "Name or code, for example Czech or ces"
    PDFOCRModelViewProfile profile = PDFOCRModelViewProfile::All;
    PDFOCRModelViewState state = PDFOCRModelViewState::All;

    bool operator==(const PDFOCRModelViewFilter&) const = default;
};

/// What the buttons of the language manager may do with a selection: the lists are the models of
/// the selection each button works on (a button is enabled when its list is not empty)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRModelViewActions
{
    int selectedModels = 0;         ///< Models of the selection that exist
    qint64 selectedBytes = 0;       ///< "2 models selected, 15.9 MB"
    QStringList downloadIds;        ///< "Download": not installed
    QStringList updateIds;          ///< "Update": installed, the catalog has a newer file
    QStringList cancelIds;          ///< "Cancel Download": being downloaded or waiting
    QStringList retryIds;           ///< "Retry": a download of the catalog that failed
    QStringList removeIds;          ///< "Remove User Model": downloaded or imported, not in work
    qint64 downloadBytes = 0;       ///< "Download 15.9 MB": downloadIds, updateIds and retryIds together
    qint64 removeBytes = 0;         ///< "2 models selected, 28.1 MB" of the removal question
};

/// THE LANGUAGE MANAGER WITHOUT WIDGETS (stage O5, package LANG): what its table shows and what
/// its buttons may do, as pure functions over the model list of PDFOCRModelManager::getModels.
/// The dialog of the application (one per window) keeps the list it got at the last
/// PDFOCRRuntime::modelsRefreshed / modelStatesChanged and asks these functions; nothing here
/// touches the manager, a file or the network, and nothing is kept.
///
/// Costs: every function is linear in the models (the catalog shipped with the application has a
/// few hundred entries; a list of more than MAXIMUM_MODELS models is cut there, so a hostile user
/// folder cannot make the dialog walk without an end). A selection is looked up by a set of its
/// identifiers, never model by model.
///
/// THE RULES (each with its row in UnitTestsOCRLanguages):
/// - the search matches the NAME and the CODE of a language (PDFOCRModelInfo::name / language),
///   case-insensitive, as a substring; it is trimmed and cut to MAXIMUM_SEARCH_LENGTH characters;
///   an empty search matches everything;
/// - the filter State maps the states as the enumerators say; Verifying counts as Downloading,
///   Incompatible as Error;
/// - Download: the state Available. Update: UpdateAvailable. Cancel Download: Downloading (a
///   model being verified cannot be canceled - its file is complete). Retry: Error of a model of
///   the catalog (not of an imported one). Remove User Model: the origin Downloaded or Imported
///   and not Downloading / Verifying; never a built-in model;
/// - a hidden model (PDFOCRModelInfo::isHidden) stays in the table of the manager (it is only
///   left out of the language lists of the tools) and is told apart by its row.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRModelView
{
public:
    PDFOCRModelView() = delete;

    static constexpr int MAXIMUM_MODELS = 4096;
    static constexpr int MAXIMUM_SEARCH_LENGTH = 64;

    /// The search as the rules read it (trimmed, cut, case folded)
    static QString normalizeSearch(const QString& search);

    /// The model passes the filter
    static bool matches(const PDFOCRModelInfo& model, const PDFOCRModelViewFilter& filter);

    /// The rows of the table: the models that pass the filter, in the order of \p models (the
    /// dialog sorts them by the column the user chose), at most MAXIMUM_MODELS
    static std::vector<PDFOCRModelInfo> filter(const std::vector<PDFOCRModelInfo>& models, const PDFOCRModelViewFilter& filter);

    static bool canDownload(const PDFOCRModelInfo& model);
    static bool canUpdate(const PDFOCRModelInfo& model);
    static bool canCancelDownload(const PDFOCRModelInfo& model);
    static bool canRetry(const PDFOCRModelInfo& model);
    static bool canRemove(const PDFOCRModelInfo& model);

    /// What the buttons may do with the selection; an identifier of \p selectedIds that is no
    /// model of \p models is ignored
    static PDFOCRModelViewActions getActions(const std::vector<PDFOCRModelInfo>& models, const QStringList& selectedIds);
};

}   // namespace pdf

#endif // PDFOCRMODELVIEW_H
