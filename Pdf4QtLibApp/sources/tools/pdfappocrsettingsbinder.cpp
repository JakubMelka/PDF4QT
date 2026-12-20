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

#include "pdfappocrsettingsbinder.h"
#include "pdfappcontext.h"
#include "pdfapplocale.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolhost.h"
#include "pdfdeferreddeletion.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrrepository.h"
#include "pdfocrruntime.h"

#include <QJsonDocument>
#include <QPointer>

#include <limits>

namespace pdf
{

/// Helpers of the binder
class PDFAppOcrSettingsBinderHelper
{
public:
    PDFAppOcrSettingsBinderHelper() = delete;

    /// The database of the application of the workspace; nullptr without one
    static PDFDatabase* getDatabase(const PDFAppOcrWorkspace* workspace)
    {
        const PDFAppContext* context = workspace ? workspace->getContext() : nullptr;
        return context ? context->getDatabase() : nullptr;
    }

    /// The workspace can take a change
    static bool isUsable(const PDFAppOcrWorkspace* workspace)
    {
        return workspace && !workspace->isShutDown() && workspace->getState();
    }

    /// The object name of the rule of the excluded images (a direct child of the workspace)
    static constexpr const char* REVISION_RULE_NAME = "ocrExcludedImagesRule";
};

/// The rule of the excluded images of one workspace (PDFAppOcrSettingsBinder::attachRevisionRule):
/// a child of the workspace, connected to the new revisions of its state
class PDFAppOcrSettingsBinderRevisionRule : public QObject
{
public:
    explicit PDFAppOcrSettingsBinderRevisionRule(PDFAppOcrWorkspace* workspace);

    void onRevisionChanged();

    /// The text of the last emptied exclusions (tests)
    const QString& getLastMessage() const { return m_lastMessage; }

private:
    QPointer<PDFAppOcrWorkspace> m_workspace;
    QString m_lastMessage;
};

PDFOCRConfiguration PDFAppOcrSettingsBinder::getConfiguration(const PDFAppOcrWorkspace* workspace)
{
    const PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    return state ? state->getSession()->getConfiguration() : PDFOCRConfiguration();
}

QStringList PDFAppOcrSettingsBinder::validate(const PDFOCRConfiguration& configuration)
{
    // No language checked is a state of the setting (frame convert-ocr-menus-languages-none): the
    // rest of the configuration is validated with a placeholder language
    PDFOCRConfiguration checked = configuration;
    if (checked.languages.isEmpty())
    {
        checked.languages << QStringLiteral("eng");
    }
    return checked.validate();
}

bool PDFAppOcrSettingsBinder::setConfiguration(PDFAppOcrWorkspace* workspace, const PDFOCRConfiguration& configuration, QString* error)
{
    if (!PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return false;
    }

    const QStringList errors = validate(configuration);
    if (!errors.isEmpty())
    {
        if (error)
        {
            *error = errors.front();
        }
        return false;
    }

    // A change by the user ends the notice of the last chosen profile
    if (PDFAppOcrPanelSessionData* data = getSessionData(workspace))
    {
        data->profileNotice = PDFAppOcrPanelSessionData::ProfileNotice::None;
    }

    // The session tells its listeners (the controls of the panel) synchronously; none of them
    // deletes the workspace, but the workspace is held to be sure
    QPointer<PDFAppOcrWorkspace> guard(workspace);
    workspace->getState()->getSession()->setConfiguration(configuration);
    if (!guard)
    {
        return true;
    }

    workspace->saveSettings();
    workspace->invalidate();
    return true;
}

PDFAppOcrPanelSessionData* PDFAppOcrSettingsBinder::getSessionData(PDFAppOcrWorkspace* workspace)
{
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    return state ? &state->getSessionData<PDFAppOcrPanelSessionData>() : nullptr;
}

void PDFAppOcrSettingsBinder::loadOptions(PDFAppOcrWorkspace* workspace)
{
    PDFAppOcrPanelSessionData* data = getSessionData(workspace);
    if (!data || data->areOptionsLoaded || !PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return;
    }
    data->areOptionsLoaded = true;

    PDFOcrRepository repository(PDFAppOcrSettingsBinderHelper::getDatabase(workspace));
    const PDFOCRSettings settings(hasStorage(workspace) ? &repository : nullptr);
    PDFOCRDocumentState* state = workspace->getState();

    // Without a storage the load rules give the defaults. "Only reviewed words" is off while its
    // control is hidden (feature OnlyReviewedWords, stage O3): a stored value never acts unseen.
    settings.loadRunPolicy(&state->getSessionData<PDFOCRRunPolicy>());
    PDFOCRApplyRequest& request = state->getSessionData<PDFOCRApplyRequest>();
    settings.loadApplyOptions(&request);
    request.onlyReviewedWords = request.onlyReviewedWords && PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::OnlyReviewedWords);
}

PDFOCRRunPolicy PDFAppOcrSettingsBinder::getRunPolicy(PDFAppOcrWorkspace* workspace)
{
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    return state ? state->getSessionData<PDFOCRRunPolicy>() : PDFOCRRunPolicy();
}

bool PDFAppOcrSettingsBinder::setRunPolicy(PDFAppOcrWorkspace* workspace, const PDFOCRRunPolicy& policy)
{
    if (!PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return false;
    }

    workspace->getState()->getSessionData<PDFOCRRunPolicy>() = policy;
    bool isStored = false;
    if (hasStorage(workspace))
    {
        PDFOcrRepository repository(PDFAppOcrSettingsBinderHelper::getDatabase(workspace));
        PDFOCRSettings settings(&repository);
        isStored = settings.saveRunPolicy(policy);
    }
    workspace->invalidate();
    return isStored;
}

PDFOCRApplyRequest PDFAppOcrSettingsBinder::getApplyRequest(PDFAppOcrWorkspace* workspace)
{
    PDFOCRDocumentState* state = workspace ? workspace->getState() : nullptr;
    return state ? state->getSessionData<PDFOCRApplyRequest>() : PDFOCRApplyRequest();
}

bool PDFAppOcrSettingsBinder::setOnlyReviewedWords(PDFAppOcrWorkspace* workspace, bool onlyReviewedWords)
{
    if (!PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return false;
    }

    PDFOCRApplyRequest& request = workspace->getState()->getSessionData<PDFOCRApplyRequest>();
    request.onlyReviewedWords = onlyReviewedWords;
    bool isStored = false;
    if (hasStorage(workspace))
    {
        PDFOcrRepository repository(PDFAppOcrSettingsBinderHelper::getDatabase(workspace));
        PDFOCRSettings settings(&repository);
        isStored = settings.saveApplyOptions(request);
    }
    workspace->invalidate();
    return isStored;
}

PDFOCRCompressionSettings PDFAppOcrSettingsBinder::getWriteCompression(const PDFOCRConfiguration& configuration)
{
    // The rule of a write without a confirmation (owner E: only Off and Lossless) is the planner's
    return PDFOCRApplyPlanner::getWriteCompression(configuration);
}

bool PDFAppOcrSettingsBinder::setCompression(PDFAppOcrWorkspace* workspace, const PDFOCRCompressionSettings& compression, QString* error)
{
    if (!PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return false;
    }

    PDFOCRConfiguration configuration = getConfiguration(workspace);
    configuration.compression = compression;
    return setConfiguration(workspace, configuration, error);
}

void PDFAppOcrSettingsBinder::attachRevisionRule(PDFAppOcrWorkspace* workspace)
{
    if (!PDFAppOcrSettingsBinderHelper::isUsable(workspace) || hasRevisionRule(workspace))
    {
        return;
    }

    // A child of the workspace: it lives as long as the state it listens to (also a child)
    PDFAppOcrSettingsBinderRevisionRule* rule = new PDFAppOcrSettingsBinderRevisionRule(workspace);
    rule->setObjectName(QLatin1String(PDFAppOcrSettingsBinderHelper::REVISION_RULE_NAME));

    // The state is a sibling of the rule: a foreign sender
    PDFDeferredDeletion::connect(workspace->getState(), &PDFOCRDocumentState::revisionChanged, rule, &PDFAppOcrSettingsBinderRevisionRule::onRevisionChanged);
}

QString PDFAppOcrSettingsBinder::getExcludedImagesDroppedText(int count)
{
    return tr("The document has changed: %Ln images excluded in the preview of the compression are no longer excluded.", "", count);
}

bool PDFAppOcrSettingsBinder::hasRevisionRule(const PDFAppOcrWorkspace* workspace)
{
    return workspace && workspace->findChild<QObject*>(QLatin1String(PDFAppOcrSettingsBinderHelper::REVISION_RULE_NAME), Qt::FindDirectChildrenOnly) != nullptr;
}

bool PDFAppOcrSettingsBinder::clearExcludedImages(PDFAppOcrWorkspace* workspace)
{
    if (!PDFAppOcrSettingsBinderHelper::isUsable(workspace) || getConfiguration(workspace).compression.excludedImages.empty())
    {
        return false;
    }

    PDFOCRCompressionSettings compression = getConfiguration(workspace).compression;
    compression.excludedImages.clear();
    return setCompression(workspace, compression, nullptr);
}

PDFAppOcrSettingsBinderRevisionRule::PDFAppOcrSettingsBinderRevisionRule(PDFAppOcrWorkspace* workspace) :
    QObject(workspace),
    m_workspace(workspace)
{

}

void PDFAppOcrSettingsBinderRevisionRule::onRevisionChanged()
{
    // The images of the old revision are other objects now (the state has dropped the
    // confirmation with its revision data); the workspace is the parent, it is alive
    if (!m_workspace || m_workspace->isShutDown() || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const int count = int(qMin<size_t>(PDFAppOcrSettingsBinder::getConfiguration(m_workspace.data()).compression.excludedImages.size(), size_t(std::numeric_limits<int>::max())));
    QPointer<PDFAppOcrSettingsBinderRevisionRule> guard(this);
    if (PDFAppOcrSettingsBinder::clearExcludedImages(m_workspace.data()) && guard && m_workspace)
    {
        // The user's "Exclude this image" was undone: the last call tells it
        m_lastMessage = PDFAppOcrSettingsBinder::getExcludedImagesDroppedText(count);
        if (PDFAppToolHost* host = PDFAppOcrPageCommands::getHost(m_workspace.data()))
        {
            host->showTransientMessage(m_lastMessage);
        }
    }
}

QString PDFAppOcrSettingsBinder::getLastRevisionRuleMessage(const PDFAppOcrWorkspace* workspace)
{
    // The rule is the one direct child of this name (a class of this file)
    QObject* object = workspace ? workspace->findChild<QObject*>(QLatin1String(PDFAppOcrSettingsBinderHelper::REVISION_RULE_NAME), Qt::FindDirectChildrenOnly) : nullptr;
    const PDFAppOcrSettingsBinderRevisionRule* rule = dynamic_cast<const PDFAppOcrSettingsBinderRevisionRule*>(object);
    return rule ? rule->getLastMessage() : QString();
}

PDFOCRSettingsContext PDFAppOcrSettingsBinder::createContext(const PDFAppOcrWorkspace* workspace)
{
    const PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
    return PDFOCRSettingsContext::create(PDFAppLocale::getUiLanguage(), runtime ? runtime->getModelManager() : nullptr);
}

QByteArray PDFAppOcrSettingsBinder::toBytes(const PDFOCRConfiguration& configuration)
{
    return QJsonDocument(configuration.toJson()).toJson(QJsonDocument::Compact);
}

bool PDFAppOcrSettingsBinder::hasStorage(const PDFAppOcrWorkspace* workspace)
{
    return PDFAppOcrSettingsBinderHelper::getDatabase(workspace) != nullptr;
}

QStringList PDFAppOcrSettingsBinder::getProfileNames(const PDFAppOcrWorkspace* workspace)
{
    if (!hasStorage(workspace))
    {
        return QStringList();
    }

    PDFOcrRepository repository(PDFAppOcrSettingsBinderHelper::getDatabase(workspace));
    const PDFOCRSettings settings(&repository);
    return settings.getProfileNames();
}

PDFOCRLoadedProfile PDFAppOcrSettingsBinder::loadProfile(const PDFAppOcrWorkspace* workspace, const QString& name)
{
    if (!hasStorage(workspace))
    {
        return PDFOCRLoadedProfile();
    }

    PDFOcrRepository repository(PDFAppOcrSettingsBinderHelper::getDatabase(workspace));
    const PDFOCRSettings settings(&repository);
    return settings.loadProfile(name, createContext(workspace));
}

bool PDFAppOcrSettingsBinder::saveProfile(PDFAppOcrWorkspace* workspace, const QString& name)
{
    PDFAppOcrPanelSessionData* data = getSessionData(workspace);
    if (!data || !hasStorage(workspace) || !PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return false;
    }

    PDFOCRProfile profile;
    profile.name = name.trimmed();
    profile.configuration = getConfiguration(workspace);

    PDFOcrRepository repository(PDFAppOcrSettingsBinderHelper::getDatabase(workspace));
    PDFOCRSettings settings(&repository);
    if (!settings.saveProfile(profile))
    {
        return false;
    }

    data->profileName = profile.name;
    data->profileConfiguration = toBytes(profile.configuration);
    data->profileNotice = PDFAppOcrPanelSessionData::ProfileNotice::None;
    workspace->invalidate();
    return true;
}

bool PDFAppOcrSettingsBinder::removeProfile(PDFAppOcrWorkspace* workspace, const QString& name)
{
    PDFAppOcrPanelSessionData* data = getSessionData(workspace);
    if (!data || !hasStorage(workspace) || !PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return false;
    }

    PDFOcrRepository repository(PDFAppOcrSettingsBinderHelper::getDatabase(workspace));
    PDFOCRSettings settings(&repository);
    if (!settings.removeProfile(name))
    {
        return false;
    }

    if (data->profileName == name.trimmed())
    {
        data->profileName.clear();
        data->profileConfiguration.clear();
    }
    workspace->invalidate();
    return true;
}

PDFOCRLoadedProfile::Status PDFAppOcrSettingsBinder::chooseProfile(PDFAppOcrWorkspace* workspace, const QString& name)
{
    PDFAppOcrPanelSessionData* data = getSessionData(workspace);
    if (!data || !PDFAppOcrSettingsBinderHelper::isUsable(workspace))
    {
        return PDFOCRLoadedProfile::Status::NotFound;
    }

    const PDFOCRLoadedProfile loaded = loadProfile(workspace, name);
    switch (loaded.status)
    {
        case PDFOCRLoadedProfile::Status::Loaded:
        case PDFOCRLoadedProfile::Status::MissingModels:
        {
            // The configuration first (it clears the notice), then the profile and its notice
            QPointer<PDFAppOcrWorkspace> guard(workspace);
            if (!setConfiguration(workspace, loaded.profile.configuration, nullptr))
            {
                return PDFOCRLoadedProfile::Status::Invalid;
            }

            data = guard ? getSessionData(workspace) : nullptr;
            if (!data)
            {
                return loaded.status;
            }
            data->profileName = loaded.profile.name;
            data->profileConfiguration = toBytes(loaded.profile.configuration);
            const bool hasMissingModels = loaded.status == PDFOCRLoadedProfile::Status::MissingModels;
            data->profileNotice = hasMissingModels ? PDFAppOcrPanelSessionData::ProfileNotice::MissingModels : PDFAppOcrPanelSessionData::ProfileNotice::None;
            data->noticeProfileName = hasMissingModels ? loaded.profile.name : QString();
            data->noticeModels = loaded.missingModels;
            workspace->invalidate();
            break;
        }

        case PDFOCRLoadedProfile::Status::EngineUnavailable:
            // Not loaded: the current settings stay as they are (frame convert-ocr-profile-other-engine)
            data->profileNotice = PDFAppOcrPanelSessionData::ProfileNotice::OtherEngine;
            data->noticeProfileName = loaded.profile.name.isEmpty() ? name.trimmed() : loaded.profile.name;
            data->noticeModels.clear();
            workspace->invalidate();
            break;

        case PDFOCRLoadedProfile::Status::NotFound:
        case PDFOCRLoadedProfile::Status::Invalid:
            break;
    }
    return loaded.status;
}

bool PDFAppOcrSettingsBinder::isProfileChanged(PDFAppOcrWorkspace* workspace)
{
    const PDFAppOcrPanelSessionData* data = getSessionData(workspace);
    return data && !data->profileName.isEmpty() && data->profileConfiguration != toBytes(getConfiguration(workspace));
}

}   // namespace pdf
