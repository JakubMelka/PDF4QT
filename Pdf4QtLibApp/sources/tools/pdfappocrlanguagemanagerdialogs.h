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

#ifndef PDFAPPOCRLANGUAGEMANAGERDIALOGS_H
#define PDFAPPOCRLANGUAGEMANAGERDIALOGS_H

#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfocrconfiguration.h"
#include "pdfocrmodelmanager.h"

#include <QCoreApplication>
#include <QPointer>
#include <QString>

#include <vector>

class QPushButton;

namespace pdf
{

class PDFAppDocumentChoiceDialog;
class PDFAppFileDialogRequest;
class PDFLineEdit;
class PDFSegmentedControl;

/// The questions of the language manager (frames 120, 121, 124): choice dialogs of the window, each a
/// PDFAppDocumentChoiceDialog the dialog asks by PDFAppDocumentChoiceDialog::ask. Their texts of the models and of the
/// catalog are plain texts (the card of the message box and the item list draw them as such).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageQuestions
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrLanguageQuestions)

public:
    PDFAppOcrLanguageQuestions() = delete;

    static constexpr int WIDTH = 520;
    static constexpr int REMOVE_WIDTH = 500;

    /// Frame 120 "Download OCR languages": the models with their set, size and repository (an update with
    /// "4.0.0 → 4.1.0"), Total size, Target folder, the hint; Cancel (Cancel) | "Download 15.9 MB" (Save, Primary)
    static PDFAppDocumentChoiceDialog* createDownloadQuestion(const std::vector<PDFOCRModelInfo>& models, const PDFOCRCatalog& catalog, const QString& targetFolder, QWidget* parent);

    /// Frame 121 "Downloads are in progress": "Cancel Downloads and Close" (Stop) | "Continue Downloading" (Keep, Primary)
    static PDFAppDocumentChoiceDialog* createCloseQuestion(QWidget* parent);

    /// Frame 124 "Remove 2 user models?": "Remove Models" (Discard) | "Cancel" (Cancel, Primary)
    static PDFAppDocumentChoiceDialog* createRemoveQuestion(const std::vector<PDFOCRModelInfo>& models, QWidget* parent);

    /// The last part of the address of the repository of the profile in the catalog ("tessdata_best"), empty = none
    static QString getRepositoryName(const PDFOCRCatalog& catalog, PDFOCRModelProfile profile);
};

/// THE IMPORT OF A MODEL (frame convert-ocr-languages-import 122; w 520, badge import): "Model set in which it is offered"
/// Fast · Standard · Quality, the file of the model and Cancel | Import Model. The frame draws the fields File name and
/// Folder with Browse…: the shared file dialog of the application chooses the file (PDFAppPanelFileDialogs), the two
/// fields show its name and its folder read-only - the file is never typed, so it is always one the system dialog has
/// chosen. Import Model is enabled with a chosen file (the reason otherwise). The dialog only asks: the import itself is
/// PDFOCRRuntime::importModel of the language manager (the answer Accepted with getFileName and getProfile).
///
/// Ownership: the file request is a child of the dialog (gone with it). Emits nothing of its own. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrLanguageImportDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 520;

    explicit PDFAppOcrLanguageImportDialog(PDFOCRModelProfile profile, QWidget* parent);
    virtual ~PDFAppOcrLanguageImportDialog() override;

    /// The chosen file (empty = none yet)
    QString getFileName() const { return m_fileName; }

    /// Sets the file as the file dialog does (tests)
    void setFileName(const QString& fileName);

    PDFOCRModelProfile getProfile() const;
    void setProfile(PDFOCRModelProfile profile);

    /// Why Import Model is disabled (empty: enabled)
    QString getRefusal() const;

    PDFSegmentedControl* getProfileControl() const { return m_profile.data(); }
    PDFLineEdit* getFileNameField() const { return m_fileNameField.data(); }
    PDFLineEdit* getFolderField() const { return m_folderField.data(); }
    QPushButton* getBrowseButton() const { return m_browseButton.data(); }
    QPushButton* getImportButton() const { return m_importButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }
    PDFAppFileDialogRequest* getFileRequest() const;

    /// The filter of the file dialog: Tesseract models, all files
    static QString getFileFilter();

private:
    void updateState();
    void onBrowseClicked();
    void onFileChosen(const QString& fileName);
    void onImportClicked();

    QString m_fileName;
    QPointer<PDFSegmentedControl> m_profile;
    QPointer<PDFLineEdit> m_fileNameField;
    QPointer<PDFLineEdit> m_folderField;
    QPointer<QPushButton> m_browseButton;
    QPointer<QPushButton> m_importButton;
    QPointer<QPushButton> m_cancelButton;
    QPointer<PDFAppFileDialogRequest> m_fileRequest;    ///< Browse… waiting for its dialog (a child)
};

}   // namespace pdf

#endif // PDFAPPOCRLANGUAGEMANAGERDIALOGS_H
