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

#include "pdfcryptographicprimitives.h"
#include "pdfexception.h"

#include <openssl/evp.h>

#include <array>
#include <memory>

#include "pdfdbgheap.h"

namespace pdf
{

QByteArray PDFCryptographicPrimitives::digest(Algorithm algorithm, const QByteArray& data)
{
    const EVP_MD* method = nullptr;
    switch (algorithm)
    {
        case Algorithm::MD5:
            method = EVP_md5();
            break;
        case Algorithm::SHA1:
            method = EVP_sha1();
            break;
        case Algorithm::SHA256:
            method = EVP_sha256();
            break;
        case Algorithm::SHA384:
            method = EVP_sha384();
            break;
        case Algorithm::SHA512:
            method = EVP_sha512();
            break;
    }

    QByteArray result(EVP_MAX_MD_SIZE, char(0));
    unsigned int size = 0;
    if (!method || EVP_Digest(data.constData(), static_cast<size_t>(data.size()), reinterpret_cast<unsigned char*>(result.data()), &size, method, nullptr) != 1)
    {
        throw PDFException(PDFTranslationContext::tr("Digest computation failed."));
    }

    result.resize(static_cast<int>(size));
    return result;
}

QByteArray PDFCryptographicPrimitives::aesCbc(bool encrypt, const QByteArray& key, const QByteArray& initializationVector, const QByteArray& data)
{
    const EVP_CIPHER* cipher = nullptr;
    switch (key.size())
    {
        case 16:
            cipher = EVP_aes_128_cbc();
            break;
        case 24:
            cipher = EVP_aes_192_cbc();
            break;
        case 32:
            cipher = EVP_aes_256_cbc();
            break;
        default:
            break;
    }

    if (!cipher || initializationVector.size() != AES_BLOCK_BYTES || data.size() % AES_BLOCK_BYTES != 0)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid parameters of the AES cipher."));
    }

    if (data.isEmpty())
    {
        return QByteArray();
    }

    std::unique_ptr<EVP_CIPHER_CTX, void(*)(EVP_CIPHER_CTX*)> context(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    QByteArray result(data.size(), char(0));
    int size = 0;
    int finalSize = 0;

    if (!context ||
        EVP_CipherInit_ex(context.get(), cipher, nullptr, reinterpret_cast<const unsigned char*>(key.constData()), reinterpret_cast<const unsigned char*>(initializationVector.constData()), encrypt ? 1 : 0) != 1 ||
        EVP_CIPHER_CTX_set_padding(context.get(), 0) != 1 ||
        EVP_CipherUpdate(context.get(), reinterpret_cast<unsigned char*>(result.data()), &size, reinterpret_cast<const unsigned char*>(data.constData()), int(data.size())) != 1 ||
        EVP_CipherFinal_ex(context.get(), reinterpret_cast<unsigned char*>(result.data()) + size, &finalSize) != 1)
    {
        throw PDFException(PDFTranslationContext::tr("AES cipher failed."));
    }

    result.resize(size + finalSize);
    return result;
}

QByteArray PDFCryptographicPrimitives::aesEcb(bool encrypt, const QByteArray& key, const QByteArray& data)
{
    const EVP_CIPHER* cipher = nullptr;
    switch (key.size())
    {
        case 16:
            cipher = EVP_aes_128_ecb();
            break;
        case 24:
            cipher = EVP_aes_192_ecb();
            break;
        case 32:
            cipher = EVP_aes_256_ecb();
            break;
        default:
            break;
    }

    if (!cipher || data.size() % AES_BLOCK_BYTES != 0)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid parameters of the AES cipher."));
    }

    if (data.isEmpty())
    {
        return QByteArray();
    }

    std::unique_ptr<EVP_CIPHER_CTX, void(*)(EVP_CIPHER_CTX*)> context(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    QByteArray result(data.size(), char(0));
    int size = 0;
    int finalSize = 0;

    if (!context ||
        EVP_CipherInit_ex(context.get(), cipher, nullptr, reinterpret_cast<const unsigned char*>(key.constData()), nullptr, encrypt ? 1 : 0) != 1 ||
        EVP_CIPHER_CTX_set_padding(context.get(), 0) != 1 ||
        EVP_CipherUpdate(context.get(), reinterpret_cast<unsigned char*>(result.data()), &size, reinterpret_cast<const unsigned char*>(data.constData()), int(data.size())) != 1 ||
        EVP_CipherFinal_ex(context.get(), reinterpret_cast<unsigned char*>(result.data()) + size, &finalSize) != 1)
    {
        throw PDFException(PDFTranslationContext::tr("AES cipher failed."));
    }

    result.resize(size + finalSize);
    return result;
}

QByteArray PDFCryptographicPrimitives::rc4(const QByteArray& key, const QByteArray& data)
{
    // RC4 is implemented here, because OpenSSL 3 provides it only in the legacy provider,
    // which is a separate module and which is not available in static builds.
    if (key.isEmpty() || key.size() > 256)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid key of the RC4 cipher."));
    }

    std::array<uint8_t, 256> state = { };
    for (size_t i = 0; i < state.size(); ++i)
    {
        state[i] = static_cast<uint8_t>(i);
    }

    const size_t keySize = static_cast<size_t>(key.size());
    uint8_t j = 0;
    for (size_t i = 0; i < state.size(); ++i)
    {
        j = static_cast<uint8_t>(j + state[i] + static_cast<uint8_t>(key[static_cast<qsizetype>(i % keySize)]));
        std::swap(state[i], state[j]);
    }

    QByteArray result(data.size(), char(0));
    uint8_t x = 0;
    uint8_t y = 0;
    for (qsizetype i = 0; i < data.size(); ++i)
    {
        x = static_cast<uint8_t>(x + 1);
        y = static_cast<uint8_t>(y + state[x]);
        std::swap(state[x], state[y]);
        const uint8_t keyStreamByte = state[static_cast<uint8_t>(state[x] + state[y])];
        result[i] = static_cast<char>(static_cast<uint8_t>(data[i]) ^ keyStreamByte);
    }

    return result;
}

}   // namespace pdf
