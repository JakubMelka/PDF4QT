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

#ifndef PDFTOOLABSTRACTAPPLICATION_H
#define PDFTOOLABSTRACTAPPLICATION_H

#include "pdfglobal.h"
#include "pdfoutputformatter.h"
#include "pdfdocument.h"
#include "pdfdocumenttextflow.h"
#include "pdfrenderer.h"
#include "pdfcms.h"
#include "pdfoptimizer.h"
#include "pdfimageoptimizer.h"
#include "pdfredact.h"
#include "pdfbitonaldocumentcreator.h"
#include "pdfocrdocumentrunner.h"

#include <QtGlobal>
#include <QString>
#include <QDateTime>
#include <QCoreApplication>
#include <QStringConverter>

#include <vector>
#include <functional>

class QCommandLineParser;

namespace pdftool
{

struct PDFToolTranslationContext
{
    Q_DECLARE_TR_FUNCTIONS(PDFToolTranslationContext)
};

/// Options of the commands 'ocr' and 'ocr-models'
struct PDFToolOCROptions
{
    /// Output document (the source document is never overwritten)
    QString output;

    /// Changes of the configuration requested by the options, in the order of the
    /// options. They are applied onto the configuration of the project (--project),
    /// or onto the default configuration.
    std::vector<std::function<void(pdf::PDFOCRConfiguration&)>> configurationChanges;

    pdf::PDFOCRDocumentRunner::DecisionPolicy decisionPolicy = pdf::PDFOCRDocumentRunner::DecisionPolicy::Skip;

    QString userWordsFile;
    QString userPatternsFile;

    // Exports of a single document
    QString exportText;
    QString exportHocr;
    QString exportAlto;
    QString exportTsv;
    double exportDpi = 0.0;
    bool exportOnly = false;

    QString project;
    QString saveProject;

    bool keepReviewData = false;
    bool onlyReviewed = false;
    bool allowPageErrors = false;
    bool allowReducedResolution = false;
    bool quiet = false;

    /// Directory of the downloaded and imported language models
    QString dataDirectory;

    // Batch
    QString batch;
    QString outputDirectory;
    QString suffix = QStringLiteral("_ocr");
    QStringList batchExports;
    bool skipExisting = false;
    bool continueOnError = false;

    // Command 'ocr-models'
    QString modelsAction;
    QStringList modelsLanguages;
    pdf::PDFOCRModelProfile modelsProfile = pdf::PDFOCRModelProfile::Fast;
    bool modelsProfileSet = false;
    QString modelsEngine = QStringLiteral("tesseract");
    bool modelsAcceptDownload = false;

    /// Description of the first invalid value of an option (empty = all options are valid)
    QString invalidArgument;
};

struct PDFToolOptions
{
    enum DateFormat
    {
        LocaleShortDate,
        LocaleLongDate,
        ISODate,
        RFC2822Date
    };

    // For option 'ConsoleFormat'
    PDFOutputFormatter::Style outputStyle = PDFOutputFormatter::Style::Text;
    QStringConverter::Encoding outputCodec = QStringConverter::Utf8;

    // For option 'DateFormat'
    DateFormat outputDateFormat = LocaleShortDate;

    // For option 'OpenDocument'
    QString document;
    QString password;
    bool permissiveReading = true;

    // For option 'SignatureVerification'
    bool verificationUseUserCertificates = true;
    bool verificationUseSystemCertificates = true;
    bool verificationOmitCertificateCheck = false;
    bool verificationPrintCertificateDetails = false;
    bool verificationIgnoreExpirationDate = false;

    // For option 'XMLExport'
    bool xmlExportStreams = false;
    bool xmlExportStreamsAsText = false;
    bool xmlUseIndent = false;
    bool xmlAlwaysBinaryStrings = false;

    // For option 'Attachments'
    QString attachmentsSaveNumber;
    QString attachmentsSaveFileName;
    QString attachmentsOutputDirectory;
    QString attachmentsTargetFile;
    bool attachmentsSaveAll = false;

    // For option 'ComputeHashes'
    bool computeHashes = false;

    // For option 'PageSelector'
    QString pageSelectorFirstPage;
    QString pageSelectorLastPage;
    QString pageSelectorSelection;

    // For option 'TextAnalysis'
    pdf::PDFDocumentTextFlowFactory::Algorithm textAnalysisAlgorithm = pdf::PDFDocumentTextFlowFactory::Algorithm::Auto;

    // For option 'TextShow'
    bool textShowPageNumbers = false;
    bool textShowStructTitles = false;
    bool textShowStructLanguage = false;
    bool textShowStructAlternativeDescription = false;
    bool textShowStructExpandedForm = false;
    bool textShowStructActualText = false;
    bool textShowStructPhoneme = false;

#ifndef PDF4QT_NO_SPEECH
    // For option 'VoiceSelector'
    QString textVoiceName;
    QString textVoiceGender;
    QString textVoiceAge;
    QString textVoiceLangCode;

    // For option 'TextSpeech'
    bool textSpeechMarkPageNumbers = false;     ///< --mark-page-numbers: no longer supported (the bookmarks of SAPI; step 4 of phase 2, owner answer Q4.1), reported by audio-book
    bool textSpeechSayPageNumbers = false;
    bool textSpeechSayStructTitles = false;
    bool textSpeechSayStructAlternativeDescription = false;
    bool textSpeechSayStructExpandedForm = false;
    bool textSpeechSayStructActualText = false;
    QString textSpeechAudioFormat = "wav";
    double textSpeechRate = 0.0;                ///< --voice-rate: -1 (slowest) to 1 (fastest) (R4-15)
    double textSpeechVolume = 1.0;              ///< --voice-volume: 0 to 1 (R4-15)
    QString textSpeechOutputFile;               ///< --output: the audio file; empty = next to the document (B77)
    bool textSpeechOverwrite = false;           ///< --overwrite: an existing file is replaced (B77: never without it)

    /// Description of the first invalid value of the options of 'TextSpeech' (an unknown audio
    /// format, a rate or a volume out of its range); empty, when all are valid. The tool refuses to
    /// run with it (as bitonalInvalidArgument).
    QString textSpeechInvalidArgument;
#endif

    // For option 'CharacterMaps'
    bool showCharacterMapsForEmbeddedFonts = false;

    // For option 'ImageWriterSettings'
    pdf::PDFImageWriterSettings imageWriterSettings;

    // For option 'ImageExportSettings'
    pdf::PDFPageImageExportSettings imageExportSettings;

    // For option 'ColorManagementSystem'
    pdf::PDFCMSSettings cmsSettings;

    // For option 'RenderFlags'
    pdf::PDFRenderer::Features renderFeatures = pdf::PDFRenderer::getDefaultFeatures();
    pdf::RendererEngine renderEngine = pdf::RendererEngine::Blend2D_SingleThread;
    bool renderShowPageStatistics = false;
    int renderRasterizerCount = pdf::PDFRasterizerPool::getDefaultRasterizerCount();

    // For option 'Separate'
    QString separatePagePattern;

    // For option 'Unite'
    QStringList uniteFiles;

    // For option 'Diff'
    QStringList diffFiles;

    // For option 'Optimize'
    pdf::PDFOptimizer::OptimizationFlags optimizeFlags = pdf::PDFOptimizer::None;
    pdf::PDFImageOptimizer::Settings imageOptimizationSettings = pdf::PDFImageOptimizer::Settings::createDefault();

    // For option 'CertStore'
    bool certStoreEnumerateSystemCertificates = false;
    bool certStoreEnumerateUserCertificates = true;

    // For option 'CertStoreInstall'
    QString certificateStoreInstallCertificateFile;

    // For option 'Redact'
    pdf::PDFRedact::Options redactOptions = {};
    QString redactedDocument;

    // For option 'Bitonal'
    QString bitonalDocument;
    pdf::PDFBitonalDocumentCreator::ConversionSource bitonalSource = pdf::PDFBitonalDocumentCreator::ConversionSource::Pages;
    pdf::PDFImageConversion::ConversionMethod bitonalMethod = pdf::PDFImageConversion::ConversionMethod::Automatic;
    pdf::PDFBitonalDocumentCreator::ItemMode bitonalItemMode = pdf::PDFBitonalDocumentCreator::ItemMode::Algorithm;
    pdf::PDFBitonalDocumentCreator::Compression bitonalCompression = pdf::PDFBitonalDocumentCreator::Compression::Auto;
    int bitonalThreshold = 128;
    int bitonalDpiResolution = 0;

    /// Replaces the pages, which are detected as a scan of a blank sheet of paper,
    /// by a white fill instead of converting them
    bool bitonalDetectBlankPages = false;

    /// Description of the first invalid '--bitonal-*' value. It is empty, when all
    /// options have been recognized. An unknown value must not silently fall back to
    /// a default one - the tool overwrites the target file, so the user would get a
    /// document created by a different algorithm than the one they asked for.
    QString bitonalInvalidArgument;

    /// Description of the first invalid value of the options '--opt-images-*' (B66 of step 4 of
    /// phase 2: an unknown value was silently replaced by its default). The tool refuses to run with it.
    QString optimizeInvalidArgument;

    /// Returns true, if the user has restricted the conversion to a page range
    bool isPageRangeSet() const { return !pageSelectorFirstPage.isEmpty() || !pageSelectorLastPage.isEmpty() || !pageSelectorSelection.isEmpty(); }

    // For options 'OCR' and 'OCRModels'
    PDFToolOCROptions ocr;

    // For option 'Encrypt'
    pdf::PDFSecurityHandlerFactory::Algorithm encryptionAlgorithm = pdf::PDFSecurityHandlerFactory::Algorithm::AES_256;
    pdf::PDFSecurityHandlerFactory::EncryptContents encryptionContents = pdf::PDFSecurityHandlerFactory::EncryptContents::All;
    QString encryptionUserPassword;
    QString encryptionOwnerPassword;
    uint32_t encryptionPermissions = 0;

    /// Returns page range. If page range is invalid, then \p errorMessage is empty.
    /// \param pageCount Page count
    /// \param[out] errorMessage Error message
    /// \param zeroBased Convert to zero based page range?
    std::vector<pdf::PDFInteger> getPageRange(pdf::PDFInteger pageCount, QString& errorMessage, bool zeroBased) const;

    struct RenderFeatureInfo
    {
        QString option;
        QString description;
        pdf::PDFRenderer::Feature feature;
    };

    /// Returns a list of available renderer features
    static std::vector<RenderFeatureInfo> getRenderFeatures();

    struct OptimizeFeatureInfo
    {
        QString option;
        QString description;
        pdf::PDFOptimizer::OptimizationFlag flag;
    };

    /// Returns a list of available optimize features
    static std::vector<OptimizeFeatureInfo> getOptimizeFlagInfos();
};

/// Base class for all applications
class PDFToolAbstractApplication
{
public:
    explicit PDFToolAbstractApplication(bool isDefault = false);
    virtual ~PDFToolAbstractApplication() = default;

    enum ExitCodes
    {
        ExitSuccess = EXIT_SUCCESS,
        ExitFailure = EXIT_FAILURE,
        ErrorUnknown,
        ErrorNoDocumentSpecified,
        ErrorDocumentReading,
        ErrorDocumentWriting,
        ErrorCertificateReading,
        ErrorInvalidArguments,
        ErrorFailedWriteToFile,
        ErrorPermissions,
        ErrorNoText,
        ErrorCOM,
        ErrorSAPI,
        ErrorEncryptionSettings
    };

    enum StandardString
    {
        Command,        ///< Command, by which is this application invoked
        Name,           ///< Name of application
        Description     ///< Description (what this application does)
    };

    enum Option
    {
        ConsoleFormat                   = 0x00000001,       ///< Set format of console output (text, xml or html)
        OpenDocument                    = 0x00000002,       ///< Flags for document reading
        SignatureVerification           = 0x00000004,       ///< Flags for signature verification,
        XmlExport                       = 0x00000008,       ///< Flags for xml export
        Attachments                     = 0x00000010,       ///< Flags for attachments manipulating
        DateFormat                      = 0x00000020,       ///< Date format
        ComputeHashes                   = 0x00000040,       ///< Compute hashes
        PageSelector                    = 0x00000080,       ///< Select page range (or all pages)
        TextAnalysis                    = 0x00000100,       ///< Text analysis options
        TextShow                        = 0x00000200,       ///< Text extract and show options
#ifndef PDF4QT_NO_SPEECH
        VoiceSelector                   = 0x00000400,       ///< Select voice from SAPI
        TextSpeech                      = 0x00000800,       ///< Text speech options
#endif
        CharacterMaps                   = 0x00001000,       ///< Character maps for embedded fonts
        ImageWriterSettings             = 0x00002000,       ///< Settings for writing images (for example, format, etc.)
        ImageExportSettingsFiles        = 0x00004000,       ///< Settings for exporting page images to files
        ImageExportSettingsResolution   = 0x00008000,       ///< Settings for resolution of exported images
        ColorManagementSystem           = 0x00010000,       ///< Color management system settings
        RenderFlags                     = 0x00020000,       ///< Render flags for page image rasterizer
        Separate                        = 0x00040000,       ///< Settings for Separate tool
        Unite                           = 0x00080000,       ///< Settings for Unite tool
        Optimize                        = 0x00100000,       ///< Settings for Optimize tool
        CertStore                       = 0x00200000,       ///< Settings for certificate store tool
        CertStoreInstall                = 0x00400000,       ///< Settings for certificate store install certificate tool
        Encrypt                         = 0x00800000,       ///< Encryption settings
        Diff                            = 0x01000000,       ///< Diff settings (compare documents)
        Redact                          = 0x02000000,       ///< Settings for Redact tool
        Bitonal                         = 0x04000000,       ///< Settings for Bitonal tool
        OCR                             = 0x08000000,       ///< Settings for OCR tool (text recognition)
        OCRModels                       = 0x10000000,       ///< Settings for OCR language models tool
    };
    Q_DECLARE_FLAGS(Options, Option)

    virtual QString getStandardString(StandardString standardString) const = 0;
    virtual int execute(const PDFToolOptions& options) = 0;
    virtual Options getOptionsFlags() const = 0;

    void initializeCommandLineParser(QCommandLineParser* parser) const;
    PDFToolOptions getOptions(QCommandLineParser* parser) const;

    static QString convertDateTimeToString(const QDateTime& dateTime, PDFToolOptions::DateFormat dateFormat);

protected:
    /// Tries to read the document. If document is successfully read, true is returned,
    /// if error occurs, then false is returned. Optionally, original document content
    /// can also be retrieved.
    /// \param options Options
    /// \param document Document
    /// \param[out] sourceData Pointer, to which source data are stored
    /// \param authorizeOwnerOnly Require to authorize as owner
    bool readDocument(const PDFToolOptions& options, pdf::PDFDocument& document, QByteArray* sourceData, bool authorizeOwnerOnly);

    /// The same, \p isRestored is set to true, when the reader restored the document of a damaged file
    /// (permissive reading; Document Statistics "Repaired when opened", plan of step 7 of phase 2, 4.2)
    bool readDocument(const PDFToolOptions& options, pdf::PDFDocument& document, QByteArray* sourceData, bool authorizeOwnerOnly, bool* isRestored);

    /// True, when the content of the document may be extracted (ISO 32000-2, Table 22, bit 5) - by its
    /// permissions, or because --pswd is its owner password, which grants every permission (7.6.4.2): a file
    /// with an empty user password is opened without --pswd (7.6.4.4), so --pswd is verified as its owner
    /// password (the owner unlocks the file; there is no option to ignore the permissions). Otherwise writes
    /// the error, which asks for the owner password.
    static bool isContentCopyAllowed(const PDFToolOptions& options, const pdf::PDFDocument& document);

    /// Returns a list of available encodings
    static QList<QByteArray> getAvailableEncodings();

    /// Returns default encoding
    static QByteArray getDefaultEncoding();

    /// Converts string to encoding
    static QStringConverter::Encoding getEncoding(const QString& encodingName);
};

/// This class stores information about all applications available. Application
/// can be selected by command string. Also, default application is available.
class PDFToolApplicationStorage
{
public:

    /// Returns application by command. If application for given command is not found,
    /// then nullptr is returned.
    /// \param command Command
    /// \returns Application for given command or nullptr
    static PDFToolAbstractApplication* getApplicationByCommand(const QString& command);

    /// Registers application to the application storage. If \p isDefault
    /// is set to true, application is registered as default application.
    /// \param application Apllication
    /// \param isDefault Is default application?
    static void registerApplication(PDFToolAbstractApplication* application, bool isDefault = false);

    /// Returns default application
    /// \returns Default application
    static PDFToolAbstractApplication* getDefaultApplication();

    /// Returns a list of available applications
    static const std::vector<PDFToolAbstractApplication*>& getApplications();

private:
    PDFToolApplicationStorage() = default;
    static PDFToolApplicationStorage* getInstance();

    std::vector<PDFToolAbstractApplication*> m_applications;
    PDFToolAbstractApplication* m_defaultApplication = nullptr;
};

}   // namespace pdftool

Q_DECLARE_OPERATORS_FOR_FLAGS(pdftool::PDFToolAbstractApplication::Options)

#endif // PDFTOOLABSTRACTAPPLICATION_H
