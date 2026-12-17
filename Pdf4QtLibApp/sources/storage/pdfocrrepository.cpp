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

#include "pdfocrrepository.h"
#include "pdfdatabasestatement.h"
#include "pdfrepositoryhelper.h"

namespace pdf
{

PDFOcrRepository::PDFOcrRepository(PDFDatabase* database) :
    m_database(database)
{

}

PDFDatabaseConnection* PDFOcrRepository::getConnection() const
{
    return m_database ? m_database->getConnection() : nullptr;
}

std::optional<QByteArray> PDFOcrRepository::read(const QString& scope, const QString& name) const
{
    m_lastError = PDFDatabaseError();
    PDFDatabaseConnection* connection = getConnection();
    if (!connection || !isValidName(scope) || !isValidName(name))
    {
        return std::nullopt;
    }

    // An oversized value, or a value that is no blob, is not copied out of the database at all
    PDFDatabaseStatement statement(connection, "SELECT CASE WHEN typeof(value) = 'blob' AND length(value) <= ?3 THEN value END FROM ocr_value WHERE scope = ?1 AND name = ?2");
    statement.bindText(1, scope);
    statement.bindText(2, name);
    statement.bindInt64(3, qint64(MAXIMUM_VALUE_SIZE));

    std::optional<QByteArray> value;
    if (statement.next())
    {
        if (!statement.isNull(0))
        {
            value = statement.getBlob(0);
        }
        statement.reset();
    }
    else
    {
        m_lastError = statement.getError();
    }
    return value;
}

bool PDFOcrRepository::write(const QString& scope, const QString& name, const QByteArray& value)
{
    m_lastError = PDFDatabaseError();
    PDFDatabaseConnection* connection = getConnection();
    if (!connection || !isValidName(scope) || !isValidName(name) || value.size() > MAXIMUM_VALUE_SIZE)
    {
        return false;
    }

    PDFDatabaseTransaction transaction(connection);
    if (!transaction.isActive())
    {
        m_lastError = transaction.getError();
        return false;
    }

    // A new name of a full scope is refused (the count and the write are one transaction, so two
    // instances cannot both add the last name)
    {
        PDFDatabaseStatement statement(connection, "SELECT (SELECT COUNT(*) FROM ocr_value WHERE scope = ?1), EXISTS(SELECT 1 FROM ocr_value WHERE scope = ?1 AND name = ?2)");
        statement.bindText(1, scope);
        statement.bindText(2, name);
        if (!statement.next())
        {
            m_lastError = statement.getError();
            return false;
        }

        const qint64 count = statement.getInt64(0);
        const bool exists = statement.getBool(1);
        statement.reset();
        if (!exists && count >= MAXIMUM_NAMES)
        {
            return false;
        }
    }

    PDFDatabaseStatement statement(connection, "INSERT INTO ocr_value(scope, name, value) VALUES (?1, ?2, ?3) "
                                               "ON CONFLICT(scope, name) DO UPDATE SET value = excluded.value");
    statement.bindText(1, scope);
    statement.bindText(2, name);
    statement.bindBlob(3, value);
    if (!statement.execute())
    {
        m_lastError = statement.getError();
        return false;
    }

    if (!transaction.commit())
    {
        m_lastError = transaction.getError();
        return false;
    }
    return true;
}

bool PDFOcrRepository::remove(const QString& scope, const QString& name)
{
    m_lastError = PDFDatabaseError();
    PDFDatabaseConnection* connection = getConnection();
    if (!connection)
    {
        return false;
    }

    if (!isValidName(scope) || !isValidName(name))
    {
        // No such value can be listed or read: it is not there
        return true;
    }

    PDFDatabaseStatement statement(connection, "DELETE FROM ocr_value WHERE scope = ?1 AND name = ?2");
    statement.bindText(1, scope);
    statement.bindText(2, name);
    if (!statement.execute())
    {
        m_lastError = statement.getError();
        return false;
    }
    return true;
}

QStringList PDFOcrRepository::list(const QString& scope) const
{
    m_lastError = PDFDatabaseError();
    QStringList names;
    PDFDatabaseConnection* connection = getConnection();
    if (!connection || !isValidName(scope))
    {
        return names;
    }

    // Bounded by the query: at most MAXIMUM_NAMES rows are stepped over, each name is read only
    // up to its allowed length. A row with an unusable name (written by hand) is not listed.
    PDFDatabaseStatement statement(connection, "SELECT name FROM ocr_value WHERE scope = ?1 AND typeof(name) = 'text' AND length(name) <= ?2 ORDER BY name LIMIT ?3");
    statement.bindText(1, scope);
    statement.bindInt64(2, MAXIMUM_NAME_LENGTH);
    statement.bindInt64(3, MAXIMUM_NAMES);
    while (statement.next())
    {
        const QString name = PDFRepositoryHelper::readText(statement, 0, MAXIMUM_NAME_LENGTH);
        if (isValidName(name))
        {
            names << name;
        }
    }
    return names;
}

}   // namespace pdf
