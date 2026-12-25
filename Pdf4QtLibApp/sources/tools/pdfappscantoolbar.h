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

#ifndef PDFAPPSCANTOOLBAR_H
#define PDFAPPSCANTOOLBAR_H

#include "pdfappglobal.h"
#include "pdfappscanmenu.h"
#include "pdfappscanworkspace.h"

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QToolButton>

namespace pdf
{

class PDFAppDocumentView;
class PDFAppToolPanelBuilder;
class PDFAppToolToolbar;

/// THE TOOLBAR of Scan to PDF (package S6; every frame convert-scan*): Scanner, Source, Mode, Resolution, Paper, a
/// divider, Preview, Scan (Scan More once there are pages). The same buttons in every state, only their texts and what is
/// enabled change.
///
/// The menus offer only what the chosen scanner and its source can do (PDFAppScanSettings::getOfferedModes,
/// getOfferedPapers, the resolutions of the source). A choice is a changed copy of the settings of the workspace given
/// to setSettings; the buttons and the check marks always show the settings of the workspace, never the click.
///
/// Scan and Preview are asked for by signals: the GUI writes a number, which is still being typed in the right panel,
/// into the settings first.
///
/// Ownership: a child of the widget of the actions, which the shell makes again after a change of the language. The
/// workspace is held by QPointer (nullptr = a tool without a shell). Signals are emitted last.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppScanToolbar : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Values of the rows, which are no choices
    static constexpr int ROW_RELOAD = -1;               ///< Reload devices
    static constexpr int ROW_CUSTOM_RESOLUTION = -2;    ///< Custom

    /// Most resolutions of the menu; a scanner with more of them has the usual ones and Custom
    static constexpr int MAXIMUM_RESOLUTIONS = 10;

    /// Longest name of a scanner in the button [pixels]
    static constexpr int MAXIMUM_NAME_WIDTH = 180;

    /// \param workspace The open tool, may be null
    /// \param builder The builder of the actions, its widget is the parent
    /// \param toolbar The toolbar of the shell, which opens the menus, may be null
    /// \param view The view of the document, may be null (the own tab)
    explicit PDFAppScanToolbar(PDFAppScanWorkspace* workspace, PDFAppToolPanelBuilder& builder, PDFAppToolToolbar* toolbar, PDFAppDocumentView* view);
    virtual ~PDFAppScanToolbar() override;

    PDFAppScanMenu* getScannerMenu() const { return m_scannerMenu.data(); }
    PDFAppScanMenu* getSourceMenu() const { return m_sourceMenu.data(); }
    PDFAppScanMenu* getModeMenu() const { return m_modeMenu.data(); }
    PDFAppScanMenu* getResolutionMenu() const { return m_resolutionMenu.data(); }
    PDFAppScanMenu* getPaperMenu() const { return m_paperMenu.data(); }
    QToolButton* getPreviewButton() const { return m_previewButton.data(); }
    QToolButton* getScanButton() const { return m_scanButton.data(); }

    /// The resolutions of the menu: all of them, or the usual ones and the chosen one
    static std::vector<int> getMenuResolutions(const std::vector<int>& offered, int chosen);

Q_SIGNALS:
    void scanRequested();
    void previewRequested();

    /// Custom of the menu Resolution: the field of the right panel gets the focus
    void customResolutionRequested();

private:
    PDFAppScanMenu* addMenu(PDFAppToolPanelBuilder& builder, PDFAppToolToolbar* toolbar, PDFAppDocumentView* view, const QString& objectName, const QString& iconName, int width);

    void updateState();
    void updateScannerMenu();
    void updateSettingsMenus();

    void onScannerChosen(int value);
    void onSourceChosen(int value);
    void onModeChosen(int value);
    void onResolutionChosen(int value);
    void onPaperChosen(int value);
    void onPreviewClicked();
    void onScanClicked();

    /// Gives the settings to the workspace and shows, what came of them. The last call: slots of the workspace run.
    void changeSettings(const PDFAppScanSettings& settings);

    /// The text of a button, its tooltip and its name ("Source: Feeder")
    static void setButtonTexts(const PDFAppScanMenu* menu, const QString& text, const QString& label, const QString& value);

    QPointer<PDFAppScanWorkspace> m_workspace;
    QPointer<PDFAppScanMenu> m_scannerMenu;
    QPointer<PDFAppScanMenu> m_sourceMenu;
    QPointer<PDFAppScanMenu> m_modeMenu;
    QPointer<PDFAppScanMenu> m_resolutionMenu;
    QPointer<PDFAppScanMenu> m_paperMenu;
    QPointer<QToolButton> m_previewButton;
    QPointer<QToolButton> m_scanButton;
    QStringList m_deviceIds;        ///< The scanners of the rows of the menu Scanner
};

}   // namespace pdf

#endif // PDFAPPSCANTOOLBAR_H
