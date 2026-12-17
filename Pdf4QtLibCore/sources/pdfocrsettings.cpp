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

#include "pdfocrsettings.h"
#include "pdfocrapplyplan.h"
#include "pdfocrengine.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrrunplanner.h"

#include <QJsonDocument>

#include <memory>
#include <vector>

namespace pdf
{

/// Helpers of the settings of the tool
class PDFOCRSettingsHelper
{
public:
    PDFOCRSettingsHelper() = delete;

    /// The language, which stands for an empty list while a configuration is validated (an empty
    /// list is a valid stored state: the load suggests the languages)
    static constexpr const char* PLACEHOLDER_LANGUAGE = "eng";

    /// The stored JSON object of the value; empty optional when it is missing or no JSON object
    static std::optional<QJsonObject> readObject(const PDFOCRSettingsStorage* storage, const QString& scope, const QString& name)
    {
        if (!storage)
        {
            return std::nullopt;
        }

        const std::optional<QByteArray> value = storage->read(scope, name);
        if (!value || value->size() > PDFOCRSettingsStorage::MAXIMUM_VALUE_SIZE)
        {
            return std::nullopt;
        }

        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(*value, &error);
        if (error.error != QJsonParseError::NoError || !document.isObject())
        {
            return std::nullopt;
        }
        return document.object();
    }

    /// The errors of the configuration; an empty list of languages is no error here
    static QStringList validate(PDFOCRConfiguration configuration)
    {
        if (configuration.languages.isEmpty())
        {
            configuration.languages << QString::fromLatin1(PLACEHOLDER_LANGUAGE);
        }
        return configuration.validate();
    }

    static int readBoundedInt(const QJsonObject& object, const char* name, int minimum, int maximum, int defaultValue)
    {
        const QJsonValue value = object.value(QLatin1String(name));
        if (!value.isDouble())
        {
            return defaultValue;
        }

        const double number = value.toDouble();
        if (!(number >= minimum && number <= maximum) || number != double(int(number)))
        {
            return defaultValue;
        }
        return int(number);
    }
};

// -------------------------------------------------------------------------
// PDFOCRSettingsStorage
// -------------------------------------------------------------------------

PDFOCRSettingsStorage::~PDFOCRSettingsStorage() = default;

bool PDFOCRSettingsStorage::isValidName(const QString& name)
{
    if (name.isEmpty() || name.size() > MAXIMUM_NAME_LENGTH)
    {
        return false;
    }

    for (const QChar character : name)
    {
        if (character.unicode() < 0x20 || character.unicode() == 0x7F)
        {
            return false;
        }
    }
    return true;
}

// -------------------------------------------------------------------------
// PDFOCRMemorySettingsStorage
// -------------------------------------------------------------------------

std::optional<QByteArray> PDFOCRMemorySettingsStorage::read(const QString& scope, const QString& name) const
{
    auto it = m_values.find(std::make_pair(scope, name));
    if (it == m_values.end() || it->second.size() > MAXIMUM_VALUE_SIZE)
    {
        return std::nullopt;
    }
    return it->second;
}

bool PDFOCRMemorySettingsStorage::write(const QString& scope, const QString& name, const QByteArray& value)
{
    if (!isValidName(scope) || !isValidName(name) || value.size() > MAXIMUM_VALUE_SIZE)
    {
        return false;
    }

    const auto key = std::make_pair(scope, name);
    if (m_values.count(key) == 0 && list(scope).size() >= MAXIMUM_NAMES)
    {
        return false;
    }

    m_values[key] = value;
    return true;
}

bool PDFOCRMemorySettingsStorage::remove(const QString& scope, const QString& name)
{
    m_values.erase(std::make_pair(scope, name));
    return true;
}

QStringList PDFOCRMemorySettingsStorage::list(const QString& scope) const
{
    // The map is ordered by the scope and the name: the names of a scope are one ascending range
    QStringList names;
    for (auto it = m_values.lower_bound(std::make_pair(scope, QString())); it != m_values.end() && it->first.first == scope && names.size() < MAXIMUM_NAMES; ++it)
    {
        names << it->first.second;
    }
    return names;
}

void PDFOCRMemorySettingsStorage::setRawValue(const QString& scope, const QString& name, const QByteArray& value)
{
    m_values[std::make_pair(scope, name)] = value;
}

// -------------------------------------------------------------------------
// PDFOCRExportOptions
// -------------------------------------------------------------------------

QJsonObject PDFOCRExportOptions::toJson() const
{
    QJsonObject object;
    object[QStringLiteral("format")] = int(format);
    object[QStringLiteral("preserveLines")] = preserveLines;
    object[QStringLiteral("joinHyphenated")] = joinHyphenated;
    object[QStringLiteral("normalizeNfc")] = normalizeNfc;
    object[QStringLiteral("pageSeparator")] = int(pageSeparator);
    object[QStringLiteral("dpi")] = dpi;
    object[QStringLiteral("writeConfidence")] = writeConfidence;
    object[QStringLiteral("filePerPage")] = isFilePerPage;
    return object;
}

PDFOCRExportOptions PDFOCRExportOptions::fromJson(const QJsonObject& object)
{
    PDFOCRExportOptions options;
    options.format = Format(PDFOCRSettingsHelper::readBoundedInt(object, "format", int(Format::Text), int(Format::Tsv), int(options.format)));
    options.preserveLines = object.value(QStringLiteral("preserveLines")).toBool(options.preserveLines);
    options.joinHyphenated = object.value(QStringLiteral("joinHyphenated")).toBool(options.joinHyphenated);
    options.normalizeNfc = object.value(QStringLiteral("normalizeNfc")).toBool(options.normalizeNfc);
    options.pageSeparator = PageSeparator(PDFOCRSettingsHelper::readBoundedInt(object, "pageSeparator", int(PageSeparator::None), int(PageSeparator::Label), int(options.pageSeparator)));

    // 0 (the resolution of the recognition) lies outside of the range of a given resolution
    const int dpi = PDFOCRSettingsHelper::readBoundedInt(object, "dpi", MINIMUM_DPI, MAXIMUM_DPI, 0);
    options.dpi = dpi;
    options.writeConfidence = object.value(QStringLiteral("writeConfidence")).toBool(options.writeConfidence);
    options.isFilePerPage = object.value(QStringLiteral("filePerPage")).toBool(options.isFilePerPage);
    return options;
}

// -------------------------------------------------------------------------
// PDFOCRSettingsContext
// -------------------------------------------------------------------------

PDFOCRSettingsContext PDFOCRSettingsContext::create(const QString& uiLanguage, const PDFOCRModelManager* modelManager)
{
    PDFOCRSettingsContext context;
    context.uiLanguage = uiLanguage;

    // Bounded by the registered factories (one in the application)
    for (const std::shared_ptr<PDFOCREngineFactory>& factory : PDFOCREngineRegistry::getInstance()->getFactories())
    {
        QString reason;
        if (factory && factory->isAvailable(&reason))
        {
            context.availableEngines << factory->getIdentifier();
        }
    }

    // The manager must outlive the context (the runtime of the application does)
    context.isLanguageUsable = [modelManager](const QString& engineId, const QString& language, PDFOCRModelProfile profile)
    {
        return modelManager && modelManager->isLanguageUsable(engineId, language, profile);
    };
    context.getMissingModels = [modelManager](const QString& engineId, const QStringList& languages, PDFOCRModelProfile profile)
    {
        const std::shared_ptr<PDFOCREngineFactory> factory = PDFOCREngineRegistry::getInstance()->getFactory(engineId);
        if (!modelManager || !factory || !factory->usesManagedModels())
        {
            return QStringList();
        }
        return modelManager->getMissingModels(engineId, languages, profile);
    };
    return context;
}

// -------------------------------------------------------------------------
// PDFOCRSettings
// -------------------------------------------------------------------------

PDFOCRSettings::PDFOCRSettings(PDFOCRSettingsStorage* storage) :
    m_storage(storage)
{

}

QString PDFOCRSettings::getModelLanguageOfUi(const QString& uiLanguage)
{
    // The language part of "cs", "cs_CZ" or "zh-Hans-CN"
    QString language = uiLanguage.trimmed().toLower();
    for (const QChar separator : { QLatin1Char('_'), QLatin1Char('-') })
    {
        const qsizetype position = language.indexOf(separator);
        if (position >= 0)
        {
            language.truncate(position);
        }
    }

    static const std::vector<std::pair<QLatin1String, QLatin1String>> models =
    {
        { QLatin1String("cs"), QLatin1String("ces") },
        { QLatin1String("sk"), QLatin1String("slk") },
        { QLatin1String("de"), QLatin1String("deu") },
        { QLatin1String("es"), QLatin1String("spa") },
        { QLatin1String("ru"), QLatin1String("rus") },
        { QLatin1String("zh"), QLatin1String("chi_sim") },
        { QLatin1String("fr"), QLatin1String("fra") },
        { QLatin1String("ko"), QLatin1String("kor") },
        { QLatin1String("tr"), QLatin1String("tur") }
    };

    for (const auto& model : models)
    {
        if (language == model.first)
        {
            return model.second;
        }
    }
    return QStringLiteral("eng");
}

void PDFOCRSettings::applyLoadRules(PDFOCRLoadedConfiguration* loaded, const PDFOCRSettingsContext& context)
{
    PDFOCRConfiguration& configuration = loaded->configuration;

    // An engine, which is not available, is replaced by the first available one; without any
    // engine the identifier stays (the page shows that the installation has no engine)
    if (!context.availableEngines.isEmpty() && !context.availableEngines.contains(configuration.engineId))
    {
        configuration.engineId = context.availableEngines.front();
        loaded->isEngineReplaced = true;
    }

    loaded->areLanguagesSuggested = suggestLanguages(&configuration, context);
}

bool PDFOCRSettings::suggestLanguages(PDFOCRConfiguration* configuration, const PDFOCRSettingsContext& context)
{
    // Empty languages become the language of the user interface when its model is usable with
    // the engine and the profile, else "eng"
    if (!configuration->languages.isEmpty())
    {
        return false;
    }

    const QString suggested = getModelLanguageOfUi(context.uiLanguage);
    const bool isUsable = context.isLanguageUsable && context.isLanguageUsable(configuration->engineId, suggested, configuration->profile);
    configuration->languages << (isUsable ? suggested : QStringLiteral("eng"));
    return true;
}

PDFOCRLoadedConfiguration PDFOCRSettings::loadConfiguration(const PDFOCRSettingsContext& context) const
{
    PDFOCRLoadedConfiguration loaded;
    if (const std::optional<QJsonObject> object = PDFOCRSettingsHelper::readObject(m_storage, QString::fromLatin1(SCOPE_TOOL), QString::fromLatin1(NAME_CONFIGURATION)))
    {
        loaded.configuration = PDFOCRConfiguration::fromJson(*object);
        loaded.isStored = true;
    }
    applyLoadRules(&loaded, context);

    const QStringList errors = loaded.configuration.validate();
    if (!errors.isEmpty())
    {
        // What was stored cannot be used: the default configuration by the same rules
        PDFOCRLoadedConfiguration fresh;
        fresh.errors = errors;
        applyLoadRules(&fresh, context);
        return fresh;
    }
    return loaded;
}

bool PDFOCRSettings::saveConfiguration(const PDFOCRConfiguration& configuration)
{
    if (!m_storage || !PDFOCRSettingsHelper::validate(configuration).isEmpty())
    {
        return false;
    }

    return m_storage->write(QString::fromLatin1(SCOPE_TOOL), QString::fromLatin1(NAME_CONFIGURATION), QJsonDocument(configuration.toJson()).toJson(QJsonDocument::Compact));
}

QStringList PDFOCRSettings::getProfileNames() const
{
    return m_storage ? m_storage->list(QString::fromLatin1(SCOPE_PROFILE)) : QStringList();
}

PDFOCRLoadedProfile PDFOCRSettings::loadProfile(const QString& name, const PDFOCRSettingsContext& context) const
{
    PDFOCRLoadedProfile loaded;
    const QString profileName = name.trimmed();
    if (!m_storage || !PDFOCRSettingsStorage::isValidName(profileName) || !m_storage->read(QString::fromLatin1(SCOPE_PROFILE), profileName))
    {
        return loaded;
    }

    const std::optional<QJsonObject> object = PDFOCRSettingsHelper::readObject(m_storage, QString::fromLatin1(SCOPE_PROFILE), profileName);
    if (!object)
    {
        loaded.status = PDFOCRLoadedProfile::Status::Invalid;
        loaded.errors << PDFTranslationContext::tr("The stored profile is damaged.");
        return loaded;
    }

    // The name of the storage is the name of the profile. A stored profile without languages (an
    // older value or another instance) gets them by the language rule of the configuration, so
    // what is returned as usable always passes PDFOCRConfiguration::validate.
    loaded.profile = PDFOCRProfile::fromJson(*object);
    loaded.profile.name = profileName;
    loaded.areLanguagesSuggested = suggestLanguages(&loaded.profile.configuration, context);

    loaded.errors = loaded.profile.configuration.validate();
    if (!loaded.errors.isEmpty())
    {
        loaded.status = PDFOCRLoadedProfile::Status::Invalid;
        loaded.profile = PDFOCRProfile();
        return loaded;
    }

    const PDFOCRConfiguration& configuration = loaded.profile.configuration;
    if (!context.availableEngines.contains(configuration.engineId))
    {
        loaded.status = PDFOCRLoadedProfile::Status::EngineUnavailable;
        return loaded;
    }

    if (context.getMissingModels)
    {
        loaded.missingModels = context.getMissingModels(configuration.engineId, configuration.languages, configuration.profile);
    }
    loaded.status = loaded.missingModels.isEmpty() ? PDFOCRLoadedProfile::Status::Loaded : PDFOCRLoadedProfile::Status::MissingModels;
    return loaded;
}

bool PDFOCRSettings::saveProfile(const PDFOCRProfile& profile)
{
    // A profile is a complete configuration: its languages are not suggested (unlike the last
    // configuration), so empty languages are refused
    PDFOCRProfile stored = profile;
    stored.name = profile.name.trimmed();
    if (!m_storage || !PDFOCRSettingsStorage::isValidName(stored.name) || !stored.configuration.validate().isEmpty())
    {
        return false;
    }

    return m_storage->write(QString::fromLatin1(SCOPE_PROFILE), stored.name, QJsonDocument(stored.toJson()).toJson(QJsonDocument::Compact));
}

bool PDFOCRSettings::removeProfile(const QString& name)
{
    const QString profileName = name.trimmed();
    return m_storage && PDFOCRSettingsStorage::isValidName(profileName) && m_storage->remove(QString::fromLatin1(SCOPE_PROFILE), profileName);
}

PDFOCRExportOptions PDFOCRSettings::loadExportOptions() const
{
    const std::optional<QJsonObject> object = PDFOCRSettingsHelper::readObject(m_storage, QString::fromLatin1(SCOPE_TOOL), QString::fromLatin1(NAME_EXPORT_OPTIONS));
    return object ? PDFOCRExportOptions::fromJson(*object) : PDFOCRExportOptions();
}

bool PDFOCRSettings::saveExportOptions(const PDFOCRExportOptions& options)
{
    return writeObject(SCOPE_TOOL, QString::fromLatin1(NAME_EXPORT_OPTIONS), options.toJson());
}

void PDFOCRSettings::loadRunPolicy(PDFOCRRunPolicy* policy) const
{
    // A missing value is an object without fields: every field gets its default
    const QJsonObject object = readObject(SCOPE_TOOL, QString::fromLatin1(NAME_RUN_POLICY));
    policy->mixedPages = PDFOCRRunPolicy::MixedPages(PDFOCRSettingsHelper::readBoundedInt(object, "mixedPages", int(PDFOCRRunPolicy::MixedPages::Skip),
                                                                                          int(PDFOCRRunPolicy::MixedPages::MaskExistingText), int(PDFOCRRunPolicy::MixedPages::Skip)));

    const QJsonValue reduce = object.value(QStringLiteral("reduceLargePages"));
    policy->allowReducedResolution = reduce.isBool() ? reduce.toBool() : DEFAULT_REDUCE_LARGE_PAGES;
}

bool PDFOCRSettings::saveRunPolicy(const PDFOCRRunPolicy& policy)
{
    QJsonObject object;
    object[QStringLiteral("mixedPages")] = int(policy.mixedPages);
    object[QStringLiteral("reduceLargePages")] = policy.allowReducedResolution;
    return writeObject(SCOPE_TOOL, QString::fromLatin1(NAME_RUN_POLICY), object);
}

void PDFOCRSettings::loadApplyOptions(PDFOCRApplyRequest* request) const
{
    const QJsonValue onlyReviewed = readObject(SCOPE_TOOL, QString::fromLatin1(NAME_APPLY_OPTIONS)).value(QStringLiteral("onlyReviewedWords"));
    request->onlyReviewedWords = onlyReviewed.isBool() && onlyReviewed.toBool();
}

bool PDFOCRSettings::saveApplyOptions(const PDFOCRApplyRequest& request)
{
    QJsonObject object;
    object[QStringLiteral("onlyReviewedWords")] = request.onlyReviewedWords;
    return writeObject(SCOPE_TOOL, QString::fromLatin1(NAME_APPLY_OPTIONS), object);
}

QJsonObject PDFOCRSettings::readObject(const char* scope, const QString& name) const
{
    const std::optional<QJsonObject> object = PDFOCRSettingsHelper::readObject(m_storage, QString::fromLatin1(scope), name);
    return object ? *object : QJsonObject();
}

bool PDFOCRSettings::writeObject(const char* scope, const QString& name, const QJsonObject& object)
{
    return m_storage && m_storage->write(QString::fromLatin1(scope), name, QJsonDocument(object).toJson(QJsonDocument::Compact));
}

}   // namespace pdf
