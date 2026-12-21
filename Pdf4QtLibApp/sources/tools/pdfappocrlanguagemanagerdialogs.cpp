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

#include "pdfappocrlanguagemanagerdialogs.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfappfiledrop.h"
#include "pdfapplocale.h"
#include "pdfappocrlanguagemanager.h"
#include "pdfapppagelayout.h"
#include "pdfcomponentpanels.h"
#include "pdffluentwidgets.h"
#include "pdfthemeiconengine.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace pdf
{

/// Helpers of the dialogs of the language manager
class PDFAppOcrLanguageDialogsHelper
{
public:
    PDFAppOcrLanguageDialogsHelper() = delete;

    static constexpr int FIELD_GAP = 6;
    static constexpr int BLOCK_GAP = 14;

    static QVBoxLayout* createColumn(QWidget* widget, int spacing)
    {
        QVBoxLayout* layout = new QVBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(spacing);
        return layout;
    }

    static PDFLabel* createText(const QString& text, PDFThemeFonts::Role role, PDFThemeColors::Color color, QWidget* parent)
    {
        PDFLabel* label = new PDFLabel(text, role, color, parent);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        return label;
    }

    static void setReason(QWidget* widget, bool isEnabled, const QString& reason)
    {
        if (!widget)
        {
            return;
        }
        widget->setEnabled(isEnabled);
        const QString text = isEnabled ? QString() : reason;
        widget->setToolTip(text);
        widget->setAccessibleDescription(text);
    }

    /// The models of a list of a question: at most PDFAppOcrLanguageTexts::MAXIMUM_NAMED_MODELS named
    static int getNamedCount(size_t count)
    {
        return int(qMin(count, size_t(PDFAppOcrLanguageTexts::MAXIMUM_NAMED_MODELS)));
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrLanguageQuestions
// -------------------------------------------------------------------------

QString PDFAppOcrLanguageQuestions::getRepositoryName(const PDFOCRCatalog& catalog, PDFOCRModelProfile profile)
{
    // "https://github.com/tesseract-ocr/tessdata_best" -> "tessdata_best" (a text of the catalog: plain text)
    const auto it = catalog.sourceRepositories.find(PDFOCRConfiguration::getProfileIdentifier(profile));
    if (it == catalog.sourceRepositories.end() || it->second.isEmpty())
    {
        return QString();
    }
    const QUrl url(it->second);
    const QString path = url.isValid() ? url.path() : it->second;
    return path.section(QChar('/'), -1, -1, QString::SectionSkipEmpty).left(64);
}

PDFAppDocumentChoiceDialog* PDFAppOcrLanguageQuestions::createDownloadQuestion(const std::vector<PDFOCRModelInfo>& models, const PDFOCRCatalog& catalog, const QString& targetFolder, QWidget* parent)
{
    using Helper = PDFAppOcrLanguageDialogsHelper;

    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Information, tr("Download OCR languages"),
                                                                        tr("The following models will be downloaded from the internet over https and verified by size and SHA-256:"), WIDTH, parent);
    // Frame 120: the blue badge of information ("download" is the icon of the confirm button, not of the badge)
    dialog->setObjectName(QStringLiteral("ocrLanguagesDownloadQuestion"));

    QWidget* content = new QWidget(dialog);
    QVBoxLayout* layout = Helper::createColumn(content, Helper::BLOCK_GAP);

    // The box of the models (bounded: the first ones and "N more")
    qint64 totalBytes = 0;
    PDFAppDocumentItemList* list = new PDFAppDocumentItemList(content);
    list->setObjectName(QStringLiteral("ocrLanguagesDownloadList"));
    const int named = Helper::getNamedCount(models.size());
    for (size_t i = 0; i < models.size(); ++i)
    {
        const PDFOCRModelInfo& model = models[i];
        totalBytes += qMax(qint64(0), model.size);
        if (int(i) < named)
        {
            list->addItem(QStringLiteral("download"),
                          tr("%1 · %2").arg(PDFAppOcrLanguageTexts::getModelName(model), PDFAppOcrLanguageTexts::getProfileText(model.profile)),
                          PDFAppOcrLanguageTexts::getDownloadItemDetail(model, getRepositoryName(catalog, model.profile)),
                          PDFComponentPainter::TextKind::Data, PDFAppOcrLanguageTexts::getSizeText(model.size), false);
        }
    }
    if (int(models.size()) > named)
    {
        list->addMoreRow(int(models.size()) - named);
    }
    layout->addWidget(list);

    PDFKeyValueList* facts = new PDFKeyValueList(content);
    facts->setObjectName(QStringLiteral("ocrLanguagesDownloadFacts"));
    facts->addRow(tr("Total size"), PDFAppOcrLanguageTexts::getSizeText(totalBytes));
    facts->addRow(tr("Target folder"), QDir::toNativeSeparators(targetFolder), PDFComponentPainter::TextKind::Path);
    layout->addWidget(facts);

    PDFLabel* hint = Helper::createText(tr("A failed download never touches a working older version."), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, content);
    hint->setObjectName(QStringLiteral("ocrLanguagesDownloadHint"));
    layout->addWidget(hint);
    dialog->addContent(content);

    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, false, false, QStringLiteral("ocrLanguagesDownloadCancel"));
    QPushButton* download = dialog->addChoice(PDFAppOcrLanguageTexts::getDownloadButtonText(totalBytes), PDFAppDocumentChoice::Save, true, false, QStringLiteral("ocrLanguagesDownloadConfirm"));
    download->setIcon(PDFThemeIcons::getIcon(QStringLiteral("download")));
    return dialog;
}

PDFAppDocumentChoiceDialog* PDFAppOcrLanguageQuestions::createCloseQuestion(QWidget* parent)
{
    // Amber; both buttons at the trailing edge, "Continue Downloading" Primary (the safe choice)
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, tr("Downloads are in progress"),
                                                                        tr("Do you want to cancel them and close the language manager? Models that are already installed stay."), WIDTH, parent);
    dialog->setObjectName(QStringLiteral("ocrLanguagesCloseQuestion"));
    QPushButton* stop = dialog->addChoice(tr("Cancel Downloads and Close"), PDFAppDocumentChoice::Stop, false, false, QStringLiteral("ocrLanguagesCloseStop"));
    stop->setIcon(PDFThemeIcons::getIcon(QStringLiteral("x-circle")));
    dialog->addChoice(tr("Continue Downloading"), PDFAppDocumentChoice::Keep, true, false, QStringLiteral("ocrLanguagesCloseKeep"));
    return dialog;
}

PDFAppDocumentChoiceDialog* PDFAppOcrLanguageQuestions::createRemoveQuestion(const std::vector<PDFOCRModelInfo>& models, QWidget* parent)
{
    // Amber; "Remove Models" Secondary, "Cancel" Primary (the safe choice), both at the trailing edge
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, PDFAppOcrLanguageTexts::getRemoveTitle(int(models.size())),
                                                                        PDFAppOcrLanguageTexts::getRemoveText(models), REMOVE_WIDTH, parent);
    dialog->setObjectName(QStringLiteral("ocrLanguagesRemoveQuestion"));
    QPushButton* remove = dialog->addChoice(tr("Remove Models"), PDFAppDocumentChoice::Discard, false, false, QStringLiteral("ocrLanguagesRemoveConfirm"));
    remove->setIcon(PDFThemeIcons::getIcon(QStringLiteral("trash")));
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, true, false, QStringLiteral("ocrLanguagesRemoveCancel"));
    return dialog;
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguageImportDialog
// -------------------------------------------------------------------------

PDFAppOcrLanguageImportDialog::PDFAppOcrLanguageImportDialog(PDFOCRModelProfile profile, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, tr("Import OCR language model"),
              tr("A Tesseract model file (.traineddata). Its origin is not verified by the catalog; it is offered as a separate language and never replaces a built-in model."),
              WIDTH, parent)
{
    using Helper = PDFAppOcrLanguageDialogsHelper;

    setObjectName(QStringLiteral("ocrLanguagesImportDialog"));
    setBadgeIconName(QStringLiteral("import"));

    QWidget* content = new QWidget(this);
    QVBoxLayout* layout = Helper::createColumn(content, Helper::FIELD_GAP);

    // "Model set in which it is offered": Fast · Standard · Quality
    layout->addWidget(createFieldLabel(tr("Model set in which it is offered"), content));
    m_profile = new PDFSegmentedControl(content);
    m_profile->setObjectName(QStringLiteral("ocrLanguagesImportProfile"));
    m_profile->setAccessibleName(tr("Model set in which it is offered"));
    m_profile->addSegment(PDFAppOcrLanguageTexts::getProfileText(PDFOCRModelProfile::Fast), PDFAppOcrLanguageTexts::getProfileIconName(PDFOCRModelProfile::Fast));
    m_profile->addSegment(PDFAppOcrLanguageTexts::getProfileText(PDFOCRModelProfile::Standard), PDFAppOcrLanguageTexts::getProfileIconName(PDFOCRModelProfile::Standard));
    m_profile->addSegment(PDFAppOcrLanguageTexts::getProfileText(PDFOCRModelProfile::Best), PDFAppOcrLanguageTexts::getProfileIconName(PDFOCRModelProfile::Best));
    layout->addWidget(m_profile);
    setProfile(profile);

    // File name and Folder (read-only: the shared file dialog chooses the file) with Browse…
    layout->addSpacing(Helper::FIELD_GAP);
    layout->addWidget(createFieldLabel(tr("File name"), content));
    m_fileNameField = new PDFLineEdit(content);
    m_fileNameField->setObjectName(QStringLiteral("ocrLanguagesImportFileName"));
    m_fileNameField->setAccessibleName(tr("File name"));
    m_fileNameField->setReadOnly(true);
    m_fileNameField->setPlaceholderText(tr("Choose the model file by Browse…"));
    layout->addWidget(m_fileNameField);

    layout->addSpacing(Helper::FIELD_GAP);
    layout->addWidget(createFieldLabel(tr("Folder"), content));
    QWidget* row = new QWidget(content);
    QHBoxLayout* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(8);
    m_folderField = new PDFLineEdit(row);
    m_folderField->setObjectName(QStringLiteral("ocrLanguagesImportFolder"));
    m_folderField->setAccessibleName(tr("Folder"));
    m_folderField->setReadOnly(true);
    rowLayout->addWidget(m_folderField, 1);
    m_browseButton = PDFAppPageWidgets::createButton(tr("Browse…"), QStringLiteral("folder-open"), false, row);
    m_browseButton->setObjectName(QStringLiteral("ocrLanguagesImportBrowse"));
    m_browseButton->setAccessibleName(tr("Browse for the model file"));
    rowLayout->addWidget(m_browseButton);
    layout->addWidget(row);
    addContent(content);

    // Cancel | Import Model (Primary, import)
    m_cancelButton = addActionButton(tr("Cancel"), false, false);
    m_cancelButton->setObjectName(QStringLiteral("ocrLanguagesImportCancel"));
    m_importButton = addActionButton(tr("Import Model"), true, false);
    m_importButton->setObjectName(QStringLiteral("ocrLanguagesImportConfirm"));
    m_importButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("import")));

    // Children: plain connections
    connect(m_browseButton.data(), &QPushButton::clicked, this, &PDFAppOcrLanguageImportDialog::onBrowseClicked);
    connect(m_cancelButton.data(), &QPushButton::clicked, this, &PDFAppOcrLanguageImportDialog::reject);
    connect(m_importButton.data(), &QPushButton::clicked, this, &PDFAppOcrLanguageImportDialog::onImportClicked);
    updateState();
}

PDFAppOcrLanguageImportDialog::~PDFAppOcrLanguageImportDialog()
{

}

PDFAppFileDialogRequest* PDFAppOcrLanguageImportDialog::getFileRequest() const
{
    return m_fileRequest.data();
}

QString PDFAppOcrLanguageImportDialog::getFileFilter()
{
    return tr("Tesseract models (*.traineddata);;All files (*)");
}

void PDFAppOcrLanguageImportDialog::setFileName(const QString& fileName)
{
    m_fileName = fileName;
    const QFileInfo info(fileName);
    if (m_fileNameField)
    {
        m_fileNameField->setText(fileName.isEmpty() ? QString() : info.fileName());
    }
    if (m_folderField)
    {
        m_folderField->setText(fileName.isEmpty() ? QString() : QDir::toNativeSeparators(info.absolutePath()));
    }
    updateState();
}

PDFOCRModelProfile PDFAppOcrLanguageImportDialog::getProfile() const
{
    switch (m_profile ? m_profile->getCurrentIndex() : 0)
    {
        case 1:
            return PDFOCRModelProfile::Standard;
        case 2:
            return PDFOCRModelProfile::Best;
        default:
            break;
    }
    return PDFOCRModelProfile::Fast;
}

void PDFAppOcrLanguageImportDialog::setProfile(PDFOCRModelProfile profile)
{
    if (m_profile)
    {
        m_profile->setCurrentIndex(profile == PDFOCRModelProfile::Standard ? 1 : (profile == PDFOCRModelProfile::Best ? 2 : 0));
    }
}

QString PDFAppOcrLanguageImportDialog::getRefusal() const
{
    // The checks of the file itself (it exists, its suffix, its size, the engine loads it) are the import's, off the
    // GUI thread; here only that a file was chosen
    return m_fileName.isEmpty() ? tr("Choose the model file by Browse…") : QString();
}

void PDFAppOcrLanguageImportDialog::updateState()
{
    const QString refusal = getRefusal();
    PDFAppOcrLanguageDialogsHelper::setReason(m_importButton, refusal.isEmpty(), refusal);
}

void PDFAppOcrLanguageImportDialog::onBrowseClicked()
{
    if (PDFDeferredDeletion::isRetired(this) || m_fileRequest)
    {
        return;
    }

    // A0: the shared file dialog answers onFileChosen (the request is a child of this dialog: gone with it)
    const QString folder = m_fileName.isEmpty() ? QString() : QFileInfo(m_fileName).absolutePath();
    m_fileRequest = PDFAppPanelFileDialogs::requestOpenFileName(this, tr("Import OCR language model"), folder, getFileFilter(), this, &PDFAppOcrLanguageImportDialog::onFileChosen);
}

void PDFAppOcrLanguageImportDialog::onFileChosen(const QString& fileName)
{
    m_fileRequest = nullptr;
    if (!fileName.isEmpty() && !PDFDeferredDeletion::isRetired(this))
    {
        setFileName(fileName);
    }
}

void PDFAppOcrLanguageImportDialog::onImportClicked()
{
    if (!PDFDeferredDeletion::isRetired(this) && getRefusal().isEmpty())
    {
        // The last call: the requester reads the answer in the emission of finished
        accept();
    }
}

}   // namespace pdf

#include "moc_pdfappocrlanguagemanagerdialogs.cpp"
