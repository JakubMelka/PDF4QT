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

#ifndef PDFAPPOCRREGIONDIALOG_H
#define PDFAPPOCRREGIONDIALOG_H

#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrrecognitioncard.h"
#include "pdffluentwidgets.h"
#include "pdfglobal.h"
#include "pdfocrconfiguration.h"
#include "pdfocrmodel.h"

#include <QPointer>
#include <QPushButton>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace pdf
{

class PDFAppOcrCanvasRegions;
class PDFAppParagraph;

/// THE DIALOG OF A REGION (frames convert-ocr-region-dialog 27, -region-dialog-menus 28; w 480, blue): the title
/// "Region", the subtitle "Page 3 · 483 × 186 pt"; the rows Name (a field, at most
/// PDFOCRRegionEdits::MaximumRegionNameLength characters), Type (Recognize text / Leave out), Reading order (1 -
/// PDFOCRRegionEdits::MaximumRegionOrder), Languages (the select of the page settings dialog, C-3: "Common settings
/// (Czech + English)" or the own list "German + English"; its panel has the search, several languages and their
/// order - PDFAppOcrPageLanguagesPanel with this dialog as its PDFAppOcrLanguagesOwner), Layout ("Common settings"
/// and the 12 layouts in the order of frame 28); Cancel | Save Region (Primary, check).
///
/// Save Region asks the regions part for the check of the region (PDFOCRRegionEdits::checkRegion and the guard of
/// the regions): a refusal is shown under the fields with its text and the dialog stays; else the dialog is accepted
/// and the regions part writes the region (changeRegion). Opened by its requester with PDFAppDialogAnswer::show (no
/// nested event loop); the part closes it by the deferred deletion (a new revision, the region gone). The regions
/// part is held by QPointer (the dialog is parented to the window, the part may go first).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionDialog : public PDFAppCardDialog, public PDFAppOcrLanguagesOwner
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 480;
    static constexpr int FIELD_WIDTH = 220;
    static constexpr int LIST_WIDTH = 330;

    /// The value of the list Layout for the common settings (else the value of PDFOCRLayout)
    static constexpr int COMMON_LAYOUT = -1;

    /// \param regions The part, which checks the region on Save Region (and gives the workspace of the languages)
    /// \param commonLayout The layout of the common settings (the description of "Common settings")
    explicit PDFAppOcrRegionDialog(PDFAppOcrCanvasRegions* regions,
                                   PDFInteger pageIndex,
                                   const PDFOCRRegion& region,
                                   PDFOCRLayout commonLayout,
                                   QWidget* parent);
    virtual ~PDFAppOcrRegionDialog() override;

    // PDFAppOcrLanguagesOwner (the languages panel of the select Languages)
    virtual QObject* getLanguagesObject() override { return this; }
    virtual PDFAppOcrWorkspace* getLanguagesWorkspace() const override;
    virtual const std::optional<QStringList>& getOwnLanguages() const override { return m_ownLanguages; }
    virtual void setOwnLanguages(const std::optional<QStringList>& languages) override;
    virtual QStringList getCommonLanguageCodes() const override;

    /// The languages panel of the select (nullptr before it was opened)
    PDFAppOcrPageLanguagesPanel* getLanguagesPanel() const;

    PDFInteger getPageIndex() const { return m_pageIndex; }

    /// The region of the fields (the id and the rectangle of the region the dialog was opened for)
    PDFOCRRegion getRegion() const;

    /// The subtitle of a region ("Page 3 · 483 × 186 pt")
    static QString getSubtitle(PDFInteger pageIndex, const QRectF& rect);

    /// The text of the refusal shown (empty = none)
    QString getErrorText() const;

    PDFLineEdit* getNameField() const { return m_nameField.data(); }
    PDFAppOcrChoiceBox* getTypeBox() const { return m_typeBox.data(); }
    PDFSpinBox* getOrderBox() const { return m_orderBox.data(); }
    PDFAppOcrPageLanguagesBox* getLanguagesBox() const { return m_languagesBox.data(); }
    PDFAppOcrChoiceBox* getLayoutBox() const { return m_layoutBox.data(); }
    QPushButton* getSaveButton() const { return m_saveButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }

private:
    void onSaveClicked();
    void onFieldChanged();

    /// Shows the refusal under the fields (empty = hides it)
    void setError(const QString& text);

    /// The text of the select Languages
    void updateLanguagesText();

    QWidget* createRow(const QString& label, QWidget* control, int width);

    QPointer<PDFAppOcrCanvasRegions> m_regions;
    PDFInteger m_pageIndex = -1;
    PDFOCRRegion m_region;                          ///< The region the dialog was opened for
    std::optional<QStringList> m_ownLanguages;      ///< nullopt = the common languages
    QPointer<PDFLineEdit> m_nameField;
    QPointer<PDFAppOcrChoiceBox> m_typeBox;
    QPointer<PDFSpinBox> m_orderBox;
    QPointer<PDFAppOcrPageLanguagesBox> m_languagesBox;
    QPointer<PDFAppOcrChoiceBox> m_layoutBox;
    QPointer<QWidget> m_errorRow;
    QPointer<PDFAppParagraph> m_errorText;
    QPointer<QPushButton> m_saveButton;
    QPointer<QPushButton> m_cancelButton;
};

}   // namespace pdf

#endif // PDFAPPOCRREGIONDIALOG_H
