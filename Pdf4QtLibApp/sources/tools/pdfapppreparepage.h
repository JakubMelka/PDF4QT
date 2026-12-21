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

#ifndef PDFAPPPREPAREPAGE_H
#define PDFAPPPREPAREPAGE_H

#include "pdfappglobal.h"
#include "pdfapptoolundotarget.h"
#include "pdfscanpreparationsession.h"

#include <QMenu>
#include <QPointer>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <map>
#include <vector>

namespace pdf
{

class PDFAppPrepareCanvasHost;
class PDFAppToolGUIPrepareScans;

/// Undo and Redo of the toolbar of the shell over the history of the session of Prepare Scanned Pages
/// (PDFDocumentToolGUI::getOwnUndoTarget): canUndo / canRedo / undo / redo of the session, none while the detection of
/// the tool runs (isLocked: PDFAppToolGUIPrepareScans::isOwnRunActive of its parent - also between two calls of a
/// chain, R13c-10); undoStateChanged follows the session's undoChanged and the lock (updateLock, called by the GUI on
/// its detectionStateChanged). A child of the GUI made with it (the shell reads the target before the zones exist); the
/// session is given when it is made.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareUndoTarget : public PDFAppToolUndoTarget
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolUndoTarget;

public:
    explicit PDFAppPrepareUndoTarget(QObject* parent);
    virtual ~PDFAppPrepareUndoTarget() override;

    /// The session the commands act on (a sibling: plain connection to its undoChanged)
    void setSession(PDFScanPreparationSession* session);

    virtual bool canUndo() const override;
    virtual bool canRedo() const override;
    virtual void undo() override;
    virtual void redo() override;

    /// The detection of the tool runs: no undo, no redo (see the class)
    bool isLocked() const;

    /// The lock may have changed: undoStateChanged (emitted last)
    void updateLock();

Q_SIGNALS:
    /// The reason of a refused undo or redo (the GUI shows it in the status bar)
    void refused(const QString& reason);

private:
    void onUndoChanged();

    QPointer<PDFScanPreparationSession> m_session;
};

/// THE TOOLBAR ACTIONS OF PREPARE SCANNED PAGES (the zone PDFAppToolGUIPrepareScans::ZONE_TOOLBAR; frames r1.0, r1.1,
/// r1.6): "Detect on checked" (a menu: the checked pages, this page; "Detecting…" disabled during the detection), the
/// icon buttons `pages` (the result view) and `table` (the table view) - checkable, disabled with the reason of the host
/// while their kind has no view -, "Grid 10 mm" (a menu: off and the steps of GRID_STEPS), "Copy to checked" (the four
/// items of the frame -menus), "Reset page" (this page, the checked pages). Undo, Redo, Tutorial, Cancel and the
/// confirm are the shell's.
///
/// The menus are new QMenus opened by popup() under their button (never exec), one at a time, owned by the toolbar
/// (PDFDeferredDeletion::setOwner); each item reaches its own slot queued (the slot may change the pages under the
/// menu). The two-line items of the frame keep the first line as the text and the second as the tooltip.
///
/// The GUI, the session and the host are outside of the subtree: connected by PDFDeferredDeletion::connect. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPreparePageToolbar : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPreparePageToolbar(PDFAppToolGUIPrepareScans* gui, QWidget* parent);
    virtual ~PDFAppPreparePageToolbar() override;

    /// The buttons of the toolbar
    enum class Button
    {
        Detect,
        ResultView,
        TableView,
        Grid,
        Copy,
        Reset
    };

    /// The steps of the grid (millimeters) of the menu "Grid"
    static const std::vector<int>& getGridSteps();

    /// The host of the views (the view buttons follow it); called by the GUI when both exist
    void attachHost(PDFAppPrepareCanvasHost* host);

    QToolButton* getButton(Button button) const;

    /// The menu open now (nullptr = none)
    QMenu* getOpenMenu() const { return m_menu.data(); }

    /// Opens the menu of the button under it (tests and the keyboard: the click does the same). \returns the menu
    QMenu* openMenu(Button button);

    /// The texts of the buttons (frames r1.0, r1.1)
    static QString getDetectText(bool isDetecting);
    static QString getGridText(double gridSpacing);

    /// The text of the status bar after "Copy to checked" (no frame)
    static QString getCopyMessage(int changedPages, int refusedPages);

    /// The text of the status bar after "Reset page" (no frame)
    static QString getResetMessage(int pages);

    // The commands of the items (public: the keyboard of the tests reaches them as the menu does)
    void detectCheckedPages();
    void detectCurrentPage();
    void setGridStep(int millimeters);
    void copyToChecked(PDFScanPreparationCopy what);
    void resetCurrentPage();
    void resetCheckedPages();

private:
    void onDetectClicked();
    void onGridClicked();
    void onCopyClicked();
    void onResetClicked();
    void onResultViewClicked();
    void onTableViewClicked();
    void onDetectCheckedTriggered();
    void onDetectPageTriggered();
    void onGridOffTriggered();
    void onGridStep0Triggered();
    void onGridStep1Triggered();
    void onGridStep2Triggered();
    void onCopyStraighteningTriggered();
    void onCopySplitTriggered();
    void onCopyCropTriggered();
    void onCopyAllTriggered();
    void onResetPageTriggered();
    void onResetCheckedTriggered();
    void onStateChanged();

    /// The enabled states, the checks and the texts of the buttons again
    void updateButtons();

    /// One item of a menu: the text, the second line as its tooltip, the icon, its queued slot
    void addMenuItem(QMenu* menu, const QString& text, const QString& description, const QString& iconName, void (PDFAppPreparePageToolbar::*slot)(), bool isChecked = false, bool isCheckable = false);

    void closeMenu();

    PDFScanPreparationSession* getSession() const;

    QPointer<PDFAppToolGUIPrepareScans> m_gui;
    QPointer<PDFAppPrepareCanvasHost> m_host;
    std::map<Button, QPointer<QToolButton>> m_buttons;
    QPointer<QMenu> m_menu;
};

}   // namespace pdf

#endif // PDFAPPPREPAREPAGE_H
