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

#ifndef PDFAPPEDITCONTENTKEYBOARD_H
#define PDFAPPEDITCONTENTKEYBOARD_H

#include "pdfappglobal.h"
#include "pdfapptoolkeys.h"
#include "pdfdeferreddeletion.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <vector>

class QAction;
class QWidget;

namespace pdf
{

class PDFAppEditContentActionEntry;
class PDFAppEditContentContext;
class PDFAppEditContentRegistry;

// Edit Content, stage E1, package P14 (GUI of the tool, shell, keys). Plan: zadani_gui.md 4.20
// (keys: way 3), 4.23 (F6 between the regions), KE.23. The list of the keys is the dialog Keyboard shortcuts
// of the application (PDFAppShortcutsDialog), it replaced the card Keyboard of KE.22.

/// The shortcuts of the tool with a modifier (zadani_gui.md 4.20, way 3) and the walk between
/// the regions of the window.
///
/// - install creates one QAction with Qt::WidgetWithChildrenShortcut on the key widget of the
///   host for every key of the scope Tool of the action entries of the registry
///   (PDFAppEditContentKeyTable::getRows); an action only calls
///   PDFAppEditContentContext::triggerAction (the work runs from the event loop). The actions are
///   children of this object, removed from the key widget by uninstall and by the hook retire().
/// - F6 / Shift+F6 move the focus to the next / previous region: toolbar -> left panel ->
///   canvas -> right panel (zadani_gui.md 4.23).
/// - The unmodified keys of the canvas (way 1) are not here: the view gives them to the tool
///   controller. The commands of the application (way 2) are PDFDocumentToolGUI::
///   handleDocumentCommand of the GUI of the tool.
/// - This file also registers the action entries of P14 (Preview, Keyboard Shortcuts, Clear
///   Page) - registerParts.
///
/// Threads and ownership: a child of the GUI of the tool (it lives as long as the tool), GUI
/// thread. The key widget is foreign (the view of the document): held by a QPointer; its
/// actions are removed when the tool ends.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentKeyboard : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppEditContentKeyboard(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentKeyboard() override;

    /// Creates the actions on the key widget (the actions created before are removed first)
    void install(QWidget* keyWidget);

    /// Removes the actions from the key widget
    void uninstall();

    /// The actions installed (tests)
    std::vector<QAction*> getActions() const;

    /// The entries of this file for the registry (see the class)
    static void registerParts(PDFAppEditContentRegistry* registry);

    /// The keys of the tool for the dialog Keyboard shortcuts (PDFDocumentToolGUI::getKeyGroups; frame
    /// shortcuts-dialog-tool-many): Tools (the letters of the tool entries and the keys of the canvas of the action
    /// entries), On the page (the keys of the tool Select, when it is registered), Arrange (the shortcuts of the action
    /// entries), In the tool (F6 and the shortcuts of the menu View) and the groups of the tab entries - of the registry
    /// of the context, with what can run now. The sequences of Arrange and of In the tool do not depend on the state.
    static std::vector<PDFAppToolKeyGroup> getKeyGroups(const PDFAppEditContentContext* context);

    /// The keys of the walk between the regions (F6, Shift+F6): the actions of install and the group In the tool
    static std::vector<PDFAppToolKey> getRegionKeys();

    /// Why the page cannot be edited now (Preview, a read-only page, a run), empty = it can
    static QString getEditingRefusalReason(const PDFAppEditContentContext* context);

    /// Why the action entry, which is hidden or disabled now, cannot run (the gray rows of the dialog Keyboard
    /// shortcuts), empty = no special reason
    static QString getRefusalReason(const PDFAppEditContentContext* context, const PDFAppEditContentActionEntry& entry);

    /// The same for a command of the application, which the active tool or an action entry answers
    /// (PDFDocumentToolGUI::getDocumentCommandReason)
    static QString getCommandRefusalReason(const PDFAppEditContentContext* context, const QString& commandId);

    /// Why the key of a command does not run it now: while a text is typed, a key without Ctrl writes its character and
    /// Home, End, Page Up and Page Down move the caret (PDFDocumentToolGUI::getCommandKeyReason). Empty = it runs it,
    /// as Ctrl+C or Delete, which the typing answers itself.
    static QString getCommandKeyReason(const PDFAppEditContentContext* context, const QString& commandId, const QKeySequence& sequence);

    /// The identifiers of the action entries of this file, which answer the commands of the application
    /// (zadani_gui.md 4.20, way 2): "command." + the identifier of the command (tests)
    static QString getCommandActionId(const QString& commandId);

    /// The regions of the window in the order of F6 (zadani_gui.md 4.23): the toolbar, the left panel, the canvas,
    /// the right panel; a region, which does not exist, is left out (tests)
    std::vector<QWidget*> getRegions() const;

protected:
    virtual void retire() override;

private:
    void onActionTriggered();
    void onNextRegion();
    void onPreviousRegion();

    /// Moves the focus to the next (\p step 1) or previous (-1) region
    void moveToRegion(int step);

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<QWidget> m_keyWidget;
    std::vector<QPointer<QAction>> m_actions;
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTKEYBOARD_H
