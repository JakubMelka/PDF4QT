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

#ifndef PDFAPPCOMMANDAVAILABILITY_H
#define PDFAPPCOMMANDAVAILABILITY_H

#include "pdfappglobal.h"

#include <QCoreApplication>
#include <QString>

namespace pdf
{

/// Whether a command can run in the content of a tab (the dialog Keyboard shortcuts):
/// "enabled" alone does not tell a command, which cannot run at this moment (Copy without
/// a selection - gray with its reason), from a command, which never works in this content
/// (Full screen while a tool is open - not listed). A value.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppCommandAvailability
{
public:
    enum class State
    {
        Available,      ///< The command runs now
        Unavailable,    ///< The command works in this content, but not at this moment (getReason says why)
        NeverHere       ///< The command never works in this content
    };

    PDFAppCommandAvailability() = default;

    static PDFAppCommandAvailability available() { return PDFAppCommandAvailability(State::Available, QString()); }
    static PDFAppCommandAvailability neverHere() { return PDFAppCommandAvailability(State::NeverHere, QString()); }

    /// \p reason is a short translated text ("Nothing to redo"); an empty one gets the general reason
    static PDFAppCommandAvailability unavailable(const QString& reason);

    State getState() const { return m_state; }
    bool isAvailable() const { return m_state == State::Available; }
    bool isNeverHere() const { return m_state == State::NeverHere; }

    /// Why the command cannot run now, empty for the other states
    const QString& getReason() const { return m_reason; }

    bool operator==(const PDFAppCommandAvailability&) const = default;

private:
    PDFAppCommandAvailability(State state, QString reason) : m_state(state), m_reason(std::move(reason)) { }

    State m_state = State::NeverHere;
    QString m_reason;
};

/// The reasons, which more commands share (GUI_overhaul, frames shortcuts-dialog-*): short
/// texts, they stand in a row of the dialog next to the action
class PDF4QTLIBAPPSHARED_EXPORT PDFAppCommandReasons
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppCommandReasons)

public:
    PDFAppCommandReasons() = delete;

    static QString documentLoading() { return tr("Document loading"); }
    static QString documentLocked() { return tr("Document locked"); }
    static QString noPermission() { return tr("No permission"); }
    static QString operationRunning() { return tr("Operation running"); }
    static QString noPages() { return tr("No pages"); }
    static QString nothingToUndo() { return tr("Nothing to undo"); }
    static QString nothingToRedo() { return tr("Nothing to redo"); }
    static QString searchFirst() { return tr("Search for a text first"); }
    static QString saveDocumentFirst() { return tr("Save the document first"); }

    /// A command without a reason of its own
    static QString notAvailableNow() { return tr("Not available now"); }
};

}   // namespace pdf

#endif // PDFAPPCOMMANDAVAILABILITY_H
