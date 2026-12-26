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

#ifndef PDFAPPOCRBATCHTOOLBAR_H
#define PDFAPPOCRBATCHTOOLBAR_H

#include "pdfappglobal.h"
#include "pdfocrsettings.h"

#include <QPointer>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QWidget>

#include <map>

namespace pdf
{

class PDFAppToolGUIOcrBatch;
class PDFAppToolPanelPopup;

/// THE TOOLBAR ACTIONS OF BATCH RECOGNIZE TEXT (frame convert-ocr-batch, toolbar): "Add files…" (file-plus), "Add
/// folder…" (folder-open), the icon buttons remove the selected file (trash) and clear the list (x-circle); divider;
/// the source of the settings (settings: "Last settings", "Profile: Invoices") with its panel of frame
/// convert-ocr-batch-menus-settings; divider; "Open result" (external-link). Every disabled button says its reason
/// (tooltip and accessible description): an empty list, no selection, no finished batch, the batch runs.
///
/// The panel of the source: "Last settings of Recognize Text" / "Resolution, layout, preprocessing, restrictions,
/// user words" (settings), the divider, "SAVED PROFILES" and one row per stored profile (bookmark; the languages,
/// models and resolution as PDFAppOcrProfileField::getProfileDescription says them), the source of now checked. A new
/// panel each time it opens (the profiles of the storage of that moment, at most PDFOCRSettingsStorage::MAXIMUM_NAMES,
/// read once). A row closes the panel and its choice runs from the event loop (PDFAppToolGUIOcrBatch::chooseSource).
///
/// A view of the GUI (batchStateChanged, a foreign sender: PDFDeferredDeletion::connect); a click calls the command
/// of the GUI as its last thing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrBatchToolbar : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    static constexpr int SOURCE_PANEL_WIDTH = 360;

    /// The dynamic property of a row of the panel: the name of its profile (empty = the last settings)
    static constexpr const char* PROFILE_PROPERTY = "ocrBatchProfile";

    explicit PDFAppOcrBatchToolbar(PDFAppToolGUIOcrBatch* gui, QWidget* parent);
    virtual ~PDFAppOcrBatchToolbar() override;

    QToolButton* getAddFilesButton() const { return m_addFilesButton; }
    QToolButton* getAddFolderButton() const { return m_addFolderButton; }
    QToolButton* getRemoveButton() const { return m_removeButton; }
    QToolButton* getClearButton() const { return m_clearButton; }
    QToolButton* getSourceButton() const { return m_sourceButton; }
    QToolButton* getOpenResultButton() const { return m_openResultButton; }

    /// "Last settings", "Profile: Invoices"
    static QString getSourceText(const QString& profileName);

    /// The open panel of the source (nullptr = closed)
    PDFAppToolPanelPopup* getSourcePanel() const;

    /// Opens the panel of the source under its button
    void openSourcePanel();

private:
    void onStateChanged();
    void onAddFilesClicked();
    void onAddFolderClicked();
    void onRemoveClicked();
    void onClearClicked();
    void onSourceClicked();
    void onOpenResultClicked();
    void onSourceRowClicked();
    void onSourceQueued();

    QPointer<PDFAppToolGUIOcrBatch> m_gui;
    QPointer<QToolButton> m_addFilesButton;
    QPointer<QToolButton> m_addFolderButton;
    QPointer<QToolButton> m_removeButton;
    QPointer<QToolButton> m_clearButton;
    QPointer<QToolButton> m_sourceButton;
    QPointer<QToolButton> m_openResultButton;
    QPointer<PDFAppToolPanelPopup> m_sourcePanel;
    QString m_pendingSource;
    bool m_isSourceQueued = false;
};

}   // namespace pdf

#endif // PDFAPPOCRBATCHTOOLBAR_H
