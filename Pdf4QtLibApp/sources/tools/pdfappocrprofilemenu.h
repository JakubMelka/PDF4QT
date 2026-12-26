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

#ifndef PDFAPPOCRPROFILEMENU_H
#define PDFAPPOCRPROFILEMENU_H

#include "pdfappdocumentdialogs.h"
#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpanelpopup.h"
#include "pdffluentwidgets.h"
#include "pdfocrsettings.h"

#include <QDialog>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QWidget>

namespace pdf
{

class PDFAppOcrWorkspace;

/// The box of the profile field: a select of the style, whose list is the panel of the profiles
/// (frame convert-ocr-menus-profile) - its popup is not the list of QComboBox. It has one item, the
/// text of the profile. Signals: popupRequested (emitted last, from showPopup).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrProfileBox : public PDFComboBox
{
    Q_OBJECT

private:
    using BaseClass = PDFComboBox;

public:
    explicit PDFAppOcrProfileBox(QWidget* parent);
    virtual ~PDFAppOcrProfileBox() override;

    /// The panel of the field instead of the list of the combo box
    virtual void showPopup() override;

Q_SIGNALS:
    void popupRequested();
};

/// "Save profile" (frame convert-ocr-profile-save): the name field, the amber warning of a name
/// that exists ("A profile of this name exists – it will be replaced."), Cancel | Save Profile.
/// The owner reads getName() in its answer (PDFAppDialogAnswer); the dialog itself stores nothing.
/// Save Profile is disabled for a name PDFOCRSettingsStorage::isValidName refuses; a new name when
/// MAXIMUM_NAMES profiles exist shows the error and keeps the dialog open.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrSaveProfileDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 460;

    explicit PDFAppOcrSaveProfileDialog(const QString& name, const QStringList& existingNames, QWidget* parent);
    virtual ~PDFAppOcrSaveProfileDialog() override;

    /// The trimmed name of the field
    QString getName() const;

    PDFLineEdit* getNameField() const { return m_nameField; }
    QPushButton* getSaveButton() const { return m_saveButton; }
    QPushButton* getCancelButton() const { return m_cancelButton; }
    PDFAppToolCallout* getReplaceWarning() const { return m_replaceWarning; }

    /// The texts of the frame
    static QString getReplaceWarningText();
    static QString getTooManyText();

private:
    void onNameChanged();
    void onSaveClicked();

    QStringList m_existingNames;
    QPointer<PDFLineEdit> m_nameField;
    QPointer<PDFAppToolCallout> m_replaceWarning;
    QPointer<PDFLabel> m_error;
    QPointer<QPushButton> m_saveButton;
    QPointer<QPushButton> m_cancelButton;
};

/// THE PROFILE FIELD OF THE RECOGNITION CARD (feature ProfileMenu; frames convert-ocr-menus-profile,
/// -profile-save, -profile-delete, -profile-missing-models, -profile-other-engine): the label
/// "Profile" and the box with the loaded profile ("No profile", "Invoices", "Invoices (changed)").
///
/// The box opens the panel: the caption "SAVED PROFILES", one row per stored profile (its
/// languages, models and resolution; "Saved for another OCR engine, not part of this
/// installation" for a profile of an engine that is not available), the loaded one checked;
/// "Save current as…" and "Delete…" (the latter only with a loaded profile). A row closes the panel
/// and its work runs FROM THE EVENT LOOP (it may open a dialog or change every control of the
/// tab). Choosing a profile follows the load rules of PDFOCRSettings through
/// PDFAppOcrSettingsBinder::chooseProfile (the notices of frames 43 and 44 are the card slot's).
/// Save and Delete ask by dialogs shown without a nested event loop (PDFAppDialogAnswer); the
/// dialogs belong to the field (PDFDeferredDeletion::setOwner): its end closes them unanswered.
///
/// Bounds: the panel lists at most PDFOCRSettingsStorage::MAXIMUM_NAMES profiles, each read once
/// when the panel opens. Follows PDFAppOcrWorkspace::changed and the configuration of the session
/// (foreign senders: PDFDeferredDeletion::connect). Signals: none.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrProfileField : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int PANEL_WIDTH = 320;

    explicit PDFAppOcrProfileField(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrProfileField() override;

    /// "No profile", "Invoices", "Invoices (changed)"
    static QString getProfileText(const QString& name, bool isChanged);

    /// "Czech, English · Fast models · 300 DPI" (the language codes without a list of names);
    /// "Saved for another OCR engine, not part of this installation"
    static QString getProfileDescription(const PDFOCRLoadedProfile& profile, const QStringList& languageNames);

    PDFAppOcrProfileBox* getBox() const { return m_box; }

    /// The open panel (nullptr when closed)
    PDFAppToolPanelPopup* getPanel() const;

    /// Opens the panel under the box
    void openPanel();

    /// The open dialog of Save or Delete (nullptr = none)
    QDialog* getDialog() const { return m_dialog.data(); }

    /// The works of the rows (tests call them as the rows do)
    void requestSave();
    void requestDelete();
    void requestProfile(const QString& name);

private:
    enum class Action
    {
        None,
        Choose,
        Save,
        Delete
    };

    void onPopupRequested();
    void onRowClicked();
    void onActionQueued();
    void onSaveAnswered(int code);
    void onDeleteAnswered(pdf::PDFAppDocumentChoice choice);
    void onWorkspaceChanged();
    void onConfigurationChanged();
    void updateText();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrProfileBox> m_box;
    QPointer<PDFAppToolPanelPopup> m_panel;
    QPointer<QDialog> m_dialog;
    QString m_deletedName;          ///< The profile the open Delete question asks about
    Action m_pendingAction = Action::None;
    QString m_pendingName;
    bool m_isActionQueued = false;
};

}   // namespace pdf

#endif // PDFAPPOCRPROFILEMENU_H
