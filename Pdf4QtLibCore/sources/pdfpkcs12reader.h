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

#ifndef PDFPKCS12READER_H
#define PDFPKCS12READER_H

#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QString>

#include <memory>
#include <vector>

struct evp_pkey_st;
struct x509_st;

namespace pdf
{

/// Reads the certificate files of the user (PKCS#12, .pfx / .p12) - the only place, which opens them by a
/// password.
///
/// Old files (the default of Windows and of OpenSSL 1 for years) are encrypted by RC2 with a key of 40 bits.
/// OpenSSL 3 has this cipher only in its provider "legacy", a library loaded at run time. It is loaded only for a
/// file, which needs it, and into a library context of its own, which lives only during the reading: the default
/// context, by which everything else works (signatures, timestamps, encryption of documents, new certificate
/// files), never gets the old algorithms. The key and the certificates of the result belong to the default
/// context. The library is taken only from the folder of the program, on Linux also from the folder of the
/// OpenSSL of the system (or it is a part of a statically linked OpenSSL); never from the current folder, PATH
/// or a variable of the environment.
///
/// The functions are thread-safe.
class PDF4QTLIBCORESHARED_EXPORT PDFPkcs12Reader
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFPkcs12Reader)

public:
    enum class Status
    {
        Opened,                 ///< The password opened the file
        InvalidFile,            ///< No PKCS#12 of at most PDFCertificateManager::MAXIMUM_CERTIFICATE_FILE_SIZE bytes, or too many iterations
        UnsupportedEncryption,  ///< The file needs an algorithm, which is not available here (no password can help)
        WrongPassword           ///< The password does not open the file (or its content is damaged)
    };

    template<typename T>
    using Pointer = std::unique_ptr<T, void(*)(T*)>;

    /// The content of an opened file; a file may have no key or no certificate of the key
    struct Content
    {
        Status status = Status::InvalidFile;
        Pointer<evp_pkey_st> key = Pointer<evp_pkey_st>(nullptr, nullptr);
        Pointer<x509_st> certificate = Pointer<x509_st>(nullptr, nullptr);  ///< The certificate of the key
        std::vector<QByteArray> chain;                                      ///< DER of the other certificates

        bool isOpened() const { return status == Status::Opened; }
    };

    /// Opens a PKCS#12. The counts of iterations are checked before the password is tried
    /// (PDFCertificateManager::MAXIMUM_PKCS12_ITERATIONS).
    /// \param data The content of the file
    /// \param password The password in UTF-8 (empty = none); the caller clears it
    static Content read(const QByteArray& data, const QByteArray& password);

    /// The check of the iterations of read without the opening: at most
    /// PDFCertificateManager::MAXIMUM_PKCS12_ITERATIONS of the MAC, of the encrypted safes and of the shrouded key
    /// bags (6.3). Data, which are no PKCS#12, or an algorithm, whose iterations cannot be read, give false.
    static bool isIterationCountAcceptable(const QByteArray& data, const QByteArray& password);

    /// Translated text of Status::UnsupportedEncryption
    static QString getUnsupportedEncryptionText();

    /// Sets the only folder, in which the library with the old algorithms is looked for (tests); empty = the
    /// default again
    static void setModuleDirectory(const QString& directory);
};

}   // namespace pdf

#endif // PDFPKCS12READER_H
