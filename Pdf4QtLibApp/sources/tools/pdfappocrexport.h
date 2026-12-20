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

#ifndef PDFAPPOCREXPORT_H
#define PDFAPPOCREXPORT_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrexportdialog.h"
#include "pdfglobal.h"
#include "pdfocrexportjob.h"
#include "pdfocrsettings.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include <functional>

class QAction;
class QToolButton;

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFAppToolHost;
class PDFDocumentToolGUI;

/// THE EXPORT OF ONE OPEN TOOL (feature ExportMenu, stage O4, package EXPORT): the items of the menu point Export open
/// the dialog of their format (frames 96 - 101, PDFAppOcrExportDialog); an export done opens the dialog of frame 102
/// (PDFAppOcrExportDoneDialog), whose "Show in Folder" goes to the navigator of the tab (it opens a local folder only)
/// and whose "Open File" opens the one file the export has just written, after it was checked to be a local file.
///
/// One object per workspace: a child of the workspace (get finds or creates it), closed with the tool. The dialogs
/// are parented to the window and owned by this object (PDFDeferredDeletion::setOwner): the end of the tool closes
/// them; an export that runs is canceled by the retire hook of its dialog. One export dialog at a time (a second
/// item brings nothing new while one is open). The slot of an action queues its work (Qt reads the menu after
/// QAction::triggered). No lambda; emits nothing. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportCommands : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    virtual ~PDFAppOcrExportCommands() override;

    static constexpr const char* OBJECT_NAME = "ocrExportCommands";
    static constexpr const char* FORMAT_PROPERTY = "ocrExportFormat";

    /// The commands of the workspace (created at the first call); nullptr after its end
    static PDFAppOcrExportCommands* get(PDFAppOcrWorkspace* workspace);

    /// Why the toolbar button Export and the items of its menu are disabled now (empty: enabled): the gate
    /// CopyContent (frame 103, PDFOCRReviewEdits::getCopyTextGuard) or no result yet (frame 9). Constant.
    static QString getRefusal(const PDFAppOcrWorkspace* workspace);

    /// Opens the dialog of the format over \p parent (its window); an open dialog stays the one. \returns the dialog,
    /// nullptr when the export is refused now (getRefusal) or the tool has ended
    PDFAppOcrExportDialog* openDialog(PDFOCRExportOptions::Format format, QWidget* parent);

    PDFAppOcrExportDialog* getDialog() const { return m_dialog.data(); }
    PDFAppOcrExportDoneDialog* getDoneDialog() const { return m_doneDialog.data(); }

    /// Connects the item of the menu (its format in FORMAT_PROPERTY) to the commands (a foreign sender)
    void connectAction(QAction* action);

    /// "Show in Folder" of frame 102: the folder of the written files, through the navigator of the tab (it opens an
    /// existing local folder only). \returns it was asked
    bool showInFolder(const PDFOCRExportReport& report);

    /// "Open File" of frame 102: the one file the export wrote, when it is a local file that exists and has the suffix
    /// of the format of the export (R12b-14); the program of the system for its type. \returns it was asked and opened;
    /// otherwise \p reason (may be null) gets the true reason (R12c-12: no longer there, not on this computer, not of
    /// the format, no program opens it; empty when the export did not write exactly one file)
    bool openFile(const PDFOCRExportReport& report, QString* reason = nullptr);

    /// No frame (R12b-14, R12c-12): "No program opens .hocr files. The file is in the folder C:\Export."
    static QString getNoProgramText(const QString& suffix, const QString& folder);

    /// No frame (R12c-12): "The exported file C:\Export\notes.txt is no longer there."
    static QString getFileGoneText(const QString& fileName);

    /// No frame (R12c-12): "The file C:\Export\notes.bat is not a .txt file of this export, so it is not opened."
    static QString getOtherFormatText(const QString& fileName, const QString& suffix);

    /// No frame (R12c-12): "The exported file \\server\share\notes.txt is not on this computer, so it is not opened."
    static QString getNotLocalText(const QString& fileName);

    /// Replaces the opening of an address outside of the application (tests): a folder of Show in Folder and the file
    /// of Open File come to the opener instead. nullptr = the navigator of the tab and the system.
    using ExternalOpener = std::function<bool(const QUrl& url)>;
    static void setExternalOpener(ExternalOpener opener);

private:
    explicit PDFAppOcrExportCommands(PDFAppOcrWorkspace* workspace);

    void onActionTriggered();
    void onQueued();
    void onDialogAnswered(int code);
    void onDoneAnswered(int code);

    /// openFile with the reason of a refusal (\p reason not null)
    bool openFileOf(const PDFOCRExportReport& report, QString* reason);

    /// The host of the tool of the workspace (nullptr without one)
    PDFAppToolHost* getHost() const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFAppOcrExportDialog> m_dialog;           ///< Parented to the window, owned by this (setOwner)
    QPointer<PDFAppOcrExportDoneDialog> m_doneDialog;   ///< The same
    PDFOCRExportReport m_doneReport;                    ///< The report the done dialog shows
    QPointer<QWidget> m_pendingParent;                  ///< The window of the queued item
    int m_pendingFormat = -1;                           ///< The format of the queued item (-1 = none)
    bool m_isQueued = false;

    static ExternalOpener s_externalOpener;
};

/// The items of the menu point Export (frame convert-ocr-menus-export 95): four items with the texts of the frame -
/// the title as the text of the item, the second line as its tooltip and status tip (the menus of the tool are QMenus
/// of the contribution points, coordinator's decision 8) - with the icons txt, hocr, alto, tsv. Disabled with the
/// reason as the tooltip while the export is refused (PDFAppOcrExportCommands::getRefusal).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportMenu : public PDFAppOcrMenuContribution
{
public:
    static constexpr int ORDER = 450;

    virtual int getOrder() const override { return ORDER; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;
};

/// The state of the toolbar button Export (frames 9 and 103): enabled when the export is possible, else disabled
/// with the reason as its tooltip and accessible description ("Export – not available: the permissions of the
/// document do not allow copying its content"). A child of the button (a part of the toolbar); the workspace and its
/// state are foreign senders (PDFDeferredDeletion::connect). Emits nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportButtonState : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrExportButtonState(PDFAppOcrWorkspace* workspace, QToolButton* button);
    virtual ~PDFAppOcrExportButtonState() override;

    /// Reads the state again (the slots call it)
    void update();

private:
    void onChanged();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<QToolButton> m_button;
    QString m_text;     ///< The text of the button (its tooltip while it is enabled)
};

/// The toolbar contribution of the button Export (getFeature() == ExportMenu): attaches PDFAppOcrExportButtonState
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportToolbar : public PDFAppOcrToolbarContribution
{
public:
    virtual PDFAppOcrFeature getFeature() const override { return PDFAppOcrFeature::ExportMenu; }
    virtual void attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const override;
};

/// THE ENTRY OF THE PACKAGE: registerPart() adds the menu and the toolbar contribution (WIRE calls it in
/// PDFAppToolGUIOcr::registerOcrTools and sets the feature ExportMenu built)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrExportPart
{
public:
    PDFAppOcrExportPart() = delete;

    static void registerPart();
};

}   // namespace pdf

#endif // PDFAPPOCREXPORT_H
