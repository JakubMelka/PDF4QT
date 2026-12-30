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

// The cache of the colors of images converted by Little CMS (PDFLittleCMSColorCache): the buffer of an image must be
// the same as if each color was converted by the transform itself. The expected values are the colors converted by a
// new color management, which has seen none of them before (each color is there once), and - independently of
// the buffers - the conversion of a single color by PDFCMS::getColorFrom*, which has no cache.
// The rows of the samples of an image are read in the same way by the bit reader and without it.

#include "icctestprofile.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfexception.h"

#include <QtTest>

#include <algorithm>
#include <cstdlib>
#include <random>
#include <thread>

using namespace pdf;

class ColorTransformCacheTest : public QObject
{
    Q_OBJECT

private slots:
    void repeatedColors_data();
    void repeatedColors();
    void samplesOf16Bits();
    void replacedEntries();
    void transformsAreSeparate();
    void threads();
    void imageRows_data();
    void imageRows();

private:
    enum class Space
    {
        Gray,
        RGB,
        CMYK        ///< By the ICC profile of the tests
    };

    using Buffer = std::vector<unsigned char>;

    static size_t getChannels(Space space);
    static PDFCMSPointer createCMS();
    static QByteArray getProfile() { return pdftest::IccTestProfile::createCmykProfile("Test Printing"); }

    /// Converts the colors to the buffer (empty, when it fails)
    static Buffer convert(const PDFCMS* cms, Space space, const std::vector<float>& colors);

    /// Different colors of 8-bit samples
    static std::vector<float> createColors(Space space, quint32 count);
};

size_t ColorTransformCacheTest::getChannels(Space space)
{
    switch (space)
    {
        case Space::Gray:
            return 1;
        case Space::RGB:
            return 3;
        case Space::CMYK:
            return 4;
    }
    return 0;
}

PDFCMSPointer ColorTransformCacheTest::createCMS()
{
    PDFCMSManager manager(nullptr);
    PDFCMSSettings settings = manager.getDefaultSettings();
    settings.system = PDFCMSSettings::System::LittleCMS2;
    manager.setSettings(settings);
    return manager.getCurrentCMS();
}

ColorTransformCacheTest::Buffer ColorTransformCacheTest::convert(const PDFCMS* cms, Space space, const std::vector<float>& colors)
{
    const RenderingIntent intent = RenderingIntent::Perceptual;
    PDFRenderErrorReporterDummy reporter;
    Buffer buffer(colors.size() / getChannels(space) * 3, 0);
    bool isConverted = false;
    switch (space)
    {
        case Space::Gray:
            isConverted = cms->fillRGBBufferFromDeviceGray(colors, intent, buffer.data(), &reporter);
            break;
        case Space::RGB:
            isConverted = cms->fillRGBBufferFromDeviceRGB(colors, intent, buffer.data(), &reporter);
            break;
        case Space::CMYK:
            isConverted = cms->fillRGBBufferFromICC(colors, intent, buffer.data(), "TEST", getProfile(), &reporter);
            break;
    }
    return isConverted ? buffer : Buffer();
}

std::vector<float> ColorTransformCacheTest::createColors(Space space, quint32 count)
{
    // The multiplication by an odd number is a bijection of the numbers of 8, 24 and 32 bits: the colors differ
    const size_t channels = getChannels(space);
    std::vector<float> colors;
    colors.reserve(count * channels);
    for (quint32 i = 0; i < count; ++i)
    {
        const quint32 color = i * 2246822519u;
        for (size_t j = 0; j < channels; ++j)
        {
            // The samples are converted in the same way as the samples of an image
            const double sample = (color >> (8 * j)) & 0xFF;
            colors.push_back(float(sample * (1.0 / 255.0)));
        }
    }
    return colors;
}

void ColorTransformCacheTest::repeatedColors_data()
{
    QTest::addColumn<int>("space");
    QTest::newRow("gray") << int(Space::Gray);
    QTest::newRow("rgb") << int(Space::RGB);
    QTest::newRow("cmyk") << int(Space::CMYK);
}

void ColorTransformCacheTest::repeatedColors()
{
    QFETCH(int, space);
    const Space colorSpace = Space(space);
    const size_t channels = getChannels(colorSpace);
    const quint32 count = colorSpace == Space::Gray ? 256 : 5000;

    const std::vector<float> colors = createColors(colorSpace, count);
    const Buffer expected = convert(createCMS().data(), colorSpace, colors);
    QCOMPARE(expected.size(), size_t(count) * 3);

    // The expected colors are right: the conversion of a single color (rounding of the 8-bit output: 1)
    const PDFCMSPointer cms = createCMS();
    PDFRenderErrorReporterDummy reporter;
    for (quint32 i = 0; i < count; ++i)
    {
        PDFColor color;
        color.resize(channels);
        for (size_t j = 0; j < channels; ++j)
        {
            color[j] = colors[i * channels + j];
        }
        const QColor single = colorSpace == Space::Gray ? cms->getColorFromDeviceGray(color, RenderingIntent::Perceptual, &reporter)
                            : colorSpace == Space::RGB ? cms->getColorFromDeviceRGB(color, RenderingIntent::Perceptual, &reporter)
                                                       : cms->getColorFromICC(color, RenderingIntent::Perceptual, "TEST", getProfile(), &reporter);
        QVERIFY(single.isValid());
        QVERIFY(std::abs(single.red() - expected[i * 3 + 0]) <= 1);
        QVERIFY(std::abs(single.green() - expected[i * 3 + 1]) <= 1);
        QVERIFY(std::abs(single.blue() - expected[i * 3 + 2]) <= 1);
    }

    // Rows of an image with the colors repeated in a random order
    std::mt19937 generator(1);
    for (int row = 0; row < 20; ++row)
    {
        std::vector<float> rowColors;
        Buffer rowExpected;
        for (int i = 0; i < 3000; ++i)
        {
            const size_t index = generator() % count;
            rowColors.insert(rowColors.end(), colors.begin() + index * channels, colors.begin() + (index + 1) * channels);
            rowExpected.insert(rowExpected.end(), expected.begin() + index * 3, expected.begin() + (index + 1) * 3);
        }
        QVERIFY(convert(cms.data(), colorSpace, rowColors) == rowExpected);
    }
}

void ColorTransformCacheTest::samplesOf16Bits()
{
    // All gray samples of 16 bits, after all samples of 8 bits are in the cache: the samples between
    // them have their own colors
    std::vector<float> colors;
    for (int i = 0; i <= 0xFFFF; ++i)
    {
        colors.push_back(float(i * (1.0 / 65535.0)));
    }
    const Buffer expected = convert(createCMS().data(), Space::Gray, colors);
    QCOMPARE(expected.size(), colors.size() * 3);

    const PDFCMSPointer cms = createCMS();
    QVERIFY(!convert(cms.data(), Space::Gray, createColors(Space::Gray, 256)).empty());
    QVERIFY(convert(cms.data(), Space::Gray, colors) == expected);

    // The gray does not decrease and the change of the output is not at the samples of 8 bits only
    bool isChangedBetween = false;
    for (size_t i = 1; i < colors.size(); ++i)
    {
        QVERIFY(expected[i * 3] >= expected[(i - 1) * 3]);
        isChangedBetween = isChangedBetween || (expected[i * 3] != expected[(i - 1) * 3] && i % 257 > 1 && i % 257 < 128);
    }
    QVERIFY(isChangedBetween);
}

void ColorTransformCacheTest::replacedEntries()
{
    // More colors than the cache has entries (262144): the colors replace each other
    for (const Space space : { Space::RGB, Space::CMYK })
    {
        const std::vector<float> colors = createColors(space, 600000);
        const PDFCMSPointer cms = createCMS();
        const Buffer first = convert(cms.data(), space, colors);
        QCOMPARE(first.size(), size_t(600000) * 3);
        QVERIFY(convert(cms.data(), space, colors) == first);

        // Each color on its own place again: in the reversed order
        const size_t channels = getChannels(space);
        std::vector<float> reversedColors;
        Buffer reversedExpected;
        for (size_t i = 600000; i-- > 0;)
        {
            reversedColors.insert(reversedColors.end(), colors.begin() + i * channels, colors.begin() + (i + 1) * channels);
            reversedExpected.insert(reversedExpected.end(), first.begin() + i * 3, first.begin() + (i + 1) * 3);
        }
        QVERIFY(convert(cms.data(), space, reversedColors) == reversedExpected);
    }
}

void ColorTransformCacheTest::transformsAreSeparate()
{
    // The gray k, the blue (0, 0, k) and the black (0, 0, 0, k) are the same numbers, but other colors
    const auto createLastComponentColors = [](Space space)
    {
        std::vector<float> colors;
        for (int i = 0; i < 256; ++i)
        {
            colors.insert(colors.end(), getChannels(space) - 1, 0.0f);
            colors.push_back(float(i * (1.0 / 255.0)));
        }
        return colors;
    };

    const PDFCMSPointer cms = createCMS();
    std::vector<Buffer> results;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (const Space space : { Space::Gray, Space::RGB, Space::CMYK })
        {
            const std::vector<float> colors = createLastComponentColors(space);
            const Buffer expected = convert(createCMS().data(), space, colors);
            QVERIFY(!expected.empty());
            QVERIFY(convert(cms.data(), space, colors) == expected);
            results.push_back(expected);
        }
    }

    QVERIFY(results[0] != results[1]);
    QVERIFY(results[0] != results[2]);
    QVERIFY(results[1] != results[2]);
}

void ColorTransformCacheTest::threads()
{
    // The rows of an image are converted by more threads with one cache
    const std::vector<float> colors = createColors(Space::RGB, 100000);
    const Buffer expected = convert(createCMS().data(), Space::RGB, colors);
    QVERIFY(!expected.empty());

    const PDFCMSPointer cms = createCMS();
    std::vector<int> results(8, 0);
    std::vector<std::thread> workers;
    for (size_t i = 0; i < results.size(); ++i)
    {
        workers.emplace_back([&, i]()
        {
            bool isSame = true;
            for (int pass = 0; pass < 3; ++pass)
            {
                isSame = convert(cms.data(), Space::RGB, colors) == expected && isSame;
            }
            results[i] = isSame ? 1 : 0;
        });
    }
    for (std::thread& worker : workers)
    {
        worker.join();
    }
    QCOMPARE(std::count(results.begin(), results.end(), 1), std::ptrdiff_t(results.size()));
}

void ColorTransformCacheTest::imageRows_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("components");
    QTest::newRow("gray, 1 bit") << 1 << 1;
    QTest::newRow("gray, 4 bits") << 4 << 1;
    QTest::newRow("gray, 8 bits") << 8 << 1;
    QTest::newRow("gray, 16 bits") << 16 << 1;
    QTest::newRow("rgb, 1 bit") << 1 << 3;
    QTest::newRow("rgb, 8 bits") << 8 << 3;
}

void ColorTransformCacheTest::imageRows()
{
    // The rows of samples of 1 and 8 bits are read without the bit reader. An image with the
    // decode array [0 1] is the same image (ISO 32000-2, 8.9.5.2) and its samples are read by
    // the bit reader. The width is no multiple of 8 and the rows have padding.
    QFETCH(int, bits);
    QFETCH(int, components);

    constexpr unsigned int WIDTH = 61;
    constexpr unsigned int HEIGHT = 40;
    const unsigned int stride = (WIDTH * components * bits + 7) / 8 + 2;
    std::mt19937 generator(2);
    QByteArray data(stride * HEIGHT, 0);
    for (char& byte : data)
    {
        byte = char(generator() & 0xFF);
    }

    const PDFCMSPointer cms = createCMS();
    PDFRenderErrorReporterDummy reporter;
    const auto createImage = [&](const QByteArray& imageBytes, bool hasDecode)
    {
        std::vector<PDFReal> decode;
        for (int i = 0; hasDecode && i < components; ++i)
        {
            decode.push_back(0.0);
            decode.push_back(1.0);
        }
        const PDFImageData imageData(components, bits, WIDTH, HEIGHT, stride, PDFImageData::MaskingType::None, imageBytes, {}, std::move(decode), {});
        const PDFDeviceGrayColorSpace gray;
        const PDFDeviceRGBColorSpace rgb;
        const PDFAbstractColorSpace& colorSpace = components == 1 ? static_cast<const PDFAbstractColorSpace&>(gray) : rgb;
        return colorSpace.getImage(imageData, PDFImageData(), cms.data(), RenderingIntent::Perceptual, &reporter, nullptr);
    };

    const QImage image = createImage(data, false);
    QCOMPARE(image.size(), QSize(WIDTH, HEIGHT));
    QCOMPARE(image, createImage(data, true));

    // The data of the last row are not complete
    const QByteArray shortData = data.left(data.size() - 3);
    QVERIFY_THROWS_EXCEPTION(PDFException, createImage(shortData, false));
}

QTEST_GUILESS_MAIN(ColorTransformCacheTest)

#include "tst_colortransformcachetest.moc"
