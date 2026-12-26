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

#ifndef PDFOCRSETTINGSSTORAGE_H
#define PDFOCRSETTINGSSTORAGE_H

#include "pdfglobal.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <optional>
#include <utility>

namespace pdf
{

/// WHERE THE TOOL KEEPS ITS SETTINGS (requirement W09): values of bytes by a scope and a name.
/// The core knows only this interface; the new application implements it over its SQLite storage
/// (PDFOcrRepository), a test or a tool without a storage uses PDFOCRMemorySettingsStorage. The
/// header needs Qt Core only (the storage of the application and its tests include it without the
/// types of the recognition); what is stored and how it is validated is PDFOCRSettings
/// (pdfocrsettings.h). The functions are implemented in pdfocrsettings.cpp.
///
/// Everything read back is UNTRUSTED INPUT (another instance, an older or newer version, a file
/// edited by hand): an implementation returns no value longer than MAXIMUM_VALUE_SIZE and no more
/// names than MAXIMUM_NAMES; PDFOCRSettings validates what it reads.
///
/// Thread: the thread of the owner of the storage (the GUI thread). Never a question, never a wait
/// beyond the one read or write of the storage.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRSettingsStorage
{
public:
    PDFOCRSettingsStorage() = default;
    virtual ~PDFOCRSettingsStorage();

    PDFOCRSettingsStorage(const PDFOCRSettingsStorage&) = delete;
    PDFOCRSettingsStorage& operator=(const PDFOCRSettingsStorage&) = delete;

    /// Characters of a scope and of a name (a profile name is a name)
    static constexpr int MAXIMUM_NAME_LENGTH = 128;

    /// Bytes of one value: a configuration at every bound of PDFOCRConfiguration::validate (10 000
    /// user words and 10 000 patterns of 256 characters) fits
    static constexpr qsizetype MAXIMUM_VALUE_SIZE = qsizetype(16) << 20;

    /// Names of one scope (the profiles)
    static constexpr int MAXIMUM_NAMES = 1000;

    /// A scope or a name is usable: 1 to MAXIMUM_NAME_LENGTH characters, none of them a control
    /// character
    static bool isValidName(const QString& name);

    /// The value; empty optional when it is missing, cannot be read or is longer than
    /// MAXIMUM_VALUE_SIZE
    virtual std::optional<QByteArray> read(const QString& scope, const QString& name) const = 0;

    /// Writes the value (replaces an older one). \returns false, when it was not stored (an
    /// invalid name, a value longer than MAXIMUM_VALUE_SIZE, a new name of a full scope, an error
    /// of the storage)
    virtual bool write(const QString& scope, const QString& name, const QByteArray& value) = 0;

    /// Removes the value. \returns true, when it is not there afterwards
    virtual bool remove(const QString& scope, const QString& name) = 0;

    /// The names of the scope, ascending by their code points, at most MAXIMUM_NAMES
    virtual QStringList list(const QString& scope) const = 0;
};

/// A storage in memory (tests; a caller without the storage of the application)
class PDF4QTLIBCORESHARED_EXPORT PDFOCRMemorySettingsStorage : public PDFOCRSettingsStorage
{
public:
    virtual std::optional<QByteArray> read(const QString& scope, const QString& name) const override;
    virtual bool write(const QString& scope, const QString& name, const QByteArray& value) override;
    virtual bool remove(const QString& scope, const QString& name) override;
    virtual QStringList list(const QString& scope) const override;

    /// Puts a value in as it is, past the checks of write (a test of a damaged or oversized
    /// stored value)
    void setRawValue(const QString& scope, const QString& name, const QByteArray& value);

private:
    std::map<std::pair<QString, QString>, QByteArray> m_values;
};

}   // namespace pdf

#endif // PDFOCRSETTINGSSTORAGE_H
