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

#ifndef PDFCONTENTBINARY_H
#define PDFCONTENTBINARY_H

#include "pdfglobal.h"

#include <QByteArray>
#include <QtEndian>

#include <cstring>

namespace pdf
{

// Internal header of Edit Content: the binary writer / reader of the fragment of the clipboard
// (pdfcontentfragment.cpp) and of the own format of the clipboard of the tool (Pdf4QtLibApp).

/// The writer of a binary form (big-endian). A format derives from it to add its own values; a
/// derived writer has no data of its own.
class PDF4QTLIBCORESHARED_EXPORT PDFContentBinaryWriter
{
public:
    void appendU8(quint8 value) { m_data.append(char(value)); }

    void appendU32(quint32 value)
    {
        char bytes[4];
        qToBigEndian(value, bytes);
        m_data.append(bytes, 4);
    }

    void appendU64(quint64 value)
    {
        char bytes[8];
        qToBigEndian(value, bytes);
        m_data.append(bytes, 8);
    }

    void appendI64(qint64 value) { appendU64(quint64(value)); }

    void appendDouble(double value)
    {
        quint64 bits = 0;
        static_assert(sizeof(bits) == sizeof(value));
        std::memcpy(&bits, &value, sizeof(bits));
        appendU64(bits);
    }

    /// A length (quint32) and the bytes
    void appendBytes(const QByteArray& bytes)
    {
        appendU32(quint32(bytes.size()));
        m_data.append(bytes);
    }

    /// A record: its tag (quint32), its length (quint64) and its bytes
    void appendRecord(quint32 tag, const QByteArray& payload)
    {
        appendU32(tag);
        appendU64(quint64(payload.size()));
        m_data.append(payload);
    }

    const QByteArray& getData() const { return m_data; }

private:
    QByteArray m_data;
};

/// The reader of a binary form: every read checks the bytes left first (hostile input). A format
/// derives from it to add its own values; a derived reader has no data of its own, so readPart
/// fills a derived reader whole.
class PDF4QTLIBCORESHARED_EXPORT PDFContentBinaryReader
{
public:
    explicit PDFContentBinaryReader(const char* data, qsizetype size) : m_data(data), m_size(size) { }

    qsizetype getRemaining() const { return m_size - m_position; }
    bool isAtEnd() const { return m_position == m_size; }

    bool readU8(quint8* value)
    {
        if (getRemaining() < 1)
        {
            return false;
        }
        *value = quint8(m_data[m_position]);
        m_position += 1;
        return true;
    }

    bool readU32(quint32* value)
    {
        if (getRemaining() < 4)
        {
            return false;
        }
        *value = qFromBigEndian<quint32>(m_data + m_position);
        m_position += 4;
        return true;
    }

    bool readU64(quint64* value)
    {
        if (getRemaining() < 8)
        {
            return false;
        }
        *value = qFromBigEndian<quint64>(m_data + m_position);
        m_position += 8;
        return true;
    }

    bool readI64(qint64* value)
    {
        quint64 bits = 0;
        if (!readU64(&bits))
        {
            return false;
        }
        *value = qint64(bits);
        return true;
    }

    bool readDouble(double* value)
    {
        quint64 bits = 0;
        if (!readU64(&bits))
        {
            return false;
        }
        std::memcpy(value, &bits, sizeof(bits));
        return true;
    }

    /// A length and the bytes: the length is checked against the bytes left and \p maximumSize
    /// before the bytes are copied
    bool readBytes(QByteArray* bytes, qsizetype maximumSize)
    {
        quint32 length = 0;
        if (!readU32(&length) || qsizetype(length) > maximumSize || qsizetype(length) > getRemaining())
        {
            return false;
        }
        *bytes = QByteArray(m_data + m_position, qsizetype(length));
        m_position += qsizetype(length);
        return true;
    }

    /// A reader of the next \p length bytes (they are skipped here); false, when they are not there
    bool readPart(quint64 length, PDFContentBinaryReader* part)
    {
        if (length > quint64(getRemaining()))
        {
            return false;
        }
        *part = PDFContentBinaryReader(m_data + m_position, qsizetype(length));
        m_position += qsizetype(length);
        return true;
    }

    /// The rest of the bytes
    QByteArray readRest()
    {
        QByteArray result(m_data + m_position, getRemaining());
        m_position = m_size;
        return result;
    }

    /// The bytes not read yet (getRemaining of them)
    const char* getCurrent() const { return m_data + m_position; }

private:
    const char* m_data = nullptr;
    qsizetype m_size = 0;
    qsizetype m_position = 0;
};

}   // namespace pdf

#endif // PDFCONTENTBINARY_H
