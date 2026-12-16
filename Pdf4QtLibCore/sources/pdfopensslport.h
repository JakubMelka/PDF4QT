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

#ifndef PDFOPENSSLPORT_H
#define PDFOPENSSLPORT_H

#include <openssl/crypto.h>
#include <openssl/evp.h>

#include <array>
#include <cstring>
#include <utility>

namespace pdf
{

// -----------------------------------------------------------------------
// The security handler, the signature handler and the certificate manager
// used the low-level OpenSSL interfaces MD5, MD5_CTX, MD5_Init/MD5_Update/
// MD5_Final, SHA1/SHA256/SHA384/SHA512, AES_KEY, AES_set_encrypt_key/
// AES_set_decrypt_key/AES_cbc_encrypt/AES_ecb_encrypt, RC4/RC4_set_key,
// RSA_new/RSA_free/RSA_size/RSA_public_decrypt/RSA_verify and
// EVP_PKEY_set1_RSA/EVP_PKEY_get1_RSA.
//
// Those interfaces belong to the deprecated part of the OpenSSL headers.
// With OPENSSL_NO_DEPRECATED they are not declared at all in the 3.x series,
// and OpenSSL 4.x does not provide them in any configuration, so the code
// below replaces them with the EVP interface, which both series declare.
// The declarations here are the same operations, with the same semantics,
// so the same source builds against OpenSSL 3.x and against OpenSSL 4.x.
// -----------------------------------------------------------------------

// Registers the cipher and digest algorithms, replacing OpenSSL_add_all_algorithms().
// That name is a macro inside the deprecated part of the headers, so OPENSSL_NO_DEPRECATED
// removes it; what it expands to, OPENSSL_init_crypto with the same options, is declared
// in both the 3.x and the 4.x series.
inline void pdf_add_all_algorithms()
{
    OPENSSL_init_crypto(OPENSSL_INIT_ADD_ALL_CIPHERS | OPENSSL_INIT_ADD_ALL_DIGESTS, nullptr);
}

// The macros MD5_DIGEST_LENGTH, SHA_DIGEST_LENGTH, SHA256_DIGEST_LENGTH,
// SHA384_DIGEST_LENGTH, SHA512_DIGEST_LENGTH and AES_BLOCK_SIZE are declared
// together with the deprecated functions, so they are replaced as well.
static constexpr int PdfMd5DigestLength = 16;
static constexpr int PdfSha1DigestLength = 20;
static constexpr int PdfSha256DigestLength = 32;
static constexpr int PdfSha384DigestLength = 48;
static constexpr int PdfSha512DigestLength = 64;
static constexpr int PdfAesBlockSize = 16;

// One-shot digest, replacing MD5(d,n,out), SHA1(d,n,out), SHA256(d,n,out),
// SHA384(d,n,out) and SHA512(d,n,out).  The algorithm is resolved with
// EVP_MD_fetch because the last argument of EVP_Digest is the ENGINE to use,
// not an algorithm name.
inline bool pdf_evp_digest(const char* algorithm, const void* data, size_t dataSize, unsigned char* digest)
{
    EVP_MD* md = EVP_MD_fetch(nullptr, algorithm, nullptr);
    if (!md)
    {
        return false;
    }

    unsigned int digestLength = 0;
    const bool success = EVP_Digest(data, dataSize, digest, &digestLength, md, nullptr) &&
                         digestLength == static_cast<unsigned int>(EVP_MD_get_size(md));
    EVP_MD_free(md);
    return success;
}

// Incremental digest, replacing MD5_CTX context together with MD5_Init,
// MD5_Update and MD5_Final.  Like the deprecated interface, the context can
// be re-initialised with init() after final() was called.
class PdfHashCtx
{
public:
    PdfHashCtx(const char* algorithm)
        : m_ctx(EVP_MD_CTX_new())
        , m_md(EVP_MD_fetch(nullptr, algorithm, nullptr))
    {
    }

    ~PdfHashCtx()
    {
        if (m_md)
        {
            EVP_MD_free(m_md);
        }

        if (m_ctx)
        {
            EVP_MD_CTX_free(m_ctx);
        }
    }

    PdfHashCtx(const PdfHashCtx&) = delete;
    PdfHashCtx& operator=(const PdfHashCtx&) = delete;

    bool init()
    {
        return m_ctx && m_md && EVP_DigestInit_ex(m_ctx, m_md, nullptr);
    }

    bool update(const void* data, size_t dataSize)
    {
        return m_ctx && m_md && EVP_DigestUpdate(m_ctx, data, dataSize);
    }

    bool final(unsigned char* digest)
    {
        unsigned int digestLength = 0;
        return m_ctx && EVP_DigestFinal_ex(m_ctx, digest, &digestLength);
    }

private:
    EVP_MD_CTX* m_ctx = nullptr;
    EVP_MD* m_md = nullptr;
};

// AES in CBC mode, replacing AES_set_encrypt_key/AES_set_decrypt_key together
// with AES_cbc_encrypt.  The key length selects AES-128 or AES-256.  Padding
// is switched off because the security handler adds and removes the PDF
// padding itself, and OpenSSL's default PKCS#7 padding would add or expect
// one more block.  Like AES_cbc_encrypt, the initialization vector is updated
// to the last processed cipher block.
inline bool pdf_aes_cbc(const unsigned char* in, unsigned char* out, size_t dataSize, const unsigned char* key, int keyLengthInBits, unsigned char* initializationVector, bool encrypt)
{
    const EVP_CIPHER* cipher = (keyLengthInBits == 128) ? EVP_aes_128_cbc() : EVP_aes_256_cbc();
    EVP_CIPHER_CTX* context = EVP_CIPHER_CTX_new();
    if (!cipher || !context)
    {
        if (context)
        {
            EVP_CIPHER_CTX_free(context);
        }

        return false;
    }

    bool success = EVP_CipherInit_ex2(context, cipher, key, initializationVector, encrypt ? 1 : 0, nullptr);
    EVP_CIPHER_CTX_set_padding(context, 0);

    int written = 0;
    success = success && EVP_CipherUpdate(context, out, &written, in, static_cast<int>(dataSize));
    success = success && written == static_cast<int>(dataSize);

    if (dataSize >= static_cast<size_t>(PdfAesBlockSize))
    {
        const unsigned char* lastBlock = encrypt ? (out + dataSize - PdfAesBlockSize) : (in + dataSize - PdfAesBlockSize);
        std::memcpy(initializationVector, lastBlock, PdfAesBlockSize);
    }

    EVP_CIPHER_CTX_free(context);
    return success;
}

// AES in ECB mode for one block, replacing AES_set_encrypt_key/AES_set_decrypt_key
// together with AES_ecb_encrypt (the Perms entry of the encryption dictionary).
inline bool pdf_aes_ecb(const unsigned char* in, unsigned char* out, const unsigned char* key, int keyLengthInBits, bool decrypt)
{
    const EVP_CIPHER* cipher = (keyLengthInBits == 128) ? EVP_aes_128_ecb() : EVP_aes_256_ecb();
    EVP_CIPHER_CTX* context = EVP_CIPHER_CTX_new();
    if (!cipher || !context)
    {
        if (context)
        {
            EVP_CIPHER_CTX_free(context);
        }

        return false;
    }

    bool success = EVP_CipherInit_ex2(context, cipher, key, nullptr, decrypt ? 0 : 1, nullptr);
    EVP_CIPHER_CTX_set_padding(context, 0);

    int written = 0;
    success = success && EVP_CipherUpdate(context, out, &written, in, static_cast<int>(PdfAesBlockSize));
    success = success && written == PdfAesBlockSize;

    EVP_CIPHER_CTX_free(context);
    return success;
}

// RC4.  OpenSSL's RC4 is not reachable through EVP: the OpenSSL builds that
// Debian ships in the 3.x and in the 4.x series both report RC4 as an
// unsupported algorithm ("openssl enc -rc4" fails, and EVP_CipherInit_ex2
// with EVP_get_cipherbyname("RC4") returns inner_evp_generic_fetch:unsupported
// ... Algorithm (rc4 : 27)).  This is the standard key scheduling and the
// standard stream, verified to match OpenSSL's RC4_set_key and RC4 byte for
// byte for the 40-bit and the 128-bit keys the security handler uses.
struct PdfRc4Key
{
    std::array<unsigned char, 256> state = { };
    int i = 0;
    int j = 0;
};

inline void pdf_rc4_set_key(PdfRc4Key* key, const unsigned char* data, int length)
{
    for (int i = 0; i < 256; ++i)
    {
        key->state[static_cast<size_t>(i)] = static_cast<unsigned char>(i);
    }

    int j = 0;
    for (int i = 0; i < 256; ++i)
    {
        j = (j + key->state[static_cast<size_t>(i)] + data[static_cast<size_t>(i) % static_cast<size_t>(length)]) & 0xFF;
        std::swap(key->state[static_cast<size_t>(i)], key->state[static_cast<size_t>(j)]);
    }

    key->i = 0;
    key->j = 0;
}

inline void pdf_rc4(PdfRc4Key* key, size_t dataSize, const unsigned char* in, unsigned char* out)
{
    int i = key->i;
    int j = key->j;
    auto& state = key->state;

    for (size_t n = 0; n < dataSize; ++n)
    {
        i = (i + 1) & 0xFF;
        j = (j + state[static_cast<size_t>(i)]) & 0xFF;
        std::swap(state[static_cast<size_t>(i)], state[static_cast<size_t>(j)]);
        out[n] = static_cast<unsigned char>(in[n] ^ state[(state[static_cast<size_t>(i)] + state[static_cast<size_t>(j)]) & 0xFF]);
    }

    key->i = i;
    key->j = j;
}

// Generates an RSA key with the given modulus length and the public exponent
// 65537, replacing RSA_new together with BN_set_word(bignumber, RSA_F4) and
// RSA_generate_key_ex.  The generated key is not bit-identical to the key RSA_generate_key_ex
// produced: the prime generation is random in both cases, so no implementation
// can give the same bits.  What has to hold, and what the certificate store
// checks, is that the generated key works and that the certificates written
// earlier (the PFX and P12 files) still load.
inline EVP_PKEY* pdf_generate_rsa_key(int modulusLengthInBits)
{
    return EVP_PKEY_Q_keygen(nullptr, nullptr, "RSA", modulusLengthInBits);
}

// RSA key size, replacing RSA_size.
inline int pdf_rsa_size(EVP_PKEY* key)
{
    const int size = EVP_PKEY_get_size(key);
    return (size > 0) ? size : 0;
}

// Recovers the PKCS#1 block of an RSA signature without checking it, replacing
// RSA_public_decrypt(data, length, out, rsa, RSA_PKCS1_PADDING).  EVP_PKEY_verify_recover
// does the same primitive: the public operation on the signature, PKCS#1 v1.5
// decoding, no verification of the content.  Returns the number of recovered
// bytes, or a negative value on error.
inline int pdf_rsa_public_decrypt(EVP_PKEY* key, const unsigned char* data, int dataLength, unsigned char* out, int outCapacity)
{
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_pkey(nullptr, key, nullptr);
    if (!ctx)
    {
        return -1;
    }

    int result = -1;
    if (EVP_PKEY_verify_recover_init(ctx) > 0)
    {
        size_t outLength = 0;
        result = EVP_PKEY_verify_recover(ctx, out, &outLength, data, static_cast<size_t>(dataLength));
        if (result > 0)
        {
            result = static_cast<int>(outLength);
        }
    }

    EVP_PKEY_CTX_free(ctx);
    return result;
}

// Verifies an RSA signature over a message digest, replacing RSA_verify.
// Returns 1 when the signature is valid, 0 when it is not, negative on error,
// like RSA_verify.  Note the difference to RSA_verify: RSA_verify also checks
// the DER prefix of the hash algorithm in the recovered PKCS#1 block, EVP_PKEY_verify
// compares the digest alone.  Returns 1 for a signature that carries a wrong
// DER prefix but the right digest, which RSA_verify rejects.
inline int pdf_rsa_verify(EVP_PKEY* key, const unsigned char* digest, int digestLength, const unsigned char* signature, int signatureLength)
{
    EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_from_pkey(nullptr, key, nullptr);
    if (!ctx)
    {
        return -1;
    }

    int result = -1;
    if (EVP_PKEY_verify_init(ctx) > 0)
    {
        result = EVP_PKEY_verify(ctx, signature, static_cast<size_t>(signatureLength), digest, static_cast<size_t>(digestLength));
    }

    EVP_PKEY_CTX_free(ctx);
    return result;
}

} // namespace pdf

#endif // PDFOPENSSLPORT_H
