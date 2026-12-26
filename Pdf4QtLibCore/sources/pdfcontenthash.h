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

#ifndef PDFCONTENTHASH_H
#define PDFCONTENTHASH_H

#include "pdfobject.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QCryptographicHash>

namespace pdf
{

/// Internal header of Edit Content: the parts of the hashes of PDF objects, which the fingerprints
/// share - the source of a container (pdfcontenttreebuilder.cpp), the structure
/// (pdfcontentstructure.cpp) and the revision of a page (pdfcontentjson.cpp). The bytes they add
/// must never change: the fingerprints stored by list / apply are compared with new ones.
///
/// Static functions only, no state: safe in any thread (each caller has its own hash).
class PDFContentHash
{
public:
    PDFContentHash() = delete;

    /// The bytes of the number in a fixed order, whatever the machine
    static void hashInteger(QCryptographicHash& hash, qint64 value)
    {
        char bytes[8];
        quint64 unsignedValue = quint64(value);
        for (char& byte : bytes)
        {
            byte = char(unsignedValue & 0xFF);
            unsignedValue >>= 8;
        }
        hash.addData(QByteArrayView(bytes, sizeof(bytes)));
    }

    /// The length first: two texts in a row never give the bytes of two other texts
    static void hashBytes(QCryptographicHash& hash, const QByteArray& bytes)
    {
        hashInteger(hash, bytes.size());
        hash.addData(QByteArrayView(bytes));
    }

    static void hashReference(QCryptographicHash& hash, PDFObjectReference reference)
    {
        hash.addData(QByteArrayView("R"));
        hashInteger(hash, reference.objectNumber);
        hashInteger(hash, reference.generation);
    }

    /// A value, which holds no other value: a marker of its type and its bytes (null N, a boolean
    /// T or F, an integer I, a real number D with its 17 significant digits, a string S, a name /).
    /// \returns false, when the value is an array, a dictionary, a stream or a reference: nothing
    ///          is hashed then (the walks of the callers differ in them)
    static bool hashSimpleValue(QCryptographicHash& hash, const PDFObject& object)
    {
        switch (object.getType())
        {
            case PDFObject::Type::Null:
                hash.addData(QByteArrayView("N"));
                return true;

            case PDFObject::Type::Bool:
                hash.addData(QByteArrayView(object.getBool() ? "T" : "F"));
                return true;

            case PDFObject::Type::Int:
                hash.addData(QByteArrayView("I"));
                hashInteger(hash, object.getInteger());
                return true;

            case PDFObject::Type::Real:
                hash.addData(QByteArrayView("D"));
                hashBytes(hash, QByteArray::number(object.getReal(), 'g', 17));
                return true;

            case PDFObject::Type::String:
                hash.addData(QByteArrayView("S"));
                hashBytes(hash, object.getString());
                return true;

            case PDFObject::Type::Name:
                hash.addData(QByteArrayView("/"));
                hashBytes(hash, object.getString());
                return true;

            default:
                return false;
        }
    }
};

}   // namespace pdf

#endif // PDFCONTENTHASH_H
