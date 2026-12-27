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

#include "pdfpkcs12reader.h"
#include "pdfcertificatemanager.h"

#include <QDir>
#include <QFile>
#include <QLibrary>
#include <QMutex>
#include <QMutexLocker>

#include "pdfdbgheap.h"

#if defined(PDF4QT_COMPILER_MINGW) || defined(PDF4QT_COMPILER_GCC)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

#if defined(PDF4QT_COMPILER_MSVC)
#pragma warning(push)
#pragma warning(disable: 4996)
#endif

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/pkcs12.h>
#include <openssl/provider.h>
#include <openssl/x509.h>

#include <array>

namespace pdf
{

template<typename T>
using openssl_ptr = PDFPkcs12Reader::Pointer<T>;

/// Helpers of PDFPkcs12Reader
class PDFPkcs12ReaderHelper
{
public:
    using Status = PDFPkcs12Reader::Status;

    /// A PKCS#12 of a library context with the library context, which must live longer
    struct File
    {
        openssl_ptr<OSSL_LIB_CTX> context = openssl_ptr<OSSL_LIB_CTX>(nullptr, &OSSL_LIB_CTX_free);     ///< null = the default context
        openssl_ptr<PKCS12> pkcs12 = openssl_ptr<PKCS12>(nullptr, &PKCS12_free);
    };

    /// Frees a stack of certificates with the certificates (PKCS12_parse gives them owned)
    static void freeCertificateStack(STACK_OF(X509)* certificates)
    {
        sk_X509_pop_free(certificates, X509_free);
    }

    /// Frees a stack of PKCS#7 objects with the objects
    static void freePkcs7Stack(STACK_OF(PKCS7)* objects)
    {
        sk_PKCS7_pop_free(objects, PKCS7_free);
    }

    /// Frees a stack of safe bags with the bags
    static void freeBagStack(STACK_OF(PKCS12_SAFEBAG)* bags)
    {
        sk_PKCS12_SAFEBAG_pop_free(bags, PKCS12_SAFEBAG_free);
    }

    /// DER of a certificate
    static QByteArray encode(const X509* certificate)
    {
        unsigned char* buffer = nullptr;
        const int size = i2d_X509(certificate, &buffer);
        const QByteArray result = size > 0 ? QByteArray(reinterpret_cast<const char*>(buffer), size) : QByteArray();
        OPENSSL_free(buffer);
        return result;
    }

    /// The PKCS#12 of the data (exactly their length), null for anything else
    /// \param context The library context of its algorithms (null = the default one)
    static PKCS12* decode(const QByteArray& data, OSSL_LIB_CTX* context)
    {
        if (data.isEmpty() || data.size() > PDFCertificateManager::MAXIMUM_CERTIFICATE_FILE_SIZE)
        {
            return nullptr;
        }

        // The decoded object keeps the context of the object, into which it is decoded
        PKCS12* pkcs12 = PKCS12_init_ex(NID_pkcs7_data, context, nullptr);
        const unsigned char* pointer = reinterpret_cast<const unsigned char*>(data.constData());
        if (pkcs12 && !d2i_PKCS12(&pkcs12, &pointer, long(data.size())))
        {
            // A failed decoding has freed the object already (and pkcs12 is null)
            return nullptr;
        }
        return pkcs12;
    }

    /// An iteration count of at most MAXIMUM_PKCS12_ITERATIONS (absent = 1, RFC 7292)
    static bool isIterationCountAcceptable(const ASN1_INTEGER* iterations)
    {
        if (!iterations)
        {
            return true;
        }

        int64_t value = 0;
        return ASN1_INTEGER_get_int64(&value, iterations) == 1 && value >= 1 && value <= PDFCertificateManager::MAXIMUM_PKCS12_ITERATIONS;
    }

    /// A key derivation of PBES2 or PBMAC1: PBKDF2 by its iterations, scrypt by the product of its cost,
    /// block size and parallelization; another one is refused
    static bool isKeyDerivationAcceptable(const X509_ALGOR* algorithm)
    {
        if (!algorithm || !algorithm->parameter)
        {
            return false;
        }

        const int nid = OBJ_obj2nid(algorithm->algorithm);
        if (nid == NID_id_pbkdf2)
        {
            PBKDF2PARAM* parameters = static_cast<PBKDF2PARAM*>(ASN1_TYPE_unpack_sequence(ASN1_ITEM_rptr(PBKDF2PARAM), algorithm->parameter));
            const bool isAcceptable = parameters && isIterationCountAcceptable(parameters->iter);
            PBKDF2PARAM_free(parameters);
            return isAcceptable;
        }

#ifndef OPENSSL_NO_SCRYPT
        if (nid == NID_id_scrypt)
        {
            SCRYPT_PARAMS* parameters = static_cast<SCRYPT_PARAMS*>(ASN1_TYPE_unpack_sequence(ASN1_ITEM_rptr(SCRYPT_PARAMS), algorithm->parameter));
            uint64_t cost = 0;
            uint64_t blockSize = 0;
            uint64_t parallelization = 0;
            bool isAcceptable = parameters &&
                                ASN1_INTEGER_get_uint64(&cost, parameters->costParameter) == 1 &&
                                ASN1_INTEGER_get_uint64(&blockSize, parameters->blockSize) == 1 &&
                                ASN1_INTEGER_get_uint64(&parallelization, parameters->parallelizationParameter) == 1;
            const uint64_t limit = uint64_t(PDFCertificateManager::MAXIMUM_PKCS12_ITERATIONS);
            isAcceptable = isAcceptable && cost > 0 && blockSize > 0 && parallelization > 0 &&
                           cost <= limit && blockSize <= limit / cost && parallelization <= limit / (cost * blockSize);
            SCRYPT_PARAMS_free(parameters);
            return isAcceptable;
        }
#endif

        return false;
    }

    /// A digest of the library context
    static bool isDigestSupported(int nid, OSSL_LIB_CTX* context)
    {
        const openssl_ptr<EVP_MD> digest(EVP_MD_fetch(context, OBJ_nid2sn(nid), nullptr), &EVP_MD_free);
        return digest != nullptr;
    }

    /// A cipher of the library context
    static bool isCipherSupported(const char* name, OSSL_LIB_CTX* context)
    {
        const openssl_ptr<EVP_CIPHER> cipher(EVP_CIPHER_fetch(context, name, nullptr), &EVP_CIPHER_free);
        return cipher != nullptr;
    }

    /// Checks a password based encryption (PBES2, or PBES1 / the PBE of PKCS#12 with PBEPARAM)
    /// \param algorithm The encryption
    /// \param context The library context, which decrypts it
    /// \param[out] isSupported Set to false, when the context has not its algorithms
    /// \returns false, when its iterations are not acceptable
    static bool checkEncryption(const X509_ALGOR* algorithm, OSSL_LIB_CTX* context, bool* isSupported)
    {
        if (!algorithm || !algorithm->parameter)
        {
            return false;
        }

        const int nid = OBJ_obj2nid(algorithm->algorithm);
        if (nid == NID_pbes2)
        {
            PBE2PARAM* parameters = static_cast<PBE2PARAM*>(ASN1_TYPE_unpack_sequence(ASN1_ITEM_rptr(PBE2PARAM), algorithm->parameter));
            const bool isAcceptable = parameters && isKeyDerivationAcceptable(parameters->keyfunc);
            if (isAcceptable)
            {
                std::array<char, 80> name = { };
                OBJ_obj2txt(name.data(), int(name.size()), parameters->encryption->algorithm, 0);
                *isSupported = *isSupported && isCipherSupported(name.data(), context);
            }
            PBE2PARAM_free(parameters);
            return isAcceptable;
        }

        PBEPARAM* parameters = static_cast<PBEPARAM*>(ASN1_TYPE_unpack_sequence(ASN1_ITEM_rptr(PBEPARAM), algorithm->parameter));
        const bool isAcceptable = parameters && isIterationCountAcceptable(parameters->iter);
        PBEPARAM_free(parameters);

        int cipher = -1;
        int digest = -1;
        const bool isKnown = EVP_PBE_find(EVP_PBE_TYPE_OUTER, nid, &cipher, &digest, nullptr) == 1;
        *isSupported = *isSupported && isKnown && (cipher == -1 || isCipherSupported(OBJ_nid2sn(cipher), context)) && (digest == -1 || isDigestSupported(digest, context));
        return isAcceptable;
    }

    /// Checks the shrouded key bags of the bags and of their nested safe contents (depth limited), see
    /// checkEncryption
    static bool checkBags(const STACK_OF(PKCS12_SAFEBAG)* bags, int depth, OSSL_LIB_CTX* context, bool* isSupported)
    {
        constexpr int MAXIMUM_DEPTH = 4;
        if (!bags || depth > MAXIMUM_DEPTH)
        {
            return false;
        }

        for (int i = 0; i < sk_PKCS12_SAFEBAG_num(bags); ++i)
        {
            const PKCS12_SAFEBAG* bag = sk_PKCS12_SAFEBAG_value(bags, i);
            switch (PKCS12_SAFEBAG_get_nid(bag))
            {
                case NID_pkcs8ShroudedKeyBag:
                {
                    const X509_ALGOR* algorithm = nullptr;
                    const X509_SIG* shroudedKey = PKCS12_SAFEBAG_get0_pkcs8(bag);
                    if (!shroudedKey)
                    {
                        return false;
                    }

                    X509_SIG_get0(shroudedKey, &algorithm, nullptr);
                    if (!checkEncryption(algorithm, context, isSupported))
                    {
                        return false;
                    }
                    break;
                }

                case NID_safeContentsBag:
                    if (!checkBags(PKCS12_SAFEBAG_get0_safes(bag), depth + 1, context, isSupported))
                    {
                        return false;
                    }
                    break;

                default:
                    break;
            }
        }

        return true;
    }

    /// Checks the iterations and the algorithms of a PKCS#12 before its password is tried
    /// \returns Opened (nothing is against the opening), InvalidFile or UnsupportedEncryption
    static Status check(const File& file, const QByteArray& password);

    /// The PKCS#12 of the data in the library context, which can open it
    /// \param[out] status The result of check
    static File open(const QByteArray& data, const QByteArray& password, Status* status);

    /// A new library context with the old algorithms, null when they are not available
    static OSSL_LIB_CTX* createOldAlgorithmsContext();

    /// Loads the providers of the library context, the provider "legacy" from the folder
    static bool loadProviders(OSSL_LIB_CTX* context, const QString& directory);

    static QMutex s_mutex;              ///< Guards the folder and the loading of the library
    static QString s_moduleDirectory;   ///< Folder of setModuleDirectory
};

QMutex PDFPkcs12ReaderHelper::s_mutex;
QString PDFPkcs12ReaderHelper::s_moduleDirectory;

PDFPkcs12Reader::Status PDFPkcs12ReaderHelper::check(const File& file, const QByteArray& password)
{
    PKCS12* pkcs12 = file.pkcs12.get();
    OSSL_LIB_CTX* context = file.context.get();
    bool isFileSupported = true;

    // The MAC (RFC 7292, 5.1; PBMAC1 of RFC 9579 by its PBKDF2)
    if (PKCS12_mac_present(pkcs12))
    {
        const ASN1_OCTET_STRING* mac = nullptr;
        const X509_ALGOR* macAlgorithm = nullptr;
        const ASN1_OCTET_STRING* salt = nullptr;
        const ASN1_INTEGER* iterations = nullptr;
        PKCS12_get0_mac(&mac, &macAlgorithm, &salt, &iterations, pkcs12);

#if OPENSSL_VERSION_NUMBER >= 0x30400000L
        if (macAlgorithm && OBJ_obj2nid(macAlgorithm->algorithm) == NID_pbmac1)
        {
            PBKDF2PARAM* parameters = PBMAC1_get1_pbkdf2_param(macAlgorithm);
            const bool isAcceptable = parameters && isIterationCountAcceptable(parameters->iter);
            PBKDF2PARAM_free(parameters);
            if (!isAcceptable)
            {
                return Status::InvalidFile;
            }
        }
        else
#endif
        if (!isIterationCountAcceptable(iterations))
        {
            return Status::InvalidFile;
        }
        else if (macAlgorithm)
        {
            isFileSupported = isDigestSupported(OBJ_obj2nid(macAlgorithm->algorithm), context);
        }
    }

    openssl_ptr<STACK_OF(PKCS7)> authenticatedSafes(PKCS12_unpack_authsafes(pkcs12), &freePkcs7Stack);
    if (!authenticatedSafes)
    {
        return Status::InvalidFile;
    }

    for (int i = 0; i < sk_PKCS7_num(authenticatedSafes.get()); ++i)
    {
        PKCS7* safe = sk_PKCS7_value(authenticatedSafes.get(), i);
        switch (OBJ_obj2nid(safe->type))
        {
            case NID_pkcs7_data:
            {
                openssl_ptr<STACK_OF(PKCS12_SAFEBAG)> bags(PKCS12_unpack_p7data(safe), &freeBagStack);
                if (!checkBags(bags.get(), 0, context, &isFileSupported))
                {
                    return Status::InvalidFile;
                }
                break;
            }

            case NID_pkcs7_encrypted:
            {
                // The encryption of the safe itself, then (decrypted by its checked iterations) the
                // shrouded keys inside it; a wrong password cannot decrypt it - PKCS12_parse then fails
                // by the MAC before it decrypts anything
                bool isSafeSupported = true;
                const X509_ALGOR* algorithm = (safe->d.encrypted && safe->d.encrypted->enc_data) ? safe->d.encrypted->enc_data->algorithm : nullptr;
                if (!checkEncryption(algorithm, context, &isSafeSupported))
                {
                    return Status::InvalidFile;
                }
                if (!isSafeSupported)
                {
                    isFileSupported = false;
                    break;
                }

                STACK_OF(PKCS12_SAFEBAG)* decryptedBags = PKCS12_unpack_p7encdata(safe, password.isEmpty() ? "" : password.constData(), int(password.size()));
                if (!decryptedBags && password.isEmpty())
                {
                    decryptedBags = PKCS12_unpack_p7encdata(safe, nullptr, 0);
                }

                openssl_ptr<STACK_OF(PKCS12_SAFEBAG)> bags(decryptedBags, &freeBagStack);
                if (bags && !checkBags(bags.get(), 0, context, &isFileSupported))
                {
                    return Status::InvalidFile;
                }
                break;
            }

            default:
                // PKCS12_parse reads no other safe
                return Status::InvalidFile;
        }
    }

    return isFileSupported ? Status::Opened : Status::UnsupportedEncryption;
}

PDFPkcs12ReaderHelper::File PDFPkcs12ReaderHelper::open(const QByteArray& data, const QByteArray& password, Status* status)
{
    File file;
    file.pkcs12.reset(decode(data, nullptr));
    *status = file.pkcs12 ? check(file, password) : Status::InvalidFile;
    if (*status == Status::UnsupportedEncryption)
    {
        // An old file: again in a context with the old algorithms
        File oldFile;
        oldFile.context.reset(createOldAlgorithmsContext());
        if (oldFile.context)
        {
            oldFile.pkcs12.reset(decode(data, oldFile.context.get()));
            *status = oldFile.pkcs12 ? check(oldFile, password) : Status::InvalidFile;
            return oldFile;
        }
    }
    return file;
}

OSSL_LIB_CTX* PDFPkcs12ReaderHelper::createOldAlgorithmsContext()
{
    QMutexLocker locker(&s_mutex);

    QStringList directories(s_moduleDirectory);
    if (s_moduleDirectory.isEmpty())
    {
        directories = { QCoreApplication::applicationDirPath() };
#if defined(Q_OS_UNIX)
        // The folder compiled into a shared OpenSSL of the system or of the runtime of Flatpak; an OpenSSL linked
        // statically has the provider in itself and never comes to it
        directories << QString::fromLocal8Bit(OPENSSL_info(OPENSSL_INFO_MODULES_DIR));
#endif
    }

    for (const QString& directory : std::as_const(directories))
    {
        // Without an absolute path the system would look for the library itself
        if (directory.isEmpty() || !QDir::isAbsolutePath(directory))
        {
            continue;
        }

        openssl_ptr<OSSL_LIB_CTX> context(OSSL_LIB_CTX_new(), &OSSL_LIB_CTX_free);
        if (context && loadProviders(context.get(), directory))
        {
            return context.release();
        }
    }
    return nullptr;
}

bool PDFPkcs12ReaderHelper::loadProviders(OSSL_LIB_CTX* context, const QString& directory)
{
    // With this folder OpenSSL reads neither the variable OPENSSL_MODULES nor its compiled-in folder
    if (OSSL_PROVIDER_set_default_search_path(context, QFile::encodeName(QDir::toNativeSeparators(directory)).constData()) != 1)
    {
        return false;
    }

#if defined(Q_OS_WIN)
    // OpenSSL loads a library by a path in the code page of the system, which cannot hold each folder of the
    // program; the library stays loaded until the end of the program
    QLibrary module(QDir(directory).absoluteFilePath(QStringLiteral("legacy.dll")));
    if (OSSL_provider_init_fn* function = QFile::exists(module.fileName()) ? reinterpret_cast<OSSL_provider_init_fn*>(module.resolve("OSSL_provider_init")) : nullptr)
    {
        if (OSSL_PROVIDER_add_builtin(context, "legacy", function) != 1)
        {
            return false;
        }
    }
#endif

    // The providers are unloaded with the context. A provider loaded by hand turns the automatic loading of the
    // default one off.
    return OSSL_PROVIDER_load(context, "default") && OSSL_PROVIDER_load(context, "legacy");
}

PDFPkcs12Reader::Content PDFPkcs12Reader::read(const QByteArray& data, const QByteArray& password)
{
    using Helper = PDFPkcs12ReaderHelper;

    ERR_clear_error();
    Content content;
    const Helper::File file = Helper::open(data, password, &content.status);
    if (!content.isOpened())
    {
        ERR_clear_error();
        return content;
    }

    EVP_PKEY* keyPtr = nullptr;
    X509* certificatePtr = nullptr;
    STACK_OF(X509)* certificatesPtr = nullptr;
    const bool isParsed = PKCS12_parse(file.pkcs12.get(), password.isEmpty() ? nullptr : password.constData(), &keyPtr, &certificatePtr, &certificatesPtr) == 1;

    content.key = Pointer<EVP_PKEY>(keyPtr, &EVP_PKEY_free);
    content.certificate = Pointer<X509>(certificatePtr, &X509_free);
    const openssl_ptr<STACK_OF(X509)> certificates(certificatesPtr, &Helper::freeCertificateStack);

    if (isParsed)
    {
        for (int i = 0; certificates && i < sk_X509_num(certificates.get()); ++i)
        {
            content.chain.emplace_back(Helper::encode(sk_X509_value(certificates.get(), i)));
        }
    }

    if (isParsed && file.context)
    {
        // The key and the certificate move to the default context: their own one ends here, and nothing else may
        // work with the old algorithms. PKCS8_PRIV_KEY_INFO_free clears the private key.
        if (content.key)
        {
            const openssl_ptr<PKCS8_PRIV_KEY_INFO> keyInfo(EVP_PKEY2PKCS8(content.key.get()), &PKCS8_PRIV_KEY_INFO_free);
            content.key.reset(keyInfo ? EVP_PKCS82PKEY(keyInfo.get()) : nullptr);
        }
        if (content.certificate)
        {
            const QByteArray certificateData = Helper::encode(content.certificate.get());
            const unsigned char* pointer = reinterpret_cast<const unsigned char*>(certificateData.constData());
            content.certificate.reset(d2i_X509(nullptr, &pointer, long(certificateData.size())));
        }
    }

    content.status = isParsed ? Status::Opened : Status::WrongPassword;
    ERR_clear_error();
    return content;
}

bool PDFPkcs12Reader::isIterationCountAcceptable(const QByteArray& data, const QByteArray& password)
{
    ERR_clear_error();
    Status status = Status::InvalidFile;
    PDFPkcs12ReaderHelper::open(data, password, &status);
    ERR_clear_error();
    return status != Status::InvalidFile;
}

QString PDFPkcs12Reader::getUnsupportedEncryptionText()
{
    return tr("The certificate file uses an old or unknown encryption, which cannot be read here.");
}

void PDFPkcs12Reader::setModuleDirectory(const QString& directory)
{
    QMutexLocker locker(&PDFPkcs12ReaderHelper::s_mutex);
    PDFPkcs12ReaderHelper::s_moduleDirectory = directory;
}

}   // namespace pdf

#if defined(PDF4QT_COMPILER_MSVC)
#pragma warning(pop)
#endif

#if defined(PDF4QT_COMPILER_MINGW) || defined(PDF4QT_COMPILER_GCC)
#pragma GCC diagnostic pop
#endif
