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

#include "testcertificatestore.h"

#include <QString>

#include <string>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace pdftest
{

TestCertificateStore::~TestCertificateStore()
{
#ifdef Q_OS_WIN
    if (m_store)
    {
        CertCloseStore(static_cast<HCERTSTORE>(m_store), 0);
    }
#endif
}

void* TestCertificateStore::openStore() const
{
#ifdef Q_OS_WIN
    return m_store ? CertDuplicateStore(static_cast<HCERTSTORE>(m_store)) : nullptr;
#else
    return nullptr;
#endif
}

std::shared_ptr<const pdf::PDFPersonalCertificateStore> TestCertificateStore::create(const QByteArray& pkcs12, const QByteArray& password)
{
#ifdef Q_OS_WIN
    if (pkcs12.isEmpty())
    {
        return nullptr;
    }

    const std::wstring passwordText = QString::fromUtf8(password).toStdWString();

    CRYPT_DATA_BLOB blob = { };
    blob.cbData = DWORD(pkcs12.size());
    blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(pkcs12.constData()));

    // PKCS12_NO_PERSIST_KEY: the keys live only in the memory of this process (no key container, the
    // store of the machine is never touched)
    HCERTSTORE store = PFXImportCertStore(&blob, passwordText.c_str(), PKCS12_NO_PERSIST_KEY | PKCS12_ALWAYS_CNG_KSP);
    if (!store)
    {
        return nullptr;
    }

    return std::make_shared<const TestCertificateStore>(store);
#else
    Q_UNUSED(pkcs12);
    Q_UNUSED(password);
    return nullptr;
#endif
}

}   // namespace pdftest
