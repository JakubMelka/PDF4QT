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

#ifndef PDFOCRLANGUAGES_H
#define PDFOCRLANGUAGES_H

#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrparts.h"

#include <QStringList>

#include <vector>

namespace pdf
{

class PDFOCRModelManager;

/// One language of the languages menu
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRLanguageEntry
{
    QString modelId;            ///< The language code of the configuration ("ces", "ces@<import>")
    QString name;               ///< The name of the language from the model list (the catalog), the code without one; never translated here
    bool isInstalled = false;
    bool isBuiltIn = false;
    bool isSelected = false;    ///< In the configuration the list was made for
    qint64 size = 0;            ///< The size of the model file in bytes (of the catalog for a model not installed); 0 = unknown
};

/// The languages of one engine and one profile of the models, as data of the menu button
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRLanguageListData
{
    PDFOCRPartOutcome outcome;                  ///< NotBuilt until stage O2: the list below is empty and means nothing
    QString engineId;
    bool hasManagedModels = false;              ///< false = an engine without managed models (no list, no manager)
    std::vector<PDFOCRLanguageEntry> languages; ///< Selected first in the order of the configuration, then the others by name
    QStringList missingModels;                  ///< Selected, not installed (the callout "models are not installed")
};

/// THE LANGUAGE LIST OF AN ENGINE AND A PROFILE (requirement W19, list part). BUILT BY STAGE O2
/// (package of the settings); the manager of the models (download, import, remove) is stage O5 and
/// is opened through PDFOCRRuntime::openLanguageManager.
///
/// A PURE FUNCTION of the model manager's current list and a configuration: no file access (the
/// scan of the folders is PDFOCRRuntime::refreshModels), no network, no locale. Called in the
/// thread of the model manager (GUI) after PDFOCRRuntime::modelsRefreshed.
///
/// The list: every language of the engine and the profile, which the model list knows (usable
/// ones and those of the catalog to download), one entry per language code; orientation data
/// and hidden models are left out unless checked; a checked language the list does not know is
/// an entry too (not installed). An engine, which is not registered, or one without managed
/// models gives no list. The outcome is Done.
///
/// Bounds: linear in the models of the catalog (PDFOCRCatalog bounds their count) and the 32
/// languages of a configuration; the sort is n log n.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRLanguageList
{
public:
    PDFOCRLanguageList() = delete;

    static PDFOCRLanguageListData create(const PDFOCRModelManager* modelManager, const PDFOCRConfiguration& configuration);
};

}   // namespace pdf

#endif // PDFOCRLANGUAGES_H
