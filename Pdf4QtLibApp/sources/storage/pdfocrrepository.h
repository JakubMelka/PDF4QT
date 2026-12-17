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

#ifndef PDFOCRREPOSITORY_H
#define PDFOCRREPOSITORY_H

#include "pdfappglobal.h"
#include "pdfdatabase.h"
#include "pdfocrsettingsstorage.h"

#include <QPointer>

namespace pdf
{

/// The storage of the settings of Recognize Text and its relatives in the database of the
/// application: the table ocr_value of the migration 5 behind the interface of the core
/// (PDFOCRSettingsStorage). The core (PDFOCRSettings) decides what the values mean and validates
/// them; this class only keeps bytes by a scope and a name.
///
/// ONE HOME PER VALUE: the last configuration, the profiles, the export options and the options of
/// the later stages (the batch, Prepare Scanned Pages, the apply) live here and nowhere else -
/// not in the table tool_parameter of the shell (PDFDocumentToolOcr has no stored parameter) and
/// not in the table setting. Nothing of the QSettings of the old Editor is imported.
///
/// UNTRUSTED ROWS: a value longer than MAXIMUM_VALUE_SIZE is never read out of the database (the
/// query returns it only up to the limit), a value that is not a blob is no value, a name that is
/// not a valid name is not listed, at most MAXIMUM_NAMES names are listed and a new name of a full
/// scope is not written.
///
/// A SECOND INSTANCE of the application: every call reads or writes the database of that moment,
/// so the other instance gets a written value at its next load (the next opening of the tool, of
/// the profile menu, of the export dialog) and the last writer wins - an open tool does not take
/// over the settings of the other instance while the user works with it. Every write logs a change
/// of the topic getTopic() with the scope as its key (the triggers of the migration); nobody
/// listens to it in stage O1, the profile menu (O2) and the batch (O6) may.
///
/// A value object over the database, as the other repositories; the thread of the database (GUI).
class PDF4QTLIBAPPSHARED_EXPORT PDFOcrRepository : public PDFOCRSettingsStorage
{
public:
    /// The topic of the changes of the table (PDFDatabaseNotifier)
    static QString getTopic() { return QStringLiteral("ocr_value"); }

    explicit PDFOcrRepository(PDFDatabase* database);

    virtual std::optional<QByteArray> read(const QString& scope, const QString& name) const override;
    virtual bool write(const QString& scope, const QString& name, const QByteArray& value) override;
    virtual bool remove(const QString& scope, const QString& name) override;
    virtual QStringList list(const QString& scope) const override;

    /// The error of the last call, which failed in the database (no error for a refused value)
    const PDFDatabaseError& getLastError() const { return m_lastError; }

private:
    PDFDatabaseConnection* getConnection() const;

    QPointer<PDFDatabase> m_database;
    mutable PDFDatabaseError m_lastError;
};

}   // namespace pdf

#endif // PDFOCRREPOSITORY_H
