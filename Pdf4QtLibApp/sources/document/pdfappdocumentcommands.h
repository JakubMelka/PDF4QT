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

#ifndef PDFAPPDOCUMENTCOMMANDS_H
#define PDFAPPDOCUMENTCOMMANDS_H

#include "pdfappcommandavailability.h"
#include "pdfappglobal.h"
#include "pdfdeferreddeletion.h"

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <array>
#include <optional>

namespace pdf
{

class PDFAppDocument;
class PDFAppDocumentTab;
class PDFAppDocumentView;

/// Package of step 3 (and of step 4), which implements a command of the document tab (step 3 plan,
/// chapter 2): one command handler per package, created by the document tab
enum class PDFAppDocumentPackage
{
    Model,          ///< A - model, lifecycle, undo / redo, lock, Edit a Copy
    View,           ///< B - view, toolbar, panels File / View / Go to, Select menu, status bar
    Panels,         ///< C - sidebar and the navigation panels (thumbnails, bookmarks, ...)
    Search,         ///< D - search, text index, signatures, speech
    File,           ///< E - save, print, e-mail, automatic refresh
    Properties,     ///< F - properties, links and actions, rendering issues, developer view
    Annotate,       ///< Step 4 A - Annotate and Insert panels, creation tools, Mark as annotations
    AnnotationEdit, ///< Step 4 B - editing of the annotations on the page (clipboard, properties, align, ...)
    NotesOutline    ///< Step 4 C - editing of the outline (and of the notes)
};

/// Table "command id -> package" of the commands of the document tab. The ids are
/// the ids of PDFAppCommands (registered in the command registry with the scope
/// Document or Canvas); every such command belongs to exactly one package.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentCommandTable
{
public:
    PDFAppDocumentCommandTable() = delete;

    /// Commands of the package
    static QStringList getCommands(PDFAppDocumentPackage package);

    /// All commands of the document tab
    static QStringList getAllCommands();

    /// Package of the command. \returns false, if the command is not a command of the document tab
    static bool findPackage(const QString& commandId, PDFAppDocumentPackage* package);

    /// The command is a command of the package (a lookup in a set built once; the
    /// window asks it for every command at every change of the state)
    static bool isCommandOf(PDFAppDocumentPackage package, const QString& commandId);

    /// Number of the packages (PDFAppDocumentPackage)
    static constexpr size_t PACKAGE_COUNT = 9;

    /// All packages in their order
    static std::array<PDFAppDocumentPackage, PACKAGE_COUNT> getPackages();

private:
    static QSet<QString> createSet(PDFAppDocumentPackage package);
};

/// Base of the command handler of one package (step 3 plan 1.1). The window keeps
/// one QAction per command and dispatches it to the current tab
/// (PDFAppTab::executeCommand); the document tab asks its handlers. A handler
/// reads its state at each call (isEnabled, isChecked) and emits stateChanged,
/// when the state of its commands may have changed (the window updates the
/// actions then).
///
/// The handler is a child of the tab and lives as long as the tab; the document
/// and the view of the tab live longer than the handlers (the tab deletes the
/// handlers first).
///
/// Deferred deletion (step A): a handler is retired with its tab; its hook retire() (PDFRetirable) ends what the
/// handler has outside the tab (its dialogs and popups parented to the window, a running command).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentCommandHandler : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppDocumentCommandHandler(PDFAppDocumentPackage package, PDFAppDocumentTab* tab);
    virtual ~PDFAppDocumentCommandHandler() override;

    PDFAppDocumentPackage getPackage() const { return m_package; }

    /// The tab, its document and its view (nullptr, when the tab is being destroyed)
    PDFAppDocumentTab* getTab() const;
    PDFAppDocument* getDocument() const;
    PDFAppDocumentView* getView() const;

    /// Commands of the handler (the commands of its package in the table)
    QStringList getCommands() const;

    /// The handler handles the command
    bool handles(const QString& commandId) const;

    /// Runs the command (only a command of the handler, which is enabled). The
    /// code of a command may run dialogs and delete the tab: nothing of the handler
    /// is used after the call.
    virtual void execute(const QString& commandId) = 0;

    /// The command is enabled (default: the document is shown - state Ready)
    virtual bool isEnabled(const QString& commandId) const;

    /// The command is checked (default: false)
    virtual bool isChecked(const QString& commandId) const;

    /// What isEnabled says and, for a disabled command, whether it can run later in this
    /// content and why it cannot run now (the dialog Keyboard shortcuts). isEnabled alone
    /// decides what runs: the two never disagree. No side effects.
    PDFAppCommandAvailability getAvailability(const QString& commandId) const;

Q_SIGNALS:
    /// The enabled or checked state of the commands may have changed
    void stateChanged();

protected:
    /// The hook of PDFDeferredDeletion::retire (step 4, PDFRetirable): the handler closes its dialogs and popups
    /// parented to the window without their answers (setOwner) and ends a running command. Emits none of the
    /// handler's signals, opens no dialog, waits for nothing. An override calls BaseClass::retire() first.
    virtual void retire() override;

    /// Why a command of the handler, which isEnabled refuses, does not run (the document is
    /// ready): the first true reason, in the order of isEnabled. Never Available. Default: the
    /// general reason.
    virtual PDFAppCommandAvailability getRefusal(const QString& commandId) const;

    /// Why the document cannot be changed by the user now - an open tool (NeverHere), the lock or the
    /// display version of an XFA form, a running operation; std::nullopt = none of them
    std::optional<PDFAppCommandAvailability> getChangeRefusal() const;

private:
    PDFAppDocumentPackage m_package;
    QPointer<PDFAppDocumentTab> m_tab;
};

}   // namespace pdf

#endif // PDFAPPDOCUMENTCOMMANDS_H
