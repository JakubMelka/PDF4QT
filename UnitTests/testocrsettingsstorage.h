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

#ifndef TESTOCRSETTINGSSTORAGE_H
#define TESTOCRSETTINGSSTORAGE_H

#include "pdfocrsettingsstorage.h"

#include <map>
#include <optional>
#include <utility>

namespace pdftest
{

/// The storage of the settings of the recognition in memory
class TestOcrSettingsStorage : public pdf::PDFOCRSettingsStorage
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

inline std::optional<QByteArray> TestOcrSettingsStorage::read(const QString& scope, const QString& name) const
{
    auto it = m_values.find(std::make_pair(scope, name));
    if (it == m_values.end() || it->second.size() > MAXIMUM_VALUE_SIZE)
    {
        return std::nullopt;
    }
    return it->second;
}

inline bool TestOcrSettingsStorage::write(const QString& scope, const QString& name, const QByteArray& value)
{
    if (!isValidName(scope) || !isValidName(name) || value.size() > MAXIMUM_VALUE_SIZE)
    {
        return false;
    }

    const auto key = std::make_pair(scope, name);
    if (m_values.count(key) == 0 && list(scope).size() >= MAXIMUM_NAMES)
    {
        return false;
    }

    m_values[key] = value;
    return true;
}

inline bool TestOcrSettingsStorage::remove(const QString& scope, const QString& name)
{
    m_values.erase(std::make_pair(scope, name));
    return true;
}

inline QStringList TestOcrSettingsStorage::list(const QString& scope) const
{
    // The map is ordered by the scope and the name: the names of a scope are one ascending range
    QStringList names;
    for (auto it = m_values.lower_bound(std::make_pair(scope, QString())); it != m_values.end() && it->first.first == scope && names.size() < MAXIMUM_NAMES; ++it)
    {
        names << it->first.second;
    }
    return names;
}

inline void TestOcrSettingsStorage::setRawValue(const QString& scope, const QString& name, const QByteArray& value)
{
    m_values[std::make_pair(scope, name)] = value;
}

}   // namespace pdftest

#endif // TESTOCRSETTINGSSTORAGE_H
