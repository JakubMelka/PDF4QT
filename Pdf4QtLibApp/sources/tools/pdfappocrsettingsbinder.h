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

#ifndef PDFAPPOCRSETTINGSBINDER_H
#define PDFAPPOCRSETTINGSBINDER_H

#include "pdfappglobal.h"
#include "pdfocrapplyplan.h"
#include "pdfocrconfiguration.h"
#include "pdfocrrun.h"
#include "pdfocrrunplanner.h"
#include "pdfocrsettings.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace pdf
{

class PDFAppOcrWorkspace;

/// What the parts of the Settings tab keep for ONE open tool (PDFOCRDocumentState::getSessionData:
/// it lives as long as the state, so a panel built again after a change of the language finds it)
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPanelSessionData
{
    /// A notice about the last chosen profile (frames convert-ocr-profile-missing-models, -other-engine)
    enum class ProfileNotice
    {
        None,
        MissingModels,      ///< The profile was loaded, its models are not installed
        OtherEngine         ///< The profile was not loaded: its engine is not available
    };

    bool areOptionsLoaded = false;          ///< The decisions of a run and the options of a write were read from the storage
    QString profileName;                    ///< The loaded profile; empty = "No profile"
    QByteArray profileConfiguration;        ///< Its configuration as it was loaded (compact JSON): another one = "(changed)"
    ProfileNotice profileNotice = ProfileNotice::None;
    QString noticeProfileName;              ///< The profile of the notice
    QStringList noticeModels;               ///< The missing models of the notice
    std::optional<PDFOCRRunReport> lastReport;  ///< How the last run of this tool ended
    bool wasLastRunRepeated = false;        ///< The last run started over pages, which had results already
    bool isRunTracked = false;              ///< The pages of the run in progress were taken (below)
    std::vector<PDFInteger> runPages;       ///< The pages of the last run (PDFOCRRunData::pages of its final plan)
    std::vector<PDFInteger> runSkippedPages;    ///< The pages the last run skipped (PDFOCRRunData::skippedPages), ascending
    std::vector<PDFInteger> runRestoredPages;   ///< The pages of the last run it never delivered, whose old state came back (PDFOCRRunData::restoredPages), ascending
};

/// THE ONE WAY OF THE SETTINGS TAB TO THE VALUES OF THE TOOL. Every control of the sections reads
/// and writes its value here; the home of each value is one place:
///  - the configuration of the session (PDFOCRSession::setConfiguration), stored as the last
///    configuration by the workspace (PDFAppOcrWorkspace::saveSettings) - a change is VALIDATED by
///    PDFOCRConfiguration::validate first (an empty list of languages is a valid state of the
///    setting: the confirm button says that no language is checked), a refused value changes
///    nothing and comes back with its reason;
///  - the decisions of a run (PDFOCRRunPolicy, session data of the state; stored by
///    PDFOCRSettings::saveRunPolicy) and "Only reviewed words" of a write (PDFOCRApplyRequest,
///    session data; PDFOCRSettings::saveApplyOptions);
///  - the compression of a write and "Keep review data" live ONLY in the configuration: the planner
///    reads them there (stage O4: Off and Lossless are written as they are, a lossy mode only when
///    the confirmation of the preview covers the write - PDFOCRApplyPlanner::getConfirmedWriteCompression;
///    the forecast refuses any other write with getCompressionNotConfirmedText). A change of a value
///    of the compression ends the confirmation by itself (the rule of the planner compares the
///    settings): the binder does nothing for it.
///  - THE EXCLUDED IMAGES of the compression (PDFOCRCompressionSettings::excludedImages, set only by
///    the preview of the compression) are references into the document of the held revision: every
///    new revision empties them (attachRevisionRule, the one place of the rule) and says how many
///    by a transient message of the host.
/// After a change the facts of the frame are marked old (PDFAppOcrWorkspace::invalidate).
///
/// GUI thread; every function accepts a null or shut down workspace (nothing changes).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrSettingsBinder
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrSettingsBinder)

public:
    PDFAppOcrSettingsBinder() = delete;

    /// The configuration of the session (the default one without a workspace)
    static PDFOCRConfiguration getConfiguration(const PDFAppOcrWorkspace* workspace);

    /// The errors of PDFOCRConfiguration::validate, an empty list of languages being no error
    static QStringList validate(const PDFOCRConfiguration& configuration);

    /// Takes the configuration into the session and stores it (see the class). \returns false with
    /// the first error in \p error (may be nullptr) when it was refused
    static bool setConfiguration(PDFAppOcrWorkspace* workspace, const PDFOCRConfiguration& configuration, QString* error);

    /// The data of the panel in the state (nullptr without a workspace)
    static PDFAppOcrPanelSessionData* getSessionData(PDFAppOcrWorkspace* workspace);

    /// Reads the decisions of a run and the options of a write from the storage into the session
    /// data of the state, once per state (later calls do nothing)
    static void loadOptions(PDFAppOcrWorkspace* workspace);

    static PDFOCRRunPolicy getRunPolicy(PDFAppOcrWorkspace* workspace);
    static bool setRunPolicy(PDFAppOcrWorkspace* workspace, const PDFOCRRunPolicy& policy);

    static PDFOCRApplyRequest getApplyRequest(PDFAppOcrWorkspace* workspace);
    static bool setOnlyReviewedWords(PDFAppOcrWorkspace* workspace, bool onlyReviewedWords);

    /// The compression a write WITHOUT a confirmation of the preview takes from a configuration: its
    /// own when the mode is Off or Lossless, else Off (PDFOCRApplyPlanner::getWriteCompression, the
    /// rule of the headless run). The section Output shows the mode of the configuration itself.
    static PDFOCRCompressionSettings getWriteCompression(const PDFOCRConfiguration& configuration);

    /// Takes \p compression as the compression of the configuration (setConfiguration). \returns
    /// false with the first error in \p error (may be nullptr) when it was refused
    static bool setCompression(PDFAppOcrWorkspace* workspace, const PDFOCRCompressionSettings& compression, QString* error);

    /// THE RULE OF THE EXCLUDED IMAGES (see the class): from this call on, every new revision of the
    /// state of \p workspace empties PDFOCRCompressionSettings::excludedImages of the configuration
    /// (a configuration without excluded images is not written again). One object of the rule per
    /// workspace, a child of it; a second call does nothing. The preview of the compression and the
    /// section Output call it; the tool may call it when it creates the workspace.
    static void attachRevisionRule(PDFAppOcrWorkspace* workspace);

    /// The rule is attached to \p workspace (tests)
    static bool hasRevisionRule(const PDFAppOcrWorkspace* workspace);

    /// Empties the excluded images of the configuration now. \returns they were not empty
    static bool clearExcludedImages(PDFAppOcrWorkspace* workspace);

    /// The transient message of the rule when a new revision emptied \p count excluded images
    static QString getExcludedImagesDroppedText(int count);

    /// The last such message of the rule of \p workspace (empty: none yet; tests)
    static QString getLastRevisionRuleMessage(const PDFAppOcrWorkspace* workspace);

    /// The context of the load rules of the application (the language of the user interface, the
    /// engines, the model manager of the runtime)
    static PDFOCRSettingsContext createContext(const PDFAppOcrWorkspace* workspace);

    /// The configuration as the bytes of a comparison
    static QByteArray toBytes(const PDFOCRConfiguration& configuration);

    /// The storage is available (a database of the application)
    static bool hasStorage(const PDFAppOcrWorkspace* workspace);

    // ------------------------------------------------------------------ profiles

    static QStringList getProfileNames(const PDFAppOcrWorkspace* workspace);
    static PDFOCRLoadedProfile loadProfile(const PDFAppOcrWorkspace* workspace, const QString& name);

    /// Stores the configuration of the session as the profile \p name (replaced when it exists) and
    /// makes it the loaded profile. \returns false when the settings refused it
    static bool saveProfile(PDFAppOcrWorkspace* workspace, const QString& name);

    /// Removes the profile; the loaded profile becomes "No profile" when it was this one; the
    /// settings of the tool stay as they are (frame convert-ocr-profile-delete)
    static bool removeProfile(PDFAppOcrWorkspace* workspace, const QString& name);

    /// Chooses a profile by the load rules (PDFOCRSettings::loadProfile): Loaded and MissingModels
    /// take its configuration (MissingModels with the notice of the models); EngineUnavailable
    /// changes nothing but the notice; NotFound and Invalid change nothing. \returns the status
    static PDFOCRLoadedProfile::Status chooseProfile(PDFAppOcrWorkspace* workspace, const QString& name);

    /// The configuration differs from the loaded profile ("Invoices (changed)")
    static bool isProfileChanged(PDFAppOcrWorkspace* workspace);
};

}   // namespace pdf

#endif // PDFAPPOCRSETTINGSBINDER_H
