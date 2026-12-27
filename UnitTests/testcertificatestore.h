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

#ifndef TESTCERTIFICATESTORE_H
#define TESTCERTIFICATESTORE_H

#include "pdfcertificatestore.h"

#include <QByteArray>

#include <memory>

namespace pdftest
{

/// A store of certificates in the memory of the process (PDFPersonalCertificateStore::setStore): a test
/// never reads or changes the store of the machine. It owns the handle of the store, the copies of
/// openStore are duplicates of it.
class TestCertificateStore : public pdf::PDFPersonalCertificateStore
{
public:
    explicit TestCertificateStore(void* store) : m_store(store) { }
    virtual ~TestCertificateStore() override;

    TestCertificateStore(const TestCertificateStore&) = delete;
    TestCertificateStore& operator=(const TestCertificateStore&) = delete;

    virtual void* openStore() const override;

    /// A store made of a PKCS#12 by PFXImportCertStore with PKCS12_NO_PERSIST_KEY: nothing is written
    /// to the store of the machine or to a key container (Windows only; null elsewhere or on a failure)
    /// \param pkcs12 The PKCS#12 data
    /// \param password Its password (UTF-8)
    static std::shared_ptr<const pdf::PDFPersonalCertificateStore> create(const QByteArray& pkcs12, const QByteArray& password);

private:
    void* m_store = nullptr;
};

}   // namespace pdftest

#endif // TESTCERTIFICATESTORE_H
