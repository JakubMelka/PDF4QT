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

#ifndef PDFAPPOCRPAGEMENU_H
#define PDFAPPOCRPAGEMENU_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfglobal.h"
#include "pdfocrparts.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>

#include <set>
#include <vector>

class QAction;
class QMenu;

namespace pdf
{

class PDFAppOcrWorkspace;
class PDFAppToolHost;

/// THE WORK OF THE ENTRIES OF THE ROW MENU for one open tool: a child of the workspace (created by the
/// first menu that needs it, found again by its object name), so an entry has a receiver which outlives
/// its menu. The slot of an action only takes the pages of the action and queues the work (Qt reads the
/// menu after QAction::triggered); the work runs from the event loop and re-reads the workspace.
///
/// recognizePages is THE ONE PLACE where an entry starts a recognition of chosen pages: PDFAppOcrWorkspace::
/// startRecognition(pages) plans exactly these pages; the checked pages stay as the user has them.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageCommands : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppOcrPageCommands(PDFAppOcrWorkspace* workspace);
    virtual ~PDFAppOcrPageCommands() override;

    /// The commands of the workspace (created as its child at the first call); nullptr without a
    /// workspace or after its end
    static PDFAppOcrPageCommands* get(PDFAppOcrWorkspace* workspace);

    /// The property of an action with its pages (QVariantList of qlonglong, ascending)
    static constexpr const char* PAGES_PROPERTY = "pdf4qtOcrPages";

    /// What an entry does
    enum class Command
    {
        Check,
        Uncheck,
        CheckOnly,
        Recognize
    };

    /// Runs a command now (the queued slots and the tests call it)
    void run(Command command, const std::set<PDFInteger>& pages);

    /// Starts the recognition of exactly these pages (see the class)
    PDFOCRPartOutcome recognizePages(const std::set<PDFInteger>& pages);

    /// The outcome of the last start (the refusal of a plan is not a dialog: as for the confirm button,
    /// the refusal of an entry is a transient message of the host of the tool - getHost)
    const PDFOCRPartOutcome& getLastOutcome() const { return m_lastOutcome; }

    /// The host of the tool whose GUI holds the workspace (the workspace is a child of the GUI);
    /// nullptr for a workspace without a tool
    static PDFAppToolHost* getHost(PDFAppOcrWorkspace* workspace);

    /// The pages of an action (PAGES_PROPERTY), bounded by MAXIMUM_PAGES
    static std::set<PDFInteger> getPages(const QAction* action);
    static void setPages(QAction* action, const std::set<PDFInteger>& pages);

    /// The most pages an entry carries (the pages of the document are a bound already)
    static constexpr int MAXIMUM_PAGES = 1000000;

    /// Connects the action of a menu (its pages in PAGES_PROPERTY) to the command; the commands are the
    /// context of the connection
    void connectAction(QAction* action, Command command);

private:
    void onCheckTriggered();
    void onUncheckTriggered();
    void onCheckOnlyTriggered();
    void onRecognizeTriggered();

    struct Pending
    {
        Command command = Command::Check;
        std::set<PDFInteger> pages;
    };

    void queue(Command command, const QAction* action);
    void onQueued();

    QPointer<PDFAppOcrWorkspace> m_workspace;
    std::vector<Pending> m_pending;     ///< Bounded: one per triggered action, emptied by the next turn of the event loop
    bool m_isQueued = false;
    PDFOCRPartOutcome m_lastOutcome;
};

/// The entries of the row menu of stage O2 (PDFAppOcrMenuPoint::PageRow; frame 11 convert-ocr-pages-context,
/// the entries that exist in O2):
///  - order 100: "Check this page" / "Uncheck this page" (the selected rows: "the selected pages"), "Check only
///    this page" (frame 11);
///  - order 150 (feature Recognition): "Recognize this page" / "Recognize this page again" (frame 11) /
///    "Recognize the N selected pages".
/// The pages of an entry: the page of the row, or all selected rows of the list when the row is one of
/// them. "Page settings…" and "Use common settings" are the page exceptions of stage O4.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageMenu
{
public:
    PDFAppOcrPageMenu() = delete;

    /// Adds the contributions (PDFAppOcrPageListPart::registerPart)
    static void registerContributions();

    /// The pages of the target (the row, or the selected rows of the list holding it)
    static std::set<PDFInteger> getTargetPages(PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target);

    /// The pages can be checked or unchecked now
    static bool canCheck(PDFAppOcrWorkspace* workspace, const std::set<PDFInteger>& pages);

    /// A recognition of the pages can start now (an engine, nothing runs, no page is in work)
    static bool canRecognize(PDFAppOcrWorkspace* workspace, const std::set<PDFInteger>& pages);
};

/// The group "check" of the row menu (order 100)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageCheckMenu : public PDFAppOcrMenuContribution
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPageCheckMenu)

public:
    virtual int getOrder() const override { return 100; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;
};

/// The group "recognize" of the row menu (order 150; only with the feature Recognition built)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrPageRecognizeMenu : public PDFAppOcrMenuContribution
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppOcrPageRecognizeMenu)

public:
    virtual int getOrder() const override { return 150; }
    virtual int populate(QMenu* menu, PDFAppOcrWorkspace* workspace, const PDFAppOcrMenuTarget& target) const override;
};

}   // namespace pdf

#endif // PDFAPPOCRPAGEMENU_H
