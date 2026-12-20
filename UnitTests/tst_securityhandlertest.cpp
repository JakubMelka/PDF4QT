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

#include <QtTest>

#include "pdfcryptographicprimitives.h"
#include "pdfexception.h"

using namespace pdf;

/// Known answer tests of the digests and ciphers of the security handlers (issue #437):
/// the EVP based implementation must produce the same bytes as the deprecated functions
/// of OpenSSL (MD5(), SHA*(), AES_*, RC4_*) did.
class SecurityHandlerTest : public QObject
{
    Q_OBJECT

private slots:
    void digest_data();
    void digest();
    void aesCbc_data();
    void aesCbc();
    void aesEcb_data();
    void aesEcb();
    void rc4_data();
    void rc4();
    void aesRoundTrip();
    void invalidParameters();
};

static QByteArray fromHex(const char* hex)
{
    return QByteArray::fromHex(QByteArray(hex));
}

void SecurityHandlerTest::digest_data()
{
    using Algorithm = PDFCryptographicPrimitives::Algorithm;

    QTest::addColumn<int>("algorithm");
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QByteArray>("expected");

    // RFC 1321, FIPS 180-4
    QTest::newRow("MD5 empty") << int(Algorithm::MD5) << QByteArray() << fromHex("d41d8cd98f00b204e9800998ecf8427e");
    QTest::newRow("MD5 abc") << int(Algorithm::MD5) << QByteArray("abc") << fromHex("900150983cd24fb0d6963f7d28e17f72");
    QTest::newRow("SHA1 abc") << int(Algorithm::SHA1) << QByteArray("abc") << fromHex("a9993e364706816aba3e25717850c26c9cd0d89d");
    QTest::newRow("SHA256 abc") << int(Algorithm::SHA256) << QByteArray("abc") << fromHex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    QTest::newRow("SHA384 abc") << int(Algorithm::SHA384) << QByteArray("abc") << fromHex("cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7");
    QTest::newRow("SHA512 abc") << int(Algorithm::SHA512) << QByteArray("abc") << fromHex("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
}

void SecurityHandlerTest::digest()
{
    QFETCH(int, algorithm);
    QFETCH(QByteArray, input);
    QFETCH(QByteArray, expected);

    QCOMPARE(PDFCryptographicPrimitives::digest(static_cast<PDFCryptographicPrimitives::Algorithm>(algorithm), input).toHex(), expected.toHex());
}

void SecurityHandlerTest::aesCbc_data()
{
    QTest::addColumn<QByteArray>("key");
    QTest::addColumn<QByteArray>("iv");
    QTest::addColumn<QByteArray>("plain");
    QTest::addColumn<QByteArray>("cipher");

    // NIST SP 800-38A, F.2.1 and F.2.5 (two blocks)
    const QByteArray iv = fromHex("000102030405060708090a0b0c0d0e0f");
    const QByteArray plain = fromHex("6bc1bee22e409f96e93d7e117393172a" "ae2d8a571e03ac9c9eb76fac45af8e51");

    QTest::newRow("AES-128") << fromHex("2b7e151628aed2a6abf7158809cf4f3c") << iv << plain
                             << fromHex("7649abac8119b246cee98e9b12e9197d" "5086cb9b507219ee95db113a917678b2");
    QTest::newRow("AES-256") << fromHex("603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4") << iv << plain
                             << fromHex("f58c4c04d6e5f1ba779eabfb5f7bfbd6" "9cfc4e967edb808d679f777bc6702c7d");
}

void SecurityHandlerTest::aesCbc()
{
    QFETCH(QByteArray, key);
    QFETCH(QByteArray, iv);
    QFETCH(QByteArray, plain);
    QFETCH(QByteArray, cipher);

    QCOMPARE(PDFCryptographicPrimitives::aesCbc(true, key, iv, plain).toHex(), cipher.toHex());
    QCOMPARE(PDFCryptographicPrimitives::aesCbc(false, key, iv, cipher).toHex(), plain.toHex());
}

void SecurityHandlerTest::aesEcb_data()
{
    QTest::addColumn<QByteArray>("key");
    QTest::addColumn<QByteArray>("plain");
    QTest::addColumn<QByteArray>("cipher");

    // FIPS 197, C.1 and C.3
    const QByteArray plain = fromHex("00112233445566778899aabbccddeeff");
    QTest::newRow("AES-128") << fromHex("000102030405060708090a0b0c0d0e0f") << plain << fromHex("69c4e0d86a7b0430d8cdb78070b4c55a");
    QTest::newRow("AES-256") << fromHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f") << plain << fromHex("8ea2b7ca516745bfeafc49904b496089");
}

void SecurityHandlerTest::aesEcb()
{
    QFETCH(QByteArray, key);
    QFETCH(QByteArray, plain);
    QFETCH(QByteArray, cipher);

    QCOMPARE(PDFCryptographicPrimitives::aesEcb(true, key, plain).toHex(), cipher.toHex());
    QCOMPARE(PDFCryptographicPrimitives::aesEcb(false, key, cipher).toHex(), plain.toHex());
}

void SecurityHandlerTest::rc4_data()
{
    QTest::addColumn<QByteArray>("key");
    QTest::addColumn<QByteArray>("plain");
    QTest::addColumn<QByteArray>("cipher");

    // Classic test vector
    QTest::newRow("Key/Plaintext") << QByteArray("Key") << QByteArray("Plaintext") << fromHex("bbf316e8d940af0ad3");

    // RFC 6229, the first bytes of the key stream (offset 0) for 40 bit and 128 bit keys
    QTest::newRow("RFC 6229 40 bit") << fromHex("0102030405") << QByteArray(16, char(0)) << fromHex("b2396305f03dc027ccc3524a0a1118a8");
    QTest::newRow("RFC 6229 128 bit") << fromHex("0102030405060708090a0b0c0d0e0f10") << QByteArray(16, char(0)) << fromHex("9ac7cc9a609d1ef7b2932899cde41b97");
    QTest::newRow("empty data") << fromHex("0102030405") << QByteArray() << QByteArray();
}

void SecurityHandlerTest::rc4()
{
    QFETCH(QByteArray, key);
    QFETCH(QByteArray, plain);
    QFETCH(QByteArray, cipher);

    QCOMPARE(PDFCryptographicPrimitives::rc4(key, plain).toHex(), cipher.toHex());

    // The cipher is symmetric
    QCOMPARE(PDFCryptographicPrimitives::rc4(key, cipher).toHex(), plain.toHex());
}

void SecurityHandlerTest::aesRoundTrip()
{
    QRandomGenerator generator(437);

    for (int keySize : { 16, 24, 32 })
    {
        for (int blocks : { 1, 2, 7, 64 })
        {
            QByteArray key(keySize, char(0));
            QByteArray iv(PDFCryptographicPrimitives::AES_BLOCK_BYTES, char(0));
            QByteArray data(blocks * PDFCryptographicPrimitives::AES_BLOCK_BYTES, char(0));
            for (QByteArray* array : { &key, &iv, &data })
            {
                for (char& byte : *array)
                {
                    byte = char(generator.generate());
                }
            }

            const QByteArray cbc = PDFCryptographicPrimitives::aesCbc(true, key, iv, data);
            QCOMPARE(cbc.size(), data.size());
            QVERIFY(cbc != data);
            QCOMPARE(PDFCryptographicPrimitives::aesCbc(false, key, iv, cbc), data);

            const QByteArray ecb = PDFCryptographicPrimitives::aesEcb(true, key, data);
            QCOMPARE(ecb.size(), data.size());
            QCOMPARE(PDFCryptographicPrimitives::aesEcb(false, key, ecb), data);
        }
    }

    // The empty input gives the empty output
    QVERIFY(PDFCryptographicPrimitives::aesCbc(true, QByteArray(16, 'k'), QByteArray(16, 'i'), QByteArray()).isEmpty());
    QVERIFY(PDFCryptographicPrimitives::aesEcb(true, QByteArray(16, 'k'), QByteArray()).isEmpty());
}

void SecurityHandlerTest::invalidParameters()
{
    const QByteArray key(16, 'k');
    const QByteArray iv(16, 'i');
    const QByteArray block(16, 'd');

    // The key size is not valid
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFCryptographicPrimitives::aesCbc(true, QByteArray(15, 'k'), iv, block));
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFCryptographicPrimitives::aesEcb(true, QByteArray(), block));

    // The initialization vector is not valid
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFCryptographicPrimitives::aesCbc(true, key, QByteArray(8, 'i'), block));

    // The data are not a multiple of the block size
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFCryptographicPrimitives::aesCbc(true, key, iv, QByteArray(17, 'd')));
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFCryptographicPrimitives::aesEcb(false, key, QByteArray(15, 'd')));

    // RC4 needs a key
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFCryptographicPrimitives::rc4(QByteArray(), block));
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFCryptographicPrimitives::rc4(QByteArray(257, 'k'), block));
}

QTEST_APPLESS_MAIN(SecurityHandlerTest)

#include "tst_securityhandlertest.moc"
