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

#ifndef PDFOCRSETTINGS_H
#define PDFOCRSETTINGS_H

#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrsettingsstorage.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <optional>
#include <utility>

namespace pdf
{

class PDFOCRModelManager;
struct PDFOCRApplyRequest;
struct PDFOCRRunPolicy;

// The storage the settings are kept in (PDFOCRSettingsStorage, PDFOCRMemorySettingsStorage) is
// declared in pdfocrsettingsstorage.h: a header of Qt Core only.

/// The export options the tool remembers (inventory 4.1, EX06)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRExportOptions
{
    enum class Format
    {
        Text,
        Hocr,
        Alto,
        Tsv
    };

    enum class PageSeparator
    {
        None,
        FormFeed,
        Label
    };

    Format format = Format::Text;
    bool preserveLines = true;
    bool joinHyphenated = false;
    bool normalizeNfc = false;
    PageSeparator pageSeparator = PageSeparator::Label;

    /// The resolution of the coordinates of a structured export; 0 = the resolution of the
    /// recognition of each page, else MINIMUM_DPI to MAXIMUM_DPI
    int dpi = 0;
    bool writeConfidence = true;
    bool isFilePerPage = false;

    static constexpr int MINIMUM_DPI = 72;
    static constexpr int MAXIMUM_DPI = 1200;

    QJsonObject toJson() const;

    /// Reads the options; a missing or unknown value and a value outside of its range keep the default
    static PDFOCRExportOptions fromJson(const QJsonObject& object);

    bool operator==(const PDFOCRExportOptions&) const = default;
};

/// What the load rules need to know about the application (inputs: the core reads no locale and
/// no registry inside of the rules)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRSettingsContext
{
    /// The language of the user interface ("cs", "cs_CZ", "en-US"); empty = not known
    QString uiLanguage;

    /// The identifiers of the available engines, in the order of the registry; empty = no engine
    QStringList availableEngines;

    /// The language model can be used with the engine and the profile; null = none can
    std::function<bool(const QString& engineId, const QString& language, PDFOCRModelProfile profile)> isLanguageUsable;

    /// The identifiers of the models, which are missing for the languages; null = none is missing
    std::function<QStringList(const QString& engineId, const QStringList& languages, PDFOCRModelProfile profile)> getMissingModels;

    /// The context of the registered engines and of a model manager (may be nullptr: no model is
    /// usable and none is reported missing)
    static PDFOCRSettingsContext create(const QString& uiLanguage, const PDFOCRModelManager* modelManager);
};

/// The last configuration as it was loaded
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRLoadedConfiguration
{
    PDFOCRConfiguration configuration;      ///< Always usable as the start of the settings
    bool isStored = false;                  ///< A stored configuration was read and accepted
    bool isEngineReplaced = false;          ///< The stored engine is not available: the first available one was taken
    bool areLanguagesSuggested = false;     ///< The languages were empty: the language of the user interface or "eng"
    QStringList errors;                     ///< Why a stored configuration was refused (PDFOCRConfiguration::validate); empty otherwise
};

/// A profile as it was loaded
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRLoadedProfile
{
    enum class Status
    {
        Loaded,             ///< The profile can be used as it is
        MissingModels,      ///< The profile is valid, but models of its languages are not installed (missingModels); it never falls back to other models
        EngineUnavailable,  ///< The profile belongs to an engine, which is not available: it is not loaded (frame convert-ocr-profile-other-engine)
        NotFound,           ///< No profile of the name
        Invalid             ///< The stored value is damaged or refused by PDFOCRConfiguration::validate (errors)
    };

    Status status = Status::NotFound;
    PDFOCRProfile profile;          ///< Loaded and MissingModels: the profile; EngineUnavailable: the profile as stored (its engine names the reason)
    QStringList missingModels;      ///< Identifiers of the models (PDFOCRModelManager::getMissingModels)
    QStringList errors;
    bool areLanguagesSuggested = false; ///< The stored profile had no languages: they were suggested by the language rule (saveProfile never stores such a profile)
};

/// THE SETTINGS OF THE TOOL OVER A STORAGE (requirement W09): the last configuration, the named
/// profiles, the export options - and plain JSON objects for the parts of later stages (the batch
/// in O6, Prepare Scanned Pages in O8, the options of the apply in O2), so no later stage changes
/// the storage. A value object: cheap to create, it only holds the pointer of the storage.
///
/// LOAD RULES (inventory ST11, ST13, W09):
///   - the last configuration: a missing or damaged value gives the default configuration; a
///     stored engine, which is not available, is replaced by the first available one (no engine at
///     all keeps the stored identifier: the page shows "no engine"); empty languages become the
///     language of the user interface when its model is usable with the engine and the profile,
///     else "eng"; what PDFOCRConfiguration::validate refuses after that is dropped whole and the
///     default configuration is taken by the same rules (errors says why);
///   - a profile of an engine that is not available is NOT loaded; a profile whose models are
///     missing is returned with the list of the models and the status MissingModels - the caller
///     shows the callout, nothing falls back to another model;
///   - one home per value: nothing stored here is a parameter of PDFDocumentToolOcr in the
///     parameter model of the shell.
///
/// The lossy compression of a stored configuration is stored as it is (the confirmation of its
/// preview is never stored: a lossy mode is confirmed again after every start). It is the value of
/// the Output section only: a write takes the compression of its request (PDFOCRApplyRequest,
/// PDFOCRHeadlessRequest), never the one of a configuration.
///
/// Thread: the thread of the storage. No function asks, waits or reads a locale.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRSettings
{
public:
    /// \p storage may be nullptr: every load gives the defaults and every save fails
    explicit PDFOCRSettings(PDFOCRSettingsStorage* storage);

    /// The scopes of the storage (the first three are used by this class)
    static constexpr const char* SCOPE_TOOL = "recognize";              ///< Recognize Text: NAME_CONFIGURATION, NAME_EXPORT_OPTIONS and the objects of its parts
    static constexpr const char* SCOPE_PROFILE = "profile";            ///< One value per profile, the name is the name of the profile
    static constexpr const char* SCOPE_BATCH = "batch";                ///< Batch Recognize Text (stage O6)
    static constexpr const char* SCOPE_PREPARE_SCANS = "prepare-scans"; ///< Prepare Scanned Pages (stage O8)

    static constexpr const char* NAME_CONFIGURATION = "configuration";
    static constexpr const char* NAME_EXPORT_OPTIONS = "exportOptions";
    static constexpr const char* NAME_APPLY_OPTIONS = "applyOptions";  ///< "Only reviewed words", "Keep review data" (stage O2)
    static constexpr const char* NAME_RUN_POLICY = "runPolicy";        ///< "Pages with text and scanned images", "Reduce resolution of large pages" (stage O2)

    /// "Reduce resolution of large pages" without a stored value (frame convert-ocr-section-image: on)
    static constexpr bool DEFAULT_REDUCE_LARGE_PAGES = true;

    // ------------------------------------------------------------------ the last configuration

    PDFOCRLoadedConfiguration loadConfiguration(const PDFOCRSettingsContext& context) const;

    /// Stores the configuration, when PDFOCRConfiguration::validate accepts it (an empty list of
    /// languages is stored: the next load suggests them again). \returns it was stored
    bool saveConfiguration(const PDFOCRConfiguration& configuration);

    // ------------------------------------------------------------------ profiles

    /// The names of the stored profiles, ascending
    QStringList getProfileNames() const;

    PDFOCRLoadedProfile loadProfile(const QString& name, const PDFOCRSettingsContext& context) const;

    /// Stores the profile under its name (a profile of the same name is replaced, ST12). Refused:
    /// an invalid name (PDFOCRSettingsStorage::isValidName of the trimmed name), a configuration
    /// PDFOCRConfiguration::validate refuses (also empty languages: a profile is complete), a new
    /// name when MAXIMUM_NAMES profiles exist.
    bool saveProfile(const PDFOCRProfile& profile);

    bool removeProfile(const QString& name);

    // ------------------------------------------------------------------ export options

    PDFOCRExportOptions loadExportOptions() const;
    bool saveExportOptions(const PDFOCRExportOptions& options);

    // ------------------------------------------------------------------ decisions of a run, options of a write (O2)

    /// Reads the stored decisions of a run (NAME_RUN_POLICY) into \p policy. LOAD RULE: a missing
    /// or damaged value gives mixedPages Skip and allowReducedResolution DEFAULT_REDUCE_LARGE_PAGES;
    /// a field of another type or out of its range gives its own default alone. correctedPages is
    /// never stored (a choice of each run, frame convert-ocr-corrections-exist): it stays as it is.
    void loadRunPolicy(PDFOCRRunPolicy* policy) const;

    /// Stores mixedPages and allowReducedResolution of \p policy. \returns it was stored
    bool saveRunPolicy(const PDFOCRRunPolicy& policy);

    /// Reads "Only reviewed words" (NAME_APPLY_OPTIONS) into \p request; a missing or damaged value
    /// or a value of another type gives false. Nothing else of the request is stored here: the
    /// compression and "Keep review data" are values of the configuration (compression,
    /// keepReviewDataInDocument) and the confirmation of a lossy compression is never stored.
    void loadApplyOptions(PDFOCRApplyRequest* request) const;

    /// Stores onlyReviewedWords of \p request. \returns it was stored
    bool saveApplyOptions(const PDFOCRApplyRequest& request);

    // ------------------------------------------------------------------ objects of the parts

    /// A stored JSON object; empty when it is missing or damaged. The reader validates its fields.
    QJsonObject readObject(const char* scope, const QString& name) const;
    bool writeObject(const char* scope, const QString& name, const QJsonObject& object);

    // ------------------------------------------------------------------ the rules as functions

    /// The language model the tool suggests for a language of the user interface (nine languages
    /// have their model; every other one gives "eng")
    static QString getModelLanguageOfUi(const QString& uiLanguage);

    /// Applies the rules of the engine and of the languages to a configuration (see the class);
    /// the flags of \p loaded say what was changed
    static void applyLoadRules(PDFOCRLoadedConfiguration* loaded, const PDFOCRSettingsContext& context);

    /// The rule of the languages alone: empty languages become the language of the user interface
    /// when its model is usable, else "eng". \returns the languages were suggested (they were empty)
    static bool suggestLanguages(PDFOCRConfiguration* configuration, const PDFOCRSettingsContext& context);

private:
    PDFOCRSettingsStorage* m_storage = nullptr;
};

}   // namespace pdf

#endif // PDFOCRSETTINGS_H
