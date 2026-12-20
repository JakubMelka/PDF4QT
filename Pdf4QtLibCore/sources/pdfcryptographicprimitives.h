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

#ifndef PDFCRYPTOGRAPHICPRIMITIVES_H
#define PDFCRYPTOGRAPHICPRIMITIVES_H

#include "pdfglobal.h"

#include <QByteArray>

namespace pdf
{

/// Digests and ciphers of the PDF security handlers, built on the EVP interface of
/// OpenSSL. All functions throw PDFException, when OpenSSL refuses the operation.
class PDF4QTLIBCORESHARED_EXPORT PDFCryptographicPrimitives
{
public:
    PDFCryptographicPrimitives() = delete;

    enum class Algorithm
    {
        MD5,
        SHA1,
        SHA256,
        SHA384,
        SHA512
    };

    static constexpr int AES_BLOCK_BYTES = 16;

    /// Computes the digest of the data
    static QByteArray digest(Algorithm algorithm, const QByteArray& data);

    /// Encrypts or decrypts the data by AES in CBC mode without padding. The key has
    /// 16, 24 or 32 bytes, the initialization vector 16 bytes. The data size must be a
    /// multiple of the block size.
    static QByteArray aesCbc(bool encrypt, const QByteArray& key, const QByteArray& initializationVector, const QByteArray& data);

    /// Encrypts or decrypts the data by AES in ECB mode without padding. The key has
    /// 16, 24 or 32 bytes. The data size must be a multiple of the block size.
    static QByteArray aesEcb(bool encrypt, const QByteArray& key, const QByteArray& data);

    /// Encrypts or decrypts the data by RC4 (the cipher is symmetric). The key has 1 to 256 bytes.
    static QByteArray rc4(const QByteArray& key, const QByteArray& data);
};

}   // namespace pdf

#endif // PDFCRYPTOGRAPHICPRIMITIVES_H
