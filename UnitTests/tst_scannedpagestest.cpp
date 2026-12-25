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

// The coder of the scanned pages (GUI_overhaul/newapp_tools_scan.md 6.3, 6.4): every form of the data of a scanner, the
// coding, the limits on headers, the blank page, the file of the page. The BMP files are built here byte by byte, so the
// expected pictures do not come from the code which reads them. The tool is tested by UnitTestsDocumentToolScan.

#include "pdfimageconversion.h"
#include "pdfjbig2decoder.h"
#include "pdfoperationcontrol.h"
#include "pdfscannedpage.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <atomic>
#include <cmath>
#include <limits>
#include <map>
#include <random>

using Coder = pdf::PDFScannedPageCoder;
using Color = pdf::PDFScannedPage::Color;
using Coding = pdf::PDFScannedPage::Coding;
using Quality = pdf::PDFScannedPageCoder::Quality;
using RawPage = pdf::PDFScannedRawPage;

Q_DECLARE_METATYPE(pdf::PDFScannedPage::Color)
Q_DECLARE_METATYPE(pdf::PDFScannedPage::Coding)
Q_DECLARE_METATYPE(pdf::PDFScannedPageCoder::PageCheck)

class ScannedPagesTest : public QObject
{
    Q_OBJECT

private slots:
    void bmpForms_data();
    void bmpForms();
    void bmpTopDown();
    void bmpUnknownHeight();
    void rowForms_data();
    void rowForms();
    void rowsUnknownHeight();
    void colorsOfPage_data();
    void colorsOfPage();
    void grayValue();
    void jpegCoding_data();
    void jpegCoding();
    void bitonalCodingIsLossless();
    void thresholdOfGrayPage();
    void resolution_data();
    void resolution();
    void damagedHeaders_data();
    void damagedHeaders();
    void damagedRows_data();
    void damagedRows();
    void pixelLimit();
    void storableSizes_data();
    void storableSizes();
    void checkedPages_data();
    void checkedPages();
    void largePage();
    void pictureInSize();
    void thumbnail_data();
    void thumbnail();
    void blankPages_data();
    void blankPages();
    void blankSmallPage();
    void edgeOfPage_data();
    void edgeOfPage();
    void damagedFile_data();
    void damagedFile();
    void canceled_data();
    void canceled();
    void filesOfPages();
    void folderIsMissing();
};

/// The user stops the coding after \p count looks at the control
class CancelAfter : public pdf::PDFOperationControl
{
public:
    explicit CancelAfter(int count) : m_count(count) { }
    virtual bool isOperationCanceled() const override { return m_calls++ >= m_count; }

    /// The coding has seen the stop
    bool hasCanceled() const { return m_calls > m_count; }

private:
    int m_count = 0;
    mutable std::atomic<int> m_calls = 0;
};

/// Data of a scanner and their pictures
class ScannedPagesHelper
{
public:
    ScannedPagesHelper() = delete;

    static constexpr int DEFAULT_DOTS_PER_METER = 3937;     ///< 100 dpi

    /// What the header of a BMP says; the defaults are right for the rows
    struct Bmp
    {
        qint32 width = 0;
        qint32 height = 0;                  ///< Positive: the rows are from the bottom
        quint16 bitCount = 24;
        quint32 compression = 0;
        qint32 dotsPerMeterX = DEFAULT_DOTS_PER_METER;
        qint32 dotsPerMeterY = DEFAULT_DOTS_PER_METER;
        quint32 usedColors = 0;
        QList<QRgb> palette;
        QList<quint32> masks;
        qint64 offset = -1;                 ///< bfOffBits, -1 = the right one
        quint32 infoSize = 40;
        QByteArray rows;                    ///< As they are in the file, with their padding
    };

    template<typename T>
    static void append(QByteArray* data, T value)
    {
        const T littleEndian = qToLittleEndian(value);
        data->append(reinterpret_cast<const char*>(&littleEndian), sizeof(T));
    }

    /// The bytes by the definition of the format (BITMAPFILEHEADER, BITMAPINFOHEADER or BITMAPCOREHEADER)
    static QByteArray write(const Bmp& bmp)
    {
        const bool isCore = bmp.infoSize == 12;
        const qsizetype paletteSize = bmp.palette.size() * (isCore ? 3 : 4);
        QByteArray data("BM");
        append<quint32>(&data, 0);
        append<quint32>(&data, 0);
        append<quint32>(&data, bmp.offset >= 0 ? quint32(bmp.offset) : quint32(14 + bmp.infoSize + bmp.masks.size() * 4 + paletteSize));
        append<quint32>(&data, bmp.infoSize);
        if (isCore)
        {
            append<quint16>(&data, quint16(bmp.width));
            append<quint16>(&data, quint16(bmp.height));
            append<quint16>(&data, 1);
            append<quint16>(&data, bmp.bitCount);
        }
        else
        {
            append<qint32>(&data, bmp.width);
            append<qint32>(&data, bmp.height);
            append<quint16>(&data, 1);
            append<quint16>(&data, bmp.bitCount);
            append<quint32>(&data, bmp.compression);
            append<quint32>(&data, 0);
            append<qint32>(&data, bmp.dotsPerMeterX);
            append<qint32>(&data, bmp.dotsPerMeterY);
            append<quint32>(&data, bmp.usedColors);
            append<quint32>(&data, 0);
        }
        for (const quint32 mask : bmp.masks)
        {
            append<quint32>(&data, mask);
        }
        for (const QRgb color : bmp.palette)
        {
            data.append(char(qBlue(color)));
            data.append(char(qGreen(color)));
            data.append(char(qRed(color)));
            if (!isCore)
            {
                data.append('\0');
            }
        }
        return data + bmp.rows;
    }

    /// The bits of the values from the most significant one, completed to a multiple of 4 bytes
    static QByteArray packRow(const std::vector<int>& values, int bitCount, int alignment = 4)
    {
        QByteArray row((qsizetype(values.size()) * bitCount + 7) / 8, '\0');
        for (size_t i = 0; i < values.size(); ++i)
        {
            const size_t bit = i * size_t(bitCount);
            row[qsizetype(bit / 8)] = char(uchar(row[qsizetype(bit / 8)]) | (values[i] << (8 - bitCount - int(bit % 8))));
        }
        while (row.size() % alignment != 0)
        {
            // Not zeros: the padding must never be read
            row.append('\x5A');
        }
        return row;
    }

    /// A BMP with 24 bits of the picture, the rows from the bottom
    static QByteArray writePicture(const QImage& picture, int dotsPerMeter = DEFAULT_DOTS_PER_METER)
    {
        Bmp bmp;
        bmp.width = picture.width();
        bmp.height = picture.height();
        bmp.dotsPerMeterX = dotsPerMeter;
        bmp.dotsPerMeterY = dotsPerMeter;
        for (int y = picture.height() - 1; y >= 0; --y)
        {
            QByteArray row;
            for (int x = 0; x < picture.width(); ++x)
            {
                const QRgb color = picture.pixel(x, y);
                row.append(char(qBlue(color))).append(char(qGreen(color))).append(char(qRed(color)));
            }
            row.append((4 - row.size() % 4) % 4, '\0');
            bmp.rows += row;
        }
        return write(bmp);
    }

    static pdf::PDFScannedPage encode(const QByteArray& bmp, const Coder::Settings& settings, QString* error = nullptr, qint64 memoryLimit = pdf::PDFScannedRawData::DEFAULT_MEMORY_LIMIT)
    {
        RawPage raw(settings.temporaryFolder, memoryLimit);
        raw.data.write(bmp.constData(), bmp.size());
        QString dummy;
        return Coder::encode(raw, settings, error ? error : &dummy);
    }

    static Coder::Settings createSettings(const QTemporaryDir& folder, Color color = Color::Color, Quality quality = Quality::Lossless)
    {
        Coder::Settings settings;
        settings.color = color;
        settings.quality = quality;
        settings.temporaryFolder = folder.path();
        return settings;
    }

    static QImage getPicture(const pdf::PDFScannedPage& page, const QSize& size = QSize())
    {
        QString error;
        const QImage image = page.createImage(size, &error);
        if (!error.isEmpty())
        {
            qWarning() << error;
        }
        return image.convertToFormat(QImage::Format_RGB32);
    }

    static QStringList getFiles(const QTemporaryDir& folder)
    {
        return QDir(folder.path()).entryList(QDir::Files);
    }

    /// Gray noise of a scanner, always the same
    static void addNoise(QImage* picture, double deviation)
    {
        std::mt19937 generator(20261225);
        std::normal_distribution<double> distribution(0.0, deviation);
        for (int y = 0; y < picture->height(); ++y)
        {
            QRgb* line = reinterpret_cast<QRgb*>(picture->scanLine(y));
            for (int x = 0; x < picture->width(); ++x)
            {
                const int difference = qRound(distribution(generator));
                line[x] = qRgb(qBound(0, qRed(line[x]) + difference, 255), qBound(0, qGreen(line[x]) + difference, 255), qBound(0, qBlue(line[x]) + difference, 255));
            }
        }
    }
};

using H = ScannedPagesHelper;

void ScannedPagesTest::bmpForms_data()
{
    QTest::addColumn<int>("bitCount");
    QTest::addColumn<int>("infoSize");
    QTest::addColumn<QList<QRgb>>("palette");
    QTest::addColumn<QList<quint32>>("masks");
    QTest::addColumn<pdf::PDFScannedPage::Color>("color");

    const QRgb black = qRgb(0, 0, 0);
    const QRgb white = qRgb(255, 255, 255);
    QList<QRgb> grays;
    for (int i = 0; i < 256; ++i)
    {
        grays << qRgb(i, i, i);
    }
    const QList<QRgb> colors = { qRgb(255, 0, 0), qRgb(0, 200, 0), qRgb(0, 0, 150), qRgb(255, 255, 0), white, black, qRgb(1, 2, 3), qRgb(130, 140, 150),
                                 qRgb(200, 10, 90), qRgb(9, 8, 7), qRgb(66, 77, 88), qRgb(255, 128, 0), qRgb(0, 255, 255), qRgb(255, 0, 255), qRgb(12, 34, 56), qRgb(78, 90, 12) };
    QTest::newRow("1 bit, 0 is black") << 1 << 40 << QList<QRgb>{ black, white } << QList<quint32>() << Color::BlackAndWhite;
    QTest::newRow("1 bit, 1 is black") << 1 << 40 << QList<QRgb>{ white, black } << QList<quint32>() << Color::BlackAndWhite;
    QTest::newRow("1 bit, two grays") << 1 << 40 << QList<QRgb>{ qRgb(20, 20, 20), qRgb(240, 240, 240) } << QList<quint32>() << Color::Grayscale;
    QTest::newRow("1 bit, two colors") << 1 << 40 << QList<QRgb>{ qRgb(200, 0, 0), white } << QList<quint32>() << Color::Color;
    QTest::newRow("4 bits, colors") << 4 << 40 << colors << QList<quint32>() << Color::Color;
    QTest::newRow("8 bits, gray") << 8 << 40 << grays << QList<quint32>() << Color::Grayscale;
    QTest::newRow("8 bits, colors") << 8 << 40 << colors << QList<quint32>() << Color::Color;
    QTest::newRow("8 bits, core header") << 8 << 12 << grays << QList<quint32>() << Color::Grayscale;
    QTest::newRow("24 bits") << 24 << 40 << QList<QRgb>() << QList<quint32>() << Color::Color;
    QTest::newRow("24 bits, long header") << 24 << 124 << QList<QRgb>() << QList<quint32>() << Color::Color;
    QTest::newRow("32 bits") << 32 << 40 << QList<QRgb>() << QList<quint32>() << Color::Color;
    QTest::newRow("32 bits, masks") << 32 << 40 << QList<QRgb>() << QList<quint32>{ 0x000000FFu, 0x0000FF00u, 0xFF000000u } << Color::Color;
}

void ScannedPagesTest::bmpForms()
{
    // 13 x 5 pixels: no row ends at a whole byte or a whole word of 4 bytes, the padding is not a picture
    QFETCH(int, bitCount);
    QFETCH(int, infoSize);
    QFETCH(QList<QRgb>, palette);
    QFETCH(QList<quint32>, masks);
    QFETCH(pdf::PDFScannedPage::Color, color);
    const QSize size(13, 5);
    QImage expected(size, QImage::Format_RGB32);

    H::Bmp bmp;
    bmp.width = size.width();
    bmp.height = size.height();
    bmp.bitCount = quint16(bitCount);
    bmp.infoSize = quint32(infoSize);
    bmp.palette = palette;
    bmp.usedColors = quint32(palette.size());
    bmp.masks = masks;
    bmp.compression = masks.isEmpty() ? 0 : 3;
    for (int y = size.height() - 1; y >= 0; --y)
    {
        std::vector<int> values;
        QByteArray row;
        for (int x = 0; x < size.width(); ++x)
        {
            if (!palette.isEmpty())
            {
                values.push_back((x * 7 + y * 3 + x * y) % int(palette.size()));
                expected.setPixel(x, y, palette[values.back()]);
                continue;
            }
            const QRgb pixel = qRgb(x * 19, 255 - y * 40, x * 5 + y * 30);
            expected.setPixel(x, y, pixel);
            if (bitCount == 24)
            {
                row.append(char(qBlue(pixel))).append(char(qGreen(pixel))).append(char(qRed(pixel)));
            }
            else if (masks.isEmpty())
            {
                H::append<quint32>(&row, (quint32(qRed(pixel)) << 16) | (quint32(qGreen(pixel)) << 8) | quint32(qBlue(pixel)) | 0x77000000u);
            }
            else
            {
                H::append<quint32>(&row, quint32(qRed(pixel)) | (quint32(qGreen(pixel)) << 8) | (quint32(qBlue(pixel)) << 24) | 0x00770000u);
            }
        }
        if (palette.isEmpty())
        {
            row.append((4 - row.size() % 4) % 4, '\x5A');
        }
        bmp.rows += palette.isEmpty() ? row : H::packRow(values, bitCount);
    }

    QByteArray data = H::write(bmp);
    if (infoSize == 124)
    {
        // BITMAPV5HEADER: the rest of the header is not needed
        data.insert(54, QByteArray(84, '\0'));
    }

    QTemporaryDir folder;
    QString error;
    const pdf::PDFScannedPage page = H::encode(data, H::createSettings(folder), &error);
    QVERIFY2(page.isValid(), qPrintable(error));
    QCOMPARE(page.getPixelSize(), size);
    QCOMPARE(page.getColor(), color);
    QCOMPARE(H::getPicture(page), expected);

    // The same page from a file instead of the memory
    const pdf::PDFScannedPage other = H::encode(data, H::createSettings(folder), &error, 10);
    QCOMPARE(H::getPicture(other), expected);
}

void ScannedPagesTest::bmpTopDown()
{
    // A negative height: the first row of the data is the top one. The last row may come without its padding.
    H::Bmp bmp;
    bmp.width = 2;
    bmp.height = -2;
    bmp.rows = QByteArray::fromHex("0000FF" "00FF00" "0000" "FF0000" "FFFFFF");
    QTemporaryDir folder;
    QString error;
    const pdf::PDFScannedPage page = H::encode(H::write(bmp), H::createSettings(folder), &error);
    QVERIFY2(page.isValid(), qPrintable(error));
    const QImage picture = H::getPicture(page);
    QCOMPARE(picture.size(), QSize(2, 2));
    QCOMPARE(picture.pixel(0, 0), qRgb(255, 0, 0));
    QCOMPARE(picture.pixel(1, 0), qRgb(0, 255, 0));
    QCOMPARE(picture.pixel(0, 1), qRgb(0, 0, 255));
    QCOMPARE(picture.pixel(1, 1), qRgb(255, 255, 255));
}

void ScannedPagesTest::bmpUnknownHeight()
{
    // The height 0 of a driver, which did not know the length of the paper: the rows which came; the position of the
    // rows 0 = right after the header; the palette of one color (never filled) = from black to white
    H::Bmp bmp;
    bmp.width = 4;
    bmp.height = 0;
    bmp.bitCount = 8;
    bmp.offset = 0;
    bmp.palette = QList<QRgb>(256, qRgb(0, 0, 0));
    bmp.rows = QByteArray::fromHex("00408080" "FF10FFFF" "01020304");
    QTemporaryDir folder;
    QString error;
    const pdf::PDFScannedPage page = H::encode(H::write(bmp), H::createSettings(folder), &error);
    QVERIFY2(page.isValid(), qPrintable(error));
    QCOMPARE(page.getPixelSize(), QSize(4, 3));
    QCOMPARE(page.getColor(), Color::Grayscale);
    const QImage picture = H::getPicture(page);
    QCOMPARE(qGray(picture.pixel(0, 2)), 0);
    QCOMPARE(qGray(picture.pixel(1, 2)), 0x40);
    QCOMPARE(qGray(picture.pixel(1, 1)), 0x10);
    QCOMPARE(qGray(picture.pixel(3, 0)), 4);
}

void ScannedPagesTest::rowForms_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("channels");
    QTest::addColumn<bool>("isOneBlack");
    QTest::newRow("1 bit, 1 is black") << 1 << 1 << true;
    QTest::newRow("1 bit, 1 is white") << 1 << 1 << false;
    QTest::newRow("8 bits, gray") << 8 << 1 << true;
    QTest::newRow("16 bits, gray") << 16 << 1 << true;
    QTest::newRow("8 bits, color") << 8 << 3 << true;
    QTest::newRow("16 bits, color") << 16 << 3 << true;
}

void ScannedPagesTest::rowForms()
{
    // The rows of SANE from the top, longer than their pixels need; 16 bits in the order of this computer
    QFETCH(int, bits);
    QFETCH(int, channels);
    QFETCH(bool, isOneBlack);
    const QSize size(11, 4);
    QImage expected(size, QImage::Format_RGB32);
    QByteArray data;
    qint64 bytesPerLine = 0;
    for (int y = 0; y < size.height(); ++y)
    {
        QByteArray row;
        std::vector<int> bitValues;
        for (int x = 0; x < size.width(); ++x)
        {
            int samples[3] = { };
            for (int channel = 0; channel < channels; ++channel)
            {
                samples[channel] = (x * 23 + y * 31 + channel * 60) % 256;
                if (bits == 8)
                {
                    row.append(char(samples[channel]));
                }
                else if (bits == 16)
                {
                    // 257 is one step of 8 bits; up to a half of it more or less is the same value
                    const int value = qBound(0, samples[channel] * 257 + (x % 2 == 0 ? 128 : -128), 65535);
                    const quint16 sample = quint16(value);
                    row.append(reinterpret_cast<const char*>(&sample), sizeof(sample));
                }
            }
            if (bits == 1)
            {
                const bool isBlack = (x + y) % 3 == 0;
                bitValues.push_back(isBlack == isOneBlack ? 1 : 0);
                samples[0] = isBlack ? 0 : 255;
            }
            expected.setPixel(x, y, channels == 3 ? qRgb(samples[0], samples[1], samples[2]) : qRgb(samples[0], samples[0], samples[0]));
        }
        if (bits == 1)
        {
            row = H::packRow(bitValues, 1, 1);
        }
        row.append(5, '\x5A');
        bytesPerLine = row.size();
        data += row;
    }

    QTemporaryDir folder;
    RawPage raw(folder.path());
    raw.format = RawPage::Format::Rows;
    raw.size = size;
    raw.bytesPerLine = bytesPerLine;
    raw.bitsPerSample = bits;
    raw.channels = channels;
    raw.isOneBlack = isOneBlack;
    raw.resolutionX = 100.0;
    raw.resolutionY = 100.0;
    raw.data.write(data.constData(), data.size());
    QString error;
    const pdf::PDFScannedPage page = Coder::encode(raw, H::createSettings(folder), &error);
    QVERIFY2(page.isValid(), qPrintable(error));
    QCOMPARE(page.getColor(), bits == 1 ? Color::BlackAndWhite : (channels == 1 ? Color::Grayscale : Color::Color));
    QCOMPARE(H::getPicture(page), expected);
}

void ScannedPagesTest::rowsUnknownHeight()
{
    // A feeder of SANE says no height: as many rows as came, a part of a row is not a row; more rows than the page has
    // are thrown away
    QTemporaryDir folder;
    for (const int height : { 0, -1, 2 })
    {
        RawPage raw(folder.path());
        raw.format = RawPage::Format::Rows;
        raw.size = QSize(3, height);
        raw.bytesPerLine = 4;
        raw.bitsPerSample = 8;
        raw.channels = 1;
        raw.data.write("\x01\x02\x03\x00\x04\x05\x06\x00\x07\x08\x09\x00\x0A\x0B", 14);
        QString error;
        const pdf::PDFScannedPage page = Coder::encode(raw, H::createSettings(folder), &error);
        QVERIFY2(page.isValid(), qPrintable(error));
        QCOMPARE(page.getPixelSize(), QSize(3, height == 2 ? 2 : 3));
        QCOMPARE(qGray(H::getPicture(page).pixel(2, page.getPixelSize().height() - 1)), height == 2 ? 6 : 9);
    }
}

void ScannedPagesTest::colorsOfPage_data()
{
    QTest::addColumn<int>("sentBits");
    QTest::addColumn<pdf::PDFScannedPage::Color>("asked");
    QTest::addColumn<Coder::Quality>("quality");
    QTest::addColumn<pdf::PDFScannedPage::Color>("color");
    QTest::addColumn<pdf::PDFScannedPage::Coding>("coding");
    QTest::newRow("color") << 24 << Color::Color << Quality::Standard << Color::Color << Coding::Jpeg;
    QTest::newRow("color, lossless") << 24 << Color::Color << Quality::Lossless << Color::Color << Coding::Lossless;
    QTest::newRow("color to gray") << 24 << Color::Grayscale << Quality::High << Color::Grayscale << Coding::Jpeg;
    QTest::newRow("color to black and white") << 24 << Color::BlackAndWhite << Quality::Standard << Color::BlackAndWhite << Coding::Bitonal;
    QTest::newRow("gray to black and white") << 8 << Color::BlackAndWhite << Quality::Lossless << Color::BlackAndWhite << Coding::Bitonal;
    QTest::newRow("gray stays gray") << 8 << Color::Color << Quality::Standard << Color::Grayscale << Coding::Jpeg;
    QTest::newRow("gray, lossless") << 8 << Color::Grayscale << Quality::Lossless << Color::Grayscale << Coding::Lossless;
    QTest::newRow("black and white has no loss") << 1 << Color::Color << Quality::Standard << Color::BlackAndWhite << Coding::Bitonal;
}

void ScannedPagesTest::colorsOfPage()
{
    // The page has never more colors than were asked for and than were sent; black and white is never a JPEG
    QFETCH(int, sentBits);
    QFETCH(pdf::PDFScannedPage::Color, asked);
    QFETCH(Coder::Quality, quality);
    QFETCH(pdf::PDFScannedPage::Color, color);
    QFETCH(pdf::PDFScannedPage::Coding, coding);

    QTemporaryDir folder;
    RawPage raw(folder.path());
    raw.format = RawPage::Format::Rows;
    raw.size = QSize(16, 16);
    raw.bitsPerSample = sentBits == 1 ? 1 : 8;
    raw.channels = sentBits == 24 ? 3 : 1;
    raw.bytesPerLine = sentBits * 2;
    for (int y = 0; y < 16; ++y)
    {
        raw.data.write(QByteArray(sentBits * 2, y < 4 ? '\0' : '\xFF').constData(), sentBits * 2);
    }
    QString error;
    const pdf::PDFScannedPage page = Coder::encode(raw, H::createSettings(folder, asked, quality), &error);
    QVERIFY2(page.isValid(), qPrintable(error));
    QCOMPARE(page.getColor(), color);
    QCOMPARE(page.getCoding(), coding);

    const std::optional<pdf::PDFImagePageFactory::Frame> frame = page.createFrame(&error);
    QVERIFY(frame);
    QCOMPARE(frame->size, QSize(16, 16));
    QCOMPARE(frame->jpegData.isEmpty(), coding != Coding::Jpeg);
    QCOMPARE(frame->codedImage.isNull(), coding == Coding::Jpeg);
    QCOMPARE(coding == Coding::Jpeg ? frame->jpegComponents : frame->codedComponents, color == Color::Color ? 3 : 1);
    QCOMPARE(page.getCodedSize(), qint64(coding == Coding::Jpeg ? frame->jpegData.size() : frame->codedImage.getStream()->getContent()->size()));
}

void ScannedPagesTest::grayValue()
{
    // The weights of qGray (11, 16, 5 of 32); the threshold compares the lightness of HSL, as PDFImageConversion
    QImage picture(3, 1, QImage::Format_RGB32);
    picture.setPixel(0, 0, qRgb(255, 0, 0));
    picture.setPixel(1, 0, qRgb(0, 255, 0));
    picture.setPixel(2, 0, qRgb(0, 0, 255));
    QTemporaryDir folder;
    const QImage gray = H::getPicture(H::encode(H::writePicture(picture), H::createSettings(folder, Color::Grayscale)));
    QCOMPARE(qRed(gray.pixel(0, 0)), 255 * 11 / 32);
    QCOMPARE(qRed(gray.pixel(1, 0)), 255 * 16 / 32);
    QCOMPARE(qRed(gray.pixel(2, 0)), 255 * 5 / 32);
}

void ScannedPagesTest::jpegCoding_data()
{
    QTest::addColumn<Coder::Quality>("quality");
    QTest::addColumn<pdf::PDFScannedPage::Color>("color");
    QTest::addColumn<int>("quantization");
    QTest::addColumn<int>("sampling");

    // The first value of the table K.1 of ITU-T T.81 is 16; libjpeg scales it by 200 - 2 x quality percent: 30 % and 10 %
    QTest::newRow("standard") << Quality::Standard << Color::Color << 5 << 0x22;
    QTest::newRow("high") << Quality::High << Color::Color << 2 << 0x11;
    QTest::newRow("standard, gray") << Quality::Standard << Color::Grayscale << 5 << 0x11;
}

void ScannedPagesTest::jpegCoding()
{
    QFETCH(Coder::Quality, quality);
    QFETCH(pdf::PDFScannedPage::Color, color);
    QFETCH(int, quantization);
    QFETCH(int, sampling);
    QImage picture(200, 100, QImage::Format_RGB32);
    picture.fill(qRgb(200, 120, 40));
    QPainter painter(&picture);
    painter.fillRect(20, 20, 60, 60, qRgb(10, 60, 200));
    painter.end();

    QTemporaryDir folder;
    const pdf::PDFScannedPage page = H::encode(H::writePicture(picture, 11811), H::createSettings(folder, color, quality));
    QString error;
    const std::optional<pdf::PDFImagePageFactory::Frame> frame = page.createFrame(&error);
    QVERIFY2(frame, qPrintable(error));
    QCOMPARE(frame->jpegSize, QSize(200, 100));

    // SOI, APP0 with the density (JFIF 1.02: the unit 1 = dots per inch at 13, X at 14, Y at 16)
    const QByteArray& jpeg = frame->jpegData;
    QVERIFY(jpeg.startsWith("\xFF\xD8\xFF\xE0"));
    QCOMPARE(int(uchar(jpeg[13])), 1);
    QCOMPARE(qFromBigEndian<quint16>(jpeg.constData() + 14), quint16(300));
    QCOMPARE(qFromBigEndian<quint16>(jpeg.constData() + 16), quint16(300));

    // DQT: marker, length, table 0, its first value; SOF0: the sampling factors of the first component at 11
    const qsizetype table = jpeg.indexOf("\xFF\xDB");
    QCOMPARE(int(uchar(jpeg[table + 5])), quantization);
    const qsizetype start = jpeg.indexOf("\xFF\xC0");
    QCOMPARE(int(uchar(jpeg[start + 9])), color == Color::Color ? 3 : 1);
    QCOMPARE(int(uchar(jpeg[start + 11])), sampling);

    // Another decoder sees the picture; the canvas sees the same
    const QImage decoded = QImage::fromData(jpeg, "jpeg");
    QCOMPARE(decoded.size(), QSize(200, 100));
    for (const QImage& image : { decoded, H::getPicture(page), H::getPicture(page, QSize(100, 50)) })
    {
        const int scale = 200 / image.width();
        const QColor background = image.pixelColor(150 / scale, 50 / scale);
        const QColor square = image.pixelColor(50 / scale, 50 / scale);
        const QColor expectedBackground = color == Color::Color ? QColor(200, 120, 40) : QColor(qGray(200, 120, 40), qGray(200, 120, 40), qGray(200, 120, 40));
        const QColor expectedSquare = color == Color::Color ? QColor(10, 60, 200) : QColor(qGray(10, 60, 200), qGray(10, 60, 200), qGray(10, 60, 200));
        for (const std::pair<QColor, QColor>& colors : { std::pair(background, expectedBackground), std::pair(square, expectedSquare) })
        {
            QVERIFY(qAbs(colors.first.red() - colors.second.red()) <= 4);
            QVERIFY(qAbs(colors.first.green() - colors.second.green()) <= 4);
            QVERIFY(qAbs(colors.first.blue() - colors.second.blue()) <= 4);
        }
    }
}

void ScannedPagesTest::bitonalCodingIsLossless()
{
    // Random pixels, 101 in a row: the JBIG2 stream of the PDF and the picture of the canvas have every one of them
    const QSize size(101, 67);
    std::mt19937 generator(1);
    std::vector<std::vector<int>> pixels(size_t(size.height()));
    H::Bmp bmp;
    bmp.width = size.width();
    bmp.height = size.height();
    bmp.bitCount = 1;
    bmp.palette = { qRgb(255, 255, 255), qRgb(0, 0, 0) };
    for (int y = size.height() - 1; y >= 0; --y)
    {
        for (int x = 0; x < size.width(); ++x)
        {
            pixels[size_t(y)].push_back(int(generator() % 2));
        }
        bmp.rows += H::packRow(pixels[size_t(y)], 1);
    }

    QTemporaryDir folder;
    const pdf::PDFScannedPage page = H::encode(H::write(bmp), H::createSettings(folder, Color::BlackAndWhite, Quality::Standard));
    QCOMPARE(page.getCoding(), Coding::Bitonal);
    QString error;
    const std::optional<pdf::PDFImagePageFactory::Frame> frame = page.createFrame(&error);
    QVERIFY2(frame, qPrintable(error));
    const pdf::PDFStream* stream = frame->codedImage.getStream();
    QCOMPARE(stream->getDictionary()->get("Filter").getString(), QByteArray("JBIG2Decode"));
    QCOMPARE(stream->getDictionary()->get("BitsPerComponent").getInteger(), pdf::PDFInteger(1));

    pdf::PDFRenderErrorReporterDummy reporter;
    pdf::PDFJBIG2Decoder decoder(*stream->getContent(), QByteArray(), &reporter);
    const pdf::PDFImageData decoded = decoder.decode(pdf::PDFImageData::MaskingType::None);
    QCOMPARE(QSize(int(decoded.getWidth()), int(decoded.getHeight())), size);
    const QImage picture = H::getPicture(page);
    for (int y = 0; y < size.height(); ++y)
    {
        for (int x = 0; x < size.width(); ++x)
        {
            // ISO 32000-2, 7.4.7: the filter gives 0 for a black pixel
            const int bit = (uchar(decoded.getData()[y * qsizetype(decoded.getStride()) + x / 8]) >> (7 - x % 8)) & 1;
            QCOMPARE(bit, 1 - pixels[size_t(y)][size_t(x)]);
            QCOMPARE(qRed(picture.pixel(x, y)), pixels[size_t(y)][size_t(x)] ? 0 : 255);
        }
    }
}

void ScannedPagesTest::thresholdOfGrayPage()
{
    // A scanner without a black and white mode sends gray (a gray ink on a gray paper with noise): the ink is black, the
    // paper white, and the threshold is the one of the conversion of the application
    QImage picture(300, 200, QImage::Format_RGB32);
    picture.fill(qRgb(215, 215, 215));
    QPainter painter(&picture);
    const QRect ink(100, 60, 80, 50);
    painter.fillRect(ink, qRgb(155, 155, 155));
    painter.end();
    H::addNoise(&picture, 5.0);

    pdf::PDFImageConversion conversion;
    conversion.setImage(picture);
    conversion.setConversionMethod(pdf::PDFImageConversion::ConversionMethod::Automatic);
    QVERIFY(conversion.convert());

    QTemporaryDir folder;
    const pdf::PDFScannedPage page = H::encode(H::writePicture(picture), H::createSettings(folder, Color::BlackAndWhite));
    const QImage bitonal = H::getPicture(page);
    QCOMPARE(bitonal, conversion.getConvertedImage().convertToFormat(QImage::Format_RGB32));
    for (int y = 0; y < picture.height(); ++y)
    {
        for (int x = 0; x < picture.width(); ++x)
        {
            QCOMPARE(qRed(bitonal.pixel(x, y)), ink.contains(x, y) ? 0 : 255);
        }
    }
}

void ScannedPagesTest::resolution_data()
{
    QTest::addColumn<int>("headerX");
    QTest::addColumn<int>("headerY");
    QTest::addColumn<double>("askedX");
    QTest::addColumn<double>("askedY");
    QTest::addColumn<double>("resolutionX");
    QTest::addColumn<double>("resolutionY");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    QTest::newRow("header wins") << 11811 << 11811 << 290.0 << 310.0 << 300.0 << 300.0;
    QTest::newRow("header of a screen (96 dpi)") << 3780 << 3780 << 300.0 << 300.0 << 300.0 << 300.0;
    QTest::newRow("header of a printer (72 dpi) for one axis") << 11811 << 2835 << 290.0 << 200.0 << 300.0 << 200.0;
    QTest::newRow("less than a tenth") << 11811 << 11811 << 273.0 << 333.0 << 300.0 << 300.0;
    QTest::newRow("more than a tenth") << 11811 << 11811 << 272.0 << 334.0 << 272.0 << 334.0;
    QTest::newRow("cut header") << 23622 << 2952 << 0.0 << 0.0 << 600.0 << 75.0;
    QTest::newRow("header of two resolutions") << 7874 << 3937 << 0.0 << 0.0 << 200.0 << 100.0;
    QTest::newRow("low and high") << 1969 << 188976 << 0.0 << 0.0 << 50.0 << 4800.0;
    QTest::newRow("no header") << 0 << 0 << 150.0 << 75.0 << 150.0 << 75.0;
    QTest::newRow("half a header") << 11811 << 0 << 310.0 << 310.0 << 300.0 << 310.0;
    QTest::newRow("nonsense in the header") << -11811 << 1 << 200.0 << 200.0 << 200.0 << 200.0;
    QTest::newRow("largest header") << std::numeric_limits<qint32>::max() << std::numeric_limits<qint32>::min() << 200.0 << 200.0 << 200.0 << 200.0;
    QTest::newRow("nothing valid") << 0 << 0 << nan << -5.0 << 300.0 << 300.0;
}

void ScannedPagesTest::resolution()
{
    // The page of the PDF has the size of the paper: pixels / dpi x 72, for each axis alone
    QFETCH(int, headerX);
    QFETCH(int, headerY);
    QFETCH(double, askedX);
    QFETCH(double, askedY);
    QFETCH(double, resolutionX);
    QFETCH(double, resolutionY);
    H::Bmp bmp;
    bmp.width = 120;
    bmp.height = 480;
    bmp.dotsPerMeterX = headerX;
    bmp.dotsPerMeterY = headerY;
    bmp.rows = QByteArray(120 * 3 * 480, '\xFF');

    QTemporaryDir folder;
    RawPage raw(folder.path());
    raw.resolutionX = askedX;
    raw.resolutionY = askedY;
    const QByteArray data = H::write(bmp);
    raw.data.write(data.constData(), data.size());
    QString error;
    const pdf::PDFScannedPage page = Coder::encode(raw, H::createSettings(folder), &error);
    QVERIFY2(page.isValid(), qPrintable(error));
    QCOMPARE(page.getResolutionX(), resolutionX);
    QCOMPARE(page.getResolutionY(), resolutionY);
    const QSizeF size = page.getPageSize();
    QVERIFY(qAbs(size.width() - 120.0 / resolutionX * 72.0) < 1e-9);
    QVERIFY(qAbs(size.height() - 480.0 / resolutionY * 72.0) < 1e-9);
}

void ScannedPagesTest::damagedHeaders_data()
{
    QTest::addColumn<QByteArray>("data");
    QTest::addColumn<QString>("message");
    const QString unreadable = QStringLiteral("The scanner has sent a page, which cannot be read.");
    const QString tooLarge = QStringLiteral("The scanned page is too large.");
    const QString incomplete = QStringLiteral("The scanner has not sent the whole page.");
    const qint32 largest = std::numeric_limits<qint32>::max();
    const qint32 smallest = std::numeric_limits<qint32>::min();

    H::Bmp bmp;
    bmp.width = 10;
    bmp.height = 10;
    bmp.rows = QByteArray(320, '\xFF');
    const QByteArray valid = H::write(bmp);
    QTest::newRow("nothing") << QByteArray() << QStringLiteral("The scanner has sent an empty page.");
    QTest::newRow("another format") << QByteArray("II*\0", 4) + QByteArray(100, '\0') << unreadable;
    QTest::newRow("two letters") << QByteArray("BM") << unreadable;
    QTest::newRow("half a header") << valid.left(40) << unreadable;
    QTest::newRow("only the header") << valid.left(54) << incomplete;
    QTest::newRow("last byte of the last row is missing") << valid.left(54 + 9 * 32 + 29) << incomplete;

    const auto change = [&bmp](auto changeBmp)
    {
        H::Bmp changed = bmp;
        changeBmp(&changed);
        return H::write(changed);
    };
    QTest::newRow("width 0") << change([](H::Bmp* bmp) { bmp->width = 0; }) << unreadable;
    QTest::newRow("negative width") << change([](H::Bmp* bmp) { bmp->width = -10; }) << unreadable;
    QTest::newRow("smallest width") << change([=](H::Bmp* bmp) { bmp->width = smallest; }) << unreadable;
    QTest::newRow("largest width and height") << change([=](H::Bmp* bmp) { bmp->width = largest; bmp->height = largest; }) << tooLarge;
    QTest::newRow("smallest height") << change([=](H::Bmp* bmp) { bmp->height = smallest; }) << tooLarge;
    QTest::newRow("product is 0 in 32 bits") << change([](H::Bmp* bmp) { bmp->width = 65536; bmp->height = 65536; bmp->bitCount = 32; }) << tooLarge;
    QTest::newRow("too wide") << change([](H::Bmp* bmp) { bmp->width = 65501; bmp->height = 1; }) << tooLarge;
    QTest::newRow("more rows than data") << change([](H::Bmp* bmp) { bmp->height = 11; }) << incomplete;
    QTest::newRow("height 0 without rows") << change([](H::Bmp* bmp) { bmp->height = 0; bmp->rows.clear(); }) << incomplete;
    QTest::newRow("rows behind the data") << change([](H::Bmp* bmp) { bmp->offset = 4000000000ll; }) << incomplete;
    QTest::newRow("rows in the header") << change([](H::Bmp* bmp) { bmp->offset = 20; }) << unreadable;
    QTest::newRow("0 bits") << change([](H::Bmp* bmp) { bmp->bitCount = 0; }) << unreadable;
    QTest::newRow("16 bits") << change([](H::Bmp* bmp) { bmp->bitCount = 16; }) << unreadable;
    QTest::newRow("65535 bits") << change([](H::Bmp* bmp) { bmp->bitCount = 65535; }) << unreadable;
    QTest::newRow("run-length coding") << change([](H::Bmp* bmp) { bmp->bitCount = 8; bmp->compression = 1; }) << unreadable;
    QTest::newRow("masks for 24 bits") << change([](H::Bmp* bmp) { bmp->compression = 3; }) << unreadable;
    QTest::newRow("empty masks") << change([](H::Bmp* bmp) { bmp->bitCount = 32; bmp->compression = 3; bmp->masks = { 0, 0, 0 }; bmp->rows = QByteArray(400, '\0'); }) << unreadable;
    QTest::newRow("masks of 10 bits") << change([](H::Bmp* bmp) { bmp->bitCount = 32; bmp->compression = 3; bmp->masks = { 0x3FF00000u, 0xFFC00u, 0x3FFu }; bmp->rows = QByteArray(400, '\0'); }) << unreadable;
    QTest::newRow("unknown header") << change([](H::Bmp* bmp) { bmp->infoSize = 41000; }) << unreadable;
    QTest::newRow("largest header") << change([](H::Bmp* bmp) { bmp->infoSize = 0xFFFFFFFFu; }) << unreadable;
}

void ScannedPagesTest::damagedHeaders()
{
    // Every number of a header is checked before it is used: a text for the user, no page, no file left. (The headers
    // name gigabytes; no row of the test allocates them.)
    QFETCH(QByteArray, data);
    QFETCH(QString, message);
    QTemporaryDir folder;
    QString error;
    QVERIFY(!H::encode(data, H::createSettings(folder), &error).isValid());
    QCOMPARE(error, message);
    QVERIFY(H::getFiles(folder).isEmpty());
}

void ScannedPagesTest::damagedRows_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<qint64>("bytesPerLine");
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("channels");
    QTest::addColumn<QString>("message");
    const QString unreadable = QStringLiteral("The scanner has sent a page, which cannot be read.");
    const QString tooLarge = QStringLiteral("The scanned page is too large.");
    const QString incomplete = QStringLiteral("The scanner has not sent the whole page.");
    const int largest = std::numeric_limits<int>::max();
    QTest::newRow("no width") << QSize(0, 10) << qint64(10) << 8 << 1 << unreadable;
    QTest::newRow("negative width") << QSize(-5, 10) << qint64(10) << 8 << 1 << unreadable;
    QTest::newRow("line shorter than its pixels") << QSize(10, 10) << qint64(29) << 8 << 3 << unreadable;
    QTest::newRow("line 0") << QSize(10, 10) << qint64(0) << 8 << 1 << unreadable;
    QTest::newRow("negative line") << QSize(10, 10) << std::numeric_limits<qint64>::min() << 8 << 1 << unreadable;
    QTest::newRow("largest line") << QSize(10, 10) << std::numeric_limits<qint64>::max() << 8 << 1 << unreadable;
    QTest::newRow("12 bits") << QSize(10, 10) << qint64(20) << 12 << 1 << unreadable;
    QTest::newRow("2 channels") << QSize(10, 10) << qint64(20) << 8 << 2 << unreadable;
    QTest::newRow("0 bits") << QSize(10, 10) << qint64(20) << 0 << 1 << unreadable;
    QTest::newRow("largest size") << QSize(largest, largest) << qint64(1000000000) << 1 << 1 << tooLarge;
    QTest::newRow("too high") << QSize(10, 65501) << qint64(10) << 8 << 1 << tooLarge;
    QTest::newRow("short data") << QSize(10, 101) << qint64(10) << 8 << 1 << incomplete;
}

void ScannedPagesTest::damagedRows()
{
    QFETCH(QSize, size);
    QFETCH(qint64, bytesPerLine);
    QFETCH(int, bits);
    QFETCH(int, channels);
    QFETCH(QString, message);
    QTemporaryDir folder;
    RawPage raw(folder.path());
    raw.format = RawPage::Format::Rows;
    raw.size = size;
    raw.bytesPerLine = bytesPerLine;
    raw.bitsPerSample = bits;
    raw.channels = channels;
    raw.data.write(QByteArray(1000, '\xFF').constData(), 1000);
    QString error;
    QVERIFY(!Coder::encode(raw, H::createSettings(folder), &error).isValid());
    QCOMPARE(error, message);
    QVERIFY(H::getFiles(folder).isEmpty());
}

void ScannedPagesTest::pixelLimit()
{
    // 160 million pixels are allowed (the page only lacks its data), one row more is not (QS.10)
    QTemporaryDir folder;
    H::Bmp bmp;
    bmp.width = 16000;
    bmp.height = 10000;
    QString error;
    QVERIFY(!H::encode(H::write(bmp), H::createSettings(folder), &error).isValid());
    QCOMPARE(error, QStringLiteral("The scanner has not sent the whole page."));
    bmp.height = 10001;
    QVERIFY(!H::encode(H::write(bmp), H::createSettings(folder), &error).isValid());
    QCOMPARE(error, QStringLiteral("The scanned page is too large."));

    // The limit of a foreign picture is as it was
    QCOMPARE(pdf::PDFImagePageFactory::MAXIMUM_PIXEL_COUNT, qint64(67108864));
}

void ScannedPagesTest::storableSizes_data()
{
    // Pixels = millimeters / 25.4 x dpi: a page has at most 160 million of them and 65500 on a side
    QTest::addColumn<QSizeF>("size");
    QTest::addColumn<int>("resolution");
    QTest::addColumn<bool>("isStorable");
    const QSizeF a4(210.0, 297.0);
    const QSizeF legal(215.9, 355.6);
    QTest::newRow("A4, 300 dpi") << a4 << 300 << true;
    QTest::newRow("A4, 1200 dpi: 139 million") << a4 << 1200 << true;
    QTest::newRow("A4, 2400 dpi: 557 million") << a4 << 2400 << false;
    QTest::newRow("Legal, 600 dpi: 43 million") << legal << 600 << true;
    QTest::newRow("Legal, 1200 dpi: 171 million") << legal << 1200 << false;
    QTest::newRow("16000 x 10000") << QSizeF(16000 * 25.4 / 1000, 10000 * 25.4 / 1000) << 1000 << true;
    QTest::newRow("16000 x 10001") << QSizeF(16000 * 25.4 / 1000, 10001 * 25.4 / 1000) << 1000 << false;
    QTest::newRow("65500 on the side") << QSizeF(25.4, 65500 * 25.4 / 100) << 100 << true;
    QTest::newRow("65501 on the side") << QSizeF(25.4, 65501 * 25.4 / 100) << 100 << false;
    QTest::newRow("65501 across") << QSizeF(65501 * 25.4 / 100, 25.4) << 100 << false;
    QTest::newRow("no size") << QSizeF(0.0, 0.0) << 300 << false;
}

void ScannedPagesTest::storableSizes()
{
    QFETCH(QSizeF, size);
    QFETCH(int, resolution);
    QTEST(Coder::isStorable(size, resolution), "isStorable");

    // The offered ones may come in any order
    QCOMPARE(Coder::getLargestStorableResolution(QSizeF(215.9, 355.6), { 75, 600, 1200, 2400, 300 }), 600);
    QCOMPARE(Coder::getLargestStorableResolution(QSizeF(210.0, 297.0), { 75, 600, 1200, 2400, 300 }), 1200);
    QCOMPARE(Coder::getLargestStorableResolution(QSizeF(215.9, 355.6), { 1200, 2400 }), 0);
    QCOMPARE(Coder::getLargestStorableResolution(QSizeF(210.0, 297.0), { }), 0);
}

void ScannedPagesTest::checkedPages_data()
{
    QTest::addColumn<QByteArray>("data");
    QTest::addColumn<pdf::PDFScannedPageCoder::PageCheck>("check");
    using Check = pdf::PDFScannedPageCoder::PageCheck;

    // 10 x 10 pixels, a row has 30 bytes and 2 of padding
    H::Bmp bmp;
    bmp.width = 10;
    bmp.height = 10;
    bmp.rows = QByteArray(320, '\xFF');
    const auto change = [&bmp](auto changeBmp)
    {
        H::Bmp changed = bmp;
        changeBmp(&changed);
        return H::write(changed);
    };
    const QByteArray valid = H::write(bmp);
    QTest::newRow("whole") << valid << Check::Readable;
    QTest::newRow("no padding of the last row") << valid.chopped(2) << Check::Readable;
    QTest::newRow("last byte of the last row is missing") << valid.chopped(3) << Check::Unreadable;
    QTest::newRow("no position of the rows") << change([](H::Bmp* bmp) { bmp->offset = 0; }) << Check::Readable;
    QTest::newRow("core header") << change([](H::Bmp* bmp) { bmp->infoSize = 12; }) << Check::Readable;
    QTest::newRow("no height") << change([](H::Bmp* bmp) { bmp->height = 0; }) << Check::UnknownHeight;
    QTest::newRow("no height, no rows") << change([](H::Bmp* bmp) { bmp->height = 0; bmp->rows.clear(); }) << Check::Unreadable;
    QTest::newRow("no BMP") << QByteArray(1000, 'x') << Check::Unreadable;
    QTest::newRow("nothing") << QByteArray() << Check::Unreadable;

    // Only a page, which is there, is too large: a damaged header may say anything
    QTest::newRow("too wide") << change([](H::Bmp* bmp) { bmp->width = 65501; bmp->height = 1; bmp->rows = QByteArray(196504, '\0'); }) << Check::TooLarge;
    QTest::newRow("too wide, a part of the row") << change([](H::Bmp* bmp) { bmp->width = 65501; bmp->height = 1; bmp->rows = QByteArray(196502, '\0'); }) << Check::Unreadable;
    QTest::newRow("too high") << change([](H::Bmp* bmp) { bmp->width = 1; bmp->height = 65501; bmp->rows = QByteArray(65501 * 4, '\0'); }) << Check::TooLarge;
    QTest::newRow("too high, the last row is missing") << change([](H::Bmp* bmp) { bmp->width = 1; bmp->height = 65501; bmp->rows = QByteArray(65500 * 4, '\0'); }) << Check::Unreadable;
    QTest::newRow("largest numbers") << change([](H::Bmp* bmp) { bmp->width = std::numeric_limits<qint32>::max(); bmp->height = std::numeric_limits<qint32>::max(); }) << Check::Unreadable;
}

void ScannedPagesTest::checkedPages()
{
    // The backends ask it, before they hand a page over, so it says the same as the coding
    QFETCH(QByteArray, data);
    QFETCH(pdf::PDFScannedPageCoder::PageCheck, check);
    QTemporaryDir folder;
    RawPage raw(folder.path());
    raw.data.write(data.constData(), data.size());
    QVERIFY(Coder::checkPage(raw) == check);
    QString error;
    const bool isRead = check == Coder::PageCheck::Readable || check == Coder::PageCheck::UnknownHeight;
    QCOMPARE(Coder::encode(raw, H::createSettings(folder), &error).isValid(), isRead);
}

void ScannedPagesTest::largePage()
{
    // 70 million pixels, more than a foreign picture may have: black and white, so the test needs only 9 MB of data. The
    // canvas gets the largest picture allowed, not an error.
    const QSize size(10000, 7000);
    QTemporaryDir folder;
    RawPage raw(folder.path());
    raw.format = RawPage::Format::Rows;
    raw.size = size;
    raw.bytesPerLine = 1250;
    raw.bitsPerSample = 1;
    raw.channels = 1;
    raw.resolutionX = 1200.0;
    raw.resolutionY = 1200.0;
    QByteArray whiteRow(1250, '\0');
    QByteArray markedRow = whiteRow;
    markedRow.replace(0, 625, QByteArray(625, '\xFF'));
    for (int y = 0; y < size.height(); ++y)
    {
        raw.data.write((y < 3500 ? markedRow : whiteRow).constData(), 1250);
    }

    QString error;
    const pdf::PDFScannedPage page = Coder::encode(raw, H::createSettings(folder), &error);
    QVERIFY2(page.isValid(), qPrintable(error));
    QCOMPARE(page.getPixelSize(), size);
    QCOMPARE(page.getPageSize(), QSizeF(600.0, 420.0));
    QVERIFY(page.createFrame(&error));

    const QImage picture = page.createImage(QSize(), &error);
    const qint64 pixelCount = qint64(picture.width()) * picture.height();
    QVERIFY(pixelCount <= pdf::PDFImagePageFactory::MAXIMUM_PIXEL_COUNT);
    QVERIFY(pixelCount > pdf::PDFImagePageFactory::MAXIMUM_PIXEL_COUNT * 99 / 100);
    QCOMPARE(qGray(picture.pixel(picture.width() / 4, picture.height() / 4)), 0);
    QCOMPARE(qGray(picture.pixel(picture.width() * 3 / 4, picture.height() / 4)), 255);
    QCOMPARE(qGray(picture.pixel(picture.width() / 4, picture.height() * 3 / 4)), 255);
}

void ScannedPagesTest::pictureInSize()
{
    // A smaller picture is the mean of the pixels: 3 columns 0, 90, 255 into 2 are 0 x 2/3 + 90 x 1/3 and 90 x 1/3 + 255 x 2/3
    QImage picture(3, 3, QImage::Format_RGB32);
    for (int y = 0; y < 3; ++y)
    {
        picture.setPixel(0, y, qRgb(0, 255, 0));
        picture.setPixel(1, y, qRgb(90, 255, 0));
        picture.setPixel(2, y, qRgb(255, 255, 0));
    }
    QTemporaryDir folder;
    const pdf::PDFScannedPage page = H::encode(H::writePicture(picture), H::createSettings(folder));
    const QImage small = H::getPicture(page, QSize(2, 2));
    QCOMPARE(small.size(), QSize(2, 2));
    QCOMPARE(small.pixel(0, 0), qRgb(30, 255, 0));
    QCOMPARE(small.pixel(1, 1), qRgb(200, 255, 0));

    // Rounded: the mean of 0 and 255 is 127.5
    QImage pair(2, 1, QImage::Format_RGB32);
    pair.setPixel(0, 0, qRgb(0, 0, 0));
    pair.setPixel(1, 0, qRgb(255, 255, 255));
    QCOMPARE(H::getPicture(H::encode(H::writePicture(pair), H::createSettings(folder)), QSize(1, 1)).pixel(0, 0), qRgb(128, 128, 128));

    // The ratio of the sides stays, the picture never grows
    const pdf::PDFScannedPage wide = H::encode(H::writePicture(QImage(200, 50, QImage::Format_RGB32)), H::createSettings(folder, Color::Color, Quality::Standard));
    QString error;
    QCOMPARE(wide.createImage(QSize(100, 100), &error).size(), QSize(100, 25));
    QCOMPARE(wide.createImage(QSize(1000, 25), &error).size(), QSize(100, 25));
    QCOMPARE(wide.createImage(QSize(1000, 1000), &error).size(), QSize(200, 50));
    QCOMPARE(wide.createImage(QSize(1, 1), &error).size(), QSize(1, 1));
    QCOMPARE(wide.createImage(QSize(), &error).format(), QImage::Format_RGB32);
    QVERIFY(error.isEmpty());
}

void ScannedPagesTest::thumbnail_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QSize>("thumbnailSize");
    QTest::newRow("portrait") << QSize(500, 1000) << QSize(160, 320);
    QTest::newRow("landscape") << QSize(640, 100) << QSize(320, 50);
    QTest::newRow("small") << QSize(100, 60) << QSize(100, 60);
    QTest::newRow("strip") << QSize(2, 5000) << QSize(1, 320);
}

void ScannedPagesTest::thumbnail()
{
    // The upper half of the page is red, the lower one blue
    QFETCH(QSize, size);
    QFETCH(QSize, thumbnailSize);
    QImage picture(size, QImage::Format_RGB32);
    picture.fill(qRgb(0, 0, 255));
    QPainter painter(&picture);
    painter.fillRect(0, 0, size.width(), size.height() / 2, qRgb(255, 0, 0));
    painter.end();
    QTemporaryDir folder;
    const QImage thumbnail = H::encode(H::writePicture(picture), H::createSettings(folder)).getThumbnail();
    QCOMPARE(thumbnail.size(), thumbnailSize);
    QCOMPARE(thumbnail.format(), QImage::Format_RGB32);
    QCOMPARE(thumbnail.pixel(0, thumbnail.height() / 2 - 1), qRgb(255, 0, 0));
    QCOMPARE(thumbnail.pixel(thumbnail.width() - 1, thumbnail.height() / 2), qRgb(0, 0, 255));
}

void ScannedPagesTest::blankPages_data()
{
    // 150 dpi: a millimeter has 5.9 pixels, a cell of the rule 1.5
    QTest::addColumn<QByteArray>("drawing");
    QTest::addColumn<bool>("isBlank");
    QTest::newRow("white paper") << QByteArray("nothing") << true;
    QTest::newRow("noise of the scanner") << QByteArray("noise") << true;
    QTest::newRow("uneven light") << QByteArray("light") << true;
    QTest::newRow("cream paper") << QByteArray("cream") << true;
    QTest::newRow("text of the other side") << QByteArray("other side") << true;
    QTest::newRow("gray border") << QByteArray("border") << true;
    QTest::newRow("dark corner") << QByteArray("corner") << true;
    QTest::newRow("skewed paper") << QByteArray("wedge") << true;
    QTest::newRow("edge of the paper in the scan") << QByteArray("edge") << true;
    QTest::newRow("dust") << QByteArray("dust") << true;
    QTest::newRow("all together") << QByteArray("light, other side, border, dust, noise") << true;

    QTest::newRow("page number") << QByteArray("number, noise") << false;
    QTest::newRow("page number close to the edge") << QByteArray("low number, border, noise") << false;
    QTest::newRow("pencil") << QByteArray("pencil, noise") << false;
    QTest::newRow("highlighter") << QByteArray("highlighter, noise") << false;
    QTest::newRow("thin line") << QByteArray("line") << false;
    QTest::newRow("light gray field") << QByteArray("field") << false;
    QTest::newRow("photo at the edge") << QByteArray("photo") << false;
    QTest::newRow("picture without edges") << QByteArray("soft picture") << false;
    QTest::newRow("dots") << QByteArray("dots") << false;
    QTest::newRow("black page") << QByteArray("black") << false;
    QTest::newRow("red page") << QByteArray("red") << false;
}

void ScannedPagesTest::blankPages()
{
    QFETCH(QByteArray, drawing);
    QFETCH(bool, isBlank);
    const double scale = 150.0 / 25.4;
    const QSizeF paper(105.0, 148.0);
    QImage picture((paper * scale).toSize(), QImage::Format_RGB32);
    picture.fill(qRgb(245, 245, 245));
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    double noise = 0.0;
    for (const QByteArray& item : drawing.split(','))
    {
        const QByteArray name = item.trimmed();
        if (name == "noise")
        {
            noise = 5.0;
        }
        else if (name == "light")
        {
            // The light falls by 30 from the left to the right
            QLinearGradient gradient(0.0, 0.0, paper.width(), 0.0);
            gradient.setColorAt(0.0, QColor(250, 250, 250));
            gradient.setColorAt(1.0, QColor(220, 220, 220));
            painter.fillRect(QRectF(QPointF(0.0, 0.0), paper), gradient);
        }
        else if (name == "cream")
        {
            painter.fillRect(QRectF(QPointF(0.0, 0.0), paper), QColor(250, 240, 200));
        }
        else if (name == "other side")
        {
            // Rows of words, by 18 darker than the paper
            for (int row = 0; row < 25; ++row)
            {
                for (int word = 0; word < 8; ++word)
                {
                    painter.fillRect(QRectF(12.0 + word * 10.0, 12.0 + row * 5.0, 8.0, 2.0), QColor(0, 0, 0, 18));
                }
            }
        }
        else if (name == "border")
        {
            // A shadow of 3 mm at the left and at the top
            painter.fillRect(QRectF(0.0, 0.0, 3.0, paper.height()), QColor(120, 120, 120));
            painter.fillRect(QRectF(0.0, 0.0, paper.width(), 2.0), QColor(60, 60, 60));
        }
        else if (name == "wedge")
        {
            painter.setBrush(Qt::black);
            painter.setPen(Qt::NoPen);
            painter.drawPolygon(QPolygonF({ QPointF(0.0, 0.0), QPointF(4.0, 0.0), QPointF(0.0, paper.height()) }));
        }
        else if (name == "edge")
        {
            // The lid is white, the edge of the paper throws a thin shadow 3 mm inside of the scan
            painter.fillRect(QRectF(paper.width() - 3.0, 5.0, 0.4, paper.height() - 10.0), QColor(140, 140, 140));
        }
        else if (name == "dust")
        {
            for (int i = 0; i < 10; ++i)
            {
                painter.fillRect(QRectF(15.0 + i * 8.0, 20.0 + i * 11.0, 0.2, 0.2), Qt::black);
            }
        }
        else if (name == "number" || name == "low number")
        {
            // The digit 1 of 8 points: a stroke of 0.3 x 2 mm; the low one is whole where a border may be
            painter.fillRect(QRectF(52.0, paper.height() - (name == "number" ? 12.0 : 4.5), 0.3, 2.0), Qt::black);
        }
        else if (name == "pencil")
        {
            painter.setPen(QPen(QColor(175, 175, 175), 0.5));
            painter.drawLine(QPointF(40.0, 60.0), QPointF(48.0, 57.0));
        }
        else if (name == "highlighter")
        {
            painter.fillRect(QRectF(30.0, 50.0, 25.0, 4.0), QColor(250, 250, 120));
        }
        else if (name == "line")
        {
            painter.fillRect(QRectF(20.0, 70.0, 60.0, 0.15), Qt::black);
        }
        else if (name == "field")
        {
            painter.fillRect(QRectF(20.0, 30.0, 60.0, 40.0), QColor(200, 200, 200));
        }
        else if (name == "corner")
        {
            // A corner the lid does not cover
            painter.fillRect(QRectF(0.0, 0.0, 4.0, 4.0), QColor(60, 60, 60));
        }
        else if (name == "soft picture")
        {
            // Darker by 80 in the middle of 60 mm: no tile alone has the contrast of an ink
            QRadialGradient gradient(QPointF(52.0, 70.0), 30.0);
            gradient.setColorAt(0.0, QColor(165, 165, 165));
            gradient.setColorAt(1.0, QColor(245, 245, 245));
            painter.fillRect(QRectF(20.0, 35.0, 65.0, 70.0), gradient);
        }
        else if (name == "photo")
        {
            painter.fillRect(QRectF(0.0, 40.0, 12.0, 30.0), QColor(90, 90, 90));
        }
        else if (name == "dots")
        {
            for (int i = 0; i < 40; ++i)
            {
                painter.fillRect(QRectF(15.0 + i * 1.8, 80.0, 0.3, 0.3), Qt::black);
            }
        }
        else if (name == "black")
        {
            painter.fillRect(QRectF(QPointF(0.0, 0.0), paper), QColor(20, 20, 20));
        }
        else if (name == "red")
        {
            painter.fillRect(QRectF(QPointF(0.0, 0.0), paper), QColor(220, 30, 30));
        }
        else
        {
            QCOMPARE(name, QByteArray("nothing"));
        }
    }
    painter.end();
    if (noise > 0.0)
    {
        H::addNoise(&picture, noise);
    }

    // The mode and the quality do not matter: the rule looks at what the scanner has sent
    QTemporaryDir folder;
    for (const Color color : { Color::Color, Color::Grayscale, Color::BlackAndWhite })
    {
        const pdf::PDFScannedPage page = H::encode(H::writePicture(picture, 5906), H::createSettings(folder, color, Quality::Standard));
        QVERIFY(page.isValid());
        QCOMPARE(page.isBlank(), isBlank);
    }
}

void ScannedPagesTest::blankSmallPage()
{
    // A receipt 30 mm wide: the border is there at most 3 mm wide, so a text 4 mm from the edge is a text even as long as
    // 20 mm; a page of a black and white scanner
    QTemporaryDir folder;
    for (const bool hasText : { false, true })
    {
        QImage picture(236, 472, QImage::Format_RGB32);
        picture.fill(Qt::white);
        QPainter painter(&picture);
        painter.fillRect(0, 0, 8, 472, Qt::black);
        if (hasText)
        {
            painter.fillRect(28, 80, 2, 200, Qt::black);
        }
        painter.end();
        H::Bmp bmp;
        bmp.width = 236;
        bmp.height = 472;
        bmp.bitCount = 1;
        bmp.dotsPerMeterX = 7874;
        bmp.dotsPerMeterY = 7874;
        bmp.palette = { qRgb(0, 0, 0), qRgb(255, 255, 255) };
        for (int y = picture.height() - 1; y >= 0; --y)
        {
            std::vector<int> values;
            for (int x = 0; x < picture.width(); ++x)
            {
                values.push_back(qGray(picture.pixel(x, y)) > 128 ? 1 : 0);
            }
            bmp.rows += H::packRow(values, 1);
        }
        const pdf::PDFScannedPage page = H::encode(H::write(bmp), H::createSettings(folder));
        QVERIFY(page.isValid());
        QCOMPARE(page.getColor(), Color::BlackAndWhite);
        QCOMPARE(page.isBlank(), !hasText);
    }
}

void ScannedPagesTest::edgeOfPage_data()
{
    // Letters of 2 mm (8 points) drawn by strokes of 0.3 mm. A page with a text is never blank, wherever the text is; the
    // shadows of the lid and of the paper are no text.
    QTest::addColumn<QByteArray>("drawing");
    QTest::addColumn<bool>("isBlank");
    for (const char* text : { "underlined header", "underlined header lower", "header cut by the edge", "underlined footer", "vertical underlined text", "header on a shadow", "corner number", "stroke",
                              "bars on a shadow", "short bar at the edge", "thick bar", "line with a mark above", "line with a mark below" })
    {
        QTest::newRow(text) << QByteArray(text) << false;
    }
    for (const char* shadow : { "nothing", "frame", "soft shadow", "pale shadow", "bulging shadow", "folded corner", "skewed edge of the paper", "last pixels" })
    {
        QTest::newRow(shadow) << QByteArray(shadow) << true;
    }
}

void ScannedPagesTest::edgeOfPage()
{
    QFETCH(QByteArray, drawing);
    QFETCH(bool, isBlank);
    const QSizeF paper(105.0, 148.0);
    const auto drawText = [](QPainter* painter, const QPointF& position, bool isUnderlined)
    {
        // Letters 1.2 x 2 mm with gaps of 0.4 mm, a space after the fifth one: the strokes in a tenth of a millimeter
        const std::map<char, std::vector<QRectF>> strokes = {
            { 'H', { QRectF(0, 0, 3, 20), QRectF(9, 0, 3, 20), QRectF(0, 8, 12, 3) } },
            { 'E', { QRectF(0, 0, 3, 20), QRectF(0, 0, 12, 3), QRectF(0, 8, 10, 3), QRectF(0, 17, 12, 3) } },
            { 'L', { QRectF(0, 0, 3, 20), QRectF(0, 17, 12, 3) } },
            { 'n', { QRectF(0, 6, 3, 14), QRectF(9, 6, 3, 14), QRectF(0, 6, 12, 3) } },
            { 'p', { QRectF(0, 6, 3, 20), QRectF(9, 6, 3, 14), QRectF(0, 6, 12, 3), QRectF(0, 17, 12, 3) } } };
        const QByteArray text("HELpn LnEpnpH");
        for (qsizetype i = 0; i < text.size(); ++i)
        {
            if (text[i] != ' ')
            {
                for (const QRectF& stroke : strokes.at(text[i]))
                {
                    painter->fillRect(QRectF(position + QPointF(1.6 * i, 0.0) + stroke.topLeft() / 10.0, stroke.size() / 10.0), Qt::black);
                }
            }
        }
        if (isUnderlined)
        {
            painter->fillRect(QRectF(position + QPointF(0.0, 2.2), QSizeF(1.6 * text.size(), 0.25)), Qt::black);
        }
    };
    const auto drawPolygon = [](QPainter* painter, const QPolygonF& polygon, const QBrush& brush)
    {
        painter->setPen(Qt::NoPen);
        painter->setBrush(brush);
        painter->drawPolygon(polygon);
    };

    for (const int resolution : { 75, 100, 150, 200, 300 })
    {
        // Drawn in 600 dpi: a pixel of the scanner is the mean of its area
        const double scale = 600.0 / 25.4;
        QImage picture((paper * scale).toSize(), QImage::Format_RGB32);
        picture.fill(qRgb(245, 245, 245));
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(scale, scale);
        if (drawing == "underlined header" || drawing == "underlined header lower")
        {
            drawText(&painter, QPointF(20.0, drawing == "underlined header" ? 1.0 : 2.5), true);
        }
        else if (drawing == "header cut by the edge")
        {
            drawText(&painter, QPointF(20.0, -0.5), false);
        }
        else if (drawing == "underlined footer")
        {
            drawText(&painter, QPointF(40.0, paper.height() - 3.5), true);
        }
        else if (drawing == "vertical underlined text")
        {
            painter.translate(1.0, 90.0);
            painter.rotate(-90.0);
            drawText(&painter, QPointF(0.0, 0.0), true);
        }
        else if (drawing == "header on a shadow")
        {
            painter.fillRect(QRectF(0.0, 0.0, paper.width(), 2.0), QColor(60, 60, 60));
            drawText(&painter, QPointF(20.0, 1.8), false);
        }
        else if (drawing == "corner number")
        {
            // The digit 7 cut by the lower edge, two millimeters from the corner
            painter.fillRect(QRectF(paper.width() - 3.5, paper.height() - 2.0, 1.4, 0.3), Qt::black);
            painter.fillRect(QRectF(paper.width() - 2.4, paper.height() - 2.0, 0.3, 2.0), Qt::black);
        }
        else if (drawing == "stroke")
        {
            // The digit 1, which touches the edge
            painter.fillRect(QRectF(50.0, 0.0, 0.3, 2.0), Qt::black);
        }
        else if (drawing == "bars on a shadow")
        {
            painter.fillRect(QRectF(0.0, 0.0, paper.width(), 1.0), QColor(60, 60, 60));
            for (int i = 0; i < 15; ++i)
            {
                painter.fillRect(QRectF(20.0 + 4.0 * i, 0.0, 2.0, 4.0), Qt::black);
            }
        }
        else if (drawing == "short bar at the edge")
        {
            painter.fillRect(QRectF(50.0, 0.0, 10.0, 2.0), Qt::black);
        }
        else if (drawing == "thick bar")
        {
            painter.fillRect(QRectF(30.0, 1.5, 40.0, 1.4), Qt::black);
        }
        else if (drawing == "line with a mark above" || drawing == "line with a mark below")
        {
            const bool isAbove = drawing == "line with a mark above";
            painter.fillRect(QRectF(20.0, isAbove ? 3.8 : 1.5, 50.0, 0.3), Qt::black);
            painter.fillRect(QRectF(44.0, 1.5, 0.4, 2.6), Qt::black);
        }
        else if (drawing == "frame")
        {
            for (const QRectF& side : { QRectF(0.0, 0.0, 3.0, 148.0), QRectF(102.0, 0.0, 3.0, 148.0), QRectF(0.0, 0.0, 105.0, 2.0), QRectF(0.0, 144.0, 105.0, 4.0) })
            {
                painter.fillRect(side, QColor(20, 20, 20));
            }
        }
        else if (drawing == "soft shadow")
        {
            QLinearGradient gradient(0.0, 0.0, 0.0, 4.5);
            gradient.setColorAt(0.0, QColor(90, 90, 90));
            gradient.setColorAt(1.0, QColor(245, 245, 245));
            painter.fillRect(QRectF(0.0, 0.0, paper.width(), 4.5), gradient);
        }
        else if (drawing == "pale shadow")
        {
            // Its end is lost in the noise of the scanner
            QLinearGradient gradient(0.0, 0.0, 4.5, 0.0);
            gradient.setColorAt(0.0, QColor(175, 175, 175));
            gradient.setColorAt(1.0, QColor(245, 245, 245));
            painter.fillRect(QRectF(0.0, 0.0, 4.5, paper.height()), gradient);
        }
        else if (drawing == "bulging shadow")
        {
            QPainterPath path;
            path.quadTo(paper.width() / 2.0, 7.0, paper.width(), 0.0);
            painter.fillPath(path, QColor(90, 90, 90));
        }
        else if (drawing == "folded corner")
        {
            drawPolygon(&painter, QPolygonF({ QPointF(105.0, 148.0), QPointF(100.5, 148.0), QPointF(105.0, 143.5) }), QColor(60, 60, 60));
        }
        else if (drawing == "skewed edge of the paper")
        {
            drawPolygon(&painter, QPolygonF({ QPointF(2.0, 0.0), QPointF(2.4, 0.0), QPointF(4.4, 148.0), QPointF(4.0, 148.0) }), QColor(140, 140, 140));
        }
        else if (drawing == "last pixels")
        {
            // A broken stripe, which is nowhere deeper than 0.3 mm
            for (int i = 0; i < 12; ++i)
            {
                painter.fillRect(QRectF(5.0 + 8.0 * i, 0.0, 3.0, 0.3), QColor(40, 40, 40));
            }
        }
        else
        {
            QCOMPARE(drawing, QByteArray("nothing"));
        }
        painter.end();
        QImage scanned = picture.scaled((paper / 25.4 * resolution).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
        H::addNoise(&scanned, 3.0);

        QTemporaryDir folder;
        const pdf::PDFScannedPage page = H::encode(H::writePicture(scanned, qRound(resolution / 0.0254)), H::createSettings(folder, Color::Color, Quality::Standard));
        QVERIFY(page.isValid());
        QVERIFY2(page.isBlank() == isBlank, qPrintable(QStringLiteral("%1 dpi").arg(resolution)));
    }
}

void ScannedPagesTest::damagedFile_data()
{
    QTest::addColumn<pdf::PDFScannedPage::Color>("color");
    QTest::addColumn<Coder::Quality>("quality");
    QTest::addColumn<QByteArray>("damage");
    for (const char* damage : { "deleted", "empty", "cut", "changed", "longer" })
    {
        QTest::addRow("JPEG, %s", damage) << Color::Color << Quality::Standard << QByteArray(damage);
        QTest::addRow("lossless, %s", damage) << Color::Color << Quality::Lossless << QByteArray(damage);
        QTest::addRow("black and white, %s", damage) << Color::BlackAndWhite << Quality::Standard << QByteArray(damage);
    }
}

void ScannedPagesTest::damagedFile()
{
    // A cleaner of the temporary files or another program: an error with a text, never a crash and never a wrong page
    QFETCH(pdf::PDFScannedPage::Color, color);
    QFETCH(Coder::Quality, quality);
    QFETCH(QByteArray, damage);
    QImage picture(300, 200, QImage::Format_RGB32);
    picture.fill(Qt::white);
    QPainter painter(&picture);
    painter.fillRect(40, 40, 100, 100, Qt::black);
    painter.end();
    QTemporaryDir folder;
    const pdf::PDFScannedPage page = H::encode(H::writePicture(picture), H::createSettings(folder, color, quality));
    QString error;
    QVERIFY(page.createFrame(&error));
    QVERIFY(!page.createImage(QSize(), &error).isNull());
    QVERIFY(error.isEmpty());

    const QStringList files = H::getFiles(folder);
    QCOMPARE(files.size(), 1);
    QFile file(folder.filePath(files.front()));
    QVERIFY(file.open(QIODevice::ReadWrite));
    QByteArray data = file.readAll();
    file.close();
    if (damage == "deleted")
    {
        QVERIFY(file.remove());
    }
    else
    {
        if (damage == "empty")
        {
            data.clear();
        }
        else if (damage == "cut")
        {
            // Of a black and white page only the part for the PDF is damaged, the canvas still has its rows
            data.chop(1);
        }
        else if (damage == "longer")
        {
            data.append("x");
        }
        else
        {
            // A byte of each part (the first one has at least 100 bytes)
            data[50] = char(uchar(data[50]) ^ 0x10);
            data[data.size() - 10] = char(uchar(data[data.size() - 10]) ^ 0x10);
        }
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(data), data.size());
        file.close();
    }

    const QString message = QStringLiteral("The scanned page cannot be read, its temporary file is missing or damaged. Scan the page again.");
    if (damage == "longer")
    {
        // The bytes of the page are whole
        QVERIFY(page.createFrame(&error));
        QVERIFY(!page.createImage(QSize(), &error).isNull());
        return;
    }
    QVERIFY(!page.createFrame(&error));
    QCOMPARE(error, message);
    error.clear();
    const bool isShown = damage == "cut" && color == Color::BlackAndWhite;
    QCOMPARE(page.createImage(QSize(), &error).isNull(), !isShown);
    QCOMPARE(error, isShown ? QString() : message);

    // What is in the memory stays
    QVERIFY(!page.getThumbnail().isNull());
    QCOMPARE(page.getPixelSize(), QSize(300, 200));
}

void ScannedPagesTest::canceled_data()
{
    QTest::addColumn<pdf::PDFScannedPage::Color>("color");
    QTest::newRow("color") << Color::Color;
    QTest::newRow("black and white") << Color::BlackAndWhite;
}

void ScannedPagesTest::canceled()
{
    // The stop of the user at every moment the coder looks for it: no page, no text and no file; a coding which has not
    // seen it is whole. The coder looks during the rows, not only at the ends.
    QFETCH(pdf::PDFScannedPage::Color, color);
    QImage picture(20, 160, QImage::Format_RGB32);
    picture.fill(Qt::white);
    const QByteArray data = H::writePicture(picture);
    QTemporaryDir folder;
    int stopCount = 0;
    for (bool isFinished = false; !isFinished; ++stopCount)
    {
        const CancelAfter control(stopCount);
        Coder::Settings settings = H::createSettings(folder, color, Quality::Standard);
        settings.control = &control;
        QString error;
        const pdf::PDFScannedPage page = H::encode(data, settings, &error);
        isFinished = !control.hasCanceled();
        QCOMPARE(page.isValid(), isFinished);
        QCOMPARE(H::getFiles(folder).size(), isFinished ? 1 : 0);
        QVERIFY2(error.isEmpty(), qPrintable(error));
    }
    QVERIFY(stopCount > 10);
}

void ScannedPagesTest::filesOfPages()
{
    // One file for a page, held by the last copy (a step of Undo); the data of the scanner leave none
    QTemporaryDir folder;
    QImage picture(50, 50, QImage::Format_RGB32);
    picture.fill(Qt::white);
    pdf::PDFScannedPage copy;
    {
        const pdf::PDFScannedPage page = H::encode(H::writePicture(picture), H::createSettings(folder), nullptr, 0);
        QCOMPARE(H::getFiles(folder).size(), 1);
        QCOMPARE(QFileInfo(folder.filePath(H::getFiles(folder).front())).size(), page.getCodedSize());
        copy = page;
        QVERIFY(copy.isSame(page));
    }
    QCOMPARE(H::getFiles(folder).size(), 1);
    QVERIFY(copy.createFrame(nullptr));
    copy = pdf::PDFScannedPage();
    QVERIFY(H::getFiles(folder).isEmpty());

    // A page without data
    QString error;
    QVERIFY(!copy.isValid());
    QVERIFY(!copy.createFrame(&error));
    QVERIFY(!error.isEmpty());
    QVERIFY(copy.createImage(QSize(), &error).isNull());
    QVERIFY(copy.getPageSize().isEmpty());
}

void ScannedPagesTest::folderIsMissing()
{
    QTemporaryDir folder;
    Coder::Settings settings = H::createSettings(folder);
    settings.temporaryFolder = folder.filePath(QStringLiteral("missing"));
    QImage picture(5, 5, QImage::Format_RGB32);
    picture.fill(Qt::white);
    QString error;
    QVERIFY(!H::encode(H::writePicture(picture), settings, &error).isValid());
    QVERIFY(!error.isEmpty());
}

QTEST_MAIN(ScannedPagesTest)

#include "tst_scannedpagestest.moc"
